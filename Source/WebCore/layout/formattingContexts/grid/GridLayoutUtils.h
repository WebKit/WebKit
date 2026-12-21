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

#pragma once

#include "GridTypeAliases.h"
#include "LayoutUnit.h"
#include <optional>
#include <wtf/Vector.h>

namespace WebCore {

class WritingMode;

enum class BoxSizing : bool;
enum class LogicalBoxAxis : uint8_t;

namespace Style {
enum class BaselineAlignmentPreferenceKind : bool;
struct GridTrackSize;
struct PreferredSize;
}

namespace Layout {

class ElementBox;
class GridFormattingContext;
class IntegrationUtils;
class PlacedGridItem;
struct AxisConstraint;
struct BorderBoxSize;
struct GridItemSizingFunctions;
struct MarginBoxSize;

struct UsedMargins {
    LayoutUnit marginStart;
    LayoutUnit marginEnd;
};

namespace GridLayoutUtils {

NODELETE LayoutUnit totalGuttersSize(size_t tracksCount, const BitVector& collapsedTracksList, LayoutUnit gapsSize);

std::optional<LayoutUnit> gridAreaMaximumSize(size_t startLine, size_t endLine, const TrackSizingFunctionsList&, LayoutUnit gapSize, const AxisConstraint&);

// https://drafts.csswg.org/css-grid-1/#track-sizes
Style::GridTrackSize trackSizeWithPercentagesConvertedToAuto(const Style::GridTrackSize&);

// The grid area's inline size, which percentage margins in both axes resolve against, is absent while the columns are being sized.
// https://drafts.csswg.org/css-sizing-3/#min-percentage-contribution
// "For the min size properties, as well as for margins and paddings (and gutters), a cyclic percentage is resolved
// against zero for determining intrinsic size contributions."
UsedMargins usedMarginsForTrackSizing(const PlacedGridItem&, const ComputedSizes&, std::optional<LayoutUnit> gridAreaInlineSize);
UsedMargins usedMarginsForStretchFit(const PlacedGridItem&, const ComputedSizes&, std::optional<LayoutUnit> gridAreaInlineSize);

// https://drafts.csswg.org/css-grid-1/#layout-algorithm
// "Lay out the grid items into their respective containing blocks. Each grid area’s width and height are considered
// definite for this purpose."
UsedMargins usedMarginsForAlignment(const PlacedGridItem&, const ComputedSizes&, LayoutUnit borderBoxSize, LayoutUnit alignmentAxisGridAreaSize, LayoutUnit gridAreaInlineSize);

bool hasAutoMarginsForAxis(const ComputedSizes&);

// The border box size of a specified width, height, minimum or maximum size, honoring box-sizing.
BorderBoxSize borderBoxSizeForSpecifiedSize(BoxSizing, LayoutUnit specifiedSize, LayoutUnit borderAndPadding);

LayoutUnit inlinePreferredSize(const PlacedGridItem&, LayoutUnit borderAndPadding, LayoutUnit gridAreaInlineSize, const IntegrationUtils&, std::optional<GridItemContentLogicalWidths>&);
LayoutUnit blockPreferredSize(const PlacedGridItem&, LayoutUnit borderAndPadding, LayoutUnit gridAreaBlockSize, const GridFormattingContext&, LayoutUnit gridAreaInlineSize, std::optional<GridItemMeasurement>&);

// The grid item's minimum size in the axis, or std::nullopt for an automatic minimum size, which each phase resolves itself,
// and for a percentage without a percentage basis.
std::optional<BorderBoxSize> minimumSize(const PlacedGridItem&, LogicalBoxAxis, LayoutUnit borderAndPadding, std::optional<LayoutUnit> percentageBasis);
LayoutUnit inlineMinimumSize(const PlacedGridItem&, const TrackSizingFunctionsList&, LayoutUnit borderAndPadding, LayoutUnit gridAreaInlineSize, const IntegrationUtils&, LayoutUnit gridAreaBlockSize, std::optional<GridItemContentLogicalWidths>&);
LayoutUnit blockMinimumSize(const PlacedGridItem&, const TrackSizingFunctionsList&, LayoutUnit borderAndPadding, LayoutUnit gridAreaBlockSize, const GridFormattingContext&, LayoutUnit gridAreaInlineSize, std::optional<GridItemMeasurement>&);

// The automatic (auto) minimum size. The containing block size is absent while track sizing is in
// progress, in which case percentage-based specified size suggestions cannot resolve and there is
// no specified size suggestion; it is present once the available space is known. The grid area's
// maximum size is absent when the item does not span only fixed-maximum tracks, or when the caller
// does not clamp to it.
BorderBoxSize automaticMinimumInlineSize(const PlacedGridItem&, LayoutUnit borderAndPadding, const TrackSizingFunctionsList&, std::optional<LayoutUnit> gridAreaInlineSize, std::optional<LayoutUnit> gridAreaMaximumInlineSize, const IntegrationUtils&, std::optional<LayoutUnit> gridAreaBlockSize, std::optional<LayoutUnit> gridAreaMaximumBlockSize, std::optional<GridItemContentLogicalWidths>&);
BorderBoxSize automaticMinimumBlockSize(const PlacedGridItem&, LayoutUnit borderAndPadding, const TrackSizingFunctionsList&, std::optional<LayoutUnit> gridAreaBlockSize, std::optional<LayoutUnit> gridAreaMaximumBlockSize, const GridFormattingContext&, LayoutUnit gridAreaInlineSize, std::optional<LayoutUnit> gridAreaMaximumInlineSize, std::optional<GridItemMeasurement>&);
LayoutUnit inlineUsedSize(const PlacedGridItem&, const TrackSizingFunctionsList&, LayoutUnit borderAndPadding, LayoutUnit gridAreaInlineSize, const IntegrationUtils&, LayoutUnit gridAreaBlockSize, std::optional<GridItemContentLogicalWidths>&);
LayoutUnit blockUsedSize(const PlacedGridItem&, const TrackSizingFunctionsList&, LayoutUnit borderAndPadding, LayoutUnit gridAreaBlockSize, const GridFormattingContext&, LayoutUnit gridAreaInlineSize, std::optional<GridItemMeasurement>&);

// Whether the grid item is non-replaced, has a preferred aspect ratio, and has an automatic size in
// at least one axis assuming its grid area is definite, so that its sizes in the two axes depend on each other.
bool sizeDependsOnAspectRatio(const PlacedGridItem&);
// Used inline and block sizes of a grid item for which sizeDependsOnAspectRatio() is true.
std::pair<LayoutUnit, LayoutUnit> usedSizesForAspectRatioItem(const PlacedGridItem&, const TrackSizingFunctionsList& columnTrackSizingFunctions, const TrackSizingFunctionsList& rowTrackSizingFunctions,
    LayoutUnit inlineBorderAndPadding, LayoutUnit blockBorderAndPadding, LayoutUnit gridAreaInlineSize, LayoutUnit gridAreaBlockSize, const GridFormattingContext&, std::optional<GridItemMeasurement>&, std::optional<GridItemContentLogicalWidths>&);

NODELETE LayoutUnit gridAreaDimensionSize(size_t startLine, size_t endLine, const TrackSizes&, LayoutUnit gap);

MarginBoxSize inlineAxisMinContentContribution(const PlacedGridItem&, std::optional<LayoutUnit> definiteGridAreaBlockSize, const IntegrationUtils&);
MarginBoxSize inlineAxisMaxContentContribution(const PlacedGridItem&, std::optional<LayoutUnit> definiteGridAreaBlockSize, const IntegrationUtils&);

MarginBoxSize blockAxisMinContentContribution(const PlacedGridItem&, LayoutUnit gridAreaInlineSize, const GridFormattingContext&, std::optional<GridItemMeasurement>&);
MarginBoxSize blockAxisMaxContentContribution(const PlacedGridItem&, LayoutUnit gridAreaInlineSize, const GridFormattingContext&, std::optional<GridItemMeasurement>&);

NODELETE bool preferredSizeBehavesAsAuto(const Style::PreferredSize&);

template<typename SizeType>
bool sizeDependsOnContainingBlockSize(const SizeType& size)
{
    return size.isStretch() || size.isPercentOrCalculated();
}

std::optional<double> preferredAspectRatio(const ElementBox&);
bool hasFitContentBlockSize(const PlacedGridItem&);
bool inlineContributionMayDependOnBlockAxisAvailableSpace(const ElementBox&, WritingMode containerWritingMode);

std::optional<LayoutUnit> blockAxisBaselineForGridItem(const ElementBox& gridItemBox, const WritingMode& gridItemWritingMode, const WritingMode& gridWritingMode,
    Style::BaselineAlignmentPreferenceKind, const IntegrationUtils&);
std::optional<LayoutUnit> blockAxisBaselineForGridItem(const WritingMode& gridItemWritingMode, const WritingMode& gridWritingMode,
    Style::BaselineAlignmentPreferenceKind, const MeasuredGridItemBaselines&);

} // namespace GridLayoutUtils
} // namespace Layout
} // namespace WebCore
