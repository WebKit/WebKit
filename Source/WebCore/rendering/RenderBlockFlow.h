/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2007 David Smith (catfish.man@gmail.com)
 * Copyright (C) 2003-2023 Apple Inc. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#pragma once

#include <WebCore/RenderBlock.h>
#include <memory>
#include <wtf/Forward.h>
#include <wtf/TZoneMalloc.h>

namespace WebCore {

class RenderMultiColumnFlow;

namespace Layout {
class InlineContentCache;
class PlacedFloats;
}

namespace LayoutIntegration {
class BlockIntegrationUtils;
class BlockLayout;
class PaintInvalidation;
class LineLayout;
}

namespace InlineIterator {
class LineBoxIterator;
}

namespace Style {
enum class MarginTrimSide : uint8_t;
}

enum LineCount {
    NOT_SET = 0, NO_LINE = 1, ONE_LINE = 2, MULTI_LINE = 3
};

class MarginValues {
public:
    MarginValues(LayoutUnit beforePos, LayoutUnit beforeNeg, LayoutUnit afterPos, LayoutUnit afterNeg)
        : m_positiveMarginBefore(beforePos)
        , m_negativeMarginBefore(beforeNeg)
        , m_positiveMarginAfter(afterPos)
        , m_negativeMarginAfter(afterNeg)
    {
    }

    LayoutUnit positiveMarginBefore() const { return m_positiveMarginBefore; }
    LayoutUnit negativeMarginBefore() const { return m_negativeMarginBefore; }
    LayoutUnit positiveMarginAfter() const { return m_positiveMarginAfter; }
    LayoutUnit negativeMarginAfter() const { return m_negativeMarginAfter; }

    void setPositiveMarginBefore(LayoutUnit pos) { m_positiveMarginBefore = pos; }
    void setNegativeMarginBefore(LayoutUnit neg) { m_negativeMarginBefore = neg; }
    void setPositiveMarginAfter(LayoutUnit pos) { m_positiveMarginAfter = pos; }
    void setNegativeMarginAfter(LayoutUnit neg) { m_negativeMarginAfter = neg; }

private:
    LayoutUnit m_positiveMarginBefore;
    LayoutUnit m_negativeMarginBefore;
    LayoutUnit m_positiveMarginAfter;
    LayoutUnit m_negativeMarginAfter;
};

// Allocated only when some of these fields have non-default values
struct RenderBlockFlowRareData {
    WTF_MAKE_TZONE_ALLOCATED(RenderBlockFlowRareData);
    WTF_MAKE_NONCOPYABLE(RenderBlockFlowRareData);
public:
    RenderBlockFlowRareData(const RenderBlockFlow&);
    NODELETE ~RenderBlockFlowRareData();

    static LayoutUnit positiveMarginBeforeDefault(const RenderBlock& block)
    {
        return std::max<LayoutUnit>(block.marginBefore(block.writingMode()), 0);
    }
    static LayoutUnit negativeMarginBeforeDefault(const RenderBlock& block)
    {
        return std::max<LayoutUnit>(-block.marginBefore(block.writingMode()), 0);
    }
    static LayoutUnit positiveMarginAfterDefault(const RenderBlock& block)
    {
        return std::max<LayoutUnit>(block.marginAfter(block.writingMode()), 0);
    }
    static LayoutUnit negativeMarginAfterDefault(const RenderBlock& block)
    {
        return std::max<LayoutUnit>(-block.marginAfter(block.writingMode()), 0);
    }

    MarginValues m_margins;
    LayoutUnit m_alignContentShift; // Caches negative shifts for overflow calculation.

    SingleThreadWeakPtr<RenderMultiColumnFlow> m_multiColumnFlow;

    std::optional<LayoutUnit> m_percentageBasisForDescendants;

    bool m_hasPercentageBasisForDescendants : 1;
};

class RenderBlockFlow : public RenderBlock {
    WTF_MAKE_TZONE_ALLOCATED(RenderBlockFlow);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RenderBlockFlow);
public:
    RenderBlockFlow(Type, Element&, UniqueRef<Style::ComputedStyle>&&, OptionSet<BlockFlowFlag> = { });
    RenderBlockFlow(Type, Document&, UniqueRef<Style::ComputedStyle>&&, OptionSet<BlockFlowFlag> = { });
    virtual ~RenderBlockFlow();
        
    void layoutBlock(RelayoutChildren, LayoutUnit pageLogicalHeight = 0_lu) override;

    NODELETE bool establishesLineClampContainer() const;

protected:
    void willBeDestroyed() override;

    void simplifiedNormalFlowLayout() override;

    void computeInFlowOverflow(LayoutRect contentArea, OptionSet<ComputeOverflowOptions> = { }) override;
    void addOverflowFromInFlowChildren(OptionSet<ComputeOverflowOptions> = { }) override;

    // RenderBlockFlows override these methods, since they are the only class that supports margin collapsing.
    LayoutUnit collapsedMarginBefore() const final { return maxPositiveMarginBefore() - maxNegativeMarginBefore(); }
    LayoutUnit collapsedMarginAfter() const final { return maxPositiveMarginAfter() - maxNegativeMarginAfter(); }

public:
    inline bool shouldTrimChildMargin(Style::MarginTrimSide, const RenderBox&) const;
    void dirtyForLayoutFromPercentageHeightDescendant(RenderBox&);

    bool childrenPreventSelfCollapsing() const final;


    RenderMultiColumnFlow* multiColumnFlow() const { return hasRareBlockFlowData() ? multiColumnFlowSlowCase() : nullptr; }
    NODELETE RenderMultiColumnFlow* multiColumnFlowSlowCase() const;
    void setMultiColumnFlow(RenderMultiColumnFlow&);
    NODELETE void clearMultiColumnFlow();
    bool willCreateColumns() const;
    virtual bool requiresFragmentedFlow() const;

    // Whether the formatting context of this block has floats the block formatting context placed.
    bool hasFloatsPlacedByBlockFormattingContextInFormattingContext() const;

    Position positionForPoint(const LayoutPoint&, HitTestSource) override;
    PositionWithAffinity positionForPoint(const LayoutPoint&, HitTestSource, const RenderFragmentContainer*) override;

    // The bottom of the lowest float the block formatting context placed in the content of the block container and of the block containers
    // in it that take part in its block formatting context.
    LayoutUnit lowestFloatLogicalBottomIncludingFloatsPlacedByBlockFormattingContext() const;

    void markAllDescendantsWithFloatsForLayout(RenderBox* floatToRemove = nullptr, bool inLayout = true);
    void markSiblingsWithFloatsForLayout(RenderBox& floatToRemove);



    void setChildrenInline(bool) final;

    NODELETE bool hasContentfulInlineOrBlockLine() const;
    NODELETE bool hasContentfulInlineLine() const;
    NODELETE bool hasBlocksInInlineLayout() const;

    enum InvalidationReason : uint8_t {
        InternalMove,       // (anon) block is moved or collapsed
        InsertionOrRemoval, // child renderer gets constructed/goes away
        ContentChange       // existing renderer gets changed (text content only atm)
    };
    // Drops the line layout and issues the repaints and layout that the change needs.
    void invalidateLineLayout(InvalidationReason);
    // Drops the line layout without repaints or layout. The line layout reads its content through the render tree, so it must
    // go before its root is destroyed and before child list changes that it isn't notified of.
    void destroyLineLayout();
    NODELETE void computeAndSetLineLayoutPath();

    enum LineLayoutPath { UndeterminedPath = 0, InlinePath };
    LineLayoutPath lineLayoutPath() const { return static_cast<LineLayoutPath>(renderBlockFlowLineLayoutPath()); }
    void setLineLayoutPath(LineLayoutPath path) { setRenderBlockFlowLineLayoutPath(path); }

    NODELETE int lineCount() const;

    bool containsNonZeroBidiLevel() const;

    const LayoutIntegration::LineLayout* inlineLayout() const { return m_lineLayout.get(); }
    LayoutIntegration::LineLayout* inlineLayout() { return m_lineLayout.get(); }

#if ENABLE(TREE_DEBUGGING)
    void outputLineTree(WTF::TextStream&, int depth) const;
#endif

    // Returns the logicalOffset at the top of the next page. If the offset passed in is already at the top of the current page,
    // then nextPageLogicalTop with ExcludePageBoundary will still move to the top of the next page. nextPageLogicalTop with
    // IncludePageBoundary set will not.
    //
    // For a page height of 800px, the first rule will return 800 if the value passed in is 0. The second rule will simply return 0.
    enum PageBoundaryRule { ExcludePageBoundary, IncludePageBoundary };
    LayoutUnit pageLogicalTopForOffset(LayoutUnit offset) const;
    LayoutUnit pageLogicalHeightForOffset(LayoutUnit offset) const;
    LayoutUnit pageRemainingLogicalHeightForOffset(LayoutUnit offset, PageBoundaryRule = IncludePageBoundary) const;

    void updateColumnProgressionFromStyle(const Style::ComputedStyle&);
    void updateStylesForColumnChildren(const Style::ComputedStyle* oldStyle);

    WEBCORE_EXPORT RenderText* findClosestTextAtAbsolutePoint(const FloatPoint&);

    
    inline LayoutUnit endPaddingWidthForCaret() const;

    LayoutUnit adjustEnclosingTopForPrecedingBlock(LayoutUnit top) const;

    std::optional<LayoutUnit> firstLineBaseline() const override;
    std::optional<LayoutUnit> lastLineBaseline() const override;

protected:
    bool shouldResetLogicalHeightBeforeLayout() const override { return true; }

    std::pair<LayoutUnit, LayoutUnit> computeIntrinsicLogicalWidths() const override;
    std::pair<LayoutUnit, LayoutUnit> computeIntrinsicLogicalWidthContributions() override;
    

    LayoutUnit maxPositiveMarginBefore() const { return hasRareBlockFlowData() ? rareBlockFlowData()->m_margins.positiveMarginBefore() : RenderBlockFlowRareData::positiveMarginBeforeDefault(*this); }
    LayoutUnit maxNegativeMarginBefore() const { return hasRareBlockFlowData() ? rareBlockFlowData()->m_margins.negativeMarginBefore() : RenderBlockFlowRareData::negativeMarginBeforeDefault(*this); }
    LayoutUnit maxPositiveMarginAfter() const { return hasRareBlockFlowData() ? rareBlockFlowData()->m_margins.positiveMarginAfter() : RenderBlockFlowRareData::positiveMarginAfterDefault(*this); }
    LayoutUnit maxNegativeMarginAfter() const { return hasRareBlockFlowData() ? rareBlockFlowData()->m_margins.negativeMarginAfter() : RenderBlockFlowRareData::negativeMarginAfterDefault(*this); }

    void initMaxMarginValues()
    {
        if (!hasRareBlockFlowData())
            return;

        rareBlockFlowData()->m_margins = MarginValues(RenderBlockFlowRareData::positiveMarginBeforeDefault(*this) , RenderBlockFlowRareData::negativeMarginBeforeDefault(*this),
            RenderBlockFlowRareData::positiveMarginAfterDefault(*this), RenderBlockFlowRareData::negativeMarginAfterDefault(*this));
    }

    void setMaxMarginBeforeValues(LayoutUnit pos, LayoutUnit neg);
    void setMaxMarginAfterValues(LayoutUnit pos, LayoutUnit neg);

    void styleWillChange(Style::Difference, const Style::ComputedStyle& newStyle) override;
    void styleDidChange(Style::Difference, const Style::ComputedStyle* oldStyle) override;


    NODELETE void setComputedColumnCountAndWidth(int, LayoutUnit);

    LayoutUnit computedColumnWidth() const;
    NODELETE unsigned computedColumnCount() const;
    
    LayoutOptionalOutsets allowedLayoutOverflow() const override;
    // The negative align-content shift of the content the block formatting context laid out, which moves it above the content box.
    void setAlignContentShiftForOverflow(LayoutUnit);

    // Called to lay out the legend for a fieldset or the ruby text of a ruby run. Also used by multi-column layout to handle
    // the flow thread child.
    void layoutExcludedChildren(RelayoutChildren) override;

    LayoutIntegration::LineLayout& ensureInlineLayout();

    struct InlineContentStatus {
        bool hasSimpleOutOfFlowContentOnly { false };
        bool hasDirtyInFlowBlockLevelElement { false };
        std::optional<bool> onlyBlockContentNeedsLayout { };
    };
    InlineContentStatus markInlineContentDirtyForLayout(RelayoutChildren);

private:
    friend class LayoutIntegration::BlockIntegrationUtils;
    friend class LayoutIntegration::BlockLayout;
    friend class LayoutIntegration::PaintInvalidation;

    NODELETE bool isChildEligibleForMarginTrim(Style::MarginTrimSide, const RenderBox&) const;

    LayoutUnit columnGap() const;

    void checkForPaginationLogicalHeightChange(RelayoutChildren&, LayoutUnit& pageLogicalHeight, bool& pageLogicalHeightChanged);

    // The floats the block formatting context placed in the content of this block.
    Vector<CheckedRef<RenderBox>> floatsPlacedByBlockFormattingContext() const;



    LayoutUnit logicalRightFloatOffsetForLine(LayoutUnit logicalTop, LayoutUnit fixedOffset, LayoutUnit logicalHeight) const override;
    LayoutUnit logicalLeftFloatOffsetForLine(LayoutUnit logicalTop, LayoutUnit fixedOffset, LayoutUnit logicalHeight) const override;

    LayoutUnit lineOffsetFromFloatsPlacedByBlockFormattingContext(bool isLineLeft, LayoutUnit logicalTop, LayoutUnit fixedOffset, LayoutUnit logicalHeight) const;


    void determineLogicalLeftPositionForChild(RenderBox& child, ApplyLayoutDeltaMode = DoNotApplyLayoutDelta);
    

    void addOverflowFromInlineChildren();

    GapRects inlineSelectionGaps(RenderBlock& rootBlock, const LayoutPoint& rootBlockPhysicalPosition, const LayoutSize& offsetFromRootBlock,
        LayoutUnit& lastLogicalTop, LayoutUnit& lastLogicalLeft, LayoutUnit& lastLogicalRight, const LogicalSelectionOffsetCaches&, const PaintInfo*) override;
    
    PositionWithAffinity positionForPointWithInlineChildren(const LayoutPoint& pointInLogicalContents, HitTestSource) override;

    void repaintInlineContentAfterLayout(LayoutUnit repaintLogicalTop, LayoutUnit repaintLogicalBottom);
    void updateRepaintTopAndBottomAfterLayout(RelayoutChildren, std::optional<LayoutRect> partialRepaintRect, std::pair<float, float> oldContentTopAndBottomIncludingInkOverflow, LayoutUnit& repaintLogicalTop, LayoutUnit& repaintLogicalBottom);

    void adjustIntrinsicLogicalWidthsForColumns(LayoutUnit& minLogicalWidth, LayoutUnit& maxLogicalWidth) const;

    std::pair<float, float> inlineContentTopAndBottomIncludingInkOverflow() const;

    void dirtyForLayoutFromPercentageHeightDescendants();
    void dirtyForLayoutFromPercentageHeightDescendantsIfBasisChanged();
    // With the basis the block formatting context lays the content out with, before the renderer has its new geometry. Returns whether
    // it dirtied any descendant.
    bool dirtyForLayoutFromPercentageHeightDescendantsIfBasisChanged(std::optional<LayoutUnit> percentageBasis);

    int m_widthForTextAutosizing;
    unsigned m_lineCountForTextAutosizing : 2;

    // FIXME: This is temporary until after we remove the forced "line layout codepath" invalidation.
    std::optional<std::pair<LayoutUnit, LayoutUnit>> m_previousInlineLayoutContentTopAndBottomIncludingInkOverflow;


public:

    bool hasRareBlockFlowData() const { return m_rareBlockFlowData.get(); }
    RenderBlockFlowRareData* rareBlockFlowData() const LIFETIME_BOUND { ASSERT_WITH_SECURITY_IMPLICATION(hasRareBlockFlowData()); return m_rareBlockFlowData.get(); }
    RenderBlockFlowRareData& ensureRareBlockFlowData() LIFETIME_BOUND;
    void materializeRareBlockFlowData();

    Layout::InlineContentCache& ensureInlineContentCache();
    void resetInlineContentCache();

    void adjustFontSizes(float size, float visibleWidth);
    void resetFontSize()
    {
        m_widthForTextAutosizing = -1;
        m_lineCountForTextAutosizing = NOT_SET;
    }

protected:
    const std::unique_ptr<RenderBlockFlowRareData> m_rareBlockFlowData;

private:
    std::unique_ptr<Layout::PlacedFloats> m_placedFloats;
    // m_inlineContentCache must be declared before m_lineLayout.
    // m_lineLayout's destructor runs first which requires the cache to still exist.
    std::unique_ptr<Layout::InlineContentCache> m_inlineContentCache;
    std::unique_ptr<LayoutIntegration::LineLayout> m_lineLayout;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_RENDER_OBJECT(RenderBlockFlow, isRenderBlockFlow())
