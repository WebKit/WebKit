/*
 * Copyright (C) 2017-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2015 Google Inc. All rights reserved.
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
#include "RenderTreeBuilder.h"

#include "AXObjectCache.h"
#include "CounterDirectives.h"
#include "DocumentView.h"
#include "FrameSelection.h"
#include "HTMLMarqueeElement.h"
#include "LayoutIntegrationLineLayout.h"
#include "LegacyRenderSVGContainer.h"
#include "LegacyRenderSVGRoot.h"
#include "LocalFrame.h"
#include "NodeInlines.h"
#include "LocalFrameViewInlines.h"
#include "LocalFrameViewLayoutContext.h"
#include "PlacedFloats.h"
#include "RenderBlockFlowInlines.h"
#include "RenderBlockInlines.h"
#include "RenderCounter.h"
#include "RenderDescendantIterator.h"
#include "RenderElement.h"
#include "RenderElementInlines.h"
#include "RenderEmbeddedObject.h"
#include "RenderFlexibleBox.h"
#include "RenderGrid.h"
#include "RenderHTMLCanvas.h"
#include "RenderLayer.h"
#include "RenderLineBreak.h"
#include "RenderMathMLFenced.h"
#include "RenderMultiColumnFlow.h"
#include "RenderMultiColumnSet.h"
#include "RenderMultiColumnSpannerPlaceholder.h"
#include "RenderObjectInlines.h"
#include "RenderObjectTypeSwitch.h"
#include "RenderReplaced.h"
#include "RenderSVGInline.h"
#include "RenderSVGRoot.h"
#include "RenderSVGText.h"
#include "RenderTable.h"
#include "RenderTableCell.h"
#include "RenderTableRow.h"
#include "RenderTableSection.h"
#include "RenderText.h"
#include "RenderTextFragment.h"
#include "RenderTreeBuilderBlock.h"
#include "RenderTreeBuilderBlockFlow.h"
#include "RenderTreeBuilderCanvas.h"
#include "RenderTreeBuilderFirstLetter.h"
#include "RenderTreeBuilderFormControls.h"
#include "RenderTreeBuilderInline.h"
#include "RenderTreeBuilderList.h"
#include "RenderTreeBuilderMathML.h"
#include "RenderTreeBuilderMultiColumn.h"
#include "RenderTreeBuilderRuby.h"
#include "RenderTreeBuilderSVG.h"
#include "RenderTreeBuilderTable.h"
#include "RenderTreeMutationDisallowedScope.h"
#include "RenderVideo.h"
#include "RenderView.h"
#include "Settings.h"
#include "StyleComputedStyle+GettersInlines.h"
#include <wtf/SetForScope.h>

namespace WebCore {

RenderTreeBuilder* RenderTreeBuilder::s_current;

static bool isRenderMarquee(const RenderObject& renderer)
{
    if (auto* renderElement = dynamicDowncast<RenderElement>(renderer)) {
        if (auto* marquee = dynamicDowncast<HTMLMarqueeElement>(renderElement->element()))
            return marquee->hasRenderMarquee();
    }
    return false;
}

static bool isWithinNeverLaidOutRenderMarqueeSubtree(const RenderObject& renderer)
{
    for (CheckedPtr renderObject = &renderer; renderObject && !renderObject->everHadLayout(); renderObject = renderObject->parent()) {
        if (isRenderMarquee(*renderObject))
            return true;
    }
    return false;
}

enum class IsRemoval : bool { No, Yes };
static void invalidateLineLayout(RenderObject& renderer, IsRemoval isRemoval)
{
    CheckedPtr container = LayoutIntegration::LineLayout::blockContainer(renderer);
    if (!container)
        return;

    if (isRemoval == IsRemoval::Yes && !renderer.everHadLayout()
        && !isWithinNeverLaidOutRenderMarqueeSubtree(renderer)) {
        // Certain mutations can make renderer to be removed before running layout. In such cases we don't have to try to
        // run invalidation only remove it from layout tree, unless the line layout asks for full invalidation.
        // One exception is for RenderMarquee, which may have run preferred width computation without performing layout.
        bool needsInvalidation = false;
        if (CheckedPtr inlineLayout = container->inlineLayout())
            needsInvalidation = !inlineLayout->removedFromTree(renderer);
        // invalidateLineLayout() destroys the line layout, so it must not be protected across the call.
        if (needsInvalidation)
            container->invalidateLineLayout(RenderBlockFlow::InvalidationReason::InsertionOrRemoval);
        return;
    }

    auto shouldInvalidateLineLayout = [&](auto& inlineLayout) {
        if (LayoutIntegration::LineLayout::shouldInvalidateLineLayoutAfterTreeMutation(*container, renderer, inlineLayout, isRemoval == IsRemoval::Yes))
            return true;
        if (isRemoval == IsRemoval::Yes)
            return !inlineLayout.removedFromTree(renderer);
        return !inlineLayout.insertedIntoTree(renderer);
    };
    bool needsInvalidation = false;
    if (CheckedPtr inlineLayout = container->inlineLayout())
        needsInvalidation = shouldInvalidateLineLayout(*inlineLayout);
    if (needsInvalidation)
        container->invalidateLineLayout(RenderBlockFlow::InvalidationReason::InsertionOrRemoval);
}

// The layout box is part of the renderer. When a removal doesn't go through the line layout, the line layout that refers to the box goes instead.
static void destroyLineLayoutReferringTo(const RenderObject& renderer)
{
    if (!LayoutIntegration::LineLayout::containing(renderer))
        return;
    if (CheckedPtr container = LayoutIntegration::LineLayout::blockContainer(renderer))
        container->destroyLineLayout();
}

NODELETE static void getInlineRun(RenderObject* start, RenderObject* boundary, RenderObject*& inlineRunStart, RenderObject*& inlineRunEnd)
{
    // Beginning at |start| we find the largest contiguous run of inlines that
    // we can. We denote the run with start and end points, |inlineRunStart|
    // and |inlineRunEnd|. Note that these two values may be the same if
    // we encounter only one inline.
    //
    // We skip any non-inlines we encounter as long as we haven't found any
    // inlines yet.
    //
    // |boundary| indicates a non-inclusive boundary point. Regardless of whether |boundary|
    // is inline or not, we will not include it in a run with inlines before it. It's as though we encountered
    // a non-inline.

    // Start by skipping as many non-inlines as we can.
    auto* curr = start;
    bool sawInline;
    do {
        while (curr && (!(curr->isInline() || curr->isFloatingOrOutOfFlowPositioned()) || curr->isOutsideListMarker()))
            curr = curr->nextSibling();

        inlineRunStart = inlineRunEnd = curr;

        if (!curr)
            return; // No more inline children to be found.

        sawInline = curr->isInline();

        curr = curr->nextSibling();
        while (curr && (curr->isInline() || curr->isFloatingOrOutOfFlowPositioned()) && !curr->isOutsideListMarker() && (curr != boundary)) {
            inlineRunEnd = curr;
            if (curr->isInline())
                sawInline = true;
            curr = curr->nextSibling();
        }
    } while (!sawInline);
}

RenderTreeBuilder::RenderTreeBuilder(RenderView& view)
    : m_view(view)
    , m_firstLetterBuilder(makeUniqueRef<FirstLetter>(*this))
    , m_listBuilder(makeUniqueRef<List>(*this))
    , m_multiColumnBuilder(makeUniqueRef<MultiColumn>(*this))
    , m_tableBuilder(makeUniqueRef<Table>(*this))
    , m_rubyBuilder(makeUniqueRef<Ruby>(*this))
    , m_formControlsBuilder(makeUniqueRef<FormControls>(*this))
    , m_blockBuilder(makeUniqueRef<Block>(*this))
    , m_blockFlowBuilder(makeUniqueRef<BlockFlow>(*this))
    , m_inlineBuilder(makeUniqueRef<Inline>(*this))
    , m_svgBuilder(makeUniqueRef<SVG>(*this))
    , m_canvasBuilder(makeUniqueRef<Canvas>(*this))
#if ENABLE(MATHML)
    , m_mathMLBuilder(makeUniqueRef<MathML>(*this))
#endif
{
    RELEASE_ASSERT(!s_current || m_view.ptr() != s_current->m_view.ptr());
    m_previous = s_current;
    s_current = this;
}

const RenderView& RenderTreeBuilder::view() const
{
    return m_view.get();
}

RenderTreeBuilder::~RenderTreeBuilder()
{
    // Normally a no-op: RenderTreeUpdater::commit() has already done this. It is here for the tree changes that run
    // with no render tree update in flight, tearing renderers down for a subtree that is leaving the composed tree
    // (ContainerNode::destroyRenderTreeIfNeeded()), since those build a RenderTreeBuilder of their own.
    // FIXME: Remove once those sites are driven by the render tree update, see RenderTreeBuilder::current().
    updateListMarkerContents();
    s_current = m_previous;
}

void RenderTreeBuilder::addListItemNeedingMarkerUpdate(RenderListItem& listItem)
{
    m_listItemsNeedingMarkerUpdate.add(listItem);
}

void RenderTreeBuilder::updateListMarkerContents()
{
    // A marker's text is made of its list item's list-item counter value, which is only settled once the tree is done
    // changing: inserting or removing a list item renumbers every item after it.
    while (!m_listItemsNeedingMarkerUpdate.computeIsEmpty()) {
        for (CheckedRef listItem : std::exchange(m_listItemsNeedingMarkerUpdate, { }))
            listItem->updateMarkerContent();
    }
}

bool RenderTreeBuilder::isRebuildRootForChildren(const RenderElement& renderer)
{
    // If a (non-anonymous) child is added or removed to a rebuild root then we'll rebuild the full
    // subtree instead of trying to maintain the correct anonymous box structure on per-child basis.
    // This can greatly simplify the code needed to maintain the correct structure.

    auto display = renderer.style().display();
    if (display == Style::DisplayType::InlineRuby || display == Style::DisplayType::BlockRuby)
        return true;

    return false;
}

void RenderTreeBuilder::destroy(RenderObject& renderer, CanCollapseAnonymousBlock canCollapseAnonymousBlock)
{
    RELEASE_ASSERT(RenderTreeMutationDisallowedScope::isMutationAllowed());
    ASSERT(renderer.parent());
    ASSERT_WITH_SECURITY_IMPLICATION(!renderer.beingDestroyed());

    auto notifyDescendantRenderersBeforeSubtreeTearDownIfApplicable = [&] {
        if (renderer.renderTreeBeingDestroyed())
            return;
        auto* rendererToDelete = dynamicDowncast<RenderElement>(renderer);
        if (!rendererToDelete || !rendererToDelete->firstChild())
            return;

        for (CheckedRef descendant : descendantsOfType<RenderObject>(*rendererToDelete))
            descendant->willBeRemovedFromTree();
    };
    notifyDescendantRenderersBeforeSubtreeTearDownIfApplicable();

    auto toDestroy = detach(*protect(renderer.parent()), renderer, WillBeDestroyed::Yes, canCollapseAnonymousBlock);

    if (auto* textFragment = dynamicDowncast<RenderTextFragment>(renderer))
        firstLetterBuilder().cleanupOnDestroy(*textFragment);

    auto tearDownSubTreeIfApplicable = [&] {
        CheckedPtr rendererToDelete = dynamicDowncast<RenderElement>(toDestroy);
        if (!rendererToDelete)
            return;

        auto subtreeTearDownType = SetForScope { m_tearDownType, TearDownType::SubtreeWithRootAlreadyDetached };
        while (rendererToDelete->firstChild()) {
            if (RefPtr node = rendererToDelete->firstChild()->node())
                node->setRenderer(nullptr);
            // destroy() deletes the renderer, so it cannot be protected.
            SUPPRESS_UNCHECKED_ARG destroy(*rendererToDelete->firstChild());
        }
    };
    // FIXME: webkit.org/b/182909.
    tearDownSubTreeIfApplicable();

    auto delayDestroyRendererIfApplicable = [&] {
        if (view().layoutContext().immediateRendererDestructionEnabledForTesting()) [[unlikely]]
            return;
        CheckedRef rendererToDelete = *toDestroy;
        if (protect(rendererToDelete->view().layoutContext())->addToDetachedRendererList(WTF::move(toDestroy))) {
            // As RenderObject::destroy() does.
            if (CheckedPtr element = dynamicDowncast<RenderElement>(rendererToDelete))
                element->clearViewRegistrations();
            rendererToDelete->willBeDestroyed();
            rendererToDelete->setIsBeingDestroyed();
            rendererToDelete->weakPtrFactory().revokeAll();
        }
    };
    delayDestroyRendererIfApplicable();
}

void RenderTreeBuilder::attach(RenderElement& parent, RenderPtr<RenderObject> child, RenderObject* beforeChild)
{
    reportVisuallyNonEmptyContent(parent, *child);
    ASSERT_WITH_SECURITY_IMPLICATION(!parent.beingDestroyed());
    ASSERT(child);
    attachInternal(parent, WTF::move(child), beforeChild);
}

void RenderTreeBuilder::attachInternal(RenderElement& parent, RenderPtr<RenderObject> child, RenderObject* beforeChild)
{
    auto insertRecursiveIfNeeded = [&](RenderElement& parentCandidate) {
        if (&parent == &parentCandidate) {
            // Parents inside multicols can't call internal attach directly.
            if (CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(parent); blockFlow && blockFlow->multiColumnFlow()) {
                blockFlowBuilder().attach(*blockFlow, WTF::move(child), beforeChild);
                return;
            }
            attachToRenderElement(parent, WTF::move(child), beforeChild);
            return;
        }
        attachInternal(parentCandidate, WTF::move(child), beforeChild);
    };

    ASSERT(&parent.view() == m_view.ptr());

    if (CheckedPtr beforeChildBox = dynamicDowncast<RenderBox>(beforeChild)) {
        // Adjust the beforeChild if it happens to be a spanner and the its actual location is inside the fragmented flow.
        if (CheckedPtr enclosingFragmentedFlow = parent.enclosingFragmentedFlow()) {
            auto columnSpannerPlaceholderForBeforeChild = [&]() -> RenderMultiColumnSpannerPlaceholder* {
                auto* multiColumnFlow = dynamicDowncast<RenderMultiColumnFlow>(enclosingFragmentedFlow);
                return multiColumnFlow ? multiColumnFlow->findColumnSpannerPlaceholder(*beforeChildBox) : nullptr;
            };

            if (auto* spannerPlaceholder = columnSpannerPlaceholderForBeforeChild())
                beforeChild = spannerPlaceholder;
        }
    }

    if (!is<RenderSVGText>(parent) && (parent.style().display() == Style::DisplayType::InlineRuby || parent.style().display() == Style::DisplayType::BlockRuby)) {
        CheckedRef parentCandidate = rubyBuilder().findOrCreateParentForStyleBasedRubyChild(parent, *child, beforeChild);
        if (parentCandidate.ptr() == &parent) {
            rubyBuilder().attachForStyleBasedRuby(parentCandidate, WTF::move(child), beforeChild);
            return;
        }
        insertRecursiveIfNeeded(parentCandidate);
        return;
    }

    switchOnType(parent,
        [&](RenderSVGText& text) {
            svgBuilder().attach(text, WTF::move(child), beforeChild);
        },
        [&](RenderBlockFlow& blockFlow) {
            blockFlowBuilder().attach(blockFlow, WTF::move(child), beforeChild);
        },
        [&](RenderTableRow& row) {
            WeakPtr parentCandidate = tableBuilder().findOrCreateParentForChild(row, *child, beforeChild).ptr();
            if (parentCandidate.get() == &parent) {
                tableBuilder().attach(row, WTF::move(child), beforeChild);
                return;
            }
            // Attaching to the parent candidate may destroy it (e.g. Block::removeLeftoverAnonymousBlock()), so it cannot be protected.
            SUPPRESS_UNCHECKED_ARG insertRecursiveIfNeeded(*parentCandidate);
        },
        [&](RenderTableSection& section) {
            WeakPtr parentCandidate = tableBuilder().findOrCreateParentForChild(section, *child, beforeChild).ptr();
            if (parentCandidate.get() == &parent) {
                tableBuilder().attach(section, WTF::move(child), beforeChild);
                return;
            }
            // Attaching to the parent candidate may destroy it (e.g. Block::removeLeftoverAnonymousBlock()), so it cannot be protected.
            SUPPRESS_UNCHECKED_ARG insertRecursiveIfNeeded(*parentCandidate);
        },
        [&](RenderTable& table) {
            WeakPtr parentCandidate = tableBuilder().findOrCreateParentForChild(table, *child, beforeChild).ptr();
            if (parentCandidate.get() == &parent) {
                tableBuilder().attach(table, WTF::move(child), beforeChild);
                return;
            }
            // Attaching to the parent candidate may destroy it (e.g. Block::removeLeftoverAnonymousBlock()), so it cannot be protected.
            SUPPRESS_UNCHECKED_ARG insertRecursiveIfNeeded(*parentCandidate);
        },
        [&](LegacyRenderSVGContainer& container) {
            svgBuilder().attach(container, WTF::move(child), beforeChild);
        },
        [&](RenderSVGInline& svgInline) {
            svgBuilder().attach(svgInline, WTF::move(child), beforeChild);
        },
        [&](RenderSVGRoot& svgRoot) {
            svgBuilder().attach(svgRoot, WTF::move(child), beforeChild);
        },
        [&](LegacyRenderSVGRoot& svgRoot) {
            svgBuilder().attach(svgRoot, WTF::move(child), beforeChild);
        },
        [&](RenderHTMLCanvas& canvas) {
            canvasBuilder().attach(canvas, WTF::move(child), beforeChild);
        },
#if ENABLE(MATHML)
        [&](RenderMathMLFenced& fenced) {
            mathMLBuilder().attach(fenced, WTF::move(child), beforeChild);
        },
#endif
        [&](RenderGrid& grid) {
            attachToRenderGrid(grid, WTF::move(child), beforeChild);
        },
        [&](RenderBlock& block) {
            blockBuilder().attach(block, WTF::move(child), beforeChild);
        },
        [&](RenderElement&) {
            if (parent.isInlineBox()) {
                inlineBuilder().attach(downcast<RenderBoxModelObject>(parent), WTF::move(child), beforeChild);
                return;
            }
            attachToRenderElement(parent, WTF::move(child), beforeChild);
        }
    );
}

RenderPtr<RenderObject> RenderTreeBuilder::detach(RenderElement& parent, RenderObject& child, WillBeDestroyed willBeDestroyed, CanCollapseAnonymousBlock canCollapseAnonymousBlock)
{
    ASSERT_WITH_SECURITY_IMPLICATION(!parent.beingDestroyed());
    ASSERT_WITH_SECURITY_IMPLICATION(!child.beingDestroyed());

    return switchOnType(parent,
        [&](RenderSVGText& text) {
            return svgBuilder().detach(text, child, willBeDestroyed);
        },
        [&](RenderBlockFlow& blockFlow) {
            return blockBuilder().detach(blockFlow, child, willBeDestroyed, canCollapseAnonymousBlock);
        },
        [&](RenderGrid& grid) {
            return detachFromRenderGrid(grid, child, willBeDestroyed);
        },
        [&](RenderSVGInline& svgInline) {
            return svgBuilder().detach(svgInline, child, willBeDestroyed);
        },
        [&](LegacyRenderSVGContainer& container) {
            return svgBuilder().detach(container, child, willBeDestroyed);
        },
        [&](LegacyRenderSVGRoot& svgRoot) {
            return svgBuilder().detach(svgRoot, child, willBeDestroyed);
        },
        [&](RenderHTMLCanvas& canvas) {
            return canvasBuilder().detach(canvas, child, willBeDestroyed);
        },
        [&](RenderBlock& block) {
            return blockBuilder().detach(block, child, willBeDestroyed, canCollapseAnonymousBlock);
        },
        [&](RenderElement&) {
            return detachFromRenderElement(parent, child, willBeDestroyed);
        }
    );
}

void RenderTreeBuilder::attachToRenderElement(RenderElement& parent, RenderPtr<RenderObject> child, RenderObject* beforeChild)
{
    if (tableBuilder().childRequiresTable(parent, *child)) {
        CheckedPtr table = dynamicDowncast<RenderTable>(beforeChild ? beforeChild->previousSibling() : parent.lastChild());
        if (!table || !table->isAnonymous() || table->isBeforeContent()) {
            auto newTable = Table::createAnonymousTableWithStyle(protect(parent.document()), protect(parent.style()));
            table = newTable.get();
            attach(parent, WTF::move(newTable), beforeChild);
        }

        attach(*table, WTF::move(child));
        return;
    }
    CheckedRef newChild = *child;
    attachToRenderElementInternal(parent, WTF::move(child), beforeChild);
    parent.didAttachChild(newChild, beforeChild);
}

void RenderTreeBuilder::attachToRenderElementInternal(RenderElement& parent, RenderPtr<RenderObject> child, RenderObject* beforeChild)
{
    RELEASE_ASSERT_WITH_MESSAGE(!parent.view().frameView().layoutContext().layoutState(), "Layout must not mutate render tree");
    ASSERT(parent.canHaveChildren() || parent.canHaveGeneratedChildren());
    ASSERT(!child->parent());
    ASSERT(!parent.isRenderBlockFlow() || (!child->isRenderTableSection() && !child->isRenderTableRow() && !child->isRenderTableCell()));

    while (beforeChild && beforeChild->parent() && beforeChild->parent() != &parent)
        beforeChild = beforeChild->parent();

    if (beforeChild && !beforeChild->parent()) {
        // Should never let the RenderView be beforeChild (as who is the parent then)
        ASSERT_NOT_REACHED();
        beforeChild = nullptr;
    }

    ASSERT_WITH_SECURITY_IMPLICATION(!beforeChild || beforeChild->parent() == &parent);

    // Take the ownership.
    CheckedPtr newChild = parent.attachRendererInternal(WTF::move(child), beforeChild);
    if (parent.renderTreeBeingDestroyed()) {
        ASSERT_NOT_REACHED();
        return;
    }

    newChild->insertedIntoTree();
    invalidateLineLayout(*newChild, IsRemoval::No);

    if (m_internalMovesType == IsInternalMove::No) {
        newChild->initializeFragmentedFlowStateOnInsertion();
        if (CheckedPtr fragmentedFlow = dynamicDowncast<RenderMultiColumnFlow>(newChild->enclosingFragmentedFlow()))
            multiColumnBuilder().multiColumnDescendantInserted(*fragmentedFlow, *newChild);
        if (CheckedPtr listItemRenderer = dynamicDowncast<RenderListItem>(*newChild)) {
            for (auto& listItem : listItemRenderer->updateListMarkerNumbers())
                addListItemNeedingMarkerUpdate(listItem);
        }
        // Skip this until a renderer has counter nodes, as the first counter placed creates them for every renderer before it.
        if (CheckedPtr renderer = dynamicDowncast<RenderElement>(*newChild); renderer && parent.view().hasRenderersWithCounterNodes() && !renderer->style().usedCounterDirectives().map.isEmpty())
            protect(parent.view())->addRendererNeedingCounterNodes(*renderer);
    }

    newChild->setNeedsLayoutAndInvalidateContentLogicalWidths();
    auto isOutOfFlowBox = newChild->style().hasOutOfFlowPosition();
    if (!isOutOfFlowBox)
        parent.invalidateContentLogicalWidths();

    if (!parent.normalChildNeedsLayout()) {
        if (isOutOfFlowBox) {
            auto isEligibleForStaticPositionLayoutOnly = [&] {
                // Only a block runs normal flow layout for its out-of-flow child's static position (see RenderBlock::canPerformSimplifiedLayout()).
                CheckedPtr block = dynamicDowncast<RenderBlock>(parent);
                if (!block)
                    return false;
                // setNeedsLayoutAndInvalidateContentLogicalWidths above already takes care of propagating dirty bits on the ancestor chain, but
                // in order to compute static position for out of flow boxes, the parent has to run normal flow layout as well (as opposed to simplified)
                if (newChild->containingBlock() != block.get())
                    return false;
#if ENABLE(VIDEO)
                // FIXME: RenderVideo's setNeedsLayout pattern does not play well with this optimization: see webkit.org/b/276253
                if (is<RenderVideo>(*newChild))
                    return false;
#endif
                // Since we can't actually run static position only layout for a block container (RenderBlockFlow::layoutBlock() does not have such fine grained layout flow)
                // floats get rebuilt which assumes (see intruding floats) parent block containers do the same.
                return !block->containsFloats();
            };
            if (isEligibleForStaticPositionLayoutOnly()) {
                // FIXME: Introduce a dirty bit to bridge the gap between parent and containing block which would
                // not trigger layout but a simple traversal all the way to the direct parent and also expand it non-direct parent cases.
                parent.setOutOfFlowChildNeedsStaticPositionLayout();
            } else
                parent.setChildNeedsLayout();
        } else
            parent.setChildNeedsLayout();
    }

    if (SUPPRESS_UNCOUNTED_ARG CheckedPtr cache = parent.document().axObjectCache())
        cache->childrenChanged(parent, newChild);

    if ((parent.hasOutlineAutoAncestor() || parent.style().outlineStyle() == OutlineStyle::Auto) && !is<RenderMultiColumnSet>(newChild->previousSibling()))
        newChild->setHasOutlineAutoAncestor();
}

void RenderTreeBuilder::move(RenderBoxModelObject& from, RenderBoxModelObject& to, RenderObject& child, RenderObject* beforeChild, NormalizeAfterInsertion normalizeAfterInsertion)
{
    // We assume that callers have cleared their positioned objects list for child moves so the
    // positioned renderer maps don't become stale. It would be too slow to do the map lookup on each call.
    ASSERT(normalizeAfterInsertion == NormalizeAfterInsertion::No || !is<RenderBlock>(from) || !downcast<RenderBlock>(from).hasOutOfFlowBoxes());

    ASSERT(&from == child.parent());
    ASSERT(!beforeChild || &to == beforeChild->parent());
    if (normalizeAfterInsertion == NormalizeAfterInsertion::Yes && is<RenderBlock>(from) && child.isRenderBox())
        RenderBlock::removePercentHeightDescendant(downcast<RenderBox>(child));
    if (normalizeAfterInsertion == NormalizeAfterInsertion::Yes && (to.isRenderBlock() || to.isInlineBox())) {
        // Takes care of adding the new child correctly if toBlock and fromBlock
        // have different kind of children (block vs inline).
        auto childToMove = detachFromRenderElement(from, child, WillBeDestroyed::No);
        attach(to, WTF::move(childToMove), beforeChild);
    } else {
        auto internalMoveScope = SetForScope { m_internalMovesType, IsInternalMove::Yes };
        auto childToMove = detachFromRenderElement(from, child, WillBeDestroyed::No);
        attachToRenderElementInternal(to, WTF::move(childToMove), beforeChild);
    }

    auto findBFCRootAndDestroyInlineTree = [&] {
        for (CheckedPtr containingBlock = &from; containingBlock; containingBlock = containingBlock->containingBlock()) {
            containingBlock->setNeedsLayout();
            if (auto* blockFlow = dynamicDowncast<RenderBlockFlow>(*containingBlock)) {
                blockFlow->invalidateLineLayout(RenderBlockFlow::InvalidationReason::InternalMove);
                break;
            }
        }
    };
    // When moving a subtree out of a BFC we need to make sure that the line boxes generated for the inline tree are not accessible anymore from the renderers.
    // Let's find the BFC root and nuke the inline tree (At some point we are going to destroy the subtree instead of moving these renderers around.)
    if (child.isInlineBox())
        findBFCRootAndDestroyInlineTree();
}

void RenderTreeBuilder::move(RenderBoxModelObject& from, RenderBoxModelObject& to, RenderObject& child, NormalizeAfterInsertion normalizeAfterInsertion)
{
    move(from, to, child, nullptr, normalizeAfterInsertion);
}

void RenderTreeBuilder::moveAllChildren(RenderBoxModelObject& from, RenderBoxModelObject& to, NormalizeAfterInsertion normalizeAfterInsertion)
{
    moveAllChildren(from, to, nullptr, normalizeAfterInsertion);
}

void RenderTreeBuilder::moveAllChildren(RenderBoxModelObject& from, RenderBoxModelObject& to, RenderObject* beforeChild, NormalizeAfterInsertion normalizeAfterInsertion)
{
    moveChildren(from, to, protect(from.firstChild()), nullptr, beforeChild, normalizeAfterInsertion);
}

void RenderTreeBuilder::moveChildren(RenderBoxModelObject& from, RenderBoxModelObject& to, RenderObject* startChild, RenderObject* endChild, NormalizeAfterInsertion normalizeAfterInsertion)
{
    moveChildren(from, to, startChild, endChild, nullptr, normalizeAfterInsertion);
}

void RenderTreeBuilder::moveChildren(RenderBoxModelObject& from, RenderBoxModelObject& to, RenderObject* startChild, RenderObject* endChild, RenderObject* beforeChild, NormalizeAfterInsertion normalizeAfterInsertion)
{
    // This condition is rarely hit since this function is usually called on
    // anonymous blocks which can no longer carry positioned objects (see r120761)
    // or when fullRemoveInsert is false.
    if (normalizeAfterInsertion == NormalizeAfterInsertion::Yes) {
        if (CheckedPtr blockFlow = dynamicDowncast<RenderBlock>(from)) {
            blockFlow->removeOutOfFlowBoxes(nullptr);
            RenderBlock::removePercentHeightDescendant(*blockFlow);
            removePlacedFloats(*blockFlow);
        }
    }

    ASSERT(!beforeChild || &to == beforeChild->parent());
    for (CheckedPtr<RenderObject> child = startChild; child && child != endChild; ) {
        // Save our next sibling as moveChildTo will clear it.
        CheckedPtr nextSibling = child->nextSibling();

        // FIXME: This logic here fails to detect the first letter in certain cases
        // and skips a valid sibling renderer (see webkit.org/b/163737).
        // Check to make sure we're not saving the firstLetter as the nextSibling.
        // When the |child| object will be moved, its firstLetter will be recreated,
        // so saving it now in nextSibling would leave us with a stale object.
        if (is<RenderTextFragment>(*child) && is<RenderText>(nextSibling)) {
            if (CheckedPtr block = downcast<RenderTextFragment>(*child).blockForAccompanyingFirstLetter()) {
                // This is the first letter, skip it.
                if (block->firstLetterAndContainer(child).first == nextSibling)
                    nextSibling = nextSibling->nextSibling();
            }
        }

        move(from, to, *child, beforeChild, normalizeAfterInsertion);
        child = nextSibling;
    }
}

void RenderTreeBuilder::moveAllChildrenIncludingFloats(RenderBlock& from, RenderBlock& to, RenderTreeBuilder::NormalizeAfterInsertion normalizeAfterInsertion)
{
    if (is<RenderBlockFlow>(from)) {
        blockFlowBuilder().moveAllChildrenIncludingFloats(downcast<RenderBlockFlow>(from), to, normalizeAfterInsertion);
        return;
    }
    moveAllChildren(from, to, normalizeAfterInsertion);
}

void RenderTreeBuilder::normalizeTreeAfterStyleChange(RenderElement& renderer, Style::ComputedStyle& oldStyle)
{
    if (!renderer.parent())
        return;

    bool wasFloating = oldStyle.floating() != Float::None;
    bool wasOutOfFlowPositioned = oldStyle.hasOutOfFlowPosition();
    bool isFloating = renderer.style().floating() != Float::None;
    bool isOutOfFlowPositioned = renderer.style().hasOutOfFlowPosition();
    bool startsAffectingParent = false;
    bool noLongerAffectsParent = false;
    auto handleFragmentedFlowStateChange = [&] {
        if (!renderer.parent())
            return;
        // Out of flow children of RenderMultiColumnFlow are not really part of the multicolumn flow. We need to ensure that changes in positioning like this
        // trigger insertions into the multicolumn flow.
        if (CheckedPtr enclosingFragmentedFlow = dynamicDowncast<RenderMultiColumnFlow>(protect(renderer.parent())->enclosingFragmentedFlow())) {
            auto movingIntoMulticolumn = [&] {
                if (wasOutOfFlowPositioned && !isOutOfFlowPositioned)
                    return true;
                if (CheckedPtr containingBlock = renderer.containingBlock(); containingBlock && isOutOfFlowPositioned) {
                    // Sometimes the flow state could change even when the renderer stays out-of-flow (e.g when going from fixed to absolute and
                    // the containing block is inside a multi-column flow).
                    return containingBlock->fragmentedFlowState() == RenderObject::FragmentedFlowState::InsideFlow
                        && renderer.fragmentedFlowState() == RenderObject::FragmentedFlowState::NotInsideFlow;
                }
                return false;
            }();
            if (movingIntoMulticolumn) {
                renderer.initializeFragmentedFlowStateOnInsertion();
                multiColumnBuilder().multiColumnDescendantInserted(*enclosingFragmentedFlow, renderer);
                return;
            }
            auto movingOutOfMulticolumn = !wasOutOfFlowPositioned && isOutOfFlowPositioned;
            if (movingOutOfMulticolumn) {
                multiColumnBuilder().restoreColumnSpannersForContainer(*enclosingFragmentedFlow, renderer);
                return;
            }

            // Style change may have moved some subtree out of the fragmented flow. Their flow states have already been updated (see adjustFragmentedFlowStateOnContainingBlockChangeIfNeeded)
            // and here is where we take care of the remaining, spanner tree mutation.
            SingleThreadWeakHashSet<RenderElement> spannerContainingBlockSet;
            for (CheckedRef descendant : descendantsOfType<RenderMultiColumnSpannerPlaceholder>(renderer)) {
                if (CheckedPtr containingBlock = descendant->containingBlock(); containingBlock && containingBlock->enclosingFragmentedFlow() != enclosingFragmentedFlow)
                    spannerContainingBlockSet.add(*containingBlock);
            }
            WeakPtr oldEnclosingFragmentedFlow = *enclosingFragmentedFlow;
            for (CheckedRef containingBlock : spannerContainingBlockSet) {
                if (!oldEnclosingFragmentedFlow)
                    break;
                multiColumnBuilder().restoreColumnSpannersForContainer(*protect(oldEnclosingFragmentedFlow.get()), containingBlock);
            }
        }
    };

    CheckedPtr parent = renderer.parent();
    if (is<RenderBlock>(*parent))
        noLongerAffectsParent = (!wasFloating && isFloating) || (!wasOutOfFlowPositioned && isOutOfFlowPositioned);

    if (is<RenderBlockFlow>(*parent) || parent->isInlineBox()) {
        startsAffectingParent = (wasFloating || wasOutOfFlowPositioned) && !isFloating && !isOutOfFlowPositioned;
        ASSERT(!startsAffectingParent || !noLongerAffectsParent);
    }

    if (startsAffectingParent) {
        parent = nullptr;
        // We have gone from not affecting the inline status of the parent flow to suddenly
        // having an impact. See if there is a mismatch between the parent flow's
        // childrenInline() state and our state.
        if (renderer.isInline() != renderer.parent()->childrenInline())
            childFlowStateChangesAndAffectsParentBlock(renderer);
        // WARNING: original parent might be deleted at this point.
        handleFragmentedFlowStateChange();
        return;
    }

    if (noLongerAffectsParent) {
        childFlowStateChangesAndNoLongerAffectsParentBlock(renderer);

        if (isFloating) {
            if (auto* blockFlow = dynamicDowncast<RenderBlockFlow>(renderer)) {
                auto clearDescendantFloats = [&] {
                    // These descendent floats can not intrude other, sibling block containers anymore.
                    for (CheckedRef descendant : descendantsOfType<RenderBox>(*blockFlow)) {
                        if (descendant->isFloating())
                            descendant->removeFloatingAndInvalidateForLayout();
                    }
                };
                clearDescendantFloats();
                removePlacedFloats(*blockFlow);
                // Fresh floats need to be reparented if they actually belong to the previous anonymous block.
                // It copies the logic of RenderBlock::addChildIgnoringContinuation
                if (CheckedPtr previousSibling = dynamicDowncast<RenderBoxModelObject>(blockFlow->previousSibling()); previousSibling && previousSibling->isAnonymousBlock())
                    move(downcast<RenderBoxModelObject>(*parent), *previousSibling, renderer, RenderTreeBuilder::NormalizeAfterInsertion::No);
            }
        }
    }

    parent = nullptr;
    handleFragmentedFlowStateChange();
}

void RenderTreeBuilder::createAnonymousWrappersForInlineContent(RenderBlock& parent, RenderObject* insertionPoint)
{
    // makeChildrenNonInline takes a block whose children are *all* inline and it
    // makes sure that inline children are coalesced under anonymous
    // blocks. If |insertionPoint| is defined, then it represents the insertion point for
    // the new block child that is causing us to have to wrap all the inlines. This
    // means that we cannot coalesce inlines before |insertionPoint| with inlines following
    // |insertionPoint|, because the new child is going to be inserted in between the inlines,
    // splitting them.
    ASSERT(parent.isNonReplacedAtomicInlineLevelBox() || !parent.isInline());
    ASSERT(!insertionPoint || insertionPoint->parent() == &parent);

    parent.setChildrenInline(false);

    CheckedPtr child = parent.firstChild();
    if (!child)
        return;

    if (CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(parent))
        blockFlow->invalidateLineLayout(RenderBlockFlow::InvalidationReason::InternalMove);

    while (child) {
        RenderObject* inlineRunStart = nullptr;
        RenderObject* inlineRunEnd = nullptr;
        getInlineRun(child, insertionPoint, inlineRunStart, inlineRunEnd);

        if (!inlineRunStart)
            break;

        child = inlineRunEnd->nextSibling();

        auto newBlock = Block::createAnonymousBlockWithStyle(protect(parent.document()), protect(parent.style()));
        CheckedRef block = *newBlock;
        attachToRenderElementInternal(parent, WTF::move(newBlock), inlineRunStart);
        moveChildren(parent, block, inlineRunStart, child, RenderTreeBuilder::NormalizeAfterInsertion::No);
    }
#ifndef NDEBUG
    for (RenderObject* c = parent.firstChild(); c; c = c->nextSibling())
        ASSERT(!c->isInline() || c->isOutsideListMarker());
#endif
    parent.repaint();
}

CheckedPtr<RenderObject> RenderTreeBuilder::splitAnonymousBoxesAroundChild(RenderBoxModelObject& parent, RenderObject& originalBeforeChild)
{
    // Adjust beforeChild if it is a column spanner and has been moved out of its original position.
    CheckedPtr beforeChild = RenderTreeBuilder::MultiColumn::adjustBeforeChildForMultiColumnSpannerIfNeeded(originalBeforeChild);
    bool didSplitParentAnonymousBoxes = false;

    while (beforeChild->parent() != &parent) {
        CheckedRef boxToSplit = downcast<RenderBox>(*beforeChild->parent());
        if (boxToSplit->firstChild() != beforeChild && boxToSplit->isAnonymous()) {
            didSplitParentAnonymousBoxes = true;

            // We have to split the parent box into two boxes and move children
            // from |beforeChild| to end into the new post box.
            auto newPostBox = createAnonymousBoxWithSameTypeAndWithStyle(boxToSplit, protect(parent.style()));
            CheckedRef postBox = *newPostBox;
            postBox->setChildrenInline(boxToSplit->childrenInline());
            CheckedPtr parentBox = downcast<RenderBoxModelObject>(boxToSplit->parent());
            // We need to invalidate the |parentBox| before inserting the new node
            // so that the table repainting logic knows the structure is dirty.
            // See for example RenderTableCell:clippedOverflowRectForRepaint.
            markBoxForRelayoutAfterSplit(*parentBox);
            attachToRenderElementInternal(*parentBox, WTF::move(newPostBox), protect(boxToSplit->nextSibling()));
            moveChildren(boxToSplit, postBox, beforeChild, nullptr, RenderTreeBuilder::NormalizeAfterInsertion::Yes);

            markBoxForRelayoutAfterSplit(boxToSplit);
            markBoxForRelayoutAfterSplit(postBox);

            beforeChild = postBox.ptr();
        } else
            beforeChild = boxToSplit.ptr();
    }

    if (didSplitParentAnonymousBoxes)
        markBoxForRelayoutAfterSplit(parent);

    ASSERT(beforeChild->parent() == &parent);
    return beforeChild;
}

void RenderTreeBuilder::childFlowStateChangesAndAffectsParentBlock(RenderElement& child)
{
    if (!child.isInline()) {
        WeakPtr parent = child.parent();
        if (is<RenderBlock>(*parent)) {
            // childBecameNonInline() may delete the parent, so it cannot be protected.
            SUPPRESS_UNCHECKED_ARG blockBuilder().childBecameNonInline(downcast<RenderBlock>(*parent), child);
        }
        // WARNING: original parent might be deleted at this point.
        if (CheckedPtr newParent = child.parent(); newParent != parent.get()) {
            if (CheckedPtr gridRenderer = dynamicDowncast<RenderGrid>(newParent)) {
                // We need to re-run the grid items placement if it had gained a new item.
                gridRenderer->setNeedsItemPlacement();
            }
        }
        return;
    }
    // An anonymous block must be made to wrap this inline.
    CheckedPtr parent = child.parent();
    auto newBlock = Block::createAnonymousBlockWithStyle(protect(parent->document()), protect(parent->style()));
    CheckedRef block = *newBlock;
    attachToRenderElementInternal(*parent, WTF::move(newBlock), &child);
    auto thisToMove = detachFromRenderElement(*parent, child, WillBeDestroyed::No);
    attachToRenderElementInternal(block, WTF::move(thisToMove));
}

void RenderTreeBuilder::removeAnonymousWrappersForInlineChildrenIfNeeded(RenderElement& parent)
{
    CheckedPtr blockParent = dynamicDowncast<RenderBlock>(parent);
    if (!blockParent || !blockParent->canDropAnonymousBlockChild())
        return;

    // We have changed to floated or out-of-flow positioning so maybe all our parent's
    // children can be inline now. Bail if there are any block children left on the line,
    // otherwise we can proceed to stripping solitary anonymous wrappers from the inlines.
    std::optional<bool> shouldAllChildrenBeInline;
    for (auto* current = blockParent->firstChild(); current; current = current->nextSibling()) {
        if (current->style().floating() != Float::None || current->style().hasOutOfFlowPosition())
            continue;

        if (!is<RenderBlock>(*current))
            return;
        CheckedPtr renderBlockChild = dynamicDowncast<RenderBlock>(*current);
        if (!renderBlockChild->isAnonymousBlock())
            return;
        // Check if it holds a set of inline or block children and try not to mix them.
        auto* firstChild = renderBlockChild->firstChild();
        if (!firstChild)
            continue;
        auto isInlineLevelBox = firstChild->isInline();
        if (!shouldAllChildrenBeInline.has_value()) {
            shouldAllChildrenBeInline = isInlineLevelBox;
            continue;
        }
        // Mixing inline and block level boxes?
        if (*shouldAllChildrenBeInline != isInlineLevelBox)
            return;
    }

    SingleThreadWeakPtr<RenderObject> next;
    for (WeakPtr current = blockParent->firstChild(); current; current = next) {
        next = current->nextSibling();
        if (is<RenderBlock>(*current) && downcast<RenderBlock>(*current).isAnonymousBlock()) {
            // dropAnonymousBoxChild() deletes the anonymous block, so it cannot be protected.
            SUPPRESS_UNCHECKED_ARG blockBuilder().dropAnonymousBoxChild(*blockParent, downcast<RenderBlock>(*current));
        }
    }
}

void RenderTreeBuilder::childFlowStateChangesAndNoLongerAffectsParentBlock(RenderElement& child)
{
    ASSERT(child.parent());
    removeAnonymousWrappersForInlineChildrenIfNeeded(*protect(child.parent()));
}

void RenderTreeBuilder::destroyAndCleanUpAnonymousWrappers(RenderObject& rendererToDestroy, const RenderElement* subtreeDestroyRoot)
{
    auto tearDownType = SetForScope { m_tearDownType, !subtreeDestroyRoot || &rendererToDestroy == subtreeDestroyRoot ? TearDownType::Root : TearDownType::SubtreeWithRootStillAttached };
    auto tearDownDestroyRoot = SetForScope { m_subtreeDestroyRoot, m_tearDownType == TearDownType::SubtreeWithRootStillAttached ? subtreeDestroyRoot : nullptr };

    // If the tree is destroyed, there is no need for a clean-up phase.
    if (rendererToDestroy.renderTreeBeingDestroyed()) {
        destroy(rendererToDestroy);
        return;
    }

    auto isAnonymousAndSafeToDelete = [] (const auto& renderer) {
        return renderer.isAnonymous() && !renderer.isRenderView() && !renderer.isRenderFragmentedFlow() && !renderer.isRenderSVGViewportContainer();
    };

    auto destroyRootIncludingAnonymous = [&] () -> RenderObject& {
        auto* destroyRoot = &rendererToDestroy;
        while (!is<RenderView>(*destroyRoot)) {
            auto& destroyRootParent = *destroyRoot->parent();
            if (!isAnonymousAndSafeToDelete(destroyRootParent))
                break;
            bool destroyingOnlyChild = destroyRootParent.firstChild() == destroyRoot && destroyRootParent.lastChild() == destroyRoot;
            if (!destroyingOnlyChild)
                break;
            destroyRoot = &destroyRootParent;
        }
        return *destroyRoot;
    };

    WeakPtr destroyRoot = destroyRootIncludingAnonymous();

    auto clearFloatsAndOutOfFlowPositionedObjects = [&] {
        // Remove floats and out-of-flow positioned objects from their containing block before detaching
        // the renderer from the tree. It includes all the anonymous block descendants that we are about
        // to destroy as well as part of the cleanup process below.
        WeakPtr destroyRootElement = dynamicDowncast<RenderElement>(destroyRoot.get());
        if (!destroyRootElement)
            return;
        for (CheckedRef descendant : descendantsOfType<RenderBox>(*destroyRootElement)) {
            if (descendant->isFloatingOrOutOfFlowPositioned())
                descendant->removeFloatingOrOutOfFlowChildFromBlockLists();
        }
        if (CheckedPtr box = dynamicDowncast<RenderBox>(destroyRoot.get()); box && box->isFloatingOrOutOfFlowPositioned())
            box->removeFloatingOrOutOfFlowChildFromBlockLists();
    };
    clearFloatsAndOutOfFlowPositionedObjects();

    auto collapseAndDestroyAnonymousSiblings = [&] {
        // FIXME: Probably need to handle other table parts here as well.
        if (CheckedPtr cell = dynamicDowncast<RenderTableCell>(destroyRoot.get())) {
            tableBuilder().collapseAndDestroyAnonymousSiblingCells(*cell);
            return;
        }

        if (CheckedPtr row = dynamicDowncast<RenderTableRow>(destroyRoot.get())) {
            tableBuilder().collapseAndDestroyAnonymousSiblingRows(*row);
            return;
        }

        tableBuilder().collapseAndDestroyAnonymousSiblingTables(*protect(destroyRoot.get()));
    };
    collapseAndDestroyAnonymousSiblings();

    // Anonymous tables that only got separated by the renderer we are about to destroy have to be merged back into one.
    // Collapsible white space between them would not have generated a renderer had they been adjacent, so it does not keep them apart.
    auto isCollapsibleWhitespaceText = [](const RenderObject& renderer) {
        auto* text = dynamicDowncast<RenderText>(renderer);
        return text && !text->style().preserveNewline() && text->text().containsOnly<isASCIIWhitespace>();
    };
    enum class SearchDirection : bool { Backward, Forward };
    auto adjacentAnonymousTable = [&](const RenderObject& renderer, SearchDirection direction) -> SingleThreadWeakPtr<RenderTable> {
        auto siblingInDirection = [&](const RenderObject& renderer) {
            return direction == SearchDirection::Backward ? renderer.previousSibling() : renderer.nextSibling();
        };
        CheckedPtr sibling = siblingInDirection(renderer);
        while (sibling && isCollapsibleWhitespaceText(*sibling))
            sibling = siblingInDirection(*sibling);
        CheckedPtr table = dynamicDowncast<RenderTable>(sibling);
        if (!table || !table->isAnonymous() || table->isBeforeOrAfterContent())
            return nullptr;
        return table.get();
    };
    auto areMergeableAnonymousTables = [](const RenderTable* before, const RenderTable* after) {
        return before && after && Table::canMergeAnonymousTables(*before, *after);
    };
    SingleThreadWeakPtr tableBeforeDestroyRoot = adjacentAnonymousTable(*protect(destroyRoot), SearchDirection::Backward);
    SingleThreadWeakPtr tableAfterDestroyRoot = adjacentAnonymousTable(*protect(destroyRoot), SearchDirection::Forward);
    bool shouldMergeAdjacentTables = areMergeableAnonymousTables(tableBeforeDestroyRoot.get(), tableAfterDestroyRoot.get());

    // FIXME: Do not try to collapse/cleanup the anonymous wrappers inside destroy (see webkit.org/b/186746).
    WeakPtr destroyRootParent = destroyRoot->parent();
    if (&rendererToDestroy != destroyRoot.get()) {
        // Destroy the child renderer first, before we start tearing down the anonymous wrapper ancestor chain.
        auto anonymousDestroyRoot = SetForScope { m_anonymousDestroyRoot, destroyRoot };
        destroy(rendererToDestroy);
    }

    if (destroyRoot) {
        auto anonymousDestroyRoot = SetForScope { m_anonymousDestroyRoot, destroyRoot.get() != &rendererToDestroy ? destroyRoot : nullptr };
        // The renderer is destroyed by this call, so it cannot be protected.
        SUPPRESS_UNCHECKED_ARG destroy(*destroyRoot);
    }

    if (!destroyRootParent)
        return;

    auto onlyCollapsibleWhitespaceBetweenAdjacentTables = [&] {
        for (CheckedPtr sibling = tableBeforeDestroyRoot->nextSibling(); sibling.get() != tableAfterDestroyRoot.get(); sibling = sibling->nextSibling()) {
            if (!sibling || !isCollapsibleWhitespaceText(*sibling))
                return false;
        }
        return true;
    };
    if (shouldMergeAdjacentTables && tableBeforeDestroyRoot && tableAfterDestroyRoot && tableBeforeDestroyRoot->parent() == tableAfterDestroyRoot->parent() && onlyCollapsibleWhitespaceBetweenAdjacentTables()) {
        while (tableBeforeDestroyRoot->nextSibling() != tableAfterDestroyRoot.get()) {
            // destroy() deletes the renderer, so it cannot be protected.
            SUPPRESS_UNCHECKED_ARG destroy(*tableBeforeDestroyRoot->nextSibling());
        }
        // mergeAdjacentAnonymousTables() destroys the next table, so it cannot be protected.
        SUPPRESS_UNCHECKED_ARG tableBuilder().mergeAdjacentAnonymousTables(*protect(tableBeforeDestroyRoot), *tableAfterDestroyRoot);
    }

    auto anonymousDestroyRoot = SetForScope { m_anonymousDestroyRoot, destroyRootParent };
    removeAnonymousWrappersForInlineChildrenIfNeeded(*protect(destroyRootParent.get()));

    // An anonymous block left with only collapsible white space between two anonymous tables would not exist in a fresh build.
    // Destroying it merges the tables.
    auto hasOnlyCollapsibleWhitespaceBetweenAnonymousTables = [&](const RenderElement& renderer) {
        if (!renderer.isAnonymousBlock() || !renderer.firstChild())
            return false;
        for (CheckedPtr child = renderer.firstChild(); child; child = child->nextSibling()) {
            if (!isCollapsibleWhitespaceText(*child))
                return false;
        }
        return areMergeableAnonymousTables(adjacentAnonymousTable(renderer, SearchDirection::Backward).get(), adjacentAnonymousTable(renderer, SearchDirection::Forward).get());
    };

    // White space directly inside a table part only gets a renderer between two inline-level boxes, which share an anonymous cell.
    // Once those boxes are gone, an anonymous cell left with only white space would not exist in a fresh build.
    auto isWhitespaceOnlyAnonymousCell = [](const RenderElement& renderer) {
        if (!is<RenderTableCell>(renderer) || renderer.isBeforeOrAfterContent() || !renderer.firstChild())
            return false;
        for (CheckedPtr child = renderer.firstChild(); child; child = child->nextSibling()) {
            CheckedPtr text = dynamicDowncast<RenderText>(*child);
            if (!text || !text->text().containsOnly<isASCIIWhitespace>())
                return false;
        }
        return true;
    };

    // Anonymous parent might have become empty, try to delete it too.
    if (isAnonymousAndSafeToDelete(*destroyRootParent) && (!destroyRootParent->firstChild() || hasOnlyCollapsibleWhitespaceBetweenAnonymousTables(*protect(destroyRootParent)) || isWhitespaceOnlyAnonymousCell(*protect(destroyRootParent)))) {
        // Both arguments refer to the renderer this call destroys, so it cannot be protected.
        SUPPRESS_UNCHECKED_ARG destroyAndCleanUpAnonymousWrappers(*destroyRootParent, destroyRootParent.get());
    }
    // WARNING: rendererToDestroy is deleted here.
}

void RenderTreeBuilder::updateAfterDescendants(RenderElement& renderer)
{
    if (auto* svgRoot = dynamicDowncast<RenderSVGRoot>(renderer)) {
        svgBuilder().updateAfterDescendants(*svgRoot);
        return; // A RenderSVGRoot cannot be a RenderBlock, RenderListItem or RenderBlockFlow: early return.
    }

    // Do not early return here in any case. For example, RenderListItem derives
    // from RenderBlockFlow and indirectly from RenderBlock thus fulfilling all
    // update conditions below.
    if (auto* block = dynamicDowncast<RenderBlock>(renderer))
        firstLetterBuilder().updateAfterDescendants(*block);
    if (auto* listItem = dynamicDowncast<RenderListItem>(renderer))
        listBuilder().updateItemMarker(*listItem);
    if (auto* blockFlow = dynamicDowncast<RenderBlockFlow>(renderer))
        multiColumnBuilder().updateAfterDescendants(*blockFlow);

    formControlsBuilder().updateAfterDescendants(renderer);
}

RenderPtr<RenderObject> RenderTreeBuilder::detachFromRenderGrid(RenderGrid& parent, RenderObject& child, WillBeDestroyed willBeDestroyed)
{
    auto takenChild = blockBuilder().detach(parent, child, willBeDestroyed);
    // Positioned grid items do not take up space or otherwise participate in the layout of the grid,
    // for that reason we don't need to mark the grid as dirty when they are removed.
    if (child.isOutOfFlowPositioned())
        return takenChild;

    // The grid needs to be recomputed as it might contain auto-placed items that will change their position.
    parent.setNeedsItemPlacement();
    return takenChild;
}

static void resetRendererStateOnDetach(RenderElement& parent, RenderObject& child, RenderTreeBuilder::WillBeDestroyed willBeDestroyed)
{
    if (child.isFloatingOrOutOfFlowPositioned())
        downcast<RenderBox>(child).removeFloatingOrOutOfFlowChildFromBlockLists();
    else if (CheckedPtr parentFlexibleBox = dynamicDowncast<RenderFlexibleBox>(parent)) {
        if (CheckedPtr childBox = dynamicDowncast<RenderBox>(child))
            parentFlexibleBox->flexItemWillBeRemoved(*childBox);
    }

    if (willBeDestroyed == RenderTreeBuilder::WillBeDestroyed::No)
        child.setNeedsLayoutAndInvalidateContentLogicalWidths();
}

RenderPtr<RenderObject> RenderTreeBuilder::detachFromRenderElement(RenderElement& parent, RenderObject& child, WillBeDestroyed willBeDestroyed)
{
    RELEASE_ASSERT_WITH_MESSAGE(!parent.view().frameView().layoutContext().layoutState(), "Layout must not mutate render tree");
    ASSERT(parent.canHaveChildren() || parent.canHaveGeneratedChildren());
    ASSERT_WITH_SECURITY_IMPLICATION(child.parent() == &parent);

    // A line layout reads its content through the render tree, so it goes before its root leaves the tree for good.
    if (willBeDestroyed == WillBeDestroyed::Yes) {
        if (CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(child))
            blockFlow->destroyLineLayout();
    }

    if (parent.renderTreeBeingDestroyed() || m_tearDownType == TearDownType::SubtreeWithRootAlreadyDetached) {
        destroyLineLayoutReferringTo(child);
        if (parent.pageSettings().layerBasedSVGEngineEnabled && parent.isSVGLayerAwareRenderer()) {
            if (CheckedPtr parentLayer = parent.enclosingLayer())
                parentLayer->dirtyChildrenInDOMOrderForSVG();
        }
        return parent.detachRendererInternal(child);
    }

    if (child.everHadLayout())
        resetRendererStateOnDetach(parent, child, willBeDestroyed);

    if (CheckedPtr listItemRenderer = dynamicDowncast<RenderListItem>(child); listItemRenderer && child.everHadLayout() && m_internalMovesType == IsInternalMove::No) {
        for (auto& listItem : listItemRenderer->updateListMarkerNumbers())
            addListItemNeedingMarkerUpdate(listItem);
    }

    if (m_tearDownType == RenderTreeBuilder::TearDownType::Root || (m_subtreeDestroyRoot && m_subtreeDestroyRoot->isInlineBox())) {
        // In case of partial damage on the inline content (the block root is not going away), we need to initiate inline layout invalidation on leaf renderers too.
        // Afterwards no line layout refers to the child: it either dropped the child's box or went away.
        invalidateLineLayout(child, IsRemoval::Yes);
    } else
        destroyLineLayoutReferringTo(child);

    // FIXME: Fragment state should not be such a special case.
    if (m_internalMovesType == IsInternalMove::No)
        child.resetFragmentedFlowStateOnRemoval();

    child.willBeRemovedFromTree();
    // WARNING: There should be no code running between willBeRemovedFromTree() and the actual removal below.
    // This is needed to avoid race conditions where willBeRemovedFromTree() would dirty the tree's structure
    // and the code running here would force an untimely rebuilding, leaving |child| dangling.
    auto childToTake = parent.detachRendererInternal(child);

    if (CheckedPtr cache = protect(parent.document())->existingAXObjectCache())
        cache->childrenChanged(parent);

    return childToTake;
}

void RenderTreeBuilder::attachToRenderGrid(RenderGrid& parent, RenderPtr<RenderObject> child, RenderObject* beforeChild)
{
    // The grid needs to be recomputed as it might contain auto-placed items that
    // will change their position. Positioned grid items do not take up space or
    // otherwise participate in the layout of the grid, for that reason we don't
    // need to mark the grid as dirty when they are added.
    if (!child->isOutOfFlowPositioned())
        parent.setNeedsItemPlacement();

    blockBuilder().attach(parent, WTF::move(child), beforeChild);
}

void RenderTreeBuilder::reportVisuallyNonEmptyContent(const RenderElement& parent, const RenderObject& child)
{
    if (m_view->frameView().hasEnoughContentForVisualMilestones())
        return;

    if (is<RenderText>(child)) {
        // FIXME: Find out how to increment the visually non empty character count when the font becomes available.
        if (parent.usedStyle().visibility() == UsedVisibility::Visible && !parent.style().fontCascade().isLoadingCustomFonts())
            m_view->frameView().incrementVisuallyNonEmptyCharacterCount(downcast<RenderText>(child).text());
        return;
    }
    if (isAnyOf<RenderHTMLCanvas, RenderEmbeddedObject>(child)) {
        // Actual size is not known yet, report the default intrinsic size for replaced elements.
        m_view->frameView().incrementVisuallyNonEmptyPixelCount(roundedIntSize(downcast<RenderReplaced>(child).naturalSizeWithDefaultObjectSizeFallback()));
        return;
    }
    if (child.isRenderOrLegacyRenderSVGRoot()) {
        auto fixedSize = [] (const auto& renderer) -> std::optional<IntSize> {
            auto& style = renderer.style();
            auto fixedWidth = style.width().tryFixed();
            auto fixedHeight = style.height().tryFixed();
            if (!fixedWidth || !fixedHeight)
                return { };
            return std::make_optional(IntSize { static_cast<int>(fixedWidth->resolveZoom(style.usedZoomForLength())), static_cast<int>(fixedHeight->resolveZoom(style.usedZoomForLength())) });
        };
        // SVG content tends to have a fixed size construct. However this is known to be inaccurate in certain cases (box-sizing: border-box) or especially when the parent box is oversized.
        auto candidateSize = IntSize { };
        if (auto size = fixedSize(child))
            candidateSize = *size;
        else if (auto size = fixedSize(parent))
            candidateSize = *size;

        if (!candidateSize.isEmpty())
            m_view->frameView().incrementVisuallyNonEmptyPixelCount(candidateSize);
        return;
    }
}

void RenderTreeBuilder::markBoxForRelayoutAfterSplit(RenderBoxModelObject& box)
{
    // FIXME: The table code should handle that automatically. If not,
    // we should fix it and remove the table part checks.
    if (CheckedPtr table = dynamicDowncast<RenderTable>(box)) {
        // Because we may have added some sections with already computed column structures, we need to
        // sync the table structure with them now. This avoids crashes when adding new cells to the table.
        table->forceSectionsRecalc();
    } else if (CheckedPtr tableSection = dynamicDowncast<RenderTableSection>(box))
        tableSection->setNeedsCellRecalc();

    box.setNeedsLayoutAndInvalidateContentLogicalWidths();
}

void RenderTreeBuilder::removePlacedFloats(RenderBlock& renderer)
{
    if (renderer.renderTreeBeingDestroyed())
        return;

    CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(renderer);
    if (!blockFlow)
        return;

    if (!blockFlow->containsFloats())
        return;
    // Here we remove the floats from the descendants as well, which changes the block's float list.
    auto floatBoxes = WTF::map(blockFlow->placedFloats().list(), [](auto& floatItem) {
        return CheckedRef { downcast<RenderBox>(*protect(floatItem.layoutBox())->rendererForIntegration()) };
    });
    for (auto& floatBox : floatBoxes)
        floatBox->removeFloatingOrOutOfFlowChildFromBlockLists();
}

RenderPtr<RenderBox> RenderTreeBuilder::createAnonymousBoxWithSameTypeAndWithStyle(const RenderBox& renderer, const Style::ComputedStyle& style)
{
    return switchOnType(renderer,
        [&](const RenderTableCell&) -> RenderPtr<RenderBox> {
            return Table::createAnonymousTableCellWithStyle(protect(renderer.document()), style);
        },
        [&](const RenderTableRow&) -> RenderPtr<RenderBox> {
            return Table::createAnonymousTableRowWithStyle(protect(renderer.document()), style);
        },
        [&](const RenderTableSection&) -> RenderPtr<RenderBox> {
            return Table::createAnonymousTableSectionWithStyle(protect(renderer.document()), style);
        },
        [&](const RenderTable&) -> RenderPtr<RenderBox> {
            return Table::createAnonymousTableWithStyle(protect(renderer.document()), style);
        },
        [&](const RenderBlock&) -> RenderPtr<RenderBox> {
            return Block::createAnonymousBlockWithStyle(protect(renderer.document()), style);
        },
        [](const RenderBox&) -> RenderPtr<RenderBox> {
            ASSERT_NOT_REACHED();
            return { };
        }
    );
}

}
