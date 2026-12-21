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
#include "GridLayoutUtils.h"

#include "GridFormattingContext.h"
#include "GridSizeTypes.h"
#include "LayoutElementBox.h"
#include "LayoutIntegrationUtils.h"
#include "NotImplemented.h"
#include "PlacedGridItem.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "TrackSizingAlgorithm.h"
#include "TrackSizingFunctions.h"
#include "WritingMode.h"
#include <wtf/Range.h>

namespace WebCore::Layout::GridLayoutUtils {

// https://drafts.csswg.org/css-grid-1/#collapsed-gutter
// The gutters on either side of a collapsed track coincide, and a collapsed track at either end of
// the grid has no gutter on its outer side, so collapsing it leaves no gutter on either side. Only
// the gutters between non-collapsed tracks remain, which may be none if every track is collapsed.
LayoutUnit totalGuttersSize(size_t tracksCount, const BitVector& collapsedTracksList, LayoutUnit gapsSize)
{
    auto nonCollapsedTracksCount = tracksCount - collapsedTracksList.bitCount();
    return nonCollapsedTracksCount ? gapsSize * (nonCollapsedTracksCount - 1) : LayoutUnit { };
}

// https://drafts.csswg.org/css-grid-2/#min-size-auto
// The maximum size of the grid area an item is placed in, as represented by the sum of its grid
// tracks' max track sizing functions plus any intervening fixed gutters. Absent unless every one of
// those tracks has a fixed max track sizing function, since the automatic minimum size is only
// clamped to the grid area in that case.
std::optional<LayoutUnit> gridAreaMaximumSize(size_t startLine, size_t endLine, const TrackSizingFunctionsList& trackSizingFunctions, LayoutUnit gapSize,
    const AxisConstraint& axisConstraint)
{
    LayoutUnit maximumSize;
    for (auto trackIndex : std::views::iota(startLine, endLine)) {
        auto& trackSizingFunction = trackSizingFunctions[trackIndex];
        auto maximumBreadthFunction = trackSizingFunction.max.tryBreadth();
        if (!maximumBreadthFunction || !maximumBreadthFunction->isLength())
            return { };

        auto& maximumBreadth = maximumBreadthFunction->length();
        if (auto fixedMaximumBreadth = maximumBreadth.tryFixed()) {
            maximumSize += Style::evaluate<LayoutUnit>(*fixedMaximumBreadth, trackSizingFunction.zoom);
            continue;
        }

        if (!maximumBreadth.isPercentOrCalculated())
            return { };
        // When the constraint is indefinite, GridFormattingContext will transform any percent and
        // calc functions into auto.
        if (axisConstraint.scenario() != AxisConstraint::FreeSpaceScenario::Definite) {
            ASSERT_NOT_REACHED();
            return { };
        }
        maximumSize += Style::evaluate<LayoutUnit>(maximumBreadth, axisConstraint.availableSpace(), trackSizingFunction.zoom);
    }
    return maximumSize + totalGuttersSize(endLine - startLine, { }, gapSize);
}

Style::GridTrackSize trackSizeWithPercentagesConvertedToAuto(const Style::GridTrackSize& trackSize)
{
    return WTF::switchOn(trackSize,
        [&trackSize](const Style::GridTrackBreadth& breadth) {
            if (breadth.isPercentOrCalculated())
                return Style::GridTrackSize { CSS::Keyword::Auto { } };
            return trackSize;
        },
        [&trackSize](const Style::GridTrackSize::FitContent& fitContent) {
            // Without a limit, fit-content() is minmax(auto, max-content). Unlike an auto track,
            // it must not be stretched by Stretch auto Tracks.
            if (fitContent->value.isPercentOrCalculated())
                return Style::GridTrackSize { Style::GridTrackSize::MinMax { CSS::Keyword::Auto { }, CSS::Keyword::MaxContent { } } };
            return trackSize;
        },
        [&trackSize](const Style::GridTrackBreadth::Flex&) {
            return trackSize;
        },
        [](const Style::GridTrackSize::MinMax& minMax) {
            auto minTrackSizingFunction = !minMax->min.isPercentOrCalculated() ? minMax->min : Style::GridTrackBreadth { CSS::Keyword::Auto { } };
            auto maxTrackSizingFunction = !minMax->max.isPercentOrCalculated() ? minMax->max : Style::GridTrackBreadth { CSS::Keyword::Auto { } };
            return Style::GridTrackSize { Style::GridTrackSize::MinMax { minTrackSizingFunction, maxTrackSizingFunction } };
        });
}

// https://drafts.csswg.org/css-grid-1/#item-margins
static LayoutUnit usedMargin(const PlacedGridItem& gridItem, const Style::MarginEdge& marginEdge, std::optional<LayoutUnit> gridAreaInlineSize)
{
    auto percentageBasis = [&] {
        // https://drafts.csswg.org/css-sizing-3/#min-percentage-contribution
        // "For the min size properties, as well as for margins and paddings (and gutters), a cyclic percentage is resolved
        // against zero for determining intrinsic size contributions."
        if (!gridAreaInlineSize)
            return 0_lu;

        // https://drafts.csswg.org/css-grid-1/#item-margins
        // "Percentage margins and paddings on grid items, like those on block boxes, are resolved against the inline size of
        // their containing block, e.g. left/right/top/bottom percentages all resolve against their containing block’s width in
        // horizontal writing modes."
        return *gridAreaInlineSize;
    };

    return WTF::switchOn(marginEdge,
        [&](const Style::MarginEdge::Fixed& fixedMargin) {
            return LayoutUnit { fixedMargin.resolveZoom(gridItem.usedZoom()) };
        },
        [&](const Style::MarginEdge::Percentage& percentageMargin) {
            return Style::evaluate<LayoutUnit>(percentageMargin, percentageBasis());
        },
        [&](const Style::MarginEdge::Calc& calculatedMargin) {
            return Style::evaluate<LayoutUnit>(calculatedMargin, percentageBasis(), gridItem.usedZoom());
        },
        [](const CSS::Keyword::Auto&) -> LayoutUnit {
            // Each step that uses a margin resolves an auto margin itself, as that step defines it.
            ASSERT_NOT_REACHED();
            return { };
        });
}

// https://drafts.csswg.org/css-grid-1/#auto-margins
UsedMargins usedMarginsForTrackSizing(const PlacedGridItem& gridItem, const ComputedSizes& axisSizes, std::optional<LayoutUnit> gridAreaInlineSize)
{
    auto usedMarginForTrackSizing = [&](const Style::MarginEdge& marginEdge) {
        // "During calculations of grid track sizes, auto margins are treated as 0."
        if (marginEdge.isAuto())
            return 0_lu;

        return usedMargin(gridItem, marginEdge, gridAreaInlineSize);
    };

    return UsedMargins { usedMarginForTrackSizing(axisSizes.marginStart), usedMarginForTrackSizing(axisSizes.marginEnd) };
}

// https://drafts.csswg.org/css-sizing-3/#stretch-fit
UsedMargins usedMarginsForStretchFit(const PlacedGridItem& gridItem, const ComputedSizes& axisSizes, std::optional<LayoutUnit> gridAreaInlineSize)
{
    auto usedMarginForStretchFit = [&](const Style::MarginEdge& marginEdge) {
        // "The stretch fit into a given size is that size, minus the box’s computed margins (not
        // collapsed, treating auto as zero), border, and padding in the given dimension (such that the
        // outer size is a perfect fit), and flooring at zero (so that the inner size is not negative)."
        if (marginEdge.isAuto())
            return 0_lu;

        return usedMargin(gridItem, marginEdge, gridAreaInlineSize);
    };

    return UsedMargins { usedMarginForStretchFit(axisSizes.marginStart), usedMarginForStretchFit(axisSizes.marginEnd) };
}

// https://drafts.csswg.org/css-grid-1/#grid-area-concept
// "A grid item’s grid area forms the containing block into which it is laid out."
// https://www.w3.org/TR/CSS2/visudet.html#blockwidth
// "'margin-left' + 'border-left-width' + 'padding-left' + 'width' + 'padding-right' + 'border-right-width'
// + 'margin-right' = width of containing block"
static LayoutUnit freeSpaceForAutoMargins(const PlacedGridItem& gridItem, const ComputedSizes& axisSizes, LayoutUnit borderBoxSize, LayoutUnit alignmentAxisGridAreaSize, LayoutUnit gridAreaInlineSize)
{
    auto sumOfNonAutoMargins = [&] {
        auto sum = 0_lu;
        if (!axisSizes.marginStart.isAuto())
            sum += usedMargin(gridItem, axisSizes.marginStart, gridAreaInlineSize);
        if (!axisSizes.marginEnd.isAuto())
            sum += usedMargin(gridItem, axisSizes.marginEnd, gridAreaInlineSize);
        return sum;
    };
    return alignmentAxisGridAreaSize - borderBoxSize - sumOfNonAutoMargins();
}

// https://drafts.csswg.org/css-grid-1/#auto-margins
UsedMargins usedMarginsForAlignment(const PlacedGridItem& gridItem, const ComputedSizes& axisSizes, LayoutUnit borderBoxSize, LayoutUnit alignmentAxisGridAreaSize, LayoutUnit gridAreaInlineSize)
{
    auto marginStartIsAuto = axisSizes.marginStart.isAuto();
    auto marginEndIsAuto = axisSizes.marginEnd.isAuto();
    auto freeSpace = freeSpaceForAutoMargins(gridItem, axisSizes, borderBoxSize, alignmentAxisGridAreaSize, gridAreaInlineSize);

    auto usedMarginForAlignment = [&](const Style::MarginEdge& marginEdge) -> LayoutUnit {
        if (!marginEdge.isAuto())
            return usedMargin(gridItem, marginEdge, gridAreaInlineSize);

        // https://drafts.csswg.org/css-grid-1/#auto-margins
        // "Overflowing grid items resolve their auto margins to zero and overflow as specified by their box
        // alignment properties."
        if (freeSpace < 0)
            return 0_lu;

        // https://drafts.csswg.org/css-grid-1/#auto-margins
        // "As defined for the inline axis of block layout (see CSS2§10.3.3), auto margins in either axis..."
        // https://www.w3.org/TR/CSS2/visudet.html#blockwidth
        // "If both 'margin-left' and 'margin-right' are 'auto', their used values are equal."
        if (marginStartIsAuto && marginEndIsAuto)
            return freeSpace / 2;

        // "If there is exactly one value specified as 'auto', its used value follows from the equality."
        return freeSpace;
    };

    return UsedMargins { usedMarginForAlignment(axisSizes.marginStart), usedMarginForAlignment(axisSizes.marginEnd) };
}

bool hasAutoMarginsForAxis(const ComputedSizes& axisSizes)
{
    return axisSizes.marginStart.isAuto() || axisSizes.marginEnd.isAuto();
}

// https://drafts.csswg.org/css-sizing-4/#aspect-ratio
std::optional<double> preferredAspectRatio(const ElementBox& gridItem)
{
    ASSERT(gridItem.isGridItem());

    auto& computedAspectRatio = gridItem.style().aspectRatio();

    auto isDegenerateRatio = [&] {
        auto ratio = computedAspectRatio.tryRatio();
        return !ratio || !ratio->numerator.value || !ratio->denominator.value;
    };

    // "If the <ratio> is degenerate, the property instead behaves as auto."
    //
    // auto: "Replaced elements with a natural aspect ratio use that aspect ratio;
    // otherwise the box has no preferred aspect ratio."
    // FIXME: Use the natural aspect ratio of replaced grid items once they are supported (GridAvoidanceReason::GridItemIsReplacedElement).
    if (computedAspectRatio.isAuto() || isDegenerateRatio())
        return { };

    // <ratio>: "The box's preferred aspect ratio is the specified ratio of width / height."
    if (computedAspectRatio.isRatio()) {
        auto ratio = *computedAspectRatio.tryRatio();
        return ratio.numerator.value / ratio.denominator.value;
    }

    // auto && <ratio>: "The preferred aspect ratio is the specified ratio of width / height
    // unless it is a replaced element with a natural aspect ratio, in which case that aspect
    // ratio is used instead."
    if (computedAspectRatio.isAutoAndRatio()) {
        auto ratio = *computedAspectRatio.tryRatio();
        return ratio.numerator.value / ratio.denominator.value;
    }

    ASSERT_NOT_REACHED();
    return { };
}

// https://drafts.csswg.org/css-sizing-4/#aspect-ratio
NODELETE static BorderBoxSize blockSizeFromAspectRatio(const PlacedGridItem& gridItem, double aspectRatio, LayoutUnit borderBoxInlineSize, LayoutUnit inlineBorderAndPadding, LayoutUnit blockBorderAndPadding)
{
    if (gridItem.layoutBox().style().boxSizingForAspectRatio() == BoxSizing::BorderBox)
        return BorderBoxSize { ContentBoxSize { std::max(0_lu, LayoutUnit { borderBoxInlineSize / aspectRatio } - blockBorderAndPadding) }, blockBorderAndPadding };
    return BorderBoxSize { ContentBoxSize { LayoutUnit { std::max(0_lu, borderBoxInlineSize - inlineBorderAndPadding) / aspectRatio } }, blockBorderAndPadding };
}

NODELETE static BorderBoxSize inlineSizeFromAspectRatio(const PlacedGridItem& gridItem, double aspectRatio, LayoutUnit borderBoxBlockSize, LayoutUnit inlineBorderAndPadding, LayoutUnit blockBorderAndPadding)
{
    if (gridItem.layoutBox().style().boxSizingForAspectRatio() == BoxSizing::BorderBox)
        return BorderBoxSize { ContentBoxSize { std::max(0_lu, LayoutUnit { borderBoxBlockSize * aspectRatio } - inlineBorderAndPadding) }, inlineBorderAndPadding };
    return BorderBoxSize { ContentBoxSize { LayoutUnit { std::max(0_lu, borderBoxBlockSize - blockBorderAndPadding) * aspectRatio } }, inlineBorderAndPadding };
}

// https://drafts.csswg.org/css-grid-1/#grid-item-sizing
// A grid item with an automatic preferred size fills its grid area (i.e. is sized as for
// align-self: stretch) in two cases:
//
// normal:
// If the grid item has no preferred aspect ratio, and no natural size in the relevant axis
// (if it is a replaced element), the grid item is sized as for align-self: stretch.
//
// stretch:
// Always uses the stretch-fit size. Unlike the normal case this applies even to replaced
// items or items with a preferred aspect ratio (which can distort the ratio).
//
// In both cases the stretch keyword only takes effect when the box's size in the axis is auto
// and neither of its margins in the axis are auto.
// https://drafts.csswg.org/css-align-3/#valdef-justify-self-stretch
static bool isStretchedForAutomaticSize(const PlacedGridItem& placedGridItem, const ComputedSizes& axisSizes, const StyleSelfAlignmentData& axisAlignment)
{
    ASSERT(axisSizes.preferredSize.isAuto());

    if (axisSizes.marginStart.isAuto() || axisSizes.marginEnd.isAuto())
        return false;

    auto alignmentPosition = axisAlignment.position();
    if (alignmentPosition == ItemPosition::Normal)
        return !preferredAspectRatio(placedGridItem.layoutBox()) && !placedGridItem.isReplacedElement();

    return alignmentPosition == ItemPosition::Stretch;
}

// https://drafts.csswg.org/css-grid-1/#grid-item-sizing
bool hasFitContentBlockSize(const PlacedGridItem& placedGridItem)
{
    auto& blockAxisSizes = placedGridItem.blockAxisSizes();
    if (!blockAxisSizes.preferredSize.isAuto())
        return false;

    if (isStretchedForAutomaticSize(placedGridItem, blockAxisSizes, placedGridItem.blockAxisAlignment()))
        return false;

    return !placedGridItem.isReplacedElement() && !preferredAspectRatio(placedGridItem.layoutBox());
}

// Whether the grid item's size in the axis is automatic for the purposes of its preferred aspect ratio,
// assuming its grid area is definite. A stretched size fills the grid area, so it is not automatic.
static bool hasAutomaticSizeAssumingDefiniteGridArea(const PlacedGridItem& gridItem, LogicalBoxAxis axis)
{
    auto& axisSizes = axis == LogicalBoxAxis::Inline ? gridItem.inlineAxisSizes() : gridItem.blockAxisSizes();
    auto& axisAlignment = axis == LogicalBoxAxis::Inline ? gridItem.inlineAxisAlignment() : gridItem.blockAxisAlignment();
    return axisSizes.preferredSize.isAuto() && !isStretchedForAutomaticSize(gridItem, axisSizes, axisAlignment);
}

bool sizeDependsOnAspectRatio(const PlacedGridItem& gridItem)
{
    if (gridItem.isReplacedElement() || !preferredAspectRatio(gridItem.layoutBox()))
        return false;

    // A preferred aspect ratio only ever has an effect if at least one of the box's sizes is automatic.
    // When neither is, any transferred minimum or maximum is capped or floored by the definite
    // preferred size in its destination axis, so it cannot change the used size either.
    return hasAutomaticSizeAssumingDefiniteGridArea(gridItem, LogicalBoxAxis::Inline) || hasAutomaticSizeAssumingDefiniteGridArea(gridItem, LogicalBoxAxis::Block);
}

struct GridAreaSize {
    std::optional<LayoutUnit> inlineSize;
    std::optional<LayoutUnit> blockSize;
};

// Whether the grid item's size in the axis is automatic for the purposes of its preferred aspect ratio.
static bool hasAutomaticSizeInGridArea(const PlacedGridItem& gridItem, LogicalBoxAxis logicalBoxAxis, const GridAreaSize& gridAreaSize)
{
    auto& axisSizes = logicalBoxAxis == LogicalBoxAxis::Inline ? gridItem.inlineAxisSizes() : gridItem.blockAxisSizes();

    // https://drafts.csswg.org/css-grid-1/#layout-algorithm
    // "Since formulas calculated using only definite sizes, such as the stretch fit formula, are also definite, the size of
    // a grid item which is stretched is also considered definite."
    // https://drafts.csswg.org/css-sizing-3/#stretch-fit-size
    // "Undefined if the available space is indefinite."
    auto hasDefiniteStretchedSize = [&] {
        auto& axisAlignment = logicalBoxAxis == LogicalBoxAxis::Inline ? gridItem.inlineAxisAlignment() : gridItem.blockAxisAlignment();
        auto& gridAreaSizeInAxis = logicalBoxAxis == LogicalBoxAxis::Inline ? gridAreaSize.inlineSize : gridAreaSize.blockSize;
        return isStretchedForAutomaticSize(gridItem, axisSizes, axisAlignment) && gridAreaSizeInAxis.has_value();
    };
    return axisSizes.preferredSize.isAuto() && !hasDefiniteStretchedSize();
}

// https://drafts.csswg.org/css-sizing-4/#aspect-ratio-automatic
// "When a box has a preferred aspect ratio, its automatic sizes are calculated the same as for a replaced element with a
// natural aspect ratio and no natural size in that axis, see e.g. CSS2 § 10 and CSS Flexible Box Model Level 1 § 9.2."
static LogicalBoxAxis ratioDeterminingAxis(const PlacedGridItem& gridItem, const GridAreaSize& gridAreaSize)
{
    // When both axes are automatic, the inline size is resolved first and the block size is transferred from it.
    return hasAutomaticSizeInGridArea(gridItem, LogicalBoxAxis::Block, gridAreaSize) ? LogicalBoxAxis::Inline : LogicalBoxAxis::Block;
}

// https://drafts.csswg.org/css-sizing-4/#aspect-ratio-automatic
// "The axis in which the preferred size calculation depends on this aspect ratio is called the ratio-dependent axis,
// and the resulting size is definite if its input sizes are also definite."
static bool isRatioDependentAxis(const PlacedGridItem& gridItem, LogicalBoxAxis axis, const GridAreaSize& gridAreaSize)
{
    if (!preferredAspectRatio(gridItem.layoutBox()))
        return false;

    // "A preferred aspect ratio only ever has an effect if at least one of the box’s sizes is automatic."
    auto hasAutomaticSize = [&] {
        return hasAutomaticSizeInGridArea(gridItem, LogicalBoxAxis::Inline, gridAreaSize) || hasAutomaticSizeInGridArea(gridItem, LogicalBoxAxis::Block, gridAreaSize);
    };
    if (!hasAutomaticSize())
        return false;

    // "The opposite axis (on which the ratio-dependent axis size depends) is the ratio-determining axis."
    return ratioDeterminingAxis(gridItem, gridAreaSize) != axis;
}

bool inlineContributionMayDependOnBlockAxisAvailableSpace(const ElementBox& gridItem, WritingMode containerWritingMode)
{
    CheckedRef itemStyle = gridItem.style();

    // The inline contribution of an orthogonal grid item is the grid item's block contribution.
    if (itemStyle->writingMode().isOrthogonal(containerWritingMode))
        return true;

    // Grid items with an aspect ratio may transfer their block size into their inline size.
    // FIXME: This is only the case when inline size is indefinite, so we can tighten this constraint.
    if (preferredAspectRatio(gridItem))
        return true;

    // A wrapped column flex container (flex-flow: column wrap) lays out its flex lines along the cross (inline) axis,
    // so the number of lines - and thus its inline contribution - grows as the available block size shrinks.
    if (itemStyle->display().isFlexibleBox() && itemStyle->isColumnFlexDirection() && itemStyle->flexWrap().isMultiline())
        return true;

    // A multi-column container fills its columns based on the available block size, so its column count - and thus
    // its inline contribution - depends on the block size.
    if (itemStyle->specifiesColumns())
        return true;

    // The block size of an item may depend on the block size of its containing block.
    if (sizeDependsOnContainingBlockSize(itemStyle->logicalHeight())
        || sizeDependsOnContainingBlockSize(itemStyle->logicalMinHeight())
        || sizeDependsOnContainingBlockSize(itemStyle->logicalMaxHeight()))
        return true;

    return false;
}

std::optional<LayoutUnit> blockAxisBaselineForGridItem(const ElementBox& gridItemBox, const WritingMode& gridItemWritingMode, const WritingMode& gridWritingMode,
    Style::BaselineAlignmentPreferenceKind baselineAlignmentPreference, const IntegrationUtils& integrationUtils)
{
    // An item orthogonal to the grid has no baseline set in the grid's block axis.
    // https://drafts.csswg.org/css-align-3/#baseline-export
    if (gridItemWritingMode.isOrthogonal(gridWritingMode))
        return { };

    if (baselineAlignmentPreference == Style::BaselineAlignmentPreferenceKind::First)
        return integrationUtils.firstLineBaselineForGridItem(gridItemBox);
    return integrationUtils.lastLineBaselineForGridItem(gridItemBox);
}

std::optional<LayoutUnit> blockAxisBaselineForGridItem(const WritingMode& gridItemWritingMode, const WritingMode& gridWritingMode,
    Style::BaselineAlignmentPreferenceKind baselineAlignmentPreference, const MeasuredGridItemBaselines& baselines)
{
    // An item orthogonal to the grid has no baseline set in the grid's block axis.
    // https://drafts.csswg.org/css-align-3/#baseline-export
    if (gridItemWritingMode.isOrthogonal(gridWritingMode))
        return { };

    if (baselineAlignmentPreference == Style::BaselineAlignmentPreferenceKind::First)
        return baselines.firstBaseline;
    return baselines.lastBaseline;
}

NODELETE static bool spansAutoMinTrackSizingFunction(WTF::Range<size_t> spannedTrackIndexes, const TrackSizingFunctionsList& trackSizingFunctions)
{
    for (auto trackIndex : std::views::iota(spannedTrackIndexes.begin(), spannedTrackIndexes.end())) {
        if (trackSizingFunctions[trackIndex].min.isAuto())
            return true;
    }
    return false;
}

NODELETE static bool spansFlexMaxTrackSizingFunction(WTF::Range<size_t> spannedTrackIndexes, const TrackSizingFunctionsList& trackSizingFunctions)
{
    for (auto trackIndex : std::views::iota(spannedTrackIndexes.begin(), spannedTrackIndexes.end())) {
        if (trackSizingFunctions[trackIndex].max.isFlex())
            return true;
    }
    return false;
}

// https://drafts.csswg.org/css-sizing-3/#box-sizing
// "The box-sizing property defines whether fixed sizes (such as <length>s and <percentage>s) are
// assigned to the content box or to the border box."
BorderBoxSize borderBoxSizeForSpecifiedSize(BoxSizing boxSizing, LayoutUnit specifiedSize, LayoutUnit borderAndPadding)
{
    if (boxSizing == BoxSizing::BorderBox) {
        // "The content width and height are calculated by subtracting the border and padding widths
        // of the respective sides from the specified <length-percentage>. As the content width and
        // height cannot be negative, this computation is floored at zero."
        return BorderBoxSize { ContentBoxSize { std::max(0_lu, specifiedSize - borderAndPadding) }, borderAndPadding };
    }
    return BorderBoxSize { ContentBoxSize { specifiedSize }, borderAndPadding };
}

// https://www.w3.org/TR/css-sizing-3/#stretch-fit-size
// The size a box would take if its outer size filled the available space in the given axis:
// the available space (the grid area size) less the box's margins, border, and padding.
NODELETE static BorderBoxSize stretchFitSize(LayoutUnit borderAndPadding, LayoutUnit availableSize, const UsedMargins& usedMarginsForStretchFit)
{
    // A content box cannot be negative, so an item whose margins, border, and padding already fill
    // the available space stretches to a zero content box and overflows its grid area.
    return BorderBoxSize { ContentBoxSize { std::max(0_lu, availableSize - usedMarginsForStretchFit.marginStart - usedMarginsForStretchFit.marginEnd - borderAndPadding) }, borderAndPadding };
}

// https://www.w3.org/TR/css-grid-2/#specified-size-suggestion
// If the item's preferred size in the relevant axis is definite, then the specified size suggestion is that size. It is otherwise undefined.
static std::optional<BorderBoxSize> inlineSpecifiedSizeSuggestion(const PlacedGridItem& gridItem, LayoutUnit borderAndPadding, std::optional<LayoutUnit> containingBlockSize)
{
    auto& preferredSize = gridItem.inlineAxisSizes().preferredSize;
    if (auto fixedSize = preferredSize.tryFixed())
        return borderBoxSizeForSpecifiedSize(gridItem.boxSizing(), Style::evaluate<LayoutUnit>(*fixedSize, gridItem.usedZoom()), borderAndPadding);
    // A percentage or calc() preferred size depends on the containing block size. When it is not
    // known (e.g. during track sizing, before the available space is resolved) the size is not
    // definite and there is no specified size suggestion.
    if (preferredSize.isPercent() || preferredSize.isCalculated()) {
        if (!containingBlockSize)
            return { };
        return borderBoxSizeForSpecifiedSize(gridItem.boxSizing(), Style::evaluate<LayoutUnit>(preferredSize, *containingBlockSize, gridItem.usedZoom()), borderAndPadding);
    }
    if (preferredSize.isAuto())
        return { };

    // https://drafts.csswg.org/css-sizing-3/#definite
    // The intrinsic sizing keywords (min-content, max-content, fit-content, and the non-standard
    // intrinsic/min-intrinsic) size the box from its contents, so the preferred size is not
    // definite and there is no specified size suggestion.
    if (preferredSize.isIntrinsic() || preferredSize.isIntrinsicKeyword() || preferredSize.isMinIntrinsic())
        return { };

    // stretch/-webkit-fill-available resolve to the stretch-fit size, which is only definite when
    // the grid area size is known.
    if (preferredSize.isStretch()) {
        if (!containingBlockSize)
            return { };
        auto usedMarginsForStretchFit = GridLayoutUtils::usedMarginsForStretchFit(gridItem, gridItem.inlineAxisSizes(), *containingBlockSize);
        return stretchFitSize(borderAndPadding, *containingBlockSize, usedMarginsForStretchFit);
    }

    ASSERT_NOT_REACHED();
    return { };
}

// A maximum size is definite when it is fixed, or when it is a percentage or calc() and the grid area size is known.
static std::optional<BorderBoxSize> definiteMaximumSize(const PlacedGridItem& gridItem, const Style::MaximumSize& maximumSize, LayoutUnit borderAndPadding, std::optional<LayoutUnit> gridAreaSize)
{
    if (auto fixedMaximumSize = maximumSize.tryFixed())
        return borderBoxSizeForSpecifiedSize(gridItem.boxSizing(), Style::evaluate<LayoutUnit>(*fixedMaximumSize, gridItem.usedZoom()), borderAndPadding);
    if (maximumSize.isPercentOrCalculated() && gridAreaSize)
        return borderBoxSizeForSpecifiedSize(gridItem.boxSizing(), Style::evaluate<LayoutUnit>(maximumSize, *gridAreaSize, gridItem.usedZoom()), borderAndPadding);
    return { };
}

// https://drafts.csswg.org/css-sizing-3/#min-size-properties
std::optional<BorderBoxSize> minimumSize(const PlacedGridItem& gridItem, LogicalBoxAxis axis, LayoutUnit borderAndPadding, std::optional<LayoutUnit> percentageBasis)
{
    auto& minimumSize = axis == LogicalBoxAxis::Inline ? gridItem.inlineAxisSizes().minimumSize : gridItem.blockAxisSizes().minimumSize;
    // https://drafts.csswg.org/css-sizing-3/#definite
    // "A size that can be determined without performing layout; that is, a <length>, a measure of text (without consideration
    // of line-wrapping), a size of the initial containing block, or a <percentage> or other formula (such the “stretch-fit”
    // sizing of non-replaced blocks [CSS2]) that is resolved solely against definite sizes."
    if (minimumSize.isPercentOrCalculated() && !percentageBasis)
        return { };

    return WTF::switchOn(minimumSize,
        [&](const Style::MinimumSize::Fixed& fixed) -> std::optional<BorderBoxSize> {
            return borderBoxSizeForSpecifiedSize(gridItem.boxSizing(), Style::evaluate<LayoutUnit>(fixed, gridItem.usedZoom()), borderAndPadding);
        },
        [&](const Style::MinimumSize::Percentage& percentage) -> std::optional<BorderBoxSize> {
            return borderBoxSizeForSpecifiedSize(gridItem.boxSizing(), Style::evaluate<LayoutUnit>(percentage, *percentageBasis), borderAndPadding);
        },
        [&](const Style::MinimumSize::Calc& calculated) -> std::optional<BorderBoxSize> {
            return borderBoxSizeForSpecifiedSize(gridItem.boxSizing(), Style::evaluate<LayoutUnit>(calculated, *percentageBasis, gridItem.usedZoom()), borderAndPadding);
        },
        [](const CSS::Keyword::Auto&) -> std::optional<BorderBoxSize> {
            // Track sizing and grid item sizing each resolve an automatic minimum size as that phase defines it.
            return { };
        },
        [](const auto&) -> std::optional<BorderBoxSize> {
            // FIXME: Sizing keyword and stretch() minimum sizes are not supported yet (GridAvoidanceReason::GridItemHasUnsupportedMinWidth,
            // GridAvoidanceReason::GridItemHasUnsupportedMinHeight).
            ASSERT_NOT_IMPLEMENTED_YET();
            return BorderBoxSize::zeroSized();
        });
}

// https://drafts.csswg.org/css-sizing-3/#max-size-properties
NODELETE static BorderBoxSize maximumSize(const PlacedGridItem& gridItem, LogicalBoxAxis axis, LayoutUnit borderAndPadding)
{
    auto& maximumSize = axis == LogicalBoxAxis::Inline ? gridItem.inlineAxisSizes().maximumSize : gridItem.blockAxisSizes().maximumSize;
    if (maximumSize.isNone())
        return BorderBoxSize::maxSized();
    if (auto fixedMaximumSize = maximumSize.tryFixed())
        return borderBoxSizeForSpecifiedSize(gridItem.boxSizing(), LayoutUnit { fixedMaximumSize->resolveZoom(gridItem.usedZoom()) }, borderAndPadding);
    // FIXME: Resolve percentage and calculated maximum sizes against the grid area.
    ASSERT_NOT_IMPLEMENTED_YET();
    return BorderBoxSize::maxSized();
}

// https://drafts.csswg.org/css-sizing-3/#min-content
static BorderBoxSize minContentSize(const PlacedGridItem& gridItem, LogicalBoxAxis axis, std::optional<LayoutUnit> gridAreaInlineSize, const IntegrationUtils& integrationUtils, std::optional<GridItemContentLogicalWidths>& contentLogicalWidthsCache)
{
    ASSERT_UNUSED(axis, axis == LogicalBoxAxis::Inline);
    return BorderBoxSize::fromIntegrationFunction(integrationUtils.minContentBorderBoxWidthForGridItem(gridItem.layoutBox(), gridAreaInlineSize, { }, contentLogicalWidthsCache));
}

// https://drafts.csswg.org/css-sizing-3/#min-content
static BorderBoxSize blockMinContentSize(const PlacedGridItem& gridItem, LayoutUnit gridAreaInlineSize, const IntegrationUtils& integrationUtils, std::optional<GridItemMeasurement>& measurement)
{
    // https://drafts.csswg.org/css-sizing-3/#valdef-width-min-content
    // "Use the min-content size in the relevant axis; for a box’s block size, unless otherwise specified, this is
    // equivalent to its automatic size."
    return BorderBoxSize::fromIntegrationFunction(integrationUtils.minContentHeightForGridItem(gridItem.layoutBox(), gridAreaInlineSize, measurement));
}

// https://drafts.csswg.org/css-sizing-3/#max-content
static BorderBoxSize maxContentSize(const PlacedGridItem& gridItem, LogicalBoxAxis axis, std::optional<LayoutUnit> gridAreaInlineSize, const IntegrationUtils& integrationUtils, std::optional<GridItemContentLogicalWidths>& contentLogicalWidthsCache)
{
    ASSERT_UNUSED(axis, axis == LogicalBoxAxis::Inline);
    return BorderBoxSize::fromIntegrationFunction(integrationUtils.maxContentBorderBoxWidthForGridItem(gridItem.layoutBox(), gridAreaInlineSize, contentLogicalWidthsCache));
}

// https://drafts.csswg.org/css-sizing-3/#max-content
static BorderBoxSize blockMaxContentSize(const PlacedGridItem& gridItem, LayoutUnit gridAreaInlineSize, const IntegrationUtils& integrationUtils, std::optional<GridItemMeasurement>& measurement)
{
    // https://drafts.csswg.org/css-sizing-3/#valdef-width-max-content
    // "Use the max-content size in the relevant axis; for a box’s block size, unless otherwise specified, this is
    // equivalent to its automatic size."
    return BorderBoxSize::fromIntegrationFunction(integrationUtils.maxContentHeightForGridItem(gridItem.layoutBox(), gridAreaInlineSize, measurement));
}

static bool hasInlineSizeTransferredFromStretchedBlockSize(const PlacedGridItem& gridItem)
{
    if (!sizeDependsOnAspectRatio(gridItem))
        return false;
    auto& blockAxisSizes = gridItem.blockAxisSizes();
    return blockAxisSizes.preferredSize.isAuto() && isStretchedForAutomaticSize(gridItem, blockAxisSizes, gridItem.blockAxisAlignment());
}

static LayoutUnit stretchedBlockSizeForAspectRatioTransfer(const PlacedGridItem& gridItem, LayoutUnit gridAreaBlockSize, const IntegrationUtils& integrationUtils)
{
    ASSERT(hasInlineSizeTransferredFromStretchedBlockSize(gridItem));

    auto blockBorderAndPadding = integrationUtils.borderAndPaddingForGridItem(gridItem.layoutBox(), { }).second;
    return stretchFitSize(blockBorderAndPadding, gridAreaBlockSize, usedMarginsForStretchFit(gridItem, gridItem.blockAxisSizes(), { })).value;
}

// https://drafts.csswg.org/css-grid-1/#min-size-auto
// The content size suggestion is the min-content size in the relevant axis, clamped, if it has a preferred aspect ratio,
// by any definite opposite-axis minimum and maximum sizes converted through the aspect ratio.
static BorderBoxSize inlineContentSizeSuggestion(const PlacedGridItem& gridItem, LayoutUnit borderAndPadding, std::optional<LayoutUnit> gridAreaInlineSize, std::optional<LayoutUnit> gridAreaBlockSize, const IntegrationUtils& integrationUtils, std::optional<GridItemContentLogicalWidths>& contentLogicalWidthsCache)
{
    auto& layoutBox = gridItem.layoutBox();
    // https://drafts.csswg.org/css-grid-1/#algo-grid-sizing
    // "To find the block-axis available space for any items whose inline-axis size contributions require it, use the
    // grid row sizes calculated in the previous step."
    auto minContentSize = [&] {
        if (gridAreaBlockSize && hasInlineSizeTransferredFromStretchedBlockSize(gridItem)) {
            auto stretchedBlockSize = stretchedBlockSizeForAspectRatioTransfer(gridItem, *gridAreaBlockSize, integrationUtils);
            return BorderBoxSize::fromIntegrationFunction(integrationUtils.minContentBorderBoxWidthForGridItem(layoutBox, gridAreaInlineSize, stretchedBlockSize, contentLogicalWidthsCache));
        }
        return GridLayoutUtils::minContentSize(gridItem, LogicalBoxAxis::Inline, gridAreaInlineSize, integrationUtils, contentLogicalWidthsCache);
    };
    auto contentSizeSuggestion = minContentSize();

    auto aspectRatio = preferredAspectRatio(layoutBox);
    if (!aspectRatio)
        return contentSizeSuggestion;

    auto blockBorderAndPadding = integrationUtils.borderAndPaddingForGridItem(layoutBox, gridAreaInlineSize).second;
    auto& blockAxisSizes = gridItem.blockAxisSizes();
    if (auto blockMaximumSize = definiteMaximumSize(gridItem, blockAxisSizes.maximumSize, blockBorderAndPadding, gridAreaBlockSize))
        contentSizeSuggestion = std::min(contentSizeSuggestion, inlineSizeFromAspectRatio(gridItem, *aspectRatio, blockMaximumSize->value, borderAndPadding, blockBorderAndPadding));
    if (auto blockMinimumSize = minimumSize(gridItem, LogicalBoxAxis::Block, blockBorderAndPadding, gridAreaBlockSize))
        contentSizeSuggestion = std::max(contentSizeSuggestion, inlineSizeFromAspectRatio(gridItem, *aspectRatio, blockMinimumSize->value, borderAndPadding, blockBorderAndPadding));
    return contentSizeSuggestion;
}

// https://www.w3.org/TR/css-grid-2/#specified-size-suggestion
// If the item's preferred size in the relevant axis is definite, then the specified size suggestion is that size. It is otherwise undefined.
static std::optional<BorderBoxSize> blockSpecifiedSizeSuggestion(const PlacedGridItem& gridItem, LayoutUnit borderAndPadding, std::optional<LayoutUnit> containingBlockSize, std::optional<LayoutUnit> gridAreaInlineSize)
{
    auto& preferredSize = gridItem.blockAxisSizes().preferredSize;
    if (auto fixedSize = preferredSize.tryFixed())
        return borderBoxSizeForSpecifiedSize(gridItem.boxSizing(), Style::evaluate<LayoutUnit>(*fixedSize, gridItem.usedZoom()), borderAndPadding);
    // A percentage or calc() preferred size depends on the containing block size. When it is not
    // known (e.g. during track sizing, before the available space is resolved) the size is not
    // definite and there is no specified size suggestion.
    if (preferredSize.isPercent() || preferredSize.isCalculated()) {
        if (!containingBlockSize)
            return { };
        return borderBoxSizeForSpecifiedSize(gridItem.boxSizing(), Style::evaluate<LayoutUnit>(preferredSize, *containingBlockSize, gridItem.usedZoom()), borderAndPadding);
    }
    if (preferredSize.isAuto())
        return { };

    // https://drafts.csswg.org/css-sizing-3/#definite
    // The intrinsic sizing keywords (min-content, max-content, fit-content, and the non-standard
    // intrinsic/min-intrinsic) size the box from its contents, so the preferred size is not
    // definite and there is no specified size suggestion.
    if (preferredSize.isIntrinsic() || preferredSize.isIntrinsicKeyword() || preferredSize.isMinIntrinsic())
        return { };

    // stretch/-webkit-fill-available resolve to the stretch-fit size, which is only definite when
    // the grid area size is known.
    if (preferredSize.isStretch()) {
        if (!containingBlockSize)
            return { };
        auto usedMarginsForStretchFit = GridLayoutUtils::usedMarginsForStretchFit(gridItem, gridItem.blockAxisSizes(), gridAreaInlineSize);
        return stretchFitSize(borderAndPadding, *containingBlockSize, usedMarginsForStretchFit);
    }

    ASSERT_NOT_REACHED();
    return { };
}

// https://drafts.csswg.org/css-grid-1/#transferred-size-suggestion
static std::optional<BorderBoxSize> inlineTransferredSizeSuggestion(const PlacedGridItem& gridItem, LayoutUnit borderAndPadding, std::optional<LayoutUnit> gridAreaInlineSize, std::optional<LayoutUnit> gridAreaBlockSize,
    std::optional<LayoutUnit> gridAreaMaximumBlockSize, const IntegrationUtils& integrationUtils)
{
    // If the item has a preferred aspect ratio
    auto& layoutBox = gridItem.layoutBox();
    auto aspectRatio = preferredAspectRatio(layoutBox);
    if (!aspectRatio)
        return { };

    // and its preferred size in the opposite axis is definite
    auto blockBorderAndPadding = integrationUtils.borderAndPaddingForGridItem(layoutBox, gridAreaInlineSize).second;
    auto definiteBlockSize = blockSpecifiedSizeSuggestion(gridItem, blockBorderAndPadding, gridAreaBlockSize, gridAreaInlineSize);
    if (!definiteBlockSize)
        return { };

    // then the transferred size suggestion is that size (clamped by the opposite-axis minimum and maximum sizes if they are definite)
    auto transferredBlockSize = *definiteBlockSize;
    auto& blockAxisSizes = gridItem.blockAxisSizes();
    if (auto maximumSize = definiteMaximumSize(gridItem, blockAxisSizes.maximumSize, blockBorderAndPadding, gridAreaBlockSize))
        transferredBlockSize = std::min(transferredBlockSize, *maximumSize);
    if (auto minimumSize = GridLayoutUtils::minimumSize(gridItem, LogicalBoxAxis::Block, blockBorderAndPadding, gridAreaBlockSize))
        transferredBlockSize = std::max(transferredBlockSize, *minimumSize);

    // That input from the opposite axis is further clamped to less than or equal to the stretch fit into the opposite axis' grid
    // area maximum size when the item spans only grid tracks that have a fixed max track sizing function
    if (gridAreaMaximumBlockSize) {
        auto usedMarginsForStretchFit = GridLayoutUtils::usedMarginsForStretchFit(gridItem, blockAxisSizes, gridAreaInlineSize);
        transferredBlockSize = std::min(transferredBlockSize, stretchFitSize(blockBorderAndPadding, *gridAreaMaximumBlockSize, usedMarginsForStretchFit));
    }

    // converted through the aspect ratio.
    return inlineSizeFromAspectRatio(gridItem, *aspectRatio, transferredBlockSize.value, borderAndPadding, blockBorderAndPadding);
}

// https://drafts.csswg.org/css-grid-1/#transferred-size-suggestion
static std::optional<BorderBoxSize> blockTransferredSizeSuggestion(const PlacedGridItem& gridItem, LayoutUnit borderAndPadding, LayoutUnit gridAreaInlineSize, std::optional<LayoutUnit> gridAreaMaximumInlineSize,
    const GridFormattingContext& formattingContext)
{
    // If the item has a preferred aspect ratio
    auto& layoutBox = gridItem.layoutBox();
    auto aspectRatio = preferredAspectRatio(layoutBox);
    if (!aspectRatio)
        return { };

    // and its preferred size in the opposite axis is definite
    auto inlineBorderAndPadding = formattingContext.integrationUtils().borderAndPaddingForGridItem(layoutBox, gridAreaInlineSize).first;
    auto definiteInlineSize = inlineSpecifiedSizeSuggestion(gridItem, inlineBorderAndPadding, gridAreaInlineSize);
    if (!definiteInlineSize)
        return { };

    // then the transferred size suggestion is that size (clamped by the opposite-axis minimum and maximum sizes if they are definite)
    auto transferredInlineSize = *definiteInlineSize;
    auto& inlineAxisSizes = gridItem.inlineAxisSizes();
    if (auto maximumSize = definiteMaximumSize(gridItem, inlineAxisSizes.maximumSize, inlineBorderAndPadding, gridAreaInlineSize))
        transferredInlineSize = std::min(transferredInlineSize, *maximumSize);
    if (auto minimumSize = GridLayoutUtils::minimumSize(gridItem, LogicalBoxAxis::Inline, inlineBorderAndPadding, gridAreaInlineSize))
        transferredInlineSize = std::max(transferredInlineSize, *minimumSize);

    // That input from the opposite axis is further clamped to less than or equal to the stretch fit into the opposite axis' grid
    // area maximum size when the item spans only grid tracks that have a fixed max track sizing function
    if (gridAreaMaximumInlineSize) {
        auto usedMarginsForStretchFit = GridLayoutUtils::usedMarginsForStretchFit(gridItem, inlineAxisSizes, gridAreaInlineSize);
        transferredInlineSize = std::min(transferredInlineSize, stretchFitSize(inlineBorderAndPadding, *gridAreaMaximumInlineSize, usedMarginsForStretchFit));
    }

    // converted through the aspect ratio.
    return blockSizeFromAspectRatio(gridItem, *aspectRatio, transferredInlineSize.value, inlineBorderAndPadding, borderAndPadding);
}

// https://drafts.csswg.org/css-grid-1/#min-size-auto
// The content size suggestion is the min-content size in the relevant axis, clamped, if it has a preferred aspect ratio,
// by any definite opposite-axis minimum and maximum sizes converted through the aspect ratio.
static BorderBoxSize blockContentSizeSuggestion(const PlacedGridItem& gridItem, LayoutUnit gridAreaInlineSize, const GridFormattingContext& formattingContext, std::optional<GridItemMeasurement>& measurement)
{
    auto& layoutBox = gridItem.layoutBox();
    auto& integrationUtils = formattingContext.integrationUtils();
    auto contentSizeSuggestion = blockMinContentSize(gridItem, gridAreaInlineSize, integrationUtils, measurement);

    auto aspectRatio = preferredAspectRatio(layoutBox);
    if (!aspectRatio)
        return contentSizeSuggestion;

    auto [inlineBorderAndPadding, blockBorderAndPadding] = integrationUtils.borderAndPaddingForGridItem(layoutBox, gridAreaInlineSize);
    auto& inlineAxisSizes = gridItem.inlineAxisSizes();
    auto& inlineMaximumSize = inlineAxisSizes.maximumSize;
    if (inlineMaximumSize.isFixed() || inlineMaximumSize.isPercentOrCalculated()) {
        auto borderBoxInlineMaximumSize = borderBoxSizeForSpecifiedSize(gridItem.boxSizing(), Style::evaluate<LayoutUnit>(inlineMaximumSize, gridAreaInlineSize, gridItem.usedZoom()), inlineBorderAndPadding);
        contentSizeSuggestion = std::min(contentSizeSuggestion, blockSizeFromAspectRatio(gridItem, *aspectRatio, borderBoxInlineMaximumSize.value, inlineBorderAndPadding, blockBorderAndPadding));
    }
    if (auto inlineMinimumSize = minimumSize(gridItem, LogicalBoxAxis::Inline, inlineBorderAndPadding, gridAreaInlineSize))
        contentSizeSuggestion = std::max(contentSizeSuggestion, blockSizeFromAspectRatio(gridItem, *aspectRatio, inlineMinimumSize->value, inlineBorderAndPadding, blockBorderAndPadding));
    return contentSizeSuggestion;
}

// https://drafts.csswg.org/css-overflow-3/#overflow-properties
// The scroll, auto, and hidden values are known as the scrollable values of overflow.
NODELETE static bool hasScrollableInlineComputedOverflowValue(const PlacedGridItem& gridItem)
{
    auto computedOverflow = gridItem.layoutBox().style().overflowX();
    return computedOverflow == Overflow::Hidden || computedOverflow == Overflow::Scroll || computedOverflow == Overflow::Auto;
}

// https://drafts.csswg.org/css-overflow-3/#overflow-properties
// The scroll, auto, and hidden values are known as the scrollable values of overflow.
NODELETE static bool hasScrollableBlockComputedOverflowValue(const PlacedGridItem& gridItem)
{
    auto computedOverflow = gridItem.layoutBox().style().overflowY();
    return computedOverflow == Overflow::Hidden || computedOverflow == Overflow::Scroll || computedOverflow == Overflow::Auto;
}

// https://www.w3.org/TR/css-sizing-3/#fit-content-size
// fit-content size = clamp(min-content, stretch-fit, max-content).
NODELETE static LayoutUnit fitContentSize(BorderBoxSize minContentSize, BorderBoxSize maxContentSize, BorderBoxSize stretchFit)
{
    return std::max(minContentSize, std::min(maxContentSize, stretchFit)).value;
}

LayoutUnit inlinePreferredSize(const PlacedGridItem& placedGridItem, LayoutUnit borderAndPadding, LayoutUnit gridAreaInlineSize, const IntegrationUtils& integrationUtils, std::optional<GridItemContentLogicalWidths>& contentLogicalWidthsCache)
{
    auto& inlineAxisSizes = placedGridItem.inlineAxisSizes();
    ASSERT(inlineAxisSizes.maximumSize.isFixed() || inlineAxisSizes.maximumSize.isNone());

    auto& preferredSize = inlineAxisSizes.preferredSize;
    if (preferredSize.isAuto()) {
        // Grid item calculations for automatic sizes in a given dimensions vary by their
        // self-alignment values:
        // normal:
        // If the grid item has no preferred aspect ratio, and no natural size in the relevant
        // axis (if it is a replaced element), the grid item is sized as for align-self: stretch.
        //
        // https://www.w3.org/TR/css-align-3/#propdef-align-self
        //
        // When the box’s computed width/height (as appropriate to the axis) is auto and neither of
        // its margins (in the appropriate axis) are auto, sets the box’s used size to the length
        // necessary to make its outer size as close to filling the alignment container as possible.
        if (isStretchedForAutomaticSize(placedGridItem, inlineAxisSizes, placedGridItem.inlineAxisAlignment())) {
            auto usedMarginsForStretchFit = GridLayoutUtils::usedMarginsForStretchFit(placedGridItem, inlineAxisSizes, gridAreaInlineSize);
            return stretchFitSize(borderAndPadding, gridAreaInlineSize, usedMarginsForStretchFit).value;
        }

        // Otherwise, a grid item with a preferred aspect ratio and normal self-alignment is sized
        // consistent with the size calculation rules for block-level elements, so its automatic
        // inline size fills the grid area. Its block size is then transferred through the ratio.
        auto hasAutoMargin = inlineAxisSizes.marginStart.isAuto() || inlineAxisSizes.marginEnd.isAuto();
        if (!placedGridItem.isReplacedElement() && preferredAspectRatio(placedGridItem.layoutBox()) && !hasAutoMargin
            && placedGridItem.inlineAxisAlignment().position() == ItemPosition::Normal) {
            // Only when the block size is automatic too. Otherwise the inline size is transferred
            // from the block size instead; see usedSizesForAspectRatioItem().
            // This only runs during grid item sizing, when the grid area is definite.
            ASSERT(hasAutomaticSizeAssumingDefiniteGridArea(placedGridItem, LogicalBoxAxis::Block));
            auto usedMarginsForStretchFit = GridLayoutUtils::usedMarginsForStretchFit(placedGridItem, inlineAxisSizes, gridAreaInlineSize);
            return stretchFitSize(borderAndPadding, gridAreaInlineSize, usedMarginsForStretchFit).value;
        }

        // https://drafts.csswg.org/css-grid-1/#grid-item-sizing
        // Otherwise (self-alignment is not stretch, and does not behave as stretch), a non-replaced
        // grid item with an automatic size is sized to its fit-content size in the axis.
        if (!placedGridItem.isReplacedElement()) {
            auto minContentBorderBoxWidth = minContentSize(placedGridItem, LogicalBoxAxis::Inline, gridAreaInlineSize, integrationUtils, contentLogicalWidthsCache);
            auto maxContentBorderBoxWidth = maxContentSize(placedGridItem, LogicalBoxAxis::Inline, gridAreaInlineSize, integrationUtils, contentLogicalWidthsCache);
            auto usedMarginsForStretchFit = GridLayoutUtils::usedMarginsForStretchFit(placedGridItem, inlineAxisSizes, gridAreaInlineSize);
            auto stretchFitBorderBoxWidth = stretchFitSize(borderAndPadding, gridAreaInlineSize, usedMarginsForStretchFit);
            return fitContentSize(minContentBorderBoxWidth, maxContentBorderBoxWidth, stretchFitBorderBoxWidth);
        }

        // FIXME: Otherwise, a replaced grid item with an automatic size uses its natural size in the axis
        // (i.e. it is sized consistent with the block-level replaced element sizing rules). Replaced grid
        // items are not supported yet (GridAvoidanceReason::GridItemIsReplacedElement).
        ASSERT_NOT_IMPLEMENTED_YET();
        return { };
    }

    if (preferredSize.isFixed() || preferredSize.isPercent() || preferredSize.isCalculated())
        return borderBoxSizeForSpecifiedSize(placedGridItem.boxSizing(), Style::evaluate<LayoutUnit>(preferredSize, gridAreaInlineSize, placedGridItem.usedZoom()), borderAndPadding).value;

    ASSERT_NOT_IMPLEMENTED_YET();
    return { };
}

// https://drafts.csswg.org/css-grid-1/#min-size-auto
// the used value of its automatic minimum size in a given axis is the content-based
// minimum size if all of the following are true
static bool usesContentBasedMinimumSize(const PlacedGridItem& gridItem, LogicalBoxAxis axis, const TrackSizingFunctionsList& trackSizingFunctions)
{
    // its computed overflow is not a scrollable overflow value
    auto hasScrollableComputedOverflowValue = axis == LogicalBoxAxis::Inline ? hasScrollableInlineComputedOverflowValue(gridItem) : hasScrollableBlockComputedOverflowValue(gridItem);
    if (hasScrollableComputedOverflowValue)
        return false;

    // it spans at least one track in that axis whose min track sizing function is auto
    auto gridItemStartLine = axis == LogicalBoxAxis::Inline ? gridItem.columnStartLine() : gridItem.rowStartLine();
    auto gridItemEndLine = axis == LogicalBoxAxis::Inline ? gridItem.columnEndLine() : gridItem.rowEndLine();
    if (!spansAutoMinTrackSizingFunction({ gridItemStartLine, gridItemEndLine }, trackSizingFunctions))
        return false;

    // if it spans more than one track in that axis, none of those tracks are flexible
    auto gridItemSpanCount = gridItemEndLine - gridItemStartLine;
    if (gridItemSpanCount > 1 && spansFlexMaxTrackSizingFunction({ gridItemStartLine, gridItemEndLine }, trackSizingFunctions))
        return false;

    return true;
}

// https://drafts.csswg.org/css-sizing-4/#aspect-ratio-minimum
// "In order to avoid unintentional overflow, the automatic minimum size in the ratio-dependent axis of a box with a
// preferred aspect ratio that is neither a replaced element, nor a scroll container in that axis, is its min-content size
// capped by its maximum size."
static bool usesAutomaticMinimumSizeFromAspectRatio(const PlacedGridItem& gridItem, LogicalBoxAxis axis, const GridAreaSize& gridAreaSize)
{
    auto isScrollContainerInAxis = [&] {
        return axis == LogicalBoxAxis::Inline ? hasScrollableInlineComputedOverflowValue(gridItem) : hasScrollableBlockComputedOverflowValue(gridItem);
    };
    return isRatioDependentAxis(gridItem, axis, gridAreaSize) && !gridItem.isReplacedElement() && !isScrollContainerInAxis();
}

// https://drafts.csswg.org/css-sizing-4/#aspect-ratio-minimum
// "is its min-content size capped by its maximum size."
static BorderBoxSize automaticMinimumInlineSizeFromAspectRatio(const PlacedGridItem& gridItem, LayoutUnit borderAndPadding, const GridAreaSize& gridAreaSize, const IntegrationUtils& integrationUtils, std::optional<GridItemContentLogicalWidths>& contentLogicalWidthsCache)
{
    ASSERT(usesAutomaticMinimumSizeFromAspectRatio(gridItem, LogicalBoxAxis::Inline, gridAreaSize));
    return std::min(minContentSize(gridItem, LogicalBoxAxis::Inline, gridAreaSize.inlineSize, integrationUtils, contentLogicalWidthsCache), maximumSize(gridItem, LogicalBoxAxis::Inline, borderAndPadding));
}

// https://drafts.csswg.org/css-sizing-4/#aspect-ratio-minimum
// "is its min-content size capped by its maximum size."
static BorderBoxSize automaticMinimumBlockSizeFromAspectRatio(const PlacedGridItem& gridItem, LayoutUnit borderAndPadding, const GridAreaSize& gridAreaSize, const IntegrationUtils& integrationUtils, std::optional<GridItemMeasurement>& measurement)
{
    ASSERT(usesAutomaticMinimumSizeFromAspectRatio(gridItem, LogicalBoxAxis::Block, gridAreaSize));
    // The rows are sized after the columns, so the grid area's inline size is definite.
    ASSERT(gridAreaSize.inlineSize);
    return std::min(blockMinContentSize(gridItem, *gridAreaSize.inlineSize, integrationUtils, measurement), maximumSize(gridItem, LogicalBoxAxis::Block, borderAndPadding));
}

// https://drafts.csswg.org/css-grid-1/#min-size-auto
BorderBoxSize automaticMinimumInlineSize(const PlacedGridItem& gridItem, LayoutUnit borderAndPadding, const TrackSizingFunctionsList& trackSizingFunctions,
    std::optional<LayoutUnit> gridAreaInlineSize, std::optional<LayoutUnit> gridAreaMaximumInlineSize, const IntegrationUtils& integrationUtils, std::optional<LayoutUnit> gridAreaBlockSize,
    std::optional<LayoutUnit> gridAreaMaximumBlockSize, std::optional<GridItemContentLogicalWidths>& contentLogicalWidthsCache)
{
    auto& inlineAxisSizes = gridItem.inlineAxisSizes();
    ASSERT(inlineAxisSizes.minimumSize.isAuto());

    if (!usesContentBasedMinimumSize(gridItem, LogicalBoxAxis::Inline, trackSizingFunctions)) {
        auto gridAreaSize = GridAreaSize { gridAreaInlineSize, gridAreaBlockSize };
        if (usesAutomaticMinimumSizeFromAspectRatio(gridItem, LogicalBoxAxis::Inline, gridAreaSize))
            return automaticMinimumInlineSizeFromAspectRatio(gridItem, borderAndPadding, gridAreaSize, integrationUtils, contentLogicalWidthsCache);

        // Otherwise, the automatic minimum size is zero, as usual.
        return borderBoxSizeForSpecifiedSize(gridItem.boxSizing(), 0_lu, borderAndPadding);
    }

    // However, if in a given dimension the grid item spans only grid tracks that have a fixed max
    // track sizing function, then its specified size suggestion and content size suggestion in that
    // dimension (and its input from this dimension to the transferred size suggestion in the
    // opposite dimension) are further clamped to less than or equal to the stretch fit into the grid
    // area’s maximum size in that dimension, as represented by the sum of those grid tracks’ max
    // track sizing functions plus any intervening fixed gutters.
    auto clampedToGridAreaMaximumSize = [&](BorderBoxSize sizeSuggestion) {
        if (!gridAreaMaximumInlineSize)
            return sizeSuggestion;
        auto usedMarginsForStretchFit = GridLayoutUtils::usedMarginsForStretchFit(gridItem, inlineAxisSizes, gridAreaInlineSize);
        return std::min(sizeSuggestion, stretchFitSize(borderAndPadding, *gridAreaMaximumInlineSize, usedMarginsForStretchFit));
    };

    // The content-based minimum size for a grid item in a given dimension is its
    auto contentBasedMinimumSize = [&] {
        // specified size suggestion if it exists
        if (auto specifiedSizeSuggestion = inlineSpecifiedSizeSuggestion(gridItem, borderAndPadding, gridAreaInlineSize))
            return clampedToGridAreaMaximumSize(*specifiedSizeSuggestion);

        // otherwise its transferred size suggestion if that exists and the element is replaced
        if (gridItem.isReplacedElement()) {
            if (auto transferredSizeSuggestion = inlineTransferredSizeSuggestion(gridItem, borderAndPadding, gridAreaInlineSize, gridAreaBlockSize, gridAreaMaximumBlockSize, integrationUtils))
                return *transferredSizeSuggestion;
        }
        // else its content size suggestion
        return clampedToGridAreaMaximumSize(inlineContentSizeSuggestion(gridItem, borderAndPadding, gridAreaInlineSize, gridAreaBlockSize, integrationUtils, contentLogicalWidthsCache));
    };

    auto sizeSuggestion = contentBasedMinimumSize();

    // In all cases, the size suggestion is additionally clamped by the maximum size in
    // the affected axis, if it’s definite
    if (auto definiteMaximum = definiteMaximumSize(gridItem, inlineAxisSizes.maximumSize, borderAndPadding, gridAreaInlineSize))
        sizeSuggestion = std::min(sizeSuggestion, *definiteMaximum);

    return sizeSuggestion;
}

// https://drafts.csswg.org/css-grid-1/#min-size-auto
BorderBoxSize automaticMinimumBlockSize(const PlacedGridItem& gridItem, LayoutUnit borderAndPadding, const TrackSizingFunctionsList& trackSizingFunctions,
    std::optional<LayoutUnit> gridAreaBlockSize, std::optional<LayoutUnit> gridAreaMaximumBlockSize, const GridFormattingContext& formattingContext, LayoutUnit gridAreaInlineSize,
    std::optional<LayoutUnit> gridAreaMaximumInlineSize, std::optional<GridItemMeasurement>& measurement)
{
    auto& blockAxisSizes = gridItem.blockAxisSizes();
    ASSERT(blockAxisSizes.minimumSize.isAuto());

    if (!usesContentBasedMinimumSize(gridItem, LogicalBoxAxis::Block, trackSizingFunctions)) {
        auto gridAreaSize = GridAreaSize { gridAreaInlineSize, gridAreaBlockSize };
        if (usesAutomaticMinimumSizeFromAspectRatio(gridItem, LogicalBoxAxis::Block, gridAreaSize))
            return automaticMinimumBlockSizeFromAspectRatio(gridItem, borderAndPadding, gridAreaSize, formattingContext.integrationUtils(), measurement);

        // Otherwise, the automatic minimum size is zero, as usual.
        return borderBoxSizeForSpecifiedSize(gridItem.boxSizing(), 0_lu, borderAndPadding);
    }

    // However, if in a given dimension the grid item spans only grid tracks that have a fixed max
    // track sizing function, then its specified size suggestion and content size suggestion in that
    // dimension (and its input from this dimension to the transferred size suggestion in the
    // opposite dimension) are further clamped to less than or equal to the stretch fit into the grid
    // area’s maximum size in that dimension, as represented by the sum of those grid tracks’ max
    // track sizing functions plus any intervening fixed gutters.
    auto clampedToGridAreaMaximumSize = [&](BorderBoxSize sizeSuggestion) {
        if (!gridAreaMaximumBlockSize)
            return sizeSuggestion;
        auto usedMarginsForStretchFit = GridLayoutUtils::usedMarginsForStretchFit(gridItem, blockAxisSizes, gridAreaInlineSize);
        return std::min(sizeSuggestion, stretchFitSize(borderAndPadding, *gridAreaMaximumBlockSize, usedMarginsForStretchFit));
    };

    // The content-based minimum size for a grid item in a given dimension is its
    auto contentBasedMinimumSize = [&] {
        // specified size suggestion if it exists
        if (auto specifiedSizeSuggestion = blockSpecifiedSizeSuggestion(gridItem, borderAndPadding, gridAreaBlockSize, gridAreaInlineSize))
            return clampedToGridAreaMaximumSize(*specifiedSizeSuggestion);

        // otherwise its transferred size suggestion if that exists and the element is replaced
        if (gridItem.isReplacedElement()) {
            if (auto transferredSizeSuggestion = blockTransferredSizeSuggestion(gridItem, borderAndPadding, gridAreaInlineSize, gridAreaMaximumInlineSize, formattingContext))
                return *transferredSizeSuggestion;
        }
        // else its content size suggestion
        return clampedToGridAreaMaximumSize(blockContentSizeSuggestion(gridItem, gridAreaInlineSize, formattingContext, measurement));
    };

    auto sizeSuggestion = contentBasedMinimumSize();

    // In all cases, the size suggestion is additionally clamped by the maximum size in
    // the affected axis, if it’s definite
    if (auto definiteMaximum = definiteMaximumSize(gridItem, blockAxisSizes.maximumSize, borderAndPadding, gridAreaBlockSize))
        sizeSuggestion = std::min(sizeSuggestion, *definiteMaximum);

    return sizeSuggestion;
}

LayoutUnit blockPreferredSize(const PlacedGridItem& placedGridItem, LayoutUnit borderAndPadding, LayoutUnit gridAreaBlockSize, const GridFormattingContext& formattingContext, LayoutUnit gridAreaInlineSize, std::optional<GridItemMeasurement>& measurement)
{
    auto& blockAxisSizes = placedGridItem.blockAxisSizes();
    ASSERT(blockAxisSizes.maximumSize.isFixed() || blockAxisSizes.maximumSize.isNone());

    auto& preferredSize = blockAxisSizes.preferredSize;
    if (preferredSize.isAuto()) {
        // Grid item calculations for automatic sizes in a given dimensions vary by their
        // self-alignment values:
        //
        // normal:
        // If the grid item has no preferred aspect ratio, and no natural size in the relevant
        // axis (if it is a replaced element), the grid item is sized as for align-self: stretch.
        //
        // https://www.w3.org/TR/css-align-3/#propdef-align-self
        //
        // When the box's computed width/height (as appropriate to the axis) is auto and neither of
        // its margins (in the appropriate axis) are auto, sets the box's used size to the length
        // necessary to make its outer size as close to filling the alignment container as possible.
        if (isStretchedForAutomaticSize(placedGridItem, blockAxisSizes, placedGridItem.blockAxisAlignment())) {
            auto usedMarginsForStretchFit = GridLayoutUtils::usedMarginsForStretchFit(placedGridItem, blockAxisSizes, gridAreaInlineSize);
            return stretchFitSize(borderAndPadding, gridAreaBlockSize, usedMarginsForStretchFit).value;
        }

        // https://drafts.csswg.org/css-grid-1/#grid-item-sizing
        // Otherwise (self-alignment is not stretch, and does not behave as stretch), a non-replaced
        // grid item with an automatic size is sized to its fit-content size in the axis.
        if (!placedGridItem.isReplacedElement() && !preferredAspectRatio(placedGridItem.layoutBox())) {
            auto usedMarginsForStretchFit = GridLayoutUtils::usedMarginsForStretchFit(placedGridItem, blockAxisSizes, gridAreaInlineSize);
            auto stretchFitBorderBoxHeight = stretchFitSize(borderAndPadding, gridAreaBlockSize, usedMarginsForStretchFit);

            auto& integrationUtils = formattingContext.integrationUtils();
            auto minContentBorderBoxHeight = blockMinContentSize(placedGridItem, gridAreaInlineSize, integrationUtils, measurement);
            auto maxContentBorderBoxHeight = blockMaxContentSize(placedGridItem, gridAreaInlineSize, integrationUtils, measurement);
            return fitContentSize(minContentBorderBoxHeight, maxContentBorderBoxHeight, stretchFitBorderBoxHeight);
        }

        // FIXME: Otherwise, a replaced grid item with an automatic size uses its natural size in the axis
        // (i.e. it is sized consistent with the block-level replaced element sizing rules). Replaced grid
        // items are not supported yet (GridAvoidanceReason::GridItemIsReplacedElement).
        ASSERT_NOT_IMPLEMENTED_YET();
        return { };
    }

    if (preferredSize.isFixed() || preferredSize.isPercent() || preferredSize.isCalculated())
        return borderBoxSizeForSpecifiedSize(placedGridItem.boxSizing(), Style::evaluate<LayoutUnit>(preferredSize, gridAreaBlockSize, placedGridItem.usedZoom()), borderAndPadding).value;

    ASSERT_NOT_IMPLEMENTED_YET();
    return { };
}

LayoutUnit inlineMinimumSize(const PlacedGridItem& gridItem, const TrackSizingFunctionsList& trackSizingFunctions,
    LayoutUnit borderAndPadding, LayoutUnit gridAreaInlineSize, const IntegrationUtils& integrationUtils, LayoutUnit gridAreaBlockSize, std::optional<GridItemContentLogicalWidths>& contentLogicalWidthsCache)
{
    // https://drafts.csswg.org/css-grid-1/#layout-algorithm
    // "Lay out the grid items into their respective containing blocks. Each grid area’s width and height are considered
    // definite for this purpose."
    if (auto minimumSize = GridLayoutUtils::minimumSize(gridItem, LogicalBoxAxis::Inline, borderAndPadding, gridAreaInlineSize))
        return minimumSize->value;

    // The grid area is resolved by now, so it is what the automatic minimum size is clamped
    // to, rather than the sum of the max track sizing functions used during track sizing.
    return automaticMinimumInlineSize(gridItem, borderAndPadding, trackSizingFunctions, gridAreaInlineSize, gridAreaInlineSize, integrationUtils, gridAreaBlockSize, gridAreaBlockSize, contentLogicalWidthsCache).value;
}

LayoutUnit blockMinimumSize(const PlacedGridItem& gridItem, const TrackSizingFunctionsList& trackSizingFunctions,
    LayoutUnit borderAndPadding, LayoutUnit gridAreaBlockSize, const GridFormattingContext& formattingContext, LayoutUnit gridAreaInlineSize, std::optional<GridItemMeasurement>& measurement)
{
    // https://drafts.csswg.org/css-grid-1/#layout-algorithm
    // "Lay out the grid items into their respective containing blocks. Each grid area’s width and height are considered
    // definite for this purpose."
    if (auto minimumSize = GridLayoutUtils::minimumSize(gridItem, LogicalBoxAxis::Block, borderAndPadding, gridAreaBlockSize))
        return minimumSize->value;

    // The grid area is resolved by now, so it is what the automatic minimum size is clamped
    // to, rather than the sum of the max track sizing functions used during track sizing.
    return automaticMinimumBlockSize(gridItem, borderAndPadding, trackSizingFunctions, gridAreaBlockSize, gridAreaBlockSize, formattingContext, gridAreaInlineSize, gridAreaInlineSize, measurement).value;
}

// https://drafts.csswg.org/css-grid-1/#grid-item-sizing
// https://drafts.csswg.org/css-grid-1/#layout-algorithm
// Lay out the grid items into their respective containing blocks. Each grid area's width and height are considered definite for this purpose.
LayoutUnit inlineUsedSize(const PlacedGridItem& gridItem, const TrackSizingFunctionsList& trackSizingFunctions, LayoutUnit borderAndPadding, LayoutUnit gridAreaInlineSize, const IntegrationUtils& integrationUtils, LayoutUnit gridAreaBlockSize, std::optional<GridItemContentLogicalWidths>& contentLogicalWidthsCache)
{
    auto preferredSize = inlinePreferredSize(gridItem, borderAndPadding, gridAreaInlineSize, integrationUtils, contentLogicalWidthsCache);
    auto minimumSize = inlineMinimumSize(gridItem, trackSizingFunctions, borderAndPadding, gridAreaInlineSize, integrationUtils, gridAreaBlockSize, contentLogicalWidthsCache);
    auto maximumSize = GridLayoutUtils::maximumSize(gridItem, LogicalBoxAxis::Inline, borderAndPadding).value;
    return std::max(minimumSize, std::min(maximumSize, preferredSize));
}

// https://drafts.csswg.org/css-grid-1/#grid-item-sizing
// https://drafts.csswg.org/css-grid-1/#layout-algorithm
// Lay out the grid items into their respective containing blocks. Each grid area's width and height are considered definite for this purpose.
LayoutUnit blockUsedSize(const PlacedGridItem& gridItem, const TrackSizingFunctionsList& trackSizingFunctions, LayoutUnit borderAndPadding, LayoutUnit gridAreaBlockSize, const GridFormattingContext& formattingContext, LayoutUnit gridAreaInlineSize, std::optional<GridItemMeasurement>& measurement)
{
    auto preferredSize = blockPreferredSize(gridItem, borderAndPadding, gridAreaBlockSize, formattingContext, gridAreaInlineSize, measurement);
    auto minimumSize = blockMinimumSize(gridItem, trackSizingFunctions, borderAndPadding, gridAreaBlockSize, formattingContext, gridAreaInlineSize, measurement);
    auto maximumSize = GridLayoutUtils::maximumSize(gridItem, LogicalBoxAxis::Block, borderAndPadding).value;
    return std::max(minimumSize, std::min(maximumSize, preferredSize));
}

// The grid area is definite, so percentage and calc() minimum sizes can be resolved against it.
NODELETE static bool isDefiniteMinimumSizeDuringItemSizing(const Style::MinimumSize& minimumSize)
{
    return minimumSize.isFixed() || minimumSize.isPercentOrCalculated();
}

// A maximum size of none is not definite.
// FIXME: Percentage and calc() maximum sizes are definite too, but are not resolved yet; see maximumSize().
NODELETE static bool isDefiniteMaximumSizeDuringItemSizing(const Style::MaximumSize& maximumSize)
{
    return maximumSize.isFixed();
}

// https://drafts.csswg.org/css-sizing-4/#aspect-ratio-size-transfers
// Sizing constraints in either axis (the origin axis) are transferred through the preferred aspect
// ratio and applied to any indefinite minimum, maximum, or preferred size in the other axis (the
// destination axis). A transferred minimum is capped, and a transferred maximum floored, by any
// definite preferred size in the destination axis, so a transferred limit can only change the used
// size of an axis whose preferred size is automatic.
// The block-axis transfers only run during grid item sizing, when the grid area is definite.
static bool needsTransferredBlockMinimumSize(const PlacedGridItem& gridItem)
{
    return hasAutomaticSizeAssumingDefiniteGridArea(gridItem, LogicalBoxAxis::Block)
        && isDefiniteMinimumSizeDuringItemSizing(gridItem.inlineAxisSizes().minimumSize)
        && !isDefiniteMinimumSizeDuringItemSizing(gridItem.blockAxisSizes().minimumSize);
}

static bool needsTransferredBlockMaximumSize(const PlacedGridItem& gridItem)
{
    return hasAutomaticSizeAssumingDefiniteGridArea(gridItem, LogicalBoxAxis::Block)
        && isDefiniteMaximumSizeDuringItemSizing(gridItem.inlineAxisSizes().maximumSize)
        && !isDefiniteMaximumSizeDuringItemSizing(gridItem.blockAxisSizes().maximumSize);
}

// FIXME: hasAutomaticSizeAssumingDefiniteGridArea() assumes a definite grid area, but a stretched inline size is
// automatic while the grid area's inline size is indefinite, so the inline transfers apply then too.
static bool needsTransferredInlineMinimumSize(const PlacedGridItem& gridItem)
{
    return hasAutomaticSizeAssumingDefiniteGridArea(gridItem, LogicalBoxAxis::Inline)
        && isDefiniteMinimumSizeDuringItemSizing(gridItem.blockAxisSizes().minimumSize)
        && !isDefiniteMinimumSizeDuringItemSizing(gridItem.inlineAxisSizes().minimumSize);
}

static bool needsTransferredInlineMaximumSize(const PlacedGridItem& gridItem)
{
    return hasAutomaticSizeAssumingDefiniteGridArea(gridItem, LogicalBoxAxis::Inline)
        && isDefiniteMaximumSizeDuringItemSizing(gridItem.blockAxisSizes().maximumSize)
        && !isDefiniteMaximumSizeDuringItemSizing(gridItem.inlineAxisSizes().maximumSize);
}

// A definite minimum or maximum size in the origin axis, converted through the aspect ratio. The
// transferred minimum is capped by the destination's maximum size. The spec's other caps and floors
// cannot change the used size: an axis with a definite preferred size never receives transferred
// limits, and the minimum size always wins over the maximum size.
NODELETE static LayoutUnit transferredBlockMinimumSize(const PlacedGridItem& gridItem, double aspectRatio, LayoutUnit definiteInlineMinimumSize, LayoutUnit blockMaximumSize,
    LayoutUnit inlineBorderAndPadding, LayoutUnit blockBorderAndPadding)
{
    return std::min(blockSizeFromAspectRatio(gridItem, aspectRatio, definiteInlineMinimumSize, inlineBorderAndPadding, blockBorderAndPadding).value, blockMaximumSize);
}

NODELETE static LayoutUnit transferredBlockMaximumSize(const PlacedGridItem& gridItem, double aspectRatio, LayoutUnit definiteInlineMaximumSize, LayoutUnit inlineBorderAndPadding, LayoutUnit blockBorderAndPadding)
{
    return blockSizeFromAspectRatio(gridItem, aspectRatio, definiteInlineMaximumSize, inlineBorderAndPadding, blockBorderAndPadding).value;
}

NODELETE static LayoutUnit transferredInlineMinimumSize(const PlacedGridItem& gridItem, double aspectRatio, LayoutUnit definiteBlockMinimumSize, LayoutUnit inlineMaximumSize,
    LayoutUnit inlineBorderAndPadding, LayoutUnit blockBorderAndPadding)
{
    return std::min(inlineSizeFromAspectRatio(gridItem, aspectRatio, definiteBlockMinimumSize, inlineBorderAndPadding, blockBorderAndPadding).value, inlineMaximumSize);
}

NODELETE static LayoutUnit transferredInlineMaximumSize(const PlacedGridItem& gridItem, double aspectRatio, LayoutUnit definiteBlockMaximumSize, LayoutUnit inlineBorderAndPadding, LayoutUnit blockBorderAndPadding)
{
    return inlineSizeFromAspectRatio(gridItem, aspectRatio, definiteBlockMaximumSize, inlineBorderAndPadding, blockBorderAndPadding).value;
}

// The minimum or maximum size of an axis, with the corresponding definite limit of the other axis
// transferred through the aspect ratio when it applies. All sizes are border-box sizes.
static LayoutUnit blockMinimumSizeForAspectRatio(const PlacedGridItem& gridItem, double aspectRatio, LayoutUnit blockMinimum, LayoutUnit blockMaximum, LayoutUnit inlineMinimum,
    LayoutUnit inlineBorderAndPadding, LayoutUnit blockBorderAndPadding)
{
    if (!needsTransferredBlockMinimumSize(gridItem))
        return blockMinimum;
    return std::max(blockMinimum, transferredBlockMinimumSize(gridItem, aspectRatio, inlineMinimum, blockMaximum, inlineBorderAndPadding, blockBorderAndPadding));
}

static LayoutUnit blockMaximumSizeForAspectRatio(const PlacedGridItem& gridItem, double aspectRatio, LayoutUnit blockMaximum, LayoutUnit inlineMaximum,
    LayoutUnit inlineBorderAndPadding, LayoutUnit blockBorderAndPadding)
{
    if (!needsTransferredBlockMaximumSize(gridItem))
        return blockMaximum;
    return std::min(blockMaximum, transferredBlockMaximumSize(gridItem, aspectRatio, inlineMaximum, inlineBorderAndPadding, blockBorderAndPadding));
}

static LayoutUnit inlineMinimumSizeForAspectRatio(const PlacedGridItem& gridItem, double aspectRatio, LayoutUnit inlineMinimum, LayoutUnit inlineMaximum, LayoutUnit blockMinimum,
    LayoutUnit inlineBorderAndPadding, LayoutUnit blockBorderAndPadding)
{
    if (!needsTransferredInlineMinimumSize(gridItem))
        return inlineMinimum;
    return std::max(inlineMinimum, transferredInlineMinimumSize(gridItem, aspectRatio, blockMinimum, inlineMaximum, inlineBorderAndPadding, blockBorderAndPadding));
}

static LayoutUnit inlineMaximumSizeForAspectRatio(const PlacedGridItem& gridItem, double aspectRatio, LayoutUnit inlineMaximum, LayoutUnit blockMaximum,
    LayoutUnit inlineBorderAndPadding, LayoutUnit blockBorderAndPadding)
{
    if (!needsTransferredInlineMaximumSize(gridItem))
        return inlineMaximum;
    return std::min(inlineMaximum, transferredInlineMaximumSize(gridItem, aspectRatio, blockMaximum, inlineBorderAndPadding, blockBorderAndPadding));
}

// The preferred inline and block sizes, before applying min/max. The resolved preferred size in the
// ratio-determining axis gets transferred through the ratio to the other axis.
static std::pair<LayoutUnit, LayoutUnit> preferredSizesForAspectRatio(const PlacedGridItem& gridItem, double aspectRatio, LogicalBoxAxis ratioDeterminingAxis,
    LayoutUnit inlineBorderAndPadding, LayoutUnit blockBorderAndPadding, LayoutUnit gridAreaInlineSize, LayoutUnit gridAreaBlockSize, const GridFormattingContext& formattingContext, std::optional<GridItemMeasurement>& measurement,
    std::optional<GridItemContentLogicalWidths>& contentLogicalWidthsCache)
{
    if (ratioDeterminingAxis == LogicalBoxAxis::Inline) {
        auto inlinePreferred = inlinePreferredSize(gridItem, inlineBorderAndPadding, gridAreaInlineSize, formattingContext.integrationUtils(), contentLogicalWidthsCache);
        auto blockPreferred = blockSizeFromAspectRatio(gridItem, aspectRatio, inlinePreferred, inlineBorderAndPadding, blockBorderAndPadding).value;
        return { inlinePreferred, blockPreferred };
    }

    // This only runs during grid item sizing, when the grid area is definite.
    ASSERT(hasAutomaticSizeAssumingDefiniteGridArea(gridItem, LogicalBoxAxis::Inline));
    auto blockPreferred = blockPreferredSize(gridItem, blockBorderAndPadding, gridAreaBlockSize, formattingContext, gridAreaInlineSize, measurement);
    auto inlinePreferred = inlineSizeFromAspectRatio(gridItem, aspectRatio, blockPreferred, inlineBorderAndPadding, blockBorderAndPadding).value;
    return { inlinePreferred, blockPreferred };
}

// https://drafts.csswg.org/css-grid-1/#grid-item-sizing
// https://drafts.csswg.org/css-sizing-4/#aspect-ratio-automatic
std::pair<LayoutUnit, LayoutUnit> usedSizesForAspectRatioItem(const PlacedGridItem& gridItem, const TrackSizingFunctionsList& columnTrackSizingFunctions, const TrackSizingFunctionsList& rowTrackSizingFunctions,
    LayoutUnit inlineBorderAndPadding, LayoutUnit blockBorderAndPadding, LayoutUnit gridAreaInlineSize, LayoutUnit gridAreaBlockSize, const GridFormattingContext& formattingContext, std::optional<GridItemMeasurement>& measurement,
    std::optional<GridItemContentLogicalWidths>& contentLogicalWidthsCache)
{
    ASSERT(sizeDependsOnAspectRatio(gridItem));
    auto aspectRatio = gridItem.layoutBox().style().logicalAspectRatio();

    auto [inlinePreferred, blockPreferred] = preferredSizesForAspectRatio(gridItem, aspectRatio, ratioDeterminingAxis(gridItem, { gridAreaInlineSize, gridAreaBlockSize }), inlineBorderAndPadding, blockBorderAndPadding,
        gridAreaInlineSize, gridAreaBlockSize, formattingContext, measurement, contentLogicalWidthsCache);

    auto inlineMinimum = inlineMinimumSize(gridItem, columnTrackSizingFunctions, inlineBorderAndPadding, gridAreaInlineSize, formattingContext.integrationUtils(), gridAreaBlockSize, contentLogicalWidthsCache);
    auto inlineMaximum = maximumSize(gridItem, LogicalBoxAxis::Inline, inlineBorderAndPadding).value;
    auto blockMinimum = blockMinimumSize(gridItem, rowTrackSizingFunctions, blockBorderAndPadding, gridAreaBlockSize, formattingContext, gridAreaInlineSize, measurement);
    auto blockMaximum = maximumSize(gridItem, LogicalBoxAxis::Block, blockBorderAndPadding).value;

    auto usedInlineMinimum = inlineMinimumSizeForAspectRatio(gridItem, aspectRatio, inlineMinimum, inlineMaximum, blockMinimum, inlineBorderAndPadding, blockBorderAndPadding);
    auto usedInlineMaximum = inlineMaximumSizeForAspectRatio(gridItem, aspectRatio, inlineMaximum, blockMaximum, inlineBorderAndPadding, blockBorderAndPadding);
    auto usedBlockMinimum = blockMinimumSizeForAspectRatio(gridItem, aspectRatio, blockMinimum, blockMaximum, inlineMinimum, inlineBorderAndPadding, blockBorderAndPadding);
    auto usedBlockMaximum = blockMaximumSizeForAspectRatio(gridItem, aspectRatio, blockMaximum, inlineMaximum, inlineBorderAndPadding, blockBorderAndPadding);

    auto usedInlineSize = std::max(usedInlineMinimum, std::min(usedInlineMaximum, inlinePreferred));
    auto usedBlockSize = std::max(usedBlockMinimum, std::min(usedBlockMaximum, blockPreferred));
    return { usedInlineSize, usedBlockSize };
}

LayoutUnit gridAreaDimensionSize(size_t startLine, size_t endLine, const TrackSizes& trackSizes, LayoutUnit gap)
{
    ASSERT(endLine > startLine);

    // https://drafts.csswg.org/css-grid-1/#gutters
    // The size of a grid area is the sum of the sizes of the tracks it spans, plus the gutters
    // *between* those tracks. A span of N tracks contains only N - 1 interior gutters — the
    // gutter that follows the area's last track belongs to the space between grid areas, not
    // to the area itself.
    auto spannedTrackSizes = trackSizes.subspan(startLine, endLine - startLine);

    auto sumOfTrackSizes = std::reduce(spannedTrackSizes.begin(), spannedTrackSizes.end());
    auto numberOfInteriorGaps = spannedTrackSizes.size() - 1;
    return sumOfTrackSizes + (numberOfInteriorGaps * gap);
}

MarginBoxSize inlineAxisMinContentContribution(const PlacedGridItem& gridItem, std::optional<LayoutUnit> definiteGridAreaBlockSize, const IntegrationUtils& integrationUtils)
{
    auto stretchedBlockSize = [&] -> std::optional<LayoutUnit> {
        if (!definiteGridAreaBlockSize || !hasInlineSizeTransferredFromStretchedBlockSize(gridItem))
            return { };
        return stretchedBlockSizeForAspectRatioTransfer(gridItem, *definiteGridAreaBlockSize, integrationUtils);
    };
    auto borderBoxSize = BorderBoxSize::fromIntegrationFunction(integrationUtils.minContentContributionWidthForGridItem(gridItem.layoutBox(), definiteGridAreaBlockSize, stretchedBlockSize()));
    auto usedMargins = usedMarginsForTrackSizing(gridItem, gridItem.inlineAxisSizes(), { });
    return MarginBoxSize { borderBoxSize, usedMargins.marginStart + usedMargins.marginEnd };
}

MarginBoxSize inlineAxisMaxContentContribution(const PlacedGridItem& gridItem, std::optional<LayoutUnit> definiteGridAreaBlockSize, const IntegrationUtils& integrationUtils)
{
    auto stretchedBlockSize = [&] -> std::optional<LayoutUnit> {
        if (!definiteGridAreaBlockSize || !hasInlineSizeTransferredFromStretchedBlockSize(gridItem))
            return { };
        return stretchedBlockSizeForAspectRatioTransfer(gridItem, *definiteGridAreaBlockSize, integrationUtils);
    };
    auto borderBoxSize = BorderBoxSize::fromIntegrationFunction(integrationUtils.maxContentContributionWidthForGridItem(gridItem.layoutBox(), definiteGridAreaBlockSize, stretchedBlockSize()));
    auto usedMargins = usedMarginsForTrackSizing(gridItem, gridItem.inlineAxisSizes(), { });
    return MarginBoxSize { borderBoxSize, usedMargins.marginStart + usedMargins.marginEnd };
}

MarginBoxSize blockAxisMinContentContribution(const PlacedGridItem& gridItem, LayoutUnit gridAreaInlineSize, const GridFormattingContext& formattingContext, std::optional<GridItemMeasurement>& measurement)
{
    auto borderBoxSize = BorderBoxSize::fromIntegrationFunction(formattingContext.integrationUtils().minContentContributionHeightForGridItem(gridItem.layoutBox(), gridAreaInlineSize, measurement));
    auto usedMargins = usedMarginsForTrackSizing(gridItem, gridItem.blockAxisSizes(), gridAreaInlineSize);
    return MarginBoxSize { borderBoxSize, usedMargins.marginStart + usedMargins.marginEnd };
}

MarginBoxSize blockAxisMaxContentContribution(const PlacedGridItem& gridItem, LayoutUnit gridAreaInlineSize, const GridFormattingContext& formattingContext, std::optional<GridItemMeasurement>& measurement)
{
    auto borderBoxSize = BorderBoxSize::fromIntegrationFunction(formattingContext.integrationUtils().maxContentContributionHeightForGridItem(gridItem.layoutBox(), gridAreaInlineSize, measurement));
    auto usedMargins = usedMarginsForTrackSizing(gridItem, gridItem.blockAxisSizes(), gridAreaInlineSize);
    return MarginBoxSize { borderBoxSize, usedMargins.marginStart + usedMargins.marginEnd };
}

// https://www.w3.org/TR/css-sizing-3/#behave-as-auto
// To have a common term for both when width/height computes to auto and
// when it is defined to behave as if auto were specified.
// (as in the case of block percentage heights resolving against an indefinite size, see CSS2§10.5),
// the property is said to behave as auto in both of these cases.
bool preferredSizeBehavesAsAuto(const Style::PreferredSize& preferredSize)
{
    // FIXME: Handle cases where preferred size is not auto but behaves as auto,
    // such as percentage height resolving against indefinite size.
    return preferredSize.isAuto();
}

}
