/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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
#include "GridFormattingContext.h"

#include "BaselineAlignmentResolver.h"
#include "ContentAligner.h"
#include "ExplicitGridResolver.h"
#include "GridAreaSizes.h"
#include "GridItemAligner.h"
#include "GridItemPlacer.h"
#include "GridItemRect.h"
#include "GridItemSizer.h"
#include "GridLayoutState.h"
#include "GridLayoutUtils.h"
#include "GridSizer.h"
#include "LayoutBoxGeometry.h"
#include "LayoutChildIterator.h"
#include "NotImplemented.h"
#include "PlacedGridItem.h"
#include "RenderElementInlines.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleGapGutter.h"
#include "StylePrimitiveNumeric.h"
#include "TrackPositions.h"
#include "TrackSizingFunctions.h"
#include "UnplacedGridItem.h"
#include "UsedStyle.h"
#include "UsedTrackSizes.h"

#include <wtf/Vector.h>

namespace WebCore::Layout {

GridFormattingContext::GridFormattingContext(const ElementBox& gridBox, LayoutState& layoutState)
    : m_gridBox(gridBox)
    , m_globalLayoutState(layoutState)
    , m_integrationUtils(layoutState)
{
}

static LogicalGridItems constructLogicalGridItems(const ElementBox& gridBox)
{
    LogicalGridItems logicalGridItems;
    for (CheckedRef gridItem : childrenOfType<ElementBox>(gridBox)) {
        if (gridItem->isOutOfFlowPositioned())
            continue;

        logicalGridItems.append(gridItem);
    }

    std::ranges::stable_sort(logicalGridItems, { }, [](auto& gridItem) {
        return gridItem->style().order().value;
    });
    return logicalGridItems;
}

static LeadingImplicitTracks computeLeadingImplicitTracks(const LogicalGridItems& logicalGridItems, const ExplicitGridTrackSizes& explicitGridTrackSizes)
{
    // Negative line placements are resolved against the explicit grid track count, which can still
    // produce a negative line when the placement counts past the start edge of the explicit grid.
    // Those are normalized by shifting every line forward by the magnitude of the most-negative
    // resolved line, so e.g. with 3 explicit columns a column-start of -5 resolves to line -1,
    // which shifts all column lines forward by 1 and maps to matrix column 0. That magnitude is
    // also the number of leading implicit tracks the grid needs to generate.
    auto explicitColumnCount = explicitGridTrackSizes.columnsCount();
    auto explicitRowCount = explicitGridTrackSizes.rowsCount();
    int minimumColumnLine = 0;
    int minimumRowLine = 0;
    for (auto& gridItem : logicalGridItems) {
        CheckedRef gridItemStyle = gridItem->style();
        if (auto columnRange = UnplacedGridItem::resolveDefinitePosition(gridItemStyle->gridItemColumnStart(), gridItemStyle->gridItemColumnEnd(), explicitColumnCount)) {
            auto [startLine, endLine] = *columnRange;
            minimumColumnLine = std::min({ minimumColumnLine, startLine, endLine });
        }
        if (auto rowRange = UnplacedGridItem::resolveDefinitePosition(gridItemStyle->gridItemRowStart(), gridItemStyle->gridItemRowEnd(), explicitRowCount)) {
            auto [startLine, endLine] = *rowRange;
            minimumRowLine = std::min({ minimumRowLine, startLine, endLine });
        }
    }

    return {
        minimumColumnLine < 0 ? static_cast<size_t>(-minimumColumnLine) : 0,
        minimumRowLine < 0 ? static_cast<size_t>(-minimumRowLine) : 0
    };
}

struct GridItemPlacementResult {
    GridAreas gridAreas;
    size_t columnsCount { 0 };
    size_t rowsCount { 0 };
};

// https://drafts.csswg.org/css-grid-1/#auto-placement-algo
// "To aid in clarity, this algorithm is written with the assumption that grid-auto-flow has row specified.
// If it is instead set to column, swap all mentions of rows and columns, inline and block, etc. in this algorithm."
static GridAutoFlowRelativeItemPositions gridAutoFlowRelativeItemPositions(const LogicalGridItems& logicalGridItems, GridAutoFlowDirection direction)
{
    bool isColumnFlow = direction == GridAutoFlowDirection::Column;
    return logicalGridItems.map([&](auto& gridItem) {
        CheckedRef gridItemStyle = gridItem->style();

        auto gridItemColumnStart = gridItemStyle->gridItemColumnStart();
        auto gridItemColumnEnd = gridItemStyle->gridItemColumnEnd();
        auto gridItemRowStart = gridItemStyle->gridItemRowStart();
        auto gridItemRowEnd = gridItemStyle->gridItemRowEnd();

        return GridAutoFlowRelativeItemPosition {
            gridItem,
            isColumnFlow ? gridItemRowStart : gridItemColumnStart,
            isColumnFlow ? gridItemRowEnd : gridItemColumnEnd,
            isColumnFlow ? gridItemColumnStart : gridItemRowStart,
            isColumnFlow ? gridItemColumnEnd : gridItemRowEnd
        };
    });
}

static GridAutoFlowRelativeTrackCounts gridAutoFlowRelativeTrackCounts(size_t columnsCount, size_t rowsCount, GridAutoFlowDirection direction)
{
    if (direction == GridAutoFlowDirection::Column)
        return { rowsCount, columnsCount };
    return { columnsCount, rowsCount };
}

static GridItemPlacementResult gridItemPlacementResultFromGridAutoFlowRelative(GridAutoFlowRelativePlacementResult&& placementResult, GridAutoFlowDirection direction)
{
    bool isColumnFlow = direction == GridAutoFlowDirection::Column;
    auto gridAreas = WTF::map(WTF::move(placementResult.gridAreas), [&](std::pair<UnplacedGridItem, GridAutoFlowRelativeAreaLines>&& flowRelativeGridArea) {
        auto& [item, flowRelativeLines] = flowRelativeGridArea;
        auto lines = isColumnFlow
            ? GridAreaLines { flowRelativeLines.autoFlowStartLine, flowRelativeLines.autoFlowEndLine, flowRelativeLines.nonAutoFlowStartLine, flowRelativeLines.nonAutoFlowEndLine }
            : GridAreaLines { flowRelativeLines.nonAutoFlowStartLine, flowRelativeLines.nonAutoFlowEndLine, flowRelativeLines.autoFlowStartLine, flowRelativeLines.autoFlowEndLine };
        return std::pair { WTF::move(item), lines };
    });

    auto& trackCounts = placementResult.trackCounts;
    auto columnsCount = isColumnFlow ? trackCounts.autoFlowTracksCount : trackCounts.nonAutoFlowTracksCount;
    auto rowsCount = isColumnFlow ? trackCounts.nonAutoFlowTracksCount : trackCounts.autoFlowTracksCount;
    return { WTF::move(gridAreas), columnsCount, rowsCount };
}

static Style::GridTrackSizes gridAutoTrackSizesWithPercentagesConvertedToAuto(const Style::GridTrackSizes& gridAutoTrackSizes)
{
    return Style::GridTrackSizes { Style::GridTrackSizeList::map(gridAutoTrackSizes, GridLayoutUtils::trackSizeWithPercentagesConvertedToAuto) };
}

static Vector<Style::GridTrackSize> trackSizesWithPercentagesConvertedToAuto(const Vector<Style::GridTrackSize>& trackSizes)
{
    return trackSizes.map(GridLayoutUtils::trackSizeWithPercentagesConvertedToAuto);
}

static bool hasPercentageTrackSize(const auto& trackSizes)
{
    return trackSizes.containsIf([](auto& trackSize) {
        if (trackSize.isFitContent())
            return trackSize.fitContentTrackLength().isPercentOrCalculated();
        return trackSize.minTrackBreadth().isPercentOrCalculated() || trackSize.maxTrackBreadth().isPercentOrCalculated();
    });
}

NODELETE static GridContainerAxisSizes gridContainerAxisSizes(const AxisConstraint& axisConstraint)
{
    auto containerMinimumSize = axisConstraint.containerMinimumSize();
    auto containerMaximumSize = axisConstraint.containerMaximumSize();
    if (axisConstraint.scenario() == AxisConstraint::FreeSpaceScenario::Definite)
        return { axisConstraint.availableSpace(), containerMinimumSize, containerMaximumSize };

    return { { }, containerMinimumSize, containerMaximumSize };
}

static ExplicitGridTrackSizes explicitGridTrackSizesForIntrinsicWidths(const Style::ComputedStyle& gridStyle, const GridContainerAxisSizes& inlineAxisContainerSizes, const GridContainerAxisSizes& blockAxisContainerSizes, LayoutUnit usedColumnGap, LayoutUnit usedRowGap)
{
    auto explicitGridTrackSizes = ExplicitGridResolver::resolve(gridStyle, inlineAxisContainerSizes, blockAxisContainerSizes, usedColumnGap, usedRowGap);
    return {
        trackSizesWithPercentagesConvertedToAuto(explicitGridTrackSizes.columnTrackSizes),
        trackSizesWithPercentagesConvertedToAuto(explicitGridTrackSizes.rowTrackSizes),
        explicitGridTrackSizes.columnAutoRepeatTracksIndexes,
        explicitGridTrackSizes.rowAutoRepeatTracksIndexes
    };
}

static TrackSizingFunctions convertGridTrackSizeToTrackSizingFunctions(const Style::GridTrackSize& gridTrackSize, const Style::ZoomFactor& zoom)
{
    auto minTrackSizingFunction = [&]() {
        // If the track was sized with a minmax() function, this is the first argument to that function.
        if (gridTrackSize.isMinMax())
            return gridTrackSize.minTrackBreadth();

        // If the track was sized with a <flex> value or fit-content() function, auto.
        if (gridTrackSize.isFitContent() || gridTrackSize.minTrackBreadth().isFlex())
            return Style::GridTrackBreadth { CSS::Keyword::Auto { } };

        // Otherwise, the track's sizing function.
        return gridTrackSize.minTrackBreadth();
    };

    auto maxTrackSizingFunction = [&]() -> MaxTrackSizingFunction {
        // If the track was sized with a minmax() function, this is the second argument to that function.
        if (gridTrackSize.isMinMax())
            return gridTrackSize.maxTrackBreadth();

        // Otherwise, the track’s sizing function. In all cases, treat auto and fit-content() as max-content,
        // except where specified otherwise for fit-content().
        // Note: This special treatment is handled inside of TrackSizingAlgorithm.
        if (gridTrackSize.isFitContent())
            return Style::GridTrackSize::FitContent { gridTrackSize.fitContentTrackLength() };

        return gridTrackSize.maxTrackBreadth();
    };

    return TrackSizingFunctions { minTrackSizingFunction(), maxTrackSizingFunction(), zoom };
}

// Generates track sizing functions for implicitTracksCount implicit tracks using
// grid-auto-{columns,rows}, cycling forwards through the provided sizes starting from the first.
static TrackSizingFunctionsList generateImplicitTrackSizingFunctions(size_t implicitTracksCount, const Style::GridTrackSizes& gridAutoTrackSizes, const Style::ZoomFactor& zoom)
{
    TrackSizingFunctionsList trackSizingFunctionsForImplicitGrid(ReserveCapacityTag { }, implicitTracksCount);

    // Cycle through grid-auto-{columns,rows} values using modulo.
    for (size_t i = 0; i < implicitTracksCount; ++i) {
        size_t autoTrackIndex = i % gridAutoTrackSizes.size();
        trackSizingFunctionsForImplicitGrid.append(convertGridTrackSizeToTrackSizingFunctions(gridAutoTrackSizes[autoTrackIndex], zoom));
    }

    return trackSizingFunctionsForImplicitGrid;
}

static TrackSizingFunctionsList trackSizingFunctions(size_t totalTracksCount, size_t leadingImplicitTracksCount, const Vector<Style::GridTrackSize>& gridTemplateTrackSizes, const Style::GridTrackSizes& gridAutoTrackSizes, const BitVector& collapsedTracksList, const Style::ZoomFactor& zoom)
{
    auto explicitTracksCount = gridTemplateTrackSizes.size();
    ASSERT_WITH_MESSAGE(totalTracksCount >= leadingImplicitTracksCount + explicitTracksCount, "Total tracks should be at least as many as the leading implicit tracks plus the explicit tracks");

    TrackSizingFunctionsList trackSizingFunctions(ReserveCapacityTag { }, totalTracksCount);

    // https://drafts.csswg.org/css-grid-1/#auto-tracks
    // "The last implicit grid track before the explicit grid receives the last specified size, and so on backwards"
    // Check for leading tracks before reversing: Style::reversedTrackSizes copies
    // grid-auto-{columns,rows}, and most grids have nothing before the explicit grid to spend it on.
    if (leadingImplicitTracksCount) {
        auto leadingTrackSizingFunctions = generateImplicitTrackSizingFunctions(leadingImplicitTracksCount, Style::reversedTrackSizes(gridAutoTrackSizes), zoom);
        trackSizingFunctions.appendRange(leadingTrackSizingFunctions.rbegin(), leadingTrackSizingFunctions.rend());
    }

    // https://drafts.csswg.org/css-grid-1/#algo-terms
    // Map explicit tracks from grid-template-{columns,rows}
    for (auto& gridTrackSize : gridTemplateTrackSizes)
        trackSizingFunctions.append(convertGridTrackSizeToTrackSizingFunctions(gridTrackSize, zoom));

    // https://drafts.csswg.org/css-grid-1/#auto-tracks
    // "The first track after the last explicitly-sized track receives the first specified size, and so on forwards"
    auto trailingImplicitTracksCount = totalTracksCount - leadingImplicitTracksCount - explicitTracksCount;
    trackSizingFunctions.appendVector(generateImplicitTrackSizingFunctions(trailingImplicitTracksCount, gridAutoTrackSizes, zoom));

    // https://drafts.csswg.org/css-grid-1/#collapsed-track
    for (auto collapsedTrackIndex : collapsedTracksList)
        trackSizingFunctions[collapsedTrackIndex] = convertGridTrackSizeToTrackSizingFunctions(Style::GridTrackSize { CSS::Literals::px(0) }, zoom);

    ASSERT(trackSizingFunctions.size() == totalTracksCount);
    return trackSizingFunctions;
}

// https://drafts.csswg.org/css-grid-1/#valdef-repeat-auto-fit
static BitVector collapsedTracksList(WTF::Range<size_t> autoFitTracksIndexes, size_t leadingImplicitTracksCount, const PlacedGridItemSpanList& gridItemSpans)
{
    // The grid size limit leaves no auto-fit tracks when the tracks before the repeat() already reach it.
    if (!autoFitTracksIndexes)
        return { };

    // The auto-fit tracks are indexed within the explicit grid, which starts after the leading implicit tracks.
    auto firstAutoFitTrackIndex = leadingImplicitTracksCount + autoFitTracksIndexes.begin();
    auto lastAutoFitTrackIndex = leadingImplicitTracksCount + autoFitTracksIndexes.end() - 1;

    // "...after grid item placement any empty repeated tracks are collapsed. An empty track is one with no
    // in-flow grid items placed into or spanning across it."
    BitVector collapsedTracks;
    collapsedTracks.ensureSize(lastAutoFitTrackIndex + 1);
    for (auto trackIndex = firstAutoFitTrackIndex; trackIndex <= lastAutoFitTrackIndex; ++trackIndex) {
        bool isEmptyTrack = std::ranges::none_of(gridItemSpans, [&](auto& gridItemSpan) {
            return gridItemSpan.contains(trackIndex);
        });
        if (isEmptyTrack)
            collapsedTracks.quickSet(trackIndex);
    }
    return collapsedTracks;
}

static BitVector collapsedColumnTracksList(const ExplicitGridTrackSizes& explicitGridTrackSizes, LeadingImplicitTracks leadingImplicitTracks, const GridAreas& gridAreas)
{
    auto columnSpans = gridAreas.map([](auto& gridArea) {
        return WTF::Range<size_t> { gridArea.second.columnStartLine, gridArea.second.columnEndLine };
    });
    return collapsedTracksList(explicitGridTrackSizes.columnAutoRepeatTracksIndexes, leadingImplicitTracks.columnsCount, columnSpans);
}

static BitVector collapsedRowTracksList(const ExplicitGridTrackSizes& explicitGridTrackSizes, LeadingImplicitTracks leadingImplicitTracks, const GridAreas& gridAreas)
{
    auto rowSpans = gridAreas.map([](auto& gridArea) {
        return WTF::Range<size_t> { gridArea.second.rowStartLine, gridArea.second.rowEndLine };
    });
    return collapsedTracksList(explicitGridTrackSizes.rowAutoRepeatTracksIndexes, leadingImplicitTracks.rowsCount, rowSpans);
}

// https://drafts.csswg.org/css-align-3/#valdef-justify-content-left
static StyleContentAlignmentData contentAlignmentWithLogicalPosition(const StyleContentAlignmentData& resolvedContentAlignment, WritingMode writingMode)
{
    auto position = resolvedContentAlignment.position();
    if (position != ContentPosition::Left && position != ContentPosition::Right)
        return resolvedContentAlignment;
    // FIXME: Grids with RTL direction or a vertical writing mode are not supported yet (GridHasRTLDirection, GridHasUnsupportedWritingMode).
    if (!writingMode.isHorizontal() || !writingMode.isBidiLTR())
        ASSERT_NOT_IMPLEMENTED_YET();
    bool alignsToLineLeft = position == ContentPosition::Left;
    auto logicalPosition = alignsToLineLeft == writingMode.isBidiLTR() ? ContentPosition::Start : ContentPosition::End;
    return { logicalPosition, resolvedContentAlignment.distribution(), resolvedContentAlignment.overflow() };
}

// https://drafts.csswg.org/css-grid-2/#grid-align
static UsedTrackPositions alignedTrackPositions(UsedTrackSizes&& usedTrackSizes, const GridLayoutState& layoutState,
    LayoutUnit inlineAlignmentContainerSize, LayoutUnit blockAlignmentContainerSize)
{
    return {
        ContentAligner::alignTracks(WTF::move(usedTrackSizes.columnSizes), layoutState.collapsedColumnTracksList, layoutState.usedColumnGap, layoutState.usedJustifyContent, inlineAlignmentContainerSize),
        ContentAligner::alignTracks(WTF::move(usedTrackSizes.rowSizes), layoutState.collapsedRowTracksList, layoutState.usedRowGap, layoutState.usedAlignContent, blockAlignmentContainerSize)
    };
}

static LayoutUnit usedGapValue(const Style::GapGutter& gap, const Style::ComputedStyle& style)
{
    if (gap.isNormal())
        return { };

    // Only handle fixed length gaps for now
    if (auto fixedGap = gap.tryFixed())
        return Style::evaluate<LayoutUnit>(*fixedGap, 0_lu, style.usedZoomForLength());

    ASSERT_NOT_REACHED();
    return { };
}

static GridItemRects computeGridItemRects(const PlacedGridItems& placedGridItems, const BorderBoxPositions& inlineAxisPositions,
    const BorderBoxPositions& blockAxisPositions, const UsedInlineSizes& usedInlineSizes, const UsedBlockSizes& usedBlockSizes,
    const Vector<UsedMargins>& usedInlineMargins, const Vector<UsedMargins>& usedBlockMargins)
{
    GridItemRects gridItemRects(ReserveCapacityTag { }, placedGridItems.size());

    for (size_t gridItemIndex = 0; gridItemIndex < placedGridItems.size(); ++gridItemIndex) {
        auto borderBoxRect = LayoutRect { inlineAxisPositions[gridItemIndex], blockAxisPositions[gridItemIndex],
            usedInlineSizes[gridItemIndex], usedBlockSizes[gridItemIndex]
        };

        auto& gridItemInlineMargins = usedInlineMargins[gridItemIndex];
        auto& gridItemBlockMargins = usedBlockMargins[gridItemIndex];
        auto marginEdges = RectEdges<LayoutUnit> {
            gridItemBlockMargins.marginStart,
            gridItemInlineMargins.marginEnd,
            gridItemBlockMargins.marginEnd,
            gridItemInlineMargins.marginStart
        };

        auto& placedGridItem = placedGridItems[gridItemIndex];
        gridItemRects.append({ borderBoxRect, marginEdges, placedGridItem.gridAreaLines(), placedGridItem.layoutBox() });
    }
    return gridItemRects;
}

static GridAreaSizes computeGridAreaSizes(const PlacedGridItems& gridItems, const UsedTrackPositions& usedTrackPositions)
{
    auto gridItemsCount = gridItems.size();
    GridAreaSizes gridAreaSizes;
    gridAreaSizes.inlineSizes.reserveInitialCapacity(gridItemsCount);
    gridAreaSizes.blockSizes.reserveInitialCapacity(gridItemsCount);

    for (auto& gridItem : gridItems) {
        gridAreaSizes.inlineSizes.append(usedTrackPositions.columns.gridAreaSize(gridItem.columnStartLine(), gridItem.columnEndLine()));
        gridAreaSizes.blockSizes.append(usedTrackPositions.rows.gridAreaSize(gridItem.rowStartLine(), gridItem.rowEndLine()));
    }
    return gridAreaSizes;
}

// https://www.w3.org/TR/CSS2/visudet.html#min-max-heights
// "The tentative used height is calculated (without 'min-height' and 'max-height') following the rules under
// "Calculating heights and margins" above. If this tentative height is greater than 'max-height', the rules above
// are applied again, but this time using the value of 'max-height' as the computed value for 'height'. If the
// resulting height is smaller than 'min-height', the rules above are applied again, but this time using the value
// of 'min-height' as the computed value for 'height'."
LayoutUnit GridFormattingContext::usedAutoBlockContentSize(LayoutUnit blockContentSize, const AxisConstraint& blockAxisConstraint)
{
    if (auto containerMaximumSize = blockAxisConstraint.containerMaximumSize())
        blockContentSize = std::min(blockContentSize, *containerMaximumSize);
    if (auto containerMinimumSize = blockAxisConstraint.containerMinimumSize())
        blockContentSize = std::max(blockContentSize, *containerMinimumSize);
    return blockContentSize;
}

GridLayoutResult GridFormattingContext::layout(GridLayoutConstraints layoutConstraints)
{
    auto logicalGridItems = constructLogicalGridItems(root());
    CheckedRef gridStyle = root().style();
    auto usedColumnGap = usedGapValue(gridStyle->columnGap(), gridStyle);
    auto usedRowGap = usedGapValue(gridStyle->rowGap(), gridStyle);
    auto explicitGridTrackSizes = ExplicitGridResolver::resolve(gridStyle, gridContainerAxisSizes(layoutConstraints.inlineAxis), gridContainerAxisSizes(layoutConstraints.blockAxis), usedColumnGap, usedRowGap);
    auto leadingImplicitTracks = computeLeadingImplicitTracks(logicalGridItems, explicitGridTrackSizes);

    GridAutoFlowOptions autoFlowOptions {
        .strategy = gridStyle->gridAutoFlow().isDense() ? PackingStrategy::Dense : PackingStrategy::Sparse,
        .direction = gridStyle->gridAutoFlow().isRow() ? GridAutoFlowDirection::Row : GridAutoFlowDirection::Column
    };

    // https://drafts.csswg.org/css-grid-1/#track-sizes
    // If the size of the grid container depends on the size of its tracks, then the
    // <percentage> must be treated as auto, for the purpose of calculating the intrinsic
    // sizes of the grid container and then resolve against that resulting grid container
    // size for the purpose of laying out the grid and its items.
    // This is evaluated per-axis: percentages in column tracks depend on inline-axis constraints,
    // and percentages in row tracks depend on block-axis constraints.
    auto inlineAxisDependsOnTracks = layoutConstraints.inlineAxis.scenario() != AxisConstraint::FreeSpaceScenario::Definite;
    auto blockAxisDependsOnTracks = layoutConstraints.blockAxis.scenario() != AxisConstraint::FreeSpaceScenario::Definite;

    // https://drafts.csswg.org/css-sizing-4/#aspect-ratio-minimum
    ASSERT(layoutConstraints.applyAspectRatioAutomaticMinimum == ApplyAspectRatioAutomaticMinimum::No || !blockAxisDependsOnTracks);
    bool applyAspectRatioAutomaticMinimum = layoutConstraints.applyAspectRatioAutomaticMinimum == ApplyAspectRatioAutomaticMinimum::Yes;

    if (inlineAxisDependsOnTracks)
        explicitGridTrackSizes.columnTrackSizes = trackSizesWithPercentagesConvertedToAuto(explicitGridTrackSizes.columnTrackSizes);
    // The rows as specified are kept for the second grid sizing pass, which resolves their percentages.
    Vector<Style::GridTrackSize> specifiedRowTrackSizes;
    if (blockAxisDependsOnTracks || applyAspectRatioAutomaticMinimum)
        specifiedRowTrackSizes = std::exchange(explicitGridTrackSizes.rowTrackSizes, trackSizesWithPercentagesConvertedToAuto(explicitGridTrackSizes.rowTrackSizes));

    auto gridAutoColumns = inlineAxisDependsOnTracks ? gridAutoTrackSizesWithPercentagesConvertedToAuto(gridStyle->gridAutoColumns()) : gridStyle->gridAutoColumns();
    auto gridAutoRows = blockAxisDependsOnTracks || applyAspectRatioAutomaticMinimum ? gridAutoTrackSizesWithPercentagesConvertedToAuto(gridStyle->gridAutoRows()) : gridStyle->gridAutoRows();

    GridDefinition gridDefinition { WTF::move(explicitGridTrackSizes), gridAutoColumns, gridAutoRows, autoFlowOptions, gridStyle->usedZoomForLength() };

    auto usedJustifyContent = contentAlignmentWithLogicalPosition(root().usedStyle().justifyContent(), writingMode());
    auto usedAlignContent = root().usedStyle().alignContent();

    // https://drafts.csswg.org/css-grid-1/#layout-algorithm
    // 1. Run the Grid Item Placement Algorithm to resolve the placement of all grid items in the grid.
    auto direction = autoFlowOptions.direction;
    auto gridAutoFlowRelativePlacementResult = GridItemPlacer { autoFlowOptions.strategy }.placeItems(
        gridAutoFlowRelativeItemPositions(logicalGridItems, direction),
        gridAutoFlowRelativeTrackCounts(leadingImplicitTracks.columnsCount, leadingImplicitTracks.rowsCount, direction),
        gridAutoFlowRelativeTrackCounts(gridDefinition.explicitGridTrackSizes.columnsCount(), gridDefinition.explicitGridTrackSizes.rowsCount(), direction));
    auto gridItemPlacementResult = gridItemPlacementResultFromGridAutoFlowRelative(WTF::move(gridAutoFlowRelativePlacementResult), direction);

    auto& gridAreas = gridItemPlacementResult.gridAreas;
    auto collapsedColumnTracks = gridStyle->gridTemplateColumns().autoRepeatType == AutoRepeatType::Fit ? collapsedColumnTracksList(gridDefinition.explicitGridTrackSizes, leadingImplicitTracks, gridAreas) : BitVector { };
    auto collapsedRowTracks = gridStyle->gridTemplateRows().autoRepeatType == AutoRepeatType::Fit ? collapsedRowTracksList(gridDefinition.explicitGridTrackSizes, leadingImplicitTracks, gridAreas) : BitVector { };

    auto placedGridItems = constructPlacedGridItems(gridAreas);
    auto columnTrackSizingFunctionsList = trackSizingFunctions(gridItemPlacementResult.columnsCount, leadingImplicitTracks.columnsCount, gridDefinition.explicitGridTrackSizes.columnTrackSizes, gridDefinition.gridAutoColumns, collapsedColumnTracks, gridDefinition.zoom);
    auto rowTrackSizingFunctionsList = trackSizingFunctions(gridItemPlacementResult.rowsCount, leadingImplicitTracks.rowsCount, gridDefinition.explicitGridTrackSizes.rowTrackSizes, gridDefinition.gridAutoRows, collapsedRowTracks, gridDefinition.zoom);
    auto baselineSharingGroups = BaselineAlignmentResolver::resolve(placedGridItems, columnTrackSizingFunctionsList, rowTrackSizingFunctionsList, layoutConstraints);
    GridLayoutState layoutState { layoutConstraints, usedJustifyContent, usedAlignContent, usedColumnGap, usedRowGap, WTF::move(collapsedColumnTracks), WTF::move(collapsedRowTracks), WTF::move(baselineSharingGroups) };
    GridItemMeasurements gridItemMeasurements(placedGridItems.size());

    // 2. Find the size of the grid container.
    auto usedTrackSizes = [&] {
        if (applyAspectRatioAutomaticMinimum) {
            GridLayoutConstraints minContentLayoutConstraints { layoutConstraints.inlineAxis, AxisConstraint::minContent() };
            GridLayoutState minContentLayoutState { minContentLayoutConstraints, usedJustifyContent, usedAlignContent, usedColumnGap, usedRowGap, layoutState.collapsedColumnTracksList, layoutState.collapsedRowTracksList, layoutState.baselineSharingGroups };
            return GridSizer { *this, minContentLayoutState, gridItemMeasurements }.sizeGrid(placedGridItems, columnTrackSizingFunctionsList, rowTrackSizingFunctionsList);
        }
        return GridSizer { *this, layoutState, gridItemMeasurements }.sizeGrid(placedGridItems, columnTrackSizingFunctionsList, rowTrackSizingFunctionsList);
    }();
    auto usedBlockContentSize = [&] {
        auto& blockAxisConstraint = layoutConstraints.blockAxis;
        if (blockAxisConstraint.scenario() == AxisConstraint::FreeSpaceScenario::Definite && !applyAspectRatioAutomaticMinimum)
            return blockAxisConstraint.availableSpace();

        auto& rowSizes = usedTrackSizes.rowSizes;
        auto blockContentSize = std::reduce(rowSizes.begin(), rowSizes.end()) + GridLayoutUtils::totalGuttersSize(rowSizes.size(), layoutState.collapsedRowTracksList, layoutState.usedRowGap);
        if (applyAspectRatioAutomaticMinimum) {
            // The automatic minimum is the min-content size capped by the maximum size, and the block
            // size is the aspect-ratio size floored by it.
            if (auto containerMaximumSize = blockAxisConstraint.containerMaximumSize())
                blockContentSize = std::min(blockContentSize, *containerMaximumSize);
            return std::max(blockAxisConstraint.availableSpace(), blockContentSize);
        }
        return usedAutoBlockContentSize(blockContentSize, blockAxisConstraint);
    }();

    // 3. Given the resulting grid container size, run the Grid Sizing Algorithm to size the grid.
    bool rowsHadPercentages = blockAxisDependsOnTracks
        && (hasPercentageTrackSize(specifiedRowTrackSizes) || hasPercentageTrackSize(gridStyle->gridAutoRows()));
    // Flexible rows can size differently against the grid container's now definite block size than
    // against indefinite free space, e.g. when their flex factors sum to less than 1.
    bool hasFlexibleRows = blockAxisDependsOnTracks && rowTrackSizingFunctionsList.containsIf([](auto& trackSizingFunctions) {
        return trackSizingFunctions.max.isFlex();
    });
    if (rowsHadPercentages || hasFlexibleRows || applyAspectRatioAutomaticMinimum) {
        auto resolvedRowTrackSizingFunctionsList = trackSizingFunctions(gridItemPlacementResult.rowsCount, leadingImplicitTracks.rowsCount, specifiedRowTrackSizes, gridStyle->gridAutoRows(), layoutState.collapsedRowTracksList, gridDefinition.zoom);
        auto& blockAxisConstraint = layoutConstraints.blockAxis;
        GridLayoutConstraints layoutConstraintsForGridSizing {
            layoutConstraints.inlineAxis,
            AxisConstraint::definite(usedBlockContentSize, blockAxisConstraint.containerMinimumSize(), blockAxisConstraint.containerMaximumSize())
        };
        GridLayoutState layoutStateForGridSizing { layoutConstraintsForGridSizing, usedJustifyContent, usedAlignContent, usedColumnGap, usedRowGap, layoutState.collapsedColumnTracksList, layoutState.collapsedRowTracksList, layoutState.baselineSharingGroups };
        usedTrackSizes = GridSizer { *this, layoutStateForGridSizing, gridItemMeasurements }.sizeGrid(placedGridItems, columnTrackSizingFunctionsList, resolvedRowTrackSizingFunctionsList);
        rowTrackSizingFunctionsList = WTF::move(resolvedRowTrackSizingFunctionsList);
    }

    ASSERT(layoutConstraints.inlineAxis.scenario() == AxisConstraint::FreeSpaceScenario::Definite);
    auto usedTrackPositions = alignedTrackPositions(WTF::move(usedTrackSizes), layoutState, layoutConstraints.inlineAxis.availableSpace(), usedBlockContentSize);

    // 4. Lay out the grid items into their respective containing blocks. Each grid area’s
    // width and height are considered definite for this purpose.
    auto gridAreaSizes = computeGridAreaSizes(placedGridItems, usedTrackPositions);
    auto [ usedInlineSizes, usedBlockSizes ] = GridItemSizer { *this, gridItemMeasurements }.sizeGridItems(placedGridItems, gridAreaSizes, columnTrackSizingFunctionsList, rowTrackSizingFunctionsList);
    auto [ inlineAxisPositions, blockAxisPositions, usedInlineMargins, usedBlockMargins ] = GridItemAligner { *this, layoutState }.alignGridItems(placedGridItems, usedInlineSizes, usedBlockSizes, gridAreaSizes, usedTrackPositions);
    auto gridItemRects = computeGridItemRects(placedGridItems, inlineAxisPositions, blockAxisPositions, usedInlineSizes, usedBlockSizes, usedInlineMargins, usedBlockMargins);

    // Grid layout positions each item within its containing block which is the grid area.
    // Here we translate it to the coordinate space of the grid.
    auto mapGridItemLocationsToGrid = [&] {
        for (auto& gridItemRect : gridItemRects) {
            auto& lineNumbersForGridArea = gridItemRect.lineNumbersForGridArea;
            auto columnPosition = usedTrackPositions.columns.gridLinePosition(lineNumbersForGridArea.columnStartLine);
            auto rowPosition = usedTrackPositions.rows.gridLinePosition(lineNumbersForGridArea.rowStartLine);

            gridItemRect.borderBoxRect.moveBy(LayoutPoint { columnPosition, rowPosition });
        }
    };
    mapGridItemLocationsToGrid();
    setGridItemGeometries(gridItemRects);

    auto baselines = computeGridContainerBaselines(placedGridItems, gridItemRects);

    auto autoRepeatColumnsCount = gridDefinition.explicitGridTrackSizes.columnAutoRepeatTracksIndexes.distance();
    auto autoRepeatRowsCount = gridDefinition.explicitGridTrackSizes.rowAutoRepeatTracksIndexes.distance();
    return { WTF::move(usedTrackPositions), WTF::move(gridItemRects), usedBlockContentSize,
        autoRepeatColumnsCount, autoRepeatRowsCount,
        leadingImplicitTracks.columnsCount, leadingImplicitTracks.rowsCount,
        layoutState.collapsedColumnTracksList, layoutState.collapsedRowTracksList, baselines };
}

PlacedGridItems GridFormattingContext::constructPlacedGridItems(const GridAreas& gridAreas) const
{
    PlacedGridItems placedGridItems(ReserveCapacityTag { }, gridAreas.size());
    CheckedRef formattingContextStyle = root().style();
    for (auto& [ unplacedGridItem, gridAreaLines ] : gridAreas) {
        CheckedRef gridItem = unplacedGridItem.m_layoutBox;
        CheckedRef gridContainerStyle = this->gridContainerStyle();
        placedGridItems.constructAndAppend(gridItem, gridAreaLines, gridContainerStyle);
    }
    return placedGridItems;
}

const BoxGeometry& GridFormattingContext::geometryForGridItem(const ElementBox& layoutBox) const
{
    ASSERT(layoutBox.isGridItem());
    return layoutState().geometryForBox(layoutBox);
}

BoxGeometry& GridFormattingContext::geometryForGridItem(const ElementBox& layoutBox)
{
    ASSERT(layoutBox.isGridItem());
    return m_globalLayoutState->ensureGeometryForBox(layoutBox);
}

void GridFormattingContext::setGridItemGeometries(const GridItemRects& gridItemRects)
{
    for (auto& gridItemRect : gridItemRects) {
        auto& boxGeometry = geometryForGridItem(protect(gridItemRect.layoutBox));
        auto& gridItemBorderBox = gridItemRect.borderBoxRect;

        auto& margins = gridItemRect.margins;
        boxGeometry.setHorizontalMargin({ margins.left(), margins.right() });
        boxGeometry.setVerticalMargin({ margins.top(), margins.bottom() });

        boxGeometry.setTopLeft(gridItemBorderBox.location());
        auto contentBoxInlineSize = gridItemBorderBox.width() - boxGeometry.horizontalBorderAndPadding();
        auto contentBoxBlockSize = gridItemBorderBox.height() - boxGeometry.verticalBorderAndPadding();

        boxGeometry.setContentBoxSize({ contentBoxInlineSize, contentBoxBlockSize });
    }
}

// https://drafts.csswg.org/css-grid-2/#grid-baselines
GridContainerBaselines GridFormattingContext::computeGridContainerBaselines(const PlacedGridItems& placedGridItems, const GridItemRects& gridItemRects) const
{
    ASSERT(gridItemRects.size() == placedGridItems.size());
    auto gridItems = gridItemRects.map([](auto& gridItemRect) {
        auto& borderBoxRect = gridItemRect.borderBoxRect;
        return GridContainerBaselineItem { gridItemRect.lineNumbersForGridArea, borderBoxRect.y(), borderBoxRect.height() };
    });

    return GridContainerBaselineResolver::resolve(gridItems.span(), [&](size_t gridItemIndex, Style::BaselineAlignmentPreferenceKind baselineAlignmentPreference) {
        auto& gridItem = placedGridItems[gridItemIndex];
        return GridLayoutUtils::blockAxisBaselineForGridItem(gridItem.layoutBox(), gridItem.writingMode(), writingMode(), baselineAlignmentPreference, integrationUtils());
    });
}

IntrinsicWidthSizingPath GridFormattingContext::classifyIntrinsicWidthSizingPath(const LogicalGridItems& logicalGridItems) const
{
    auto containerWritingMode = writingMode();

    auto anyGridItemInlineContributionMayRequireFullSizingAlgorithm = [&] {
        for (CheckedRef gridItem : logicalGridItems) {
            if (GridLayoutUtils::inlineContributionMayDependOnBlockAxisAvailableSpace(gridItem, containerWritingMode))
                return true;
        }
        return false;
    };

    return anyGridItemInlineContributionMayRequireFullSizingAlgorithm()
        ? IntrinsicWidthSizingPath::NeedsFullSizing
        : IntrinsicWidthSizingPath::ColumnsOnly;
}

// https://drafts.csswg.org/css-grid-1/#intrinsic-sizes
// The max-content size (min-content size) of a grid container is the sum of
// the grid container's track sizes (including gutters) in the appropriate axis,
// when the grid is sized under a max-content constraint (min-content constraint).
GridFormattingContext::IntrinsicWidths GridFormattingContext::computeIntrinsicWidths(const GridContainerAxisSizes& inlineAxisContainerSizes, const GridContainerAxisSizes& blockAxisContainerSizes)
{
    CheckedRef gridStyle = root().style();
    GridAutoFlowOptions autoFlowOptions {
        .strategy = gridStyle->gridAutoFlow().isDense() ? PackingStrategy::Dense : PackingStrategy::Sparse,
        .direction = gridStyle->gridAutoFlow().isRow() ? GridAutoFlowDirection::Row : GridAutoFlowDirection::Column
    };

    // https://drafts.csswg.org/css-grid-1/#track-sizes
    // For intrinsic sizing, percentages in track sizes must be treated as auto. The explicit grid is
    // shared by both intrinsic sizing scenarios and neither is definite, so resolving it against the
    // min-content constraint treats its percentages as auto for both.
    auto usedColumnGap = usedGapValue(gridStyle->columnGap(), gridStyle);
    auto usedRowGap = usedGapValue(gridStyle->rowGap(), gridStyle);
    GridDefinition gridDefinition {
        explicitGridTrackSizesForIntrinsicWidths(gridStyle, inlineAxisContainerSizes, blockAxisContainerSizes, usedColumnGap, usedRowGap),
        gridAutoTrackSizesWithPercentagesConvertedToAuto(gridStyle->gridAutoColumns()),
        gridAutoTrackSizesWithPercentagesConvertedToAuto(gridStyle->gridAutoRows()),
        autoFlowOptions,
        gridStyle->usedZoomForLength(),
    };

    auto usedJustifyContent = contentAlignmentWithLogicalPosition(root().usedStyle().justifyContent(), writingMode());
    auto usedAlignContent = root().usedStyle().alignContent();

    auto logicalGridItems = constructLogicalGridItems(root());
    auto leadingImplicitTracks = computeLeadingImplicitTracks(logicalGridItems, gridDefinition.explicitGridTrackSizes);

    // https://drafts.csswg.org/css-grid-1/#layout-algorithm
    // 1. Run the Grid Item Placement Algorithm to resolve the placement of all grid items in the grid.
    // The placement does not depend on the axis constraints, so it is shared by both intrinsic sizing scenarios.
    auto direction = autoFlowOptions.direction;
    auto gridAutoFlowRelativePlacementResult = GridItemPlacer { autoFlowOptions.strategy }.placeItems(
        gridAutoFlowRelativeItemPositions(logicalGridItems, direction),
        gridAutoFlowRelativeTrackCounts(leadingImplicitTracks.columnsCount, leadingImplicitTracks.rowsCount, direction),
        gridAutoFlowRelativeTrackCounts(gridDefinition.explicitGridTrackSizes.columnsCount(), gridDefinition.explicitGridTrackSizes.rowsCount(), direction));
    auto gridItemPlacementResult = gridItemPlacementResultFromGridAutoFlowRelative(WTF::move(gridAutoFlowRelativePlacementResult), direction);
    auto& gridAreas = gridItemPlacementResult.gridAreas;
    auto collapsedColumnTracks = gridStyle->gridTemplateColumns().autoRepeatType == AutoRepeatType::Fit ? collapsedColumnTracksList(gridDefinition.explicitGridTrackSizes, leadingImplicitTracks, gridAreas) : BitVector { };
    auto collapsedRowTracks = gridStyle->gridTemplateRows().autoRepeatType == AutoRepeatType::Fit ? collapsedRowTracksList(gridDefinition.explicitGridTrackSizes, leadingImplicitTracks, gridAreas) : BitVector { };

    auto placedGridItems = constructPlacedGridItems(gridAreas);
    auto columnTrackSizingFunctionsList = trackSizingFunctions(gridItemPlacementResult.columnsCount, leadingImplicitTracks.columnsCount, gridDefinition.explicitGridTrackSizes.columnTrackSizes, gridDefinition.gridAutoColumns, collapsedColumnTracks, gridDefinition.zoom);
    auto rowTrackSizingFunctionsList = trackSizingFunctions(gridItemPlacementResult.rowsCount, leadingImplicitTracks.rowsCount, gridDefinition.explicitGridTrackSizes.rowTrackSizes, gridDefinition.gridAutoRows, collapsedRowTracks, gridDefinition.zoom);
    auto baselineSharingGroups = BaselineAlignmentResolver::resolve(placedGridItems, columnTrackSizingFunctionsList, rowTrackSizingFunctionsList,
        { AxisConstraint::minContent(), AxisConstraint::minContent() });

    auto intrinsicWidthSizingPath = classifyIntrinsicWidthSizingPath(logicalGridItems);
    // The columns-only fast path sizes no rows, so it takes no block-axis measurements, but it does
    // cache the items' content logical widths while sizing the columns.
    GridItemMeasurements gridItemMeasurements(placedGridItems.size());
    auto columnSizesForConstraint = [&](AxisConstraint intrinsicConstraint) -> TrackSizes {
        GridLayoutConstraints layoutConstraints {
            .inlineAxis = intrinsicConstraint,
            .blockAxis = intrinsicConstraint
        };
        GridLayoutState layoutState { layoutConstraints, usedJustifyContent, usedAlignContent, usedColumnGap, usedRowGap, collapsedColumnTracks, collapsedRowTracks, baselineSharingGroups };

        // When no grid item's inline contribution depends on its own block size, the column sizes are
        // final after step 1 of the grid sizing algorithm, so run that step alone.
        if (intrinsicWidthSizingPath == IntrinsicWidthSizingPath::ColumnsOnly)
            return GridSizer { *this, layoutState, gridItemMeasurements }.sizeColumnsOnlyFastPath(placedGridItems, columnTrackSizingFunctionsList, rowTrackSizingFunctionsList);

        auto usedTrackSizes = GridSizer { *this, layoutState, gridItemMeasurements }.sizeGrid(placedGridItems, columnTrackSizingFunctionsList, rowTrackSizingFunctionsList);
        return WTF::move(usedTrackSizes.columnSizes);
    };

    TrackSizes minContentColumnSizes = columnSizesForConstraint(AxisConstraint::minContent());
    TrackSizes maxContentColumnSizes = columnSizesForConstraint(AxisConstraint::maxContent());

    // Sum track sizes and add gaps
    auto computeIntrinsicWidth = [&](const TrackSizes& trackSizes) -> LayoutUnit {
        auto sumOfTrackSizes = 0_lu;
        for (auto trackSize : trackSizes)
            sumOfTrackSizes += trackSize;
        return sumOfTrackSizes + GridLayoutUtils::totalGuttersSize(trackSizes.size(), collapsedColumnTracks, usedColumnGap);
    };

    return IntrinsicWidths {
        .minimum = computeIntrinsicWidth(minContentColumnSizes),
        .maximum = computeIntrinsicWidth(maxContentColumnSizes)
    };
}

} // namespace WebCore::Layout
