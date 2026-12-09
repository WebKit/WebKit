/*
 * Copyright (C) 2004, 2005, 2008 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2004, 2005, 2007 Rob Buis <buis@kde.org>
 * Copyright (C) 2007 Eric Seidel <eric@webkit.org>
 * Copyright (C) 2010-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2016 Google Inc. All rights reserved.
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
#include "SVGAElement.h"

#include "AnchorElementFunctions.h"
#include "DOMTokenList.h"
#include "Document.h"
#include "EventHandler.h"
#include "FrameLoader.h"
#include "FrameLoaderTypes.h"
#include "HTMLAnchorElement.h"
#include "JSSVGAElement.h"
#include "KeyboardEvent.h"
#include "LegacyRenderSVGTransformableContainer.h"
#include "LocalFrame.h"
#include "MouseEvent.h"
#include "RenderObjectInlines.h"
#include "RenderSVGInline.h"
#include "RenderSVGTransformableContainer.h"
#include "ResourceRequest.h"
#include "SVGElementInlines.h"
#include "SVGElementTypeHelpers.h"
#include "SVGNames.h"
#include "SVGSMILElement.h"
#include "Settings.h"
#include "TrustedScriptURL.h"
#include "XLinkNames.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WEBCORE_MAKE_NODE_ALLOCATED_IMPL(SVGAElement);

inline SVGAElement::SVGAElement(const QualifiedName& tagName, Document& document)
    : SVGGraphicsElement(tagName, document, PropertyRegistry::singleton())
    , SVGURIReference(this)
{
    ASSERT(hasTagName(SVGNames::aTag));

    static bool didRegistration = false;
    if (!didRegistration) [[unlikely]] {
        didRegistration = true;
        PropertyRegistry::registerProperty<SVGNames::targetAttr, &SVGAElement::m_target>();
    }
}

SVGAElement::~SVGAElement() = default;

SVGAElement& SVGAElement::create(const QualifiedName& tagName, Document& document)
{
    return *new SVGAElement(tagName, document);
}

String SVGAElement::title() const
{
    // If the xlink:title is set (non-empty string), use it.
    const AtomString& title = attributeWithoutSynchronization(XLinkNames::titleAttr);
    if (!title.isEmpty())
        return title;

    // Otherwise, use the title of this element.
    return SVGElement::title();
}

void SVGAElement::attributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason attributeModificationReason)
{
    if (name == SVGNames::targetAttr) {
        Ref { m_target }->setBaseValInternal(newValue);
    } else if (name == SVGNames::relAttr) {
        m_linkRelations = relationsForRelAttribute(newValue);
        if (m_relList)
            m_relList->associatedAttributeValueChanged();
    }

    SVGURIReference::parseAttribute(name, newValue);
    SVGGraphicsElement::attributeChanged(name, oldValue, newValue, attributeModificationReason);
}

void SVGAElement::svgAttributeChanged(const QualifiedName& attrName)
{
    if (SVGURIReference::isKnownAttribute(attrName)) {
        InstanceInvalidationGuard guard(*this);
        setIsLink(!href().isNull() && !shouldProhibitLinks(this));
        return;
    }

    if (attrName == SVGNames::targetAttr) {
        InstanceInvalidationGuard guard(*this);
        return;
    }

    SVGGraphicsElement::svgAttributeChanged(attrName);
}

RenderPtr<RenderElement> SVGAElement::createElementRenderer(UniqueRef<Style::ComputedStyle>&& style, const RenderTreePosition&)
{
    GCKeepAlivePtr svgParent = dynamicDowncast<SVGElement>(parentNode());
    if (svgParent && svgParent->isTextContent())
        return createRenderer<RenderSVGInline>(RenderObject::Type::SVGInline, *this, WTF::move(style));

    if (document().settings().layerBasedSVGEngineEnabled())
        return createRenderer<RenderSVGTransformableContainer>(*this, WTF::move(style));

    return createRenderer<LegacyRenderSVGTransformableContainer>(*this, WTF::move(style));
}

void SVGAElement::defaultEventHandler(Event& event)
{
    if (isLink()) {
        if (focused() && KeyboardEvent::isEnterKeyKeydownEvent(event)) {
            event.setDefaultHandled();
            dispatchSimulatedClick(&event);
            return;
        }

        if (MouseEvent::canTriggerActivationBehavior(event)) {
            auto url = href().trim(isASCIIWhitespace);

            if (url[0] == '#') {
                if (RefPtr targetElement = dynamicDowncast<SVGSMILElement>(protect(treeScope())->getElementById(url.substringSharingImpl(1)))) {
                    targetElement->beginByLinkActivation();
                    event.setDefaultHandled();
                    return;
                }
            }

            GCKeepAliveRef document = this->document();
            URL completedURL = document->encodingParseURL(url);

            auto downloadAttribute = parseDownloadAttribute(*this, completedURL, SVGNames::downloadAttr);

            auto target = this->target();
            if (target.isEmpty() && attributeWithoutSynchronization(XLinkNames::showAttr) == "new"_s)
                target = blankTargetFrameName();
            event.setDefaultHandled();

            auto referrerPolicy = effectiveReferrerPolicy(m_linkRelations, this->referrerPolicy());
            navigateHyperlink(*this, event, completedURL, target, m_linkRelations, referrerPolicy, downloadAttribute);
            return;
        }
    }

    SVGGraphicsElement::defaultEventHandler(event);
}

int SVGAElement::defaultTabIndex() const
{
    return 0;
}

bool SVGAElement::supportsFocus() const
{
    if (hasEditableStyle())
        return SVGGraphicsElement::supportsFocus();
    // If not a link we should still be able to focus the element if it has a tabIndex.
    return isLink() || SVGGraphicsElement::supportsFocus();
}

bool SVGAElement::isURLAttribute(const Attribute& attribute) const
{
    return SVGURIReference::isKnownAttribute(attribute.name()) || SVGGraphicsElement::isURLAttribute(attribute);
}

bool SVGAElement::isMouseFocusable() const
{
    // Links are focusable by default, but only allow links with tabindex or contenteditable to be mouse focusable.
    // https://bugs.webkit.org/show_bug.cgi?id=26856
    if (isLink())
        return Element::supportsFocus();
    
    return SVGElement::isMouseFocusable();
}

bool SVGAElement::isKeyboardFocusable(const FocusEventData& focusEventData) const
{
    if (!isFocusable())
        return false;

    // Anchor is keyboard focusable if the base element supports focus.
    if (Element::supportsFocus())
        return SVGElement::isKeyboardFocusable(focusEventData);

    RefPtr frame = document().frame();
    if (!frame)
        return false;

    if (isLink() && !frame->eventHandler().tabsToLinks(focusEventData))
        return false;

    return SVGElement::isKeyboardFocusable(focusEventData);
}

bool SVGAElement::canStartSelection() const
{
    if (!isLink())
        return SVGElement::canStartSelection();

    return hasEditableStyle();
}

bool SVGAElement::childShouldCreateRenderer(const Node& child) const
{
    // http://www.w3.org/2003/01/REC-SVG11-20030114-errata#linking-text-environment
    // The 'a' element may contain any element that its parent may contain, except itself.
    if (child.hasTagName(SVGNames::aTag))
        return false;

    if (parentElement() && parentElement()->isSVGElement())
        return parentElement()->childShouldCreateRenderer(child);

    return SVGElement::childShouldCreateRenderer(child);
}

bool SVGAElement::willRespondToMouseClickEventsWithEditability(Editability editability) const
{ 
    return isLink() || SVGGraphicsElement::willRespondToMouseClickEventsWithEditability(editability); 
}

SharedStringHash SVGAElement::visitedLinkHash() const
{
    ASSERT(isLink());
    if (!m_storedVisitedLinkHash)
        m_storedVisitedLinkHash = computeVisitedLinkHash(document().baseURL(), getAttribute(SVGNames::hrefAttr, XLinkNames::hrefAttr));
    return *m_storedVisitedLinkHash;
}

// https://w3c.github.io/svgwg/svg2-draft/linking.html#InterfaceSVGAElement
URL SVGAElement::fullURL() const
{
    return document().encodingParseURL(hrefAnimated().baseVal());
}

void SVGAElement::setFullURL(const URL& fullURL)
{
    protect(hrefAnimated())->setBaseVal(fullURL.string());
}

DOMTokenList& SVGAElement::relList()
{
    if (!m_relList) {
        m_relList.set(*this, DOMTokenList::create(*this, SVGNames::relAttr, isSupportedRelToken));
    }
    return *m_relList;
}

String SVGAElement::referrerPolicyForBindings() const
{
    return referrerPolicyToString(referrerPolicy());
}

ReferrerPolicy SVGAElement::referrerPolicy() const
{
    return parseReferrerPolicy(attributeWithoutSynchronization(SVGNames::referrerpolicyAttr), ReferrerPolicySource::ReferrerPolicyAttribute).value_or(ReferrerPolicy::EmptyString);
}

template<typename Visitor>
void SVGAElement::visitGCMembers(Visitor& visitor) const
{
    SVGGraphicsElement::visitGCMembers(visitor);
    m_relList.visit(visitor, *this);
}

template void SVGAElement::visitGCMembers(JSC::AbstractSlotVisitor&) const;
template void SVGAElement::visitGCMembers(JSC::SlotVisitor&) const;

} // namespace WebCore
