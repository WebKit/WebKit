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
#include "FlexFormattingContext.h"

#include "FlexFormattingUtils.h"
#include "FlexIntegrationUtils.h"
#include "FlexLayoutState.h"
#include "FlexLineBreaker.h"
#include "InspectorInstrumentation.h"
#include "RenderBoxInlines.h"
#include "RenderElementInlines.h"
#include "RenderFlexibleBox.h"
#include "RenderLayer.h"
#include "RenderObjectInlines.h"
#include "RenderReplaced.h"
#include "RenderTable.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "UsedStyle.h"
#include "WritingMode.h"

#include <wtf/BitVector.h>

namespace WebCore {

NODELETE static LayoutUnit constrainSizeByMinMax(LayoutUnit size, std::pair<LayoutUnit, LayoutUnit> minMaxSizes)
{
    return std::max(minMaxSizes.first, std::min(size, minMaxSizes.second));
}

FlexFormattingContext::FlexFormattingContext(RenderFlexibleBox& flexBox, LayoutIntegration::FlexIntegrationUtils& integrationUtils, const FlexLayoutConstraints& constraints, FlexLayoutState& layoutState)
    : m_flexBox(flexBox)
    , m_layoutState(layoutState)
    , m_integrationUtils(integrationUtils)
    , m_flexFormattingUtils(flexBox)
    , m_constraints(constraints)
{
}

FlexFormattingContext::Result FlexFormattingContext::layout(FlexLayoutItems& flexItems)
{
    if (flexItems.isEmpty()) {
        // No items to lay out, but the container still resolves its own height (it may establish a line even when empty).
        integrationUtils().updateFlexContainerLogicalHeight(0_lu);
        return m_result;
    }

    FlexLines flexLines;
    SizeList flexItemsMainSizeList;
    LinesCrossSizeList flexLinesCrossSizeList;

    InspectorInstrumentation::flexibleBoxRendererBeganLayout(m_flexBox);

    // 9.2. Determine the flex base size and hypothetical main size of each item RenderFlexibleBox collected.
    auto flexBaseAndHypotheticalMainSizeList = computeFlexBaseAndHypotheticalMainSizes(flexItems);

    auto performContentSizing = [&] {
        // 9.3. (#5) Collect the flex items into flex lines.
        flexLines = computeFlexLines(flexItems, flexBaseAndHypotheticalMainSizeList.span());
        for (auto lineRange : flexLines.ranges)
            InspectorInstrumentation::flexibleBoxRendererWrappedToNextLine(m_flexBox, lineRange.end());
        // 9.3. (#6) Resolve the flexible lengths to find the used main size of each item.
        flexItemsMainSizeList = computeMainSizeForFlexItems(flexItems, flexLines, flexBaseAndHypotheticalMainSizeList.span());
        layoutFlexItems(flexItems, flexItemsMainSizeList.span());
        // 9.4. (#7) Determine the hypothetical cross size of each item.
        auto flexItemsHypotheticalCrossSizeList = hypotheticalCrossSizeForFlexItems(flexItems);
        // 9.4. (#8) Calculate the cross size of each flex line.
        flexLinesCrossSizeList = crossSizeForFlexLines(flexLines, flexItems, flexItemsHypotheticalCrossSizeList);
    };
    performContentSizing();

    LinesCrossPositionList flexLinesCrossPositionList;
    FlexContainerUsedExtents flexContainerUsedExtents;
    PositionList flexItemsPositionList;
    SizeList flexItemsCrossSizeList;

    auto performContentAlignment = [&] {
        // Stack the flex lines along the cross axis (their cross sizes are known); the block extent this returns is
        // what finalizes the container's logical height for row flow below.
        auto flexContentBlockExtent = LayoutUnit { };
        flexLinesCrossPositionList = computeFlexLineCrossPositions(flexLines, flexLinesCrossSizeList, flexContentBlockExtent);
        // 9.5. (#12) Main-Axis Alignment.
        auto columnMainContentExtent = LayoutUnit { };
        flexItemsPositionList = handleMainAxisAlignment(flexLines, flexItems, flexItemsMainSizeList, flexLinesCrossPositionList, columnMainContentExtent);
        setFlexItemCountsForFirstAndLastLine(flexLines);
        // 9.6. (#15) Finalize the container's logical height from the block extent computeFlexLineCrossPositions built
        // (row flow) or the main content extent handleMainAxisAlignment built while placing the items (column flow):
        // apply the empty-line minimum, then resolve it against the container's own specified/min/max height and box-sizing.
        flexContainerUsedExtents = integrationUtils().updateFlexContainerLogicalHeight(m_constraints.isColumnFlow ? columnMainContentExtent : flexContentBlockExtent);
        // Multi-line column flex only knows its main size now, so re-resolve the flexible lengths of any lines that were left short.
        distributeMainAxisFreeSpaceForMultilineColumnIfNeeded(flexLines, flexItems, flexBaseAndHypotheticalMainSizeList.span(), flexItemsMainSizeList, flexItemsPositionList, flexLinesCrossPositionList, flexContainerUsedExtents.blockContentBox);
        // Cross-Axis Alignment: with the container's cross size now final, run the remaining cross-axis steps
        // (§9.4 #9 and #11, §9.6 #13, #14 and #16) here rather than in spec-number order.
        // If we have a single line flexbox, the line height is all the available space. For flex-direction: row,
        // this means we need to use the height, so we do this after calling updateLogicalHeight.
        if (!m_constraints.isMultiline)
            flexLinesCrossSizeList[0] = flexContainerUsedExtents.crossContentBox;
        // 9.4. (#9) Handle 'align-content: stretch' and 9.6. (#16) align all flex lines per align-content.
        handleCrossAxisAlignmentForFlexLines(flexLines, flexItemsPositionList, flexLinesCrossPositionList, flexLinesCrossSizeList, flexContainerUsedExtents.crossContentBox);
        // 9.4. (#11) Determine the used cross size of each flex item.
        flexItemsCrossSizeList = computeCrossSizeForFlexItems(flexLines, flexItems, flexLinesCrossSizeList, flexContainerUsedExtents.crossContentBox);
        // 9.6. (#13 - #14) Resolve cross-axis auto margins and align each item per align-self.
        handleCrossAxisAlignmentForFlexItems(flexLines, flexItems, flexItemsCrossSizeList, flexLinesCrossSizeList, flexItemsPositionList);
    };
    performContentAlignment();

    computeFlexItemRects(flexLines, flexItems, flexItemsPositionList, flexLinesCrossPositionList, flexLinesCrossSizeList, flexItemsCrossSizeList, flexContainerUsedExtents.crossContentBox, flexContainerUsedExtents.crossBorderBox, flexContainerUsedExtents.blockBorderBox);
    return m_result;
}

std::pair<LayoutUnit, LayoutUnit> FlexFormattingContext::minimumMaximumContentSize(const RenderFlexibleBox& flexBox, const Vector<IntrinsicWidthContribution>& contributions)
{
    auto isColumnFlow = FlexFormattingUtils::isColumnFlow(flexBox);
    auto isMultiline = FlexFormattingUtils::isMultiline(flexBox);
    auto minimumContentSize = LayoutUnit { };
    auto maximumContentSize = LayoutUnit { };

    for (auto& contribution : contributions) {
        if (!isColumnFlow) {
            maximumContentSize += contribution.maximum;
            if (isMultiline) {
                // For multiline, the min preferred width is if you put a break between
                // each item.
                minimumContentSize = std::max(minimumContentSize, contribution.minimum);
            } else
                minimumContentSize += contribution.minimum;
        } else {
            minimumContentSize = std::max(contribution.minimum, minimumContentSize);
            maximumContentSize = std::max(contribution.maximum, maximumContentSize);
        }
    }

    if (!isColumnFlow && contributions.size() > 1) {
        auto inlineGapSize = (contributions.size() - 1) * FlexFormattingUtils::computeGap(flexBox, FlexFormattingUtils::GapType::BetweenItems);
        maximumContentSize += inlineGapSize;
        if (!isMultiline)
            minimumContentSize += inlineGapSize;
    }
    return { minimumContentSize, maximumContentSize };
}

LayoutUnit FlexFormattingContext::maximumContentSizeForMultilineColumn(FlexLayoutItems& flexItems, const SizeList& flexItemsMaxContentWidths)
{
    ASSERT(integrationUtils().isComputingIntrinsicLogicalWidths() && m_constraints.isColumnFlow && m_constraints.isMultiline);
    ASSERT(!flexItems.isEmpty() && flexItems.size() == flexItemsMaxContentWidths.size());

    // 9.2 - 9.3 (#5)
    auto flexBaseAndHypotheticalMainSizeList = computeFlexBaseAndHypotheticalMainSizes(flexItems);
    auto flexLines = computeFlexLines(flexItems, flexBaseAndHypotheticalMainSizeList.span());

    // 9.4 (#8): baseline alignment needs the baseline-aligned items laid out at their hypothetical sizes.
    // FIXME: Layout lays them out at their flexed main sizes (9.3 #6), which can move an orthogonal item's baseline.
    // FIXME: A non-orthogonal item's baseline is synthesized from its border box, which needs no layout.
    layoutState().setPhase(LayoutPhase::MainAxisItemSizing);
    for (size_t index = 0; index < flexItems.size(); ++index) {
        if (flexFormattingUtils().participatesInBaselineAlignment(flexItems[index]))
            integrationUtils().layoutFlexItemWithMainSize(flexItems[index], flexBaseAndHypotheticalMainSizeList[index].hypotheticalMainSize);
    }
    layoutState().setPhase(LayoutPhase::CrossSizing);
    // Under a cross-axis max-content constraint, an item's hypothetical cross size is its max-content width.
    auto flexLinesCrossSizeList = crossSizeForFlexLines(flexLines, flexItems, flexItemsMaxContentWidths);

    auto maximumContentSize = LayoutUnit { };
    for (auto lineCrossSize : flexLinesCrossSizeList)
        maximumContentSize += lineCrossSize;
    return maximumContentSize + (flexLinesCrossSizeList.size() - 1) * flexFormattingUtils().computeGap(FlexFormattingUtils::GapType::BetweenLines);
}

FlexFormattingContext::FlexBaseAndHypotheticalMainSizeList FlexFormattingContext::computeFlexBaseAndHypotheticalMainSizes(FlexLayoutItems& flexItems)
{
    layoutState().setPhase(LayoutPhase::ComputingFlexBaseSizes);

    FlexBaseAndHypotheticalMainSizeList flexBaseAndHypotheticalMainSizeList(flexItems.size());
    for (size_t index = 0; index < flexItems.size(); ++index) {
        auto& flexItem = flexItems[index];
        auto flexBase = flexBaseSizeForFlexItem(flexItem);
        auto minMaxMainSizes = minMaxMainSizesForFlexItem(flexItem, flexBase);
        // The hypothetical main size is the item's flex base size clamped according to its used min and max main sizes.
        auto hypotheticalMainSize = minMaxMainSizes.minimum ? constrainSizeByMinMax(flexBase, { *minMaxMainSizes.minimum, minMaxMainSizes.maximum }) : std::min(flexBase, minMaxMainSizes.maximum);
        flexBaseAndHypotheticalMainSizeList[index] = { flexBase, hypotheticalMainSize, minMaxMainSizes };
    }
    return flexBaseAndHypotheticalMainSizeList;
}

FlexFormattingContext::FlexLines FlexFormattingContext::computeFlexLines(const FlexLayoutItems& flexItems, std::span<const FlexBaseAndHypotheticalMainSize> flexBaseAndHypotheticalMainSizeList)
{
    layoutState().setPhase(LayoutPhase::CollectingLines);
    // 9.3. (#5) Collect flex items into flex lines: a single-line container collects all items into one line; a
    // multi-line container collects consecutive items until the next item's outer hypothetical main size would not
    // fit in the inner main size. The first uncollected item is always collected, even if it does not fit.
    auto mainAxisAvailableSpace = FlexFormattingUtils::availableMainSpace(m_constraints);
    auto gapBetweenItems = flexFormattingUtils().computeGap(FlexFormattingUtils::GapType::BetweenItems);

    Vector<LayoutUnit> itemMainAxisSizes(flexItems.size(), [&](size_t index) {
        return flexItems[index].outerMainSize(flexBaseAndHypotheticalMainSizeList[index].hypotheticalMainSize);
    });

    // One past the last item of each line, so the last entry is flexItems.size().
    auto lineBreaks = [&] -> Vector<size_t> {
        if (!m_constraints.isMultiline)
            return { flexItems.size() };
        if (m_constraints.isBalance)
            return balancedLineBreaks(itemMainAxisSizes.span(), mainAxisAvailableSpace, gapBetweenItems, m_constraints.minimumLineCount);
        // With nothing limiting the lines, every item fits on the first one.
        if (!mainAxisAvailableSpace)
            return { flexItems.size() };
        return greedyLineBreaks(itemMainAxisSizes.span(), *mainAxisAvailableSpace, gapBetweenItems);
    }();

    FlexLines flexLines;
    size_t lineStartIndex = 0;
    for (auto lineEndIndex : lineBreaks) {
        LayoutUnit sumHypotheticalMainSize;
        for (size_t index = lineStartIndex; index < lineEndIndex; ++index)
            sumHypotheticalMainSize += itemMainAxisSizes[index] + gapBetweenItems;

        // We added a gap after every item but there shouldn't be one after the last item, so subtract it here. Note
        // that the sum might be negative here due to negative margins in flex items.
        sumHypotheticalMainSize -= gapBetweenItems;

        flexLines.ranges.append({ lineStartIndex, lineEndIndex });
        flexLines.hypotheticalMainSizes.append(sumHypotheticalMainSize);
        lineStartIndex = lineEndIndex;
    }

    return flexLines;
}

FlexFormattingContext::SizeList FlexFormattingContext::computeMainSizeForFlexItems(FlexLayoutItems& flexItems, const FlexLines& flexLines, std::span<const FlexBaseAndHypotheticalMainSize> flexBaseAndHypotheticalMainSizeList)
{
    layoutState().setPhase(LayoutPhase::ResolvingFlexibleLengths);

    SizeList flexItemsMainSizeList(flexItems.size());
    for (size_t lineIndex = 0; lineIndex < flexLines.ranges.size(); ++lineIndex) {
        auto lineRange = flexLines.ranges[lineIndex];
        auto lineItems = flexItems.mutableSpan().subspan(lineRange.begin(), lineRange.distance());
        auto lineFlexBaseAndHypotheticalMainSizeList = flexBaseAndHypotheticalMainSizeList.subspan(lineRange.begin(), lineRange.distance());
        auto lineFlexItemsMainSizeList = flexItemsMainSizeList.mutableSpan().subspan(lineRange.begin(), lineRange.distance());
        auto flexContainerInnerMainSize = m_constraints.isColumnFlow ? flexFormattingUtils().columnInnerMainSize(flexLines.hypotheticalMainSizes[lineIndex]) : *m_constraints.definiteInnerMainSize;
        resolveFlexibleLengthsForLineItems(lineItems, lineFlexBaseAndHypotheticalMainSizeList, lineFlexItemsMainSizeList, flexContainerInnerMainSize);
    }
    return flexItemsMainSizeList;
}

void FlexFormattingContext::resolveFlexibleLengthsForLineItems(std::span<FlexLayoutItem> lineItems, std::span<const FlexBaseAndHypotheticalMainSize> lineFlexBaseAndHypotheticalMainSizeList, std::span<LayoutUnit> flexItemsMainSizeList, LayoutUnit flexContainerInnerMainSize)
{
    auto nonFrozenSet = BitVector { lineItems.size() };
    auto availableMainSpaceForLineContent = availableSpaceExcludingGaps(flexContainerInnerMainSize, lineItems.size(), FlexFormattingUtils::GapType::BetweenItems);

    // 9.7 (1) Determine the used flex factor: if the summed outer hypothetical main sizes are less than the flex
    // container's inner main size, use the flex grow factor for the rest of the algorithm, otherwise flex shrink.
    auto shouldUseFlexGrowFactor = [&] {
        auto hypotheticalOuterMainSizes = LayoutUnit { };
        for (size_t index = 0; index < lineItems.size(); ++index)
            hypotheticalOuterMainSizes += lineItems[index].outerMainSize(lineFlexBaseAndHypotheticalMainSizeList[index].hypotheticalMainSize);
        return hypotheticalOuterMainSizes < availableMainSpaceForLineContent;
    }();

    // 9.7 (2) Size inflexible items: freeze, at its hypothetical main size, any item with a flex factor of zero, and
    // -- when growing -- any item whose flex base size is greater than its hypothetical main size, or -- when
    // shrinking -- smaller than it.
    for (size_t index = 0; index < lineItems.size(); ++index) {
        auto& sizing = lineFlexBaseAndHypotheticalMainSizeList[index];
        auto shouldFreeze = [&] {
            if (!lineItems[index].style().flexGrow().value && !lineItems[index].style().flexShrink().value)
                return true;
            if (shouldUseFlexGrowFactor && sizing.flexBase > sizing.hypotheticalMainSize)
                return true;
            if (!shouldUseFlexGrowFactor && sizing.flexBase < sizing.hypotheticalMainSize)
                return true;
            return false;
        };
        if (shouldFreeze()) {
            flexItemsMainSizeList[index] = sizing.hypotheticalMainSize;
            continue;
        }
        nonFrozenSet.quickSet(index);
    }

    if (nonFrozenSet.isEmpty())
        return;

    // 9.7 (3) Calculate the initial free space: the container's inner main size minus the summed outer sizes of its
    // items, using the outer target main size for frozen items and the outer flex base size for the rest.
    auto computedFreeSpace = [&] {
        auto lineContentMainSize = LayoutUnit { };
        for (size_t index = 0; index < lineItems.size(); ++index)
            lineContentMainSize += lineItems[index].outerMainSize(nonFrozenSet.quickGet(index) ? lineFlexBaseAndHypotheticalMainSizeList[index].flexBase : flexItemsMainSizeList[index]);
        return availableMainSpaceForLineContent - lineContentMainSize;
    };
    auto initialFreeSpace = computedFreeSpace();

    Vector<size_t> minimumViolationList;
    Vector<size_t> maximumViolationList;
    auto minimumMainSizes = Vector<std::optional<LayoutUnit>, 4>(lineItems.size(), [&](size_t index) {
        return lineFlexBaseAndHypotheticalMainSizeList[index].minMaxMainSizes.minimum;
    });

    // 9.7 (4) Loop: while unfrozen items remain, distribute the remaining free space over them by their flex factors,
    // clamp each to its used min and max main sizes, and freeze the items whose clamp introduced a violation.
    while (true) {
        if (nonFrozenSet.isEmpty())
            break;

        auto remainingFreeSpace = computedFreeSpace();

        // If the unfrozen items' flex factors sum to less than one, multiply the initial free space by that sum and
        // use it as the remaining free space when its magnitude is smaller.
        auto totalFlexFactor = 0.0;
        for (auto index : nonFrozenSet)
            totalFlexFactor += shouldUseFlexGrowFactor ? lineItems[index].style().flexGrow().value : lineItems[index].style().flexShrink().value;
        if (totalFlexFactor < 1) {
            LayoutUnit fractional(initialFreeSpace * totalFlexFactor);
            if (fractional.abs() < remainingFreeSpace.abs())
                remainingFreeSpace = fractional;
        }

        // Distribute the free space proportional to the flex factors (weighting the shrink factor by the flex base
        // size). Rounding each item's share on its own can make the shares add up to more or less than the free space
        // (seven flex-grow: 1 items in 55px each round 7.857px up to 7.859375px and overflow by 1/64px), so round the
        // running total of the shares the way RenderBox layout does and give each item the difference.
        auto usedTotalFlexFactor = 0.0;
        for (auto index : nonFrozenSet)
            usedTotalFlexFactor += shouldUseFlexGrowFactor ? lineItems[index].style().flexGrow().value : lineItems[index].style().flexShrink().value * lineFlexBaseAndHypotheticalMainSizeList[index].flexBase;
        double accumulatedExtraSpace = 0;
        auto distributedExtraSpace = LayoutUnit { };
        for (auto index : nonFrozenSet) {
            auto& flexItemStyle = lineItems[index].style();
            double extraSpace = 0;
            if (remainingFreeSpace > 0 && shouldUseFlexGrowFactor && usedTotalFlexFactor > 0 && std::isfinite(usedTotalFlexFactor))
                extraSpace = remainingFreeSpace * (flexItemStyle.flexGrow().value / usedTotalFlexFactor);
            else if (remainingFreeSpace < 0 && !shouldUseFlexGrowFactor && usedTotalFlexFactor > 0 && std::isfinite(usedTotalFlexFactor) && !flexItemStyle.flexShrink().isZero())
                extraSpace = remainingFreeSpace * flexItemStyle.flexShrink().value * lineFlexBaseAndHypotheticalMainSizeList[index].flexBase / usedTotalFlexFactor;
            auto flexItemSize = lineFlexBaseAndHypotheticalMainSizeList[index].flexBase;
            if (std::isfinite(extraSpace)) {
                accumulatedExtraSpace += extraSpace;
                auto roundedAccumulatedExtraSpace = LayoutUnit::fromFloatRound(accumulatedExtraSpace);
                flexItemSize += roundedAccumulatedExtraSpace - distributedExtraSpace;
                distributedExtraSpace = roundedAccumulatedExtraSpace;
            }
            flexItemsMainSizeList[index] = flexItemSize;
        }

        // Fix min/max violations: clamp each unfrozen item by its used min and max main sizes; a size made larger is
        // a min violation, made smaller a max violation.
        auto totalViolation = LayoutUnit { };
        minimumViolationList.shrink(0);
        maximumViolationList.shrink(0);
        for (auto index : nonFrozenSet) {
            auto unclampedMainSize = flexItemsMainSizeList[index];
            auto& sizing = lineFlexBaseAndHypotheticalMainSizeList[index];
            auto& minimum = minimumMainSizes[index];
            if (!minimum && unclampedMainSize < sizing.hypotheticalMainSize) {
                ASSERT(layoutState().phase() == LayoutPhase::ResolvingFlexibleLengths);
                minimum = computeContentBasedMinMainSize(lineItems[index], sizing.minMaxMainSizes.maximum);
                ASSERT(*minimum <= sizing.hypotheticalMainSize);
            }
            auto clampedMainSize = constrainSizeByMinMax(unclampedMainSize, { minimum.value_or(0_lu), sizing.minMaxMainSizes.maximum });
            ASSERT(clampedMainSize >= 0);
            totalViolation += clampedMainSize - unclampedMainSize;
            if (clampedMainSize < unclampedMainSize)
                maximumViolationList.append(index);
            else if (clampedMainSize > unclampedMainSize)
                minimumViolationList.append(index);
            flexItemsMainSizeList[index] = clampedMainSize;
        }

        // Freeze over-flexed items: zero total violation freezes all remaining items, a positive one freezes the min
        // violations, a negative one the max violations.
        if (!totalViolation)
            nonFrozenSet.clearAll();
        else if (totalViolation > 0) {
            for (auto index : minimumViolationList)
                nonFrozenSet.quickClear(index);
        } else {
            for (auto index : maximumViolationList)
                nonFrozenSet.quickClear(index);
        }
    }
}

LayoutUnit FlexFormattingContext::availableSpaceExcludingGaps(LayoutUnit availableSpace, size_t numberOfItemsOrLines, FlexFormattingUtils::GapType gapType) const
{
    ASSERT(numberOfItemsOrLines);
    return availableSpace - (numberOfItemsOrLines - 1) * flexFormattingUtils().computeGap(gapType);
}

LayoutUnit FlexFormattingContext::remainingFreeSpaceForLine(std::span<const FlexLayoutItem> lineItems, std::span<const LayoutUnit> lineFlexItemsMainSizeList, LayoutUnit containerMainInnerSize) const
{
    // The space available to the line's items (its inner main size less inter-item gaps) minus their used outer main sizes.
    auto remainingFreeSpace = availableSpaceExcludingGaps(containerMainInnerSize, lineItems.size(), FlexFormattingUtils::GapType::BetweenItems);
    for (size_t index = 0; index < lineItems.size(); ++index)
        remainingFreeSpace -= lineItems[index].outerMainSize(lineFlexItemsMainSizeList[index]);
    return remainingFreeSpace;
}

void FlexFormattingContext::distributeMainAxisFreeSpaceForMultilineColumnIfNeeded(const FlexLines& flexLines, FlexLayoutItems& flexItems, std::span<const FlexBaseAndHypotheticalMainSize> flexBaseAndHypotheticalMainSizeList, SizeList& flexItemsMainSizeList, PositionList& flexItemsPositionList, const LinesCrossPositionList& flexLinesCrossPositionList, LayoutUnit containerMainBlockContentExtent)
{
    // In multi-line column flex, the container's main size (height) is only known
    // after all lines are laid out. Lines whose items had flex-grow may not have
    // received enough space because the container height wasn't final during the
    // per-line pass. Re-resolve and relayout those lines now.
    if (!m_constraints.isMultiline || !m_constraints.isColumnFlow)
        return;

    auto containerMainInnerSize = containerMainBlockContentExtent;
    for (size_t lineIndex = 0; lineIndex < flexLines.ranges.size(); ++lineIndex) {
        auto lineRange = flexLines.ranges[lineIndex];
        auto lineItems = flexItems.mutableSpan().subspan(lineRange.begin(), lineRange.distance());
        auto lineFlexBaseAndHypotheticalMainSizeList = flexBaseAndHypotheticalMainSizeList.subspan(lineRange.begin(), lineRange.distance());
        auto lineFlexItemsMainSizeList = flexItemsMainSizeList.mutableSpan().subspan(lineRange.begin(), lineRange.distance());
        auto linePositions = flexItemsPositionList.mutableSpan().subspan(lineRange.begin(), lineRange.distance());

        if (remainingFreeSpaceForLine(lineItems, lineFlexItemsMainSizeList, containerMainInnerSize) <= 0)
            continue;

        resolveFlexibleLengthsForLineItems(lineItems, lineFlexBaseAndHypotheticalMainSizeList, lineFlexItemsMainSizeList, containerMainInnerSize);

        auto remainingFreeSpace = remainingFreeSpaceForLine(lineItems, lineFlexItemsMainSizeList, containerMainInnerSize);
        layoutFlexItemsWithMainSizes(lineItems, lineFlexItemsMainSizeList);
        placeFlexItems(flexLinesCrossPositionList[lineIndex], lineItems, linePositions, remainingFreeSpace);
    }
}

void FlexFormattingContext::layoutFlexItems(FlexLayoutItems& flexItems, std::span<const LayoutUnit> flexItemsMainSizeList)
{
    // The MainAxisItemSizing phase begins and ends here: every item is laid out at its resolved main size, so only the items' main-axis sizes are final at this point.
    layoutState().setPhase(LayoutPhase::MainAxisItemSizing);
    layoutFlexItemsWithMainSizes(flexItems.mutableSpan(), flexItemsMainSizeList);
}

void FlexFormattingContext::layoutFlexItemsWithMainSizes(std::span<FlexLayoutItem> flexLayoutItems, std::span<const LayoutUnit> flexItemsMainSizeList)
{
    for (size_t index = 0; index < flexLayoutItems.size(); ++index)
        integrationUtils().layoutFlexItemWithMainSize(flexLayoutItems[index], flexItemsMainSizeList[index]);
}

FlexFormattingContext::SizeList FlexFormattingContext::hypotheticalCrossSizeForFlexItems(const FlexLayoutItems& flexItems)
{
    layoutState().setPhase(LayoutPhase::CrossSizing);

    // 9.4. (#7) The hypothetical cross size of each item is the cross size it would have at its used main size.
    SizeList flexItemsHypotheticalCrossSizeList(flexItems.size());
    for (size_t flexItemIndex = 0; flexItemIndex < flexItems.size(); ++flexItemIndex) {
        auto& flexItem = flexItems[flexItemIndex];
        auto crossAxisIntrinsicExtentForFlexItem = flexItem.mainAxisIsInlineAxis
            ? integrationUtils().flexItemIntrinsicLogicalHeight(flexItem, flexFormattingUtils().needToStretchFlexItemLogicalHeight(flexItem))
            : integrationUtils().flexItemIntrinsicLogicalWidth(flexItem, flexItemCrossSizeIsDefinite(flexItem, flexItem.style().logicalWidth()));
        flexItemsHypotheticalCrossSizeList[flexItemIndex] = crossAxisIntrinsicExtentForFlexItem;
    }
    return flexItemsHypotheticalCrossSizeList;
}

FlexFormattingContext::LinesCrossSizeList FlexFormattingContext::crossSizeForFlexLines(const FlexLines& flexLines, const FlexLayoutItems& flexItems, const SizeList& flexItemsHypotheticalCrossSizeList)
{
    // 9.4. (#8) The used cross size of each flex line is the largest of: the summed baseline ascent and descent of
    // its baseline-aligned items, the largest outer hypothetical cross size of the remaining items, and zero. (The
    // single-line container with a definite cross size uses the inner cross size; the caller applies that.)
    LinesCrossSizeList flexLinesCrossSizeList(flexLines.ranges.size());
    for (size_t lineIndex = 0; lineIndex < flexLines.ranges.size(); ++lineIndex) {
        auto lineRange = flexLines.ranges[lineIndex];

        LayoutUnit maxFlexItemCrossAxisExtent;
        // 'baseline' and 'last baseline' items are separate baseline-sharing groups, so each contributes its own
        // max ascent plus its own max descent -- one group's descent must not be added to the other group's ascent.
        LayoutUnit maxAscent;
        LayoutUnit maxDescent = LayoutUnit::min();
        LayoutUnit lastBaselineMaxAscent;
        LayoutUnit lastBaselineMaxDescent = LayoutUnit::min();
        for (auto flexItemIndex = lineRange.begin(); flexItemIndex < lineRange.end(); ++flexItemIndex) {
            auto& flexLayoutItem = flexItems[flexItemIndex];

            LayoutUnit flexItemCrossAxisMarginBoxExtent;
            if (flexFormattingUtils().participatesInBaselineAlignment(flexLayoutItem)) {
                auto alignment = flexFormattingUtils().alignmentForFlexItem(flexLayoutItem);
                LayoutUnit ascent = flexFormattingUtils().marginBoxAscentForFlexItem(flexLayoutItem, flexFormattingUtils().crossAxisExtentForFlexItem(flexLayoutItem));
                LayoutUnit descent = (flexFormattingUtils().crossAxisMarginExtentForFlexItem(flexLayoutItem) + flexFormattingUtils().crossAxisExtentForFlexItem(flexLayoutItem)) - ascent;
                if (alignment == ItemPosition::Baseline) {
                    maxAscent = std::max(maxAscent, ascent);
                    maxDescent = std::max(maxDescent, descent);
                    flexItemCrossAxisMarginBoxExtent = maxAscent + maxDescent;
                } else {
                    lastBaselineMaxAscent = std::max(lastBaselineMaxAscent, ascent);
                    lastBaselineMaxDescent = std::max(lastBaselineMaxDescent, descent);
                    flexItemCrossAxisMarginBoxExtent = lastBaselineMaxAscent + lastBaselineMaxDescent;
                }
            } else
                flexItemCrossAxisMarginBoxExtent = flexItemsHypotheticalCrossSizeList[flexItemIndex] + flexFormattingUtils().crossAxisMarginExtentForFlexItem(flexLayoutItem);

            maxFlexItemCrossAxisExtent = std::max(maxFlexItemCrossAxisExtent, flexItemCrossAxisMarginBoxExtent);
        }
        flexLinesCrossSizeList[lineIndex] = maxFlexItemCrossAxisExtent;
    }
    return flexLinesCrossSizeList;
}

FlexFormattingContext::LinesCrossPositionList FlexFormattingContext::computeFlexLineCrossPositions(const FlexLines& flexLines, const LinesCrossSizeList& flexLinesCrossSizeList, LayoutUnit& flexContentBlockExtent)
{
    // Stack the flex lines along the cross axis, recording each line's position, and return the flex content's
    // block-axis extent (line cross sizes + inter-line gaps + cross-axis scrollbar). RenderFlexibleBox resolves
    // this into the container's logical height in updateFlexContainerLogicalHeight. Column flow's block axis is
    // its main axis, sized later while placing the items, so nothing is returned there.
    LinesCrossPositionList flexLinesCrossPositionList(flexLines.ranges.size());
    auto contentStart = m_constraints.flowAwareBorderAndPaddingBefore;
    auto crossAxisOffset = contentStart;
    for (size_t lineIndex = 0; lineIndex < flexLines.ranges.size(); ++lineIndex) {
        flexLinesCrossPositionList[lineIndex] = crossAxisOffset;
        crossAxisOffset += flexLinesCrossSizeList[lineIndex];
    }
    if (m_constraints.isColumnFlow)
        return flexLinesCrossPositionList;

    auto totalGapBetweenLines = flexLines.ranges.size() > 1 ? flexFormattingUtils().computeGap(FlexFormattingUtils::GapType::BetweenLines) * (flexLines.ranges.size() - 1) : 0_lu;
    flexContentBlockExtent = (crossAxisOffset - contentStart) + totalGapBetweenLines + m_constraints.crossAxisScrollbarExtent;
    return flexLinesCrossPositionList;
}

FlexFormattingContext::PositionList FlexFormattingContext::handleMainAxisAlignment(const FlexLines& flexLines, FlexLayoutItems& flexItems, const SizeList& flexItemsMainSizeList, const LinesCrossPositionList& flexLinesCrossPositionList, LayoutUnit& columnMainContentExtent)
{
    layoutState().setPhase(LayoutPhase::MainAxisAlignment);

    PositionList flexItemsPositionList(flexItems.size());
    columnMainContentExtent = 0_lu;
    for (size_t lineIndex = 0; lineIndex < flexLines.ranges.size(); ++lineIndex) {
        auto lineRange = flexLines.ranges[lineIndex];
        auto containerMainInnerSize = m_constraints.isColumnFlow ? flexFormattingUtils().columnInnerMainSize(flexLines.hypotheticalMainSizes[lineIndex]) : *m_constraints.definiteInnerMainSize;

        auto lineItems = flexItems.mutableSpan().subspan(lineRange.begin(), lineRange.distance());
        auto linePositions = flexItemsPositionList.mutableSpan().subspan(lineRange.begin(), lineRange.distance());
        // The 0..1 flex-factor adjustment means we recompute the remaining free space here rather than trust the resolve step's leftover.
        auto remainingFreeSpace = remainingFreeSpaceForLine(lineItems, flexItemsMainSizeList.span().subspan(lineRange.begin(), lineRange.distance()), containerMainInnerSize);
        auto mainContentExtent = placeFlexItems(flexLinesCrossPositionList[lineIndex], lineItems, linePositions, remainingFreeSpace);
        columnMainContentExtent = std::max(columnMainContentExtent, mainContentExtent);
    }
    return flexItemsPositionList;
}

FlexFormattingContext::SizeList FlexFormattingContext::computeCrossSizeForFlexItems(const FlexLines& flexLines, FlexLayoutItems& flexItems, const LinesCrossSizeList& flexLinesCrossSizeList, LayoutUnit crossContentExtent)
{
    layoutState().setPhase(LayoutPhase::CrossAxisItemSizing);
    // Stretching items to their line's cross size relays them out, so both their main and cross sizes become final.
    SizeList flexItemsCrossSizeList(flexItems.size());
    for (size_t lineIndex = 0; lineIndex < flexLines.ranges.size(); ++lineIndex) {
        auto lineRange = flexLines.ranges[lineIndex];
        for (auto flexItemIndex = lineRange.begin(); flexItemIndex < lineRange.end(); ++flexItemIndex) {
            auto& flexLayoutItem = flexItems[flexItemIndex];
            // If a flex item has align-self: stretch, its computed cross size property is auto, and neither of its cross-axis margins are auto, the used outer cross size is the used cross size
            // of its flex line, clamped according to the item's used min and max cross sizes. Otherwise, the used cross size is the item's hypothetical cross size.
            if (flexFormattingUtils().alignmentForFlexItem(flexLayoutItem) == ItemPosition::Stretch && !flexFormattingUtils().hasAutoMarginsInCrossAxis(flexLayoutItem))
                flexItemsCrossSizeList[flexItemIndex] = applyStretchAlignmentToFlexItem(flexLayoutItem, flexLinesCrossSizeList[lineIndex], crossContentExtent);
            else
                flexItemsCrossSizeList[flexItemIndex] = flexFormattingUtils().crossAxisExtentForFlexItem(flexLayoutItem);
        }
    }
    return flexItemsCrossSizeList;
}

void FlexFormattingContext::handleCrossAxisAlignmentForFlexLines(const FlexLines& flexLines, PositionList& flexItemsPositionList, LinesCrossPositionList& flexLinesCrossPositionList, LinesCrossSizeList& flexLinesCrossSizeList, LayoutUnit crossContentExtent)
{
    // 9.6. (#16) Align the flex lines within the flex container per align-content, and (#9) grow the lines to fill
    // the container for align-content: stretch. A single-line container has nothing to align.
    if (!m_constraints.isMultiline)
        return;

    auto alignedContent = UsedStyle { m_flexBox, m_constraints.style }.alignContent();
    auto position = alignedContent.position();
    auto distribution = alignedContent.distribution();
    auto safety = alignedContent.overflow();

    bool isWrapReverse = m_constraints.isWrapReverse;

    auto gapBetweenLines = flexFormattingUtils().computeGap(FlexFormattingUtils::GapType::BetweenLines);
    if (position == ContentPosition::FlexStart && !gapBetweenLines && safety != OverflowAlignment::Safe && !isWrapReverse)
        return;

    size_t numLines = flexLines.ranges.size();
    LayoutUnit availableCrossAxisSpace = availableSpaceExcludingGaps(crossContentExtent, numLines, FlexFormattingUtils::GapType::BetweenLines);
    for (size_t i = 0; i < numLines; ++i)
        availableCrossAxisSpace -= flexLinesCrossSizeList[i];

    m_result.alignContentStartOverflow = FlexFormattingUtils::contentAlignmentStartOverflow(availableCrossAxisSpace, position, distribution, safety, isWrapReverse);
    LayoutUnit lineOffset = FlexFormattingUtils::initialContentAlignmentOffset(availableCrossAxisSpace, position, distribution, safety, numLines, isWrapReverse);
    for (unsigned lineNumber = 0; lineNumber < numLines; ++lineNumber) {
        flexLinesCrossPositionList[lineNumber] += lineOffset;
        // Fold this line's align-content offset into each of its items' cross-axis position.
        auto lineRange = flexLines.ranges[lineNumber];
        for (auto flexItemIndex = lineRange.begin(); flexItemIndex < lineRange.end(); ++flexItemIndex)
            flexItemsPositionList[flexItemIndex].move(0_lu, lineOffset);

        if (distribution == ContentDistribution::Stretch && availableCrossAxisSpace > 0)
            flexLinesCrossSizeList[lineNumber] += FlexFormattingUtils::evenlyDistributedFreeSpace(availableCrossAxisSpace, numLines, lineNumber);

        if (lineNumber + 1 < numLines)
            lineOffset += FlexFormattingUtils::alignContentSpaceBetweenFlexItems(availableCrossAxisSpace, distribution, numLines, lineNumber) + gapBetweenLines;
    }
}

void FlexFormattingContext::handleCrossAxisAlignmentForFlexItems(const FlexLines& flexLines, FlexLayoutItems& flexItems, const SizeList& flexItemsCrossSizeList, const LinesCrossSizeList& flexLinesCrossSizeList, PositionList& flexItemsPositionList)
{
    layoutState().setPhase(LayoutPhase::CrossAxisAlignment);
    // 9.6. (#13, #14) For each item resolve its cross-axis auto margins, then -- when neither cross-axis margin is
    // auto -- align it within its line per align-self (baseline-aligned items go through performBaselineAlignment).
    Vector<LayoutUnit> flexItemsCrossOffsetList(flexItems.size());
    for (size_t lineIndex = 0; lineIndex < flexLines.ranges.size(); ++lineIndex) {
        auto lineRange = flexLines.ranges[lineIndex];
        LayoutUnit lineCrossAxisExtent = flexLinesCrossSizeList[lineIndex];

        performBaselineAlignment(lineRange, flexItems, flexItemsCrossOffsetList, flexItemsCrossSizeList, lineCrossAxisExtent);

        for (auto flexItemIndex = lineRange.begin(); flexItemIndex < lineRange.end(); ++flexItemIndex) {
            auto& flexLayoutItem = flexItems[flexItemIndex];

            auto safety = flexFormattingUtils().overflowAlignmentForFlexItem(flexLayoutItem);
            auto position = flexFormattingUtils().alignmentForFlexItem(flexLayoutItem);
            // updateAutoMarginsInCrossAxis only changes the item's margins when it returns true, so this space still
            // holds for the self-alignment below.
            auto availableSpace = flexFormattingUtils().availableAlignmentSpaceForFlexItem(lineCrossAxisExtent, flexLayoutItem, flexItemsCrossSizeList[flexItemIndex]);
            if (integrationUtils().updateAutoMarginsInCrossAxis(flexLayoutItem, flexItemsCrossOffsetList[flexItemIndex], std::max(0_lu, availableSpace)) || position == ItemPosition::Baseline || position == ItemPosition::LastBaseline)
                continue;

            if (availableSpace < 0 && safety == OverflowAlignment::Safe)
                position = ItemPosition::FlexStart; // See Start == FlexStart assumption in flexFormattingUtils().alignmentForFlexItem().
            LayoutUnit offset = FlexFormattingUtils::alignmentOffset(availableSpace, position, { }, { }, m_constraints.isWrapReverse);
            flexItemsCrossOffsetList[flexItemIndex] += offset;
        }
    }
    // Fold each item's cross-axis alignment offset (align-self / auto-margin / baseline) into its position.
    for (size_t flexItemIndex = 0; flexItemIndex < flexItems.size(); ++flexItemIndex)
        flexItemsPositionList[flexItemIndex].move(0_lu, flexItemsCrossOffsetList[flexItemIndex]);
}

void FlexFormattingContext::performBaselineAlignment(WTF::Range<size_t> lineRange, FlexLayoutItems& flexItems, Vector<LayoutUnit>& flexItemsCrossOffsetList, const SizeList& flexItemsCrossSizeList, LayoutUnit lineCrossAxisExtent)
{
    // 9.6. (#14) Align each baseline-aligned item (align-self: baseline / last baseline) so its baseline sits on
    // its baseline-sharing group's shared baseline within the flex line.
    bool containerHasWrapReverse = m_constraints.isWrapReverse;
    auto alignmentContextAxis = m_constraints.style->isRowFlexDirection() ? LogicalBoxAxis::Inline : LogicalBoxAxis::Block;

    auto flexItemWritingModeForBaselineAlignment = [&](const FlexLayoutItem& flexLayoutItem) {
        if (flexLayoutItem.mainAxisIsInlineAxis)
            return flexLayoutItem.style().writingMode();

        return BaselineAlignment::usedWritingModeForBaselineAlignment(alignmentContextAxis, m_constraints.style->writingMode(), flexLayoutItem.style().writingMode());
    };

    auto shouldAdjustItemTowardsCrossAxisEnd = [&](const FlowDirection& flexItemBlockFlowDirection, ItemPosition alignment) {
        ASSERT(alignment == ItemPosition::Baseline || alignment == ItemPosition::LastBaseline);

        // The direction in which we are aligning (i.e. direction of the cross axis) must be parallel with the direction of the flex item's used writing mode
        ASSERT_IMPLIES(m_constraints.crossAxisDirection == RenderFlexibleBox::Direction::TopToBottom || m_constraints.crossAxisDirection == RenderFlexibleBox::Direction::BottomToTop, flexItemBlockFlowDirection == RenderFlexibleBox::Direction::TopToBottom || flexItemBlockFlowDirection == RenderFlexibleBox::Direction::BottomToTop);
        ASSERT_IMPLIES(m_constraints.crossAxisDirection == RenderFlexibleBox::Direction::LeftToRight || m_constraints.crossAxisDirection == RenderFlexibleBox::Direction::RightToLeft, flexItemBlockFlowDirection == RenderFlexibleBox::Direction::LeftToRight || flexItemBlockFlowDirection == RenderFlexibleBox::Direction::RightToLeft);

        // For first baseline aligned items, if its block direction is the opposite of
        // the cross axis direction, then that means its fallback alignment (safe self-start)
        // is in the direction of the end of the cross axis
        //
        // For last baseline aligned items, if its block direction is in the same direction as
        // the cross axis direction, then that means its fallback alignment (safe self-end) is
        // in the direction of the end of the cross axis
        if (alignment == ItemPosition::Baseline)
            return m_constraints.crossAxisDirection != flexItemBlockFlowDirection;
        return m_constraints.crossAxisDirection == flexItemBlockFlowDirection;
    };

    // Build the baseline sharing groups for this line: first- and last-baseline items whose cross-axis margins are both non-auto.
    std::optional<BaselineAlignmentState> baselineAlignmentState;
    BaselineSharingGroups baselineSharingGroups;
    for (auto itemIndex = lineRange.begin(); itemIndex < lineRange.end(); ++itemIndex) {
        auto& flexLayoutItem = flexItems[itemIndex];
        if (!flexFormattingUtils().participatesInBaselineAlignment(flexLayoutItem))
            continue;
        auto alignment = flexFormattingUtils().alignmentForFlexItem(flexLayoutItem);
        if (!baselineAlignmentState)
            baselineAlignmentState = BaselineAlignmentState { alignmentContextAxis, m_constraints.style->writingMode() };
        auto baselineSharingGroupIndex = baselineAlignmentState->sharedGroupIndex(flexLayoutItem.style().writingMode(), alignment);
        if (baselineSharingGroupIndex == baselineSharingGroups.size())
            baselineSharingGroups.append({ });
        auto& group = baselineSharingGroups[baselineSharingGroupIndex];
        auto marginBoxAscent = flexFormattingUtils().marginBoxAscentForFlexItem(flexLayoutItem, flexItemsCrossSizeList[itemIndex]);
        group.maxAscent = std::max(group.maxAscent, marginBoxAscent);
        group.items.append({ itemIndex, alignment, marginBoxAscent });
    }

    for (auto& baselineSharingGroup : baselineSharingGroups) {
        LayoutUnit minMarginAfterBaseline = LayoutUnit::max();
        for (auto& item : baselineSharingGroup.items) {
            auto availableSpace = flexFormattingUtils().availableAlignmentSpaceForFlexItem(lineCrossAxisExtent, flexItems[item.index], flexItemsCrossSizeList[item.index]);
            auto offset = FlexFormattingUtils::alignmentOffset(availableSpace, item.alignment, item.marginBoxAscent, baselineSharingGroup.maxAscent, containerHasWrapReverse);
            flexItemsCrossOffsetList[item.index] += offset;

            item.shouldAdjustTowardsCrossAxisEnd = shouldAdjustItemTowardsCrossAxisEnd(flexItemWritingModeForBaselineAlignment(flexItems[item.index]).blockDirection(), item.alignment);
            if (item.shouldAdjustTowardsCrossAxisEnd)
                minMarginAfterBaseline = std::min(minMarginAfterBaseline, availableSpace - offset);
        }
        // css-align-3 9.3 part 3:
        // Position the aligned baseline-sharing group within the alignment container according to its
        // fallback alignment. The fallback alignment of a baseline-sharing group is the fallback alignment
        // of its items as resolved to physical directions.
        if (minMarginAfterBaseline) {
            for (auto& item : baselineSharingGroup.items) {
                if (item.shouldAdjustTowardsCrossAxisEnd)
                    flexItemsCrossOffsetList[item.index] += minMarginAfterBaseline;
            }
        }
    }
}

void FlexFormattingContext::computeFlexItemRects(const FlexLines& flexLines, FlexLayoutItems& flexItems, const PositionList& flexItemsPositionList, const LinesCrossPositionList& flexLinesCrossPositionList, const LinesCrossSizeList& flexLinesCrossSizeList, const SizeList& flexItemsCrossSizeList, LayoutUnit crossContentExtent, LayoutUnit crossExtent, LayoutUnit mainBorderBoxExtent)
{
    // 9.6. Turn each item's flow-relative position into its final physical location and write it to the renderer.
    // This is where reversed directions are resolved: the lines above are laid out forwards regardless, and the
    // flips pivot on the container's extents, which are only final by now.
    bool isRightToLeftColumn = !m_constraints.style->writingMode().isLogicalLeftInlineStart() && m_constraints.isColumnFlow;
    // A reversed row is flipped about the container's inline extent, which the constraints already carry.
    // isLeftToRightFlow covers both the writing mode's own reversal and row-reverse for that axis.
    bool shouldFlipMainAxis = !m_constraints.isColumnFlow && !m_constraints.isLeftToRightFlow;
    // column-reverse is flipped about the container's block extent, which is only final now. Note this is a
    // flex-direction reversal only: the writing mode's own block reversal is applied by the renderer
    // (RenderBox::blockStartRelativeToPhysical), and isLeftToRightFlow already moved the flow-aware start edge for it, so
    // mixing the two here would reverse a vertical-rl column twice.
    bool shouldFlipColumnReverse = m_constraints.style->flexDirection() == FlexDirection::ColumnReverse;
    auto columnReverseFlipEdge = mainBorderBoxExtent - m_constraints.mainAxisScrollbarExtent
        + m_constraints.flowAwareBorderAndPaddingStart - m_constraints.flowAwareBorderAndPaddingEnd;
    // The wrap-reverse flip measures each line's offset from the content box edge computeFlexLineCrossPositions stacked
    // the lines forwards from, which under wrap-reverse is css-flexbox's cross-end edge.
    auto crossAxisStartEdge = m_constraints.flowAwareBorderAndPaddingBefore;
    for (size_t lineIndex = 0; lineIndex < flexLines.ranges.size(); ++lineIndex) {
        auto lineRange = flexLines.ranges[lineIndex];
        for (auto flexItemIndex = lineRange.begin(); flexItemIndex < lineRange.end(); ++flexItemIndex) {
            auto location = flexItemsPositionList[flexItemIndex];
            if (shouldFlipMainAxis)
                location.setX(mainAxisFlippedOffsetForRow(flexItems[flexItemIndex], location.x()));
            if (shouldFlipColumnReverse) {
                // Flip the item's margin box, then step back over its leading margin to land on the border box.
                auto& flexLayoutItem = flexItems[flexItemIndex];
                auto marginStart = flexFormattingUtils().flowAwareMarginStartForFlexItem(flexLayoutItem);
                auto marginBoxEnd = flexFormattingUtils().mainAxisExtentForFlexItem(flexLayoutItem) + flexFormattingUtils().flowAwareMarginEndForFlexItem(flexLayoutItem);
                location.setX(columnReverseFlipEdge - (location.x() - marginStart) - marginBoxEnd);
            }
            if (m_constraints.isWrapReverse) {
                auto originalOffset = flexLinesCrossPositionList[lineIndex] - crossAxisStartEdge;
                location.move(0_lu, (crossContentExtent - originalOffset - flexLinesCrossSizeList[lineIndex]) - originalOffset);
            }
            if (isRightToLeftColumn) {
                // For vertical flows, setFlexItemGeometry will transpose x and
                // y, so using the y axis for a column cross axis extent is correct.
                location.setY(crossExtent - flexItemsCrossSizeList[flexItemIndex] - location.y());
                if (!m_constraints.style->writingMode().isHorizontal())
                    location.move(LayoutSize(0, -m_constraints.crossAxisScrollbarExtent));
            }
            integrationUtils().setFlexItemGeometry(flexItems[flexItemIndex], location, m_constraints.isHorizontalFlow);
        }
    }
}

LayoutUnit FlexFormattingContext::mainAxisFlippedOffsetForRow(const FlexLayoutItem& flexLayoutItem, LayoutUnit flowRelativeOffset) const
{
    ASSERT(!m_constraints.isColumnFlow);
    auto leadingScrollbarSize = m_constraints.style->writingMode().isInlineFlipped() && m_constraints.style->writingMode().isVertical() ? m_constraints.mainAxisScrollbarExtent : LayoutUnit();
    return m_constraints.mainAxisBorderBoxExtent - flowRelativeOffset - flexFormattingUtils().mainAxisExtentForFlexItem(flexLayoutItem) - leadingScrollbarSize;
}

LayoutUnit FlexFormattingContext::placeFlexItems(LayoutUnit crossAxisOffset, std::span<FlexLayoutItem> flexLayoutItems, std::span<LayoutPoint> positions, LayoutUnit availableFreeSpace)
{
    // 9.5. (#12) Position the items along the main axis: first give any positive free space to main-axis auto
    // margins, then place each item per justify-content (the initial offset plus the spacing between items).
    auto numberOfAutoMargins = numberOfAutoMarginsInMainAxis(flexLayoutItems, availableFreeSpace);
    auto freeSpaceForAutoMargins = numberOfAutoMargins ? std::exchange(availableFreeSpace, 0_lu) : 0_lu;
    unsigned autoMarginIndex = 0;
    auto resolvedJustifyContent = UsedStyle { m_flexBox, m_constraints.style }.justifyContent();
    auto justifyContentPosition = FlexFormattingUtils::resolveLeftRightAlignment(resolvedJustifyContent, m_constraints.style, m_constraints.isColumnOrRowReverse);
    auto distribution = resolvedJustifyContent.distribution();
    auto safety = resolvedJustifyContent.overflow();
    LayoutUnit mainAxisOffset = m_constraints.flowAwareBorderAndPaddingStart;
    mainAxisOffset += FlexFormattingUtils::initialContentAlignmentOffset(availableFreeSpace, justifyContentPosition, distribution, safety, flexLayoutItems.size(), m_constraints.isColumnOrRowReverse);
    if (m_constraints.style->flexDirection() == FlexDirection::RowReverse)
        mainAxisOffset += m_constraints.mainAxisScrollbarExtent;

    if (availableFreeSpace < 0) {
        LayoutUnit overflow = FlexFormattingUtils::contentAlignmentStartOverflow(availableFreeSpace, justifyContentPosition, distribution, safety, m_constraints.isColumnOrRowReverse);
        m_result.justifyContentStartOverflow = std::max(m_result.justifyContentStartOverflow, overflow);
    }

    auto gapBetweenItems = flexFormattingUtils().computeGap(FlexFormattingUtils::GapType::BetweenItems);
    for (size_t i = 0; i < flexLayoutItems.size(); ++i) {
        auto& flexLayoutItem = flexLayoutItems[i];
        autoMarginIndex += integrationUtils().updateAutoMarginsInMainAxis(flexLayoutItem, freeSpaceForAutoMargins, numberOfAutoMargins, autoMarginIndex);

        mainAxisOffset += flexFormattingUtils().flowAwareMarginStartForFlexItem(flexLayoutItem);

        LayoutUnit flexItemMainExtent = flexFormattingUtils().mainAxisExtentForFlexItem(flexLayoutItem);
        // Main-axis offsets are flow-relative here; computeFlexItemRects turns them into physical positions once
        // the container's main extent is final, applying the reversed-direction flip along with the cross-axis ones.
        positions[i] = LayoutPoint { mainAxisOffset, crossAxisOffset + flexFormattingUtils().flowAwareMarginBeforeForFlexItem(flexLayoutItem) };
        // Give the item a main-axis position before anything lays it out again. Cross-axis stretching relays the item out,
        // and content inside it reads its position back off the renderer.
        integrationUtils().setFlexItemGeometry(flexLayoutItem, { m_constraints.isColumnFlow || m_constraints.isLeftToRightFlow ? mainAxisOffset : mainAxisFlippedOffsetForRow(flexLayoutItem, mainAxisOffset), positions[i].y() }, m_constraints.isHorizontalFlow);
        mainAxisOffset += flexItemMainExtent + flexFormattingUtils().flowAwareMarginEndForFlexItem(flexLayoutItem);

        if (i != flexLayoutItems.size() - 1) {
            // The last item does not get extra space added.
            mainAxisOffset += FlexFormattingUtils::justifyContentSpaceBetweenFlexItems(availableFreeSpace, distribution, flexLayoutItems.size(), i) + gapBetweenItems;
        }

        // FIXME: Deal with pagination.
    }

    // For column flow, return the line's main-axis content extent (its main content size plus the cross-axis
    // scrollbar); handleMainAxisAlignment folds the largest line's extent into the container's logical height at the
    // 9.6 finalize instead of growing the container here. Row flow builds its block extent elsewhere, so return 0.
    if (!m_constraints.isColumnFlow)
        return { };

    return mainAxisOffset - m_constraints.flowAwareBorderAndPaddingStart + m_constraints.mainAxisScrollbarExtent;
}

void FlexFormattingContext::setFlexItemCountsForFirstAndLastLine(const FlexLines& flexLines)
{
    // Counted in the order the lines were collected, which is the order the flex item list is in: the caller indexes
    // that list by these counts, so they must not be flipped for wrap-reverse here. Mapping the visually-first and
    // -last line onto those slices is FlexLayout::flexItemForFirstBaseline's job.
    m_result.numberOfFlexItemsOnFirstLine = flexLines.ranges.first().distance();
    m_result.numberOfFlexItemsOnLastLine = flexLines.ranges.last().distance();
}

LayoutUnit FlexFormattingContext::flexBaseSizeForFlexItem(const FlexLayoutItem& flexLayoutItem)
{
    auto flexBasis = flexFormattingUtils().flexBasisForFlexItem(flexLayoutItem);
    if (flexBasis == flexFormattingUtils().preferredMainSizeLengthForFlexItem(flexLayoutItem).asFlexBasis())
        return computeFlexBaseSize(flexLayoutItem, flexBasis);

    auto flexBasisAsMainSize = LayoutIntegration::ScopedFlexBasisAsFlexItemMainSize { flexLayoutItem, flexBasis.tryPreferredSize().value_or(Style::PreferredSize { CSS::Keyword::MaxContent { } }) };

    // A calc-size() over an auto basis stands for the main size property, and a property whose used value depends on
    // the available space has to be resolved in that space rather than read off the item's max-content contribution.
    // The block axis lays the item out, which already does that.
    if (flexLayoutItem.mainAxisIsInlineAxis && flexBasis.isCalcSize() && flexBasis.isAuto()) {
        auto& mainSize = flexFormattingUtils().preferredMainSizeLengthForFlexItem(flexLayoutItem);
        if (mainSize.isFitContent() || mainSize.isStretch() || mainSize.isPercentOrCalculated()) {
            if (auto extent = integrationUtils().computeMainAxisExtentForFlexItem(flexLayoutItem, mainSize))
                return integrationUtils().resolveCalcSizeMainAxisExtentForFlexItem(flexLayoutItem, flexBasis.calcSize(), std::max(0_lu, *extent));
        }
    }

    auto flexBaseSize = computeFlexBaseSize(flexLayoutItem, flexBasis);

    // A `content` basis is not a value the item can be laid out with, so it is measured as max-content
    // and the calculation is applied to that here.
    if (flexBasis.isCalcSize() && flexBasis.isContent())
        return integrationUtils().resolveCalcSizeMainAxisExtentForFlexItem(flexLayoutItem, flexBasis.calcSize(), flexBaseSize);

    return flexBaseSize;
}

LayoutUnit FlexFormattingContext::computeFlexBaseSize(const FlexLayoutItem& flexLayoutItem, const Style::FlexBasis& flexBasis)
{
    // FIXME: While we are supposed to ignore min/max here, the cached block-axis size
    // (FlexItemContentCache::blockAxisSize) may hold a min/max-constrained size.
    auto blockAxisContentSize = ensureBlockAxisContentSizeForFlexItemIfNeeded(flexLayoutItem);

    // A. If the item has a definite used flex basis, that's the flex base size.
    if (integrationUtils().flexItemMainSizeIsDefinite(flexLayoutItem, flexBasis))
        return std::max(0_lu, integrationUtils().computeMainAxisExtentForFlexItem(flexLayoutItem, flexBasis).value());

    // B. If the flex item has a preferred aspect ratio, a used flex basis of content, and a definite cross size,
    // the flex base size is calculated from its used cross size and the flex item's aspect ratio.
    if (flexItemHasComputableAspectRatioAndCrossSizeIsConsideredDefinite(flexLayoutItem)) {
        auto& crossSizeLength = flexFormattingUtils().preferredCrossSizeLengthForFlexItem(flexLayoutItem);
        return adjustFlexItemSizeForAspectRatioCrossAxisMinAndMax(flexLayoutItem, computeMainSizeFromAspectRatioUsing(flexLayoutItem, crossSizeLength));
    }

    // FIXME: C. If the used flex basis is content or depends on its available space, and the flex container is being
    // sized under a min-content or max-content constraint, size the item under that constraint.
    // FIXME: D. If the used flex basis is content or depends on its available space, the available main size is
    // infinite, and the flex item's inline axis is parallel to the main axis, lay the item out using the rules for a
    // box in an orthogonal flow. The flex base size is the item's max-content main size.

    // E. Otherwise, size the item into the available space using its used flex basis in place of its main size,
    // treating a value of content as max-content. The flex base size is the item's resulting main size.
    if (!flexLayoutItem.mainAxisIsInlineAxis) {
        ASSERT(!flexLayoutItem.needsLayout());
        ASSERT(blockAxisContentSize);
        return blockAxisContentSize.value_or(0_lu);
    }

    return integrationUtils().maxContentMainAxisExtentForFlexItem(flexLayoutItem);
}

std::optional<LayoutUnit> FlexFormattingContext::ensureBlockAxisContentSizeForFlexItemIfNeeded(const FlexLayoutItem& flexLayoutItem)
{
    // Laying the item out, reusing the previously cached size, and caching the new one are all render-tree work, so FlexIntegrationUtils does them.
    auto flexBaseSizeNeedsBlockAxisContentSize = [&] {
        if (flexLayoutItem.mainAxisIsInlineAxis)
            return false;

        auto flexBasis = flexFormattingUtils().flexBasisForFlexItem(flexLayoutItem);
        auto& minSize = flexFormattingUtils().minMainSizeLengthForFlexItem(flexLayoutItem);
        auto& maxSize = flexFormattingUtils().maxMainSizeLengthForFlexItem(flexLayoutItem);
        // FIXME: we must run flexItemMainSizeIsDefinite() because it might end up calling computePercentageLogicalHeight()
        // which has some side effects like calling addPercentHeightDescendant() for example so it is not possible to skip
        // the call for example by moving it to the end of the conditional expression. This is error-prone and we should
        // refactor computePercentageLogicalHeight() at some point so that it only computes stuff without those side effects.
        if (!integrationUtils().flexItemMainSizeIsDefinite(flexLayoutItem, flexBasis) || minSize.isIntrinsic() || maxSize.isIntrinsic())
            return true;

        if (flexFormattingUtils().useContentBasedMinimumSize(flexLayoutItem))
            return true;

        return false;
    };

    if (flexBaseSizeNeedsBlockAxisContentSize())
        return integrationUtils().computeBlockAxisContentSizeForFlexItem(flexLayoutItem);
    return { };
}

FlexFormattingContext::MinMaxMainSizes FlexFormattingContext::minMaxMainSizesForFlexItem(const FlexLayoutItem& flexLayoutItem, LayoutUnit flexBase)
{
    auto maxExtent = computeUsedMaxMainSize(flexLayoutItem);
    auto resolvedMax = maxExtent.value_or(LayoutUnit::max());

    // min:auto with non-scrollable overflow resolves to the content-based minimum size (§ 4.5).
    auto& minSize = flexFormattingUtils().minMainSizeLengthForFlexItem(flexLayoutItem);
    if (flexFormattingUtils().useContentBasedMinimumSize(flexLayoutItem)) {
        if (!minSize.isCalcSize() && contentBasedMinMainSizeIsBoundedByFlexBase(flexLayoutItem, flexBase, maxExtent))
            return { std::nullopt, resolvedMax };
        auto contentBasedMinMainSize = computeContentBasedMinMainSize(flexLayoutItem, maxExtent);
        // The automatic minimum is what an auto basis on the minimum size stands for.
        if (minSize.isCalcSize())
            contentBasedMinMainSize = integrationUtils().resolveCalcSizeMainAxisExtentForFlexItem(flexLayoutItem, minSize.calcSize(), contentBasedMinMainSize);
        return { contentBasedMinMainSize, resolvedMax };
    }

    // "for main-axis scroll containers the automatic minimum size is zero, as usual."
    if (!minSize.isAuto() || minSize.isCalcSize())
        return { computeUsedNonAutoMinMainSize(flexLayoutItem, minSize), resolvedMax };

    return { 0_lu, resolvedMax };
}

// Keep in sync with computeFlexBaseSize() and computeContentBasedMinMainSize(): returns true only when
// the §4.5 content-based minimum is guaranteed <= min(flexBase, maxExtent) (capped by maxExtent, by a
// definite specified preferred main size, or min-content <= max-content for auto width with auto flex-basis).
bool FlexFormattingContext::contentBasedMinMainSizeIsBoundedByFlexBase(const FlexLayoutItem& flexLayoutItem, LayoutUnit flexBase, std::optional<LayoutUnit> maxExtent)
{
    if (m_constraints.isColumnFlow || !flexLayoutItem.mainAxisIsInlineAxis || flexLayoutItem.isReplaced() || FlexFormattingUtils::flexItemHasAspectRatio(flexLayoutItem) || flexBase < 0_lu || (maxExtent && *maxExtent < 0_lu))
        return false;

    if (maxExtent && flexBase >= *maxExtent)
        return true;

    auto& flexBasis = flexLayoutItem.style().flexBasis();
    bool hasAutoFlexBasis = flexBasis.isAuto() && !flexBasis.isCalcSize();

    auto& mainSize = flexFormattingUtils().preferredMainSizeLengthForFlexItem(flexLayoutItem);
    if (mainSize.isAuto() && !mainSize.isCalcSize())
        return hasAutoFlexBasis;

    if (!mainSize.isSpecified() || mainSize.isCalcSize() || !integrationUtils().flexItemMainSizeIsDefinite(flexLayoutItem, mainSize))
        return false;

    if (hasAutoFlexBasis)
        return true;

    auto resolvedMainSize = integrationUtils().computeMainAxisExtentForFlexItem(flexLayoutItem, mainSize);
    return resolvedMainSize && flexBase >= *resolvedMainSize;
}

std::optional<LayoutUnit> FlexFormattingContext::computeUsedMaxMainSize(const FlexLayoutItem& flexLayoutItem)
{
    auto& max = flexFormattingUtils().maxMainSizeLengthForFlexItem(flexLayoutItem);
    if (max.isSpecified() || max.isIntrinsicOrStretch())
        return integrationUtils().computeMainAxisExtentForFlexItem(flexLayoutItem, max);
    return { };
}

LayoutUnit FlexFormattingContext::computeUsedNonAutoMinMainSize(const FlexLayoutItem& flexLayoutItem, const Style::MinimumSize& min)
{
    // https://drafts.csswg.org/css-flexbox/#main-size-property
    // Resolves the used min main size for every case except min:auto. Three values
    // route here: a specified length/percentage, the stretch keyword, and intrinsic
    // keywords (min-content/max-content/fit-content). On the block axis the intrinsic
    // keywords resolve to the content height, which, unlike the content-based minimum
    // size, the max main size does not clamp.
    auto minExtent = integrationUtils().computeMainAxisExtentForFlexItem(flexLayoutItem, min).value_or(0_lu);

    // We must never return a min size smaller than the min preferred size for tables.
    if (flexLayoutItem.isTable() && flexLayoutItem.mainAxisIsInlineAxis)
        minExtent = std::max(minExtent, integrationUtils().minContentMainAxisExtentForFlexItem(flexLayoutItem));
    return minExtent;
}

LayoutUnit FlexFormattingContext::computeContentBasedMinMainSize(const FlexLayoutItem& flexLayoutItem, std::optional<LayoutUnit> maxExtent)
{
    // The content-based minimum size (https://drafts.csswg.org/css-flexbox/#min-size-auto): for a non-replaced item
    // the larger, and for a replaced item the smaller, of the content size suggestion and the transferred size
    // suggestion, capped by the specified size suggestion, and clamped by the definite maximum main size.
    // FIXME: If the min value is expected to be valid here, we need to come up with a non optional version of computeMainAxisExtentForFlexItem and
    // ensure it's valid through the virtual calls of computeSizingKeywordLogicalContentHeightUsing.
    LayoutUnit contentSize;
    auto& flexItemCrossSizeLength = flexFormattingUtils().preferredCrossSizeLengthForFlexItem(flexLayoutItem);

    // Content size suggestion: the min-content size in the main axis, clamped (when the item has a preferred
    // aspect ratio) through the aspect ratio. With a definite cross size, including a stretched one, a replaced
    // item's min-content size is that cross size converted through the aspect ratio.
    bool canComputeSizeThroughAspectRatio = flexItemHasComputableAspectRatioAndCrossSizeIsConsideredDefinite(flexLayoutItem);
    if (canComputeSizeThroughAspectRatio)
        contentSize = computeMainSizeFromAspectRatioUsing(flexLayoutItem, flexItemCrossSizeLength);

    if (!canComputeSizeThroughAspectRatio || !flexLayoutItem.isReplaced()) {
        auto minContentSize = integrationUtils().computeMainAxisExtentForFlexItem(flexLayoutItem, Style::MinimumSize { CSS::Keyword::MinContent { } }).value_or(0_lu);
        contentSize = std::max(contentSize, minContentSize);
    }

    if (FlexFormattingUtils::flexItemHasComputableAspectRatio(protect(flexLayoutItem.renderer)))
        contentSize = adjustFlexItemSizeForAspectRatioCrossAxisMinAndMax(flexLayoutItem, contentSize);

    contentSize = std::max(0_lu, contentSize);
    ASSERT(contentSize >= 0);
    contentSize = std::min(contentSize, maxExtent.value_or(contentSize));

    // Specified size suggestion: if the item's preferred main size is definite, cap the result by that size.
    auto& mainSize = flexFormattingUtils().preferredMainSizeLengthForFlexItem(flexLayoutItem);
    if (integrationUtils().flexItemMainSizeIsDefinite(flexLayoutItem, mainSize)) {
        auto resolvedMainSize = integrationUtils().computeMainAxisExtentForFlexItem(flexLayoutItem, mainSize).value_or(0);
        ASSERT(resolvedMainSize >= 0);
        auto specifiedSize = std::min(resolvedMainSize, maxExtent.value_or(resolvedMainSize));
        return std::min(specifiedSize, contentSize);
    }

    // Transferred size suggestion: a replaced item's definite cross size converted through its aspect ratio.
    if (flexLayoutItem.isReplaced() && flexItemHasComputableAspectRatioAndCrossSizeIsConsideredDefinite(flexLayoutItem)) {
        auto transferredSize = computeMainSizeFromAspectRatioUsing(flexLayoutItem, flexItemCrossSizeLength);
        transferredSize = adjustFlexItemSizeForAspectRatioCrossAxisMinAndMax(flexLayoutItem, transferredSize);
        return std::min(transferredSize, contentSize);
    }

    return contentSize;
}

// FIXME: computeMainSizeFromAspectRatioUsing may need to return an std::optional<LayoutUnit> in the future
// rather than returning indefinite sizes as 0/-1.
template<typename SizeType>
LayoutUnit FlexFormattingContext::computeMainSizeFromAspectRatioUsing(const FlexLayoutItem& flexLayoutItem, const SizeType& crossSizeLength) const
{
    CheckedRef style = flexLayoutItem.style();
    ASSERT(FlexFormattingUtils::flexItemHasAspectRatio(flexLayoutItem));
    auto flexItemCrossAxisBorderAndPadding = flexLayoutItem.crossAxisBorderAndPadding;

    // A stretch() is the size of the margin box, so its margins come off rather than box-sizing applying.
    auto stretchFunctionCrossSize = [&](std::optional<LayoutUnit> marginBoxCrossSize) -> std::optional<LayoutUnit> {
        if (!marginBoxCrossSize)
            return { };
        return integrationUtils().adjustBorderBoxCrossSizeForBoxSizing(flexLayoutItem, crossSizeLength, *marginBoxCrossSize);
    };

    // All paths return border-box cross size.
    auto crossSizeOptional = crossSizeLength.switchOnWithCalcSizeAsKeyword(
        [&](const SizeType::Fixed& fixedCrossSizeLength) -> std::optional<LayoutUnit> {
            auto value = LayoutUnit { fixedCrossSizeLength.resolveZoom(style->usedZoomForLength()) };
            if (style->boxSizing() == BoxSizing::ContentBox)
                value += flexItemCrossAxisBorderAndPadding;
            return value;
        },
        [&](const SizeType::Percentage& percentageCrossSizeLength) -> std::optional<LayoutUnit> {
            return flexLayoutItem.mainAxisIsInlineAxis
                ? integrationUtils().computePercentageLogicalHeightForFlexItem(flexLayoutItem, SizeType { percentageCrossSizeLength })
                : integrationUtils().adjustBorderBoxLogicalWidthForBoxSizing(flexLayoutItem, Style::evaluate<LayoutUnit>(percentageCrossSizeLength, m_constraints.crossAxisSizeForLengthResolution));
        },
        [&](const SizeType::Calc& calcCrossSizeLength) -> std::optional<LayoutUnit> {
            return flexLayoutItem.mainAxisIsInlineAxis
                ? integrationUtils().computePercentageLogicalHeightForFlexItem(flexLayoutItem, SizeType { calcCrossSizeLength })
                : integrationUtils().adjustBorderBoxLogicalWidthForBoxSizing(flexLayoutItem, Style::evaluate<LayoutUnit>(calcCrossSizeLength, m_constraints.crossAxisSizeForLengthResolution, style->usedZoomForLength()));
        },
        [&](const typename SizeType::StretchDimension& stretch) -> std::optional<LayoutUnit> {
            return stretchFunctionCrossSize(LayoutUnit { stretch->resolveZoom(style->usedZoomForLength()) });
        },
        [&](const typename SizeType::StretchPercentage& stretch) -> std::optional<LayoutUnit> {
            return stretchFunctionCrossSize(flexLayoutItem.mainAxisIsInlineAxis
                ? integrationUtils().computePercentageLogicalHeightForFlexItem(flexLayoutItem, crossSizeLength)
                : std::optional { Style::evaluate<LayoutUnit>(*stretch, m_constraints.crossAxisSizeForLengthResolution) });
        },
        [&](const typename SizeType::StretchCalc& stretch) -> std::optional<LayoutUnit> {
            return stretchFunctionCrossSize(flexLayoutItem.mainAxisIsInlineAxis
                ? integrationUtils().computePercentageLogicalHeightForFlexItem(flexLayoutItem, crossSizeLength)
                : std::optional { Style::evaluate<LayoutUnit>(*stretch, m_constraints.crossAxisSizeForLengthResolution, style->usedZoomForLength()) });
        },
        [&](const typename SizeType::CalcSize& calcSizeCrossSizeLength) -> std::optional<LayoutUnit> {
            return flexLayoutItem.mainAxisIsInlineAxis
                ? integrationUtils().computePercentageLogicalHeightForFlexItem(flexLayoutItem, SizeType { calcSizeCrossSizeLength })
                : integrationUtils().adjustBorderBoxLogicalWidthForBoxSizing(flexLayoutItem, Style::evaluate<LayoutUnit>(calcSizeCrossSizeLength, m_constraints.crossAxisSizeForLengthResolution, style->usedZoomForLength()));
        },
        [&](const CSS::Keyword::Auto&) -> std::optional<LayoutUnit> {
            ASSERT(flexFormattingUtils().hasDefiniteCrossSizeForFlexItem(flexLayoutItem));
            return flexFormattingUtils().innerCrossSizeForFlexItem(flexLayoutItem);
        },
        [&](const CSS::Keyword::Stretch&) -> std::optional<LayoutUnit> {
            // Resolve stretch against the flex container's cross-axis definite size.
            return flexFormattingUtils().innerCrossSizeForFlexItem(flexLayoutItem);
        },
        [&](const CSS::Keyword::WebkitFillAvailable&) -> std::optional<LayoutUnit> {
            return flexFormattingUtils().innerCrossSizeForFlexItem(flexLayoutItem);
        },
        [&](const auto&) -> std::optional<LayoutUnit> {
            ASSERT_NOT_REACHED();
            return { };
        }
    );
    if (!crossSizeOptional)
        return 0_lu;

    auto crossSize = *crossSizeOptional;
    auto preferredAspectRatio = flexFormattingUtils().preferredAspectRatioForFlexItem(flexLayoutItem);

    auto useCSSAspectRatio = style->aspectRatio().isRatio() || (style->aspectRatio().isAutoAndRatio() && flexLayoutItem.naturalSizeWithDefaultObjectSizeFallback().isEmpty());
    if (!useCSSAspectRatio || style->boxSizingForAspectRatio() == BoxSizing::ContentBox) {
        // The ratio applies to content dimensions, so convert the border-box cross size to content-box. For an
        // intrinsic aspect ratio (e.g. from <img>), the sizing calculations that floor the content box size at zero
        // when applying box-sizing are also ignored. https://drafts.csswg.org/css-flexbox/#algo-main-item.
        crossSize -= flexItemCrossAxisBorderAndPadding;
        return std::max(0_lu, LayoutUnit { crossSize * preferredAspectRatio });
    }

    // Ratio applies to border-box dimensions. Compute border-box main size,
    // then subtract main-axis border+padding to return content-box.
    ASSERT(style->boxSizing() == BoxSizing::BorderBox);
    return std::max(0_lu, LayoutUnit { crossSize * preferredAspectRatio } - flexLayoutItem.mainAxisBorderAndPadding);
}

LayoutUnit FlexFormattingContext::adjustFlexItemSizeForAspectRatioCrossAxisMinAndMax(const FlexLayoutItem& flexLayoutItem, LayoutUnit flexItemSize)
{
    auto& crossMin = flexFormattingUtils().minCrossSizeLengthForFlexItem(flexLayoutItem);
    auto& crossMax = flexFormattingUtils().maxCrossSizeLengthForFlexItem(flexLayoutItem);

    if (flexItemCrossSizeIsDefinite(flexLayoutItem, crossMax)) {
        LayoutUnit maxValue = computeMainSizeFromAspectRatioUsing(flexLayoutItem, crossMax);
        flexItemSize = std::min(maxValue, flexItemSize);
    }

    if (flexItemCrossSizeIsDefinite(flexLayoutItem, crossMin)) {
        LayoutUnit minValue = computeMainSizeFromAspectRatioUsing(flexLayoutItem, crossMin);
        flexItemSize = std::max(minValue, flexItemSize);
    }

    return flexItemSize;
}

template<typename SizeType> bool FlexFormattingContext::flexItemCrossSizeIsDefinite(const FlexLayoutItem& flexLayoutItem, const SizeType& size)
{
    return LayoutIntegration::FlexIntegrationUtils::flexItemCrossSizeIsDefinite(protect(flexLayoutItem.renderer).get(), size, &m_layoutState);
}

bool FlexFormattingContext::flexItemHasComputableAspectRatioAndCrossSizeIsConsideredDefinite(const FlexLayoutItem& flexLayoutItem)
{
    return LayoutIntegration::FlexIntegrationUtils::flexItemHasComputableAspectRatioAndCrossSizeIsConsideredDefinite(protect(flexLayoutItem.renderer).get(), &m_layoutState);
}

unsigned FlexFormattingContext::numberOfAutoMarginsInMainAxis(std::span<const FlexLayoutItem> flexLayoutItems, LayoutUnit availableFreeSpace)
{
    // 9.5. (#12) If the remaining free space is positive and at least one main-axis margin on the line is auto,
    // distribute the free space equally among those auto margins; otherwise they resolve to zero.
    if (availableFreeSpace <= 0_lu)
        return 0;

    unsigned numberOfAutoMargins = 0;
    bool isHorizontal = m_constraints.isHorizontalFlow;
    for (auto& flexLayoutItem : flexLayoutItems) {
        auto& flexItemStyle = flexLayoutItem.style();
        if (isHorizontal) {
            if (flexItemStyle.marginLeft().isAuto())
                ++numberOfAutoMargins;
            if (flexItemStyle.marginRight().isAuto())
                ++numberOfAutoMargins;
        } else {
            if (flexItemStyle.marginTop().isAuto())
                ++numberOfAutoMargins;
            if (flexItemStyle.marginBottom().isAuto())
                ++numberOfAutoMargins;
        }
    }
    return numberOfAutoMargins;
}

LayoutUnit FlexFormattingContext::applyStretchAlignmentToFlexItem(const FlexLayoutItem& flexLayoutItem, LayoutUnit lineCrossAxisExtent, LayoutUnit crossContentExtent)
{
    CheckedRef style = flexLayoutItem.style();
    // 9.4. (#11) A stretched item's used cross size is its flex line's cross size minus the item's cross-axis
    // margins, clamped by the item's used min and max cross sizes. (An item with a definite cross size is not
    // stretched, but still gets the stretch min/max clamp via applyStretchMinMaxCrossSize.)
    if (flexLayoutItem.mainAxisIsInlineAxis) {
        // Cross axis is block axis (height).
        if (!style->logicalHeight().isAuto() && !style->logicalHeight().isStretch())
            return applyStretchMinMaxCrossSize(flexLayoutItem, lineCrossAxisExtent, LogicalBoxAxis::Block, crossContentExtent);

        auto stretchedLogicalHeight = std::max(flexLayoutItem.borderAndPaddingLogicalHeight(),
            lineCrossAxisExtent - flexFormattingUtils().crossAxisMarginExtentForFlexItem(flexLayoutItem));
        ASSERT(!flexLayoutItem.needsLayout());
        auto blockSize = integrationUtils().constrainFlexItemLogicalHeightByMinMax(flexLayoutItem, stretchedLogicalHeight, integrationUtils().flexItemContentLogicalHeight(flexLayoutItem));

        // FIXME: Can avoid laying out here in some cases. See https://webkit.org/b/87905.
        auto flexItemNeedsLayout = [&] {
            if (blockSize != flexLayoutItem.logicalHeight())
                return true;
            // Have to force another relayout even though the child is sized correctly,
            // because its descendants are not sized correctly yet.
            // The previous layout of the child was done without an override height set.
            return integrationUtils().hasFlexItemCompletedLayout(flexLayoutItem) && integrationUtils().flexItemHasPercentHeightDescendants(flexLayoutItem);
        };
        if (flexItemNeedsLayout())
            integrationUtils().applyStretchedLogicalHeightToFlexItem(flexLayoutItem, blockSize);
        else {
            // This sets the used height for the flex item, making its height definite.
            integrationUtils().setFlexItemOverridingBorderBoxLogicalHeight(flexLayoutItem, blockSize);
        }
        return blockSize;
    }

    // Cross axis is inline axis (width).
    if (!style->logicalWidth().isAuto() && !style->logicalWidth().isStretch())
        return applyStretchMinMaxCrossSize(flexLayoutItem, lineCrossAxisExtent, LogicalBoxAxis::Inline, crossContentExtent);

    auto flexItemWidth = std::max(0_lu, lineCrossAxisExtent - flexFormattingUtils().crossAxisMarginExtentForFlexItem(flexLayoutItem));
    flexItemWidth = integrationUtils().constrainFlexItemLogicalWidthByMinMax(flexLayoutItem, flexItemWidth, crossContentExtent);

    if (flexItemWidth != flexLayoutItem.logicalWidth())
        integrationUtils().layoutFlexItemForStretchedCrossSize(flexLayoutItem, flexItemWidth, LogicalBoxAxis::Inline);
    return flexItemWidth;
}

LayoutUnit FlexFormattingContext::applyStretchMinMaxCrossSize(const FlexLayoutItem& flexLayoutItem, LayoutUnit lineCrossAxisExtent, LogicalBoxAxis crossAxis, LayoutUnit crossContentExtent)
{
    // Clamp an item that has a definite cross size by its used min and max cross sizes, resolving a 'stretch'
    // keyword on either against the flex line's cross size (part of 9.4 #11).
    bool isBlockAxis = crossAxis == LogicalBoxAxis::Block;
    CheckedRef style = flexLayoutItem.style();
    auto& min = isBlockAxis ? style->logicalMinHeight() : style->logicalMinWidth();
    auto& max = isBlockAxis ? style->logicalMaxHeight() : style->logicalMaxWidth();
    bool minIsStretch = min.isStretch();
    bool maxIsStretch = !max.isNone() && max.isStretch();
    if (!minIsStretch && !maxIsStretch)
        return flexFormattingUtils().crossAxisExtentForFlexItem(flexLayoutItem);

    // The block-axis floor ensures the stretched size never goes below border+padding,
    // matching the behavior in applyStretchAlignmentToFlexItem.
    auto stretchValue = std::max(isBlockAxis ? flexLayoutItem.borderAndPaddingLogicalHeight() : 0_lu,
        lineCrossAxisExtent - flexFormattingUtils().crossAxisMarginExtentForFlexItem(flexLayoutItem));

    auto computeBlockSize = [&](const auto& size, LayoutUnit fallback) {
        return integrationUtils().computeLogicalHeightUsingForFlexItem(flexLayoutItem, size).value_or(fallback);
    };
    auto computeInlineSize = [&](const auto& size) {
        return integrationUtils().computeLogicalWidthUsingForFlexItem(flexLayoutItem, size, crossContentExtent);
    };

    // Compute the specified cross-size, unclamped by stretch min/max.
    // We cannot use the current laid-out size because the initial layout
    // resolves stretch against the container, not the flex line.
    auto specifiedSize = isBlockAxis ? computeBlockSize(style->logicalHeight(), flexLayoutItem.logicalHeight()) : computeInlineSize(style->logicalWidth());

    // Resolve each constraint: stretch resolves to the line cross size,
    // non-stretch constraints are computed normally.
    auto effectiveMax = [&] {
        if (maxIsStretch)
            return stretchValue;
        if (max.isNone())
            return LayoutUnit::max();
        return isBlockAxis ? computeBlockSize(max, LayoutUnit::max()) : computeInlineSize(max);
    }();

    // FIXME: The auto minimum does not account for aspect-ratio automatic
    // minimums, which are computed in constrainLogicalHeightByMinMax.
    auto effectiveMin = [&] {
        if (minIsStretch)
            return stretchValue;
        return isBlockAxis ? computeBlockSize(min, 0_lu) : computeInlineSize(min);
    }();

    auto newSize = std::max(std::min(specifiedSize, effectiveMax), effectiveMin);

    auto currentSize = isBlockAxis ? flexLayoutItem.logicalHeight() : flexLayoutItem.logicalWidth();
    if (newSize != currentSize)
        integrationUtils().layoutFlexItemForStretchedCrossSize(flexLayoutItem, newSize, crossAxis);
    return newSize;
}

const FlexFormattingUtils& FlexFormattingContext::flexFormattingUtils() const
{
    return m_flexFormattingUtils;
}

FlexLayoutState& FlexFormattingContext::layoutState() const
{
    return m_layoutState;
}

FlexLayoutItem::FlexLayoutItem(RenderBox& flexItem, bool flexContainerIsHorizontalFlow, const LayoutBoxExtent& margins, bool everHadLayout, bool shouldInvalidateChildContent)
    : renderer(flexItem)
    , mainAxisBorderAndPadding(flexContainerIsHorizontalFlow ? flexItem.horizontalBorderAndPaddingExtent() : flexItem.verticalBorderAndPaddingExtent())
    , crossAxisBorderAndPadding(flexContainerIsHorizontalFlow ? flexItem.verticalBorderAndPaddingExtent() : flexItem.horizontalBorderAndPaddingExtent())
    , flexContainerIsHorizontalFlow(flexContainerIsHorizontalFlow)
    , mainAxisIsInlineAxis(flexContainerIsHorizontalFlow == flexItem.isHorizontalWritingMode())
    , margins(margins)
    , everHadLayout(everHadLayout)
    , shouldInvalidateChildContent(shouldInvalidateChildContent)
{
    ASSERT(!flexItem.isOutOfFlowPositioned());
}

LayoutUnit FlexLayoutItem::outerMainSize(LayoutUnit mainSize) const
{
    return mainSize + mainAxisBorderAndPadding + mainAxisMarginExtent();
}

LayoutUnit FlexLayoutItem::mainAxisMarginExtent() const
{
    return flexContainerIsHorizontalFlow ? margins.left() + margins.right() : margins.top() + margins.bottom();
}

LayoutUnit FlexLayoutItem::crossAxisMarginExtent() const
{
    return flexContainerIsHorizontalFlow ? margins.top() + margins.bottom() : margins.left() + margins.right();
}

const Style::ComputedStyle& FlexLayoutItem::style() const
{
    return renderer->style();
}

LayoutUnit FlexLayoutItem::logicalWidth() const
{
    return renderer->logicalWidth();
}

LayoutUnit FlexLayoutItem::logicalHeight() const
{
    return renderer->logicalHeight();
}

LayoutUnit FlexLayoutItem::borderAndPaddingLogicalHeight() const
{
    CheckedRef flexItem = renderer;
    return flexItem->borderAndPaddingLogicalHeight();
}

LayoutSize FlexLayoutItem::naturalSizeWithDefaultObjectSizeFallback() const
{
    CheckedRef flexItem = renderer;
    return flexItem->naturalSizeWithDefaultObjectSizeFallback();
}

#if ASSERT_ENABLED
bool FlexLayoutItem::needsLayout() const
{
    return renderer->needsLayout();
}
#endif

bool FlexLayoutItem::isTable() const
{
    return is<RenderTable>(renderer);
}

bool FlexLayoutItem::isReplaced() const
{
    return is<RenderReplaced>(renderer);
}

} // namespace WebCore
