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
#include "RenderFlexibleBox.h"
#include "RenderLayoutState.h"
#include "RenderTableCell.h"
#include "RenderView.h"
#include "StyleUnevaluatedCalcSize.h"
#include <wtf/Borrow.h>

namespace WebCore {
namespace LayoutIntegration {

BlockLayout::BlockLayout(RenderBlockFlow& root)
    : m_root(root)
{
}

static bool isQuirksModeRootElement(const RenderBlockFlow& root)
{
    return root.isDocumentElementRenderer() && root.documentState().inQuirksMode() && !root.isFloatingOrOutOfFlowPositioned();
}

static std::optional<LayoutUnit> contentBoxBlockSize(const RenderBlockFlow& root)
{
    // Like Blink, the root element is sized as if its content filled the viewport less its margins, within its min and max block sizes, and the body fills that.
    if (isQuirksModeRootElement(root)) {
        auto viewportFillingBlockSize = protect(root.view())->pageOrViewLogicalHeight() - root.marginBefore(root.writingMode()) - root.marginAfter(root.writingMode());
        return root.contentBoxLogicalHeight(root.constrainLogicalHeightByMinMax(root.computeLogicalHeight(viewportFillingBlockSize, root.logicalTop()).extent, { }));
    }
    // What RenderBox::computeSizingKeywordLogicalContentHeightUsingGeneric resolves the stretch block sizes of the root's children against (RenderBox::isBlockSizeResolvableForStretch), within the min and max block sizes of a body that fills the root element.
    if (!root.hasDefiniteLogicalHeight() && !root.stretchesToViewport())
        return { };
    return root.availableLogicalHeight(AvailableLogicalHeightType::ExcludeMarginBorderPadding);
}

// "The percentage height calculation quirk" (Quirks Mode Standard §3.5): past the containing blocks with an auto block size, less the margins, border and padding of the body and the root element.
std::optional<LayoutUnit> BlockLayout::contentBoxBlockSizeForPercentages(const RenderBlockFlow& root, std::optional<LayoutUnit> contentBoxBlockSize)
{
    // Percentages behave as auto in an auto-sized view, also past a root element that fills it.
    if (root.stretchesToViewport() && root.view().frameView().isAutoSizeEnabled())
        return { };
    // "The html element fills the viewport quirk" (Quirks Mode Standard §3.6) gives a definite block size. A body that fills the root element and is a root itself goes through the walk below, past the auto block sizes.
    if (isQuirksModeRootElement(root))
        return contentBoxBlockSize;
    // What RenderBox::computePercentageLogicalHeight resolves the percentage block sizes of the root's children against.
    if (!root.skipContainingBlockForPercentHeightCalculation(root, false))
        return root.availableLogicalHeightForPercentageComputation();
    auto isPerpendicular = [&](const RenderBlock& containingBlock) {
        return root.isHorizontalWritingMode() != containingBlock.isHorizontalWritingMode();
    };
    CheckedPtr<const RenderBox> containingBlockChild = &root;
    CheckedPtr<const RenderBlock> containingBlock = &root;
    auto skippedMarginsBorderAndPadding = 0_lu;
    while (containingBlock && !is<RenderView>(*containingBlock) && root.skipContainingBlockForPercentHeightCalculation(*containingBlock, isPerpendicular(*containingBlock))) {
        if (containingBlock->isBody() || containingBlock->isDocumentElementRenderer()) {
            auto writingMode = containingBlock->writingMode();
            skippedMarginsBorderAndPadding += containingBlock->marginBefore(writingMode) + containingBlock->marginAfter(writingMode) + containingBlock->borderAndPaddingLogicalHeight();
        }
        containingBlockChild = containingBlock;
        containingBlock = containingBlock->containingBlock();
    }
    if (!containingBlock)
        return { };
    // Past an auto block size, a percentage does not resolve against a table cell in the same writing mode.
    if (is<RenderTableCell>(*containingBlock) && !isPerpendicular(*containingBlock))
        return { };
    // Percentages behave as auto in an auto-sized view.
    if (is<RenderView>(*containingBlock) && root.view().frameView().isAutoSizeEnabled())
        return { };
    auto blockSize = isPerpendicular(*containingBlock) ? std::optional { containingBlockChild->containingBlockLogicalWidthForContent() } : containingBlock->availableLogicalHeightForPercentageComputation();
    // A flex container stretching its items has a content block size (quirks §3.5 step 4 stops at flex containers).
    if (CheckedPtr flexContainer = dynamicDowncast<RenderFlexibleBox>(*containingBlock); !blockSize && flexContainer && flexContainer->isInCrossAxisStretchLayout())
        blockSize = containingBlock->contentBoxLogicalHeight();
    return blockSize.transform([&](auto blockSize) {
        return std::max(0_lu, blockSize - skippedMarginsBorderAndPadding);
    });
}

static Layout::ConstraintsForBlockContent constraintsForContent(const RenderBlockFlow& root, std::optional<LayoutUnit> contentBoxBlockSize, std::optional<LayoutUnit> contentBoxBlockSizeForPercentages)
{
    // Like RenderBlockFlow::determineLogicalLeftPositionForChild, the content box starts after the vertical scrollbar or the scrollbar-gutter: stable both-edges gutter on the left, clamped to the space past the border and padding, and is placed from the left in right-to-left roots too, where its inline size may be floored at zero.
    auto spaceOnLeft = root.shouldPlaceVerticalScrollbarOnLeft() || root.style().scrollbarGutter().isStableBothEdges() ? std::min<LayoutUnit>(root.verticalScrollbarWidth(), std::max(0_lu, root.logicalWidth() - root.borderAndPaddingLogicalWidth())) : 0_lu;
    auto contentBoxLogicalLeft = root.borderAndPaddingLogicalLeft() + spaceOnLeft;
    auto contentBoxInlineStart = root.writingMode().isLogicalLeftInlineStart() ? contentBoxLogicalLeft : root.logicalWidth() - contentBoxLogicalLeft - root.contentBoxLogicalWidth();
    // What RenderBox::computeSizingKeywordLogicalContentHeightUsingGeneric resolves the -webkit-fill-available block sizes of the root's children against, up to the viewport.
    auto fillAvailableBlockSize = root.availableLogicalHeight(AvailableLogicalHeightType::ExcludeMarginBorderPadding);
    // The root is an independent formatting context, so a stretch block size in its content counts the margins.
    return { { { contentBoxInlineStart, root.contentBoxLogicalWidth() }, root.borderAndPaddingBefore() }, contentBoxBlockSize, contentBoxBlockSizeForPercentages, fillAvailableBlockSize, { .blockStart = false, .blockEnd = false } };
}

void BlockLayout::layout()
{
    auto contentBoxBlockSize = LayoutIntegration::contentBoxBlockSize(root());
    auto result = Layout::BlockFormattingContext { root() }.layout(constraintsForContent(root(), contentBoxBlockSize, contentBoxBlockSizeForPercentages(root(), contentBoxBlockSize)));
    updateRenderers(result);
    addPercentHeightDescendantsOutsideFormattingContext(result);
    // RenderBlockFlow::layoutBlock resolves the block size of the root from this.
    root().setLogicalHeight(root().borderAndPaddingLogicalHeight() + root().scrollbarLogicalHeight() + result.maxContentBlockSize);
}

// Quirks mode: like RenderBox::computePercentageLogicalHeight, a box whose percentage block size resolves against a containing block outside the formatting context registers with it, which lays it out again, and the root with it, when its block size changes (RenderBlockFlow::dirtyForLayoutFromPercentageHeightDescendantsIfBasisChanged). The root lays out the other boxes whenever it lays out.
void BlockLayout::addPercentHeightDescendantsOutsideFormattingContext(const Layout::BlockLayoutResult& result)
{
    for (auto& box : borrow(result.boxes)) {
        SUPPRESS_MEMORY_UNSAFE_CAST CheckedRef renderer = const_cast<RenderBox&>(box.renderer.get());
        CheckedRef blockFlow = downcast<RenderBlockFlow>(renderer);
        CheckedRef style = blockFlow->style();
        // isPercentOrCalculated() leaves out a calc-size() with a keyword basis, such as calc-size(auto, 50%).
        auto hasPercentage = [](const auto& size) {
            return size.isPercentOrCalculated() || (size.isCalcSize() && size.calcSize().hasPercentage());
        };
        if (!hasPercentage(style->logicalHeight()) && !hasPercentage(style->logicalMinHeight()) && !hasPercentage(style->logicalMaxHeight()))
            continue;
        auto resolvesOutsideFormattingContext = false;
        CheckedPtr containingBlock = blockFlow->containingBlock();
        while (containingBlock && !is<RenderView>(*containingBlock) && blockFlow->skipContainingBlockForPercentHeightCalculation(*containingBlock, blockFlow->isHorizontalWritingMode() != containingBlock->isHorizontalWritingMode())) {
            resolvesOutsideFormattingContext |= containingBlock == &root();
            containingBlock = containingBlock->containingBlock();
        }
        if (containingBlock && resolvesOutsideFormattingContext)
            containingBlock->addPercentHeightDescendant(blockFlow);
    }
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
