/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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
#include "LayoutIntegrationBlockLayout.h"

#include "BlockFormattingContext.h"
#include "LayoutRepainter.h"
#include "LocalFrameViewInlines.h"
#include "LocalFrameViewLayoutContext.h"
#include "RenderBlockFlow.h"
#include "RenderBoxInlines.h"
#include "RenderBoxModelObjectInlines.h"
#include "RenderLayoutState.h"
#include "RenderView.h"
#include <wtf/Borrow.h>

namespace WebCore {
namespace LayoutIntegration {

BlockLayout::BlockLayout(RenderBlockFlow& root)
    : m_root(root)
{
}

static std::optional<LayoutUnit> contentBoxBlockSize(const RenderBlockFlow& root)
{
    // "The html element fills the viewport quirk" (Quirks Mode Standard §3.6): like Blink, the root element is sized as if its content filled the viewport less its margins, and the body fills that.
    if (root.isDocumentElementRenderer() && root.documentState().inQuirksMode() && !root.isFloatingOrOutOfFlowPositioned()) {
        auto viewportFillingBlockSize = protect(root.view())->pageOrViewLogicalHeight() - root.marginBefore(root.writingMode()) - root.marginAfter(root.writingMode());
        return root.contentBoxLogicalHeight(root.computeLogicalHeight(viewportFillingBlockSize, root.logicalTop()).extent);
    }
    // What RenderBox::computePercentageLogicalHeight resolves the percentage block sizes of the root's children against.
    return root.availableLogicalHeightForPercentageComputation();
}

static Layout::ConstraintsForBlockContent constraintsForContent(const RenderBlockFlow& root)
{
    auto contentBoxInlineStart = root.borderAndPaddingStart();
    // The vertical scrollbar sits between the border and the padding, so it counts when it is on the inline-start side
    // (RenderBlockFlow::determineLogicalLeftPositionForChild).
    if (root.shouldPlaceVerticalScrollbarOnLeft() == root.writingMode().isLogicalLeftInlineStart())
        contentBoxInlineStart += std::min<LayoutUnit>(root.verticalScrollbarWidth(), std::max(0_lu, root.logicalWidth() - root.borderAndPaddingLogicalWidth()));
    return { { { contentBoxInlineStart, root.contentBoxLogicalWidth() }, root.borderAndPaddingBefore() }, contentBoxBlockSize(root) };
}

void BlockLayout::layout()
{
    auto result = Layout::BlockFormattingContext { root() }.layout(constraintsForContent(root()));
    updateRenderers(result);
    // RenderBlockFlow::layoutBlock resolves the block size of the root from this.
    root().setLogicalHeight(root().borderAndPaddingLogicalHeight() + root().scrollbarLogicalHeight() + result.maxContentBlockSize);
}

void BlockLayout::updateRenderers(const Layout::BlockLayoutResult& result)
{
    auto mutableRenderer = [](const CheckedRef<const RenderBox>& renderer) -> CheckedRef<RenderBox> {
        SUPPRESS_MEMORY_UNSAFE_CAST CheckedRef mutableRenderer = const_cast<RenderBox&>(renderer.get());
        return mutableRenderer;
    };
    Borrow boxes = result.boxes;

    CheckedRef layoutContext = root().view().frameView().layoutContext();
    // The layout state has the paint offset of the root only, not of the boxes inside.
    auto layoutStateDisabler = LayoutStateDisabler { layoutContext.get() };

    // The paint invalidation works from the geometry before anything is written.
    struct PreviousState {
        LayoutRect borderBoxRect;
        bool everHadLayout { false };
    };
    auto previousStates = Vector<PreviousState> { };
    auto layoutRepainters = Vector<LayoutRepainter> { };
    previousStates.reserveInitialCapacity(boxes->size());
    layoutRepainters.reserveInitialCapacity(boxes->size());
    for (auto& box : boxes) {
        CheckedRef renderer = mutableRenderer(box.renderer);
        previousStates.append({ renderer->borderBoxRectInContainer(), renderer->everHadLayout() });
        layoutRepainters.append(LayoutRepainter { renderer });
    }
    Borrow borrowedPreviousStates = previousStates;
    Borrow borrowedLayoutRepainters = layoutRepainters;

    for (auto& box : boxes) {
        CheckedRef renderer = mutableRenderer(box.renderer);
        auto& geometry = box.geometry;
        auto containingBlockWritingMode = renderer->parent()->writingMode();
        renderer->setMarginStart(geometry.marginStart(), containingBlockWritingMode);
        renderer->setMarginEnd(geometry.marginEnd(), containingBlockWritingMode);
        renderer->setMarginBefore(geometry.marginBefore(), containingBlockWritingMode);
        renderer->setMarginAfter(geometry.marginAfter(), containingBlockWritingMode);
        renderer->setLogicalWidth(geometry.borderBoxWidth());
        renderer->setLogicalHeight(geometry.borderBoxHeight());
        // The render tree's block layout collapses with these when it lays out the parent but not this box.
        CheckedRef blockFlow = downcast<RenderBlockFlow>(renderer);
        blockFlow->setMaxMarginBeforeValues(box.collapsedBlockStartMargins.positive, box.collapsedBlockStartMargins.negative);
        blockFlow->setMaxMarginAfterValues(box.collapsedBlockEndMargins.positive, box.collapsedBlockEndMargins.negative);
        blockFlow->setHasMarginBeforeQuirk(box.collapsedBlockStartMarginsAreQuirky);
        blockFlow->setHasMarginAfterQuirk(box.collapsedBlockEndMarginsAreQuirky);
    }

    // The render tree measures the logical left from the left (top in vertical writing modes) edge of the containing block in
    // either direction, so placing a box in a right-to-left containing block needs the containing block's final width.
    for (auto& box : boxes) {
        CheckedRef renderer = mutableRenderer(box.renderer);
        auto& geometry = box.geometry;
        CheckedRef containingBlock = downcast<RenderBox>(*renderer->parent());
        auto logicalLeft = Layout::BoxGeometry::borderBoxLeft(geometry);
        if (!containingBlock->writingMode().isLogicalLeftInlineStart())
            logicalLeft = containingBlock->logicalWidth() - logicalLeft - geometry.borderBoxWidth();
        renderer->setLogicalLocation({ logicalLeft, Layout::BoxGeometry::borderBoxTop(geometry) });
    }

    // How far each box and its containing block moved within the root. While a box is laid out, the render tree's layout delta holds
    // that offset so that its paint invalidation sees it where it was. In reverse post-order the containing block comes before the box.
    auto locationChanges = Vector<LayoutSize>(boxes->size());
    auto containingBlockLocationChanges = Vector<LayoutSize>(boxes->size());
    auto containingBlockIndexes = Vector<size_t> { };
    for (auto boxIndex = boxes->size(); boxIndex--;) {
        CheckedRef renderer = boxes[boxIndex].renderer;
        while (!containingBlockIndexes.isEmpty() && boxes[containingBlockIndexes.last()].renderer.ptr() != renderer->parent())
            containingBlockIndexes.removeLast();
        containingBlockLocationChanges[boxIndex] = containingBlockIndexes.isEmpty() ? LayoutSize { } : locationChanges[containingBlockIndexes.last()];
        locationChanges[boxIndex] = containingBlockLocationChanges[boxIndex] + (borrowedPreviousStates[boxIndex].borderBoxRect.location() - renderer->location());
        containingBlockIndexes.append(boxIndex);
    }

    auto invalidateWithLayoutDelta = [&](LayoutSize layoutDelta, NOESCAPE auto&& invalidate) {
        layoutContext->addLayoutDelta(layoutDelta);
        invalidate();
        layoutContext->addLayoutDelta(-layoutDelta);
    };

    // Descendants come before their ancestors, which the overflow of the ancestors needs.
    for (size_t boxIndex = 0; boxIndex < boxes->size(); ++boxIndex) {
        auto& box = boxes[boxIndex];
        CheckedRef renderer = mutableRenderer(box.renderer);
        CheckedRef blockFlow = downcast<RenderBlockFlow>(renderer);
        blockFlow->clearOverflow();
        // Like RenderBlockFlow::layoutBlock, the content area ends where the content does, not where the box does.
        auto contentArea = blockFlow->blockStartRelativeContentBoxRect();
        auto contentBlockEnd = blockFlow->borderAndPaddingBefore() + box.maxContentBlockSize;
        auto isHorizontalWritingMode = blockFlow->writingMode().isHorizontal();
        if (isHorizontalWritingMode)
            contentArea.shiftMaxYEdgeTo(contentBlockEnd);
        else
            contentArea.shiftMaxXEdgeTo(contentBlockEnd);
        blockFlow->computeInFlowOverflow(contentArea, isHorizontalWritingMode ? RenderBox::ComputeOverflowOptions::MarginsExtendContentAreaX : RenderBox::ComputeOverflowOptions::MarginsExtendContentAreaY);

        // What RenderBlockFlow::layoutBlock invalidates: changes inside the box, at the place it had before it moved.
        invalidateWithLayoutDelta(locationChanges[boxIndex], [&] {
            borrowedLayoutRepainters[boxIndex].repaintAfterLayout();
        });
        // What RenderBlock::layout does once the box is laid out.
        blockFlow->setShouldForceRelayoutChildren(false);
        renderer->invalidateBackgroundObscurationStatus();
        renderer->setScrollAnchoringSuppressionStyleChanged(false);
        renderer->clearNeedsLayout();

        if (!renderer->checkForRepaintDuringLayout())
            continue;
        auto& previousState = borrowedPreviousStates[boxIndex];
        invalidateWithLayoutDelta(containingBlockLocationChanges[boxIndex], [&] {
            if (!previousState.everHadLayout)
                renderer->repaint();
            else if (!renderer->parent()->selfNeedsLayout())
                renderer->repaintDuringLayoutIfMoved(previousState.borderBoxRect);
        });
    }
}

} // namespace LayoutIntegration
} // namespace WebCore
