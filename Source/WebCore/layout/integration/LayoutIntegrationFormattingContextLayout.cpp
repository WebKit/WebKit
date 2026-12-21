/*
 * Copyright (c) 2024 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "LayoutIntegrationFormattingContextLayout.h"

#include "BlockLayoutState.h"
#include "GridTypeAliases.h"
#include "InlineLayoutState.h"
#include "LayoutContainingBlockChainIterator.h"
#include "LayoutIntegrationBoxGeometryUpdater.h"
#include "LayoutIntegrationUtils.h"
#include "RenderBlock.h"
#include "RenderBlockFlowInlines.h"
#include "RenderStyleConstants.h"
#include "RenderBoxInlines.h"
#include "RenderElementInlines.h"
#include "RenderLayoutState.h"
#include "RenderObjectInlines.h"
#include "TextBoxTrimmer.h"

namespace WebCore::LayoutIntegration {

static inline const Layout::ElementBox& rootLayoutBox(const Layout::ElementBox& child)
{
    SUPPRESS_UNCHECKED_LOCAL auto* ancestor = &child.parent();
    while (!ancestor->isInitialContainingBlock()) {
        if (ancestor->establishesFormattingContext())
            break;
        ancestor = &ancestor->parent();
    }
    return *ancestor;
}

static void layoutRendererWithOverridingBorderBoxSize(RenderBox& renderer, std::optional<LayoutUnit> overridingBorderBoxLogicalWidth, std::optional<LayoutUnit> overridingBorderBoxLogicalHeight)
{
    if (overridingBorderBoxLogicalWidth) {
        renderer.setOverridingBorderBoxLogicalWidth(*overridingBorderBoxLogicalWidth);
        renderer.setNeedsLayout(MarkingBehavior::OnlyThis);
    }

    if (overridingBorderBoxLogicalHeight) {
        renderer.setOverridingBorderBoxLogicalHeight(*overridingBorderBoxLogicalHeight);
        renderer.setNeedsLayout(MarkingBehavior::OnlyThis);
    }

    renderer.layoutIfNeeded();

    if (overridingBorderBoxLogicalWidth)
        renderer.clearOverridingBorderBoxLogicalWidth();

    if (overridingBorderBoxLogicalHeight)
        renderer.clearOverridingBorderBoxLogicalHeight();
}

// Lay the renderer out at the given overriding border-box size, then feed the result back into modern
// layout's BoxGeometry. containingBlockInlineSize is the inline size positions resolve against.
static void layoutRendererAndUpdateBoxGeometry(const Layout::ElementBox& box, RenderBox& renderer, std::optional<LayoutUnit> overridingBorderBoxLogicalWidth, std::optional<LayoutUnit> overridingBorderBoxLogicalHeight, LayoutUnit containingBlockInlineSize, Layout::LayoutState& layoutState)
{
    layoutRendererWithOverridingBorderBoxSize(renderer, overridingBorderBoxLogicalWidth, overridingBorderBoxLogicalHeight);

    auto updater = BoxGeometryUpdater { layoutState, protect(rootLayoutBox(box)) };
    updater.updateBoxGeometryAfterIntegrationLayout(box, containingBlockInlineSize);
}

void layoutWithFormattingContextForBox(const Layout::ElementBox& box, std::optional<LayoutUnit> overridingBorderBoxLogicalWidth, std::optional<LayoutUnit> overridingBorderBoxLogicalHeight, Layout::LayoutState& layoutState)
{
    CheckedRef renderer = downcast<RenderBox>(*box.rendererForIntegration());
    auto containingBlockInlineSize = overridingBorderBoxLogicalWidth.value_or(protect(renderer->containingBlock())->contentBoxLogicalWidth());
    layoutRendererAndUpdateBoxGeometry(box, renderer.get(), overridingBorderBoxLogicalWidth, overridingBorderBoxLogicalHeight, containingBlockInlineSize, layoutState);
}

static void updateGridItemBoxGeometry(const Layout::ElementBox& box, LayoutUnit gridAreaInlineSize, Layout::LayoutState& layoutState)
{
    ASSERT(box.isGridItem());
    auto updater = BoxGeometryUpdater { layoutState, protect(rootLayoutBox(box)) };
    updater.updateGridItemBoxGeometryAfterIntegrationLayout(box, gridAreaInlineSize);
}

// A measurement layout differs from the final layout only in its inputs: it sets no overriding
// sizes and leaves the grid area block size unset, making the item's block size indefinite. The
// measurement's result is reusable as the final layout's result when nothing in the item's subtree
// can observe that difference in definiteness.
static bool finalLayoutMayDifferFromMeasurement(const RenderBox& gridItem)
{
    CheckedPtr block = dynamicDowncast<RenderBlock>(gridItem);
    if (!block)
        return true;
    // Percentage and calc() block sizes (height, min-height, max-height) of descendants resolve
    // against the item's block size only when it is definite.
    if (block->hasPercentHeightDescendants())
        return true;
    for (CheckedPtr descendant = block->firstChild(); descendant; descendant = descendant->nextInPreOrder(block.get())) {
        // A descendant laid out after the measurement is not part of the measurement's result.
        if (descendant->needsLayout())
            return true;
        // A positioned descendant's percentage block-axis insets resolve against its containing
        // block's block size only when it is definite.
        if ((descendant->isRelativelyPositioned() || descendant->isStickilyPositioned()) && (descendant->style().top().isPercentOrCalculated() || descendant->style().bottom().isPercentOrCalculated()))
            return true;
        // An orthogonal descendant's inline axis is the item's block axis.
        if (descendant->writingMode().isOrthogonal(descendant->parent()->writingMode()))
            return true;
        // A multi-column container balances or fills its columns up to its definite block size.
        if (descendant->isRenderMultiColumnFlow())
            return true;
    }
    // A grid container resolves its flexible and percentage row tracks against its own block size
    // only when it is definite. A fixed block size is already definite.
    if (gridItem.isRenderGrid() && !gridItem.style().logicalHeight().isFixed()) {
        auto hasFlexibleOrPercentageTrackSize = [](auto& trackSizes) {
            return trackSizes.containsIf([](auto& trackSize) {
                if (trackSize.isFitContent())
                    return trackSize.fitContentTrackLength().isPercentOrCalculated();
                return trackSize.minTrackBreadth().isFlex() || trackSize.maxTrackBreadth().isFlex()
                    || trackSize.minTrackBreadth().isPercentOrCalculated() || trackSize.maxTrackBreadth().isPercentOrCalculated();
            });
        };
        auto& gridTemplateRows = gridItem.style().gridTemplateRows();
        if (gridTemplateRows.subgrid || hasFlexibleOrPercentageTrackSize(gridTemplateRows.sizes) || hasFlexibleOrPercentageTrackSize(gridTemplateRows.autoRepeatSizes))
            return true;
        if (hasFlexibleOrPercentageTrackSize(gridItem.style().gridAutoRows()))
            return true;
    }
    return false;
}

void layoutGridItemWithFormattingContext(const Layout::ElementBox& box, std::optional<LayoutUnit> overridingBorderBoxLogicalWidth, std::optional<LayoutUnit> overridingBorderBoxLogicalHeight, LayoutUnit gridAreaInlineSize, std::optional<LayoutUnit> gridAreaBlockSize, const std::optional<Layout::GridItemMeasurement>& measurement, Layout::LayoutState& layoutState)
{
    ASSERT(box.isGridItem());
    CheckedRef renderer = downcast<RenderBox>(*box.rendererForIntegration());

    // Reuse the measurement's layout when the final layout would produce exactly what it already
    // produced: the final border-box size matches the measurement, and the renderer has not been
    // laid out with different inputs since (GridItemMeasurements is per pass, and only a
    // measurement lays the item out during a pass, so a matching measurement is the renderer's
    // current layout).
    auto canReuseMeasurementLayout = [&] {
        if (renderer->needsLayout())
            return false;
        if (!measurement || measurement->gridAreaInlineSize != gridAreaInlineSize)
            return false;
        if (!overridingBorderBoxLogicalWidth || *overridingBorderBoxLogicalWidth != measurement->borderBoxWidth)
            return false;
        if (overridingBorderBoxLogicalHeight && *overridingBorderBoxLogicalHeight != measurement->borderBoxHeight)
            return false;
        return !finalLayoutMayDifferFromMeasurement(renderer.get());
    };
    if (canReuseMeasurementLayout()) {
        updateGridItemBoxGeometry(box, gridAreaInlineSize, layoutState);
        return;
    }

    // A grid item's containing block is its grid area. Keep the grid area's size set on the renderer so
    // descendants resolve percentage/calc sizes and offsets against it during layout (including when the item
    // computes its overflow), and resolve the item's own geometry against it below rather than against the grid
    // container's content box.
    renderer->setGridAreaContentLogicalWidth(gridAreaInlineSize);
    // A grid item measured while sizing the rows has no grid area block size yet. Leave it unset rather than
    // set it to an indefinite size, which hasDefiniteLogicalHeightForPercentageResolutionFromStyle() would
    // treat as definite.
    if (gridAreaBlockSize)
        renderer->setGridAreaContentLogicalHeight(*gridAreaBlockSize);
    layoutRendererWithOverridingBorderBoxSize(renderer.get(), overridingBorderBoxLogicalWidth, overridingBorderBoxLogicalHeight);
    updateGridItemBoxGeometry(box, gridAreaInlineSize, layoutState);
    renderer->clearGridAreaContentSize();
}

NODELETE static inline size_t remainingLinesForLineClamp(auto& inlineLayoutState)
{
    // The lines we have already put on the parent's own lines (and in its earlier nested blocks) are part of the clamp's
    // budget, and the nested block has to lay out within what is left of it. A block level sibling gets this from
    // LineClampUpdater, which drops each preceding sibling's line count from the budget as it goes.
    auto maximumLines = inlineLayoutState.parentBlockLayoutState().lineClamp()->maximumLines;
    auto lineCount = inlineLayoutState.lineCountWithInlineContentIncludingNestedBlocks();
    return maximumLines > lineCount ? maximumLines - lineCount : 0;
}

static inline void updateRenderTreeLineClampBeforeLayout(auto& inlineLayoutState, auto& renderTreeLayoutState)
{
    auto& parentBlockLayoutState = inlineLayoutState.parentBlockLayoutState();

    auto lineClamp = parentBlockLayoutState.lineClamp();
    if (!lineClamp)
        return;

    auto currentLineCount = inlineLayoutState.lineCountWithInlineContentIncludingNestedBlocks();

    if (auto legacyLineClamp = renderTreeLayoutState.legacyLineClamp()) {
        legacyLineClamp->currentLineCount += currentLineCount;
        renderTreeLayoutState.setLegacyLineClamp(legacyLineClamp);
        return;
    }

    if (auto renderTreeLineClamp = renderTreeLayoutState.lineClamp())
        renderTreeLayoutState.setLineClamp(RenderLayoutState::LineClamp { remainingLinesForLineClamp(inlineLayoutState), renderTreeLineClamp->shouldDiscardOverflow, renderTreeLineClamp->clampAfterBox, renderTreeLineClamp->isStableTextWrap, renderTreeLineClamp->hasConstrainedTextWrapContent, renderTreeLineClamp->shouldTrimEndAtClampPoint });
}

NODELETE static inline void updateIFCLineClampAfterLayout(auto& inlineLayoutState, auto& renderTreeLayoutState)
{
    auto& parentBlockLayoutState = inlineLayoutState.parentBlockLayoutState();

    if (!parentBlockLayoutState.lineClamp())
        return;

    auto currentLineCount = inlineLayoutState.lineCountWithInlineContentIncludingNestedBlocks();

    if (auto legacyLineClamp = renderTreeLayoutState.legacyLineClamp()) {
        auto newlyConstructedLineCount = legacyLineClamp->currentLineCount - currentLineCount;
        inlineLayoutState.setLineCountWithInlineContentIncludingNestedBlocks(currentLineCount + newlyConstructedLineCount);
        return;
    }

    // The lines the nested block just produced (what it took off the budget it was given, including the lines of its own
    // nested blocks) count towards the clamp for the lines that follow it, the way a block level sibling's do.
    if (auto renderTreeLineClamp = renderTreeLayoutState.lineClamp()) {
        auto remainingLines = remainingLinesForLineClamp(inlineLayoutState);
        inlineLayoutState.setLineCountWithInlineContentIncludingNestedBlocks(currentLineCount + remainingLines - std::min(remainingLines, renderTreeLineClamp->maximumLines));
    }
}

void layoutWithFormattingContextForBlockInInline(const Layout::ElementBox& block, LayoutPoint blockLineLogicalTopLeft, Layout::InlineLayoutState& inlineLayoutState, Layout::LayoutState& layoutState)
{
    auto& parentBlockLayoutState = inlineLayoutState.parentBlockLayoutState();
    CheckedRef blockRenderer = downcast<RenderBox>(*block.rendererForIntegration());
    CheckedRef rootBlockContainer = downcast<RenderBlockFlow>(*rootLayoutBox(block).rendererForIntegration());
    auto& renderTreeLayoutState = *rootBlockContainer->view().frameView().layoutContext().layoutState();

    updateRenderTreeLineClampBeforeLayout(inlineLayoutState, renderTreeLayoutState);

    auto positionAndMargin = RenderBlockFlow::BlockPositionAndMargin { };
    auto layoutBlockRenderer = [&] {
        if (inlineLayoutState.lineCount()) {
            auto textBoxTrimStartDisabler = TextBoxTrimStartDisabler { blockRenderer.get() };
            positionAndMargin = rootBlockContainer->layoutBlockChildFromInlineLayout(blockRenderer.get(), blockLineLogicalTopLeft.y(), Layout::IntegrationUtils::toMarginInfo(parentBlockLayoutState.marginState()));
            return;
        }
        positionAndMargin = rootBlockContainer->layoutBlockChildFromInlineLayout(blockRenderer.get(), blockLineLogicalTopLeft.y(), Layout::IntegrationUtils::toMarginInfo(parentBlockLayoutState.marginState()));
    };
    layoutBlockRenderer();
    ASSERT(!blockRenderer->needsLayout());

    auto updateIFCAfterLayout = [&] {
        auto updater = BoxGeometryUpdater { layoutState, protect(rootLayoutBox(block)) };
        updater.updateBoxGeometryAfterIntegrationLayout(block, rootBlockContainer->contentBoxLogicalWidth());

        auto& blockGeometry = layoutState.ensureGeometryForBox(block);
        auto borderBoxTop = LayoutUnit { };

        auto contentOffsetAfterSelfCollapsingBlock = blockRenderer->isSelfCollapsingBlock() ? std::max(0_lu, positionAndMargin.childLogicalTop - positionAndMargin.containerLogicalBottom) : 0_lu;
        if (contentOffsetAfterSelfCollapsingBlock) {
            // This is where "next line top position" diverges from "current line's bottom".
            // See the last paragraph at https://www.w3.org/TR/CSS22/box.html#collapsing-margins
            // Instead of stretching the line box (by setting margin on the box) let's simply offset the box.
            // In practical terms, this means the starting position of the next line may not align exactly with where the bottom of the block ends.
            borderBoxTop = contentOffsetAfterSelfCollapsingBlock;
            blockGeometry.setVerticalMargin({ { }, { } });
        } else {
            borderBoxTop = positionAndMargin.childLogicalTop - blockLineLogicalTopLeft.y();
            auto advanceAfter = LayoutUnit { };
            if (alwaysPageBreak(blockRenderer->style().breakAfter()) || blockRenderer->isSelfCollapsingBlock())
                advanceAfter = std::max(0_lu, positionAndMargin.containerLogicalBottom - positionAndMargin.childLogicalTop - blockRenderer->logicalHeight());
            blockGeometry.setVerticalMargin({ borderBoxTop, advanceAfter });
        }
        blockGeometry.setTopLeft(LayoutPoint { blockGeometry.marginStart(), borderBoxTop });

        updateIFCLineClampAfterLayout(inlineLayoutState, renderTreeLayoutState);
        auto marginState = Layout::IntegrationUtils::toMarginState(positionAndMargin.marginInfo);
        // This box's clearance sits above its margin before, so that margin is behind the position the content after
        // the box starts at, even though the box keeps it for that content (CSS 2.2 8.3.1, 9.5.2). A negative margin
        // before is not above the border box at all, which is why this is the positive part only.
        if (auto marginBeforeWithClearance = rootBlockContainer->selfCollapsingMarginBeforeWithClear(blockRenderer.ptr()))
            marginState.marginBeforeWithClearance = *marginBeforeWithClearance;
        parentBlockLayoutState.marginState() = marginState;
    };
    updateIFCAfterLayout();
}

LayoutUnit formattingContextRootLogicalWidthForType(const Layout::ElementBox& box, LogicalWidthType logicalWidthType)
{
    // Either a box inline layout treats as atomic, or a block level box on a line: the render tree lays both of them
    // out, so it is the render tree that knows what they cost (see LineBuilder::handleBlockContent).
    ASSERT(box.establishesFormattingContext() || box.isBlockLevelBox() || box.isAtomicInlineBox());

    CheckedRef renderer = downcast<RenderBox>(*box.rendererForIntegration());

    auto isOrthogonalToContainingBlock = [&] {
        if (!box.isBlockLevelBox() && !box.isAtomicInlineBox())
            return false;
        CheckedPtr containingBlock = renderer->containingBlock();
        return containingBlock && containingBlock->writingMode().isOrthogonal(renderer->writingMode());
    };

    auto intrinsicBlockSizeOfOrthogonalBox = [&] {
        // Laying the box out for its block size lays out its content too, where the box is the root and gets its geometry set in its
        // own writing mode (one BoxGeometry per box, see BoxGeometryUpdater::updateBoxGeometryAfterIntegrationLayout).
        // Put back the geometry the formatting context asking for this width has for the box, e.g. its margins along the line.
        CheckedRef layoutState = renderer->view().layoutState();
        auto& boxGeometry = layoutState->ensureGeometryForBox(box);
        auto boxGeometryInParentFormattingContext = Layout::BoxGeometry { boxGeometry };
        auto intrinsicBlockSize = renderer->computeIntrinsicLogicalHeight();
        boxGeometry = boxGeometryInParentFormattingContext;
        return intrinsicBlockSize;
    };

    switch (logicalWidthType) {
    case LogicalWidthType::MaxContentContribution:
        if (isOrthogonalToContainingBlock())
            return intrinsicBlockSizeOfOrthogonalBox();
        return renderer->maxContentLogicalWidthContribution();
    case LogicalWidthType::MinContentContribution:
        if (isOrthogonalToContainingBlock())
            return intrinsicBlockSizeOfOrthogonalBox();
        return renderer->minContentLogicalWidthContribution();
    case LogicalWidthType::MaxContent:
    case LogicalWidthType::MinContent: {
        auto intrinsicWidthComputationScope = IntrinsicLogicalWidthComputationScope { protect(renderer->view().frameView().layoutContext()), renderer.get() };
        auto [minimunLogicalWidth, maximumLogicalWidth] = renderer->computeIntrinsicLogicalWidths();
        return logicalWidthType == LogicalWidthType::MaxContent ? maximumLogicalWidth : minimunLogicalWidth;
    }
    default:
        ASSERT_NOT_REACHED();
        return { };
    }
}

Layout::GridItemContentLogicalWidths formattingContextRootContentLogicalWidths(const Layout::ElementBox& box)
{
    // The MinContent and MaxContent cases of formattingContextRootLogicalWidthForType, returning
    // both widths from the single computeIntrinsicLogicalWidths() they share.
    ASSERT(box.establishesFormattingContext() || box.isBlockLevelBox() || box.isAtomicInlineBox());
    CheckedRef renderer = downcast<RenderBox>(*box.rendererForIntegration());
    auto intrinsicWidthComputationScope = IntrinsicLogicalWidthComputationScope { protect(renderer->view().frameView().layoutContext()), renderer.get() };
    auto [minContentWidth, maxContentWidth] = renderer->computeIntrinsicLogicalWidths();
    return { minContentWidth, maxContentWidth };
}

LayoutUnit formattingContextRootLogicalHeightForType(const Layout::ElementBox& box, LogicalHeightType logicalHeightType)
{
    UNUSED_PARAM(box);
    ASSERT(box.establishesFormattingContext());

    switch (logicalHeightType) {
    case LogicalHeightType::MinContent: {
        ASSERT_NOT_IMPLEMENTED_YET();
        return { };
    }
    default:
        ASSERT_NOT_REACHED();
        return { };
    }
}

}
