/*
 * Copyright (C) 2004, 2005, 2006, 2007, 2008 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2004, 2005, 2006, 2008 Rob Buis <buis@kde.org>
 * Copyright (C) 2008-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2024 Google Inc. All rights reserved.
 * Copyright (C) 2008 Alp Toker <alp@atoker.com>
 * Copyright (C) 2009 Cameron McCormack <cam@mcc.id.au>
 * Copyright (C) 2013 Samsung Electronics. All rights reserved.
 * Copyright (C) 2014 Adobe Systems Incorporated. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#include "config.h"
#include "SVGElement.h"

#include "CSSPropertyParser.h"
#include "ContainerNodeInlines.h"
#include "Document.h"
#include "DocumentClasses.h"
#include "DocumentPage.h"
#include "ElementChildIteratorInlines.h"
#include "Event.h"
#include "EventNames.h"
#include "FrameDestructionObserverInlines.h"
#include "HTMLElement.h"
#include "HTMLNames.h"
#include "HTMLParserIdioms.h"
#include "JSEventListener.h"
#include "LegacyRenderSVGResourceContainer.h"
#include "NodeName.h"
#include "Page.h"
#include "RenderAncestorIterator.h"
#include "RenderSVGResourceContainer.h"
#include "ResolvedStyle.h"
#include "SVGCircleElement.h"
#include "SVGDocumentExtensions.h"
#include "SVGElementRareData.h"
#include "SVGElementTypeHelpers.h"
#include "SVGEllipseElement.h"
#include "SVGFEImageElement.h"
#include "SVGForeignObjectElement.h"
#include "SVGGraphicsElement.h"
#include "SVGImageElement.h"
#include "SVGNames.h"
#include "SVGParsingError.h"
#include "SVGPathElement.h"
#include "SVGPropertyAnimatorFactory.h"
#include "SVGPropertyOwnerRegistry.h"
#include "SVGRectElement.h"
#include "SVGRenderSupport.h"
#include "SVGResourceElementClient.h"
#include "SVGSVGElement.h"
#include "SVGSymbolElement.h"
#include "SVGTitleElement.h"
#include "SVGUseElement.h"
#include "Settings.h"
#include "ShadowRoot.h"
#include "StyleAdjuster.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleExtractor.h"
#include "StyleKeyword+Mappings.h"
#include "StyleResolver.h"
#include "StyleUpdate.h"
#include "XMLNames.h"
#include <wtf/Borrow.h>
#include <wtf/HashMap.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/RobinHoodHashMap.h>
#include <wtf/RobinHoodHashSet.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(SVGElement);

SVGElement::SVGElement(const QualifiedName& tagName, Document& document, const SVGPropertyRegistry& propertyRegistry, OptionSet<TypeFlag> typeFlags)
    : StyledElement(tagName, document, typeFlags | TypeFlag::IsSVGElement | TypeFlag::HasCustomStyleResolveCallbacks)
    , m_propertyAnimatorFactory(makeUniqueRef<SVGPropertyAnimatorFactory>())
    , m_propertyRegistry(propertyRegistry)
    , m_className(SVGAnimatedString::create(this))
{
    static bool didRegistration = false;
    if (!didRegistration) [[unlikely]] {
        didRegistration = true;
        PropertyRegistry::registerProperty<HTMLNames::classAttr, &SVGElement::m_className>();
    }
}

SVGElement::~SVGElement()
{
    if (m_svgRareData) {
        RELEASE_ASSERT(m_svgRareData->referencingElements().computeIsEmpty());
        for (Ref instance : copyToVectorOf<Ref<SVGElement>>(instances()))
            instance->m_svgRareData->setCorrespondingElement(nullptr);
        RELEASE_ASSERT(!m_svgRareData->correspondingElement());
        m_svgRareData = nullptr;
    }

    Ref<Document> document = this->document();
    protect(document->svgExtensions())->removeElementToRebuild(*this);

    if (hasPendingResources()) {
        protect(treeScopeForSVGReferences())->removeElementFromPendingSVGResources(*this);
        ASSERT(!hasPendingResources());
    }
}

void SVGElement::willRecalcStyle(OptionSet<Style::Change> change)
{
    if (!m_svgRareData || styleResolutionShouldRecompositeLayer())
        return;
    // If the style changes because of a regular property change (not induced by SMIL animations themselves)
    // reset the "computed style without SMIL style properties", so the base value change gets reflected.
    if (change || needsStyleRecalc())
        m_svgRareData->setNeedsOverrideComputedStyleUpdate();
}

SVGElementRareData& SVGElement::ensureSVGRareData()
{
    if (!m_svgRareData)
        m_svgRareData = makeUnique<SVGElementRareData>();
    return *m_svgRareData;
}

bool SVGElement::isInnerSVGSVGElement() const
{
    if (!is<SVGSVGElement>(this))
        return false;

    // Element may not be in the document, pretend we're outermost for viewport(), getCTM(), etc.
    if (!parentNode())
        return false;

    return is<SVGElement>(parentNode());
}

bool SVGElement::isOutermostSVGSVGElement() const
{
    if (!is<SVGSVGElement>(this))
        return false;

    // Element may not be in the document, pretend we're outermost for viewport(), getCTM(), etc.
    if (!parentNode())
        return true;

    // We act like an outermost SVG element, if we're a direct child of a <foreignObject> element.
    if (is<SVGForeignObjectElement>(parentNode()))
        return true;

    // If we're inside the shadow tree of a <use> element, we're always an inner <svg> element.
    if (isInShadowTree() && is<SVGUseElement>(shadowHost()))
        return false;

    // This is true whenever this is the outermost SVG, even if there are HTML elements outside it
    return !is<SVGElement>(parentNode());
}

void SVGElement::reportAttributeParsingError(SVGParsingError error, const QualifiedName& name, const AtomString& value)
{
    if (error == SVGParsingError::None)
        return;

    auto errorString = makeString('<', tagName(), "> attribute "_s, name.toString(), "=\""_s, value, "\""_s);
    Ref document = this->document();
    CheckedRef extensions = document->svgExtensions();

    if (error == SVGParsingError::ForbiddenNegativeValue) {
        extensions->reportError(makeString("Invalid negative value for "_s, errorString));
        return;
    }

    if (error == SVGParsingError::ParsingFailed) {
        extensions->reportError(makeString("Invalid value for "_s, errorString));
        return;
    }

    ASSERT_NOT_REACHED();
}

void SVGElement::removingSteps(RemovalType removalType, ContainerNode& oldParentOfRemovedTree)
{
    StyledElement::removingSteps(removalType, oldParentOfRemovedTree);

    m_isInSVGResourceContainer = TriState::Indeterminate;

    if (!parentNode()) {
        m_hasRegisteredWithParentForRelativeLengths = false;
        if (RefPtr oldParent = dynamicDowncast<SVGElement>(oldParentOfRemovedTree))
            oldParent->updateRelativeLengthsInformationForChild(false, *this);
    }

    if (hasPendingResources())
        protect(treeScopeForSVGReferences())->removeElementFromPendingSVGResources(*this);

    if (removalType.disconnectedFromDocument) {
        Ref<Document> document = this->document();
        CheckedRef extensions = document->svgExtensions();
        if (m_svgRareData) {
            for (Ref element : m_svgRareData->takeReferencingElements()) {
                extensions->addElementToRebuild(element);
                element->clearTarget();
            }
            RELEASE_ASSERT(m_svgRareData->referencingElements().computeIsEmpty());
        }
        extensions->removeElementToRebuild(*this);
    }
    invalidateInstances();

    if (removalType.treeScopeChanged && oldParentOfRemovedTree.isUserAgentShadowRoot())
        setCorrespondingElement(nullptr);
}

SVGSVGElement* SVGElement::ownerSVGElement() const
{
    if (isOutermostSVGSVGElement())
        return nullptr;

    SUPPRESS_UNCOUNTED_LOCAL auto* node = parentNode();
    while (node) {
        if (auto* svg = dynamicDowncast<SVGSVGElement>(*node))
            return svg;

        node = node->parentOrShadowHostNode();
    }

    return nullptr;
}

SVGElement* SVGElement::viewportElement(ViewportElementType type) const
{
    // This function needs shadow tree support - as RenderSVGContainer uses this function
    // to determine the "overflow" property. <use> on <symbol> wouldn't work otherwise.
    auto* node = parentNode();
    while (node) {
        if (isAnyOf<SVGSVGElement, SVGImageElement>(*node))
            return dynamicDowncast<SVGElement>(node);

        if (type == ViewportElementType::Any && node->hasTagName(SVGNames::symbolTag))
            return dynamicDowncast<SVGElement>(node);

        node = node->parentOrShadowHostNode();
    }

    return nullptr;
}

const WeakHashSet<SVGElement, WeakPtrImplWithEventTargetData>& SVGElement::instances() const
{
    if (!m_svgRareData) {
        static NeverDestroyed<WeakHashSet<SVGElement, WeakPtrImplWithEventTargetData>> emptyInstances;
        return emptyInstances;
    }
    return m_svgRareData->instances();
}

std::optional<FloatRect> SVGElement::getBoundingBox() const
{
    if (is<SVGGraphicsElement>(*this)) {
        if (CheckedPtr renderer = this->renderer())
            return renderer->objectBoundingBox();
    }
    return std::nullopt;
}

Vector<Ref<SVGElement>> SVGElement::referencingElements() const
{
    if (!m_svgRareData)
        return { };
    return copyToVectorOf<Ref<SVGElement>>(m_svgRareData->referencingElements());
}

void SVGElement::addReferencingElement(SVGElement& element)
{
    ensureSVGRareData().addReferencingElement(element);
    auto& rareDataOfReferencingElement = element.ensureSVGRareData();
    RELEASE_ASSERT(!rareDataOfReferencingElement.referenceTarget());
    rareDataOfReferencingElement.setReferenceTarget(*this);
    invalidateLayerRequirementForFEImageReference(element);
}

void SVGElement::removeReferencingElement(SVGElement& element)
{
    ensureSVGRareData().removeReferencingElement(element);
    element.ensureSVGRareData().setReferenceTarget(nullptr);
    invalidateLayerRequirementForFEImageReference(element);
}

void SVGElement::invalidateLayerRequirementForFEImageReference(const SVGElement& referencingElement)
{
    if (!is<SVGFEImageElement>(referencingElement))
        return;
    if (!document().settings().layerBasedSVGEngineEnabled())
        return;
    invalidateStyleAndLayerComposition();
}

void SVGElement::removeElementReference()
{
    if (!m_svgRareData)
        return;
    if (RefPtr destination = m_svgRareData->referenceTarget())
        destination->removeReferencingElement(*this);
}

bool SVGElement::isReferencedByFEImage() const
{
    if (!m_svgRareData)
        return false;
    for (Ref element : m_svgRareData->referencingElements()) {
        if (is<SVGFEImageElement>(element))
            return true;
    }
    return false;
}

Vector<WeakPtr<SVGResourceElementClient>> SVGElement::referencingCSSClients() const
{
    if (!m_svgRareData)
        return { };
    return copyToVector(m_svgRareData->referencingCSSClients());
}

void SVGElement::addReferencingCSSClient(SVGResourceElementClient& client)
{
    if (CheckedPtr container = dynamicDowncast<RenderSVGResourceContainer>(this->renderer()))
        container->addReferencingCSSClient(protect(client.renderer()));
    ensureSVGRareData().addReferencingCSSClient(client);
}

void SVGElement::removeReferencingCSSClient(SVGResourceElementClient& client)
{
    if (!m_svgRareData)
        return;
    if (CheckedPtr container = dynamicDowncast<RenderSVGResourceContainer>(this->renderer()))
        container->removeReferencingCSSClient(protect(client.renderer()));
    ensureSVGRareData().removeReferencingCSSClient(client);
}

SVGElement* SVGElement::correspondingElement() const
{
    return m_svgRareData ? m_svgRareData->correspondingElement() : nullptr;
}

SVGUseElement* SVGElement::correspondingUseElement() const
{
    SUPPRESS_UNCOUNTED_LOCAL auto* root = containingShadowRoot();
    if (!root)
        return nullptr;
    if (root->mode() != ShadowRootMode::UserAgent)
        return nullptr;
    return dynamicDowncast<SVGUseElement>(root->host());
}

void SVGElement::setCorrespondingElement(SVGElement* correspondingElement)
{
    if (m_svgRareData) {
        if (RefPtr oldCorrespondingElement = m_svgRareData->correspondingElement())
            oldCorrespondingElement->m_svgRareData->removeInstance(*this);
    }
    if (m_svgRareData || correspondingElement)
        ensureSVGRareData().setCorrespondingElement(correspondingElement);
    if (correspondingElement)
        correspondingElement->ensureSVGRareData().addInstance(*this);
}

bool SVGElement::haveLoadedRequiredResources()
{
    for (Ref child : childrenOfType<SVGElement>(*this)) {
        if (!child->haveLoadedRequiredResources())
            return false;
    }
    return true;
}

bool SVGElement::addEventListener(const AtomString& eventType, Ref<EventListener>&& listener, const AddEventListenerOptions& options)
{
    // Add event listener to regular DOM element
    if (!Node::addEventListener(eventType, listener.copyRef(), options))
        return false;

    if (containingShadowRoot() || document().settings().svgUseIgnoresReferencedEventListenersEnabled())
        return true;

    // Add event listener to all shadow tree DOM element instances
    ASSERT(!instanceUpdatesBlocked());
    for (auto& instance : copyToVectorOf<Ref<SVGElement>>(instances())) {
        ASSERT(instance->correspondingElement() == this);
        ASSERT(instance->isInUserAgentShadowTree());
        bool result = instance->Node::addEventListener(eventType, listener.copyRef(), options);
        ASSERT_UNUSED(result, result);
    }

    return true;
}

bool SVGElement::removeEventListener(const AtomString& eventType, EventListener& listener, const EventListenerOptions& options)
{
    if (containingShadowRoot() || document().settings().svgUseIgnoresReferencedEventListenersEnabled())
        return Node::removeEventListener(eventType, listener, options);

    // EventTarget::removeEventListener creates a Ref around the given EventListener
    // object when creating a temporary RegisteredEventListener object used to look up the
    // event listener in a cache. If we want to be able to call removeEventListener() multiple
    // times on different nodes, we have to delay its immediate destruction, which would happen
    // after the first call below.
    Ref protectedListener { listener };

    // Remove event listener from regular DOM element
    if (!Node::removeEventListener(eventType, listener, options))
        return false;

    // Remove event listener from all shadow tree DOM element instances
    ASSERT(!instanceUpdatesBlocked());
    for (auto& instance : copyToVectorOf<Ref<SVGElement>>(instances())) {
        ASSERT(instance->correspondingElement() == this);
        ASSERT(instance->isInUserAgentShadowTree());

        if (instance->Node::removeEventListener(eventType, listener, options))
            continue;

        // This case can only be hit for event listeners created from markup
        ASSERT(JSEventListener::wasCreatedFromMarkup(listener));

        // If the event listener 'listener' has been created from markup and has been fired before
        // then JSLazyEventListener::parseCode() has been called and m_jsFunction of that listener
        // has been created (read: it's not 0 anymore). During shadow tree creation, the event
        // listener DOM attribute has been cloned, and another event listener has been setup in
        // the shadow tree. If that event listener has not been used yet, m_jsFunction is still 0,
        // and tryRemoveEventListener() above will fail. Work around that very rare problem.
        ASSERT(instance->eventTargetData());
        instance->eventTargetData()->eventListenerMap.removeFirstEventListenerCreatedFromMarkup(eventType);
    }

    return true;
}

static bool hasLoadListener(Element* element)
{
    if (element->hasEventListeners(eventNames().loadEvent))
        return true;

    for (CheckedPtr current = element->parentOrShadowHostElement(); current; current = current->parentOrShadowHostElement()) {
        if (current->hasCapturingEventListeners(eventNames().loadEvent))
            return true;
    }

    return false;
}

void SVGElement::sendLoadEventIfPossible()
{
    if (!isConnected() || !document().frame())
        return;

    if (!haveLoadedRequiredResources() || !hasLoadListener(this))
        return;

    dispatchEvent(Event::create(eventNames().loadEvent, Event::CanBubble::No, Event::IsCancelable::No));
}

void SVGElement::finishParsingChildren()
{
    StyledElement::finishParsingChildren();

    if (isOutermostSVGSVGElement())
        return;

    // Notify all the elements which have references to this element to rebuild their shadow and render
    // trees, e.g. a <use> element references a target element before this target element is defined.
    invalidateInstances();
}

NODELETE static inline bool isSVGLayerAwareElement(const SVGElement& element)
{
    using namespace ElementNames;

    switch (element.elementName()) {
    case SVG::a:
    case SVG::circle:
    case SVG::clipPath:
    case SVG::defs:
    case SVG::ellipse:
    case SVG::filter:
    case SVG::foreignObject:
    case SVG::g:
    case SVG::image:
    case SVG::line:
    case SVG::linearGradient:
    case SVG::marker:
    case SVG::mask:
    case SVG::path:
    case SVG::pattern:
    case SVG::polygon:
    case SVG::polyline:
    case SVG::radialGradient:
    case SVG::rect:
    case SVG::stop:
    case SVG::svg:
    case SVG::switch_:
    case SVG::symbol:
    case SVG::text:
    case SVG::textPath:
    case SVG::tref:
    case SVG::tspan:
    case SVG::use:
        return true;
    default:
        break;
    }
    return false;
}

bool SVGElement::childShouldCreateRenderer(const Node& child) const
{
    auto* svgChild = dynamicDowncast<SVGElement>(child);
    if (!svgChild)
        return false;

    // If the layer based SVG engine is enabled, all renderers that do not support the
    // RenderLayer aware layout / painting / hit-testing mode ('LBSE-mode') have to be skipped.
    // FIXME: [LBSE] Upstream support for all elements, and remove 'isSVGLayerAwareElement' check afterwards.
    if (document().settings().layerBasedSVGEngineEnabled() && !isSVGLayerAwareElement(*svgChild))
        return false;

    switch (svgChild->elementName()) {
    case ElementNames::SVG::textPath:
    case ElementNames::SVG::tref:
    case ElementNames::SVG::tspan:
        return false;
    default:
        break;
    }
    return svgChild->isValid();
}

void SVGElement::attributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason attributeModificationReason)
{
    StyledElement::attributeChanged(name, oldValue, newValue, attributeModificationReason);

    switch (name.nodeName()) {
    case AttributeNames::idAttr:
        protect(protect(document())->svgExtensions())->rebuildAllElementReferencesForTarget(*this);
        break;
    case AttributeNames::classAttr:
        m_className->setBaseValInternal(newValue);
        break;
    case AttributeNames::tabindexAttr:
        if (auto optionalTabIndex = parseHTMLInteger(newValue))
            setTabIndexExplicitly(optionalTabIndex.value());
        else
            setTabIndexExplicitly(std::nullopt);
        break;
    default:
        if (auto& eventName = HTMLElement::eventNameForEventHandlerAttribute(name); !eventName.isNull()) {
            setAttributeEventListener(eventName, name, newValue);
            // Replacing an existing handler does not go through addEventListener() or
            // removeEventListener(), so the instances would keep the old one.
            for (Ref instance : copyToVectorOf<Ref<SVGElement>>(instances()))
                instance->setAttributeEventListener(eventName, name, newValue);
        }
        break;
    }

    // Changes to the style attribute are processed lazily (see Element::getAttribute() and related methods),
    // so we don't want changes to the style attribute to result in extra work here except invalidateInstances().
    if (name == HTMLNames::styleAttr)
        invalidateInstances();
    else
        svgAttributeChanged(name);
}

void SVGElement::synchronizeAttribute(const QualifiedName& name)
{
    // If the value of the property has changed, serialize the new value to the attribute.
    if (auto value = propertyRegistry().synchronize(*this, name)) {
        // If the serialized value is empty and the attribute doesn't exist,
        // don't recreate it. This handles the case where the attribute was
        // explicitly removed after the list was emptied.
        if (value->isEmpty() && !hasAttribute(name))
            return;

        setSynchronizedLazyAttribute(name, AtomString { *value });
    }
}

void SVGElement::synchronizeAllAttributes()
{
    // SVGPropertyRegistry::synchronizeAllAttributes() returns the new values of
    // the properties which have changed but not committed yet.
    auto map = propertyRegistry().synchronizeAllAttributes(*this);
    for (const auto& entry : borrow(map))
        setSynchronizedLazyAttribute(entry.key, AtomString { entry.value });
}

void SVGElement::invalidateStyleForPresentationAttributeChangedWithoutNotification()
{
    // The attribute changes without Element::attributeChanged(), so nothing has invalidated selectors that depend on it.
    // FIXME: This covers only this element, not siblings or descendants (`rect[x="50"] + circle`). https://bugs.webkit.org/show_bug.cgi?id=333596
    if (elementData() && elementData()->presentationalHintStyleIsDirty())
        invalidateStyle();
}

void SVGElement::commitPropertyChange(SVGProperty* property)
{
    // We want to dirty the top-level property when a descendant changes. For example
    // a change in an SVGLength item in SVGLengthList should set the dirty flag on
    // SVGLengthList and not the SVGLength.
    property->setDirty();

    setAnimatedSVGAttributesAreDirty();
    auto attributeName = propertyRegistry().propertyAttributeName(*this, *property);
    svgAttributeChanged(attributeName);
    invalidateStyleForPresentationAttributeChangedWithoutNotification();
}

void SVGElement::commitPropertyChange(SVGAnimatedPropertyBase& animatedProperty)
{
    QualifiedName attributeName = propertyRegistry().animatedPropertyAttributeName(*this, animatedProperty);
    ASSERT(attributeName != nullQName());

    // A change in a style property, e.g SVGRectElement::x should be serialized to
    // the attribute immediately. Otherwise it is okay to be lazy in this regard.
    if (!propertyRegistry().isAnimatedStylePropertyAttribute(attributeName))
        propertyRegistry().setAnimatedPropertyDirty(*this, attributeName, animatedProperty);
    else {
        setSynchronizedLazyAttribute(attributeName, AtomString { animatedProperty.baseValAsString() });
        // A value the attribute refuses in markup is reset as in markup. The attribute keeps what
        // the script wrote, so this must come after the line above.
        // https://w3c.github.io/svgwg/svg2-draft/types.html#InvalidValues
        propertyRegistry().resetAnimatedPropertyBaseValIfOutOfRange(*this, attributeName);
    }

    setAnimatedSVGAttributesAreDirty();
    svgAttributeChanged(attributeName);
    invalidateStyleForPresentationAttributeChangedWithoutNotification();
}

bool SVGElement::isAnimatedPropertyAttribute(const QualifiedName& attributeName) const
{
    return propertyRegistry().isAnimatedPropertyAttribute(*this, attributeName);
}

bool SVGElement::isAnimatedAttribute(const QualifiedName& attributeName) const
{
    return SVGPropertyAnimatorFactory::isKnownAttribute(attributeName) || isAnimatedPropertyAttribute(attributeName);
}

bool SVGElement::isAnimatedStyleAttribute(const QualifiedName& attributeName) const
{
    return SVGPropertyAnimatorFactory::isKnownAttribute(attributeName) || propertyRegistry().isAnimatedStylePropertyAttribute(attributeName);
}

RefPtr<SVGAttributeAnimator> SVGElement::createAnimator(const QualifiedName& attributeName, AnimationMode animationMode, CalcMode calcMode, bool isAccumulated, bool isAdditive)
{
    // Property animator, e.g. "fill" or "fill-opacity".
    if (auto animator = propertyAnimatorFactory().createAnimator(attributeName, animationMode, calcMode, isAccumulated, isAdditive))
        return animator;

    // Animated property animator.
    RefPtr animator = propertyRegistry().createAnimator(*this, attributeName, animationMode, calcMode, isAccumulated, isAdditive);
    if (!animator)
        return animator;
    for (auto& instance : copyToVectorOf<Ref<SVGElement>>(instances()))
        instance->propertyRegistry().appendAnimatedInstance(instance, attributeName, *animator);
    return animator;
}

void SVGElement::animatorWillBeDeleted(const QualifiedName& attributeName)
{
    propertyAnimatorFactory().animatorWillBeDeleted(attributeName);
}

std::optional<Style::UnadjustedStyle> SVGElement::resolveCustomStyle(const Style::ResolutionContext& resolutionContext, const Style::ComputedStyle*)
{
    // If the element is in a <use> tree we get the style from the definition tree.
    if (RefPtr styleElement = this->correspondingElement()) {
        auto styleElementResolutionContext = resolutionContext;
        // Can't use the state since we are going to another part of the tree.
        styleElementResolutionContext.selectorMatchingState = nullptr;
        styleElementResolutionContext.isSVGUseTreeRoot = true;
        return styleElement->resolveStyle(styleElementResolutionContext);
    }

    return std::nullopt;
}

MutableStyleProperties* SVGElement::animatedSMILStyleProperties() const
{
    if (m_svgRareData)
        return m_svgRareData->animatedSMILStyleProperties();
    return nullptr;
}

MutableStyleProperties& SVGElement::ensureAnimatedSMILStyleProperties()
{
    return ensureSVGRareData().ensureAnimatedSMILStyleProperties();
}

void SVGElement::setUseOverrideComputedStyle(bool value)
{
    if (m_svgRareData)
        m_svgRareData->setUseOverrideComputedStyle(value);
}

inline const Style::ComputedStyle* SVGElementRareData::overrideComputedStyle(Element& element, const Style::ComputedStyle* parentStyle)
{
    if (!m_useOverrideComputedStyle)
        return nullptr;
    if (!m_overrideComputedStyle || m_needsOverrideComputedStyleUpdate) {
        // The style computed here contains no CSS Animations/Transitions or SMIL induced rules - this is needed to compute the "base value" for the SMIL animation sandwhich model.
        m_overrideComputedStyle = protect(element.styleResolver())->styleForElement(element, { parentStyle }, RuleMatchingBehavior::MatchAllRulesExcludingSMIL).style;
        m_needsOverrideComputedStyleUpdate = false;
    }
    ASSERT(m_overrideComputedStyle);
    return m_overrideComputedStyle.get();
}

const Style::ComputedStyle* SVGElement::computedStyle(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier)
{
    if (!m_svgRareData || !m_svgRareData->useOverrideComputedStyle())
        return Element::computedStyle(pseudoElementIdentifier);

    const Style::ComputedStyle* parentStyle = nullptr;
    if (auto* parent = parentOrShadowHostElement()) {
        if (auto renderer = parent->renderer())
            parentStyle = &renderer->style();
    }

    return m_svgRareData->overrideComputedStyle(*this, parentStyle);
}

ColorInterpolation SVGElement::colorInterpolation() const
{
    if (auto renderer = this->renderer())
        return renderer->style().colorInterpolationFilters();

    // Try to determine the property value from the computed style.
    if (auto value = Style::Extractor(const_cast<SVGElement*>(this)).propertyValue(CSSPropertyID::ColorInterpolationFilters, Style::Extractor::UpdateLayout::No))
        return fromCSSValue<ColorInterpolation>(*value);

    return ColorInterpolation::Auto;
}

QualifiedName SVGElement::animatableAttributeForName(const AtomString& localName)
{
    static NeverDestroyed animatableAttributes = [] {
        static constexpr std::array names {
            &HTMLNames::classAttr,
            &SVGNames::amplitudeAttr,
            &SVGNames::azimuthAttr,
            &SVGNames::baseFrequencyAttr,
            &SVGNames::biasAttr,
            &SVGNames::clipPathUnitsAttr,
            &SVGNames::cxAttr,
            &SVGNames::cyAttr,
            &SVGNames::diffuseConstantAttr,
            &SVGNames::divisorAttr,
            &SVGNames::dxAttr,
            &SVGNames::dyAttr,
            &SVGNames::edgeModeAttr,
            &SVGNames::elevationAttr,
            &SVGNames::exponentAttr,
            &SVGNames::filterUnitsAttr,
            &SVGNames::fxAttr,
            &SVGNames::fyAttr,
            &SVGNames::gradientTransformAttr,
            &SVGNames::gradientUnitsAttr,
            &SVGNames::heightAttr,
            &SVGNames::in2Attr,
            &SVGNames::inAttr,
            &SVGNames::interceptAttr,
            &SVGNames::k1Attr,
            &SVGNames::k2Attr,
            &SVGNames::k3Attr,
            &SVGNames::k4Attr,
            &SVGNames::kernelMatrixAttr,
            &SVGNames::kernelUnitLengthAttr,
            &SVGNames::lengthAdjustAttr,
            &SVGNames::limitingConeAngleAttr,
            &SVGNames::markerHeightAttr,
            &SVGNames::markerUnitsAttr,
            &SVGNames::markerWidthAttr,
            &SVGNames::maskContentUnitsAttr,
            &SVGNames::maskUnitsAttr,
            &SVGNames::methodAttr,
            &SVGNames::modeAttr,
            &SVGNames::numOctavesAttr,
            &SVGNames::offsetAttr,
            &SVGNames::operatorAttr,
            &SVGNames::orderAttr,
            &SVGNames::orientAttr,
            &SVGNames::pathLengthAttr,
            &SVGNames::patternContentUnitsAttr,
            &SVGNames::patternTransformAttr,
            &SVGNames::patternUnitsAttr,
            &SVGNames::pointsAtXAttr,
            &SVGNames::pointsAtYAttr,
            &SVGNames::pointsAtZAttr,
            &SVGNames::preserveAlphaAttr,
            &SVGNames::preserveAspectRatioAttr,
            &SVGNames::primitiveUnitsAttr,
            &SVGNames::radiusAttr,
            &SVGNames::rAttr,
            &SVGNames::refXAttr,
            &SVGNames::refYAttr,
            &SVGNames::resultAttr,
            &SVGNames::rotateAttr,
            &SVGNames::rxAttr,
            &SVGNames::ryAttr,
            &SVGNames::scaleAttr,
            &SVGNames::seedAttr,
            &SVGNames::slopeAttr,
            &SVGNames::spacingAttr,
            &SVGNames::specularConstantAttr,
            &SVGNames::specularExponentAttr,
            &SVGNames::spreadMethodAttr,
            &SVGNames::startOffsetAttr,
            &SVGNames::stdDeviationAttr,
            &SVGNames::stitchTilesAttr,
            &SVGNames::surfaceScaleAttr,
            &SVGNames::tableValuesAttr,
            &SVGNames::targetAttr,
            &SVGNames::targetXAttr,
            &SVGNames::targetYAttr,
            &SVGNames::transformAttr,
            &SVGNames::typeAttr,
            &SVGNames::valuesAttr,
            &SVGNames::viewBoxAttr,
            &SVGNames::widthAttr,
            &SVGNames::x1Attr,
            &SVGNames::x2Attr,
            &SVGNames::xAttr,
            &SVGNames::xChannelSelectorAttr,
            &SVGNames::y1Attr,
            &SVGNames::y2Attr,
            &SVGNames::yAttr,
            &SVGNames::yChannelSelectorAttr,
            &SVGNames::zAttr,
            &SVGNames::hrefAttr,
        };
        MemoryCompactLookupOnlyRobinHoodHashMap<AtomString, QualifiedName> map;
        for (auto& name : names) {
            bool isNewEntry = map.add(name->get().localName(), *name).isNewEntry;
            ASSERT_UNUSED(isNewEntry, isNewEntry);
        }
        return map;
    }();
    return animatableAttributes.get().get(localName);
}

#ifndef NDEBUG

bool SVGElement::isAnimatableAttribute(const QualifiedName& name) const
{
    if (animatableAttributeForName(name.localName()) == name)
        return !filterOutAnimatableAttribute(name);
    return false;
}

bool SVGElement::filterOutAnimatableAttribute(const QualifiedName&) const
{
    return false;
}

#endif

String SVGElement::title() const
{
    RefPtr page = document().page();
    if (!page)
        return String();

    // According to spec, for stand-alone SVG documents we should not return a title when
    // hovering over the rootmost SVG element (the first <title> element is the title of
    // the document, not a tooltip) so we instantly return.
    if (isOutermostSVGSVGElement() && page->topDocumentHasDocumentClass(DocumentClass::SVG))
        return String();
    RefPtr firstTitle = childrenOfType<SVGTitleElement>(*this).first();
    return firstTitle ? const_cast<SVGTitleElement&>(*firstTitle).innerText() : String();
}

bool SVGElement::rendererIsNeeded(const Style::ComputedStyle& style)
{
    // http://www.w3.org/TR/SVG/extend.html#PrivateData
    // Prevent anything other than SVG renderers from appearing in our render tree
    // Spec: SVG allows inclusion of elements from foreign namespaces anywhere
    // with the SVG content. In general, the SVG user agent will include the unknown
    // elements in the DOM but will otherwise ignore unknown elements.
    if (!parentOrShadowHostElement() || is<SVGElement>(*parentOrShadowHostElement()))
        return StyledElement::rendererIsNeeded(style);

    return false;
}

CSSPropertyID SVGElement::cssPropertyIdForSVGAttributeName(const QualifiedName& attrName) const
{
    // The 10 SVG2 geometry presentation attributes (cx, cy, r, rx, ry, x, y, width, height, d)
    // are element-restricted per https://w3c.github.io/svgwg/svg2-draft/geometry.html. The
    // applicability check is folded into the switch below: each geometry case returns its
    // CSS property only when *this is one of the owning element types, otherwise
    // CSSPropertyID::Invalid. Doing this inline rather than via a virtual override keeps this
    // mapping non-virtual on the attribute fast path; bug 313380.
    if (!attrName.namespaceURI().isNull())
        return CSSPropertyID::Invalid;

    auto supportsXY = [&] {
        return is<SVGForeignObjectElement>(*this) || is<SVGImageElement>(*this) || is<SVGRectElement>(*this)
            || is<SVGSVGElement>(*this) || is<SVGSymbolElement>(*this) || is<SVGUseElement>(*this);
    };
    auto supportsWidthHeight = [&] {
        if (is<SVGForeignObjectElement>(*this) || is<SVGImageElement>(*this) || is<SVGRectElement>(*this))
            return true;
        auto* svg = dynamicDowncast<SVGSVGElement>(*this);
        return svg && svg->isOutermostSVGSVGElement();
    };

    switch (attrName.nodeName()) {
    case AttributeNames::alignment_baselineAttr:
        return CSSPropertyID::AlignmentBaseline;
    case AttributeNames::baseline_shiftAttr:
        return CSSPropertyID::BaselineShift;
    case AttributeNames::buffered_renderingAttr:
        return CSSPropertyID::BufferedRendering;
    case AttributeNames::clipAttr:
        return CSSPropertyID::Clip;
    case AttributeNames::clip_pathAttr:
        return CSSPropertyID::ClipPath;
    case AttributeNames::clip_ruleAttr:
        return CSSPropertyID::ClipRule;
    case AttributeNames::colorAttr:
        return CSSPropertyID::Color;
    case AttributeNames::color_interpolationAttr:
        return CSSPropertyID::ColorInterpolation;
    case AttributeNames::color_interpolation_filtersAttr:
        return CSSPropertyID::ColorInterpolationFilters;
    case AttributeNames::cursorAttr:
        return CSSPropertyID::Cursor;
    case AttributeNames::cxAttr:
        return is<SVGCircleElement>(*this) || is<SVGEllipseElement>(*this) ? CSSPropertyID::Cx : CSSPropertyID::Invalid;
    case AttributeNames::cyAttr:
        return is<SVGCircleElement>(*this) || is<SVGEllipseElement>(*this) ? CSSPropertyID::Cy : CSSPropertyID::Invalid;
    case AttributeNames::dAttr:
        return is<SVGPathElement>(*this) && document().settings().cssDPropertyEnabled() ? CSSPropertyID::D : CSSPropertyID::Invalid;
    case AttributeNames::directionAttr:
        return CSSPropertyID::Direction;
    case AttributeNames::displayAttr:
        return CSSPropertyID::Display;
    case AttributeNames::dominant_baselineAttr:
        return CSSPropertyID::DominantBaseline;
    case AttributeNames::fillAttr:
        return CSSPropertyID::Fill;
    case AttributeNames::fill_opacityAttr:
        return CSSPropertyID::FillOpacity;
    case AttributeNames::fill_ruleAttr:
        return CSSPropertyID::FillRule;
    case AttributeNames::filterAttr:
        return CSSPropertyID::Filter;
    case AttributeNames::flood_colorAttr:
        return CSSPropertyID::FloodColor;
    case AttributeNames::flood_opacityAttr:
        return CSSPropertyID::FloodOpacity;
    case AttributeNames::font_familyAttr:
        return CSSPropertyID::FontFamily;
    case AttributeNames::font_sizeAttr:
        return CSSPropertyID::FontSize;
    case AttributeNames::font_size_adjustAttr:
        return CSSPropertyID::FontSizeAdjust;
    case AttributeNames::font_stretchAttr:
    case AttributeNames::font_widthAttr:
        return CSSPropertyID::FontWidth;
    case AttributeNames::font_styleAttr:
        return CSSPropertyID::FontStyle;
    case AttributeNames::font_variantAttr:
        return CSSPropertyID::FontVariant;
    case AttributeNames::font_weightAttr:
        return CSSPropertyID::FontWeight;
    case AttributeNames::glyph_orientation_verticalAttr:
        return CSSPropertyID::GlyphOrientationVertical;
    case AttributeNames::heightAttr:
        return supportsWidthHeight() ? CSSPropertyID::Height : CSSPropertyID::Invalid;
    case AttributeNames::image_renderingAttr:
        return CSSPropertyID::ImageRendering;
    case AttributeNames::letter_spacingAttr:
        return CSSPropertyID::LetterSpacing;
    case AttributeNames::lighting_colorAttr:
        return CSSPropertyID::LightingColor;
    case AttributeNames::marker_endAttr:
        return CSSPropertyID::MarkerEnd;
    case AttributeNames::marker_midAttr:
        return CSSPropertyID::MarkerMid;
    case AttributeNames::marker_startAttr:
        return CSSPropertyID::MarkerStart;
    case AttributeNames::maskAttr:
        return CSSPropertyID::Mask;
    case AttributeNames::mask_typeAttr:
        return CSSPropertyID::MaskType;
    case AttributeNames::opacityAttr:
        return CSSPropertyID::Opacity;
    case AttributeNames::overflowAttr:
        return CSSPropertyID::Overflow;
    case AttributeNames::paint_orderAttr:
        return CSSPropertyID::PaintOrder;
    case AttributeNames::pointer_eventsAttr:
        return CSSPropertyID::PointerEvents;
    case AttributeNames::rAttr:
        return is<SVGCircleElement>(*this) ? CSSPropertyID::R : CSSPropertyID::Invalid;
    case AttributeNames::rxAttr:
        return is<SVGEllipseElement>(*this) || is<SVGRectElement>(*this) ? CSSPropertyID::Rx : CSSPropertyID::Invalid;
    case AttributeNames::ryAttr:
        return is<SVGEllipseElement>(*this) || is<SVGRectElement>(*this) ? CSSPropertyID::Ry : CSSPropertyID::Invalid;
    case AttributeNames::shape_renderingAttr:
        return CSSPropertyID::ShapeRendering;
    case AttributeNames::stop_colorAttr:
        return CSSPropertyID::StopColor;
    case AttributeNames::stop_opacityAttr:
        return CSSPropertyID::StopOpacity;
    case AttributeNames::strokeAttr:
        return CSSPropertyID::Stroke;
    case AttributeNames::stroke_dasharrayAttr:
        return CSSPropertyID::StrokeDasharray;
    case AttributeNames::stroke_dashoffsetAttr:
        return CSSPropertyID::StrokeDashoffset;
    case AttributeNames::stroke_linecapAttr:
        return CSSPropertyID::StrokeLinecap;
    case AttributeNames::stroke_linejoinAttr:
        return CSSPropertyID::StrokeLinejoin;
    case AttributeNames::stroke_miterlimitAttr:
        return CSSPropertyID::StrokeMiterlimit;
    case AttributeNames::stroke_opacityAttr:
        return CSSPropertyID::StrokeOpacity;
    case AttributeNames::stroke_widthAttr:
        return CSSPropertyID::StrokeWidth;
    case AttributeNames::text_anchorAttr:
        return CSSPropertyID::TextAnchor;
    case AttributeNames::text_decorationAttr:
        return CSSPropertyID::TextDecoration;
    case AttributeNames::text_overflowAttr:
        return CSSPropertyID::TextOverflow;
    case AttributeNames::text_renderingAttr:
        return CSSPropertyID::TextRendering;
    case AttributeNames::unicode_bidiAttr:
        return CSSPropertyID::UnicodeBidi;
    case AttributeNames::vector_effectAttr:
        return CSSPropertyID::VectorEffect;
    case AttributeNames::visibilityAttr:
        return CSSPropertyID::Visibility;
    case AttributeNames::widthAttr:
        return supportsWidthHeight() ? CSSPropertyID::Width : CSSPropertyID::Invalid;
    case AttributeNames::word_spacingAttr:
        return CSSPropertyID::WordSpacing;
    case AttributeNames::writing_modeAttr:
        return CSSPropertyID::WritingMode;
    case AttributeNames::xAttr:
        return supportsXY() ? CSSPropertyID::X : CSSPropertyID::Invalid;
    case AttributeNames::yAttr:
        return supportsXY() ? CSSPropertyID::Y : CSSPropertyID::Invalid;
    case AttributeNames::transform_originAttr:
        return CSSPropertyID::TransformOrigin;
    default:
        break;
    }

    return CSSPropertyID::Invalid;
}

bool SVGElement::hasPresentationalHintsForAttribute(const QualifiedName& name) const
{
    if (cssPropertyIdForSVGAttributeName(name) != CSSPropertyID::Invalid)
        return true;
    if (name.matches(XMLNames::langAttr) || name.matches(HTMLNames::langAttr))
        return true;
    return StyledElement::hasPresentationalHintsForAttribute(name);
}

bool SVGElement::hasIndependentPresentationalHintForAttribute(const QualifiedName& name) const
{
    auto propertyID = cssPropertyIdForSVGAttributeName(name);
    if (propertyID == CSSPropertyID::Invalid || isShorthand(propertyID))
        return false;
    // font-stretch and font-width map to the same property, and the later attribute wins.
    return propertyID != CSSPropertyID::FontWidth;
}

static void addPropertyToPresentationalHintStyleUsingCache(Document& document, MutableStyleProperties& style, CSSPropertyID propertyID, const AtomString& value)
{
    if (value.isEmpty() || style.cssParserMode() != SVGAttributeMode || !isLonghand(propertyID)) {
        style.setProperty(propertyID, value.string(), document.cssParserContext());
        return;
    }

    CheckedRef svgExtensions = document.svgExtensions();
    if (auto cachedValue = svgExtensions->cachedPresentationalHintValue(propertyID, value)) {
        if (RefPtr parsedValue = WTF::move(*cachedValue))
            style.addParsedProperty(CSSProperty(propertyID, parsedValue.releaseNonNull()));
        return;
    }

    bool didFailParsing = true;
    style.setProperty(propertyID, value.string(), document.cssParserContext(), IsImportant::No, &didFailParsing);

    RefPtr<CSSValue> parsedValue;
    if (!didFailParsing) {
        parsedValue = style.getPropertyCSSValue(propertyID);
        ASSERT(parsedValue);
    }
    svgExtensions->cachePresentationalHintValue(propertyID, value, WTF::move(parsedValue));
}

void SVGElement::collectPresentationalHintsForAttribute(const QualifiedName& name, const AtomString& value, MutableStyleProperties& style)
{
    CSSPropertyID propertyID = cssPropertyIdForSVGAttributeName(name);
    if (propertyID != CSSPropertyID::Invalid)
        addPropertyToPresentationalHintStyleUsingCache(protect(document()), style, propertyID, value);
    else if (name.matches(XMLNames::langAttr) || (name.matches(HTMLNames::langAttr) && !hasAttributeWithoutSynchronization(XMLNames::langAttr)))
        mapLanguageAttributeToLocale(value, style);
}

void SVGElement::updateSVGRendererForElementChange(Style::SVGRendererUpdateType kind)
{
    Ref<Document> document = this->document();
    document->updateSVGRenderer(*this, kind);
}

void SVGElement::svgAttributeChanged(const QualifiedName& attrName)
{
    CSSPropertyID propertyID = cssPropertyIdForSVGAttributeName(attrName);
    if (propertyID != CSSPropertyID::Invalid) {
        invalidateInstances();
        return;
    }

    if (attrName == HTMLNames::classAttr) {
        classAttributeChanged(className(), AttributeModificationReason::Directly);
        invalidateInstances();
        return;
    }

    if (attrName == HTMLNames::idAttr) {
        // Notify resources about id changes, this is important as we cache resources by id in SVGDocumentExtensions
        if (CheckedPtr container = dynamicDowncast<LegacyRenderSVGResourceContainer>(renderer()))
            container->idChanged();
        else if (CheckedPtr container = dynamicDowncast<RenderSVGResourceContainer>(renderer()))
            container->idChanged();
        if (isConnected())
            buildPendingResourcesIfNeeded();
        invalidateInstances();
        return;
    }
}

Node::NeedsPostConnectionSteps SVGElement::insertionSteps(InsertionType insertionType, ContainerNode& parentOfInsertedTree)
{
    StyledElement::insertionSteps(insertionType, parentOfInsertedTree);

    m_isInSVGResourceContainer = TriState::Indeterminate;

    if (!m_hasInitializedRelativeLengthsState)
        updateRelativeLengthsInformation();
    else if (RefPtr parentElement = dynamicDowncast<SVGElement>(parentNode()); parentElement && &parentOfInsertedTree == parentNode())
        parentElement->updateRelativeLengthsInformationForChild(hasRelativeLengths(), *this);

    hideNonce();

    if (needsPendingResourceHandling() && insertionType.connectedToDocument && !isInShadowTree()) {
        if (protect(treeScopeForSVGReferences())->isIdOfPendingSVGResource(getIdAttribute()))
            return NeedsPostConnectionSteps::Yes;
    }

    return NeedsPostConnectionSteps::No;
}

void SVGElement::postConnectionSteps()
{
    buildPendingResourcesIfNeeded();
}

bool SVGElement::isResourceContainerTagName(const QualifiedName& tagName)
{
    if (tagName.namespaceURI() != SVGNames::svgNamespaceURI)
        return false;

    static NeverDestroyed resourceContainerLocalNames = MemoryCompactLookupOnlyRobinHoodHashSet<AtomString> {
        SVGNames::clipPathTag->localName(),
        SVGNames::filterTag->localName(),
        SVGNames::linearGradientTag->localName(),
        SVGNames::markerTag->localName(),
        SVGNames::maskTag->localName(),
        SVGNames::patternTag->localName(),
        SVGNames::radialGradientTag->localName(),
    };
    return resourceContainerLocalNames.get().contains(tagName.localName());
}

bool SVGElement::isInSVGResourceContainer() const
{
    if (m_isInSVGResourceContainer == TriState::Indeterminate) {
        bool result = false;
        // Walk composed-tree element ancestors (crosses shadow boundaries for <use> and
        // HTML inside <foreignObject>). Stop at the first SVG ancestor and reuse its cached
        // answer, so repeated calls become O(1) once the ancestor cache is populated.
        for (RefPtr<Element> ancestor = parentElementInComposedTree(); ancestor; ancestor = ancestor->parentElementInComposedTree()) {
            RefPtr svgAncestor = dynamicDowncast<SVGElement>(ancestor.get());
            if (!svgAncestor)
                continue;
            result = isResourceContainerTagName(svgAncestor->tagQName()) || svgAncestor->isInSVGResourceContainer();
            break;
        }
        m_isInSVGResourceContainer = triState(result);
    }
    return m_isInSVGResourceContainer == TriState::True;
}

void SVGElement::buildPendingResourcesIfNeeded()
{
    if (!needsPendingResourceHandling() || !isConnected() || isInShadowTree())
        return;

    Ref treeScope = treeScopeForSVGReferences();
    auto resourceId = getIdAttribute();
    if (!treeScope->isIdOfPendingSVGResource(resourceId))
        return;

    treeScope->markPendingSVGResourcesForRemoval(resourceId);

    // Rebuild pending resources for each client of a pending resource that is being removed.
    while (RefPtr clientElement = treeScope->takeElementFromPendingSVGResourcesForRemovalMap(resourceId)) {
        ASSERT(clientElement->hasPendingResources());
        if (clientElement->hasPendingResources()) {
            clientElement->buildPendingResource();
            if (CheckedPtr renderer = clientElement->renderer()) {
                for (CheckedRef ancestor : ancestorsOfType<LegacyRenderSVGResourceContainer>(*renderer))
                    ancestor->markAllClientsForRepaint();
            }
            treeScope->clearHasPendingSVGResourcesIfPossible(*clientElement);
        }
    }
}

void SVGElement::childrenChanged(const ChildChange& change)
{
    StyledElement::childrenChanged(change);

    if (change.source == ChildChange::Source::Parser)
        return;
    invalidateInstances();
}

bool SVGElement::instanceUpdatesBlocked() const
{
    return m_svgRareData && m_svgRareData->instanceUpdatesBlocked();
}

void SVGElement::setInstanceUpdatesBlocked(bool value)
{
    // Catch any callers that calls setInstanceUpdatesBlocked(true) twice in a row.
    // That probably indicates nested use of InstanceUpdateBlocker and a bug.
    ASSERT(!value || !instanceUpdatesBlocked());

    if (m_svgRareData)
        m_svgRareData->setInstanceUpdatesBlocked(value);
}

AffineTransform SVGElement::localCoordinateSpaceTransform(CTMScope) const
{
    // To be overridden by SVGGraphicsElement (or as special case SVGTextElement and SVGPatternElement)
    return AffineTransform();
}

void SVGElement::updateRelativeLengthsInformation()
{
    m_hasInitializedRelativeLengthsState = true;
    m_selfHasRelativeLengths = selfHasRelativeLengths();
    if (RefPtr parent = dynamicDowncast<SVGElement>(parentNode()))
        parent->updateRelativeLengthsInformationForChild(hasRelativeLengths(), *this);
}

void SVGElement::updateRelativeLengthsInformationForChild(bool hasRelativeLengths, SVGElement& element)
{
    ASSERT(element.parentNode() == this || (!hasRelativeLengths && !element.parentNode()));
    bool notifyParent = false;
    if (hasRelativeLengths) {
        m_childElementsWithRelativeLengths.add(element);
        notifyParent = !m_hasRegisteredWithParentForRelativeLengths;
    } else {
        m_childElementsWithRelativeLengths.remove(element);
        notifyParent = m_childElementsWithRelativeLengths.computeIsEmpty() && m_hasRegisteredWithParentForRelativeLengths;
    }

    if (!notifyParent)
        return;

    if (RefPtr parent = dynamicDowncast<SVGElement>(parentNode())) {
        m_hasRegisteredWithParentForRelativeLengths = hasRelativeLengths;
        parent->updateRelativeLengthsInformationForChild(hasRelativeLengths, *this);
    }
}

bool SVGElement::accessKeyAction(bool sendMouseEvents)
{
    return dispatchSimulatedClick(0, sendMouseEvents ? SendMouseUpDownEvents : SendNoEvents);
}

void SVGElement::invalidateInstances()
{
    if (instanceUpdatesBlocked())
        return;

    for (auto& instance : copyToVectorOf<Ref<SVGElement>>(instances())) {
        if (RefPtr useElement = instance->correspondingUseElement())
            useElement->invalidateShadowTree();
        instance->setCorrespondingElement(nullptr);
    }
}

SVGConditionalProcessingAttributes& SVGElement::conditionalProcessingAttributes()
{
    return ensureSVGRareData().conditionalProcessingAttributes(*this);
}

SVGConditionalProcessingAttributes* SVGElement::conditionalProcessingAttributesIfExists() const
{
    if (!m_svgRareData)
        return nullptr;
    return m_svgRareData->conditionalProcessingAttributesIfExists();
}

bool SVGElement::hasAssociatedSVGLayoutBox() const
{
    if (!renderer())
        return false;

    // Legacy SVG engine specific condition.
    if (renderer()->isLegacyRenderSVGRoot())
        return false;

    // LBSE specific condition.
    if (document().settings().layerBasedSVGEngineEnabled())
        return false;

    return true;
}

}
