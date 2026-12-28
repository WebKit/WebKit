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

#pragma once

#include <WebCore/FlexFormattingUtils.h>
#include <WebCore/FlexLayoutState.h>
#include <WebCore/RenderBlock.h>
#include <wtf/Range.h>

namespace WebCore {

namespace Style {
class ComputedStyle;
struct MinimumSize;
}

class RenderFlexibleBox;

namespace LayoutIntegration { class FlexIntegrationUtils; }

class FlexLayoutItem {
public:
    FlexLayoutItem(RenderBox&, bool flexContainerIsHorizontalFlow, const LayoutBoxExtent& margins, bool everHadLayout, bool shouldInvalidateChildContent);

    // The item's content-box main size plus its main-axis border, padding and margin.
    NODELETE LayoutUnit outerMainSize(LayoutUnit mainSize) const;
    NODELETE LayoutUnit mainAxisMarginExtent() const;
    NODELETE LayoutUnit crossAxisMarginExtent() const;
    NODELETE const Style::ComputedStyle& style() const LIFETIME_BOUND;

    // The item's current, laid-out geometry.
    NODELETE LayoutUnit logicalWidth() const;
    NODELETE LayoutUnit logicalHeight() const;
    LayoutUnit borderAndPaddingLogicalHeight() const;
    LayoutSize naturalSizeWithDefaultObjectSizeFallback() const;
#if ASSERT_ENABLED
    bool needsLayout() const;
#endif

    NODELETE bool isTable() const;
    NODELETE bool isReplaced() const;

    CheckedRef<RenderBox> renderer;
    const LayoutUnit mainAxisBorderAndPadding;
    const LayoutUnit crossAxisBorderAndPadding;
    const bool flexContainerIsHorizontalFlow;
    // True when the flex container's main axis is this item's inline axis (i.e. the item is not orthogonal to the container).
    const bool mainAxisIsInlineAxis;
    // The margins the flex algorithm works with: resolved from style before it runs, with 'auto' as 0, then with the
    // auto margins it resolves. The renderer gets them along with the item's position.
    LayoutBoxExtent margins;
    bool everHadLayout { false };
    // Whether the container is relaying out all its items this pass (RelayoutChildren::Yes); layoutFlexItemWithMainSize
    // combines it with !hasFlexItemCompletedLayout to decide whether to invalidate this child's content.
    bool shouldInvalidateChildContent { false };
};

using FlexLayoutItems = Vector<FlexLayoutItem, 4>;

struct FlexLayoutConstraints {
    // The formatting-context root's computed style (the flex container's own style).
    CheckedRef<const Style::ComputedStyle> style;
    size_t minimumLineCount { 1 };
    bool isHorizontalFlow { false };
    bool isColumnFlow { false };
    bool isMultiline { false };
    bool isWrapReverse { false };
    bool isBalance { false };
    bool isColumnOrRowReverse { false };
    bool isLeftToRightFlow { false };
    FlowDirection crossAxisDirection { };
    // The border and padding at the edges the items are laid out forwards between (start, end) and the lines are
    // stacked from (before). These ignore column-reverse and wrap-reverse, which computeFlexItemRects flips afterwards.
    LayoutUnit flowAwareBorderAndPaddingStart;
    LayoutUnit flowAwareBorderAndPaddingEnd;
    LayoutUnit flowAwareBorderAndPaddingBefore;
    std::optional<LayoutUnit> definiteInnerMainSize;
    std::optional<LayoutUnit> maxInnerMainSize;
    LayoutUnit minInnerMainSize;
    LayoutUnit mainAxisBorderBoxExtent;
    LayoutUnit crossAxisSizeForLengthResolution;
    LayoutUnit mainAxisScrollbarExtent;
    LayoutUnit crossAxisScrollbarExtent;
};

struct FlexContainerUsedExtents {
    LayoutUnit crossContentBox;
    LayoutUnit crossBorderBox;
    LayoutUnit blockContentBox;
    LayoutUnit blockBorderBox;
};

class FlexFormattingContext {
public:
    FlexFormattingContext(RenderFlexibleBox&, LayoutIntegration::FlexIntegrationUtils&, const FlexLayoutConstraints&, FlexLayoutState&);

    struct Result {
        std::optional<LayoutUnit> alignContentStartOverflow;
        LayoutUnit justifyContentStartOverflow;
        // In the order the flex item list is in, i.e. not flipped for wrap-reverse.
        size_t numberOfFlexItemsOnFirstLine { 0 };
        size_t numberOfFlexItemsOnLastLine { 0 };
    };
    Result layout(FlexLayoutItems&);

    // An in-flow item's min-content and max-content contributions to the container's inline size, margins included.
    struct IntrinsicWidthContribution {
        LayoutUnit minimum;
        LayoutUnit maximum;
    };
    static std::pair<LayoutUnit, LayoutUnit> minimumMaximumContentSize(const RenderFlexibleBox&, const Vector<IntrinsicWidthContribution>&);

    using SizeList = Vector<LayoutUnit>;
    // CSS Flexbox 9.9.2. Lays out the items.
    LayoutUnit maximumContentSizeForMultilineColumn(FlexLayoutItems&, const SizeList& flexItemsMaxContentWidths);

private:
    struct MinMaxMainSizes {
        // std::nullopt when a content-based minimum is deferred (known to be <= hypotheticalMainSize).
        std::optional<LayoutUnit> minimum;
        LayoutUnit maximum;
    };

    struct FlexBaseAndHypotheticalMainSize {
        LayoutUnit flexBase;
        LayoutUnit hypotheticalMainSize;
        MinMaxMainSizes minMaxMainSizes;
    };

    using FlexBaseAndHypotheticalMainSizeList = Vector<FlexBaseAndHypotheticalMainSize, 4>;

    using LineRanges = Vector<WTF::Range<size_t>>;
    using PositionList = Vector<LayoutPoint>;
    using LinesCrossSizeList = Vector<LayoutUnit>;
    using LinesCrossPositionList = Vector<LayoutUnit>;
    struct FlexLines {
        LineRanges ranges;
        Vector<LayoutUnit> hypotheticalMainSizes;
    };

    struct BaselineSharingGroup {
        // A member of the group. shouldAdjustTowardsCrossAxisEnd is filled in while the group's baselines are aligned,
        // for positioning the group per its fallback alignment.
        struct Item {
            size_t index { 0 };
            ItemPosition alignment { };
            LayoutUnit marginBoxAscent;
            bool shouldAdjustTowardsCrossAxisEnd { false };
        };
        LayoutUnit maxAscent;
        Vector<Item> items;
    };
    // A line almost always has a single baseline-sharing group (at most 3 can exist), so keep one inline.
    using BaselineSharingGroups = Vector<BaselineSharingGroup, 1>;

    FlexLines computeFlexLines(const FlexLayoutItems& flexItems, std::span<const FlexBaseAndHypotheticalMainSize> flexBaseAndHypotheticalMainSizeList);
    SizeList computeMainSizeForFlexItems(FlexLayoutItems& flexItems, const FlexLines&, std::span<const FlexBaseAndHypotheticalMainSize> flexBaseAndHypotheticalMainSizeList);
    void resolveFlexibleLengthsForLineItems(std::span<FlexLayoutItem> lineItems, std::span<const FlexBaseAndHypotheticalMainSize> lineFlexBaseAndHypotheticalMainSizeList, std::span<LayoutUnit> flexItemsMainSizeList, LayoutUnit flexContainerInnerMainSize);
    void distributeMainAxisFreeSpaceForMultilineColumnIfNeeded(const FlexLines&, FlexLayoutItems&, std::span<const FlexBaseAndHypotheticalMainSize> flexBaseAndHypotheticalMainSizeList, SizeList& flexItemsMainSizeList, PositionList& flexItemsPositionList, const LinesCrossPositionList& flexLinesCrossPositionList, LayoutUnit containerMainBlockContentExtent);
    LayoutUnit availableSpaceExcludingGaps(LayoutUnit availableSpace, size_t numberOfItemsOrLines, FlexFormattingUtils::GapType) const;
    LayoutUnit remainingFreeSpaceForLine(std::span<const FlexLayoutItem> lineItems, std::span<const LayoutUnit> lineFlexItemsMainSizeList, LayoutUnit containerMainInnerSize) const;
    void layoutFlexItems(FlexLayoutItems&, std::span<const LayoutUnit> flexItemsMainSizeList);
    void layoutFlexItemsWithMainSizes(std::span<FlexLayoutItem>, std::span<const LayoutUnit> flexItemsMainSizeList);
    SizeList hypotheticalCrossSizeForFlexItems(const FlexLayoutItems&);
    LinesCrossSizeList crossSizeForFlexLines(const FlexLines&, const FlexLayoutItems&, const SizeList& flexItemsHypotheticalCrossSizeList);
    LinesCrossPositionList computeFlexLineCrossPositions(const FlexLines&, const LinesCrossSizeList&, LayoutUnit& flexContentBlockExtent);
    PositionList handleMainAxisAlignment(const FlexLines&, FlexLayoutItems&, const SizeList& flexItemsMainSizeList, const LinesCrossPositionList& flexLinesCrossPositionList, LayoutUnit& columnMainContentExtent);
    SizeList computeCrossSizeForFlexItems(const FlexLines&, FlexLayoutItems&, const LinesCrossSizeList& flexLinesCrossSizeList, LayoutUnit crossContentExtent);
    void handleCrossAxisAlignmentForFlexLines(const FlexLines&, PositionList& flexItemsPositionList, LinesCrossPositionList& flexLinesCrossPositionList, LinesCrossSizeList& flexLinesCrossSizeList, LayoutUnit crossContentExtent);
    void handleCrossAxisAlignmentForFlexItems(const FlexLines&, FlexLayoutItems&, const SizeList& flexItemsCrossSizeList, const LinesCrossSizeList& flexLinesCrossSizeList, PositionList& flexItemsPositionList);
    void performBaselineAlignment(WTF::Range<size_t> lineRange, FlexLayoutItems&, Vector<LayoutUnit>& flexItemsCrossOffsetList, const SizeList& flexItemsCrossSizeList, LayoutUnit lineCrossAxisExtent);
    void computeFlexItemRects(const FlexLines&, FlexLayoutItems&, const PositionList& flexItemsPositionList, const LinesCrossPositionList& flexLinesCrossPositionList, const LinesCrossSizeList& flexLinesCrossSizeList, const SizeList& flexItemsCrossSizeList, LayoutUnit crossContentExtent, LayoutUnit crossExtent, LayoutUnit mainBorderBoxExtent);

    LayoutUnit placeFlexItems(LayoutUnit crossAxisOffset, std::span<FlexLayoutItem>, std::span<LayoutPoint> positions, LayoutUnit availableFreeSpace);
    NODELETE LayoutUnit mainAxisFlippedOffsetForRow(const FlexLayoutItem&, LayoutUnit flowRelativeOffset) const;
    NODELETE void setFlexItemCountsForFirstAndLastLine(const FlexLines&);

    FlexBaseAndHypotheticalMainSizeList computeFlexBaseAndHypotheticalMainSizes(FlexLayoutItems&);
    LayoutUnit flexBaseSizeForFlexItem(const FlexLayoutItem&);
    LayoutUnit computeFlexBaseSize(const FlexLayoutItem&, const Style::FlexBasis&);
    std::optional<LayoutUnit> ensureBlockAxisContentSizeForFlexItemIfNeeded(const FlexLayoutItem&);
    MinMaxMainSizes minMaxMainSizesForFlexItem(const FlexLayoutItem&, LayoutUnit flexBase);
    bool contentBasedMinMainSizeIsBoundedByFlexBase(const FlexLayoutItem&, LayoutUnit flexBase, std::optional<LayoutUnit> maxExtent);
    std::optional<LayoutUnit> computeUsedMaxMainSize(const FlexLayoutItem&);
    LayoutUnit computeUsedNonAutoMinMainSize(const FlexLayoutItem&, const Style::MinimumSize&);
    LayoutUnit computeContentBasedMinMainSize(const FlexLayoutItem&, std::optional<LayoutUnit> maxExtent);
    template<typename SizeType> LayoutUnit computeMainSizeFromAspectRatioUsing(const FlexLayoutItem&, const SizeType& crossSizeLength) const;
    LayoutUnit adjustFlexItemSizeForAspectRatioCrossAxisMinAndMax(const FlexLayoutItem&, LayoutUnit flexItemSize);
    template<typename SizeType> bool flexItemCrossSizeIsDefinite(const FlexLayoutItem&, const SizeType&);

    bool flexItemHasComputableAspectRatioAndCrossSizeIsConsideredDefinite(const FlexLayoutItem&);

    NODELETE unsigned numberOfAutoMarginsInMainAxis(std::span<const FlexLayoutItem>, LayoutUnit availableFreeSpace);

    LayoutUnit applyStretchAlignmentToFlexItem(const FlexLayoutItem&, LayoutUnit lineCrossAxisExtent, LayoutUnit crossContentExtent);
    LayoutUnit applyStretchMinMaxCrossSize(const FlexLayoutItem&, LayoutUnit lineCrossAxisExtent, LogicalBoxAxis, LayoutUnit crossContentExtent);

    NODELETE const FlexFormattingUtils& flexFormattingUtils() const LIFETIME_BOUND;
    NODELETE FlexLayoutState& layoutState() const;
    const LayoutIntegration::FlexIntegrationUtils& integrationUtils() const LIFETIME_BOUND { return m_integrationUtils; }
    LayoutIntegration::FlexIntegrationUtils& integrationUtils() LIFETIME_BOUND { return m_integrationUtils; }

    const CheckedRef<const RenderFlexibleBox> m_flexBox;
    FlexLayoutState& m_layoutState;
    LayoutIntegration::FlexIntegrationUtils& m_integrationUtils;
    FlexFormattingUtils m_flexFormattingUtils;
    const FlexLayoutConstraints m_constraints;
    Result m_result;
};

} // namespace WebCore
