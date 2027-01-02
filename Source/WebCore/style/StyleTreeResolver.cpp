/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2001 Peter Kelly (pmk@post.com)
 *           (C) 2001 Dirk Mueller (mueller@kde.org)
 *           (C) 2007 David Smith (catfish.man@gmail.com)
 * Copyright (C) 2004-2026 Apple Inc. All rights reserved.
 *           (C) 2007 Eric Seidel (eric@webkit.org)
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
#include "StyleTreeResolver.h"

#include "AXObjectCache.h"
#include "AnchorPositionEvaluator.h"
#include "AnimationTimelinesController.h"
#include "AnimationTriggersController.h"
#include "CSSFontSelector.h"
#include "CSSPositionTryRule.h"
#include "CSSSerializationContext.h"
#include "ComposedTreeAncestorIterator.h"
#include "ComposedTreeIterator.h"
#include "Document.h"
#include "DocumentPage.h"
#include "DocumentQuirks.h"
#include "DocumentView.h"
#include "EventTarget.h"
#include "HTMLAreaElement.h"
#include "HTMLBodyElement.h"
#include "HTMLDataListElement.h"
#include "HTMLInputElement.h"
#include "HTMLMeterElement.h"
#include "HTMLNames.h"
#include "HTMLProgressElement.h"
#include "HTMLSelectElement.h"
#include "HTMLSlotElement.h"
#include "KeyframeEffectStack.h"
#include "LoaderStrategy.h"
#include "LocalFrame.h"
#include "MatchResultCache.h"
#include "NodeInlinesLight.h"
#include "NodeRenderStyle.h"
#include "Page.h"
#include "PlatformStrategies.h"
#include "PositionTryOrder.h"
#include "PositionedLayoutConstraints.h"
#include "RenderBoxInlines.h"
#include "RenderElement.h"
#include "RenderText.h"
#include "RenderView.h"
#include "ResolvedStyle.h"
#include "ScriptDisallowedScope.h"
#include "SelectPopoverElement.h"
#include "Settings.h"
#include "ShadowRoot.h"
#include "StyleAdjuster.h"
#include "StyleBuilder.h"
#include "StyleComputedStyle+SettersInlines.h"
#include "StyleDocumentScope.h"
#include "StyleFontSizeFunctions.h"
#include "StyleOriginatedTimelinesController.h"
#include "StylePositionTryFallbackTactic.h"
#include "StyleResolver.h"
#include "StyleTreeResolverInlines.h"
#include "SVGElement.h"
#include "Text.h"
#include "TypedElementDescendantIteratorInlines.h"
#include "ViewTransition.h"
#include "WebAnimationTypes.h"
#include "WebAnimationUtilities.h"
#include <ranges>

namespace WebCore::Style {

DEFINE_ALLOCATOR_WITH_HEAP_IDENTIFIER(TreeResolverScope);

TreeResolver::TreeResolver(Document& document, std::unique_ptr<Update> update)
    : m_document(document)
    , m_maximumNestedInlineFormattingContextCount(document.settings().maximumNestedInlineFormattingContextCount())
    , m_update(WTF::move(update))
{
}

TreeResolver::~TreeResolver()
{
    m_document->styleScope().setQueryContainersWithUnresolvedDescendants({ });
    m_document->styleScope().updateAnchorPositioningStateAfterStyleResolution();
}

TreeResolver::Scope::Scope(Document& document, Update& update)
    : resolver(document.styleScope().resolver())
{
    document.setIsResolvingTreeStyle(true);

    // Ensure all shadow tree resolvers exist so their construction doesn't depend on traversal.
    ScriptDisallowedScope::InMainThread scriptDisallowedScope;
    for (Ref shadowRoot : document.inDocumentShadowRoots()) {
        protect(const_cast<ShadowRoot&>(shadowRoot.get()).styleScope())->resolver();
    }

    selectorMatchingState.containerQueryEvaluationState.styleUpdate = &update;
}

TreeResolver::Scope::Scope(ShadowRoot& shadowRoot, Scope& enclosingScope)
    : resolver(protect(shadowRoot.styleScope())->resolver())
    , shadowRoot(&shadowRoot)
    , enclosingScope(&enclosingScope)
{
    selectorMatchingState.containerQueryEvaluationState = enclosingScope.selectorMatchingState.containerQueryEvaluationState;
}

TreeResolver::Scope::~Scope()
{
    if (!shadowRoot)
        resolver->document().setIsResolvingTreeStyle(false);
}

TreeResolver::Parent::Parent(Document& document)
    : element(nullptr)
    , style(*document.initialContainingBlockStyle())
{
}

TreeResolver::Parent::Parent(Element& element, const Style::ComputedStyle& style, OptionSet<Change> changes, DescendantsToResolve descendantsToResolve, IsInDisplayNoneTree isInDisplayNoneTree)
    : element(&element)
    , style(style)
    , changes(changes)
    , descendantsToResolve(descendantsToResolve)
    , isInDisplayNoneTree(isInDisplayNoneTree)
{
}

void TreeResolver::pushScope(ShadowRoot& shadowRoot)
{
    m_scopeStack.append(adoptRef(*new Scope(shadowRoot, protect(scope()))));
}

void TreeResolver::pushEnclosingScope()
{
    ASSERT(scope().enclosingScope);
    Ref shadowScope = scope();
    Ref enclosingScope = *shadowScope->enclosingScope;
    m_scopeStack.append(enclosingScope.copyRef());

    // Descendants of slotted elements are resolved in the enclosing scope, but their flat tree ancestors
    // include the size query containers of the shadow tree. Hand those over until the slot is popped.
    enclosingScope->selectorMatchingState.containerQueryEvaluationState.sizeQueryContainers.swap(shadowScope->selectorMatchingState.containerQueryEvaluationState.sizeQueryContainers);
}

void TreeResolver::popEnclosingScope()
{
    Ref enclosingScope = scope();
    popScope();
    ASSERT(scope().enclosingScope == enclosingScope.ptr());
    enclosingScope->selectorMatchingState.containerQueryEvaluationState.sizeQueryContainers.swap(scope().selectorMatchingState.containerQueryEvaluationState.sizeQueryContainers);
}

void TreeResolver::popScope()
{
    return m_scopeStack.removeLast();
}

// Takes an old style (from previous style resolution) and new style (from current
// style resolution), determine if the last successful position option should be
// invalidated. This follows the criterias in the spec:
// https://drafts.csswg.org/css-anchor-position-1/#last-successful-position-option
static bool shouldInvalidateLastSuccessfulPositionOptionIndex(const Style::ComputedStyle* oldStyle, const Style::ComputedStyle* newStyle)
{
    if (oldStyle && newStyle) {
        if (oldStyle->positionTryFallbacks() != newStyle->positionTryFallbacks())
            return true;

        if (oldStyle->positionTryOrder() != newStyle->positionTryOrder())
            return true;

        // FIXME: add missing invalidation criterias in the spec.
    }

    return false;
}

ResolvedStyle TreeResolver::styleForStyleable(const Styleable& styleable, ResolutionType resolutionType, const ResolutionContext& resolutionContext, const Style::ComputedStyle* existingStyle)
{
    if (resolutionType == ResolutionType::AnimationOnly && styleable.lastStyleChangeEventStyle() && !styleable.hasPropertiesOverridenAfterAnimation())
        return { Style::ComputedStyle::clonePtr(protect(*styleable.lastStyleChangeEventStyle())) };

    Ref element = styleable.element;

    if (auto optionStyle = tryChoosePositionOption(styleable, resolutionContext))
        return WTF::move(*optionStyle);

    if (resolutionType == ResolutionType::FastPathInherit && !styleable.hasKeyframeEffects()) {
        // If the only reason we are computing the style is that some parent inherited properties changed, we can just copy them.
        auto style = Style::ComputedStyle::clonePtr(*existingStyle);
        CheckedRef parentStyle = parent().style;
        style->fastPathInheritFrom(parentStyle);
        m_document->styleScope().matchResultCache().updateForFastPathInherit(element, parentStyle);
        return { WTF::move(style) };
    }

    auto unadjustedStyle = [&] {
        if (element->hasCustomStyleResolveCallbacks()) {
            CheckedPtr<Style::ComputedStyle> shadowHostStyle = scope().shadowRoot ? m_update->elementStyle(*protect(scope().shadowRoot)->host()) : nullptr;
            if (auto customStyle = element->resolveCustomStyle(resolutionContext, shadowHostStyle))
                return WTF::move(*customStyle);
        }

        if (resolutionType == ResolutionType::FullWithMatchResultCache) {
            if (auto cachedResult = m_document->styleScope().matchResultCache().resultWithCurrentDeclarations(element.get())) {
                auto result = protect(scope().resolver)->unadjustedStyleForCachedMatchResult(element.get(), resolutionContext, WTF::move(*cachedResult));
                MatchResultCache::update(*cachedResult, protect(*result.style));
                return result;
            }
        }
        auto result = protect(scope().resolver)->unadjustedStyleForElement(element.get(), resolutionContext);
        m_document->styleScope().matchResultCache().set(element.get(), result);
        return result;
    }();

    if (unadjustedStyle.relations)
        commitRelations(WTF::move(unadjustedStyle.relations));

    auto style = WTF::move(unadjustedStyle.style);

    // Fully custom styles in UA shadow trees that don't originate from selector matching don't need adjusting.
    if (unadjustedStyle.matchResult) {
        Adjuster adjuster(m_document, protect(*resolutionContext.parentStyle), protect(resolutionContext.parentBoxStyle).get(), element.ptr());
        adjuster.adjust(*style);
    }

    // Invalidate the last successful position option here. This is the only place where
    // we have access to the old and new style, and hence we could determine whether the
    // style changes enough to invalidate.
    if (shouldInvalidateLastSuccessfulPositionOptionIndex(existingStyle, style.get()))
        m_document->styleScope().forgetLastSuccessfulPositionOptionIndex(styleable);

    ResolvedStyle resolvedStyle {
        .style = WTF::move(style),
        .relations = { },
        .matchResult = WTF::move(unadjustedStyle.matchResult)
    };

    generatePositionOptionsIfNeeded(resolvedStyle, styleable, resolutionContext);

    return resolvedStyle;
}

void TreeResolver::resetStyleForNonRenderedSubtree(Element& subtreeRoot)
{
    if (subtreeRoot.needsStyleRecalc()) {
        subtreeRoot.resetComputedStyle();
        subtreeRoot.resetStyleRelations();
        subtreeRoot.resetStyleResolutionFlags();
        subtreeRoot.setHasValidStyle();
    }
    resetStyleForNonRenderedDescendants(subtreeRoot);
}

void TreeResolver::resetStyleForNonRenderedDescendants(Element& subtreeRoot)
{
    auto descendants = composedTreeDescendants(subtreeRoot);
    for (auto it = descendants.begin(); it != descendants.end();) {
        if (RefPtr element = dynamicDowncast<Element>(*it)) {
            if (element->needsStyleRecalc()) {
                element->resetComputedStyle();
                element->resetStyleRelations();
                element->resetStyleResolutionFlags();
                element->setHasValidStyle();
            }
        }

        if (it->childNeedsStyleRecalc()) {
            it->clearChildNeedsStyleRecalc();
            it.traverseNext();
        } else
            it.traverseNextSkippingChildren();
    }

    m_positionOptions.removeIf([&subtreeRoot] (const auto& kv) {
        auto styleable = kv.key.styleable();
        return !styleable || styleable->element->isComposedTreeDescendantOf(subtreeRoot);
    });

    subtreeRoot.clearChildNeedsStyleRecalc();
}

static bool affectsRenderedSubtree(Element& element, const Style::ComputedStyle& newStyle)
{
    if (newStyle.display() != DisplayType::None)
        return true;
    if (element.renderOrDisplayContentsStyle())
        return true;
    if (element.rendererIsNeeded(newStyle))
        return true;
    return false;
}

bool TreeResolver::isRootRequiringStyleWithoutRenderer(const Element& element) const
{
    return m_document->styleScope().rootsRequiringStyleWithoutRenderer().contains(element);
}

// The root of the subtree whose descendants require style without renderers, for the children of the element.
RefPtr<const Element> TreeResolver::rootRequiringStyleWithoutRendererForChildren(const Element& element)
{
    // A list box paints its content.
    if (RefPtr select = dynamicDowncast<HTMLSelectElement>(element))
        return select->usesMenuList() ? nullptr : &element;
    // The descendants of a <datalist> are never resolved since it is display:none.
    if (is<HTMLDataListElement>(element))
        return nullptr;
    if (isRootRequiringStyleWithoutRenderer(element))
        return &element;
    return parent().rootRequiringStyleWithoutRenderer;
}

// The roots requiring style without renderers can be below display:none elements.
bool TreeResolver::isAncestorOfRootRequiringStyleWithoutRenderer(const Element& element)
{
    if (!m_ancestorsOfRootsRequiringStyleWithoutRenderer) {
        m_ancestorsOfRootsRequiringStyleWithoutRenderer.emplace();
        for (Ref root : m_document->styleScope().rootsRequiringStyleWithoutRenderer()) {
            for (Ref ancestor : composedTreeAncestors(root.get())) {
                if (!m_ancestorsOfRootsRequiringStyleWithoutRenderer->add(ancestor).isNewEntry)
                    break;
            }
        }
    }
    return m_ancestorsOfRootsRequiringStyleWithoutRenderer->contains(element);
}

// Elements whose style is used without a renderer of their own, mostly by the renderer of another element.
bool TreeResolver::requiresStyleWithoutRenderer(const Element& element)
{
    // An image draws the focus ring of an area of its map.
    if (is<HTMLAreaElement>(element))
        return true;
    return parent().rootRequiringStyleWithoutRenderer || isRootRequiringStyleWithoutRenderer(element);
}

// display:none elements whose descendants still require their style.
bool TreeResolver::requiresDescendantStylesWithoutRenderer(const Element& element)
{
    if (isAncestorOfRootRequiringStyleWithoutRenderer(element))
        return true;
    if (is<HTMLSelectElement>(element))
        return false;
    // Shadow trees in the subtree are not included.
    RefPtr root = rootRequiringStyleWithoutRendererForChildren(element);
    return root && &element.treeScope() == &root->treeScope();
}

bool TreeResolver::keepsDisplayNoneStyle(const Element& element)
{
    if (element.hasDisplayNone())
        return true;
    return requiresStyleWithoutRenderer(element);
}

auto TreeResolver::computeDescendantsToResolve(const ElementUpdate& update, const Style::ComputedStyle* existingStyle, Validity validity) const -> DescendantsToResolve
{
    if (parent().descendantsToResolve == DescendantsToResolve::All)
        return DescendantsToResolve::All;
    if (validity >= Validity::SubtreeInvalid)
        return DescendantsToResolve::All;

    if (update.changes && existingStyle) {
        auto customPropertyInStyleContainerQueryChanged = [&] {
            auto& namesInQueries = scope().resolver->ruleSets().customPropertyNamesInStyleContainerQueries();
            for (auto& name : namesInQueries) {
                // Any descendant may depend on this changed custom property via a style query.
                if (!existingStyle->customPropertyValueEqual(protect(*update.style), name))
                    return true;
            }
            return false;
        }();
        if (customPropertyInStyleContainerQueryChanged)
            return DescendantsToResolve::All;
    }

    if (update.changes.containsAny({ Change::Container, Change::Renderer }))
        return DescendantsToResolve::All;

    if (update.changes.containsAny(inheritedChanges()))
        return DescendantsToResolve::Children;

    if (update.changes.contains(Change::NonInherited))
        return DescendantsToResolve::ChildrenWithExplicitInherit;

    ASSERT(!update.changes);
    return DescendantsToResolve::None;
};

static bool styleChangeAffectsRelativeUnits(const Style::ComputedStyle& style, const Style::ComputedStyle* existingStyle)
{
    if (!existingStyle)
        return true;
    return !existingStyle->fontCascadeEqual(style)
        || existingStyle->usedLineHeight() != style.usedLineHeight();
}

auto TreeResolver::resolveElement(Element& element, const Style::ComputedStyle* existingStyle, ResolutionType resolutionType) -> std::pair<ElementUpdate, DescendantsToResolve>
{
    if (m_didSeePendingStylesheet && !element.renderOrDisplayContentsStyle() && !m_document->isIgnoringPendingStylesheets()) {
        m_document->setHasNodesWithMissingStyle();
        return { };
    }

    if (resolutionType == ResolutionType::RebuildUsingExisting) {
        return {
            ElementUpdate { Style::ComputedStyle::clonePtr(*existingStyle), Change::Renderer },
            DescendantsToResolve::RebuildAllUsingExisting
        };
    }

    auto resolutionContext = makeResolutionContext();

    Styleable styleable { element, { } };
    auto resolvedStyle = styleForStyleable(styleable, resolutionType, resolutionContext, existingStyle);

    updateForPositionVisibility(protect(*resolvedStyle.style), styleable);

    auto update = createAnimatedElementUpdate(WTF::move(resolvedStyle), styleable, parent().changes, resolutionContext, parent().isInDisplayNoneTree);

    if (!affectsRenderedSubtree(element, protect(*update.style))) {
        styleable.setLastStyleChangeEventStyle(nullptr);
        if (update.style->display() == DisplayType::None) {
            if (requiresDescendantStylesWithoutRenderer(element)) {
                auto descendantsToResolve = computeDescendantsToResolve(update, existingStyle, element.styleValidity());
                return { WTF::move(update), descendantsToResolve };
            }
            if (keepsDisplayNoneStyle(element))
                return { WTF::move(update), DescendantsToResolve::None };
        }
        return { };
    }

    auto descendantsToResolve = computeDescendantsToResolve(update, existingStyle, element.styleValidity());
    bool isDocumentElement = &element == m_document->documentElement();
    if (isDocumentElement) {
        if (styleChangeAffectsRelativeUnits(protect(*update.style), existingStyle)) {
            // "rem" units are relative to the document element's font size so we need to recompute everything.
            protect(scope().resolver)->invalidateMatchedDeclarationsCache();
            descendantsToResolve = DescendantsToResolve::All;
        }
    }

    // This is needed for resolving color: -internal-document-text-color for subsequent elements.
    if (&element == m_document->body()) {
        CheckedRef style = *update.style;
        m_treeResolutionState->bodyTextColor = update.style->color();
        m_treeResolutionState->bodyTextRenderingColor = update.style->usedColor();
    }

    // FIXME: These elements should not change renderer based on appearance property.
    if (auto* input = dynamicDowncast<HTMLInputElement>(element); (input && input->isSearchField())
        || isAnyOf<HTMLMeterElement, HTMLProgressElement>(element)) {
        if (existingStyle && update.style->usedAppearance() != existingStyle->usedAppearance()) {
            update.changes.add(Change::Renderer);
            descendantsToResolve = DescendantsToResolve::All;
        }
    }

    SetForScope hostElementStyleScope(
        scope().selectorMatchingState.containerQueryEvaluationState.hostElementStyle,
        HostElementStyle { element, *update.style });

    auto resolveAndAddPseudoElementStyle = [&](const PseudoElementIdentifier& pseudoElementIdentifier) {
        CheckedPtr<const Style::ComputedStyle> existingPseudoStyle = existingStyle ? existingStyle->pseudoElementStyle(pseudoElementIdentifier) : nullptr;
        auto pseudoElementUpdate = resolvePseudoElement(element, pseudoElementIdentifier, update, parent().isInDisplayNoneTree, existingPseudoStyle.get());

        auto pseudoElementChanges = [&]() -> OptionSet<Change> {
            if (pseudoElementUpdate) {
                if (pseudoElementIdentifier.type == PseudoElementType::WebKitScrollbar)
                    return pseudoElementUpdate->changes;
                if (!pseudoElementUpdate->changes)
                    return { };
                return { Change::NonInherited };
            }
            if (!existingStyle || !existingStyle->pseudoElementStyle(pseudoElementIdentifier))
                return { };
            // If ::first-letter goes aways rebuild the renderers.
            if (pseudoElementIdentifier.type == PseudoElementType::FirstLetter)
                return { Change::Renderer };
            return { Change::NonInherited };
        }();
        update.changes |= pseudoElementChanges;
        if (!pseudoElementUpdate)
            return pseudoElementChanges;
        if (pseudoElementUpdate->recompositeLayer)
            update.recompositeLayer = true;
        protect(*update.style)->addPseudoElementStyle(WTF::move(pseudoElementUpdate->style));
        return pseudoElementUpdate->changes;
    };

    if (resolveAndAddPseudoElementStyle({ PseudoElementType::FirstLine }))
        descendantsToResolve = DescendantsToResolve::All;
    if (resolveAndAddPseudoElementStyle({ PseudoElementType::FirstLetter }))
        descendantsToResolve = DescendantsToResolve::All;
    if (resolveAndAddPseudoElementStyle({ PseudoElementType::WebKitScrollbar }))
        descendantsToResolve = DescendantsToResolve::All;

    // Early-returns are usually added `resolvePseudoElement()` to avoid unnecessarily resolving style in irrelevant cases.
    resolveAndAddPseudoElementStyle({ PseudoElementType::Marker });
    resolveAndAddPseudoElementStyle({ PseudoElementType::Before });
    resolveAndAddPseudoElementStyle({ PseudoElementType::After });
    resolveAndAddPseudoElementStyle({ PseudoElementType::Backdrop });
    resolveAndAddPseudoElementStyle({ PseudoElementType::Checkmark });
    resolveAndAddPseudoElementStyle({ PseudoElementType::PickerIcon });

    if (isDocumentElement && m_document->hasViewTransitionPseudoElementTree()) {
        resolveAndAddPseudoElementStyle({ PseudoElementType::ViewTransition });

        RefPtr activeViewTransition = m_document->activeViewTransition();
        ASSERT(activeViewTransition);
        for (auto& name : activeViewTransition->namedElements().keys()) {
            resolveAndAddPseudoElementStyle({ PseudoElementType::ViewTransitionGroup, name });
            resolveAndAddPseudoElementStyle({ PseudoElementType::ViewTransitionImagePair, name });
            resolveAndAddPseudoElementStyle({ PseudoElementType::ViewTransitionNew, name });
            resolveAndAddPseudoElementStyle({ PseudoElementType::ViewTransitionOld, name });
        }
    }

    // Highlight pseudo-elements are resolved lazily and have no other resolution trigger.
    // Re-resolve any that were previously cached.
    if (existingStyle) {
        for (auto& [identifier, _] : existingStyle->pseudoElementStyles()) {
            // Highlight pseudo-elements inherit from the corresponding pseudo-element of the parent,
            // so a change has to reach the descendants too.
            if (isHighlightPseudoElement(identifier.type) && resolveAndAddPseudoElementStyle(identifier))
                descendantsToResolve = DescendantsToResolve::All;
        }
    }

#if ENABLE(TOUCH_ACTION_REGIONS)
    // FIXME: Track this exactly.
    if (!update.style->touchAction().isAuto() && !m_document->quirks().shouldDisablePointerEventsQuirk())
        m_document->setMayHaveElementsWithNonAutoTouchAction();
#endif
#if ENABLE(EDITABLE_REGION)
    if (update.style->usedUserModify() != UserModify::ReadOnly)
        m_document->setMayHaveEditableElements();
#endif

    return { WTF::move(update), descendantsToResolve };
}

// View transition pseudo-elements form a tree hanging off the document element and only generate a box when
// neither they nor any of their ancestor pseudo-elements are display: none.
static bool isViewTransitionPseudoElementInDisplayNoneTree(const PseudoElementIdentifier& pseudoElementIdentifier, const ComputedStyle& pseudoElementStyle, const ComputedStyle& elementStyle)
{
    if (pseudoElementIdentifier.type != PseudoElementType::ViewTransition && !isNamedViewTransitionPseudoElement(pseudoElementIdentifier))
        return false;

    if (pseudoElementStyle.display() == DisplayType::None)
        return true;

    for (auto ancestorType = parentPseudoElement(pseudoElementIdentifier.type); ancestorType; ancestorType = parentPseudoElement(*ancestorType)) {
        auto* ancestorStyle = elementStyle.pseudoElementStyle({ *ancestorType, *ancestorType == PseudoElementType::ViewTransition ? nullAtom() : pseudoElementIdentifier.nameOrPart });
        if (!ancestorStyle || ancestorStyle->display() == DisplayType::None)
            return true;
    }
    return false;
}

static bool boxRequiresGeneratedContent(PseudoElementType type, const Style::ComputedStyle& elementStyle)
{
    switch (type) {
    case PseudoElementType::Before:
    case PseudoElementType::After:
        return true;
    case PseudoElementType::Marker:
        return elementStyle.listStyleType().isNone() && elementStyle.listStyleImage().isNone();
    default:
        return false;
    }
}

std::optional<ElementUpdate> TreeResolver::resolvePseudoElement(Element& element, const PseudoElementIdentifier& pseudoElementIdentifier, const ElementUpdate& elementUpdate, IsInDisplayNoneTree isInDisplayNoneTree, const Style::ComputedStyle* existingStyle)
{
    ASSERT(pseudoElementIdentifier.type != PseudoElementType::UserAgentPartFallback);

    if (elementUpdate.style->display() == DisplayType::None)
        return { };

    if (pseudoElementIdentifier.type == PseudoElementType::Backdrop && !element.isInTopLayer())
        return { };
    if (pseudoElementIdentifier.type == PseudoElementType::Marker && elementUpdate.style->display() != DisplayType::BlockFlowListItem)
        return { };

    if (pseudoElementIdentifier.type == PseudoElementType::Checkmark) {
        auto hasCheckmark = [&] {
            auto* option = dynamicDowncast<HTMLOptionElement>(element);
            if (!option) {
                if (elementUpdate.style->usedAppearance() != StyleAppearance::Base)
                    return false;
                auto* input = dynamicDowncast<HTMLInputElement>(element);
                return input && input->isCheckable();
            }
            auto* select = option->ownerSelectElement();
            if (!select)
                return false;
            if (select->isBaseListBox(m_update->elementStyle(*select)))
                return true;
            auto* picker = select->pickerPopoverElement();
            if (!picker)
                return false;
            auto* pickerStyle = m_update->elementStyle(*picker);
            return pickerStyle && pickerStyle->usedAppearance() == StyleAppearance::Base;
        };
        if (!hasCheckmark())
            return { };
    }

    if (pseudoElementIdentifier.type == PseudoElementType::PickerIcon) {
        if (elementUpdate.style->usedAppearance() != StyleAppearance::Base)
            return { };
        if (auto* select = dynamicDowncast<HTMLSelectElement>(element); !select || !select->isDropdownBox(elementUpdate.style.get()))
            return { };
    }

    auto userAgentShadowTreeEnclosingResolver = [&] -> Resolver* {
        if (element.isInUserAgentShadowTree())
            return scope().enclosingScope->resolver.ptr();
        return nullptr;
    };

    if (pseudoElementIdentifier.type == PseudoElementType::FirstLine && !protect(scope().resolver)->usesFirstLineRules()) {
        // For user-agent shadow tree elements, also check the enclosing (document) scope
        // because user-agent pseudo-elements like details::details-content::first-line
        // are defined in the document scope but target elements in the shadow tree
        RefPtr resolver = userAgentShadowTreeEnclosingResolver();
        if (!resolver || !resolver->usesFirstLineRules())
            return { };
    }

    if (pseudoElementIdentifier.type == PseudoElementType::FirstLetter && !protect(scope().resolver)->usesFirstLetterRules()) {
        RefPtr resolver = userAgentShadowTreeEnclosingResolver();
        if (!resolver || !resolver->usesFirstLetterRules())
            return { };
    }

    if (pseudoElementIdentifier.type == PseudoElementType::WebKitScrollbar && elementUpdate.style->overflowX() != Overflow::Scroll && elementUpdate.style->overflowY() != Overflow::Scroll)
        return { };

    ASSERT_IMPLIES(pseudoElementIdentifier.type == PseudoElementType::ViewTransition
        || pseudoElementIdentifier.type == PseudoElementType::ViewTransitionGroup
        || pseudoElementIdentifier.type == PseudoElementType::ViewTransitionImagePair
        || pseudoElementIdentifier.type == PseudoElementType::ViewTransitionNew
        || pseudoElementIdentifier.type == PseudoElementType::ViewTransitionOld,
        m_document->hasViewTransitionPseudoElementTree() && &element == m_document->documentElement());

    if (!elementUpdate.style->hasPseudoStyle(pseudoElementIdentifier.type))
        return resolveAncestorPseudoElement(element, pseudoElementIdentifier, elementUpdate);

    // No matching rule can generate a box. Animations still might (e.g. animating 'content'), and running ones need updating.
    if (elementUpdate.style->pseudoElementBoxGeneration() == PseudoElementBoxGeneration::NoGeneratedContent && boxRequiresGeneratedContent(pseudoElementIdentifier.type, *elementUpdate.style) && !element.hasKeyframeEffects(pseudoElementIdentifier))
        return { };

    if ((pseudoElementIdentifier.type == PseudoElementType::FirstLine || pseudoElementIdentifier.type == PseudoElementType::FirstLetter) && !supportsFirstLineAndLetterPseudoElement(*elementUpdate.style))
        return { };

    auto resolutionContext = makeResolutionContextForPseudoElement(elementUpdate, pseudoElementIdentifier);

    bool pseudoSupportsPositionTry = pseudoElementIdentifier.type == PseudoElementType::Before || pseudoElementIdentifier.type == PseudoElementType::After || pseudoElementIdentifier.type == PseudoElementType::Backdrop;

    Styleable styleable { element, pseudoElementIdentifier };

    auto resolvedStyle = [&] () {
        std::optional<ResolvedStyle> resolvedStyle;

        if (pseudoSupportsPositionTry)
            resolvedStyle = tryChoosePositionOption(styleable, resolutionContext);

        if (!resolvedStyle) {
            resolvedStyle = protect(scope().resolver)->styleForPseudoElement(element, pseudoElementIdentifier, resolutionContext);

            if (resolvedStyle && pseudoSupportsPositionTry) {
                if (shouldInvalidateLastSuccessfulPositionOptionIndex(existingStyle, protect(resolvedStyle->style.get())))
                    m_document->styleScope().forgetLastSuccessfulPositionOptionIndex(styleable);

                generatePositionOptionsIfNeeded(*resolvedStyle, styleable, resolutionContext);
            }
        }

        return resolvedStyle;
    }();

    if (!resolvedStyle)
        return { };

    if (isViewTransitionPseudoElementInDisplayNoneTree(pseudoElementIdentifier, *resolvedStyle->style, *elementUpdate.style))
        isInDisplayNoneTree = IsInDisplayNoneTree::Yes;

    auto animatedUpdate = createAnimatedElementUpdate(WTF::move(*resolvedStyle), styleable, elementUpdate.changes, resolutionContext, isInDisplayNoneTree);

    if (pseudoElementIdentifier.type == PseudoElementType::Before || pseudoElementIdentifier.type == PseudoElementType::After) {
        if (protect(scope().resolver)->usesFirstLineRules()) {
            // ::first-line can inherit to ::before/::after
            if (auto firstLineContext = makeResolutionContextForInheritedFirstLine(elementUpdate, *elementUpdate.style)) {
                auto firstLineStyle = protect(scope().resolver)->styleForPseudoElement(element, pseudoElementIdentifier, *firstLineContext);
                protect(*firstLineStyle->style)->setPseudoElementIdentifier({ { PseudoElementType::FirstLine } });
                protect(*animatedUpdate.style)->addPseudoElementStyle(WTF::move(firstLineStyle->style));
            }
        }
        if (protect(scope().resolver)->usesFirstLetterRules()) {
            auto beforeAfterContext = makeResolutionContextForPseudoElement(animatedUpdate, { PseudoElementType::FirstLetter });
            if (auto firstLetterStyle = resolveAncestorFirstLetterPseudoElement(element, elementUpdate, beforeAfterContext))
                protect(*animatedUpdate.style)->addPseudoElementStyle(WTF::move(firstLetterStyle->style));
        }
    }

    return animatedUpdate;
}

std::optional<ElementUpdate> TreeResolver::resolveAncestorPseudoElement(Element& element, const PseudoElementIdentifier& pseudoElementIdentifier, const ElementUpdate& elementUpdate)
{
    ASSERT(!elementUpdate.style->hasPseudoStyle(pseudoElementIdentifier.type));

    auto pseudoElementStyle = [&]() -> std::optional<ResolvedStyle> {
        // ::first-line and ::first-letter defined on an ancestor element may need to be resolved for the current element.
        if (pseudoElementIdentifier.type == PseudoElementType::FirstLine)
            return resolveAncestorFirstLinePseudoElement(element, elementUpdate);
        if (pseudoElementIdentifier.type == PseudoElementType::FirstLetter) {
            auto resolutionContext = makeResolutionContextForPseudoElement(elementUpdate, { PseudoElementType::FirstLetter });
            return resolveAncestorFirstLetterPseudoElement(element, elementUpdate, resolutionContext);
        }
        return { };
    }();

    if (!pseudoElementStyle)
        return { };

    CheckedPtr oldStyle = element.renderOrDisplayContentsStyle(pseudoElementIdentifier);
    auto changes = oldStyle ? determineChanges(*oldStyle, protect(*pseudoElementStyle->style)) : Change::Renderer;
    auto resolutionContext = makeResolutionContextForPseudoElement(elementUpdate, pseudoElementIdentifier);

    return createAnimatedElementUpdate(WTF::move(*pseudoElementStyle), { element, pseudoElementIdentifier }, changes, resolutionContext);
}

NODELETE static bool isChildInBlockFormattingContext(const Style::ComputedStyle& style)
{
    // FIXME: Incomplete. There should be shared code with layout for this.
    if (style.display() != DisplayType::BlockFlow && style.display() != DisplayType::BlockFlowListItem)
        return false;
    if (style.hasOutOfFlowPosition())
        return false;
    if (style.floating() != Float::None)
        return false;
    if (style.overflowX() != Overflow::Visible || style.overflowY() != Overflow::Visible)
        return false;
    return true;
};

std::optional<ResolvedStyle> TreeResolver::resolveAncestorFirstLinePseudoElement(Element& element, const ElementUpdate& elementUpdate)
{
    if (elementUpdate.style->display() == DisplayType::InlineFlow) {
        auto* parent = boxGeneratingParent();
        if (!parent)
            return { };

        auto resolutionContext = makeResolutionContextForInheritedFirstLine(elementUpdate, parent->style);
        if (!resolutionContext)
            return { };

        auto elementStyle = protect(scope().resolver)->styleForElement(element, *resolutionContext);
        protect(*elementStyle.style)->setPseudoElementIdentifier({ { PseudoElementType::FirstLine } });

        return elementStyle;
    }

    auto findFirstLineElementForBlock = [&]() -> Element* {
        if (!isChildInBlockFormattingContext(*elementUpdate.style))
            return nullptr;

        // ::first-line is only propagated to the first block.
        if (parent().resolvedFirstLineAndLetterChild)
            return nullptr;

        for (auto& parent : m_parentStack | std::views::reverse) {
            if (parent.style->display() == DisplayType::Contents)
                continue;
            if (!supportsFirstLineAndLetterPseudoElement(parent.style))
                return nullptr;
            if (parent.style->hasPseudoStyle(PseudoElementType::FirstLine))
                return parent.element.get();
            if (!isChildInBlockFormattingContext(parent.style))
                return nullptr;
        }
        return nullptr;
    };

    RefPtr firstLineElement = findFirstLineElementForBlock();
    if (!firstLineElement)
        return { };

    auto resolutionContext = makeResolutionContextForPseudoElement(elementUpdate, { PseudoElementType::FirstLine });
    // Can't use the cached state since the element being resolved is not the current one.
    resolutionContext.selectorMatchingState = nullptr;

    return protect(scope().resolver)->styleForPseudoElement(*firstLineElement, { PseudoElementType::FirstLine }, resolutionContext);
}

std::optional<ResolvedStyle> TreeResolver::resolveAncestorFirstLetterPseudoElement(Element& element, const ElementUpdate& elementUpdate, ResolutionContext& resolutionContext)
{
    auto findFirstLetterElement = [&]() -> Element* {
        if (elementUpdate.style->hasPseudoStyle(PseudoElementType::FirstLetter) && supportsFirstLineAndLetterPseudoElement(*elementUpdate.style))
            return &element;

        // ::first-letter is only propagated to the first box.
        if (parent().resolvedFirstLineAndLetterChild)
            return nullptr;

        bool skipInlines = elementUpdate.style->display() == DisplayType::InlineFlow;
        if (!skipInlines && !isChildInBlockFormattingContext(*elementUpdate.style))
            return nullptr;

        for (auto& parent : m_parentStack | std::views::reverse) {
            if (parent.style->display() == DisplayType::Contents)
                continue;
            if (skipInlines && parent.style->display() == DisplayType::InlineFlow)
                continue;
            skipInlines = false;

            if (!supportsFirstLineAndLetterPseudoElement(parent.style))
                return nullptr;
            if (parent.style->hasPseudoStyle(PseudoElementType::FirstLetter))
                return parent.element.get();
            if (!isChildInBlockFormattingContext(parent.style))
                return nullptr;
        }
        return nullptr;
    };

    RefPtr firstLetterElement = findFirstLetterElement();
    if (!firstLetterElement)
        return { };

    // Can't use the cached state since the element being resolved is not the current one.
    resolutionContext.selectorMatchingState = nullptr;

    return protect(scope().resolver)->styleForPseudoElement(*firstLetterElement, { PseudoElementType::FirstLetter }, resolutionContext);
}

ResolutionContext TreeResolver::makeResolutionContext()
{
    return {
        .parentStyle = parent().style.ptr(),
        .parentBoxStyle = parentBoxStyle(),
        .documentElementStyle = documentElementStyle(),
        .selectorMatchingState = &scope().selectorMatchingState,
        .treeResolutionState = m_treeResolutionState.ptr()
    };
}

ResolutionContext TreeResolver::makeResolutionContextForPseudoElement(const ElementUpdate& elementUpdate, const PseudoElementIdentifier& pseudoElementIdentifier)
{
    auto parentStyle = [&]() -> const Style::ComputedStyle* {
        if (auto parentPseudoId = parentPseudoElement(pseudoElementIdentifier.type)) {
            if (auto* parentPseudoStyle = elementUpdate.style->pseudoElementStyle({ *parentPseudoId, (*parentPseudoId == PseudoElementType::ViewTransitionGroup || *parentPseudoId == PseudoElementType::ViewTransitionImagePair) ? pseudoElementIdentifier.nameOrPart : nullAtom() }))
                return parentPseudoStyle;
        }
        return elementUpdate.style.get();
    };

    // The parent's style is the one being resolved in this pass, not the one still on the element.
    auto parentHighlightStyle = [&]() -> const Style::ComputedStyle* {
        if (!isHighlightPseudoElement(pseudoElementIdentifier.type))
            return nullptr;
        return parent().style->pseudoElementStyle(pseudoElementIdentifier);
    };

    return {
        .parentStyle = parentStyle(),
        .parentHighlightStyle = parentHighlightStyle(),
        .parentBoxStyle = parentBoxStyleForPseudoElement(elementUpdate),
        .documentElementStyle = documentElementStyle(),
        .selectorMatchingState = &scope().selectorMatchingState,
        .treeResolutionState = m_treeResolutionState.ptr()
    };
}

std::optional<ResolutionContext> TreeResolver::makeResolutionContextForInheritedFirstLine(const ElementUpdate& elementUpdate, const Style::ComputedStyle& inheritStyle)
{
    auto parentFirstLineStyle = inheritStyle.pseudoElementStyle({ PseudoElementType::FirstLine });
    if (!parentFirstLineStyle)
        return { };

    // First line style for inlines is made by inheriting from parent first line style.
    return ResolutionContext {
        .parentStyle = parentFirstLineStyle,
        .parentBoxStyle = parentBoxStyleForPseudoElement(elementUpdate),
        .documentElementStyle = documentElementStyle(),
        .selectorMatchingState = &scope().selectorMatchingState,
        .treeResolutionState = m_treeResolutionState.ptr()
    };
}

const Style::ComputedStyle* TreeResolver::documentElementStyle() const
{
    if (m_computedDocumentElementStyle)
        return m_computedDocumentElementStyle.get();

    return m_document->documentElement()->renderStyle();
}

auto TreeResolver::boxGeneratingParent() const -> const Parent*
{
    // 'display: contents' doesn't generate boxes.
    for (auto& parent : m_parentStack | std::views::reverse) {
        if (parent.style->display() == DisplayType::None)
            return nullptr;
        if (parent.style->display() != DisplayType::Contents)
            return &parent;
    }
    ASSERT_NOT_REACHED();
    return nullptr;
}

const Style::ComputedStyle* TreeResolver::parentBoxStyle() const
{
    auto* parent = boxGeneratingParent();
    return parent ? parent->style.ptr() : nullptr;
}

const Style::ComputedStyle* TreeResolver::parentBoxStyleForPseudoElement(const ElementUpdate& elementUpdate) const
{
    switch (elementUpdate.style->display().value) {
    case DisplayType::None:
        return nullptr;
    case DisplayType::Contents:
        return parentBoxStyle();
    default:
        return elementUpdate.style.get();
    }
}

static HashMap<AnimatableCSSProperty, EnumSet<PropertyCascade::AnimationSource>> animatedPropertySources(const Styleable& styleable, const HashSet<AnimatableCSSProperty>& animatedProperties)
{
    HashMap<AnimatableCSSProperty, EnumSet<PropertyCascade::AnimationSource>> result;
    for (auto& property : animatedProperties)
        result.add(property, PropertyCascade::AnimationSource::CSSAnimation);
    if (auto* runningTransitionsByProperty = styleable.runningTransitionsByProperty()) {
        for (auto& property : runningTransitionsByProperty->keys()) {
            auto& sources = result.add(property, EnumSet<PropertyCascade::AnimationSource> { }).iterator->value;
            sources.add(PropertyCascade::AnimationSource::CSSTransition);
        }
    }
    return result;
}

ElementUpdate TreeResolver::createAnimatedElementUpdate(ResolvedStyle&& resolvedStyle, const Styleable& styleable, OptionSet<Change> parentChanges, const ResolutionContext& resolutionContext, IsInDisplayNoneTree isInDisplayNoneTree)
{
    Ref element = styleable.element;
    Ref document = element->document();
    CheckedPtr currentStyle = element->renderOrDisplayContentsStyle(styleable.pseudoElementIdentifier);

    std::unique_ptr<Style::ComputedStyle> startingStyle;

    // The style of the styleable is constantly in flux during anchor resolution and/or trying
    // position options. Hence we skip updating/applying animations until both processes are
    // complete and the style is stable.
    auto skipAnimationForAnchorPosition = hasUnresolvedAnchorPosition(styleable) || isTryingPositionOption(styleable);

    CheckedPtr oldStyle = [&] -> const Style::ComputedStyle* {
        if (auto* styleBefore = beforeResolutionStyle(element.get(), styleable.pseudoElementIdentifier))
            return styleBefore;

        if (!resolvedStyle.style->transitions().isInitial()) {
            // https://drafts.csswg.org/css-transitions-2/#at-ruledef-starting-style
            // "If an element does not have a before-change style for a given style change event, the starting style is used instead."
            startingStyle = resolveStartingStyle(resolvedStyle, styleable, resolutionContext);
            return startingStyle.get();
        }
        return nullptr;
    }();

    if (skipAnimationForAnchorPosition) {
        // A styleable gets its style resolved multiple times for anchor positioning.
        // Therefore when updating animation is deferred, save the old style so it's restored
        // (using beforeResolutionStyle) and can be used when animation is finally updated/applied.
        saveBeforeResolutionStyleForInterleaving(styleable.element, oldStyle);
    }

    auto unanimatedDisplay = resolvedStyle.style->display();

    WeakStyleOriginatedAnimations newStyleOriginatedAnimations;

    auto updateTransitionsAndTimelines = [&] {
        if (document->backForwardCacheState() != Document::NotInBackForwardCache || document->printing())
            return;

        if (skipAnimationForAnchorPosition)
            return;

        if (oldStyle && (!oldStyle->transitions().isInitial() || !resolvedStyle.style->transitions().isInitial()))
            styleable.updateCSSTransitions(protect(*oldStyle), protect(*resolvedStyle.style), newStyleOriginatedAnimations);

        if ((oldStyle && !oldStyle->scrollTimelines().isInitial()) || !resolvedStyle.style->scrollTimelines().isInitial())
            styleable.updateCSSScrollTimelines(oldStyle, protect(*resolvedStyle.style));

        if ((oldStyle && !oldStyle->viewTimelines().isInitial()) || !resolvedStyle.style->viewTimelines().isInitial())
            styleable.updateCSSViewTimelines(oldStyle, protect(*resolvedStyle.style));

        if ((oldStyle && !oldStyle->timelineTriggers().isInitial()) || !resolvedStyle.style->timelineTriggers().isInitial())
            styleable.updateCSSTimelineTriggers(oldStyle, protect(*resolvedStyle.style));

        if ((oldStyle && oldStyle->timelineScope().type != NameScope::Type::None) || resolvedStyle.style->timelineScope().type != NameScope::Type::None) {
            CheckedRef styleOriginatedTimelinesController = protect(element->document())->ensureStyleOriginatedTimelinesController();
            styleOriginatedTimelinesController->updateNamedTimelineMapForTimelineScope(resolvedStyle.style->timelineScope(), styleable);
        }

        if ((oldStyle && oldStyle->triggerScope().type != NameScope::Type::None) || resolvedStyle.style->triggerScope().type != NameScope::Type::None) {
            CheckedRef animationTriggersController = protect(element->document())->ensureAnimationTriggersController();
            animationTriggersController->updateNamedTimelineMapForTriggerScope(resolvedStyle.style->triggerScope(), styleable);
        }
    };

    auto applyAnimations = [&]() -> std::pair<std::unique_ptr<Style::ComputedStyle>, OptionSet<AnimationImpact>> {
        if (skipAnimationForAnchorPosition) {
            auto newStyle = WTF::move(resolvedStyle.style);
            ASSERT(newStyle);

            // When display transitions to none, it keeps its old value throughout the transition,
            // and only switches to none after the transition ends. CSS transition machinery normally
            // handles this, except we skip applying transitions when anchor position hasn't been resolved.
            // This results in display: none until its anchor position is resolved, when it switches back
            // to the old value. To remedy this, we manually patch display to be the old value if:
            // 1. the old style's display is not none, and
            // 2. the new style has display: none and specifies a transition on display.
            if (oldStyle && !oldStyle->transitions().isInitial() && oldStyle->display() != DisplayType::None && styleHasDisplayTransition(*newStyle, element) && newStyle->display() == DisplayType::None)
                newStyle->setDisplay(oldStyle->display());
            return { WTF::move(newStyle), OptionSet<AnimationImpact> { } };
        }

        if (!styleable.hasKeyframeEffects()) {
            // FIXME: Push after-change style into parent stack instead.
            styleable.setLastStyleChangeEventStyle(resolveAfterChangeStyleForNonAnimated(resolvedStyle, styleable, resolutionContext));
            styleable.setHasPropertiesOverridenAfterAnimation(false);
            return { WTF::move(resolvedStyle.style), OptionSet<AnimationImpact> { } };
        }

        auto previousLastStyleChangeEventStyle = styleable.lastStyleChangeEventStyle() ? Style::ComputedStyle::clonePtr(protect(*styleable.lastStyleChangeEventStyle())) : nullptr;
        // Record the style prior to applying animations for this style change event.
        styleable.setLastStyleChangeEventStyle(Style::ComputedStyle::clonePtr(protect(*resolvedStyle.style)));

        // Apply all keyframe effects to the new style.
        HashSet<AnimatableCSSProperty> animatedProperties;
        auto animatedStyle = Style::ComputedStyle::clonePtr(protect(*resolvedStyle.style));

        auto animationImpact = styleable.applyKeyframeEffects(*animatedStyle, animatedProperties, previousLastStyleChangeEventStyle.get(), resolutionContext);

        if (*resolvedStyle.style == *animatedStyle && animationImpact.isEmpty() && previousLastStyleChangeEventStyle)
            return { WTF::move(resolvedStyle.style), animationImpact };

        if (resolvedStyle.matchResult) {
            auto animatedStyleBeforeCascadeApplication = Style::ComputedStyle::clonePtr(*animatedStyle);
            // The cascade may override animated properties and have dependencies to them.
            auto overriddenAnimatedProperties = applyCascadeAfterAnimation(*animatedStyle, animatedPropertySources(styleable, animatedProperties), protect(*resolvedStyle.matchResult), element, resolutionContext);
            ASSERT(styleable.keyframeEffectStack());
            styleable.keyframeEffectStack()->cascadeDidOverrideProperties(overriddenAnimatedProperties, document);
            styleable.setHasPropertiesOverridenAfterAnimation(!overriddenAnimatedProperties.isEmpty());
        }

        Adjuster adjuster(document.get(), protect(*resolutionContext.parentStyle), protect(resolutionContext.parentBoxStyle).get(), !styleable.pseudoElementIdentifier ? styleable.element.ptr() : nullptr);
        adjuster.adjustAnimatedStyle(*animatedStyle, animationImpact);

        return { WTF::move(animatedStyle), animationImpact };
    };

    if (currentStyle && parent().needsUpdateQueryContainerDependentStyle)
        styleable.queryContainerDidChange();

    // First, update CSS Transitions and timelines (skipped when printing or in back/forward cache).
    updateTransitionsAndTimelines();

    // CSS Animations must be updated even during printing to reflect the current animation state.
    // FIXME: CSS Transitions and scroll/view-driven animations may also need to be updated during printing.
    // The order in which CSS Transitions and CSS Animations are updated matters since CSS Transitions define the after-change style
    // to use CSS Animations as defined in the previous style change event. As such, we update CSS Animations after CSS Transitions
    // such that when CSS Transitions are updated the CSS Animations data is the same as during the previous style change event.
    if (document->backForwardCacheState() == Document::NotInBackForwardCache && !skipAnimationForAnchorPosition) {
        if ((oldStyle && !oldStyle->animations().isInitial()) || !resolvedStyle.style->animations().isInitial())
            styleable.updateCSSAnimations(oldStyle, protect(*resolvedStyle.style), resolutionContext, newStyleOriginatedAnimations, isInDisplayNoneTree);
    }

    // Now we can update all Web animations, which will include CSS Animations as well
    // as animations created via the JS API.
    auto [newStyle, animationImpact] = applyAnimations();

    // Deduplication speeds up equality comparisons as the properties inherit to descendants.
    // FIXME: There should be a more general mechanism for this.
    if (currentStyle)
        newStyle->deduplicateCustomProperties(*currentStyle);

    auto changes = currentStyle ? determineChanges(*currentStyle, *newStyle) : Change::Renderer;

    if (element->hasInvalidRenderer() || parentChanges.contains(Change::Renderer))
        changes.add(Change::Renderer);

    collectChangedAnchorNames(*newStyle, currentStyle);

    auto animationsAffectedDisplay = [&, animatedDisplay = newStyle->display()]() {
        auto* keyframeEffectStack = styleable.keyframeEffectStack();
        if (!keyframeEffectStack)
            return false;
        if (unanimatedDisplay != animatedDisplay)
            return true;
        return keyframeEffectStack->containsProperty(CSSPropertyID::Display);
    }();

    SUPPRESS_UNCOUNTED_ARG if (!affectsRenderedSubtree(styleable.element, *newStyle) && !animationsAffectedDisplay) {
        // If after updating animations we end up not rendering this element or its subtree
        // and the update did not change the "display" value then we should cancel all
        // style-originated animations while ensuring that the new ones are canceled silently,
        // as if they hadn't been created.
        styleable.cancelStyleOriginatedAnimations(newStyleOriginatedAnimations);
    } else if (!newStyleOriginatedAnimations.isEmpty()) {
        // If style-originated animations were not canceled, then we should make sure that
        // the creation of new style-originated animations during this update is known to the
        // document's timelines controller as animation scheduling was paused for any animation
        // created during this update.
        if (CheckedPtr timelinesController = m_document->timelinesController())
            timelinesController->styleOriginatedAnimationsWereCreated();
    }

    styleable.setHasDisplayAffectedByAnimations(animationsAffectedDisplay);

    bool shouldRecompositeLayer = animationImpact.contains(AnimationImpact::RequiresRecomposite) || element->styleResolutionShouldRecompositeLayer();

    auto mayNeedRebuildRoot = [&, newStyle = newStyle.get()] {
        if (changes.contains(Change::Renderer))
            return true;
        // We may need to rebuild the tree starting from further up if there is a position property change to clean up continuations.
        if (currentStyle && currentStyle->position() != newStyle->position())
            return true;
        return false;
    }();

    return { .style = WTF::move(newStyle), .changes = changes, .recompositeLayer = shouldRecompositeLayer, .mayNeedRebuildRoot = mayNeedRebuildRoot };
}

std::unique_ptr<Style::ComputedStyle> TreeResolver::resolveStartingStyle(const ResolvedStyle& resolvedStyle, const Styleable& styleable, const ResolutionContext& resolutionContext)
{
    if (!resolvedStyle.matchResult || !resolvedStyle.matchResult->hasStartingStyle)
        return nullptr;

    // "Starting style inherits from the parent’s after-change style just like after-change style does."
    CheckedRef parentStyle = parentAfterChangeStyle(styleable, resolutionContext);

    // We now resolve the starting style by applying all rules (including @starting-style ones) again.
    // We could compute it along with the primary style and include it in MatchedPropertiesCache but it is not
    // clear this would be benefitial as it is typically only used once.
    return resolveAgainInDifferentContext(resolvedStyle, styleable, parentStyle, PropertyCascade::startingStylePropertyTypes(), { }, resolutionContext);
}

std::unique_ptr<Style::ComputedStyle> TreeResolver::resolveAfterChangeStyleForNonAnimated(const ResolvedStyle& resolvedStyle, const Styleable& styleable, const ResolutionContext& resolutionContext)
{
    // Element may have after-change style differing from the current style in case they are inheriting from a transitioning element.
    // We need after-change style for non-animating elements only in case there @starting-style rules in the subtree.
    if (!protect(scope().resolver)->usesStartingStyleRules())
        return nullptr;

    if (!resolvedStyle.matchResult)
        return nullptr;

    if (styleable.pseudoElementIdentifier)
        return nullptr;

    if (!parent().element || !parent().element->lastStyleChangeEventStyle({ }))
        return nullptr;

    // "Likewise, define the after-change style as.. and inheriting from the after-change style of the parent."
    CheckedRef parentStyle = parentAfterChangeStyle(styleable, resolutionContext);
    return resolveAgainInDifferentContext(resolvedStyle, styleable, parentStyle, PropertyCascade::normalPropertyTypes(), { }, resolutionContext);
}

bool TreeResolver::hasPositionOptions(Element& element) const
{
    if (m_positionOptions.isEmpty())
        return false;
    auto hasOptions = [&](std::optional<PseudoElementIdentifier> identifier) {
        return m_positionOptions.contains(Styleable { element, identifier });
    };
    return hasOptions({ })
        || hasOptions(PseudoElementIdentifier { PseudoElementType::Before })
        || hasOptions(PseudoElementIdentifier { PseudoElementType::After })
        || hasOptions(PseudoElementIdentifier { PseudoElementType::Backdrop });
}

std::unique_ptr<Style::ComputedStyle> TreeResolver::resolveAgainInDifferentContext(const ResolvedStyle& resolvedStyle, const Styleable& styleable, const Style::ComputedStyle& parentStyle, OptionSet<PropertyCascade::PropertyType> properties, std::optional<BuilderPositionTryFallback>&& positionTryFallback, const ResolutionContext& resolutionContext)
{
    ASSERT(resolvedStyle.matchResult);

    auto newStyle = Style::ComputedStyle::createPtr();
    newStyle->inheritFrom(parentStyle);

    newStyle->setPseudoElementIdentifier(resolvedStyle.style->pseudoElementIdentifier());
    newStyle->copyPseudoElementBitsFrom(*resolvedStyle.style);

    auto builderContext = BuilderContext {
        .document = m_document.get(),
        .parentStyle = &parentStyle,
        .parentHighlightStyle = resolutionContext.parentHighlightStyle,
        .rootElementStyle = resolutionContext.documentElementStyle,
        .element = styleable.element.ptr(),
        .treeResolutionState = m_treeResolutionState.ptr(),
        .positionTryFallback = WTF::move(positionTryFallback)
    };

    auto styleBuilder = Builder {
        *newStyle,
        WTF::move(builderContext),
        *protect(resolvedStyle.matchResult),
        { properties }
    };

    styleBuilder.applyAllProperties();

    if (styleBuilder.state().positionTryFallback())
        commitElementResolutionFlags(styleable.element, *newStyle, styleBuilder.state().elementResolutionFlags());

    if (newStyle->display() == DisplayType::None)
        return nullptr;

    Adjuster adjuster(m_document, parentStyle, protect(resolutionContext.parentBoxStyle).get(), !styleable.pseudoElementIdentifier ? styleable.element.ptr() : nullptr);
    adjuster.adjust(*newStyle);

    return newStyle;
}

const Style::ComputedStyle& TreeResolver::parentAfterChangeStyle(const Styleable& styleable, const ResolutionContext& resolutionContext) const
{
    if (auto* parentElement = !styleable.pseudoElementIdentifier ? parent().element.get() : styleable.element.ptr()) {
        if (auto* afterChangeStyle = parentElement->lastStyleChangeEventStyle({ }))
            return *afterChangeStyle;
    }
    return *resolutionContext.parentStyle;
}

HashSet<AnimatableCSSProperty> TreeResolver::applyCascadeAfterAnimation(Style::ComputedStyle& animatedStyle, const HashMap<AnimatableCSSProperty, EnumSet<PropertyCascade::AnimationSource>>& animatedProperties, const MatchResult& matchResult, const Element& element, const ResolutionContext& resolutionContext)
{
    auto builderContext = BuilderContext {
        .document = m_document.get(),
        .parentStyle = resolutionContext.parentStyle,
        .parentHighlightStyle = resolutionContext.parentHighlightStyle,
        .rootElementStyle = resolutionContext.documentElementStyle,
        .element = &element,
        .treeResolutionState = m_treeResolutionState.ptr()
    };

    auto styleBuilder = Builder {
        animatedStyle,
        WTF::move(builderContext),
        matchResult,
        { PropertyCascade::PropertyType::AfterAnimation },
        &animatedProperties
    };

    styleBuilder.applyAllProperties();

    return styleBuilder.overriddenAnimatedProperties();
}

NODELETE static bool isInlineBox(Style::Display display)
{
    return display == DisplayType::InlineFlow || display.isRubyContainerOrInternalRubyBox();
}

void TreeResolver::incrementNestedInlineFormattingContextCountIfNeeded(Parent& newParent, const Style::ComputedStyle& style)
{
    newParent.nestedInlineFormattingContextCount = parent().nestedInlineFormattingContextCount;

    auto display = style.display();
    if (!display.doesGenerateBox() || style.hasOutOfFlowPosition())
        return;

    auto isLaidOutByInlineFormattingContext = [&] {
        // A float is inline content unless the container also has in-flow block-level children,
        // which style alone doesn't tell us.
        if (style.floating() != Float::None)
            return true;

        if (display.isInlineType())
            return !isInlineBox(display);

        auto* parentBoxStyle = this->parentBoxStyle();
        return parentBoxStyle && isInlineBox(parentBoxStyle->display());
    };

    if (isLaidOutByInlineFormattingContext())
        ++newParent.nestedInlineFormattingContextCount;
}

#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
void TreeResolver::pushParent(Element& element, const Style::ComputedStyle& style, OptionSet<Change> changes, DescendantsToResolve descendantsToResolve, IsInDisplayNoneTree isInDisplayNoneTree, bool didAXUpdateFontSubtree, bool didAXUpdateTextColorSubtree)
#else
void TreeResolver::pushParent(Element& element, const Style::ComputedStyle& style, OptionSet<Change> changes, DescendantsToResolve descendantsToResolve, IsInDisplayNoneTree isInDisplayNoneTree)
#endif
{
    scope().selectorMatchingState.selectorFilter.pushParent(&element);
    if (style.containerType().hasSizeContainment())
        scope().selectorMatchingState.containerQueryEvaluationState.sizeQueryContainers.append(element);

    Parent parent(element, style, changes, descendantsToResolve, isInDisplayNoneTree);
    parent.rootRequiringStyleWithoutRenderer = rootRequiringStyleWithoutRendererForChildren(element);
    // A hidden list box paints nothing.
    if (parent.rootRequiringStyleWithoutRenderer == &element && is<HTMLSelectElement>(element) && style.display() == DisplayType::None)
        parent.rootRequiringStyleWithoutRenderer = nullptr;
    if (!parent.rootRequiringStyleWithoutRenderer) {
        bool isDisplayNoneOnPath = style.display() == DisplayType::None && !element.rendererIsNeeded(style) && isAncestorOfRootRequiringStyleWithoutRenderer(element);
        parent.isOnPathToRootRequiringStyleWithoutRenderer = this->parent().isOnPathToRootRequiringStyleWithoutRenderer || isDisplayNoneOnPath;
    }
    incrementNestedInlineFormattingContextCountIfNeeded(parent, style);
#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
    parent.didAXUpdateFontSubtree = didAXUpdateFontSubtree;
    parent.didAXUpdateTextColorSubtree = didAXUpdateTextColorSubtree;
#endif

    if (RefPtr shadowRoot = element.shadowRoot()) {
        pushScope(*shadowRoot);
        parent.didPushScope = true;
    } else if (RefPtr slot = dynamicDowncast<HTMLSlotElement>(element); slot && slot->assignedNodes()) {
        pushEnclosingScope();
        parent.didPushEnclosingScope = true;
    }

    parent.needsUpdateQueryContainerDependentStyle = m_parentStack.last().needsUpdateQueryContainerDependentStyle || element.needsUpdateQueryContainerDependentStyle();
    element.clearNeedsUpdateQueryContainerDependentStyle();

    m_parentStack.append(WTF::move(parent));
}

void TreeResolver::popParent()
{
    Ref parentElement = *parent().element;

    parentElement->setHasValidStyle();
    parentElement->clearChildNeedsStyleRecalc();

    // FIXME: Push after-change style into parent stack instead.
    if (!parentElement->hasKeyframeEffects({ }))
        parentElement->setLastStyleChangeEventStyle({ }, nullptr);

    if (parent().didPushScope)
        popScope();
    else if (parent().didPushEnclosingScope)
        popEnclosingScope();

    scope().selectorMatchingState.selectorFilter.popParent();

    auto& queryContainers = scope().selectorMatchingState.containerQueryEvaluationState.sizeQueryContainers;
    if (!queryContainers.isEmpty() && queryContainers.last().ptr() == parentElement.ptr())
        queryContainers.removeLast();

    m_parentStack.removeLast();
}

void TreeResolver::popParentsToDepth(unsigned depth)
{
    ASSERT(depth);
    ASSERT(m_parentStack.size() >= depth);

    while (m_parentStack.size() > depth)
        popParent();
}


auto TreeResolver::determineResolutionType(const Element& element, const Style::ComputedStyle* existingStyle, DescendantsToResolve parentDescendantsToResolve, OptionSet<Change> parentChanges) -> std::optional<ResolutionType>
{
    auto combinedValidity = [&] {
        auto validity = element.styleValidity();
        if (RefPtr pseudoElement = element.beforePseudoElement())
            validity = std::max(validity, pseudoElement->styleValidity());
        if (RefPtr pseudoElement = element.afterPseudoElement())
            validity = std::max(validity, pseudoElement->styleValidity());
        return validity;
    }();

    if (parentDescendantsToResolve == DescendantsToResolve::None) {
        if (combinedValidity == Validity::AnimationInvalid)
            return ResolutionType::AnimationOnly;
        if (combinedValidity == Validity::Valid && element.hasInvalidRenderer())
            return existingStyle ? ResolutionType::RebuildUsingExisting : ResolutionType::Full;
        if (combinedValidity == Validity::InlineOrPresentationalHintStyleInvalid && existingStyle)
            return ResolutionType::FullWithMatchResultCache;
    }

    if (combinedValidity > Validity::Valid)
        return ResolutionType::Full;

    switch (parentDescendantsToResolve) {
    case DescendantsToResolve::None:
        return { };
    case DescendantsToResolve::RebuildAllUsingExisting:
        return existingStyle ? ResolutionType::RebuildUsingExisting : ResolutionType::Full;
    case DescendantsToResolve::Children: {
        auto canFastPathInherit = [&] {
            if (parentChanges.contains(Change::Inherited))
                return false;
            if (!parentChanges.contains(Change::FastPathInherited))
                return false;
            if (!existingStyle || element.styleDisallowsFastPathInheritance())
                return false;
            // Some non-inherited property changed along with a fast-path property and we may need to inherit it too.
            if (parentChanges.contains(Change::NonInherited) && element.styleHasExplicitlyInheritedProperties())
                return false;
            return true;
        };
        return canFastPathInherit() ? ResolutionType::FastPathInherit : ResolutionType::Full;
    }
    case DescendantsToResolve::All:
        return ResolutionType::Full;
    case DescendantsToResolve::ChildrenWithExplicitInherit:
        if (!existingStyle || element.styleHasExplicitlyInheritedProperties())
            return ResolutionType::Full;
        return { };
    };
    ASSERT_NOT_REACHED();
    return { };
}

NODELETE static void clearNeedsStyleResolution(Element& element)
{
    element.setHasValidStyle();
    if (auto* before = element.beforePseudoElement())
        before->setHasValidStyle();
    if (auto* after = element.afterPseudoElement())
        after->setHasValidStyle();
}

static bool hasLoadingStylesheet(const Style::Scope& styleScope, const Element& element, bool checkDescendants)
{
    if (!styleScope.hasPendingSheetsInBody())
        return false;
    if (styleScope.hasPendingSheetInBody(element))
        return true;
    if (!checkDescendants)
        return false;
    for (auto& descendant : descendantsOfType<Element>(element)) {
        if (styleScope.hasPendingSheetInBody(descendant))
            return true;
    };
    return false;
}

static std::unique_ptr<Style::ComputedStyle> createInheritedDisplayContentsStyleIfNeeded(const Style::ComputedStyle& parentElementStyle, const Style::ComputedStyle* parentBoxStyle)
{
    if (parentElementStyle.display() != DisplayType::Contents)
        return nullptr;
    if (parentBoxStyle && parentBoxStyle->inheritedEqual(parentElementStyle))
        return nullptr;
    // Compute style for imaginary unstyled <span> around the text node.
    auto style = Style::ComputedStyle::createPtr();
    style->inheritFrom(parentElementStyle);
    style->setUseSVGZoomRulesForLength(parentElementStyle.useSVGZoomRulesForLength());
    return style;
}

void TreeResolver::resetDescendantStyleRelations(Element& element, DescendantsToResolve descendantsToResolve)
{
    switch (descendantsToResolve) {
    case DescendantsToResolve::None:
    case DescendantsToResolve::RebuildAllUsingExisting:
    case DescendantsToResolve::ChildrenWithExplicitInherit:
        break;
    case DescendantsToResolve::Children:
        element.resetChildStyleRelations();
        break;
    case DescendantsToResolve::All:
        RefPtr shadowRoot = element.shadowRoot();
        element.resetAllDescendantStyleRelations();
        if (shadowRoot)
            shadowRoot->resetAllDescendantStyleRelations();
        if (&element == m_document->documentElement())
            m_isFullDocumentStyleRebuild = true;
        if (m_isFullDocumentStyleRebuild) {
            element.resetHasSiblingFlags();
            if (shadowRoot)
                shadowRoot->resetHasSiblingFlags();
        }
        break;
    };
}

void TreeResolver::resolveComposedTree()
{
    ASSERT(m_parentStack.size() == 1);
    ASSERT(m_scopeStack.size() == 1);

    CheckedRef update = *m_update;
    auto descendants = composedTreeDescendants(m_document);
    auto it = descendants.begin();
    auto end = descendants.end();

    while (it != end) {
        popParentsToDepth(it.depth());

        Ref node = *it;
        auto& parent = this->parent();

        ASSERT(node->isConnected());
        ASSERT(node->containingShadowRoot() == scope().shadowRoot);
        ASSERT(node->parentElement() == parent.element || is<ShadowRoot>(node->parentNode()) || node->parentElement()->shadowRoot());

        if (RefPtr text = dynamicDowncast<Text>(node)) {
            auto containsOnlyASCIIWhitespace = text->containsOnlyASCIIWhitespace();
            auto isDisplayContentsParent = parent.style->display() == DisplayType::Contents;
            auto inheritedDisplayContentsStyle = isDisplayContentsParent ? createInheritedDisplayContentsStyleIfNeeded(protect(parent.style), protect(parentBoxStyle())) : nullptr;

            auto needsTextUpdate = [&] {
                if ((text->hasInvalidRenderer() && !parent.changes.contains(Change::Renderer)) || inheritedDisplayContentsStyle)
                    return true;

                auto* textRenderer = text->renderer();
                if (isDisplayContentsParent) {
                    if (textRenderer)
                        return textRenderer->inheritsStyleFromDisplayContentsParent();
                    if (!containsOnlyASCIIWhitespace)
                        return true;
                }

                if (!textRenderer && containsOnlyASCIIWhitespace && parent.style->preserveNewline()) {
                    // FIXME: This really needs to be done only when parent.style.preserveNewline() changes value.
                    return true;
                }
                return false;
            };

            if (needsTextUpdate()) {
                TextUpdate textUpdate;
                textUpdate.inheritedDisplayContentsStyle = WTF::move(inheritedDisplayContentsStyle);
                update->addText(*text, protect(parent.element).get(), WTF::move(textUpdate));
            }

            if (!containsOnlyASCIIWhitespace)
                parent.resolvedFirstLineAndLetterChild = true;

            text->setHasValidStyle();
            it.traverseNextSkippingChildren();
            continue;
        }

        Ref element { downcast<Element>(node.get()) };

        auto isTooDeepToRender = [&] {
            // At the maximum render tree depth, only the first child per parent gets a renderer.
            // The HTML parser caps DOM depth by attaching overflow elements as siblings at this
            // boundary (see HTMLConstructionSite::attachLater); skipping later siblings here keeps
            // those overflow elements from being styled and laid out.
            auto depth = it.depth();
            if (depth > Settings::defaultMaximumRenderTreeDepth)
                return true;
            if (depth == Settings::defaultMaximumRenderTreeDepth && element->previousElementSibling())
                return true;

            // Nested inline formatting contexts are limited separately as each costs far more stack.
            return parent.nestedInlineFormattingContextCount >= m_maximumNestedInlineFormattingContextCount;
        };

        if (isTooDeepToRender()) {
            resetStyleForNonRenderedDescendants(element.get());
            it.traverseNextSkippingChildren();
            continue;
        }

        // Below a display:none element only the path to the roots requiring style is resolved.
        if (parent.isOnPathToRootRequiringStyleWithoutRenderer && !isRootRequiringStyleWithoutRenderer(element) && !isAncestorOfRootRequiringStyleWithoutRenderer(element)) {
            resetStyleForNonRenderedSubtree(element.get());
            it.traverseNextSkippingChildren();
            continue;
        }

        CheckedPtr style = existingStyle(element.get());

        auto changes = OptionSet<Change> { };
        auto descendantsToResolve = DescendantsToResolve::None;

#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
        bool didAXUpdateFontSubtree = parent.didAXUpdateFontSubtree;
        bool didAXUpdateTextColorSubtree = parent.didAXUpdateTextColorSubtree;
#endif
        auto resolutionType = determineResolutionType(element.get(), style, parent.descendantsToResolve, parent.changes);
        // The path to a root requiring style keeps no styles.
        if (!resolutionType && !style && requiresDescendantStylesWithoutRenderer(element.get()))
            resolutionType = ResolutionType::Full;
        if (resolutionType) {
            element->resetComputedStyle();

            if (*resolutionType == ResolutionType::Full) {
                element->resetStyleRelations();
                if (!hasPositionOptions(element))
                    element->resetStyleResolutionFlags();
            }

            if (element->hasCustomStyleResolveCallbacks())
                element->willRecalcStyle(parent.changes);

            auto [elementUpdate, elementDescendantsToResolve] = resolveElement(element.get(), style, *resolutionType);

            if (element->hasCustomStyleResolveCallbacks())
                element->didRecalcStyle(elementUpdate.changes);
            if (CheckedPtr cache = m_document->existingAXObjectCache()) {
                CheckedPtr newStyle = elementUpdate.style.get();
                cache->onStyleChange(element.get(), elementUpdate.changes, style, newStyle.get());
#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
                if (!didAXUpdateFontSubtree)
                    didAXUpdateFontSubtree = cache->onFontChange(element.get(), style, newStyle.get());
                if (!didAXUpdateTextColorSubtree)
                    didAXUpdateTextColorSubtree = cache->onTextColorChange(element.get(), style, newStyle.get());
#endif // ENABLE(ACCESSIBILITY_ISOLATED_TREE)
            }

            style = elementUpdate.style.get();
            changes = elementUpdate.changes;
            descendantsToResolve = elementDescendantsToResolve;

            if (style || element->hasDisplayNone()) {
                update->addElement(element.get(), protect(parent.element).get(), WTF::move(elementUpdate));
                if (style && requiresStyleWithoutRenderer(element.get()))
                    update->addNonRenderedElementRequiringStyle(element.get());
            }
            if (style && element.ptr() == m_document->documentElement())
                m_computedDocumentElementStyle = Style::ComputedStyle::clonePtr(*style);
            clearNeedsStyleResolution(element.get());
        }

        if (!style)
            resetStyleForNonRenderedDescendants(element.get());

        auto queryContainerAction = updateStateForQueryContainer(element.get(), style, descendantsToResolve);
        auto anchorPositionedElementAction = updateAnchorPositioningState(element.get(), style);

        resumeDescendantResolutionIfNeeded(element.get(), changes, descendantsToResolve);

        bool shouldIterateChildren = [&] {
            if (!style)
                return false;

            // Some elements like certain SVG containers create renderers even with display::none, so their descendants still need style resolution.
            if (style->display() == DisplayType::None && !element->rendererIsNeeded(*style) && !requiresDescendantStylesWithoutRenderer(element.get()))
                return false;

            // Style resolution will be resumed after the container or anchor-positioned element has been resolved.
            if (queryContainerAction == LayoutInterleavingAction::SkipDescendants || anchorPositionedElementAction == LayoutInterleavingAction::SkipDescendants) {
                deferDescendantResolution(element.get(), changes, descendantsToResolve);
                return false;
            }

            return element->childNeedsStyleRecalc() || descendantsToResolve != DescendantsToResolve::None;
        }();

        if (!m_didSeePendingStylesheet)
            m_didSeePendingStylesheet = hasLoadingStylesheet(m_document->styleScope(), element.get(), !shouldIterateChildren);

        if (!parent.resolvedFirstLineAndLetterChild && style && style->display().doesGenerateBox() && supportsFirstLineAndLetterPseudoElement(*style))
            parent.resolvedFirstLineAndLetterChild = true;

        if (!shouldIterateChildren) {
            it.traverseNextSkippingChildren();
            continue;
        }

        resetDescendantStyleRelations(element.get(), descendantsToResolve);

        auto isInDisplayNoneTree = parent.isInDisplayNoneTree == IsInDisplayNoneTree::Yes || !style || style->display() == DisplayType::None;
#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
        pushParent(element.get(), *style, changes, descendantsToResolve, isInDisplayNoneTree ? IsInDisplayNoneTree::Yes : IsInDisplayNoneTree::No, didAXUpdateFontSubtree, didAXUpdateTextColorSubtree);
#else
        pushParent(element.get(), *style, changes, descendantsToResolve, isInDisplayNoneTree ? IsInDisplayNoneTree::Yes : IsInDisplayNoneTree::No);
#endif
        it.traverseNext();
    }

    popParentsToDepth(1);
}

const Style::ComputedStyle* TreeResolver::existingStyle(const Element& element)
{
    if (&element == m_document->documentElement()) {
        if (CheckedPtr style = element.renderOrDisplayContentsStyle()) {
            // Document element style may have got adjusted based on body style but we don't want to inherit those adjustments.
            m_computedDocumentElementStyle = Adjuster::restoreUsedDocumentElementStyleToComputed(*style);
            if (m_computedDocumentElementStyle)
                return m_computedDocumentElementStyle.get();
        }
    }

    if (auto* style = element.renderOrDisplayContentsStyle())
        return style;
    // The descendants of these display:none elements are resolved, inheriting from the kept style.
    if (requiresDescendantStylesWithoutRenderer(element))
        return element.renderOrDisplayContentsOrNoneStyle();
    return nullptr;
}

void TreeResolver::deferDescendantResolution(Element& element, OptionSet<Change> changes, DescendantsToResolve descendantsToResolve)
{
    m_deferredDescendantResolutionStates.add(element, DeferredDescendantResolutionState {
        .changes = changes,
        .descendantsToResolve = descendantsToResolve
    });
}

void TreeResolver::resumeDescendantResolutionIfNeeded(Element& element, OptionSet<Change>& changes, DescendantsToResolve& descendantsToResolve)
{
    auto it = m_deferredDescendantResolutionStates.find(element);
    if (it == m_deferredDescendantResolutionStates.end())
        return;

    const auto& state = it->value;

    changes |= state.changes;
    descendantsToResolve = std::max(descendantsToResolve, state.descendantsToResolve);

    m_deferredDescendantResolutionStates.remove(it);
}

NODELETE static bool hasSizeContainment(const Style::ComputedStyle* style)
{
    return style && style->containerType().hasSizeContainment();
}

auto TreeResolver::updateStateForQueryContainer(Element& element, const Style::ComputedStyle* style, DescendantsToResolve& descendantsToResolve) -> LayoutInterleavingAction
{
    if (!style)
        return LayoutInterleavingAction::None;

    if (m_queryContainerStates.get(element).invalidated)
        return LayoutInterleavingAction::None;

    if (style->containerType().hasSizeContainment() || hasSizeContainment(element.renderOrDisplayContentsStyle())) {
        // If any of the queries use font-size relative units then a font size change
        // may affect their evaluation, so force re-evaluating all descendants.
        if (styleChangeAffectsRelativeUnits(*style, protect(element.renderOrDisplayContentsStyle())))
            descendantsToResolve = DescendantsToResolve::All;

        m_queryContainerStates.add(element, QueryContainerState { });

        return LayoutInterleavingAction::SkipDescendants;
    }

    return LayoutInterleavingAction::None;
}

std::unique_ptr<Update> TreeResolver::resolve()
{
    m_ancestorsOfRootsRequiringStyleWithoutRenderer = std::nullopt;

    auto didInterleavedLayout = std::exchange(m_needsInterleavedLayout, false);
    if (didInterleavedLayout)
        m_didFirstInterleavedLayout = true;

    RefPtr documentElement = m_document->documentElement();
    if (!documentElement) {
        m_document->styleScope().resolver();
        if (!m_update)
            return nullptr;
        // Keep the document root so the render tree update still transfers the document-level state to RenderView.
        auto update = makeUnique<Update>(m_document);
        update->addRenderViewStateUpdate();
        return update;
    }

    if (didInterleavedLayout)
        AnchorPositionEvaluator::updateAnchorPositioningStatesAfterInterleavedLayout(m_document, m_treeResolutionState->anchorPositionedStates);

    if (!documentElement->childNeedsStyleRecalc() && !documentElement->needsStyleRecalc())
        return WTF::move(m_update);

    m_didSeePendingStylesheet = m_document->styleScope().hasPendingSheetsBeforeBody();

    if (!m_update)
        m_update = makeUnique<Update>(m_document);
    m_scopeStack.append(adoptRef(*new Scope(m_document, *protect(m_update))));
    m_parentStack.append(Parent(m_document));

    // Initialize body text color from existing style of <body>.
    if (RefPtr body = m_document->body()) {
        if (CheckedPtr bodyStyle = body->renderOrDisplayContentsStyle()) {
            m_treeResolutionState->bodyTextColor = bodyStyle->color();
            m_treeResolutionState->bodyTextRenderingColor = bodyStyle->usedColor();
        }
    }

    resolveComposedTree();

    ASSERT(m_scopeStack.size() == 1);
    ASSERT(m_parentStack.size() == 1);
    m_parentStack.clear();
    popScope();

    WeakHashSet<const Element, WeakPtrImplWithEventTargetData> containersWithUnresolvedDescendants;
    for (auto& [element, state] : m_queryContainerStates) {
        // Ensure that resumed resolution reaches the container.
        if (!state.invalidated) {
            protect(element)->invalidateForResumingQueryContainerResolution();
            state.invalidated = true;
            containersWithUnresolvedDescendants.add(element.get());

            m_needsInterleavedLayout = true;
        }
    }
    m_document->styleScope().setQueryContainersWithUnresolvedDescendants(WTF::move(containersWithUnresolvedDescendants));

    for (const auto& [weakAnchorPositioned, state] : m_treeResolutionState->anchorPositionedStates) {
        auto anchorPositioned = weakAnchorPositioned.styleable();
        if (!anchorPositioned)
            continue;

        // Ensure that style resolution visits any unresolved anchor-positioned elements.
        if (state->stage < AnchorPositionResolutionStage::Resolved) {
            anchorPositioned->element->invalidateForResumingAnchorPositionedElementResolution();
            m_needsInterleavedLayout = true;
        }
    }

    for (auto& [weakStyleable, options] : m_positionOptions) {
        auto styleable = weakStyleable.styleable();
        if (!styleable)
            continue;

        if (!options.chosen) {
            styleable->element->invalidateForResumingAnchorPositionedElementResolution();
            m_needsInterleavedLayout = true;
        }
    }

    if (!m_changedAnchorNames.isEmpty() || m_allAnchorNamesInvalid) {
        // If there are changes to the anchor names then loop through the existing anchors and see if any of them references those names.
        for (auto [anchorPositionedRenderer, anchors] : m_document->styleScope().anchorPositionedToAnchorMap()) {
            auto anchorPositioned = Styleable::fromRenderer(protect(anchorPositionedRenderer));
            if (!anchorPositioned)
                continue;

            bool anchorPositionedReferencesChangedAnchorNames = [&] {
                if (m_allAnchorNamesInvalid)
                    return true;

                for (auto anchor : anchors.anchors) {
                    if (m_changedAnchorNames.contains(anchor.name.name()))
                        return true;
                }

                return false;
            }();

            if (anchorPositionedReferencesChangedAnchorNames) {
                // Invalidate the anchor-positioned element, so subsequent style resolution rounds would visit it.
                anchorPositioned->element->invalidateForResumingAnchorPositionedElementResolution();

                // Mark that additional style resolution round is needed.
                m_needsInterleavedLayout = true;

                // If the anchor-positioned element is currently being tracked for resolution,
                // reset the resolution stage to FindAnchor. This re-runs anchor resolution to
                // pick up new anchor name changes.
                if (auto* state = m_treeResolutionState->anchorPositionedStates.get(*anchorPositioned))
                    state->stage = AnchorPositionResolutionStage::FindAnchors;
            }
        }

        m_changedAnchorNames = { };
        m_allAnchorNamesInvalid = false;
    }

    if (m_update->roots().isEmpty())
        return { };

    // Ensure we do at least one interleaved layout as any style change may affect existing anchor positions.
    if (!m_didFirstInterleavedLayout && !m_document->styleScope().anchorPositionedToAnchorMap().computeIsEmpty())
        m_needsInterleavedLayout = true;

    Adjuster::propagateToDocumentElementAndInitialContainingBlock(*protect(m_update), m_document);

    return WTF::move(m_update);
}

auto TreeResolver::updateAnchorPositioningState(Element& element, const Style::ComputedStyle* style) -> LayoutInterleavingAction
{
    if (!style)
        return LayoutInterleavingAction::None;

    auto update = [&](const Style::ComputedStyle* style) {
        if (!style)
            return;
        AnchorPositionEvaluator::updateAnchorPositionedStateForDefaultAnchorAndPositionVisibility(element, *style, m_treeResolutionState->anchorPositionedStates);
    };

    update(style);
    if (style->hasPseudoElementStyles()) {
        update(protect(style->pseudoElementStyle({ PseudoElementType::Before })));
        update(protect(style->pseudoElementStyle({ PseudoElementType::After })));
    }

    if (m_treeResolutionState->anchorPositionedStates.isEmpty())
        return LayoutInterleavingAction::None;

    if (hasUnresolvedAnchorPosition({ element, { } }))
        return LayoutInterleavingAction::SkipDescendants;

    return LayoutInterleavingAction::None;
}

static std::optional<LayoutSize> scrollContainerSizeForPositionOptions(const Styleable& anchored)
{
    CheckedPtr anchoredRenderer = anchored.renderer();
    if (!anchoredRenderer)
        return { };
    // Overlay scrollbars can't affect anchor() function resolution so we don't need to save the size.
    CheckedRef containingBlock = *anchoredRenderer->containingBlock();
    if (containingBlock->canUseOverlayScrollbars())
        return { };
    bool isOverflowScroller = containingBlock->isScrollContainerX() || containingBlock->isScrollContainerY();
    if (!containingBlock->isRenderView() && !isOverflowScroller)
        return { };
    return containingBlock->contentBoxSize();
}

void TreeResolver::generatePositionOptionsIfNeeded(const ResolvedStyle& resolvedStyle, const Styleable& styleable, const ResolutionContext& resolutionContext)
{
    // https://drafts.csswg.org/css-anchor-position-1/#fallback-apply

    if (!resolvedStyle.style || resolvedStyle.style->positionTryFallbacks().isNone())
        return;

    if (!resolvedStyle.style->hasOutOfFlowPosition())
        return;

    if (m_positionOptions.contains(styleable))
        return;

    auto generatePositionOptions = [&] {
        CheckedRef style = *resolvedStyle.style;
        ResolvedStyle clonedResolvedStyle {
            .style = Style::ComputedStyle::clonePtr(style),
            .relations = { },
            .matchResult = resolvedStyle.matchResult
        };
        PositionOptions options { .originalResolvedStyle = WTF::move(clonedResolvedStyle) };

        auto scrollContainerSizeOnGeneration = scrollContainerSizeForPositionOptions(styleable);
        options.optionStyles.append({ Style::ComputedStyle::clonePtr(style), { }, scrollContainerSizeOnGeneration });

        for (auto [i, fallback] : indexedRange(resolvedStyle.style->positionTryFallbacks())) {
            auto optionStyle = generatePositionOption(fallback, options.originalResolvedStyle, styleable, resolutionContext);
            if (!optionStyle)
                continue;
            optionStyle->setUsedPositionOptionIndex(i);

            options.optionStyles.append({ WTF::move(optionStyle), fallback, scrollContainerSizeOnGeneration });
        }

        return options;
    };

    auto options = generatePositionOptions();

    // If the fallbacks contain anchor references we need to resolve the anchors first and regenerate the options.
    if (hasUnresolvedAnchorPosition(styleable))
        return;

    m_positionOptions.add(styleable, WTF::move(options));
}

std::unique_ptr<Style::ComputedStyle> TreeResolver::generatePositionOption(const PositionTryFallback& fallback, const ResolvedStyle& resolvedStyle, const Styleable& styleable, const ResolutionContext& resolutionContext)
{
    // https://drafts.csswg.org/css-anchor-position-1/#fallback-apply

    if (!resolvedStyle.matchResult)
        return { };

    auto resolveFallbackProperties = [&] -> RefPtr<const StyleProperties> {
        if (fallback.positionArea.properties) {
            ASSERT(!fallback.ruleAndTactics.rule);
            ASSERT(!fallback.ruleAndTactics.tactics);
            return fallback.positionArea.properties;
        }
        if (!fallback.ruleAndTactics.rule)
            return nullptr;

        // "If an at-rule or property defines a name that other CSS constructs can refer to it by, ... it must be defined as a tree-scoped name."
        // https://drafts.csswg.org/css-scoping-1/#shadow-names
        return Style::resolveTreeScopedReference(styleable.element, *fallback.ruleAndTactics.rule, [](const Style::Scope& scope, const Style::ScopedName& scopedName) -> RefPtr<const StyleProperties> {
            Ref ruleSet = scope.resolverIfExists()->ruleSets().authorStyle();
            RefPtr rule = ruleSet->positionTryRuleForName(scopedName.name);
            if (!rule)
                return nullptr;
            return rule->properties();
        });
    };

    auto builderFallback = BuilderPositionTryFallback {
        .properties = resolveFallbackProperties(),
        .tactics = fallback.ruleAndTactics.tactics->value,
    };

    return resolveAgainInDifferentContext(resolvedStyle, styleable, protect(*resolutionContext.parentStyle), PropertyCascade::normalPropertyTypes(), WTF::move(builderFallback), resolutionContext);
}

std::unique_ptr<Style::ComputedStyle> TreeResolver::PositionOptions::currentOption() const
{
    ASSERT(index < optionStyles.size());
    ASSERT(optionStyles[index].style);
    return Style::ComputedStyle::clonePtr(*protect(optionStyles[index].style));
}

void TreeResolver::sortPositionOptionsIfNeeded(PositionOptions& options, const Styleable& styleable)
{
    if (options.sorted)
        return;
    options.sorted = true;

    CheckedPtr box = dynamicDowncast<RenderBox>(styleable.renderer());
    if (!box || !box->isOutOfFlowPositioned())
        return;

    auto order = options.originalResolvedStyle.style->positionTryOrder();
    if (order != PositionTryOrder::Normal && options.optionStyles.size() > 1) {
        // "For each entry in the position options list, apply that position option to the box, and find
        // the specified inset-modified containing block size that results from those styles."
        // https://drafts.csswg.org/css-anchor-position-1/#position-try-order-property
        auto boxAxis = selfAxisForPositionTryOrder(order, box->style().writingMode(), box->container()->style().writingMode());

        struct SortingOption {
            PositionOption option;
            LayoutUnit containingBlockSize;
        };
        Vector<SortingOption> optionsForSorting(ReserveCapacityTag { }, options.optionStyles.size());

        for (size_t i = 0; i < options.optionStyles.size(); ++i) {
            auto constraints = PositionedLayoutConstraints { *box, *protect(options.optionStyles[i].style), boxAxis };
            constraints.computeInsets();
            optionsForSorting.append({ WTF::move(options.optionStyles[i]), constraints.insetModifiedContainingSize() });
        }

        // "Stably sort the position options list according to this size, with the largest coming first."
        std::ranges::stable_sort(optionsForSorting, std::ranges::greater { }, &SortingOption::containingBlockSize);

        for (size_t i = 0; i < optionsForSorting.size(); ++i)
            options.optionStyles[i] = WTF::move(optionsForSorting[i].option);
    }

    // If the styleable has a last successful position option...
    if (auto lastSuccessfulIndex = m_document->styleScope().lastSuccessfulPositionOptionIndexFor(styleable)) {
        // ... find which style in options.optionStyles has that index
        auto lastSuccessfulIndexInOptionStyles = options.optionStyles.findIf([lastSuccessfulIndex] (const auto& option) {
            ASSERT(option.style);
            return option.style->usedPositionOptionIndex() == *lastSuccessfulIndex;
        });

        // If there's one, move it to the beginning.
        // (if it's at index zero, do nothing since it's already at the beginning)
        if (lastSuccessfulIndexInOptionStyles && lastSuccessfulIndexInOptionStyles != notFound) {
            auto lastSuccessfulOption = WTF::move(options.optionStyles[lastSuccessfulIndexInOptionStyles]);
            options.optionStyles.removeAt(lastSuccessfulIndexInOptionStyles);
            options.optionStyles.insert(0, WTF::move(lastSuccessfulOption));
        }
    }
}

std::optional<ResolvedStyle> TreeResolver::tryChoosePositionOption(const Styleable& styleable, const ResolutionContext& resolutionContext)
{
    // https://drafts.csswg.org/css-anchor-position-1/#fallback-apply

    auto optionIt = m_positionOptions.find(styleable);
    if (optionIt == m_positionOptions.end())
        return { };

    auto& options = optionIt->value;

    sortPositionOptionsIfNeeded(options, styleable);

    auto invalidateQueryContainer = [&] () {
        // Pseudo-elements can't be query containers, so skip invalidating for pseudo-elements.
        if (styleable.pseudoElementIdentifier)
            return;

        auto iter = m_queryContainerStates.find(styleable.element);
        if (iter == m_queryContainerStates.end())
            return;

        iter->value.invalidated = false;
    };

    CheckedPtr renderer = dynamicDowncast<RenderBox>(styleable.renderer());
    if (!renderer) {
        invalidateQueryContainer();

        options.chosen = true;
        options.index = 0;
        return ResolvedStyle { options.currentOption() };
    }

    // On the first try, we force apply the original style (which _could_ be different from
    // the existing style, since the original style might have a fallback applied to it)
    if (options.isFirstTry) {
        invalidateQueryContainer();

        options.isFirstTry = false;
        options.index = 0;
        return ResolvedStyle { options.currentOption() };
    }

    if (!options.chosen) {
        ASSERT(options.index < options.optionStyles.size());

        auto& option = options.optionStyles[options.index];
        auto newScrollContainerSize = scrollContainerSizeForPositionOptions(styleable);

        // Re-generate the options if a scrollbar change changes the view size. It may affect anchor() function resolution.
        if (option.scrollContainerSizeOnGeneration != newScrollContainerSize) {
            option.scrollContainerSizeOnGeneration = newScrollContainerSize;
            if (option.option)
                option.style = generatePositionOption(*option.option, options.originalResolvedStyle, styleable, resolutionContext);

            return ResolvedStyle { options.currentOption() };
        }
    }

    // We can't test for overflow before the box has been positioned.
    auto* anchorPositionedState = m_treeResolutionState->anchorPositionedStates.get(styleable);
    if (anchorPositionedState && anchorPositionedState->stage < AnchorPositionResolutionStage::Positioned)
        return ResolvedStyle { options.currentOption() };

    if (!AnchorPositionEvaluator::overflowsInsetModifiedContainingBlock(*renderer)) {
        // We don't overflow anymore so this is a good style.
        options.chosen = true;
        return ResolvedStyle { options.currentOption() };
    }

    if (options.chosen) {
        // We have already chosen.
        return ResolvedStyle { options.currentOption() };
    }

    // Next option to try if this doesn't work.
    ++options.index;

    invalidateQueryContainer();

    if (options.index >= options.optionStyles.size()) {
        // None of the options worked, return back to the original.
        options.index = 0;
        options.chosen = true;
        return ResolvedStyle { options.currentOption() };
    }

    return ResolvedStyle { options.currentOption() };
}

void TreeResolver::updateForPositionVisibility(Style::ComputedStyle& style, const Styleable& styleable)
{
    if (!hasResolvedAnchorPosition(styleable))
        return;

    auto shouldHideAnchorPositioned = [&] {
        CheckedPtr anchored = dynamicDowncast<RenderBox>(styleable.renderer());
        if (!anchored)
            return false;

        if (style.positionVisibility().contains(PositionVisibilityValue::AnchorsVisible) || style.positionVisibility().contains(PositionVisibilityValue::AnchorVisible)) {
            // "If the box has a default anchor box but that anchor box is invisible or clipped by intervening boxes, the box’s visibility property computes to force-hidden."
            if (AnchorPositionEvaluator::isDefaultAnchorInvisibleOrClippedByInterveningBoxes(*anchored))
                return true;
        }

        if (style.positionVisibility().contains(PositionVisibilityValue::NoOverflow)) {
            if (AnchorPositionEvaluator::overflowsInsetModifiedContainingBlock(*anchored))
                return true;
        }

        if (style.positionVisibility().contains(PositionVisibilityValue::AnchorsValid) || style.positionVisibility().contains(PositionVisibilityValue::AnchorValid))
            return !AnchorPositionEvaluator::defaultAnchorForBox(*anchored);

        return false;
    };

    // FIXME: Implement via "visibility: force-hidden".
    if (shouldHideAnchorPositioned())
        style.setIsForceHiddenByPositionVisibility();
}

const Style::ComputedStyle* TreeResolver::beforeResolutionStyle(const Element& element, std::optional<PseudoElementIdentifier> pseudo)
{
    auto resolvePseudoStyle = [&](auto* style) -> const Style::ComputedStyle* {
        if (!pseudo)
            return style;
        if (!style)
            return nullptr;
        return style->pseudoElementStyle(*pseudo);
    };

    auto it = m_savedBeforeResolutionStylesForInterleaving.find(element);
    if (it != m_savedBeforeResolutionStylesForInterleaving.end())
        return resolvePseudoStyle(it->value.get());

    return resolvePseudoStyle(element.renderOrDisplayContentsStyle());
}

void TreeResolver::saveBeforeResolutionStyleForInterleaving(const Element& element, const Style::ComputedStyle* style)
{
    m_savedBeforeResolutionStylesForInterleaving.add(element, style ? Style::ComputedStyle::clonePtr(*style) : nullptr);
}

bool TreeResolver::hasUnresolvedAnchorPosition(const Styleable& styleable) const
{
    auto* anchorPositionedState = m_treeResolutionState->anchorPositionedStates.get(styleable);
    if (anchorPositionedState && anchorPositionedState->stage < AnchorPositionResolutionStage::Resolved)
        return true;

    return false;
}

bool TreeResolver::hasResolvedAnchorPosition(const Styleable& styleable) const
{
    auto* anchorPositionedState = m_treeResolutionState->anchorPositionedStates.get(styleable);
    if (anchorPositionedState && anchorPositionedState->stage >= AnchorPositionResolutionStage::Resolved)
        return true;

    return false;
}

bool TreeResolver::isTryingPositionOption(const Styleable& styleable) const
{
    if (auto it = m_positionOptions.find(styleable); it != m_positionOptions.end())
        return !it->value.chosen;

    return false;
}

void TreeResolver::collectChangedAnchorNames(const Style::ComputedStyle& newStyle, const Style::ComputedStyle* currentStyle)
{
    // A changed anchor name is either a name being added, a name being removed, or a name whose interpretation changes.
    // This may change which elements get anchored to it.

    if (!currentStyle || currentStyle->anchorNames() != newStyle.anchorNames()) {
        // This could check which individual names differ but usually there is just one.
        auto addChanged = [&](auto& style) {
            for (auto& name : style.anchorNames())
                m_changedAnchorNames.add(name.name);
        };
        if (currentStyle)
            addChanged(*currentStyle);
        addChanged(newStyle);
    }

    // Only anchor-names in self and descendants are affected by anchor-scope so we need to check only if there is an existing style.
    if (currentStyle && currentStyle->anchorScope() != newStyle.anchorScope()) {
        auto addChanged = [&](auto& style) {
            switch (style.anchorScope().type) {
            case NameScope::Type::None:
                break;
            case NameScope::Type::All:
                // This affects desdendants too so lets just say all names are invalid.
                m_allAnchorNamesInvalid = true;
                break;
            case NameScope::Type::Ident:
                // A scope change changes interpretation of these names.
                for (auto& name : style.anchorScope().names)
                    m_changedAnchorNames.add(name.value);
                break;
            }
        };
        addChanged(*currentStyle);
        addChanged(newStyle);
    }
}

NODELETE static Vector<Ref<Frame>>& memoryCacheClientCallsResumeQueue()
{
    static NeverDestroyed<Vector<Ref<Frame>>> vector;
    return vector;
}

static void suspendMemoryCacheClientCalls(Document& document)
{
    RefPtr page = document.page();
    if (!page || !page->areMemoryCacheClientCallsEnabled())
        return;

    page->setMemoryCacheClientCallsEnabled(false);

    if (RefPtr mainFrame = page->mainFrame())
        memoryCacheClientCallsResumeQueue().append(mainFrame.releaseNonNull());
}

static unsigned resolutionNestingDepth;

PostResolutionCallbackDisabler::PostResolutionCallbackDisabler(Document& document)
{
    ++resolutionNestingDepth;

    if (resolutionNestingDepth == 1)
        platformStrategies()->loaderStrategy()->suspendPendingRequests();

    // FIXME: It's strange to build this into the disabler.
    suspendMemoryCacheClientCalls(document);
}

PostResolutionCallbackDisabler::~PostResolutionCallbackDisabler()
{
    if (resolutionNestingDepth == 1) {
        auto& queue = memoryCacheClientCallsResumeQueue();
        for (size_t i = 0; i < queue.size(); ++i) {
            if (RefPtr page = queue[i]->page())
                page->setMemoryCacheClientCallsEnabled(true);
        }
        queue.clear();

        platformStrategies()->loaderStrategy()->resumePendingRequests();
    }

    --resolutionNestingDepth;
}

bool postResolutionCallbacksAreSuspended()
{
    return resolutionNestingDepth;
}

}
