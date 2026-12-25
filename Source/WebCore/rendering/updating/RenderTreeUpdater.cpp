/*
 * Copyright (C) 2016-2021 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "RenderTreeUpdater.h"

#include "AXObjectCache.h"
#include "ComposedTreeAncestorIterator.h"
#include "ComposedTreeIterator.h"
#include "ContainerNodeInlines.h"
#include "Document.h"
#include "DocumentQuirks.h"
#include "Element.h"
#include "FrameSelection.h"
#include "HTMLSlotElement.h"
#include "LayoutState.h"
#include "LayoutTreeBuilder.h"
#include "LegacyRenderSVGResource.h"
#include "LocalFrameView.h"
#include "LocalFrameViewLayoutContext.h"
#include "NodeRenderStyle.h"
#include "PseudoElement.h"
#include "RenderBoxInlines.h"
#include "RenderDescendantIterator.h"
#include "RenderElementInlines.h"
#include "RenderFlexibleBox.h"
#include "RenderLayer.h"
#include "RenderListItem.h"
#include "RenderMultiColumnFlow.h"
#include "RenderMultiColumnSet.h"
#include "RenderObjectInlines.h"
#include "RenderStyleConstants.h"
#include "RenderText.h"
#include "RenderTreeUpdaterElementState.h"
#include "RenderTreeUpdaterGeneratedContent.h"
#include "RenderTreeUpdaterObservers.h"
#include "RenderTreeUpdaterViewTransition.h"
#include "RenderView.h"
#include "SVGElement.h"
#include "Settings.h"
#include "StyleableInlines.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleComputedStyle+SettersInlines.h"
#include "StyleResolver.h"
#include "StyleTreeResolver.h"
#include "TextManipulationController.h"
#include <wtf/Scope.h>
#include <wtf/SystemTracing.h>

#if ENABLE(CONTENT_CHANGE_OBSERVER)
#include "ContentChangeObserver.h"
#endif

#if ENABLE(SPATIAL_PORTAL)
#include "HTMLModelElement.h"
#endif

namespace WebCore {

RenderTreeUpdater::Parent::Parent(ContainerNode& root)
    : element(dynamicDowncast<Element>(root))
    , renderTreePosition(RenderTreePosition(*root.renderer()))
{
}

RenderTreeUpdater::Parent::Parent(Element& element, const Style::ElementUpdate* update)
    : element(&element)
    , update(update)
    , renderTreePosition(element.renderer() ? std::make_optional(RenderTreePosition(*element.renderer())) : std::nullopt)
{
}

RenderTreeUpdater::RenderTreeUpdater(Document& document, Style::PostResolutionCallbackDisabler&)
    : m_document(document)
    , m_generatedContent(makeUniqueRef<GeneratedContent>(*this))
    , m_viewTransition(makeUniqueRef<ViewTransition>(*this))
    , m_builder(protect(renderView()))
{
}

RenderTreeUpdater::~RenderTreeUpdater() = default;

NODELETE static RefPtr<Element> findRenderingAncestor(Node& node)
{
    for (SUPPRESS_UNCOUNTED_LOCAL auto& ancestor : composedTreeAncestors(node)) {
        if (ancestor.renderer())
            return ancestor;
        if (!ancestor.hasDisplayContents())
            return nullptr;
    }
    return nullptr;
}

NODELETE static RefPtr<ContainerNode> findRenderingRoot(ContainerNode& node)
{
    if (node.renderer())
        return &node;
    return findRenderingAncestor(node);
}

void RenderTreeUpdater::commit(std::unique_ptr<Style::Update> styleUpdate)
{
    ASSERT(m_document.ptr() == &styleUpdate->document());

    if (!m_document->shouldCreateRenderers() || !m_document->renderView())
        return;

    TraceScope scope(RenderTreeBuildStart, RenderTreeBuildEnd);

    m_styleUpdate = WTF::move(styleUpdate);

    updateRebuildRoots();

    updateRenderViewStyle();

    for (auto& root : m_styleUpdate->roots()) {
        if (&root->document() != m_document.ptr())
            continue;
        RefPtr renderingRoot = findRenderingRoot(root.get());
        if (!renderingRoot)
            continue;
        updateRenderTree(*renderingRoot);
    }

    updateNonRenderedElementsRequiringStyle();

    generatedContent().updateRemainingQuotes();
    generatedContent().updateCounters();
    generatedContent().updateListMarkers();

    m_builder.updateAfterDescendants(protect(renderView()));

    updateAnimationsForNewlyRegisteredAnchors();

    m_styleUpdate = nullptr;
}

void RenderTreeUpdater::updateNonRenderedElementsRequiringStyle()
{
    ListHashSet<Ref<Element>> dependentElements;
    for (Ref element : m_styleUpdate->nonRenderedElementsRequiringStyle()) {
        // Keep the style of an element the walk didn't reach or give a renderer. Only keep it if the parent has
        // a kept style or a renderer, which the parent got first since the elements are in tree order.
        auto parentHasStyle = [&] {
            RefPtr parent = element->parentOrShadowHostElement();
            return !parent || parent->renderOrDisplayContentsOrNoneStyle();
        };
        if (auto* elementUpdate = m_styleUpdate->elementUpdate(element); elementUpdate && elementUpdate->style && !element->renderer() && parentHasStyle())
            element->storeDisplayContentsOrNoneStyle(WTF::move(elementUpdate->style));
        if (RefPtr dependentElement = ElementState::elementWithRendererStateDependingOnStyle(element))
            dependentElements.add(dependentElement.releaseNonNull());
    }
    for (auto& element : dependentElements) {
        if (CheckedPtr renderer = element->renderer())
            ElementState::update(element, *renderer);
    }
}

void RenderTreeUpdater::updateAnimationsForNewlyRegisteredAnchors()
{
    // Anchors are registered as their style is set, which for a new renderer happens before it is attached.
    // Now that the tree is updated and the containers of new anchors are known, let animations targeting
    // them know they may now affect the geometry of an anchor and thus no longer be suitable for acceleration.
    for (CheckedRef anchor : protect(renderView())->takeNewlyRegisteredAnchors()) {
        for (CheckedPtr<const RenderElement> renderer = anchor.ptr(); renderer; renderer = renderer->container()) {
            if (auto styleable = Styleable::fromRenderer(*renderer))
                styleable->anchorsDidChange();
        }
    }
}

void RenderTreeUpdater::updateRebuildRoots()
{
    auto findNewRebuildRoot = [&](auto& root) -> RefPtr<Element> {
        RefPtr renderingAncestor = findRenderingAncestor(root);
        if (!renderingAncestor)
            return nullptr;
        CheckedPtr rootRenderer = root.renderer();
        auto isInsideAnonymousFlexItemWithSiblings = [&] {
            if (!is<RenderFlexibleBox>(renderingAncestor->renderer()))
                return false;
            if (!root.previousSibling() || !root.previousSibling()->renderer() || !root.nextSibling() || !root.nextSibling()->renderer())
                return false;
            // Direct children of a flex box are supposed to be individual flex items.
            if (auto* parent = root.previousSibling()->renderer()->parent(); parent && parent->isAnonymousBlock())
                return true;
            return false;
        };
        auto isBlockInInline = [&] {
            if (!renderingAncestor->renderer()->isInlineBox())
                return false;
            return rootRenderer && rootRenderer->isInFlow() && !rootRenderer->isInline();
        };
        if (isInsideAnonymousFlexItemWithSiblings() || isBlockInInline() || RenderTreeBuilder::isRebuildRootForChildren(*renderingAncestor->renderer()))
            return renderingAncestor;
        return nullptr;
    };

    auto addForRebuild = [&](Element& element) {
        auto* existingUpdate = m_styleUpdate->elementUpdate(element);
        if (existingUpdate) {
            if (existingUpdate->changes.contains(Style::Change::Renderer))
                return false;
            existingUpdate->changes.add(Style::Change::Renderer);
            return true;
        }

        CheckedPtr existingStyle = element.renderOrDisplayContentsStyle();
        if (!existingStyle)
            return false;

        RefPtr parent = composedTreeAncestors(element).first();
        protect(*m_styleUpdate)->addElement(element, parent, Style::ElementUpdate {
            Style::ComputedStyle::cloneIncludingPseudoElements(*existingStyle).moveToUniquePtr(),
            Style::Change::Renderer
        });
        return true;
    };

    auto addSubtreeForRebuild = [&](auto& root) {
        if (!addForRebuild(root))
            return;
        auto descendants = composedTreeDescendants(root);
        auto it = descendants.begin();
        auto end = descendants.end();
        while (it != end) {
            RefPtr descendant = dynamicDowncast<Element>(*it);
            if (!descendant) {
                it.traverseNext();
                continue;
            }
            if (!addForRebuild(*descendant)) {
                it.traverseNextSkippingChildren();
                continue;
            }
            it.traverseNext();
        }
    };

    while (true) {
        auto rebuildRoots = m_styleUpdate->takeRebuildRoots();
        if (rebuildRoots.isEmpty())
            break;
        for (auto& rebuildRoot : rebuildRoots) {
            if (RefPtr newRebuildRoot = findNewRebuildRoot(rebuildRoot.get()))
                addSubtreeForRebuild(*newRebuildRoot);
        }
    }
}

static bool shouldCreateRenderer(const Element& element, const RenderElement& parentRenderer)
{
    if (!parentRenderer.canHaveChildren() && !(element.isPseudoElement() && parentRenderer.canHaveGeneratedChildren()))
        return false;
    if (parentRenderer.element() && !protect(parentRenderer.element())->childShouldCreateRenderer(element))
        return false;
    return true;
}

void RenderTreeUpdater::updateRenderTree(ContainerNode& root)
{
    ASSERT(root.renderer());
    ASSERT(m_parentStack.isEmpty());

    m_parentStack.append(Parent(root));

    auto descendants = composedTreeDescendants(root);
    auto it = descendants.begin();
    auto end = descendants.end();

    // FIXME: https://bugs.webkit.org/show_bug.cgi?id=156172
    it.dropAssertions();

    while (it != end) {
        popParentsToDepth(it.depth());

        Ref node = *it;

        if (auto* renderer = node->renderer())
            renderTreePosition().invalidateNextSibling(*renderer);
        else if (auto* element = dynamicDowncast<Element>(node.get()); element && element->hasDisplayContents())
            renderTreePosition().invalidateNextSibling();

        if (RefPtr text = dynamicDowncast<Text>(node.get())) {
            auto* textUpdate = m_styleUpdate->textUpdate(*text);
            bool didCreateParent = parent().update && parent().update->changes.contains(Style::Change::Renderer);
            bool mayNeedUpdateWhitespaceOnlyRenderer = renderingParent().didCreateOrDestroyChildRenderer && text->containsOnlyASCIIWhitespace();
            if (didCreateParent || textUpdate || mayNeedUpdateWhitespaceOnlyRenderer)
                updateTextRenderer(*text, textUpdate);

            storePreviousRenderer(*text);
            it.traverseNextSkippingChildren();
            continue;
        }

        Ref element = Ref { downcast<Element>(node.get()) };

        bool needsRendererStateUpdate = element->needsRendererStateUpdate();
        if (needsRendererStateUpdate)
            updateRendererState(element.get());

        auto* elementUpdate = m_styleUpdate->elementUpdate(element.get());

        // We hop through display: contents elements in findRenderingRoot, so
        // there may be other updates down the tree.
        if (!elementUpdate && !element->hasDisplayContents() && !needsRendererStateUpdate) {
            storePreviousRenderer(element.get());
            it.traverseNextSkippingChildren();
            continue;
        }

        if (elementUpdate)
            updateElementRenderer(element.get(), *elementUpdate);

        storePreviousRenderer(element.get());

        auto mayHaveRenderedDescendants = [&]() {
            if (element->renderer())
                return !(element->isInTopLayer() && protect(element->renderer())->isSkippedContent());
            return element->hasDisplayContents() && shouldCreateRenderer(element.get(), protect(renderTreePosition().parent()));
        }();

        if (!mayHaveRenderedDescendants) {
            it.traverseNextSkippingChildren();
            if (element.ptr() == element->document().documentElement())
                viewTransition().updatePseudoElementTree(nullptr, Style::DifferenceResult::Equal);
            continue;
        }

        pushParent(element.get(), elementUpdate);

        it.traverseNext();
    }

    popParentsToDepth(0);
}

auto RenderTreeUpdater::renderingParent() -> Parent&
{
    for (unsigned i = m_parentStack.size(); i--;) {
        if (m_parentStack[i].renderTreePosition)
            return m_parentStack[i];
    }
    ASSERT_NOT_REACHED();
    return m_parentStack.last();
}

RenderTreePosition& RenderTreeUpdater::renderTreePosition()
{
    return *renderingParent().renderTreePosition;
}

void RenderTreeUpdater::pushParent(Element& element, const Style::ElementUpdate* update)
{
    m_parentStack.append(Parent(element, update));

    updateBeforeDescendants(element, update);
}

void RenderTreeUpdater::popParent()
{
    auto& parent = m_parentStack.last();
    if (parent.element)
        updateAfterDescendants(protect(*parent.element), parent.update);

    if (&parent != &renderingParent())
        renderTreePosition().invalidateNextSibling();

    m_parentStack.removeLast();
}

void RenderTreeUpdater::popParentsToDepth(unsigned depth)
{
    ASSERT(m_parentStack.size() >= depth);

    while (m_parentStack.size() > depth)
        popParent();
}

void RenderTreeUpdater::updateBeforeDescendants(Element& element, const Style::ElementUpdate* update)
{
    if (update)
        generatedContent().updateBeforeOrAfterPseudoElement(element, *update, PseudoElementType::Before);

    if (RefPtr before = element.beforePseudoElement())
        storePreviousRenderer(*before);
}

void RenderTreeUpdater::updateAfterDescendants(Element& element, const Style::ElementUpdate* update)
{
    if (update)
        generatedContent().updateBeforeOrAfterPseudoElement(element, *update, PseudoElementType::After);

    {
        CheckedPtr renderer = element.renderer();
        if (!renderer) {
            if (&element == element.document().documentElement())
                viewTransition().updatePseudoElementTree(nullptr, Style::DifferenceResult::Equal);
            return;
        }

        Style::DifferenceResult minimalStyleDifference = Style::DifferenceResult::Equal;
        if (update && update->recompositeLayer)
            minimalStyleDifference = Style::DifferenceResult::RecompositeLayer;

        generatedContent().updateBackdropRenderer(*renderer, minimalStyleDifference);
        generatedContent().updateWritingSuggestionsRenderer(*renderer, minimalStyleDifference);
        if (&element == element.document().documentElement())
            viewTransition().updatePseudoElementTree(renderer.get(), minimalStyleDifference);

        m_builder.updateAfterDescendants(*renderer);
    }

    if (element.hasCustomStyleResolveCallbacks() && update && update->changes.contains(Style::Change::Renderer))
        element.didAttachRenderers();
}

void RenderTreeUpdater::updateRendererStyle(RenderElement& renderer, UniqueRef<Style::ComputedStyle>&& newStyle, Style::DifferenceResult minimalStyleDifference)
{
    auto oldStyle = renderer.setStyle(WTF::move(newStyle), minimalStyleDifference);
    m_builder.normalizeTreeAfterStyleChange(renderer, oldStyle);
    // The DOM invalidates control state only while the renderer has an appearance.
    if (!oldStyle->hasUsedAppearance() && renderer.style().hasUsedAppearance()) {
        if (RefPtr element = renderer.element())
            ElementState::updateControl(*element, renderer);
    }
    // Drop the references to the old style data so the renderer's style data doesn't get shared.
    oldStyle->cloneFrom(Style::ComputedStyle::defaultStyleSingleton());
    m_spareStyle = oldStyle.moveToUniquePtr();
}

UniqueRef<Style::ComputedStyle> RenderTreeUpdater::cloneIncludingPseudoElements(const Style::ComputedStyle& style)
{
    auto spareStyle = std::exchange(m_spareStyle, nullptr);
    if (!spareStyle)
        return Style::ComputedStyle::cloneIncludingPseudoElements(style);
    spareStyle->cloneFrom(style);
    spareStyle->copyPseudoElementsFrom(style);
    return makeUniqueRefFromNonNullUniquePtr(WTF::move(spareStyle));
}

void RenderTreeUpdater::updateRendererState(Element& element)
{
    ASSERT(element.needsRendererStateUpdate());
    element.setNeedsRendererStateUpdate(false);

    CheckedPtr renderer = element.renderer();
    if (!renderer)
        return;

    if (!is<SVGElement>(element)) {
        ElementState::update(element, *renderer);
        return;
    }

    if (renderer->pageSettings().layerBasedSVGEngineEnabled) {
        renderer->setNeedsLayout();
        return;
    }

    LegacyRenderSVGResource::markForLayoutAndParentResourceInvalidation(*renderer);
}

void RenderTreeUpdater::updateElementRenderer(Element& element, const Style::ElementUpdate& elementUpdate)
{
    if (!elementUpdate.style)
        return;

#if ENABLE(CONTENT_CHANGE_OBSERVER)
    ContentChangeObserver::StyleChangeScope observingScope(m_document, element);
#endif

    auto elementUpdateStyle = cloneIncludingPseudoElements(protect(*elementUpdate.style));

    bool shouldTearDownRenderers = [&]() {
        if (element.isInTopLayer() && elementUpdate.changes.contains(Style::Change::Inherited) && elementUpdate.style->isSkippedRootOrSkippedContent())
            return true;
        return elementUpdate.changes.contains(Style::Change::Renderer) && (element.renderer() || element.hasDisplayContents());
    }();

    if (shouldTearDownRenderers) {
        if (!element.renderer()) {
            // We may be tearing down a descendant renderer cached in renderTreePosition.
            renderTreePosition().invalidateNextSibling();
        }

        // display:none cancels animations.
        auto teardownType = [&]() {
            if (!Styleable::fromElement(element).hasDisplayAffectedByAnimations() && elementUpdate.style->display() == Style::DisplayType::None)
                return TeardownType::RendererUpdateCancelingAnimations;
            return TeardownType::RendererUpdate;
        }();

        tearDownRenderers(element, teardownType, m_builder);

        renderingParent().didCreateOrDestroyChildRenderer = true;
    }

    bool hasDisplayContents = elementUpdate.style->display() == Style::DisplayType::Contents;
    bool hasDisplayNonePreventingRendererCreation = elementUpdate.style->display() == Style::DisplayType::None && !element.rendererIsNeeded(elementUpdateStyle);
    bool hasDisplayContentsOrNone = hasDisplayContents || hasDisplayNonePreventingRendererCreation;
    if (hasDisplayContentsOrNone)
        element.storeDisplayContentsOrNoneStyle(elementUpdateStyle.moveToUniquePtr());
    else
        element.clearDisplayContentsOrNoneStyle();


    if (!hasDisplayContentsOrNone) {
        if (!elementUpdateStyle->logicalContainIntrinsicWidth().hasAuto())
            element.clearLastRememberedLogicalWidth();
        if (!elementUpdateStyle->logicalContainIntrinsicHeight().hasAuto())
            element.clearLastRememberedLogicalHeight();
    }

#if ENABLE(SPATIAL_PORTAL)
    // A <model> inside a spatial portal generates no renderer but drives a 3D entity from its resolved style, so a
    // copy is kept for it. Cloned, not moved, because createRenderer() below still consumes the original, and only
    // when the display:{contents|none} store above has not already taken it.
    RefPtr modelInPortal = dynamicDowncast<HTMLModelElement>(element);
    if (modelInPortal && elementUpdate.changes.contains(Style::Change::Renderer) && modelInPortal->isInsidePortal())
        modelInPortal->displayInsidePortalMayHaveChanged();

    if (!hasDisplayContentsOrNone && modelInPortal && !element.renderer() && modelInPortal->isInsidePortal()) {
        element.storeDisplayContentsOrNoneStyle(Style::ComputedStyle::clonePtr(elementUpdateStyle));

        // Pushed from here rather than during style resolution, which clears the cached computed style before it runs.
        if (!elementUpdate.changes.isEmpty()) {
            modelInPortal->updateAnchorFromCSS();
            modelInPortal->updateEntityTransformFromCSS();
        }
    }
#endif

    auto scopeExit = makeScopeExit([&] {
        if (!hasDisplayContentsOrNone) {
            CheckedPtr box = element.renderBox();
            if (box && (box->style().containIntrinsicWidth().hasAuto() || box->style().containIntrinsicHeight().hasAuto()) && !isSkippedContentRoot(*box))
                m_document->observeForContainIntrinsicSize(element);
            else
                m_document->unobserveForContainIntrinsicSize(element);
        }
    });

    bool shouldCreateNewRenderer = !element.renderer() && !hasDisplayContentsOrNone && !(element.isInTopLayer() && renderTreePosition().parent().style().isSkippedRootOrSkippedContent());
    if (shouldCreateNewRenderer) {
        if (element.hasCustomStyleResolveCallbacks())
            element.willAttachRenderers();
        createRenderer(element, WTF::move(elementUpdateStyle));

        renderingParent().didCreateOrDestroyChildRenderer = true;
        return;
    }

    if (!element.renderer())
        return;
    CheckedRef renderer = *element.renderer();

    if (elementUpdate.relayout) {
        updateRendererStyle(renderer, WTF::move(elementUpdateStyle), Style::DifferenceResult::Layout);
        return;
    }

    if (elementUpdate.recompositeLayer) {
        updateRendererStyle(renderer, WTF::move(elementUpdateStyle), Style::DifferenceResult::RecompositeLayer);
        return;
    }

    if (!elementUpdate.changes)
        return;

    updateRendererStyle(renderer, WTF::move(elementUpdateStyle), Style::DifferenceResult::Equal);
}

void RenderTreeUpdater::createRenderer(Element& element, UniqueRef<Style::ComputedStyle>&& style)
{
    auto computeInsertionPosition = [this, &element] () {
        renderTreePosition().computeNextSibling(element);
        return renderTreePosition();
    };

    auto& position = renderTreePosition();
    if (!shouldCreateRenderer(element, position.parent()))
        return;

    if (!element.rendererIsNeeded(style))
        return;

    RenderTreePosition insertionPosition = computeInsertionPosition();
    auto newRenderer = element.createElementRenderer(WTF::move(style), insertionPosition);
    if (!newRenderer)
        return;

    if (!insertionPosition.parent().isChildAllowed(*newRenderer, protect(newRenderer->style())))
        return;

    element.setRenderer(newRenderer.get());

    newRenderer->initializeStyle();
    ElementState::update(element, *newRenderer);
    ElementState::linkShadowPartRenderer(element, *newRenderer);

    m_builder.attach(insertionPosition.parent(), WTF::move(newRenderer), protect(insertionPosition.nextSibling()));

    Observers::didCreateRenderer(element);
}

enum class SiblingDirection : bool { Backward, Forward };

static std::optional<bool> firstBoxIsInlineLevel(const Style::Update& styleUpdate, const Node* start, SiblingDirection direction)
{
    for (RefPtr node = start; node; node = direction == SiblingDirection::Forward ? node->nextSibling() : node->previousSibling()) {
        if (is<Text>(*node))
            return true;
        RefPtr element = dynamicDowncast<Element>(*node);
        // The element may not have been updated yet, so prefer its pending style.
        CheckedPtr style = element ? styleUpdate.elementStyle(*element) : nullptr;
        if (!style || style->display() == Style::DisplayType::None)
            continue;
        if (style->display() == Style::DisplayType::Contents) {
            RefPtr child = direction == SiblingDirection::Forward ? element->firstChild() : element->lastChild();
            if (auto result = firstBoxIsInlineLevel(styleUpdate, child.get(), direction))
                return result;
            continue;
        }
        // Form controls with a table-internal or table-caption display are adjusted to inline-level boxes, but they are still table parts.
        auto originalDisplay = style->originalDisplay();
        return style->display().isInlineType() && !originalDisplay.isInternalTableBox() && originalDisplay != Style::DisplayType::TableCaption;
    }
    return std::nullopt;
}

bool RenderTreeUpdater::textRendererIsNeeded(const Text& textNode)
{
    auto& renderingParent = this->renderingParent();
    auto& parentRenderer = renderingParent.renderTreePosition->parent();
    if (!parentRenderer.canHaveChildren())
        return false;
    if (parentRenderer.element() && !protect(parentRenderer.element())->childShouldCreateRenderer(textNode))
        return false;
    if (textNode.isEditingText())
        return true;
    if (!textNode.length())
        return false;
    if (!textNode.containsOnlyASCIIWhitespace())
        return true;
    if (is<RenderText>(renderingParent.previousChildRenderer))
        return true;
    // This text node has nothing but white space. We may still need a renderer in some cases.
    if (parentRenderer.isRenderTable() || parentRenderer.isRenderTableRow() || parentRenderer.isRenderTableSection()) {
        // FIXME: This depends on the box after the white space, but the white space is not re-evaluated when that box changes,
        // e.g. when the next sibling is inserted, gets unhidden or changes display.
        CheckedPtr previousRenderer = renderingParent.previousChildRenderer;
        if (!previousRenderer || !previousRenderer->isInline() || previousRenderer->isBR())
            return false;
        CheckedRef styleUpdate = *m_styleUpdate;
        return firstBoxIsInlineLevel(styleUpdate, protect(textNode.previousSibling()).get(), SiblingDirection::Backward).value_or(false)
            && firstBoxIsInlineLevel(styleUpdate, protect(textNode.nextSibling()).get(), SiblingDirection::Forward).value_or(false);
    }
    if (parentRenderer.isRenderTableCol() || parentRenderer.isRenderFrameSet() || parentRenderer.isRenderGrid() || parentRenderer.isRenderFlexibleBox())
        return false;
    if (parentRenderer.style().preserveNewline()) // pre/pre-wrap/pre-line always make renderers.
        return true;

    CheckedPtr previousRenderer = renderingParent.previousChildRenderer;
    if (previousRenderer && previousRenderer->isBR()) // <span><br/> <br/></span>
        return false;

    if (parentRenderer.isInlineBox()) {
        // <span><div/> <div/></span>
        if (previousRenderer && !previousRenderer->isInline() && !previousRenderer->isOutOfFlowPositioned())
            return false;

        return true;
    }

    auto wouldBeLeadingWhiteSpaceOnLine = [&] {
        if (!parentRenderer.isRenderBlock())
            return false;

        if (!previousRenderer)
            return !parentRenderer.childrenInline();

        if (previousRenderer->parent() == &parentRenderer) {
            if (!parentRenderer.childrenInline())
                return !previousRenderer->isInline();
            if (parentRenderer.isAnonymous())
                return false;
            // Out-of-flow and floating boxes do not end the line, so they can't tell us whether anything precedes
            // this white space on it. Ask the nearest sibling that participates in the flow instead.
            auto isFirstInlineContentAfterBlock = [&] {
                // <div container>text<div></div><div out-of-flow></div> </div>
                // While the trailing whitespace in not the first inline content in this container ('text' is)
                // it is still considered trimmable as it is the first inline content after a in-flow block.
                for (CheckedPtr sibling = previousRenderer; sibling; sibling = sibling->previousSibling()) {
                    if (sibling->isOutOfFlowPositioned() || sibling->isFloating())
                        continue;
                    return !sibling->isInline();
                }
                // Nothing in flow before this white space: it is at the start of the first line.
                return true;
            };
            return isFirstInlineContentAfterBlock();
        }

        if (auto* parent = previousRenderer->parent(); parent->isAnonymous())
            return !parent->childrenInline() && !previousRenderer->isInline();

        // Can't tell yet.
        return false;
    };
    if (wouldBeLeadingWhiteSpaceOnLine())
        return false;

    return renderingParent.hasPrecedingInFlowChild;
}

void RenderTreeUpdater::createTextRenderer(Text& textNode, const Style::TextUpdate* textUpdate)
{
    ASSERT(!textNode.renderer());

    auto& renderTreePosition = this->renderTreePosition();
    auto textRenderer = textNode.createTextRenderer();

    renderTreePosition.computeNextSibling(textNode);

    if (!renderTreePosition.parent().isChildAllowed(*textRenderer, protect(renderTreePosition.parent().style())))
        return;

    textNode.setRenderer(textRenderer.get());

    // Text inherits from its DOM parent, so it gets the style of a display: contents parent from the resolver.
    // This supports "<div style='display:contents;color:green'>text</div>" type cases.
    if (textUpdate && textUpdate->inheritedDisplayContentsStyle && *textUpdate->inheritedDisplayContentsStyle) {
        auto style = Style::ComputedStyle::clone(protect(**textUpdate->inheritedDisplayContentsStyle));
        textRenderer->setStyleInheritedFromDisplayContentsParent(WTF::move(style));
    }

    m_builder.attach(renderTreePosition.parent(), WTF::move(textRenderer), protect(renderTreePosition.nextSibling()));

    CheckedPtr textManipulationController = m_document->textManipulationControllerIfExists();
    if (textManipulationController) [[unlikely]]
        textManipulationController->didAddOrCreateRendererForNode(textNode);

    if (CheckedPtr cache = m_document->axObjectCache())
        cache->onRendererCreated(textNode);
}

void RenderTreeUpdater::updateTextRenderer(Text& text, const Style::TextUpdate* textUpdate, const ContainerNode* root)
{
    bool needsRenderer = textRendererIsNeeded(text);

    if (CheckedPtr existingRenderer = text.renderer()) {
        if (textUpdate && textUpdate->inheritedDisplayContentsStyle) {
            if (auto& newStyle = *textUpdate->inheritedDisplayContentsStyle) {
                auto style = Style::ComputedStyle::clone(*newStyle);
                existingRenderer->setStyleInheritedFromDisplayContentsParent(WTF::move(style));
            } else
                existingRenderer->clearStyleInheritedFromDisplayContentsParent();
        }

        if (needsRenderer) {
            if (textUpdate)
                existingRenderer->setTextWithOffset(text.data(), textUpdate->offset);
            return;
        }
    }

    if (text.renderer()) {
        tearDownTextRenderer(text, root, m_builder);
        renderingParent().didCreateOrDestroyChildRenderer = true;
        return;
    }
    if (!needsRenderer)
        return;
    createTextRenderer(text, textUpdate);
    renderingParent().didCreateOrDestroyChildRenderer = true;
}

void RenderTreeUpdater::storePreviousRenderer(Node& node)
{
    if (!node.renderer())
        return;
    ASSERT(renderingParent().previousChildRenderer.get() != node.renderer());
    renderingParent().previousChildRenderer = node.renderer();
    if (node.renderer()->isInFlow())
        renderingParent().hasPrecedingInFlowChild = true;
}

RenderTreeDocumentState RenderTreeUpdater::documentState(const Document& document)
{
    return {
        .compatibilityMode = document.compatibilityMode(),
        .deviceScaleFactor = document.deviceScaleFactor(),
        .pixelSnappingScaleFactor = document.pixelSnappingScaleFactor(),
        .printing = document.printing(),
        .paginated = document.paginated(),
        .needsGridIntrinsicMinimumsToUseMinimumContributionQuirk = document.quirks().needsGridIntrinsicMinimumsToUseMinimumContributionQuirk(),
        .documentClasses = document.documentClasses(),
    };
}

RenderTreePageSettings RenderTreeUpdater::pageSettings(const Document& document)
{
    auto& settings = document.settings();
    return {
        .anonymousBlockGenerationDisabled = settings.anonymousBlockGenerationDisabled(),
        .animatedImageAsyncDecodingEnabled = settings.animatedImageAsyncDecodingEnabled(),
        .appleMailPaginationQuirkEnabled = settings.appleMailPaginationQuirkEnabled(),
        .backgroundShouldExtendBeyondPage = settings.backgroundShouldExtendBeyondPage(),
        .caretBrowsingEnabled = settings.caretBrowsingEnabled(),
        .coreMathMLDeprecateLegacyMathvariant = settings.coreMathMLDeprecateLegacyMathvariant(),
        .coreMathMLEnabled = settings.coreMathMLEnabled(),
        .cssAlignmentBaselineOnInlineBoxesEnabled = settings.cssAlignmentBaselineOnInlineBoxesEnabled(),
        .cssMarkerContentEnabled = settings.cssMarkerContentEnabled(),
        .cssScrollAnchoringEnabled = settings.cssScrollAnchoringEnabled(),
        .fixedBackgroundsPaintRelativeToDocument = settings.fixedBackgroundsPaintRelativeToDocument(),
#if ENABLE(FORM_CONTROL_REFRESH)
        .formControlRefreshEnabled = settings.formControlRefreshEnabled(),
#endif
        .gridFormattingContextIntegrationEnabled = settings.gridFormattingContextIntegrationEnabled(),
        .imageSubsamplingEnabled = settings.imageSubsamplingEnabled(),
        .incompleteImageBorderEnabled = settings.incompleteImageBorderEnabled(),
        .largeImageAsyncDecodingEnabled = settings.largeImageAsyncDecodingEnabled(),
        .layerBasedSVGEngineEnabled = settings.layerBasedSVGEngineEnabled(),
        .layerBasedSVGEngineForceLayerCreationEnabled = settings.layerBasedSVGEngineForceLayerCreationEnabled(),
        .legacyLineLayoutVisualCoverageEnabled = settings.legacyLineLayoutVisualCoverageEnabled(),
        .punchOutWhiteBackgroundsInDarkMode = settings.punchOutWhiteBackgroundsInDarkMode(),
        .selectionPaintWithoutOverlapEnabled = settings.selectionPaintWithoutOverlapEnabled(),
        .shouldPrintBackgrounds = settings.shouldPrintBackgrounds(),
        .textShapingAcrossInlineBoxes = settings.textShapingAcrossInlineBoxes(),
    };
}

void RenderTreeUpdater::updateRenderViewStyle()
{
    CheckedRef renderView = *m_document->renderView();
    renderView->setDocumentState(documentState(m_document));
    renderView->setPageSettings(pageSettings(m_document));

    if (m_styleUpdate->initialContainingBlockUpdate()) {
        auto style = Style::ComputedStyle::clone(protect(*m_styleUpdate->initialContainingBlockUpdate()));
        renderView->setStyle(WTF::move(style));
    }
}

static void invalidateRebuildRootIfNeeded(Node& node)
{
    RefPtr ancestor = findRenderingAncestor(node);
    if (!ancestor)
        return;
    if (!RenderTreeBuilder::isRebuildRootForChildren(*ancestor->renderer()))
        return;
    ancestor->invalidateRenderer();
}

void RenderTreeUpdater::tearDownRenderers(Element& root, TeardownType teardownType)
{
    if (!root.renderer() && !root.hasDisplayContents())
        return;
    CheckedPtr view = root.document().renderView();
    if (!view)
        return;

    RenderTreeBuilder builder(*view);
    tearDownRenderers(root, teardownType, builder);
    invalidateRebuildRootIfNeeded(root);
}

void RenderTreeUpdater::tearDownRenderers(Element& root)
{
    tearDownRenderers(root, TeardownType::Full);
}

void RenderTreeUpdater::tearDownRenderersForDisplayNoneFrame(Element& root)
{
    tearDownRenderers(root, TeardownType::RendererUpdate);
}

void RenderTreeUpdater::tearDownRenderersForShadowRootInsertion(Element& host)
{
    ASSERT(!host.shadowRoot());
    tearDownRenderers(host, TeardownType::FullAfterShadowRootInsertion);
}

void RenderTreeUpdater::tearDownRenderersAfterSlotChange(Element& host)
{
    ASSERT(host.shadowRoot());
    CheckedPtr view = host.document().renderView();
    if (!view)
        return;

    if (!host.renderer() && !host.hasDisplayContents())
        return;

    RenderTreeBuilder builder(*view);

    tearDownDescendantRenderers(host, TeardownType::RendererUpdate, builder);

    // Remove any remaining child renderers (pseudo-elements like ::picker-icon,
    // ::before, ::after, anonymous blocks, etc.) so they get recreated at the
    // correct position when the tree is rebuilt.
    if (CheckedPtr hostRenderer = host.renderer()) {
        while (hostRenderer->firstChild()) {
            // destroy() deletes the renderer, so it cannot be protected.
            SUPPRESS_UNCHECKED_ARG builder.destroy(*hostRenderer->firstChild());
        }
    }
}

void RenderTreeUpdater::tearDownRenderersAfterSlotReassignment(Element& element)
{
    tearDownRenderers(element, TeardownType::RendererUpdate);
}

void RenderTreeUpdater::tearDownRenderer(Text& text)
{
    CheckedPtr view = text.document().renderView();
    if (!view)
        return;

    RenderTreeBuilder builder(*view);
    tearDownTextRenderer(text, nullptr, builder);
    invalidateRebuildRootIfNeeded(text);
}

enum class DidRepaintAndMarkContainingBlock : bool { No, Yes };
static std::optional<DidRepaintAndMarkContainingBlock> repaintAndMarkContainingBlockDirtyBeforeTearDown(const Element& root, auto composedTreeDescendantsIterator)
{
    CheckedPtr destroyRootRenderer = root.renderer();
    if (destroyRootRenderer && destroyRootRenderer->renderTreeBeingDestroyed())
        return { };

    auto markContainingBlockDirty = [&](auto& renderer) {
        CheckedPtr container = renderer.container();
        if (!container) {
            ASSERT_NOT_REACHED();
            renderer.setNeedsLayout();
            return;
        }
        if (!renderer.isOutOfFlowPositioned()) {
            container->setChildNeedsLayout();
            container->invalidateContentLogicalWidths();
            return;
        }
        container->setNeedsLayoutForOverflowChange();
    };

    auto repaintBackdropIfApplicable = [&](auto& renderer) {
        if (CheckedPtr backdropRenderer = renderer.pseudoElementRenderer(PseudoElementType::Backdrop).get())
            backdropRenderer->repaint(RenderObject::ForceRepaint::Yes);
    };

    auto repaintRoot = [&](auto& destroyRoot) {
        if (destroyRoot.isBody()) {
            protect(destroyRoot.view())->repaintRootContents();
            return;
        }
        auto shouldForceRepaint = [&] {
            CheckedPtr destroyRootWithLayer = dynamicDowncast<RenderLayerModelObject>(destroyRoot);
            if (!destroyRootWithLayer || !destroyRootWithLayer->hasLayer())
                return false;

            // When any subtree repaint is propagated to this destroy root layer, we have to force it here
            // as this layer will not be around to issue it _after_ layout.
            // We also need to force repaint on a non-inflow box as the parent layer with full-repaint status would not
            // necessarily enclose this box.
            return destroyRootWithLayer->layer()->needsFullRepaint() || destroyRootWithLayer->isOutOfFlowPositioned();
        };

        auto repaintUsingCachedRectIfNeeded = [&] {
            if (!destroyRoot.hasLayer() || !destroyRoot.isOutOfFlowPositioned())
                return false;
            CheckedPtr container = destroyRoot.container();
            if (!container || !container->isInFlowPositioned() || !container->isInlineBox())
                return false;
            CheckedPtr layer = downcast<RenderLayerModelObject>(destroyRoot).layer();
            auto cachedRepaintRect = layer->cachedClippedOverflowRect();
            if (!cachedRepaintRect)
                return false;
            destroyRoot.repaintUsingContainer(layer->repaintContainer(), *cachedRepaintRect, RenderObject::ClipRepaintToLayer::No);
            return true;
        };
        if (repaintUsingCachedRectIfNeeded())
            return;

        destroyRoot.repaint(shouldForceRepaint() ? RenderObject::ForceRepaint::Yes : RenderObject::ForceRepaint::No);
    };

    if (destroyRootRenderer) {
        repaintRoot(*destroyRootRenderer);
        repaintBackdropIfApplicable(*destroyRootRenderer);
        markContainingBlockDirty(*destroyRootRenderer);
    }

    for (auto it = composedTreeDescendantsIterator.begin(), end = composedTreeDescendantsIterator.end(); it != end; ++it) {
        CheckedPtr renderer = it->renderer();
        if (!renderer)
            continue;

        // If child is the start or end of the selection, then clear the selection to
        // avoid problems of invalid pointers.
        if (renderer->isSelectionBorder())
            protect(renderer->frame().selection())->setNeedsSelectionUpdate();

        CheckedPtr renderElement = dynamicDowncast<RenderElement>(WTF::move(renderer));
        if (!renderElement)
            continue;

        auto shouldRepaint = [&] {
            if (!renderElement->everHadLayout())
                return false;
            if (renderElement->style().opacity().isTransparent())
                return false;
            if (renderElement->isOutOfFlowPositioned())
                return destroyRootRenderer != renderElement->containingBlock() || !destroyRootRenderer->hasNonVisibleOverflow();
            if (renderElement->isFloating() || renderElement->isPositioned())
                return !destroyRootRenderer || !destroyRootRenderer->hasNonVisibleOverflow();
            return false;
        };
        if (shouldRepaint())
            renderElement->repaint();
        repaintBackdropIfApplicable(*renderElement);
        if (renderElement->isOutOfFlowPositioned()) {
            // FIXME: Ideally we would check if containing block is the destory root or a descendent of the destroy root.
            markContainingBlockDirty(*renderElement);
        }
    }
    return destroyRootRenderer ? DidRepaintAndMarkContainingBlock::Yes : DidRepaintAndMarkContainingBlock::No;
}

template<RenderTreeUpdater::TeardownScope scope>
void RenderTreeUpdater::tearDownRenderersInternal(Element& root, TeardownType teardownType, RenderTreeBuilder& builder)
{
    Vector<Element*, 30> teardownStack;

    auto push = [&](Element& element) {
        if constexpr (scope == TeardownScope::DescendantsOnly) {
            if (&element == &root) {
                teardownStack.append(&element);
                return;
            }
        }
        if (element.hasCustomStyleResolveCallbacks())
            element.willDetachRenderers();
        teardownStack.append(&element);
    };

    auto pop = [&](unsigned depth, NeedsRepaintAndLayout needsRepaintAndLayout) {
        while (teardownStack.size() > depth) {
            Ref element = *teardownStack.takeLast();

            if constexpr (scope == TeardownScope::DescendantsOnly) {
                if (element.ptr() == &root)
                    continue;
            }

            auto styleable = Styleable::fromElement(element.get());

            // Make sure we don't leave any renderers behind in nodes outside the composed tree.
            // See ComposedTreeIterator::ComposedTreeIterator().
            if (is<HTMLSlotElement>(element.get()) || element->shadowRoot())
                tearDownLeftoverChildrenOfComposedTree(element.get(), builder);

            switch (teardownType) {
            case TeardownType::FullAfterShadowRootInsertion:
                if (element.ptr() == &root) {
                    // Keep animations going on the host.
                    styleable.willChangeRenderer();
                    break;
                }
                element->clearHoverAndActiveStatusBeforeDetachingRenderer();
                break;
            case TeardownType::Full:
                styleable.cancelStyleOriginatedAnimations();
                element->clearHoverAndActiveStatusBeforeDetachingRenderer();
                break;
            case TeardownType::RendererUpdateCancelingAnimations:
                styleable.cancelStyleOriginatedAnimations();
                break;
            case TeardownType::RendererUpdate:
                styleable.willChangeRenderer();
                break;
            }

            GeneratedContent::removeBeforePseudoElement(element.get(), builder);
            GeneratedContent::removeAfterPseudoElement(element.get(), builder);

            if (!is<PseudoElement>(element.get())) {
                // ::before and ::after cannot have a ::marker pseudo-element addressable via
                // CSS selectors, and as such cannot possibly have animations on them. Additionally,
                // we cannot create a Styleable with a PseudoElement.
                if (CheckedPtr renderListItem = dynamicDowncast<RenderListItem>(element->renderer())) {
                    if (renderListItem->markerRenderer())
                        Styleable(element.get(), Style::PseudoElementIdentifier { PseudoElementType::Marker }).cancelStyleOriginatedAnimations();
                }
            }

            if (element->renderer()) {
                if (needsRepaintAndLayout == NeedsRepaintAndLayout::Yes) {
                    CheckedPtr renderer = element->renderer();
                    renderer->repaint();
                    if (CheckedPtr parent = renderer->parent()) {
                        parent->setChildNeedsLayout();
                        parent->invalidateContentLogicalWidths();
                    }
                }
                if (auto backdropRenderer = protect(element->renderer())->pseudoElementRenderer(PseudoElementType::Backdrop)) {
                    // The renderer is destroyed by this call, so it cannot be protected.
                    SUPPRESS_UNCHECKED_ARG builder.destroyAndCleanUpAnonymousWrappers(*backdropRenderer, nullptr);
                }
                // destroyAndCleanUpAnonymousWrappers() deletes the renderer, which may also be the root's renderer, so neither can be protected.
                SUPPRESS_UNCHECKED_ARG builder.destroyAndCleanUpAnonymousWrappers(*element->renderer(), root.renderer());
                element->setRenderer(nullptr);
            }

            // The stored style is only valid while the render tree update reaches the element.
            element->clearDisplayContentsOrNoneStyle();

            if (element->hasCustomStyleResolveCallbacks())
                element->didDetachRenderers();
        }
    };

    push(root);

    auto descendants = composedTreeDescendants(root);
    auto didRepaintRoot = repaintAndMarkContainingBlockDirtyBeforeTearDown(root, descendants);
    auto needsDescendantRepaintAndLayout = !didRepaintRoot || *didRepaintRoot == DidRepaintAndMarkContainingBlock::Yes ? NeedsRepaintAndLayout::No : NeedsRepaintAndLayout::Yes;
    for (auto it = descendants.begin(), end = descendants.end(); it != end; ++it) {
        pop(it.depth(), needsDescendantRepaintAndLayout);

        if (RefPtr text = dynamicDowncast<Text>(*it)) {
            tearDownTextRenderer(*text, &root, builder, needsDescendantRepaintAndLayout);
            continue;
        }

        SUPPRESS_UNCOUNTED_ARG push(downcast<Element>(*it));
    }

    pop(0, needsDescendantRepaintAndLayout);

    if constexpr (scope == TeardownScope::IncludingRoot)
        tearDownLeftoverPaginationRenderersIfNeeded(root, builder);
}

void RenderTreeUpdater::tearDownRenderers(Element& root, TeardownType teardownType, RenderTreeBuilder& builder)
{
    tearDownRenderersInternal<TeardownScope::IncludingRoot>(root, teardownType, builder);
}

void RenderTreeUpdater::tearDownDescendantRenderers(Element& root, TeardownType teardownType, RenderTreeBuilder& builder)
{
    tearDownRenderersInternal<TeardownScope::DescendantsOnly>(root, teardownType, builder);
}

void RenderTreeUpdater::tearDownTextRenderer(Text& text, const ContainerNode* root, RenderTreeBuilder& builder, NeedsRepaintAndLayout needsRepaintAndLayout)
{
    if (!text.renderer())
        return;
    if (needsRepaintAndLayout == NeedsRepaintAndLayout::Yes) {
        CheckedPtr renderer = text.renderer();
        renderer->repaint();
        if (CheckedPtr parent = renderer->parent()) {
            parent->setChildNeedsLayout();
            parent->invalidateContentLogicalWidths();
        }
    }
    // destroyAndCleanUpAnonymousWrappers() deletes the renderer, so it cannot be protected.
    SUPPRESS_UNCHECKED_ARG builder.destroyAndCleanUpAnonymousWrappers(*text.renderer(), root ? protect(root->renderer()) : nullptr);
    text.setRenderer(nullptr);
}

void RenderTreeUpdater::tearDownLeftoverPaginationRenderersIfNeeded(Element& root, RenderTreeBuilder& builder)
{
    if (&root != root.document().documentElement())
        return;
    WeakPtr renderView = root.document().renderView();
    for (WeakPtr child = renderView->firstChild(); child;) {
        WeakPtr nextSibling = child->nextSibling();
        if (is<RenderMultiColumnFlow>(*child)) {
            ASSERT(renderView->multiColumnFlow());
            renderView->clearMultiColumnFlow();
            // destroyAndCleanUpAnonymousWrappers() deletes the renderer, so it cannot be protected.
            SUPPRESS_UNCHECKED_ARG builder.destroyAndCleanUpAnonymousWrappers(*child, protect(root.renderer()));
        } else if (is<RenderMultiColumnSet>(*child)) {
            // destroyAndCleanUpAnonymousWrappers() deletes the renderer, so it cannot be protected.
            SUPPRESS_UNCHECKED_ARG builder.destroyAndCleanUpAnonymousWrappers(*child, protect(root.renderer()));
        }
        child = WTF::move(nextSibling);
    }
    ASSERT(!renderView->multiColumnFlow());
}

void RenderTreeUpdater::tearDownLeftoverChildrenOfComposedTree(Element& element, RenderTreeBuilder& builder)
{
    for (RefPtr child = element.firstChild(); child; child = child->nextSibling()) {
        if (!child->renderer())
            continue;
        if (RefPtr text = dynamicDowncast<Text>(*child)) {
            tearDownTextRenderer(*text, &element, builder, NeedsRepaintAndLayout::No);
            continue;
        }
        if (RefPtr element = dynamicDowncast<Element>(*child))
            tearDownRenderers(*element, TeardownType::Full, builder);
    }
}

RenderView& RenderTreeUpdater::renderView()
{
    return *m_document->renderView();
}

void RenderTreeUpdater::destroyAndCancelAnimationsForSubtree(RenderElement& renderer)
{
    auto styleable = Styleable::fromRenderer(renderer);
    if (styleable)
        styleable->cancelStyleOriginatedAnimations();

    for (CheckedRef descendant : descendantsOfType<RenderElement>(renderer)) {
        auto styleable = Styleable::fromRenderer(descendant);
        if (styleable)
            styleable->cancelStyleOriginatedAnimations();
    }

    m_builder.destroy(renderer);
}

}
