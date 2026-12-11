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
#include "GridItemAligner.h"

#include "GridAreaSizes.h"
#include "GridLayoutState.h"
#include "GridLayoutUtils.h"
#include "LayoutElementBox.h"
#include "PlacedGridItem.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "TrackPositions.h"
#include <wtf/Borrow.h>
#include <wtf/Vector.h>

namespace WebCore::Layout {

GridItemAligner::GridItemAligner(const GridFormattingContext& gridFormattingContext, const GridLayoutState& gridLayoutState)
    : m_gridFormattingContext(gridFormattingContext)
    , m_gridLayoutState(gridLayoutState)
{
}

// https://drafts.csswg.org/css-grid-1/#auto-margins
static Vector<UsedMargins> computeMargins(const PlacedGridItems& placedGridItems, LogicalBoxAxis alignmentAxis, const Vector<LayoutUnit>& borderBoxSizes, const GridAreaSizes& gridAreaSizes)
{
    auto& alignmentAxisGridAreaSizes = alignmentAxis == LogicalBoxAxis::Inline ? gridAreaSizes.inlineSizes : gridAreaSizes.blockSizes;
    Vector<UsedMargins> usedMargins(ReserveCapacityTag { }, placedGridItems.size());
    for (auto [gridItemIndex, placedGridItem] : WTF::indexedRange(placedGridItems)) {
        auto& axisSizes = alignmentAxis == LogicalBoxAxis::Inline ? placedGridItem.inlineAxisSizes() : placedGridItem.blockAxisSizes();
        usedMargins.append(GridLayoutUtils::usedMarginsForAlignment(placedGridItem, axisSizes, borderBoxSizes[gridItemIndex], alignmentAxisGridAreaSizes[gridItemIndex], gridAreaSizes.inlineSizes[gridItemIndex]));
    }
    return usedMargins;
}

// https://drafts.csswg.org/css-align-3/#align-by-baseline
static Vector<std::optional<LayoutUnit>> computeBaselineAlignedMarginBoxPositions(const PlacedGridItems& placedGridItems, const AxisBaselineSharingGroups& baselineSharingGroups, LogicalBoxAxis alignmentAxis, const Vector<UsedMargins>& usedMargins,
    const Vector<LayoutUnit>& borderBoxSizes, const Vector<LayoutUnit>& gridAreaSizes, const TrackPositions& trackPositions, WritingMode formattingContextWritingMode, const IntegrationUtils& integrationUtils)
{
    auto gridAreaStartPosition = [&](size_t gridItemIndex) {
        auto& gridItem = placedGridItems[gridItemIndex];
        return trackPositions.gridLinePosition(alignmentAxis == LogicalBoxAxis::Inline ? gridItem.columnStartLine() : gridItem.rowStartLine());
    };

    // https://drafts.csswg.org/css-align-3/#synthesize-baseline
    auto baselineBorderBoxOffset = [&](size_t gridItemIndex, Style::BaselineAlignmentPreferenceKind baselineAlignmentPreference) {
        if (alignmentAxis == LogicalBoxAxis::Inline) {
            ASSERT_NOT_IMPLEMENTED_YET();
            return 0_lu;
        }

        Borrow borrowedPlacedGridItems { placedGridItems };
        auto& layoutBox = borrowedPlacedGridItems[gridItemIndex].layoutBox();
        auto gridItemWritingMode = placedGridItems[gridItemIndex].writingMode();
        // FIXME: A scroll container's baseline should be clamped to its border box.
        auto itemBaseline = GridItemBaseline::blockAxis(GridLayoutUtils::blockAxisBaselineForGridItem(layoutBox, gridItemWritingMode, formattingContextWritingMode,
            baselineAlignmentPreference, integrationUtils));
        return itemBaseline.resolve(borderBoxSizes[gridItemIndex]);
    };

    Vector<std::optional<LayoutUnit>> baselineAlignedMarginBoxPositions(placedGridItems.size());
    for (auto& baselineSharingGroup : borrow(baselineSharingGroups)) {
        auto& gridItemIndexes = baselineSharingGroup.gridItemIndexes;

        // 1. Find where each item's baseline would be, in the grid container's coordinates, if the
        // item were placed at the start of its grid area.
        auto startAlignedBaselinePositionsInGridContainer = gridItemIndexes.map([&](size_t gridItemIndex) {
            return gridAreaStartPosition(gridItemIndex) + usedMargins[gridItemIndex].marginStart + baselineBorderBoxOffset(gridItemIndex, baselineSharingGroup.baselineAlignmentPreference);
        });

        // 2. Line up the baselines by moving every item down to the lowest one.
        auto maxBaselinePositionInGridContainer = std::ranges::max(startAlignedBaselinePositionsInGridContainer);
        for (auto [itemIndexInGroup, gridItemIndex] : WTF::indexedRange(gridItemIndexes))
            baselineAlignedMarginBoxPositions[gridItemIndex] = maxBaselinePositionInGridContainer - startAlignedBaselinePositionsInGridContainer[itemIndexInGroup];

        // 3. Position the group according to its fallback alignment.
        if (baselineSharingGroup.baselineAlignmentPreference == Style::BaselineAlignmentPreferenceKind::Last) {
            auto marginBoxEndPosition = [&](size_t gridItemIndex) {
                auto [marginStart, marginEnd] = usedMargins[gridItemIndex];
                return gridAreaStartPosition(gridItemIndex) + *baselineAlignedMarginBoxPositions[gridItemIndex] + marginStart + borderBoxSizes[gridItemIndex] + marginEnd;
            };

            auto baselineSharingGroupEndPosition = std::ranges::max(gridItemIndexes.map(marginBoxEndPosition));

            // Every item in a last baseline group shares the same grid area end edge, so any item's grid area can be used.
            auto gridAreaEndPosition = gridAreaStartPosition(gridItemIndexes.first()) + gridAreaSizes[gridItemIndexes.first()];
            // The fallback alignment is safe, so if the group does not fit it stays start-aligned
            // rather than overflowing the start edge of its grid areas.
            // https://drafts.csswg.org/css-align-3/#baseline-values
            auto distanceToGridAreaEnd = std::max(0_lu, gridAreaEndPosition - baselineSharingGroupEndPosition);
            for (auto gridItemIndex : gridItemIndexes)
                *baselineAlignedMarginBoxPositions[gridItemIndex] += distanceToGridAreaEnd;
        }
    }
    return baselineAlignedMarginBoxPositions;
}

static BorderBoxPositions performSelfAlignment(const PlacedGridItems& placedGridItems, LogicalBoxAxis alignmentAxis, WritingMode formattingContextWritingMode, const Vector<UsedMargins>& usedMargins,
    const Vector<LayoutUnit>& borderBoxSizes, const Vector<LayoutUnit>& gridAreaSizes, const Vector<std::optional<LayoutUnit>>& baselineAlignedMarginBoxPositions)
{
    BorderBoxPositions borderBoxPositions(ReserveCapacityTag { }, placedGridItems.size());

    for (auto [gridItemIndex, gridItem] : WTF::indexedRange(placedGridItems)) {
        auto [marginStart, marginEnd] = usedMargins[gridItemIndex];

        // https://drafts.csswg.org/css-grid-1/#auto-margins
        // "As defined for the inline axis of block layout (see CSS2§10.3.3), auto margins in either axis absorb
        // positive free space prior to alignment via the box alignment properties, thereby disabling the effects
        // of any self-alignment properties in that axis."
        auto& axisSizes = alignmentAxis == LogicalBoxAxis::Inline ? gridItem.inlineAxisSizes() : gridItem.blockAxisSizes();
        if (GridLayoutUtils::hasAutoMarginsForAxis(axisSizes)) {
            // Set border box position using marginStart.
            borderBoxPositions.append(marginStart);
            // Skip alignment.
            continue;
        }

        auto marginBoxSize = marginStart + borderBoxSizes[gridItemIndex] + marginEnd;
        auto remainingSpace = gridAreaSizes[gridItemIndex] - marginBoxSize;

        // Normal behavior:
        // https://www.w3.org/TR/css-align-3/#justify-grid
        // https://www.w3.org/TR/css-align-3/#align-grid
        // Sizes as either stretch (typical non-replaced elements) or start (typical replaced elements);
        // see Grid Item Sizing in [CSS-GRID-1]. The resulting box is then start-aligned.
        //
        // Stretching should be handled by GridItemSizer::sizeGridItems.
        //
        // Baseline-aligned items that do not participate in baseline alignment use their fallback alignment.
        auto& specifiedAlignment = alignmentAxis == LogicalBoxAxis::Inline ? gridItem.inlineAxisAlignment() : gridItem.blockAxisAlignment();
        auto baselineAlignedMarginBoxPosition = baselineAlignedMarginBoxPositions[gridItemIndex];
        auto alignment = isBaselineSelfAlignment(specifiedAlignment) && !baselineAlignedMarginBoxPosition ? fallbackAlignment(specifiedAlignment) : specifiedAlignment;
        auto marginBoxPosition = [&] {
            if (baselineAlignedMarginBoxPosition)
                return *baselineAlignedMarginBoxPosition;
            return StyleSelfAlignmentData::adjustmentFromStartEdge(remainingSpace, alignment.position(), alignmentAxis, formattingContextWritingMode, gridItem.writingMode());
        }();

        // Safe alignment must never overflow the start edge, so clamp any negative start-edge offset back to the start.
        if (alignment.overflow() == OverflowAlignment::Safe)
            marginBoxPosition = std::max(0_lu, marginBoxPosition);

        borderBoxPositions.append(marginBoxPosition + usedMargins[gridItemIndex].marginStart);
    }

    return borderBoxPositions;
}

// https://drafts.csswg.org/css-grid-1/#alignment
// After a grid container’s grid tracks have been sized, and the dimensions of all grid items
// are finalized, grid items can be aligned within their grid areas.
GridItemAlignmentResult GridItemAligner::alignGridItems(const PlacedGridItems& placedGridItems, const UsedInlineSizes& usedInlineSizes, const UsedBlockSizes& usedBlockSizes,
    const GridAreaSizes& gridAreaSizes, const UsedTrackPositions& usedTrackPositions) const
{
    auto usedInlineMarginsForAlignment = computeMargins(placedGridItems, LogicalBoxAxis::Inline, usedInlineSizes, gridAreaSizes);
    auto usedBlockMarginsForAlignment = computeMargins(placedGridItems, LogicalBoxAxis::Block, usedBlockSizes, gridAreaSizes);

    auto& layoutState = this->layoutState();
    auto& integrationUtils = formattingContext().integrationUtils();
    auto& baselineSharingGroups = layoutState.baselineSharingGroups;
    auto formattingContextWritingMode = formattingContext().writingMode();
    auto inlineAxisBaselineAlignedMarginBoxPositions = computeBaselineAlignedMarginBoxPositions(placedGridItems, baselineSharingGroups.inlineAxis, LogicalBoxAxis::Inline, usedInlineMarginsForAlignment, usedInlineSizes,
        gridAreaSizes.inlineSizes, usedTrackPositions.columns, formattingContextWritingMode, integrationUtils);
    auto blockAxisBaselineAlignedMarginBoxPositions = computeBaselineAlignedMarginBoxPositions(placedGridItems, baselineSharingGroups.blockAxis, LogicalBoxAxis::Block, usedBlockMarginsForAlignment, usedBlockSizes,
        gridAreaSizes.blockSizes, usedTrackPositions.rows, formattingContextWritingMode, integrationUtils);

    auto inlineAxisPositions = performSelfAlignment(placedGridItems, LogicalBoxAxis::Inline, formattingContextWritingMode, usedInlineMarginsForAlignment, usedInlineSizes, gridAreaSizes.inlineSizes, inlineAxisBaselineAlignedMarginBoxPositions);
    auto blockAxisPositions = performSelfAlignment(placedGridItems, LogicalBoxAxis::Block, formattingContextWritingMode, usedBlockMarginsForAlignment, usedBlockSizes, gridAreaSizes.blockSizes, blockAxisBaselineAlignedMarginBoxPositions);

    return { WTF::move(inlineAxisPositions), WTF::move(blockAxisPositions), WTF::move(usedInlineMarginsForAlignment), WTF::move(usedBlockMarginsForAlignment) };
}

} // namespace WebCore::Layout
