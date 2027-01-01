/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2007 David Smith (catfish.man@gmail.com)
 * Copyright (C) 2003-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2014-2016 Google Inc. All rights reserved.
 * Copyright (C) Research In Motion Limited 2010. All rights reserved.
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

#include "config.h"
#include "RenderBlockFlow.h"

#include "AXObjectCache.h"
#include "BlockStepSizing.h"
#include "DocumentView.h"
#include "Editor.h"
#include "ElementInlines.h"
#include "FloatingContext.h"
#include "FrameSelection.h"
#include "HTMLInputElement.h"
#include "HTMLTextAreaElement.h"
#include "HitTestLocation.h"
#include "InlineContentCache.h"
#include "InlineIteratorBoxInlines.h"
#include "InlineIteratorInlineBox.h"
#include "InlineIteratorLineBoxInlines.h"
#include "InlineIteratorLogicalOrderTraversal.h"
#include "InlineIteratorTextBox.h"
#include "InlineWalker.h"
#include "LayoutIntegrationBlockCoverage.h"
#include "LayoutIntegrationBlockLayout.h"
#include "LayoutIntegrationLineLayout.h"
#include "LayoutIntegrationUtils.h"
#include "LayoutRepainter.h"
#include "LineClampUpdater.h"
#include "LineSelection.h"
#include "LocalFrame.h"
#include "Logging.h"
#include "LogicalSelectionOffsetCachesInlines.h"
#include "NodeName.h"
#include "PaintSelectionFillTracker.h"
#include "PlacedFloats.h"
#include "PositionedLayoutConstraints.h"
#include "RenderAncestorIterator.h"
#include "RenderBlockFlowInlines.h"
#include "RenderBlockInlines.h"
#include "RenderBoxInlines.h"
#include "RenderCounter.h"
#include "RenderDeprecatedFlexibleBox.h"
#include "RenderDescendantIterator.h"
#include "RenderElementInlines.h"
#include "RenderElementStyleInlines.h"
#include "FlexFormattingUtils.h"
#include "RenderFlexibleBox.h"
#include "RenderGrid.h"
#include "RenderIterator.h"
#include "RenderLayer.h"
#include "RenderLayerScrollableArea.h"
#include "RenderLayoutState.h"
#include "RenderLineBreak.h"
#include "RenderListItem.h"
#include "RenderMarquee.h"
#include "RenderMultiColumnFlow.h"
#include "RenderMultiColumnSet.h"
#include "RenderMultiColumnSpannerPlaceholder.h"
#include "RenderObjectInlines.h"
#include "RenderTableCellInlines.h"
#include "RenderText.h"
#include "RenderTreeBuilder.h"
#include "RenderView.h"
#include "Settings.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "StyleSelfAlignmentData.h"
#include "TextAutoSizing.h"
#include "TextBoxTrimmer.h"
#include "TextUtil.h"
#include "VisiblePosition.h"
#include <ranges>
#include <wtf/Scope.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/unicode/CharacterNames.h>

#if PLATFORM(COCOA)
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderBlockFlow);
WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderBlockFlowRareData);

struct SameSizeAsMarginInfo {
    uint32_t bitfields : 16;
    LayoutUnit margins[2];
};

static_assert(sizeof(MarginValues) == sizeof(LayoutUnit[4]), "MarginValues should stay small");
static_assert(sizeof(RenderBlockFlow::MarginInfo) == sizeof(SameSizeAsMarginInfo), "MarginInfo should stay small");

RenderBlockFlowRareData::RenderBlockFlowRareData(const RenderBlockFlow& block)
    : m_margins(positiveMarginBeforeDefault(block), negativeMarginBeforeDefault(block), positiveMarginAfterDefault(block), negativeMarginAfterDefault(block))
    , m_lineBreakToAvoidWidow(-1)
    , m_hasPercentageBasisForDescendants(false)
{
}

RenderBlockFlowRareData::~RenderBlockFlowRareData() = default;

Layout::InlineContentCache& RenderBlockFlow::ensureInlineContentCache()
{
    if (!m_inlineContentCache)
        m_inlineContentCache = makeUnique<Layout::InlineContentCache>();
    return *m_inlineContentCache;
}

void RenderBlockFlow::resetInlineContentCache()
{
    m_inlineContentCache = nullptr;
}

// Our MarginInfo state used when laying out block children.
RenderBlockFlow::MarginInfo::MarginInfo(const RenderBlockFlow& block, IgnoreScrollbarForAfterMargin ignoreScrollbarForAfterMargin)
{
    ASSERT(block.isRenderView() || block.parent());

    m_canCollapseWithChildren = !block.createsNewFormattingContext() && !block.isRenderView();
    m_canCollapseMarginBeforeWithChildren = m_canCollapseWithChildren && !block.borderAndPaddingBefore();

    // We only collapse our bottom margin with our children's when our block size "behaves as auto"
    // (CSS Sizing 3) - auto, an intrinsic keyword, an unresolveable stretch, or a cyclic percentage. A
    // specified/resolvable height would risk odd visual effects when children overflow the parent yet
    // still collapse with it. We also don't collapse if we have any bottom border/padding.
    auto canCollapseMarginAfterWithChildren = [&]() -> bool {
        if (!m_canCollapseWithChildren)
            return false;

        if (!block.logicalHeightBehavesAsAuto())
            return false;
        if (block.borderAndPaddingAfter())
            return false;
        // FIXME: Check if all callsites are supposed to take scrollbar into account here.
        return ignoreScrollbarForAfterMargin == IgnoreScrollbarForAfterMargin::Yes || !block.scrollbarLogicalHeight();
    };
    m_canCollapseMarginAfterWithChildren = canCollapseMarginAfterWithChildren();

    m_quirkContainer = block.isRenderTableCell() || block.isBody();

    // A block-start margin that our containing block trims away must not be collapsed with our children's
    // margins either, even though it is still part of our margin box. The side the containing block trims is
    // expressed in its own writing mode, so it is only our block-start margin when we share that writing mode:
    // for a block-opposing or perpendicular box it is a different edge, which does not seed the margins below.
    auto blockStartMarginIsTrimmed = [&] {
        if (block.isWritingModeRoot())
            return false;
        CheckedPtr containingBlock = dynamicDowncast<RenderBlockFlow>(block.parent());
        return containingBlock && containingBlock->shouldTrimChildMargin(Style::MarginTrimSide::BlockStart, block);
    };
    auto canCollapseOwnMarginBeforeWithChildren = m_canCollapseMarginBeforeWithChildren && !blockStartMarginIsTrimmed();
    m_positiveMargin = canCollapseOwnMarginBeforeWithChildren ? block.maxPositiveMarginBefore() : 0_lu;
    m_negativeMargin = canCollapseOwnMarginBeforeWithChildren ? block.maxNegativeMarginBefore() : 0_lu;
}

RenderBlockFlow::MarginInfo::MarginInfo(bool canCollapseWithChildren, bool canCollapseMarginBeforeWithChildren, bool canCollapseMarginAfterWithChildren, bool quirkContainer, bool atBeforeSideOfBlock, bool atAfterSideOfBlock,  bool hasMarginBeforeQuirk, bool hasMarginAfterQuirk, bool determinedMarginBeforeQuirk, LayoutUnit positiveMargin, LayoutUnit negativeMargin)
    : m_canCollapseWithChildren(canCollapseWithChildren)
    , m_canCollapseMarginBeforeWithChildren(canCollapseMarginBeforeWithChildren)
    , m_canCollapseMarginAfterWithChildren(canCollapseMarginAfterWithChildren)
    , m_quirkContainer(quirkContainer)
    , m_atBeforeSideOfBlock(atBeforeSideOfBlock)
    , m_atAfterSideOfBlock(atAfterSideOfBlock)
    , m_hasMarginBeforeQuirk(hasMarginBeforeQuirk)
    , m_hasMarginAfterQuirk(hasMarginAfterQuirk)
    , m_determinedMarginBeforeQuirk(determinedMarginBeforeQuirk)
    , m_positiveMargin(positiveMargin)
    , m_negativeMargin(negativeMargin)
{
}

RenderBlockFlow::RenderBlockFlow(Type type, Element& element, UniqueRef<Style::ComputedStyle>&& style, OptionSet<BlockFlowFlag> flags)
    : RenderBlock(type, element, WTF::move(style), { }, flags)
    , m_widthForTextAutosizing(-1)
    , m_lineCountForTextAutosizing(NOT_SET)
{
    ASSERT(isRenderBlockFlow());
    setChildrenInline(true);
}

RenderBlockFlow::RenderBlockFlow(Type type, Document& document, UniqueRef<Style::ComputedStyle>&& style, OptionSet<BlockFlowFlag> flags)
    : RenderBlock(type, document, WTF::move(style), { }, flags)
    , m_widthForTextAutosizing(-1)
    , m_lineCountForTextAutosizing(NOT_SET)
{
    ASSERT(isRenderBlockFlow());
    setChildrenInline(true);
}

// Do not add any code in below destructor. Add it to willBeDestroyed() instead.
RenderBlockFlow::~RenderBlockFlow() = default;

void RenderBlockFlow::willBeDestroyed()
{
    RenderBlock::willBeDestroyed();
}

RenderMultiColumnFlow* RenderBlockFlow::multiColumnFlowSlowCase() const
{
    return rareBlockFlowData()->m_multiColumnFlow.get();
}

CheckedPtr<RenderBlockFlow> RenderBlockFlow::previousSiblingWithOverhangingFloats(bool& parentHasFloats) const
{
    // Attempt to locate a previous sibling with overhanging floats. We skip any elements that are
    // out of flow (like floating/positioned elements), and we also skip over any objects that may have shifted
    // to avoid floats.
    parentHasFloats = false;
    for (CheckedPtr sibling = previousSibling(); sibling; sibling = sibling->previousSibling()) {
        if (auto* siblingBlock = dynamicDowncast<RenderBlockFlow>(*sibling)) {
            if (!siblingBlock->avoidsFloats())
                return siblingBlock;
        }
        if (sibling->isFloating())
            parentHasFloats = true;
    }
    return nullptr;
}

void RenderBlockFlow::rebuildPlacedFloatsFromIntrudingFloats()
{
    if (protect(layoutContext())->isSkippedContentRootForLayout(*this)) {
        if (containsFloats()) {
            clearPlacedFloats();
            for (CheckedRef descendant : descendantsOfType<RenderBlockFlow>(*this))
                descendant->clearPlacedFloats();
        }
        return;
    }

    auto mayHaveStalePlacedFloats = [&] {
        if (style().isSkippedRootOrSkippedContent())
            return true;
        if (auto wasSkipped = wasSkippedDuringLastLayoutDueToContentVisibility())
            return *wasSkipped;
        return false;
    };
    if (mayHaveStalePlacedFloats())
        m_placedFloats = nullptr;

    HashSet<CheckedPtr<RenderBox>> oldIntrudingFloatSet;

    if (m_placedFloats) {
        if (!childrenInline()) {
            for (auto& floatItem : m_placedFloats->list()) {
                CheckedRef floatBox = downcast<RenderBox>(*protect(floatItem.layoutBox())->rendererForIntegration());
                if (!floatBox->isDescendantOf(this))
                    oldIntrudingFloatSet.add(floatBox.ptr());
            }
        }
        clearPlacedFloats();
    }

    // Inline blocks are covered by the isBlockLevelReplacedOrAtomicInline() check in the avoidFloats method.
    if (avoidsFloats() || isDocumentElementRenderer() || isRenderView() || isFloatingOrOutOfFlowPositioned() || isRenderTableCell()) {
        if (!oldIntrudingFloatSet.isEmpty())
            markAllDescendantsWithFloatsForLayout();
        return;
    }

    auto parentBlock = [&]() -> CheckedPtr<RenderBlockFlow> {
        if (auto* blockFlowParent = dynamicDowncast<RenderBlockFlow>(parent()))
            return blockFlowParent;
        if (parent() && parent()->isInlineBox())
            return dynamicDowncast<RenderBlockFlow>(protect(parent())->containingBlock());
        // We should not process floats if the parent node is not a RenderBlock. Otherwise, we will add
        // floats in an invalid context. This will cause a crash arising from a bad cast on the parent.
        // See <rdar://problem/8049753>, where float property is applied on a text node in a SVG.
        return { };
    }();
    if (!parentBlock)
        return;

    // First add in floats from the parent. Self-collapsing blocks let their parent track any floats that intrude into
    // them (as opposed to floats they contain themselves) so check for those here too. If margin collapsing has moved
    // us up past the top a previous sibling then we need to check for floats from the parent too.
    bool parentHasFloats = false;
    CheckedPtr previousBlock = previousSiblingWithOverhangingFloats(parentHasFloats);
    LayoutUnit logicalTopOffset = logicalTop();
    bool parentHasIntrudingFloats = !parentHasFloats && (!previousBlock  || previousBlock->isSelfCollapsingBlock() || previousBlock->logicalTop() > logicalTopOffset) && parentBlock->lowestFloatLogicalBottom() > logicalTopOffset;
    if (parentHasFloats || parentHasIntrudingFloats)
        addIntrudingFloats(parentBlock.get(), parentBlock.get(), parentBlock->logicalLeftOffsetForContent(), logicalTopOffset);

    // Add overhanging floats from the previous RenderBlock, but only if it has a float that intrudes into our space.    
    if (previousBlock) {
        logicalTopOffset -= previousBlock->logicalTop();
        if (previousBlock->lowestFloatLogicalBottom() > logicalTopOffset)
            addIntrudingFloats(previousBlock, parentBlock.get(), 0, logicalTopOffset);
    }

    if (!childrenInline() && !oldIntrudingFloatSet.isEmpty()) {
        // If there are previously intruding floats that no longer intrude, then children with floats
        // should also get layout because they might need their float lists cleared.
        if (m_placedFloats->list().size() < oldIntrudingFloatSet.size())
            markAllDescendantsWithFloatsForLayout();
        else {
            for (auto& floatItem : m_placedFloats->list()) {
                oldIntrudingFloatSet.remove(protect(&downcast<RenderBox>(*protect(floatItem.layoutBox())->rendererForIntegration())));
                if (oldIntrudingFloatSet.isEmpty())
                    break;
            }
            if (!oldIntrudingFloatSet.isEmpty())
                markAllDescendantsWithFloatsForLayout();
        }
    }
}

void RenderBlockFlow::adjustIntrinsicLogicalWidthsForColumns(LayoutUnit& minLogicalWidth, LayoutUnit& maxLogicalWidth) const
{
    if (!style().columnCount().isAuto() || !style().columnWidth().isAuto()) {
        // The min/max intrinsic widths calculated really tell how much space elements need when
        // laid out inside the columns. In order to eventually end up with the desired column width,
        // we need to convert them to values pertaining to the multicol container.
        int columnCount = style().columnCount().tryValue().value_or(1).value;
        LayoutUnit columnWidth;
        LayoutUnit colGap = columnGap();
        LayoutUnit gapExtra = (columnCount - 1) * colGap;
        if (auto columnWidthLength = style().columnWidth().tryLength()) {
            columnWidth = Style::evaluate<LayoutUnit>(*columnWidthLength, style().usedZoomForLength());
            minLogicalWidth = std::min(minLogicalWidth, columnWidth);
        } else
            minLogicalWidth = minLogicalWidth * columnCount + gapExtra;
        // FIXME: If column-count is auto here, we should resolve it to calculate the maximum
        // intrinsic width, instead of pretending that it's 1. The only way to do that is by
        // performing a layout pass, but this is not an appropriate time or place for layout. The
        // good news is that if height is unconstrained and there are no explicit breaks, the
        // resolved column-count really should be 1.
        maxLogicalWidth = std::max(maxLogicalWidth, columnWidth) * columnCount + gapExtra;
    }
}

std::pair<LayoutUnit, LayoutUnit> RenderBlockFlow::computeIntrinsicLogicalWidthContributions()
{
    if (CheckedPtr lineLayout = inlineLayout())
        lineLayout->resetIntrinsicWidthConstraints();
    return RenderBlock::computeIntrinsicLogicalWidthContributions();
}

std::pair<LayoutUnit, LayoutUnit> RenderBlockFlow::computeIntrinsicLogicalWidths() const
{
    auto minLogicalWidth = LayoutUnit { };
    auto maxLogicalWidth = LayoutUnit { };

    bool needAdjustIntrinsicLogicalWidthsForColumns = true;
    if (shouldApplySizeOrInlineSizeContainment()) {
        if (auto width = explicitIntrinsicInnerLogicalWidth()) {
            minLogicalWidth = width.value();
            maxLogicalWidth = width.value();
            needAdjustIntrinsicLogicalWidthsForColumns = false;
        }
    } else if (childrenInline())
        std::tie(minLogicalWidth, maxLogicalWidth) = computeInlineIntrinsicLogicalWidths();
    else
        std::tie(minLogicalWidth, maxLogicalWidth) = computeBlockIntrinsicLogicalWidths();

    maxLogicalWidth = std::max(minLogicalWidth, maxLogicalWidth);

    if (needAdjustIntrinsicLogicalWidthsForColumns)
        adjustIntrinsicLogicalWidthsForColumns(minLogicalWidth, maxLogicalWidth);

    auto resetMinimumWidthForMarqueeIfApplicable = [&] {
        if (style().textWrapMode() != TextWrapMode::NoWrap || !layer())
            return;
        auto* scrollableArea = layer()->scrollableArea();
        if (!scrollableArea || !scrollableArea->marquee() || !scrollableArea->marquee()->isHorizontal())
            return;
        // A horizontal marquee has no minimum width.
        minLogicalWidth = { };
    };
    resetMinimumWidthForMarqueeIfApplicable();

    if (auto* cell = dynamicDowncast<RenderTableCell>(*this)) {
        auto [tableCellWidth, usedZoom] = cell->styleOrColLogicalWidth();
        if (auto fixedTableCellWidth = tableCellWidth.tryFixed(); fixedTableCellWidth && fixedTableCellWidth->isPositive())
            maxLogicalWidth = std::max(minLogicalWidth, adjustContentBoxLogicalWidthForBoxSizing(tableCellWidth, LayoutUnit { fixedTableCellWidth->resolveZoom(usedZoom) }, 0_lu));
    }

    auto scrollbarWidth = intrinsicScrollbarLogicalWidthIncludingGutter();
    return { minLogicalWidth + scrollbarWidth, maxLogicalWidth + scrollbarWidth };
}

bool RenderBlockFlow::recomputeLogicalWidthAndColumnWidth()
{
    bool changed = recomputeLogicalWidth();

    LayoutUnit oldColumnWidth = computedColumnWidth();
    computeColumnCountAndWidth();
    
    return changed || oldColumnWidth != computedColumnWidth();
}

LayoutUnit RenderBlockFlow::columnGap() const
{
    if (style().columnGap().isNormal())
        return LayoutUnit(style().fontDescription().usedSize()); // "1em" is recommended as the normal gap setting. Matches <p> margins.
    return Style::evaluate<LayoutUnit>(style().columnGap(), contentBoxLogicalWidth(), style().usedZoomForLength());
}

void RenderBlockFlow::computeColumnCountAndWidth()
{
    // Calculate our column width and column count.
    // FIXME: Can overflow on fast/block/float/float-not-removed-from-next-sibling4.html, see https://bugs.webkit.org/show_bug.cgi?id=68744
    unsigned desiredColumnCount = 1;
    LayoutUnit desiredColumnWidth = contentBoxLogicalWidth();

    // For now, we don't support multi-column layouts when printing, since we have to do a lot of work for proper pagination.
    if (documentState().paginated || (style().columnCount().isAuto() && style().columnWidth().isAuto()) || !style().hasInlineColumnAxis()) {
        setComputedColumnCountAndWidth(desiredColumnCount, desiredColumnWidth);
        return;
    }

    LayoutUnit availWidth = desiredColumnWidth;
    LayoutUnit colGap = columnGap();
    LayoutUnit colWidth = std::max(1_lu, Style::evaluate<LayoutUnit>(style().columnWidth().tryLength().value_or(0_css_px), style().usedZoomForLength()));
    unsigned colCount = std::max<unsigned>(1, style().columnCount().tryValue().value_or(1).value);

    if (style().columnWidth().isAuto() && !style().columnCount().isAuto()) {
        desiredColumnCount = colCount;
        desiredColumnWidth = std::max<LayoutUnit>(0, (availWidth - ((desiredColumnCount - 1) * colGap)) / desiredColumnCount);
    } else if (!style().columnWidth().isAuto() && style().columnCount().isAuto()) {
        desiredColumnCount = std::max<unsigned>(1, ((availWidth + colGap) / (colWidth + colGap)).toUnsigned());
        desiredColumnWidth = ((availWidth + colGap) / desiredColumnCount) - colGap;
    } else {
        desiredColumnCount = std::max<unsigned>(std::min(colCount, ((availWidth + colGap) / (colWidth + colGap)).toUnsigned()), 1);
        desiredColumnWidth = ((availWidth + colGap) / desiredColumnCount) - colGap;
    }
    setComputedColumnCountAndWidth(desiredColumnCount, desiredColumnWidth);
}

bool RenderBlockFlow::willCreateColumns() const
{
    // The following types are not supposed to create multicol context.
    if (isRenderButton() || isRenderFileUploadControl() || isRenderMenuList() || isRenderTextControl() || isRenderListBox())
        return false;
    if (isRenderSVGBlock())
        return false;
    if (style().display() == Style::DisplayType::BlockRuby || style().display() == Style::DisplayType::RubyText)
        return false;
#if ENABLE(MATHML)
    if (isRenderMathMLBlock())
        return false;
#endif // ENABLE(MATHML)

    if (!firstChild())
        return false;

    if (style().pseudoElementType())
        return false;

    // If overflow-y is set to paged-x or paged-y on the body or html element, we'll handle the paginating in the RenderView instead.
    if ((style().overflowY() == Overflow::PagedX || style().overflowY() == Overflow::PagedY) && !(isDocumentElementRenderer() || isBody()))
        return true;

    if (!style().specifiesColumns())
        return false;

    // column-axis with opposite writing direction initiates MultiColumnFlow.
    if (!style().hasInlineColumnAxis())
        return true;

    // Non-auto column-width always initiates MultiColumnFlow.
    if (!style().columnWidth().isAuto())
        return true;
    // Non-auto column-count always initiates MultiColumnFlow (except in iBooks, see bug 314330).
#if PLATFORM(COCOA)
    if (!style().columnCount().isAuto() && (!WTF::CocoaApplication::isAppleBooks() || style().columnCount().tryValue().value() > 1))
#else
    if (!style().columnCount().isAuto())
#endif
        return true;

    ASSERT_NOT_REACHED();
    return false;
}

void RenderBlockFlow::setChildrenInline(bool value)
{
    if (childrenInline() && !value) {
        setLineLayoutPath(UndeterminedPath);
        m_lineLayout = nullptr;
    }

    RenderBlock::setChildrenInline(value);
}

void RenderBlockFlow::layoutBlockWithNoChildren()
{
    ASSERT(!firstChild());

    // Empty block containers produce empty formatting lines which may affect trim-start/end.
    auto textBoxTrimmer = TextBoxTrimmer { *this };
    auto repainter = LayoutRepainter { *this };

    // FIXME: Instead of taking floats from previous sibling and forwarding them to next unconditionally, we should completely skip these empty block containers.
    rebuildPlacedFloatsFromIntrudingFloats();

    auto computeInlineAxisSize =[&] {
        updateLogicalWidth();
    };
    computeInlineAxisSize();

    auto computeBlockAxisSize =[&] {
        CheckedRef style = this->style();

        if (!is<RenderTableCell>(*this)) {
            initMaxMarginValues();
            setHasMarginBeforeQuirk(style->marginBefore().hasQuirk());
            setHasMarginAfterQuirk(style->marginAfter().hasQuirk());
        }
        setLogicalHeight(borderAndPaddingLogicalHeight() + scrollbarLogicalHeight() + (hasLineIfEmpty() ? lineHeight() : 0_lu));
        updateLogicalHeight();
    };
    computeBlockAxisSize();

    auto computeOverflow = [&] {
        clearOverflow();
        addVisualEffectOverflow();
        addVisualOverflowFromTheme();
    };
    computeOverflow();

    auto updateLayerProperties = [&] {
        updateLayerTransform();
    };
    if (hasLayer())
        updateLayerProperties();

    repainter.repaintAfterLayout();
}

void RenderBlockFlow::layoutBlock(RelayoutChildren relayoutChildren, LayoutUnit pageLogicalHeight)
{
    ASSERT(needsLayout());

    if (relayoutChildren == RelayoutChildren::No && simplifiedLayout())
        return;

    auto isPaginated = [&] {
        // FIXME: RenderMarquee::computePosition may trigger layout by calling min/maxContentLogicalWidthContribution during didLayout.
        if (auto* layoutState = view().frameView().layoutContext().layoutState())
            return layoutState->isPaginated();
        return false;
    }();

    if (!firstChild() && !isPaginated && !is<RenderMultiColumnSet>(*this) && (parent() && parent()->isBlockContainer()))
        return layoutBlockWithNoChildren();

    LayoutRepainter repainter(*this);

    // Before computing our logical width, dirty the preferred widths of any percent-height
    // descendants with intrinsic aspect ratios. Our height may have changed, and those
    // descendants' preferred widths depend on our height transitively (via height: % and
    // aspect ratio). This must happen before recomputeLogicalWidthAndColumnWidth() so that
    // a shrink-to-fit width (e.g., a float) picks up the updated preferred widths. Descendants that resolve their
    // percentage against a basis that hasn't changed since they were last dirtied are left alone.
    dirtyForLayoutFromPercentageHeightDescendantsIfBasisChanged();

    if (recomputeLogicalWidthAndColumnWidth())
        relayoutChildren = RelayoutChildren::Yes;

    if (auto* layoutState = view().frameView().layoutContext().layoutState(); layoutState && layoutState->legacyLineClamp() && !isFieldset())
        relayoutChildren = RelayoutChildren::Yes;

    rebuildPlacedFloatsFromIntrudingFloats();

    LayoutUnit previousHeight = logicalHeight();
    // FIXME: should this start out as borderAndPaddingLogicalHeight() + scrollbarLogicalHeight(),
    // for consistency with other render classes?
    resetLogicalHeightBeforeLayoutIfNeeded();

    bool pageLogicalHeightChanged = false;
    checkForPaginationLogicalHeightChange(relayoutChildren, pageLogicalHeight, pageLogicalHeightChanged);

    LayoutUnit repaintLogicalTop;
    LayoutUnit repaintLogicalBottom;
    LayoutUnit maxFloatLogicalBottom;
    LayoutUnit pageRemaining;
    CheckedRef styleToUse = style();
    do {
        LayoutStateMaintainer statePusher(*this, locationOffset(), isTransformed() || hasReflection() || styleToUse->writingMode().isBlockFlipped(), pageLogicalHeight, pageLogicalHeightChanged);

        preparePaginationBeforeBlockLayout(relayoutChildren);
        if (isPaginated)
            pageRemaining = pageLogicalHeightForOffset(0_lu);

        // We use four values, maxTopPos, maxTopNeg, maxBottomPos, and maxBottomNeg, to track
        // our current maximal positive and negative margins. These values are used when we
        // are collapsed with adjacent blocks, so for example, if you have block A and B
        // collapsing together, then you'd take the maximal positive margin from both A and B
        // and subtract it from the maximal negative margin from both A and B to get the
        // true collapsed margin. This algorithm is recursive, so when we finish layout()
        // our block knows its current maximal positive/negative values.
        //
        // Start out by setting our margin values to our current margins. Table cells have
        // no margins, so we don't fill in the values for table cells.
        bool isCell = isRenderTableCell();
        if (!isCell) {
            initMaxMarginValues();

            setHasMarginBeforeQuirk(styleToUse->marginBefore().hasQuirk());
            setHasMarginAfterQuirk(styleToUse->marginAfter().hasQuirk());
            setPaginationStrut(0);
        }
        if (!firstChild() && !isAnonymousBlock())
            setChildrenInline(true);
        dirtyForLayoutFromPercentageHeightDescendantsIfBasisChanged();
        layoutInFlowChildren(relayoutChildren, previousHeight, repaintLogicalTop, repaintLogicalBottom, maxFloatLogicalBottom);
        // Expand our intrinsic height to encompass floats.
        LayoutUnit toAdd = borderAndPaddingAfter() + scrollbarLogicalHeight();
        if (lowestFloatLogicalBottom() > (logicalHeight() - toAdd) && createsNewFormattingContext() && !establishesLineClampContainer())
            setLogicalHeight(lowestFloatLogicalBottom() + toAdd);
        if (shouldBreakAtLineToAvoidWidow()) {
            setEverHadLayout();
            continue;
        }
        break;
    } while (true);

    if (relayoutForPagination()) {
        ASSERT(!shouldBreakAtLineToAvoidWidow());
        return;
    }

    // Calculate our new height.
    LayoutUnit oldHeight = logicalHeight();
    auto afterPaddingEdge = paddingBoxLogicalBottom();

    // Size containment lays the box out "as if it had no contents".
    auto autoHeight = logicalHeightForSizeContainment().value_or(oldHeight);
    updateLogicalHeight();
    LayoutUnit newHeight = logicalHeight();

    auto undoBottomMarginCollapsingIfNeeded = [&] {
        auto positiveMarginAfter = std::max(0_lu, marginAfter(writingMode()));
        auto negativeMarginAfter = std::max(0_lu, -marginAfter(writingMode()));
        auto marginAfterHasQuirk = style().marginAfter().hasQuirk();
        // The after-margin of this block is still its own margin: either no child margin was propagated into it, or the propagated one changed nothing.
        if (maxPositiveMarginAfter() == positiveMarginAfter && maxNegativeMarginAfter() == negativeMarginAfter && hasMarginAfterQuirk() == marginAfterHasQuirk)
            return;
        auto lastChildMarginCollapsesThrough = [&] {
            // "For the purpose of margin collapsing (CSS 2 § 8.3.1 Collapsing margins), if the block axis is the ratio-dependent axis,
            // it is not considered to have a computed block-size of auto." https://drafts.csswg.org/css-sizing-4/#aspect-ratio-margin-collapse
            if (shouldComputeLogicalHeightFromAspectRatio())
                return false;
            // The last child's bottom margin does not collapse through the block when min-height or max-height makes
            // the block's height differ from its auto height.
            return constrainLogicalHeightByMinMax(autoHeight, autoHeight - borderAndPaddingLogicalHeight()) == autoHeight;
        };
        if (lastChildMarginCollapsesThrough())
            return;
        // Reset the propagated after-margin to the block's own margin.
        setMaxMarginAfterValues(positiveMarginAfter, negativeMarginAfter);
        setHasMarginAfterQuirk(marginAfterHasQuirk);
    };
    undoBottomMarginCollapsingIfNeeded();

    LayoutUnit alignContentShift;
    auto shouldApplyAlignContent = [&] {
        // Alignment isn't supported when fragmenting.
        if (isPaginated && pageRemaining <= newHeight)
            return false;
        // Table cell alignment is handled in RenderTableCell::computeIntrinsicPadding.
        if (isRenderTableCell())
            return false;
        if (protect(layoutContext())->isSkippedContentRootForLayout(*this))
            return false;
        return elementName() != ElementName::HTML_input || isRenderButton();
    };
    if (shouldApplyAlignContent()) {
        alignContentShift = shiftForAlignContent(oldHeight, repaintLogicalTop, repaintLogicalBottom);
        afterPaddingEdge += alignContentShift;
        if (alignContentShift < 0)
            ensureRareBlockFlowData().m_alignContentShift = alignContentShift;
    } else if (hasRareBlockFlowData())
        rareBlockFlowData()->m_alignContentShift = { };

    {
        // FIXME: This could be removed once relayoutForPagination() either stop recursing or we manage to
        // re-order them.
        LayoutStateMaintainer statePusher(*this, locationOffset(), isTransformed() || hasReflection() || styleToUse->writingMode().isBlockFlipped(), pageLogicalHeight, pageLogicalHeightChanged);

        if (oldHeight != newHeight) {
            if (oldHeight > newHeight && maxFloatLogicalBottom > newHeight && !childrenInline()) {
                // One of our children's floats may have become an overhanging float for us. We need to look for it.
                for (CheckedRef blockFlow : childrenOfType<RenderBlockFlow>(*this)) {
                    if (blockFlow->isFloatingOrOutOfFlowPositioned())
                        continue;
                    if (blockFlow->lowestFloatLogicalBottom() + blockFlow->logicalTop() > newHeight)
                        addOverhangingFloats(blockFlow);
                }
            }
        }

        // Add overflow from children (unless we're multi-column, since in that case all our child overflow is clipped anyway).
        auto contentArea = blockStartRelativeContentBoxRect();
        if (writingMode().isHorizontal())
            contentArea.shiftMaxYEdgeTo(afterPaddingEdge - paddingAfter());
        else
            contentArea.shiftMaxXEdgeTo(afterPaddingEdge - paddingAfter());
        updateInFlowDescendantTransformsAfterLayout();
        computeInFlowOverflow(contentArea, isHorizontalWritingMode() ? ComputeOverflowOptions::MarginsExtendContentAreaX : ComputeOverflowOptions::MarginsExtendContentAreaY);

        if (isDocumentElementRenderer() || previousHeight != newHeight || alignContentShift)
            layoutOutOfFlowBoxes(RelayoutChildren::Yes);
        else
            layoutOutOfFlowBoxes(relayoutChildren);
        addOverflowFromOutOfFlowBoxes();
    }

    auto* state = view().frameView().layoutContext().layoutState();
    if (state && state->pageLogicalHeight())
        setPageLogicalOffset(state->pageLogicalOffset(this, logicalTop()));

    updateLayerTransform();

    // FIXME: This repaint logic should be moved into a separate helper function!
    // Repaint with our new bounds if they are different from our old bounds.
    bool didFullRepaint = repainter.repaintAfterLayout();
    if (!didFullRepaint && repaintLogicalTop != repaintLogicalBottom && (usedStyle().visibility() == UsedVisibility::Visible || enclosingLayer()->hasVisibleContent())) {
        // FIXME: We could tighten up the left and right invalidation points if we let layoutInlineChildren fill them in based off the particular lines
        // it had to lay out. We wouldn't need the hasNonVisibleOverflow() hack in that case either.
        LayoutUnit repaintLogicalLeft = logicalLeftVisualOverflow();
        LayoutUnit repaintLogicalRight = logicalRightVisualOverflow();
        if (hasNonVisibleOverflow()) {
            // If we have clipped overflow, we should use layout overflow as well, since visual overflow from lines didn't propagate to our block's overflow.
            // Note the old code did this as well but even for overflow:visible. The addition of hasNonVisibleOverflow() at least tightens up the hack a bit.
            // layoutInlineChildren should be patched to compute the entire repaint rect.
            repaintLogicalLeft = std::min(repaintLogicalLeft, logicalLeftLayoutOverflow());
            repaintLogicalRight = std::max(repaintLogicalRight, logicalRightLayoutOverflow());
        }
        
        LayoutRect repaintRect;
        if (isHorizontalWritingMode())
            repaintRect = LayoutRect(repaintLogicalLeft, repaintLogicalTop, repaintLogicalRight - repaintLogicalLeft, repaintLogicalBottom - repaintLogicalTop);
        else
            repaintRect = LayoutRect(repaintLogicalTop, repaintLogicalLeft, repaintLogicalBottom - repaintLogicalTop, repaintLogicalRight - repaintLogicalLeft);

        if (hasNonVisibleOverflow()) {
            // Adjust repaint rect for scroll offset
            repaintRect.moveBy(-scrollPosition());

            // Don't allow this rect to spill out of our overflow box, unless a composited scroller paints the content outside it.
            if (!usesCompositedScrolling())
                repaintRect.intersect(LayoutRect(LayoutPoint(), borderBoxSize()));
        }

        // Make sure the rect is still non-empty after intersecting for overflow above
        if (!repaintRect.isEmpty()) {
            repaintRectangle(repaintRect); // We need to do a partial repaint of our content.
            if (hasReflection())
                repaintRectangle(reflectedRect(repaintRect));
        }
    }
}

static bool formattingContextRootIntrinsicLogicalWidthsDependOnOwnHeight(const RenderBlock& formattingContextRoot)
{
    ASSERT(formattingContextRoot.createsNewFormattingContext());

    if (auto* grid = dynamicDowncast<RenderGrid>(formattingContextRoot))
        return grid->intrinsicLogicalWidthsDependOnLogicalHeight();
    if (auto* flexBox = dynamicDowncast<RenderFlexibleBox>(formattingContextRoot)) {
        if (flexBox->intrinsicLogicalWidthsDependOnLogicalHeight())
            return true;
        // Otherwise, the dependency comes from the cross-size override of a stretched aspect-ratio item, which
        // is only applied to a flex item when hasDefiniteCrossSizeForFlexItem(item) is true, which per
        // https://drafts.csswg.org/css-flexbox/#definite-sizes section 9.8.1 requires a single-line
        // flex container:
        //   "If a single-line flex container has a definite cross size, the automatic preferred outer
        //    cross size of any stretched flex items is the flex container's inner cross size (clamped
        //    to the flex item's min and max cross size) and is considered definite."
        // In multi-line containers each line's cross size is driven by its own items, so the
        // container's preferred widths cannot depend on its own height through this mechanism.
        if (FlexFormattingUtils::isMultiline(*flexBox))
            return false;
        if (FlexFormattingUtils::hasStretchedFlexItemWithAspectRatio(*flexBox))
            return true;
    }
    return false;
}

void RenderBlockFlow::dirtyForLayoutFromPercentageHeightDescendant(RenderBox& descendant)
{
    // Let's not dirty the height percentage descendant when it has an absolutely positioned containing block ancestor. We should be able to dirty such boxes through the regular invalidation logic.
    for (CheckedPtr ancestor = descendant.containingBlock(); ancestor && ancestor != this; ancestor = ancestor->containingBlock()) {
        if (ancestor->isOutOfFlowPositioned())
            return;
    }

    // When the descendant is itself a formatting context root whose preferred widths depend on its own
    // height (e.g. a flex container with a stretched aspect-ratio item that takes a cross-size override
    // from the container), our height change can leave its cached preferred widths stale.
    if (CheckedPtr formattingContextRoot = dynamicDowncast<RenderBlock>(descendant); formattingContextRoot && formattingContextRoot->createsNewFormattingContext()
        && formattingContextRootIntrinsicLogicalWidthsDependOnOwnHeight(*formattingContextRoot))
        descendant.invalidateContentLogicalWidths();

    for (CheckedPtr<RenderElement> renderer = &descendant; renderer && renderer != this && !renderer->normalChildNeedsLayout(); renderer = renderer->container()) {
        renderer->setChildNeedsLayout(MarkingBehavior::OnlyThis);
        if (CheckedPtr renderBox = dynamicDowncast<RenderBox>(*renderer)) {
            // If the width of an image is affected by the height of a child (e.g., an image with an aspect ratio),
            // then we have to dirty preferred widths, since even enclosing blocks can become dirty as a result.
            // (A horizontal flexbox that contains an inline image wrapped in an anonymous block for example.)
            if (renderBox->hasNaturalAspectRatio() || renderBox->style().aspectRatio().hasRatio())
                renderBox->invalidateContentLogicalWidths();
            // Also propagate into nested percent-height descendants: a block whose percent-height
            // children themselves have percent-height replaced elements with aspect ratios (e.g.
            // #target -> div[height:100%] -> canvas[height:100%]) needs its own descendants dirtied
            // so that the preferred widths cascade correctly up the tree.
            if (CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(*renderBox))
                blockFlow->dirtyForLayoutFromPercentageHeightDescendants();
        }
    }
}

void RenderBlockFlow::dirtyForLayoutFromPercentageHeightDescendants()
{
    auto* descendants = percentHeightDescendants();
    if (!descendants)
        return;

    for (CheckedRef descendant : *descendants)
        dirtyForLayoutFromPercentageHeightDescendant(descendant);
}

void RenderBlockFlow::dirtyForLayoutFromPercentageHeightDescendantsIfBasisChanged()
{
    auto* descendants = percentHeightDescendants();
    if (!descendants) {
        // Descendants registered later resolve against the basis at that time, so forget the recorded one.
        if (hasRareBlockFlowData())
            rareBlockFlowData()->m_hasPercentageBasisForDescendants = false;
        return;
    }

    // Skip the descendants that resolve against this block's percentage basis when it is unchanged since they were last
    // dirtied. Keep dirtying the ones that may depend on something else: those of table cells and of the RenderView (which
    // also holds stretch and -webkit-fill-available boxes that resolve against other blocks), those across a writing-mode
    // change, out-of-flow tables, and in quirks mode those that skipped a non-anonymous containing block.
    auto percentageBasis = availableLogicalHeightForPercentageComputation();
    auto& rareData = ensureRareBlockFlowData();
    bool percentageBasisIsUnchanged = !isRenderTableCell() && !isRenderView() && rareData.m_hasPercentageBasisForDescendants && rareData.m_percentageBasisForDescendants == percentageBasis;
    rareData.m_percentageBasisForDescendants = percentageBasis;
    rareData.m_hasPercentageBasisForDescendants = true;
    bool inQuirksMode = documentState().inQuirksMode();

    auto resolvesOnlyAgainstPercentageBasis = [&](const RenderBox& descendant) {
        // See RenderBox::computePercentageLogicalHeightGeneric().
        if (descendant.isRenderTable() && descendant.isOutOfFlowPositioned())
            return false;
        bool isHorizontal = descendant.isHorizontalWritingMode();
        for (CheckedPtr containingBlock = descendant.containingBlock(); containingBlock; containingBlock = containingBlock->containingBlock()) {
            if (containingBlock->isHorizontalWritingMode() != isHorizontal)
                return false;
            if (containingBlock == this)
                return true;
            if (inQuirksMode && !containingBlock->isAnonymous())
                return false;
        }
        return false;
    };

    for (CheckedRef descendant : *descendants) {
        if (percentageBasisIsUnchanged && resolvesOnlyAgainstPercentageBasis(descendant))
            continue;
        dirtyForLayoutFromPercentageHeightDescendant(descendant);
    }
}

LayoutUnit RenderBlockFlow::shiftForAlignContent(LayoutUnit intrinsicLogicalHeight, LayoutUnit& repaintLogicalTop, LayoutUnit& repaintLogicalBottom)
{
    if (CheckedPtr inlineLayout = this->inlineLayout()) {
        auto contentTopAndBottomBeforeAlignment = inlineContentTopAndBottomIncludingInkOverflow();
        auto borderPaddingAndScrollbarLogicalHeight = borderAndPaddingLogicalHeight() + scrollbarLogicalHeight();
        auto space = inlineLayout->applyAlignContent(logicalHeight() - borderPaddingAndScrollbarLogicalHeight, intrinsicLogicalHeight - borderPaddingAndScrollbarLogicalHeight);
        auto contentTopAndBottomAfterAlignment = inlineContentTopAndBottomIncludingInkOverflow();
        if (contentTopAndBottomAfterAlignment != contentTopAndBottomBeforeAlignment) {
            repaintLogicalTop = std::min(repaintLogicalTop, LayoutUnit::fromFloatFloor(std::min(contentTopAndBottomBeforeAlignment.first, contentTopAndBottomAfterAlignment.first)));
            repaintLogicalBottom = std::max(repaintLogicalBottom, LayoutUnit::fromFloatCeil(std::max(contentTopAndBottomBeforeAlignment.second, contentTopAndBottomAfterAlignment.second)));
        }
        return space;
    }

    auto alignment = usedStyle().alignContent();

    // Exit if no alignment necessary.
    if (alignment.isNormal() || alignment.isStartward())
        return 0_lu;

    // Calculate alignment shift.
    LayoutUnit computedLogicalHeight = logicalHeight();
    LayoutUnit space = computedLogicalHeight - intrinsicLogicalHeight;
    if (space <= 0) {
        bool overflowIsSafe = (alignment.overflow() == OverflowAlignment::Default && !isScrollContainerY())
            || alignment.overflow() == OverflowAlignment::Safe
            || alignment.position() == ContentPosition::Normal;
        if (overflowIsSafe)
            return 0_lu; // Floored at zero; we're done
    }
    if (alignment.isCentered())
        space = space / 2;

    // Now shift all our content.
    for (CheckedPtr child = firstChildBox(); child; child = child->nextSiblingBox()) {
        // A float is in our float list too and moves with it below, so leave it alone here.
        if (child->isFloating())
            continue;
        setLogicalTopForChild(*child, logicalTopForChild(*child) + space);
        if (child->isOutOfFlowPositioned() && child->style().hasStaticBlockPosition(isHorizontalWritingMode())) {
            ASSERT(child->layer());
            child->layer()->setStaticBlockPosition(child->layer()->staticBlockPosition() + space);
            child->setChildNeedsLayout(MarkingBehavior::OnlyThis);
        }
    }
    if (m_placedFloats) {
        auto shiftX = isHorizontalWritingMode() ? 0_lu : space;
        auto shiftY = isHorizontalWritingMode() ? space : 0_lu;
        for (size_t index = 0; index < m_placedFloats->list().size(); ++index) {
            m_placedFloats->moveOnBlockAxis(index, space);
            // Only a float this container lays out moves with this container's content. Anything else in the list is a copy of an entry in another box's list.
            CheckedRef floatBox = downcast<RenderBox>(*protect(m_placedFloats->list()[index].layoutBox())->rendererForIntegration());
            if (floatBox->containingBlock() == this)
                floatBox->move(shiftX, shiftY);
        }
    }

    if (space < 0_lu)
        repaintLogicalTop += space;
    else
        repaintLogicalBottom += space;
    return space;
}

bool RenderBlockFlow::establishesLineClampContainer() const
{
    // "If the box is a multicol container, the behavior is the same as continue: auto."
    // https://drafts.csswg.org/css-overflow-4/#continue
    return LineClampUpdater::shouldDiscardOverflow(*this) && !multiColumnFlow();
}

static bool contentFitsWithinMaximumLines(const RenderBlockFlow& lineClampContainer)
{
    // The block ellipsis goes on the last formatted line of the block with the clamped line.
    CheckedPtr<const RenderBlockFlow> blockWithClampedLine;
    for (CheckedPtr<const RenderObject> descendant = &lineClampContainer; descendant; descendant = descendant->nextInPreOrder(&lineClampContainer)) {
        auto* blockFlow = dynamicDowncast<RenderBlockFlow>(*descendant);
        if (blockFlow && blockFlow->childrenInline() && blockFlow->inlineLayout() && blockFlow->inlineLayout()->hasEllipsisInBlockDirectionOnLastFormattedLine()) {
            blockWithClampedLine = blockFlow;
            break;
        }
    }
    if (!blockWithClampedLine || !blockWithClampedLine->inlineLayout()->contentFitsWithinMaximumLines())
        return false;
    for (CheckedPtr<const RenderObject> renderer = blockWithClampedLine.get(); renderer && renderer != &lineClampContainer; renderer = renderer->parent()) {
        CheckedPtr parent = renderer->parent();
        if (parent->isInlineBox())
            continue;
        if (auto* blockFlow = dynamicDowncast<RenderBlockFlow>(*parent); blockFlow && blockFlow->childrenInline()) {
            if (!blockFlow->inlineLayout() || !blockFlow->inlineLayout()->contentFitsWithinMaximumLines())
                return false;
            continue;
        }
        // "A point between two in-flow block-level sibling boxes in the line-clamp container's block formatting context."
        // https://drafts.csswg.org/css-overflow-4/#line-clamp-containers
        if (renderer->nextInFlowSibling())
            return false;
    }
    return true;
}

void RenderBlockFlow::layoutInFlowChildren(RelayoutChildren relayoutChildren, LayoutUnit previousHeight, LayoutUnit& repaintLogicalTop, LayoutUnit& repaintLogicalBottom, LayoutUnit& maxFloatLogicalBottom)
{
    if (!firstChild()) {
        // Empty block containers produce empty formatting lines which may affect trim-start/end.
        auto textBoxTrimmer = TextBoxTrimmer { *this };

        auto logicalHeight = borderAndPaddingLogicalHeight() + scrollbarLogicalHeight();
        if (hasLineIfEmpty())
            logicalHeight += lineHeight();
        setLogicalHeight(logicalHeight);

        repaintLogicalTop = { };
        repaintLogicalBottom = { };
        maxFloatLogicalBottom = { };
        return;
    }

    // FIXME: We should bail out sooner when subtree layout entry point is _inside_ a skipped subtree.
    CheckedRef layoutContext = this->layoutContext();
    if ((layoutContext->isSkippedContentRootForLayout(*this) || layoutContext->isSkippedContentForLayout(*this)) && !(isRenderMultiColumnFlow() || multiColumnFlow())) {
        clearNeedsLayoutForSkippedContent();
        return;
    }

    // With line-clamp, trim-end applies to the last line before the clamp point (see LineBoxBuilder::applyTextBoxTrimOnLineBoxIfNeeded).
    auto didTrimEndAtClampPoint = false;
    {
        auto textBoxTrimmer = TextBoxTrimmer { *this };
        auto lineClampUpdater = LineClampUpdater { *this };
        auto layoutChildren = [&](RelayoutChildren relayoutChildren) {
            if (childrenInline())
                layoutInlineChildren(relayoutChildren, previousHeight, repaintLogicalTop, repaintLogicalBottom);
            else if (LayoutIntegration::canUseForBlockLayout(*this)) {
                LayoutIntegration::BlockLayout { *this }.layout();
                maxFloatLogicalBottom = { };
            } else
                layoutBlockChildren(relayoutChildren, maxFloatLogicalBottom);
        };
        // Content takes its lines off the line-clamp budget as it gets laid out, so content in this line-clamp container's formatting context can't be skipped over.
        auto* layoutState = view().frameView().layoutContext().layoutState();
        auto hasLineClamp = layoutState && layoutState->lineClamp();
        layoutChildren(hasLineClamp ? RelayoutChildren::Yes : relayoutChildren);

        auto relayoutContent = [&] {
            rebuildPlacedFloatsFromIntrudingFloats();
            for (CheckedRef descendant : descendantsOfType<RenderBox>(*this))
                descendant->setNeedsLayout(MarkingBehavior::OnlyThis);
            layoutChildren(RelayoutChildren::Yes);
        };
        auto clampAtAutoClampPointIfNeeded = [&] {
            auto autoClampPoints = lineClampUpdater.autoClampPoints();
            if (autoClampPoints.isEmpty())
                return false;
            // Laid out clamped, block-end margins may still take the line-clamp container past the block size limit (see LineClampUpdater::autoClampPoints).
            // Then the clamp point is the previous one.
            do {
                lineClampUpdater.setAutoClampPoint(autoClampPoints.takeLast());
                relayoutContent();
            } while (!autoClampPoints.isEmpty() && !lineClampUpdater.fitsAutoClampBlockSizeLimit());
            return true;
        };
        auto didClamp = clampAtAutoClampPointIfNeeded();
        if (!didClamp && lineClampUpdater.isAutoLineClampRoot() && lineClampUpdater.hasConstrainedTextWrapContent()) {
            // Nothing got truncated, but the content laid out as if 'text-wrap-style' were 'stable' "must be rebalanced", and
            // "if this rebalancing would cause the logical height of the content to grow, the cutoff point must be reevaluated".
            // https://drafts.csswg.org/css-overflow-4/#line-clamp
            lineClampUpdater.setIsStableTextWrap(false);
            relayoutContent();
            clampAtAutoClampPointIfNeeded();
        } else if (!didClamp && lineClampUpdater.isLineClampRoot() && contentFitsWithinMaximumLines(*this)) {
            // Nothing gets clamped, but this is still a line-clamp container (e.g. its floats are clipped to its block-end content
            // edge), so the content is laid out again with no limit on the number of lines instead of without line-clamp.
            lineClampUpdater.setMaximumLines(std::numeric_limits<size_t>::max());
            relayoutContent();
        }
        auto lineClamp = layoutState ? layoutState->lineClamp() : std::nullopt;
        didTrimEndAtClampPoint = lineClamp && lineClamp->shouldTrimEndAtClampPoint && !lineClamp->maximumLines;
    }

    {
        auto applyTextBoxTrimEndIfNeeded = [&] {
            // The content after the clamp point is not rendered, and laying it out again here would not clamp it.
            if (didTrimEndAtClampPoint)
                return;
            // With block children and blocks-inside-inline, there's no way to tell what the last formatted line is until after we finished laying out the subtree.
            // Dirty the last formatted line (in the last IFC) and issue relayout with forcing trimming the last line if applicable.
            if (CheckedPtr rootForLastFormattedLine = TextBoxTrimmer::lastInlineFormattingContextRootForTrimEnd(*this)) {
                ASSERT(rootForLastFormattedLine != this);
                // FIXME: We should be able to damage the last line only.
                for (CheckedPtr<RenderBoxModelObject> ancestor = rootForLastFormattedLine; ancestor && ancestor != this; ancestor = ancestor->containingBlock())
                    ancestor->setNeedsLayout(MarkingBehavior::OnlyThis);

                auto textBoxTrimmer = TextBoxTrimmer { *this, *rootForLastFormattedLine };
                childrenInline() ? layoutInlineChildren(RelayoutChildren::No, previousHeight, repaintLogicalTop, repaintLogicalBottom) : layoutBlockChildren(RelayoutChildren::No, maxFloatLogicalBottom);
            }
        };
        applyTextBoxTrimEndIfNeeded();
    }
}

static inline bool isSkippedContentRootOrSkippedContent(const RenderBlockFlow& blockFlow)
{
    return isSkippedContentRoot(blockFlow) || blockFlow.isSkippedContent();
}

void RenderBlockFlow::layoutBlockChildren(RelayoutChildren relayoutChildren, LayoutUnit& maxFloatLogicalBottom)
{
    ASSERT(firstChild());

    setLogicalHeight(borderAndPaddingBefore());
    auto* layoutState = view().frameView().layoutContext().layoutState(); 

    // The margin struct caches all our current margin collapsing state.
    auto marginInfo = MarginInfo { *this, MarginInfo::IgnoreScrollbarForAfterMargin::No };

    bool marginTrimBlockStartFromContainingBlock = layoutState->marginTrimBlockStart();
    bool newMarginTrimBlockStartForSubtree = [&] {
        if (style().marginTrim().contains(Style::MarginTrimSide::BlockStart))
            return true;
        if (!marginInfo.canCollapseMarginBeforeWithChildren() && marginTrimBlockStartFromContainingBlock)
            return false;
        return marginTrimBlockStartFromContainingBlock;
    }();

    layoutState->setMarginTrimBlockStart(newMarginTrimBlockStartForSubtree);
    auto resetBlockStartMarginTrimming = WTF::makeScopeExit([&] {
        layoutState->setMarginTrimBlockStart(marginTrimBlockStartFromContainingBlock);
    });

    // Fieldsets need to find their legend and position it inside the border of the object.
    // The legend then gets skipped during normal layout. The same is true for ruby text.
    // It doesn't get included in the normal layout process but is instead skipped.
    layoutExcludedChildren(relayoutChildren);

    LayoutUnit previousFloatLogicalBottom;
    maxFloatLogicalBottom = 0;

    CheckedRef layoutContext = this->layoutContext();
    CheckedPtr next = firstChildBox();

    while (next) {
        CheckedRef child = next.releaseNonNull();
        next = child->nextSiblingBox();

        if (child->isExcludedFromNormalLayout())
            continue; // Skip this child, since it will be positioned by the specialized subclass (fieldsets and ruby runs).

        if (layoutContext->isSkippedContentForLayout(child) && !(isRenderMultiColumnFlow() || multiColumnFlow())) {
            ASSERT(child->isColumnSpanner());

            child->clearNeedsLayout();
            child->clearNeedsLayoutForSkippedContent();
            continue;
        }

        updateBlockChildDirtyBitsBeforeLayout(relayoutChildren, child);

        if (child->isOutOfFlowPositioned()) {
            if (relayoutChildren == RelayoutChildren::Yes && PositionedLayoutConstraints::alignmentDependsOnStaticPositionRectangleSize(child))
                child->setChildNeedsLayout(MarkingBehavior::OnlyThis);
            protect(child->containingBlock())->addOutOfFlowBox(child);
            adjustOutOfFlowBlock(child, marginInfo);
            continue;
        }
        if (child->isFloating()) {
            auto markSiblingsIfIntrudingForLayout = [&] {
                // Let's find out if this float box is (was) intruding to sibling boxes and mark them for layout accordingly. 
                if (!child->selfNeedsLayout() || !child->everHadLayout()) {
                    // At this point the float list is purged, we can't check whether
                    // this is a new or an existing float in this block container.
                    return;
                }
                for (CheckedPtr nextSibling = child->nextSibling(); nextSibling; nextSibling = nextSibling->nextSibling()) {
                    CheckedPtr block = dynamicDowncast<RenderBlockFlow>(*nextSibling);
                    if (!block)
                        continue;
                    if (block->avoidsFloats() && !block->shrinkToAvoidFloats())
                        continue;
                    if (isSkippedContentRootOrSkippedContent(*block) || block->containsFloat(child))
                        block->markAllDescendantsWithFloatsForLayout();
                }
            };
            LineClampUpdater::setIsForcedHidden(child, LineClampUpdater::isAfterClampPoint(child));
            if (child->isForceHiddenByLineClamp()) {
                LineClampUpdater::skipLayoutForForcedHidden(child);
                continue;
            }
            child->setIsClippedByLineClamp(LineClampUpdater::isInsideLineClampContainer(child));
            markSiblingsIfIntrudingForLayout();
            previousFloatLogicalBottom = std::max(previousFloatLogicalBottom, logicalTopForChild(child) + logicalHeightForChild(child) + marginAfterForChild(child));
            insertFloatingBoxAndMarkForLayout(child, marginInfo);
            continue;
        }

        // Lay out the child.
        layoutBlockChild(child, marginInfo, previousFloatLogicalBottom, maxFloatLogicalBottom);

        // What follows this child is after the clamp point.
        if (auto* layoutState = view().frameView().layoutContext().layoutState(); layoutState && layoutState->lineClamp() && layoutState->lineClamp()->clampAfterBox == child.ptr())
            layoutState->setLineClamp(RenderLayoutState::LineClamp { 0, layoutState->lineClamp()->shouldDiscardOverflow, { }, false, false, layoutState->lineClamp()->shouldTrimEndAtClampPoint });
    }
    
    if (style().marginTrim().contains(Style::MarginTrimSide::BlockEnd))
        adjustBlockEndChildrenForMarginTrim();
    // Now do the handling of the bottom of the block, adding in our bottom border/padding and
    // determining the correct collapsed bottom margin information.
    auto borderBoxLogicalHeight = handleAfterSideOfBlock(marginInfo, logicalHeight() - borderAndPaddingBefore());
    setLogicalHeight(borderBoxLogicalHeight);
}

RenderBlockFlow::BlockPositionAndMargin RenderBlockFlow::layoutBlockChildFromInlineLayout(RenderBox& child, LayoutUnit contentHeight, MarginInfo marginInfo)
{
    // Render tree uses block height to track the child block layout position. Set it to the current position before calling layoutBlockChild.
    setLogicalHeight(contentHeight);

    auto* layoutState = view().frameView().layoutContext().layoutState();
    auto applyMarginTrimBlockStartIfApplicable = [&]() -> std::optional<bool> {
        if (!style().marginTrim().contains(Style::MarginTrimSide::BlockStart))
            return { };
        // Only a block that is still at the block-start edge has its margin trimmed; a preceding line or block has already cleared that state.
        if (!marginInfo.canCollapseWithMarginBefore())
            return { };
        auto previousMarginTrimBlockStart = layoutState->marginTrimBlockStart();
        layoutState->setMarginTrimBlockStart(true);
        return previousMarginTrimBlockStart;
    };
    auto previousMarginTrimBlockStart = applyMarginTrimBlockStartIfApplicable();

    auto previousFloatLogicalBottom = LayoutUnit { };
    auto maxFloatLogicalBottom = LayoutUnit { };
    layoutBlockChild(child, marginInfo, previousFloatLogicalBottom, maxFloatLogicalBottom);

    if (previousMarginTrimBlockStart)
        layoutState->setMarginTrimBlockStart(*previousMarginTrimBlockStart);

    return { logicalTopForChild(child), logicalHeight(), marginInfo };
}

void RenderBlockFlow::adjustBlockEndChildrenForMarginTrim()
{
    ASSERT(style().marginTrim().contains(Style::MarginTrimSide::BlockEnd));
    // FIXME: A preceding sibling's block-end margin collapses through a self-collapsing child to the block-end
    // edge, so it is adjoining the trimmed edge and should be trimmed too, but it has already been accumulated
    // into MarginInfo by the time we get here and still contributes to our block size when we cannot collapse
    // with our children. The block-start edge handles the equivalent case with LayoutState::marginTrimBlockStart.
    // The trimmed margins themselves are discarded by marginValuesForChild, but any self collapsing child
    // at the block-end edge still needs its position adjusted to below the last non self-collapsing child in
    // its containing block, so walk back up the container to find them.
    // The children it positions are in flow, so their containing block is the block whose children it walks.
    CheckedPtr<RenderBlockFlow> containingBlock = this;
    CheckedPtr child = lastChildBox();
    while (child) {
        if (child->isExcludedFromNormalLayout() || !child->isInFlow()) {
            child = child->previousSiblingBox();
            continue;
        }

        if (child->isSelfCollapsingBlock()) {
            containingBlock->setLogicalTopForChild(*child, containingBlock->logicalHeight());
            child = child->previousSiblingBox();
        }  else if (CheckedPtr nestedBlock = dynamicDowncast<RenderBlockFlow>(*child); nestedBlock && nestedBlock->isBlockContainer() && !nestedBlock->childrenInline() && !nestedBlock->style().marginTrim().contains(Style::MarginTrimSide::BlockEnd)) {
            // The margins *inside* this nested block are protected so we should not introspect and try to trim any of them.
            if (!MarginInfo { *nestedBlock }.canCollapseMarginAfterWithChildren())
                break;

            containingBlock = nestedBlock;
            child = child->lastChildBox();
        } else
            // We hit another type of block child that doesn't apply to our search. We can just
            // end the search since nothing before this block can affect the bottom margin of the outer one we are trimming for.
            break;
    }
}

void RenderBlockFlow::simplifiedNormalFlowLayout()
{
    if (!childrenInline()) {
        RenderBlock::simplifiedNormalFlowLayout();
        return;
    }

    for (InlineWalker walker(*this); !walker.atEnd(); walker.advance()) {
        CheckedPtr renderer = walker.current();
        if (CheckedPtr box = dynamicDowncast<RenderBox>(renderer); box && box->needsLayout() && !box->isOutOfFlowPositioned())
            box->layoutIfNeeded();
        else if (isAnyOf<RenderText, RenderLineBreak>(renderer) || renderer->isInlineBox())
            renderer->clearNeedsLayout();
    }

    if (CheckedPtr lineLayout = inlineLayout()) {
        if (auto damageRect = lineLayout->updateOverflow())
            repaintRectangle(*damageRect);
    }
}

void RenderBlockFlow::computeAndSetLineLayoutPath()
{
    if (lineLayoutPath() != UndeterminedPath)
        return;
    setLineLayoutPath(InlinePath);
}

LayoutIntegration::LineLayout& RenderBlockFlow::ensureInlineLayout()
{
    if (!inlineLayout())
        m_lineLayout = makeUnique<LayoutIntegration::LineLayout>(*this);
    return *inlineLayout();
}

void RenderBlockFlow::layoutInlineChildren(RelayoutChildren relayoutChildren, LayoutUnit previousHeight, LayoutUnit& repaintLogicalTop, LayoutUnit& repaintLogicalBottom)
{
    layoutExcludedChildren(relayoutChildren);

    computeAndSetLineLayoutPath();

    layoutInlineContent(relayoutChildren, previousHeight, repaintLogicalTop, repaintLogicalBottom);
}

void RenderBlockFlow::performBlockStepSizing(RenderBox& child, LayoutUnit blockStepSizeForChild) const
{
    ASSERT(BlockStepSizing::childHasSupportedStyle(child.style()));

    auto extraSpace = BlockStepSizing::computeExtraSpace(blockStepSizeForChild, logicalMarginBoxHeightForChild(child));
    if (!extraSpace)
        return;

    switch (child.style().blockStepInsert()) {
    case BlockStepInsert::MarginBox:
        BlockStepSizing::distributeExtraSpaceToChildMargins(child, extraSpace, writingMode());
        break;
    case BlockStepInsert::ContentBox:
        BlockStepSizing::distributeExtraSpaceToChildContentArea(child, extraSpace, writingMode());
        break;
    case BlockStepInsert::PaddingBox:
        BlockStepSizing::distributeExtraSpaceToChildPadding(child, extraSpace, writingMode());
        break;
    }
}

void RenderBlockFlow::layoutBlockChild(RenderBox& child, MarginInfo& marginInfo, LayoutUnit& previousFloatLogicalBottom, LayoutUnit& maxFloatLogicalBottom)
{
    // This happens before the child's own layout, so its descendants are already up to date by the time it lays them out.
    LineClampUpdater::setIsForcedHidden(child, LineClampUpdater::isAfterClampPoint(child) || (multiColumnFlow() && multiColumnFlow()->isAfterDiscardedOverflowColumns(child)));
    if (child.isForceHiddenByLineClamp())
        return LineClampUpdater::skipLayoutForForcedHidden(child);

    LayoutUnit oldPosMarginBefore = maxPositiveMarginBefore();
    LayoutUnit oldNegMarginBefore = maxNegativeMarginBefore();

    // The child is a normal flow object. Compute the margins we will use for collapsing now.
    child.computeAndSetBlockDirectionMargins(*this);

    // Try to guess our correct logical top position. In most cases this guess will
    // be correct. Only if we're wrong (when we compute the real logical top position)
    // will we have to potentially relayout.
    LayoutUnit estimateWithoutPagination;
    LayoutUnit logicalTopEstimate = estimateLogicalTopPosition(child, marginInfo, estimateWithoutPagination);

    // Cache our old rect so that we can dirty the proper repaint rects if the child moves.
    LayoutRect oldRect = child.borderBoxRectInContainer();
    LayoutUnit oldLogicalTop = logicalTopForChild(child);

#if ASSERT_ENABLED
    LayoutSize oldLayoutDelta = view().frameView().layoutContext().layoutDelta();
#endif
    // Position the child as though it didn't collapse with the top.
    setLogicalTopForChild(child, logicalTopEstimate, ApplyLayoutDelta);
    estimateFragmentRangeForBoxChild(child);

    auto* childBlockFlow = dynamicDowncast<RenderBlockFlow>(child);
    bool markDescendantsWithFloats = false;
    if (logicalTopEstimate != oldLogicalTop && !child.avoidsFloats() && childBlockFlow && childBlockFlow->containsFloats())
        markDescendantsWithFloats = true;
    else if (logicalTopEstimate.mightBeSaturated()) [[unlikely]]
        // logicalTopEstimate, returned by estimateLogicalTopPosition, might be saturated for
        // very large elements. If it does the comparison with oldLogicalTop might yield a
        // false negative as adding and removing margins, borders etc from a saturated number
        // might yield incorrect results. If this is the case always mark for layout.
        markDescendantsWithFloats = true;
    else if (!child.avoidsFloats() || child.shrinkToAvoidFloats()) {
        // If an element might be affected by the presence of floats, then always mark it for
        // layout.
        auto floatsIntrudeIntoChild = lowestFloatLogicalBottom() > logicalTopEstimate;
        auto floatsIntrudedIntoChild = child.everHadLayout() && previousFloatLogicalBottom > oldLogicalTop;
        if (floatsIntrudeIntoChild || floatsIntrudedIntoChild)
            markDescendantsWithFloats = true;
    }

    if (childBlockFlow) {
        if (markDescendantsWithFloats)
            childBlockFlow->markAllDescendantsWithFloatsForLayout();
        if (!child.isWritingModeRoot())
            previousFloatLogicalBottom = std::max(previousFloatLogicalBottom, oldLogicalTop + childBlockFlow->lowestFloatLogicalBottom());
    } else if (markDescendantsWithFloats)
        child.setChildNeedsLayout(MarkingBehavior::OnlyThis);

    child.markForPaginationRelayoutIfNeeded();

    bool childHadLayout = child.everHadLayout();
    bool childNeededLayout = child.needsLayout();
    if (childNeededLayout)
        child.layout();

    if (auto blockStepSizeForChild = child.style().blockStepSize().tryLength()) {
        CheckedRef childStyle = child.style();
        if (BlockStepSizing::childHasSupportedStyle(childStyle))
            performBlockStepSizing(child, Style::evaluate<LayoutUnit>(*blockStepSizeForChild, childStyle->usedZoomForLength()));
    }

    // Cache if we are at the top of the block right now.
    bool atBeforeSideOfBlock = marginInfo.atBeforeSideOfBlock();

    // Now determine the correct ypos based off examination of collapsing margin
    // values.
    LayoutUnit logicalTopBeforeClear = collapseMargins(child, marginInfo);

    // Now check for clear.
    LayoutUnit logicalTopAfterClear = clearFloatsIfNeeded(child, marginInfo, oldPosMarginBefore, oldNegMarginBefore, logicalTopBeforeClear);
    
    bool paginated = view().frameView().layoutContext().layoutState()->isPaginated();
    if (paginated)
        logicalTopAfterClear = adjustBlockChildForPagination(logicalTopAfterClear, estimateWithoutPagination, child, atBeforeSideOfBlock && logicalTopBeforeClear == logicalTopAfterClear);

    setLogicalTopForChild(child, logicalTopAfterClear, ApplyLayoutDelta);

    // Now we have a final top position. See if it really does end up being different from our estimate.
    // clearFloatsIfNeeded can also mark the child as needing a layout even though we didn't move. This happens
    // when collapseMargins dynamically adds overhanging floats because of a child with negative margins.
    if (logicalTopAfterClear != logicalTopEstimate || child.needsLayout() || (paginated && childBlockFlow && childBlockFlow->shouldBreakAtLineToAvoidWidow())) {
        if (child.shrinkToAvoidFloats()) {
            // The child's width depends on the line width. When the child shifts to clear an item, its width can
            // change (because it has more available line width). So mark the item as dirty.
            child.setChildNeedsLayout(MarkingBehavior::OnlyThis);
        }
        
        if (childBlockFlow) {
            if (!child.avoidsFloats() && childBlockFlow->containsFloats())
                childBlockFlow->markAllDescendantsWithFloatsForLayout();
            child.markForPaginationRelayoutIfNeeded();
        }
    }

    if (updateFragmentRangeForBoxChild(child))
        child.setNeedsLayout(MarkingBehavior::OnlyThis);

    // In case our guess was wrong, relayout the child.
    child.layoutIfNeeded();

    // We are no longer at the top of the block if we encounter a non-empty child.  
    // This has to be done after checking for clear, so that margins can be reset if a clear occurred.
    if (marginInfo.atBeforeSideOfBlock() && !child.isSelfCollapsingBlock()) {
        marginInfo.setAtBeforeSideOfBlock(false);

        if (auto* layoutState = frame().view()->layoutContext().layoutState(); layoutState && layoutState->marginTrimBlockStart())
            layoutState->setMarginTrimBlockStart(false);
    }
    // Now place the child in the correct left position
    determineLogicalLeftPositionForChild(child, ApplyLayoutDelta);

    // Update our height now that the child has been placed in the correct position.
    setLogicalHeight(logicalHeight() + logicalHeightForChildForFragmentation(child));

    // If the child has overhanging floats that intrude into following siblings (or possibly out
    // of this block), then the parent gets notified of the floats now.
    if (childBlockFlow && childBlockFlow->containsFloats())
        maxFloatLogicalBottom = std::max(maxFloatLogicalBottom, addOverhangingFloats(*childBlockFlow));

    LayoutSize childOffset = child.location() - oldRect.location();
    if (childOffset.width() || childOffset.height()) {
        view().frameView().layoutContext().addLayoutDelta(childOffset);

        // If the child moved, we have to repaint it as well as any floating/positioned
        // descendants. An exception is if we need a layout. In this case, we know we're going to
        // repaint ourselves (and the child) anyway.
        if (childHadLayout && !selfNeedsLayout() && child.checkForRepaintDuringLayout())
            child.repaintDuringLayoutIfMoved(oldRect);
    }

    if (!childHadLayout && child.checkForRepaintDuringLayout())
        child.repaint();

    if (paginated) {
        if (CheckedPtr fragmentedFlow = enclosingFragmentedFlow())
            fragmentedFlow->fragmentedFlowDescendantBoxLaidOut(&child);
        // Check for an after page/column break.
        LayoutUnit newHeight = applyAfterBreak(child, logicalHeight(), marginInfo);
        if (newHeight != borderBoxHeight())
            setLogicalHeight(newHeight);
    }

    ASSERT(view().frameView().layoutContext().layoutDeltaMatches(oldLayoutDelta));
}

void RenderBlockFlow::adjustOutOfFlowBlock(RenderBox& child, const MarginInfo& marginInfo)
{
    bool isHorizontal = isHorizontalWritingMode();
    bool hasStaticBlockPosition = child.style().hasStaticBlockPosition(isHorizontal);

    LayoutUnit blockPosition = 0;
    LayoutUnit inlinePosition = 0;

    // https://drafts.csswg.org/css-position-3/#staticpos-rect
    // > Boxes in the top layer always use the initial containing block as their static-position rectangle.
    // In other cases, we compute the static position as usual.
    if (RefPtr element = child.element(); !(element && element->isInTopLayer())) [[likely]] {
        blockPosition = logicalHeight();
        if (!marginInfo.canCollapseWithMarginBefore()) {
            // Positioned blocks don't collapse margins, so add the margin provided by
            // the container now. The child's own margin is added later when calculating its logical top.
            LayoutUnit collapsedBeforePos = marginInfo.positiveMargin();
            LayoutUnit collapsedBeforeNeg = marginInfo.negativeMargin();
            blockPosition += collapsedBeforePos - collapsedBeforeNeg;
        }

        if (child.style().originalDisplay().isInlineType())
            inlinePosition = staticInlinePositionForOriginalDisplayInline(blockPosition);
        else
            inlinePosition = startOffsetForContent();
    }

    CheckedPtr childLayer = child.layer();
    if (childLayer->staticBlockPosition() != blockPosition) {
        childLayer->setStaticBlockPosition(blockPosition);
        if (hasStaticBlockPosition)
            child.setChildNeedsLayout(MarkingBehavior::OnlyThis);
    }

    setStaticInlinePositionForChild(child, inlinePosition);
}

void RenderBlockFlow::determineLogicalLeftPositionForChild(RenderBox& child, ApplyLayoutDeltaMode applyDelta)
{
    LayoutUnit startPosition = borderAndPaddingStart();
    LayoutUnit initialStartPosition = startPosition;
    auto verticalScrollbarWidthClampedToContentBox = std::min<LayoutUnit>(verticalScrollbarWidth(), std::max(0_lu, logicalWidth() - borderAndPaddingLogicalWidth()));
    if ((shouldPlaceVerticalScrollbarOnLeft() || style().scrollbarGutter().isStableBothEdges()) && isHorizontalWritingMode())
        startPosition += (writingMode().isLogicalLeftInlineStart() ? 1 : -1) * verticalScrollbarWidthClampedToContentBox;
    if (style().scrollbarGutter().isStableBothEdges() && !isHorizontalWritingMode())
        startPosition += (writingMode().isLogicalLeftInlineStart() ? 1 : -1) * horizontalScrollbarHeight();
    LayoutUnit totalAvailableLogicalWidth = borderAndPaddingLogicalWidth() + contentBoxLogicalWidth();

    LayoutUnit childMarginStart = marginStartForChild(child);
    LayoutUnit newPosition = startPosition + childMarginStart;

    LayoutUnit positionToAvoidFloats;
    
    if (child.avoidsFloats() && containsFloats())
        positionToAvoidFloats = startOffsetForLine(logicalTopForChild(child), logicalHeightForChild(child));

    // If the child has an offset from the content edge to avoid floats then use that, otherwise let any negative
    // margin pull it back over the content edge or any positive margin push it out.
    // If the child is being centred then the margin calculated to do that has factored in any offset required to
    // avoid floats, so use it if necessary.

    if (style().textAlign() == Style::TextAlign::WebKitCenter || child.style().marginStart(writingMode()).isAuto())
        newPosition = std::max(newPosition, positionToAvoidFloats + childMarginStart);
    else if (positionToAvoidFloats > initialStartPosition)
        newPosition = std::max(newPosition, positionToAvoidFloats);

    // justify-self self-alignment shifts a block-level box within its containing
    // block's free inline space. Unlike auto margins and the legacy -webkit-* text-
    // align values (which are folded into the used margins), this is a separate
    // inline offset, so the used margins keep their specified values.
    // https://drafts.csswg.org/css-align-3/#justify-block
    auto inlineOffsetForJustifySelf = [&]() -> LayoutUnit {
        if (child.isAnonymous() || child.isFloatingOrOutOfFlowPositioned() || child.isInline())
            return { };
        if (child.style().marginStart(writingMode()).isAuto() || child.style().marginEnd(writingMode()).isAuto())
            return { };
        auto justifySelf = child.style().justifySelf().resolve(protect(&style()));
        if (justifySelf.isNormalStretchOrLegacy())
            return { };
        auto extraSpace = contentBoxLogicalWidth() - logicalWidthForChild(child) - marginStartForChild(child) - marginEndForChild(child);
        if (justifySelf.overflow() == OverflowAlignment::Safe)
            extraSpace = std::max(0_lu, extraSpace);
        return StyleSelfAlignmentData::adjustmentFromStartEdge(extraSpace, justifySelf.position(), LogicalBoxAxis::Inline, writingMode(), child.writingMode());
    };
    newPosition += inlineOffsetForJustifySelf();

    setLogicalLeftForChild(child, writingMode().isLogicalLeftInlineStart() ? newPosition : totalAvailableLogicalWidth - newPosition - logicalWidthForChild(child), applyDelta);
}

void RenderBlockFlow::adjustFloatingBlock(const MarginInfo& marginInfo, RenderBox& floatBox, LayoutUnit marginBoxLogicalWidth)
{
    // The float should be positioned taking into account the bottom margin
    // of the previous flow. We add that margin into the height, get the
    // float positioned properly, and then subtract the margin out of the
    // height again. In the case of self-collapsing blocks, we always just
    // use the top margins, since the self-collapsing block collapsed its
    // own bottom margin into its top margin.
    //
    // Note also that the previous flow may collapse its margin into the top of
    // our block. If this is the case, then we do not add the margin in to our
    // height when computing the position of the float. This condition can be tested
    // for by simply calling canCollapseWithMarginBefore. See
    // http://www.hixie.ch/tests/adhoc/css/box/block/margin-collapse/046.html for
    // an example of this scenario.
    LayoutUnit marginOffset = marginInfo.canCollapseWithMarginBefore() ? 0_lu : marginInfo.margin();
    setLogicalHeight(logicalHeight() + marginOffset);
    positionNewFloat(floatBox, marginBoxLogicalWidth);
    setLogicalHeight(logicalHeight() - marginOffset);
}

void RenderBlockFlow::setStaticInlinePositionForChild(RenderBox& child, LayoutUnit inlinePosition)
{
    child.layer()->setStaticInlinePosition(inlinePosition);
}

LayoutUnit RenderBlockFlow::staticInlinePositionForOriginalDisplayInline(LayoutUnit logicalTop)
{
    Style::TextAlign textAlign = style().textAlign();

    float logicalLeft = logicalLeftOffsetForLine(logicalTop);
    float logicalRight = logicalRightOffsetForLine(logicalTop);

    bool isRightAligned = false;
    switch (textAlign) {
    case Style::TextAlign::Left:
    case Style::TextAlign::WebKitLeft:
        break;
    case Style::TextAlign::Right:
    case Style::TextAlign::WebKitRight:
        isRightAligned = true;
        break;
    case Style::TextAlign::Center:
    case Style::TextAlign::WebKitCenter:
        logicalLeft += (logicalRight - logicalLeft) / 2;
        break;
    case Style::TextAlign::Justify:
    case Style::TextAlign::Start:
        if (writingMode().isBidiRTL())
            isRightAligned = true;
        break;
    case Style::TextAlign::End:
        if (writingMode().isBidiLTR())
            isRightAligned = true;
        break;
    }

    if (isRightAligned == writingMode().isLogicalLeftLineLeft())
        logicalLeft = logicalRight;

    if (!writingMode().isLogicalLeftInlineStart())
        return LayoutUnit(logicalWidth() - logicalLeft);

    return LayoutUnit(logicalLeft);
}

MarginValues RenderBlockFlow::marginValuesForChild(RenderBox& child) const
{
    LayoutUnit childBeforePositive;
    LayoutUnit childBeforeNegative;
    LayoutUnit childAfterPositive;
    LayoutUnit childAfterNegative;

    LayoutUnit beforeMargin;
    LayoutUnit afterMargin;

    auto* childRenderBlock = dynamicDowncast<RenderBlockFlow>(child);
    
    // If the child has the same directionality as we do, then we can just return its
    // margins in the same direction.
    if (!child.isWritingModeRoot()) {
        if (childRenderBlock) {
            childBeforePositive = childRenderBlock->maxPositiveMarginBefore();
            childBeforeNegative = childRenderBlock->maxNegativeMarginBefore();
            childAfterPositive = childRenderBlock->maxPositiveMarginAfter();
            childAfterNegative = childRenderBlock->maxNegativeMarginAfter();
        } else {
            beforeMargin = child.marginBefore(child.writingMode());
            afterMargin = child.marginAfter(child.writingMode());
        }
    } else if (child.isHorizontalWritingMode() == isHorizontalWritingMode()) {
        // The child has a different directionality. If the child is parallel, then it's just
        // flipped relative to us. We can use the margins for the opposite edges.
        if (childRenderBlock) {
            childBeforePositive = childRenderBlock->maxPositiveMarginAfter();
            childBeforeNegative = childRenderBlock->maxNegativeMarginAfter();
            childAfterPositive = childRenderBlock->maxPositiveMarginBefore();
            childAfterNegative = childRenderBlock->maxNegativeMarginBefore();
        } else {
            beforeMargin = child.marginAfter(child.writingMode());
            afterMargin = child.marginBefore(child.writingMode());
        }
    } else {
        // The child is perpendicular to us, which means its margins don't collapse but are on the
        // "logical left/right" sides of the child box. We can just return the raw margin in this case.
        beforeMargin = marginBeforeForChild(child);
        afterMargin = marginAfterForChild(child);
    }

    // Resolve uncollapsing margins into their positive/negative buckets.
    if (beforeMargin) {
        if (beforeMargin > 0)
            childBeforePositive = beforeMargin;
        else
            childBeforeNegative = -beforeMargin;
    }
    if (afterMargin) {
        if (afterMargin > 0)
            childAfterPositive = afterMargin;
        else
            childAfterNegative = -afterMargin;
    }

    // The block-start margin is trimmed either because this is the first in-flow child of a margin-trimming
    // container, or because the layout state flag says it collapses through to the block-start edge of a
    // margin-trimming ancestor. That flag is only set while we are still at the block-start edge, so it cannot
    // reach a child that is preceded by an in-flow sibling with content. See layoutBlockChildren and the
    // clearing in layoutBlockChild.
    auto blockStartMarginIsTrimmed = [&] {
        if (shouldTrimChildMargin(Style::MarginTrimSide::BlockStart, child))
            return true;
        auto* layoutState = view().frameView().layoutContext().layoutState();
        return layoutState && layoutState->marginTrimBlockStart();
    }();
    auto blockEndMarginIsTrimmed = shouldTrimChildMargin(Style::MarginTrimSide::BlockEnd, child);

    auto selfCollapsingMarginsAreTrimmed = (blockStartMarginIsTrimmed || blockEndMarginIsTrimmed) && child.isSelfCollapsingBlock();

    if (blockStartMarginIsTrimmed || selfCollapsingMarginsAreTrimmed) {
        childBeforePositive = 0_lu;
        childBeforeNegative = 0_lu;
    }
    if (blockEndMarginIsTrimmed || selfCollapsingMarginsAreTrimmed) {
        childAfterPositive = 0_lu;
        childAfterNegative = 0_lu;
    }

    return MarginValues(childBeforePositive, childBeforeNegative, childAfterPositive, childAfterNegative);
}

bool RenderBlockFlow::childrenPreventSelfCollapsing() const
{
    if (!childrenInline())
        return RenderBlock::childrenPreventSelfCollapsing();

    if (CheckedPtr lineLayout = inlineLayout())
        return !lineLayout->isSelfCollapsingContent();

    // Containers with no children.
    return false;
}

LayoutUnit RenderBlockFlow::collapseMargins(RenderBox& child, MarginInfo& marginInfo)
{
    auto logicalTopBeforeMarginCollapse = logicalHeight();
    auto logicalTopAfterMarginCollapse = collapseMarginsWithChildInfo(&child, marginInfo);
    auto marginCollapseMovedParentRendererUp = logicalTopAfterMarginCollapse < logicalTopBeforeMarginCollapse;
    // If margin collapsing with the child did not move the parent up, we don't have to recalculate intruding floats.
    // This should be handled in `rebuildPlacedFloatsFromIntrudingFloats`.
    if (!marginCollapseMovedParentRendererUp)
        return logicalTopAfterMarginCollapse;

    // Search for and handle potential intruding floats from previous siblings if margin collapsing moves the parent upward.
    auto handleIntrudingFloatsFromPreviousSiblings = [&] {
        for (CheckedPtr previousSibling = child.previousSibling(); previousSibling; previousSibling = previousSibling->previousSibling()) {
            CheckedPtr previousBlockSibling = dynamicDowncast<RenderBlockFlow>(previousSibling);
            if (!previousBlockSibling || previousBlockSibling->createsNewFormattingContext())
                continue;
            if (previousBlockSibling->logicalTop() + previousBlockSibling->lowestFloatLogicalBottom() <= logicalTopAfterMarginCollapse)
                break;
            // If |child| is a self-collapsing block it may have collapsed into a previous sibling and although it hasn't reduced the height of the parent yet
            // any floats from the parent will now overhang.
            auto oldLogicalHeight = logicalHeight();
            setLogicalHeight(logicalTopAfterMarginCollapse);
            if (previousBlockSibling->containsFloats() && !previousBlockSibling->avoidsFloats())
                addOverhangingFloats(*previousBlockSibling);
            setLogicalHeight(oldLogicalHeight);
        }
    };
    handleIntrudingFloatsFromPreviousSiblings();
    // If |child|'s previous sibling is or contains a self-collapsing block that cleared a float and margin collapsing resulted in |child| moving up
    // into the margin area of the self-collapsing block then the float it clears is now intruding into |child|. Layout again so that we can look for
    // floats in the parent that overhang |child|'s new logical top.
    ASSERT(marginCollapseMovedParentRendererUp);
    if (containsFloats() && !child.avoidsFloats() && lowestFloatLogicalBottom() > logicalTopAfterMarginCollapse)
        child.setNeedsLayout(MarkingBehavior::OnlyThis);
    return logicalTopAfterMarginCollapse;
}

std::optional<LayoutUnit> RenderBlockFlow::selfCollapsingMarginBeforeWithClear(RenderObject* candidate)
{
    CheckedPtr candidateBlockFlow = dynamicDowncast<RenderBlockFlow>(candidate);
    if (!candidateBlockFlow)
        return { };

    if (!candidateBlockFlow->isSelfCollapsingBlock())
        return { };

    if (candidateBlockFlow->usedStyle().clear() == UsedClear::None || !containsFloats())
        return { };

    auto clear = computedClearDeltaForChild(*candidateBlockFlow, candidateBlockFlow->logicalHeight());
    // Just because a block box has the clear property set, it does not mean we always get clearance (e.g. when the box is below the cleared floats)
    if (clear < candidateBlockFlow->logicalBottom())
        return { };

    return marginValuesForChild(*candidateBlockFlow).positiveMarginBefore();
}

LayoutUnit RenderBlockFlow::collapseMarginsWithChildInfo(RenderBox* child, MarginInfo& marginInfo)
{
    bool childIsSelfCollapsing = child && child->isSelfCollapsingBlock();
    bool beforeQuirk = child && hasMarginBeforeQuirk(*child);
    bool afterQuirk = child && hasMarginAfterQuirk(*child);
    ASSERT_IMPLIES(frame().view()->layoutContext().layoutState()->marginTrimBlockStart(), marginInfo.atBeforeSideOfBlock());

    // Get the four margin values for the child and cache them.
    MarginValues childMargins = child ? marginValuesForChild(*child) : MarginValues(0, 0, 0, 0);
        // Get our max pos and neg top margins.
    LayoutUnit posTop = childMargins.positiveMarginBefore();
    LayoutUnit negTop = childMargins.negativeMarginBefore();

    // For self-collapsing blocks, collapse our bottom margins into our
    // top to get new posTop and negTop values.
    if (childIsSelfCollapsing) {
        posTop = std::max(posTop, childMargins.positiveMarginAfter());
        negTop = std::max(negTop, childMargins.negativeMarginAfter());
    }

    if (marginInfo.canCollapseWithMarginBefore()) {
        // This child is collapsing with the top of the
        // block. If it has larger margin values, then we need to update
        // our own maximal values.
        if (!documentState().inQuirksMode() || !marginInfo.quirkContainer() || !beforeQuirk)
            setMaxMarginBeforeValues(std::max(posTop, maxPositiveMarginBefore()), std::max(negTop, maxNegativeMarginBefore()));

        // The minute any of the margins involved isn't a quirk, don't
        // collapse it away, even if the margin is smaller (www.webreference.com
        // has an example of this, a <dt> with 0.8em author-specified inside
        // a <dl> inside a <td>.
        if (!marginInfo.determinedMarginBeforeQuirk() && !beforeQuirk && (posTop - negTop)) {
            setHasMarginBeforeQuirk(false);
            marginInfo.setDeterminedMarginBeforeQuirk(true);
        }

        if (!marginInfo.determinedMarginBeforeQuirk() && beforeQuirk && !marginBefore(writingMode())) {
            // We have no top margin and our top child has a quirky margin.
            // We will pick up this quirky margin and pass it through.
            // This deals with the <td><div><p> case.
            // Don't do this for a block that split two inlines though. You do
            // still apply margins in this case.
            setHasMarginBeforeQuirk(true);
        }
    }

    if (marginInfo.quirkContainer() && marginInfo.atBeforeSideOfBlock() && (posTop - negTop))
        marginInfo.setHasMarginBeforeQuirk(beforeQuirk);

    LayoutUnit logicalTopBeforeMarginCollapse = logicalHeight();
    LayoutUnit logicalTopAfterMarginCollapse = logicalTopBeforeMarginCollapse;
    // If the child's previous sibling is a self-collapsing block that cleared a float then its top border edge has been set at the bottom border edge
    // of the float. Since we want to collapse the child's top margin with the self-collapsing block's top and bottom margins we need to adjust our parent's height to match the 
    // margin top of the self-collapsing block. If the resulting collapsed margin leaves the child still intruding into the float then we will want to clear it.
    if (!marginInfo.canCollapseWithMarginBefore()) {
        if (auto value = selfCollapsingMarginBeforeWithClear(protect(child->previousSibling())))
            setLogicalHeight(logicalHeight() - *value);
    }

    if (childIsSelfCollapsing) {
        // This child has no height. We need to compute our
        // position before we collapse the child's margins together,
        // so that we can get an accurate position for the zero-height block.
        LayoutUnit collapsedBeforePos = std::max(marginInfo.positiveMargin(), childMargins.positiveMarginBefore());
        LayoutUnit collapsedBeforeNeg = std::max(marginInfo.negativeMargin(), childMargins.negativeMarginBefore());
        marginInfo.setMargin(collapsedBeforePos, collapsedBeforeNeg);

        // Now collapse the child's margins together, which means examining our
        // bottom margin values as well.
        marginInfo.setPositiveMarginIfLarger(childMargins.positiveMarginAfter());
        marginInfo.setNegativeMarginIfLarger(childMargins.negativeMarginAfter());

        if (!marginInfo.canCollapseWithMarginBefore()) {
            // We need to make sure that the position of the self-collapsing block
            // is correct, since it could have overflowing content
            // that needs to be positioned correctly (e.g., a block that
            // had a specified height of 0 but that actually had subcontent).
            logicalTopAfterMarginCollapse = logicalHeight() + collapsedBeforePos - collapsedBeforeNeg;
        }
    } else {
        if (!marginInfo.atBeforeSideOfBlock() || (!marginInfo.canCollapseMarginBeforeWithChildren()
            && (!documentState().inQuirksMode() || !marginInfo.quirkContainer() || !marginInfo.hasMarginBeforeQuirk()))) {
            // We're collapsing with a previous sibling's margins and not
            // with the top of the block.
            setLogicalHeight(logicalHeight() + std::max(marginInfo.positiveMargin(), posTop) - std::max(marginInfo.negativeMargin(), negTop));
            logicalTopAfterMarginCollapse = logicalHeight();
        }

        marginInfo.setPositiveMargin(childMargins.positiveMarginAfter());
        marginInfo.setNegativeMargin(childMargins.negativeMarginAfter());

        if (marginInfo.margin())
            marginInfo.setHasMarginAfterQuirk(afterQuirk);
    }

    // If margins would pull us past the top of the next page, then we need to pull back and pretend like the margins
    // collapsed into the page edge.
    auto* layoutState = view().frameView().layoutContext().layoutState();
    if (layoutState->isPaginated() && layoutState->pageLogicalHeight() && logicalTopAfterMarginCollapse > logicalTopBeforeMarginCollapse
        && hasNextPage(logicalTopBeforeMarginCollapse)) {
        LayoutUnit logicalTopBeforePagination = logicalTopAfterMarginCollapse;
        logicalTopAfterMarginCollapse = std::min(logicalTopAfterMarginCollapse, nextPageLogicalTop(logicalTopBeforeMarginCollapse));
        setLogicalHeight(logicalHeight() + (logicalTopAfterMarginCollapse - logicalTopBeforePagination));
    }

    return logicalTopAfterMarginCollapse;
}

bool RenderBlockFlow::isChildEligibleForMarginTrim(Style::MarginTrimSide marginTrimSide, const RenderBox& child) const
{
    ASSERT(style().marginTrim().contains(marginTrimSide));
    if (!child.style().display().isBlockType())
        return false;
    // https://drafts.csswg.org/css-box-4/#margin-trim-block
    // 3.3.1. Trimming Block Container Content
    // For block containers specifically, margin-trim discards:
    switch (marginTrimSide) {
    case Style::MarginTrimSide::BlockStart:
        // The block-start margin of a block-level first child, when trimming at the block-start edge.
        return firstInFlowChildBox() == &child;
    case Style::MarginTrimSide::BlockEnd:
        // The block-end margin of a block-level last child, when trimming at the block-end edge.
        return lastInFlowChildBox() == &child;
    }
    ASSERT_NOT_REACHED();
    return false;
}

LayoutUnit RenderBlockFlow::clearFloatsIfNeeded(RenderBox& child, MarginInfo& marginInfo, LayoutUnit oldTopPosMargin, LayoutUnit oldTopNegMargin, LayoutUnit yPos)
{
    LayoutUnit heightIncrease = computedClearDeltaForChild(child, yPos);
    if (!heightIncrease)
        return yPos;

    if (child.isSelfCollapsingBlock()) {
        // For self-collapsing blocks that clear, they can still collapse their
        // margins with following siblings. Reset the current margins to represent
        // the self-collapsing block's margins only.
        MarginValues childMargins = marginValuesForChild(child);
        marginInfo.setPositiveMargin(std::max(childMargins.positiveMarginBefore(), childMargins.positiveMarginAfter()));
        marginInfo.setNegativeMargin(std::max(childMargins.negativeMarginBefore(), childMargins.negativeMarginAfter()));

        // CSS2.1 states:
        // "If the top and bottom margins of an element with clearance are adjoining, its margins collapse with 
        // the adjoining margins of following siblings but that resulting margin does not collapse with the bottom margin of the parent block."
        // So the parent's bottom margin cannot collapse through this block or any subsequent self-collapsing blocks. Check subsequent siblings
        // for a block with height - if none is found then don't allow the margins to collapse with the parent.
        bool wouldCollapseMarginsWithParent = marginInfo.canCollapseMarginAfterWithChildren();
        for (CheckedPtr curr = child.nextSiblingBox(); curr && wouldCollapseMarginsWithParent; curr = curr->nextSiblingBox()) {
            if (!curr->isFloatingOrOutOfFlowPositioned() && !curr->isSelfCollapsingBlock())
                wouldCollapseMarginsWithParent = false;
        }
        if (wouldCollapseMarginsWithParent)
            marginInfo.setCanCollapseMarginAfterWithChildren(false);

        // For now set the border-top of |child| flush with the bottom border-edge of the float so it can layout any floating or positioned children of
        // its own at the correct vertical position. If subsequent siblings attempt to collapse with |child|'s margins in |collapseMargins| we will
        // adjust the height of the parent to |child|'s margin top (which if it is positive sits up 'inside' the float it's clearing) so that all three 
        // margins can collapse at the correct vertical position.
        // Per CSS2.1 we need to ensure that any negative margin-top clears |child| beyond the bottom border-edge of the float so that the top border edge of the child
        // (i.e. its clearance)  is at a position that satisfies the equation: "the amount of clearance is set so that clearance + margin-top = [height of float],
        // i.e., clearance = [height of float] - margin-top".
        setLogicalHeight(child.logicalTop() + childMargins.negativeMarginBefore());
    } else
        // Increase our height by the amount we had to clear.
        setLogicalHeight(logicalHeight() + heightIncrease);
    
    if (marginInfo.canCollapseWithMarginBefore()) {
        // We can no longer collapse with the top of the block since a clear
        // occurred. The empty blocks collapse into the cleared block.
        // https://www.w3.org/TR/CSS2/visuren.html#clearance
        // "CSS2.1 - Computing the clearance of an element on which 'clear' is set is done..."
        setMaxMarginBeforeValues(oldTopPosMargin, oldTopNegMargin);
        marginInfo.setAtBeforeSideOfBlock(false);
    }

    return yPos + heightIncrease;
}

void RenderBlockFlow::marginBeforeEstimateForChild(RenderBox& child, LayoutUnit& positiveMarginBefore, LayoutUnit& negativeMarginBefore) const
{
    // Give up if in quirks mode and we're a body/table cell and the top margin of the child box is quirky.
    // Give up if the child specified -webkit-margin-collapse: separate that prevents collapsing.
    if (documentState().inQuirksMode() && hasMarginBeforeQuirk(child) && (isRenderTableCell() || isBody()))
        return;

    // If we are trimming the block start margins then that means
    // grandchild margins we would collapse with below are discarded along with it
    // (i.e. they would have no effect on the estimate).
    auto* layoutState = view().frameView().layoutContext().layoutState();
    if (shouldTrimChildMargin(Style::MarginTrimSide::BlockStart, child) || (layoutState && layoutState->marginTrimBlockStart()))
        return;

    LayoutUnit beforeChildMargin = marginBeforeForChild(child);
    positiveMarginBefore = std::max(positiveMarginBefore, beforeChildMargin);
    negativeMarginBefore = std::max(negativeMarginBefore, -beforeChildMargin);

    CheckedPtr childBlock = dynamicDowncast<RenderBlockFlow>(child);
    if (!childBlock)
        return;
    
    if (childBlock->childrenInline() || childBlock->isWritingModeRoot())
        return;

    MarginInfo childBlockMarginInfo { *childBlock };
    if (!childBlockMarginInfo.canCollapseMarginBeforeWithChildren())
        return;

    for (CheckedPtr grandchildBox = childBlock->firstChildBox(); grandchildBox; grandchildBox = grandchildBox->nextSiblingBox()) {
        if (grandchildBox->isFloatingOrOutOfFlowPositioned())
            continue;

        // Make sure to update the block margins now for the grandchild box so that we're looking at current values.
        if (grandchildBox->needsLayout()) {
            grandchildBox->computeAndSetBlockDirectionMargins(*this);
            if (auto* grandchildBlock = dynamicDowncast<RenderBlock>(*grandchildBox)) {
                grandchildBlock->setHasMarginBeforeQuirk(grandchildBox->style().marginBefore().hasQuirk());
                grandchildBlock->setHasMarginAfterQuirk(grandchildBox->style().marginAfter().hasQuirk());
            }
        }

        // Collapse the margin of the grandchild box with our own to produce an estimate. A grandchild with 'clear' is
        // estimated at its hypothetical position, which is "where the actual top border edge would have been if the
        // element's 'clear' property had been 'none'".
        childBlock->marginBeforeEstimateForChild(*grandchildBox, positiveMarginBefore, negativeMarginBefore);

        auto marginsCollapseThroughGrandchild = [&] {
            // "top and bottom margins of a box that does not establish a new block formatting context and that has zero
            // computed 'min-height', zero or 'auto' computed 'height', and no in-flow children" are adjoining.
            if (grandchildBox->firstInFlowChild() || !grandchildBox->isSelfCollapsingBlock())
                return false;
            // These can give a box height without in-flow children, which isSelfCollapsingBlock() only sees after layout.
            if (grandchildBox->needsLayout() && (grandchildBox->shouldComputeLogicalHeightFromAspectRatio() || grandchildBox->shouldApplySizeContainment()))
                return false;
            if (childBlock->shouldTrimChildMargin(Style::MarginTrimSide::BlockStart, *grandchildBox) || childBlock->shouldTrimChildMargin(Style::MarginTrimSide::BlockEnd, *grandchildBox))
                return false;
            return !documentState().inQuirksMode() || !childBlockMarginInfo.quirkContainer() || !childBlock->hasMarginBeforeQuirk(*grandchildBox);
        };
        if (!marginsCollapseThroughGrandchild())
            return;
        auto grandchildMarginAfter = childBlock->marginAfterForChild(*grandchildBox);
        positiveMarginBefore = std::max(positiveMarginBefore, grandchildMarginAfter);
        negativeMarginBefore = std::max(negativeMarginBefore, -grandchildMarginAfter);
    }
}

LayoutUnit RenderBlockFlow::estimateLogicalTopPosition(RenderBox& child, const MarginInfo& marginInfo, LayoutUnit& estimateWithoutPagination)
{
    // FIXME: We need to eliminate the estimation of vertical position, because when it's wrong we sometimes trigger a pathological
    // relayout if there are intruding floats.
    LayoutUnit logicalTopEstimate = logicalHeight();
    if (!marginInfo.canCollapseWithMarginBefore()) {
        LayoutUnit positiveMarginBefore;
        LayoutUnit negativeMarginBefore;
        if (child.selfNeedsLayout()) {
            // Try to do a basic estimation of how the collapse is going to go.
            marginBeforeEstimateForChild(child, positiveMarginBefore, negativeMarginBefore);
        } else {
            // Use the cached collapsed margin values from a previous layout. Most of the time they
            // will be right.
            MarginValues marginValues = marginValuesForChild(child);
            positiveMarginBefore = std::max(positiveMarginBefore, marginValues.positiveMarginBefore());
            negativeMarginBefore = std::max(negativeMarginBefore, marginValues.negativeMarginBefore());
        }

        // Collapse the result with our current margins.
        logicalTopEstimate += std::max(marginInfo.positiveMargin(), positiveMarginBefore) - std::max(marginInfo.negativeMargin(), negativeMarginBefore);
    }

    // Adjust logicalTopEstimate down to the next page if the margins are so large that we don't fit on the current
    // page.
    auto* layoutState = view().frameView().layoutContext().layoutState();
    if (layoutState->isPaginated() && layoutState->pageLogicalHeight() && logicalTopEstimate > logicalHeight()
        && hasNextPage(logicalHeight()))
        logicalTopEstimate = std::min(logicalTopEstimate, nextPageLogicalTop(logicalHeight()));

    logicalTopEstimate += computedClearDeltaForChild(child, logicalTopEstimate);

    estimateWithoutPagination = logicalTopEstimate;

    if (layoutState->isPaginated()) {
        // If the object has a page or column break value of "before", then we should shift to the top of the next page.
        logicalTopEstimate = applyBeforeBreak(child, logicalTopEstimate);

        // For replaced elements and scrolled elements, we want to shift them to the next page if they don't fit on the current one.
        logicalTopEstimate = adjustForUnsplittableChild(child, logicalTopEstimate);

        if (!child.selfNeedsLayout()) {
            if (auto* block = dynamicDowncast<RenderBlock>(child))
                logicalTopEstimate += block->paginationStrut();
        }
    }

    return logicalTopEstimate;
}

void RenderBlockFlow::setCollapsedBottomMargin(const MarginInfo& marginInfo)
{
    if (marginInfo.canCollapseWithMarginAfter() && !marginInfo.canCollapseWithMarginBefore()) {
        // Update our max pos/neg bottom margins, since we collapsed our bottom margins
        // with our children.
        auto shouldTrimBlockEndMargin = style().marginTrim().contains(Style::MarginTrimSide::BlockEnd);
        auto propagatedPositiveMargin = shouldTrimBlockEndMargin ? 0_lu : marginInfo.positiveMargin();
        auto propagatedNegativeMargin = shouldTrimBlockEndMargin ? 0_lu : marginInfo.negativeMargin();
        setMaxMarginAfterValues(std::max(maxPositiveMarginAfter(), propagatedPositiveMargin), std::max(maxNegativeMarginAfter(), propagatedNegativeMargin));

        if (!marginInfo.hasMarginAfterQuirk())
            setHasMarginAfterQuirk(false);

        if (marginInfo.hasMarginAfterQuirk() && !marginAfter(writingMode())) {
            // We have no bottom margin and our last child has a quirky margin.
            // We will pick up this quirky margin and pass it through.
            // This deals with the <td><div><p> case.
            setHasMarginAfterQuirk(true);
        }
    }
}

LayoutUnit RenderBlockFlow::handleAfterSideOfBlock(MarginInfo& marginInfo, LayoutUnit contentBoxLogicalHeight)
{
    marginInfo.setAtAfterSideOfBlock(true);

    // If our last child was a self-collapsing block with clearance then our logical height is flush with the
    // bottom edge of the float that the child clears. The correct vertical position for the margin-collapsing we want
    // to perform now is at the child's margin-top - so adjust our height to that position.
    auto borderBoxLogicalHeight = borderAndPaddingBefore() + contentBoxLogicalHeight;
    if (auto selfCollapsingMarginBeforeWithClear = this->selfCollapsingMarginBeforeWithClear(protect(lastChild())))
        borderBoxLogicalHeight -= *selfCollapsingMarginBeforeWithClear;

    // If we can't collapse with children then add in the bottom margin.
    if (!marginInfo.canCollapseWithMarginAfter() && !marginInfo.canCollapseWithMarginBefore()
        && (!documentState().inQuirksMode() || !marginInfo.quirkContainer() || !marginInfo.hasMarginAfterQuirk())) {
        borderBoxLogicalHeight += marginInfo.margin();
    }

    // Now add in our bottom border/padding.
    auto afterSideLogicalHeight = borderAndPaddingAfter() + scrollbarLogicalHeight();
    auto paginationStrutForAfterSide = [&] -> LayoutUnit {
        if (!afterSideLogicalHeight || isRenderTableCell() || !logicalHeightBehavesAsAuto())
            return { };
        auto& logicalMinHeight = style().logicalMinHeight();
        if (!style().logicalMaxHeight().isNone() || !(logicalMinHeight.isAuto() || logicalMinHeight.isKnownZero()))
            return { };
        if (!pageLogicalHeightForOffset(borderBoxLogicalHeight) || !hasNextPage(borderBoxLogicalHeight))
            return { };
        auto remainingLogicalHeight = pageRemainingLogicalHeightForOffset(borderBoxLogicalHeight, IncludePageBoundary);
        if (!remainingLogicalHeight || remainingLogicalHeight >= afterSideLogicalHeight)
            return { };
        if (afterSideLogicalHeight > pageLogicalHeightForOffset(borderBoxLogicalHeight + remainingLogicalHeight) || !hasPossibleBreakPointAt(borderBoxLogicalHeight))
            return { };
        setPageBreak(borderBoxLogicalHeight, afterSideLogicalHeight - remainingLogicalHeight);
        updateMinimumPageHeight(borderBoxLogicalHeight, afterSideLogicalHeight);
        return remainingLogicalHeight;
    };
    borderBoxLogicalHeight += paginationStrutForAfterSide() + afterSideLogicalHeight;

    // Negative margins can cause our height to shrink below our minimal height (border/padding).
    // If this happens, ensure that the computed height is increased to the minimal height.
    borderBoxLogicalHeight = std::max(borderBoxLogicalHeight, borderAndPaddingLogicalHeight() + scrollbarLogicalHeight());

    // Update our bottom collapsed margin info.
    setCollapsedBottomMargin(marginInfo);

    return borderBoxLogicalHeight;
}

// https://drafts.csswg.org/css-break-3/#possible-breaks
bool RenderBlockFlow::hasPossibleBreakPointAt(LayoutUnit logicalOffset) const
{
    if (childrenInline())
        return hasContentfulInlineOrBlockLine() && logicalOffset > borderAndPaddingBefore() + inlineLayout()->contentLogicalHeight();

    bool hasFollowingSibling = false;
    for (CheckedPtr child = lastInFlowChildBox(); child; child = child->previousInFlowSiblingBox()) {
        if (child->isExcludedFromNormalLayout() || child->isForceHiddenByLineClamp())
            continue;
        auto childLogicalTop = logicalTopForChild(*child);
        auto childLogicalBottom = childLogicalTop + logicalHeightForChild(*child);
        if (hasFollowingSibling ? logicalOffset >= childLogicalBottom : logicalOffset > childLogicalBottom + std::max(0_lu, marginAfterForChild(*child)))
            return true;
        if (logicalOffset > childLogicalBottom)
            return false;
        if (logicalOffset < childLogicalTop || childLogicalTop == childLogicalBottom) {
            hasFollowingSibling = true;
            continue;
        }
        CheckedPtr childBlock = dynamicDowncast<RenderBlockFlow>(*child);
        if (!childBlock || childBoxIsUnsplittableForFragmentation(*child))
            return false;
        auto childOffset = logicalOffset - childLogicalTop;
        return childOffset <= childBlock->logicalHeight() - childBlock->borderAndPaddingAfter() - childBlock->scrollbarLogicalHeight()
            && childBlock->hasPossibleBreakPointAt(childOffset);
    }
    return false;
}

void RenderBlockFlow::setMaxMarginBeforeValues(LayoutUnit pos, LayoutUnit neg)
{
    if (!hasRareBlockFlowData()) {
        if (pos == RenderBlockFlowRareData::positiveMarginBeforeDefault(*this) && neg == RenderBlockFlowRareData::negativeMarginBeforeDefault(*this))
            return;
        materializeRareBlockFlowData();
    }

    rareBlockFlowData()->m_margins.setPositiveMarginBefore(pos);
    rareBlockFlowData()->m_margins.setNegativeMarginBefore(neg);
}

void RenderBlockFlow::setMaxMarginAfterValues(LayoutUnit pos, LayoutUnit neg)
{
    if (!hasRareBlockFlowData()) {
        if (pos == RenderBlockFlowRareData::positiveMarginAfterDefault(*this) && neg == RenderBlockFlowRareData::negativeMarginAfterDefault(*this))
            return;
        materializeRareBlockFlowData();
    }

    rareBlockFlowData()->m_margins.setPositiveMarginAfter(pos);
    rareBlockFlowData()->m_margins.setNegativeMarginAfter(neg);
}

static bool inNormalFlow(RenderBox& child)
{
    CheckedPtr<RenderBoxModelObject> curr = child.containingBlock();
    while (curr && curr != &child.view()) {
        if (curr->isRenderFragmentedFlow())
            return true;
        if (curr->isFloatingOrOutOfFlowPositioned())
            return false;
        curr = curr->containingBlock();
    }
    return true;
}

// https://drafts.csswg.org/css-page-3/#using-named-pages
static AtomString usedPageValue(const RenderElement& renderer)
{
    for (CheckedRef ancestor : lineageOfType<RenderElement>(renderer)) {
        if (auto name = ancestor->style().pageName().tryValue())
            return name->value;
    }
    return emptyAtom();
}

enum class PageValueEdge : bool { Start, End };

static CheckedPtr<RenderBox> firstOrLastInFlowChild(const RenderBox& box, PageValueEdge edge)
{
    CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(box);
    if (!blockFlow || blockFlow->childrenInline())
        return nullptr;
    // A multicol container's content is in its flow. Column sets and spanners are siblings of the flow.
    if (CheckedPtr<RenderBox> multiColumnFlow = blockFlow->multiColumnFlow())
        return multiColumnFlow;
    CheckedPtr child = edge == PageValueEdge::Start ? blockFlow->firstInFlowChildBox() : blockFlow->lastInFlowChildBox();
    if (CheckedPtr placeholder = dynamicDowncast<RenderMultiColumnSpannerPlaceholder>(child))
        return placeholder->spanner();
    return child;
}

static AtomString startOrEndPageName(const RenderBox& box, PageValueEdge edge)
{
    AtomString name;
    for (CheckedPtr<const RenderBox> descendant = &box; descendant; descendant = firstOrLastInFlowChild(*descendant, edge)) {
        if (auto value = descendant->style().pageName().tryValue())
            name = value->value;
    }
    return name;
}

static bool pageValuesForceBreakBefore(const RenderBlockFlow& parent, const RenderBox& child)
{
    // A multicol container's children are its flow, column sets and spanners, not its content. Blocks inside inlines aren't supported.
    if (!parent.view().frameView().layoutContext().hasRenderersWithNamedPage() || parent.multiColumnFlow() || parent.childrenInline())
        return false;
    CheckedPtr previous = child.previousInFlowSiblingBox();
    if (!previous)
        return false;
    auto endName = startOrEndPageName(*previous, PageValueEdge::End);
    auto startName = startOrEndPageName(child, PageValueEdge::Start);
    if (endName == startName)
        return false;
    auto parentUsedValue = usedPageValue(parent);
    return (endName.isNull() ? parentUsedValue : endName) != (startName.isNull() ? parentUsedValue : startName);
}

LayoutUnit RenderBlockFlow::applyBeforeBreak(RenderBox& child, LayoutUnit logicalOffset)
{
    // FIXME: Add page break checking here when we support printing.
    CheckedPtr fragmentedFlow = enclosingFragmentedFlow();
    bool isInsideMulticolFlow = !!fragmentedFlow;
    bool checkColumnBreaks = fragmentedFlow && fragmentedFlow->shouldCheckColumnBreaks() && (!shouldApplyLayoutContainment() || child.previousSibling());
    bool checkPageBreaks = !checkColumnBreaks && view().frameView().layoutContext().layoutState()->pageLogicalHeight(); // FIXME: Once columns can print we have to check this.
    bool checkFragmentBreaks = false;
    bool checkBeforeAlways = (checkColumnBreaks && child.style().breakBefore() == BreakBetween::Column)
        || (checkPageBreaks && (alwaysPageBreak(child.style().breakBefore()) || pageValuesForceBreakBefore(*this, child)));
    if (checkBeforeAlways && inNormalFlow(child) && hasNextPage(logicalOffset)) {
        if (checkColumnBreaks) {
            if (isInsideMulticolFlow)
                checkFragmentBreaks = true;
        }
        if (checkFragmentBreaks) {
            LayoutUnit offsetBreakAdjustment;
            if (fragmentedFlow->addForcedFragmentBreak(this, offsetFromLogicalTopOfFirstPage() + logicalOffset, &child, true, &offsetBreakAdjustment))
                return logicalOffset + offsetBreakAdjustment;
        }
        return nextPageLogicalTop(logicalOffset, IncludePageBoundary);
    }
    return logicalOffset;
}

LayoutUnit RenderBlockFlow::applyAfterBreak(RenderBox& child, LayoutUnit logicalOffset, MarginInfo& marginInfo)
{
    // FIXME: Add page break checking here when we support printing.
    CheckedPtr fragmentedFlow = enclosingFragmentedFlow();
    bool isInsideMulticolFlow = !!fragmentedFlow;
    bool checkColumnBreaks = fragmentedFlow && fragmentedFlow->shouldCheckColumnBreaks();
    bool checkPageBreaks = !checkColumnBreaks && view().frameView().layoutContext().layoutState()->pageLogicalHeight(); // FIXME: Once columns can print we have to check this.
    bool checkFragmentBreaks = false;
    bool checkAfterAlways = (checkColumnBreaks && child.style().breakAfter() == BreakBetween::Column)
        || (checkPageBreaks && alwaysPageBreak(child.style().breakAfter()));
    if (checkAfterAlways && inNormalFlow(child) && hasNextPage(logicalOffset)) {

        // So our margin doesn't participate in the next collapsing steps.
        marginInfo.clearMargin();

        if (checkColumnBreaks) {
            if (isInsideMulticolFlow)
                checkFragmentBreaks = true;
        }
        if (checkFragmentBreaks) {
            LayoutUnit offsetBreakAdjustment;
            if (fragmentedFlow->addForcedFragmentBreak(this, offsetFromLogicalTopOfFirstPage() + logicalOffset, &child, false, &offsetBreakAdjustment))
                return logicalOffset + offsetBreakAdjustment;
        }
        return nextPageLogicalTop(logicalOffset, IncludePageBoundary);
    }
    return logicalOffset;
}

LayoutUnit RenderBlockFlow::adjustBlockChildForPagination(LayoutUnit logicalTopAfterClear, LayoutUnit estimateWithoutPagination, RenderBox& child, bool atBeforeSideOfBlock)
{
    auto* childRenderBlock = dynamicDowncast<RenderBlock>(child);

    if (estimateWithoutPagination != logicalTopAfterClear) {
        // Our guess prior to pagination movement was wrong. Before we attempt to paginate, let's try again at the new
        // position.
        setLogicalHeight(logicalTopAfterClear);
        setLogicalTopForChild(child, logicalTopAfterClear, ApplyLayoutDelta);

        if (child.shrinkToAvoidFloats()) {
            // The child's width depends on the line width. When the child shifts to clear an item, its width can
            // change (because it has more available line width). So mark the item as dirty.
            child.setChildNeedsLayout(MarkingBehavior::OnlyThis);
        }
        
        if (childRenderBlock) {
            if (!child.avoidsFloats() && childRenderBlock->containsFloats())
                downcast<RenderBlockFlow>(*childRenderBlock).markAllDescendantsWithFloatsForLayout();
            child.markForPaginationRelayoutIfNeeded();
        }

        // Our guess was wrong. Make the child lay itself out again.
        child.layoutIfNeeded();
    }

    LayoutUnit oldTop = logicalTopAfterClear;

    // If the object has a page or column break value of "before", then we should shift to the top of the next page.
    LayoutUnit result = applyBeforeBreak(child, logicalTopAfterClear);

    if (child.shouldApplySizeContainment())
        adjustSizeContainmentChildForPagination(child, result);

    // For replaced elements and scrolled elements, we want to shift them to the next page if they don't fit on the current one.
    LayoutUnit logicalTopBeforeUnsplittableAdjustment = result;
    LayoutUnit logicalTopAfterUnsplittableAdjustment = adjustForUnsplittableChild(child, result);
    
    LayoutUnit paginationStrut;
    LayoutUnit unsplittableAdjustmentDelta = logicalTopAfterUnsplittableAdjustment - logicalTopBeforeUnsplittableAdjustment;
    LayoutUnit childLogicalHeight = child.logicalHeight();
    if (unsplittableAdjustmentDelta) {
        setPageBreak(result, childLogicalHeight - unsplittableAdjustmentDelta);
        paginationStrut = unsplittableAdjustmentDelta;
    } else if (childRenderBlock && childRenderBlock->paginationStrut())
        paginationStrut = childRenderBlock->paginationStrut();

    if (paginationStrut) {
        // We are willing to propagate out to our parent block as long as we were at the top of the block prior
        // to collapsing our margins, and as long as we didn't clear or move as a result of other pagination.
        if (atBeforeSideOfBlock && oldTop == result && !isOutOfFlowPositioned() && !isRenderTableCell()) {
            // FIXME: Should really check if we're exceeding the page height before propagating the strut, but we don't
            // have all the information to do so (the strut only has the remaining amount to push). Gecko gets this wrong too
            // and pushes to the next page anyway, so not too concerned about it.
            setPaginationStrut(result + paginationStrut);
            if (childRenderBlock)
                childRenderBlock->setPaginationStrut(0);
        } else
            result += paginationStrut;
    }

    if (!unsplittableAdjustmentDelta) {
        if (LayoutUnit pageLogicalHeight = pageLogicalHeightForOffset(result)) {
            LayoutUnit remainingLogicalHeight = pageRemainingLogicalHeightForOffset(result, ExcludePageBoundary);
            LayoutUnit spaceShortage = child.logicalHeight() - remainingLogicalHeight;
            if (spaceShortage > 0) {
                // If the child crosses a column boundary, report a break, in case nothing inside it
                // has already done so. The column balancer needs to know how much it has to stretch
                // the columns to make more content fit. If no breaks are reported (but do occur),
                // the balancer will have no clue. Only measure the space after the last column
                // boundary, in case it crosses more than one.
                LayoutUnit spaceShortageInLastColumn = intMod(spaceShortage, pageLogicalHeight);
                setPageBreak(result, spaceShortageInLastColumn ? spaceShortageInLastColumn : spaceShortage);
            } else if (remainingLogicalHeight == pageLogicalHeight && offsetFromLogicalTopOfFirstPage() + child.logicalTop()) {
                // We're at the very top of a page or column, and it's not the first one. This child
                // may turn out to be the smallest piece of content that causes a page break, so we
                // need to report it.
                setPageBreak(result, childLogicalHeight);
            }
        }
    }

    // Similar to how we apply clearance. Boost height() to be the place where we're going to position the child.
    setLogicalHeight(logicalHeight() + (result - oldTop));
    
    // Return the final adjusted logical top.
    return result;
}

static inline LayoutUnit calculateMinimumPageHeight(const Style::ComputedStyle& renderStyle, const InlineIterator::LineBoxIterator& lastLine, LayoutUnit lineTop, LayoutUnit lineBottom)
{
    // We may require a certain minimum number of lines per page in order to satisfy
    // orphans and widows, and that may affect the minimum page height.
    unsigned lineCount = std::max<unsigned>(renderStyle.orphans().tryValue().value_or(1).value, renderStyle.widows().tryValue().value_or(1).value);
    if (lineCount > 1) {
        auto line = lastLine;
        for (unsigned i = 1; i < lineCount && line->previous(); i++)
            line = line->previous();

        // FIXME: Paginating using line overflow isn't all fine. See FIXME in
        // adjustLinePositionForPagination() for more details.
        lineTop = std::min(line->logicalTop(), line->inkOverflowLogicalTop());
    }
    return lineBottom - lineTop;
}

static inline bool needsAppleMailPaginationQuirk(const RenderBlockFlow& renderer)
{
    if (!renderer.pageSettings().appleMailPaginationQuirkEnabled)
        return false;

    RefPtr element = renderer.element();
    if (element && element->idForStyleResolution() == "messageContentContainer"_s)
        return true;

    return false;
}

NODELETE static void clearShouldBreakAtLineToAvoidWidowIfNeeded(RenderBlockFlow& blockFlow)
{
    if (!blockFlow.shouldBreakAtLineToAvoidWidow())
        return;
    blockFlow.clearShouldBreakAtLineToAvoidWidow();
}

RenderBlockFlow::LinePaginationAdjustment RenderBlockFlow::computeLineAdjustmentForPagination(const InlineIterator::LineBoxIterator& lineBox, LayoutUnit delta, LayoutUnit floatMinimumBottom)
{
    // In blocks-in-inline case the nested block has been adjusted already by the block layout code.
    bool isBlockInInline = lineBox->lineLeftmostLeafBox() && lineBox->lineLeftmostLeafBox()->isBlockLevelBox();
    if (isBlockInInline) {
        clearShouldBreakAtLineToAvoidWidowIfNeeded(*this);
        return { };
    }

    auto computeLeafBoxTopAndBottom = [&] {
        auto lineTop = LayoutUnit::max();
        auto lineBottom = LayoutUnit::min();
        for (auto& box : lineBox->leafBoxes()) {
            if (box.logicalTop() < lineTop)
                lineTop = box.logicalTop();
            if (box.logicalBottom() > lineBottom)
                lineBottom = box.logicalBottom();
        }
        return std::pair { lineTop, lineBottom };
    };

    auto logicalOverflowTop = LayoutUnit { lineBox->inkOverflowLogicalTop() };
    auto logicalOverflowBottom = LayoutUnit { lineBox->inkOverflowLogicalBottom() };
    auto logicalOverflowHeight = logicalOverflowBottom - logicalOverflowTop;
    auto logicalTop = LayoutUnit { lineBox->logicalTop() };
    auto logicalOffset = std::min(logicalTop, logicalOverflowTop);

    if (floatMinimumBottom) {
        // Don't push a float to the next page if it is taller than the page.
        auto floatHeight = floatMinimumBottom - logicalTop;
        if (floatHeight > pageLogicalHeightForOffset(floatMinimumBottom))
            floatMinimumBottom = 0_lu;
    }

    auto logicalBottom = std::max(std::max(LayoutUnit { lineBox->logicalBottom() }, logicalOverflowBottom), floatMinimumBottom);
    auto lineHeight = logicalBottom - logicalOffset;

    updateMinimumPageHeight(logicalOffset, calculateMinimumPageHeight(style(), lineBox, logicalOffset, logicalBottom));
    logicalOffset += delta;

    LayoutUnit pageLogicalHeight = pageLogicalHeightForOffset(logicalOffset);

    if (!pageLogicalHeight || !hasNextPage(logicalOffset)) {
        clearShouldBreakAtLineToAvoidWidowIfNeeded(*this);
        return { };
    }

    CheckedPtr fragmentedFlow = enclosingFragmentedFlow();
    bool hasUniformPageLogicalHeight = !fragmentedFlow || fragmentedFlow->fragmentsHaveUniformLogicalHeight();

    if (hasUniformPageLogicalHeight && logicalOverflowHeight > pageLogicalHeight) {
        // We are so tall that we are bigger than a page. Before we give up and just leave the line where it is, try drilling into the
        // line and computing a new height that excludes anything we consider "blank space". We will discard margins, descent, and even overflow. If we are
        // able to fit with the blank space and overflow excluded, we will give the line its own page with the highest non-blank element being aligned with the
        // top of the page.
        // FIXME: We are still honoring gigantic margins, which does leave open the possibility of blank pages caused by this heuristic. It remains to be seen whether or not
        // this will be a real-world issue. For now we don't try to deal with this problem.
        std::tie(logicalOffset, logicalBottom) = computeLeafBoxTopAndBottom();
        lineHeight = logicalBottom - logicalOffset;
        if (logicalOffset == LayoutUnit::max() || lineHeight > pageLogicalHeight) {
            // Give up. We're genuinely too big even after excluding blank space and overflow.
            clearShouldBreakAtLineToAvoidWidowIfNeeded(*this);
            return { };
        }
        pageLogicalHeight = pageLogicalHeightForOffset(logicalOffset);
    }

    LayoutUnit remainingLogicalHeight = pageRemainingLogicalHeightForOffset(logicalOffset, ExcludePageBoundary);

    int lineNumber = lineBox->lineIndex() + 1;
    if (remainingLogicalHeight < lineHeight || (shouldBreakAtLineToAvoidWidow() && lineBreakToAvoidWidow() == lineNumber)) {
        if (lineBreakToAvoidWidow() == lineNumber)
            clearShouldBreakAtLineToAvoidWidowIfNeeded(*this);
        // If we have a non-uniform page height, then we have to shift further possibly.
        if (!hasUniformPageLogicalHeight && !pushToNextPageWithMinimumLogicalHeight(remainingLogicalHeight, logicalOffset, lineHeight))
            return { };
        if (lineHeight > pageLogicalHeight) {
            // Split the top margin in order to avoid splitting the visible part of the line.
            remainingLogicalHeight -= std::min(lineHeight - pageLogicalHeight, std::max(0_lu, logicalOverflowTop - logicalTop));
        }
        LayoutUnit totalLogicalHeight = lineHeight + std::max<LayoutUnit>(0, logicalOffset);
        LayoutUnit pageLogicalHeightAtNewOffset = hasUniformPageLogicalHeight ? pageLogicalHeight : pageLogicalHeightForOffset(logicalOffset + remainingLogicalHeight);

        setPageBreak(logicalOffset, lineHeight - remainingLogicalHeight);

        bool avoidFirstLinePageBreak = lineBox->isFirst() && totalLogicalHeight < pageLogicalHeightAtNewOffset && !floatMinimumBottom;
        auto orphansValue = style().orphans().tryValue();
        bool affectedByOrphans = orphansValue && orphansValue->value >= lineNumber;

        if ((avoidFirstLinePageBreak || affectedByOrphans) && !isOutOfFlowPositioned() && !isRenderTableCell()) {
            if (needsAppleMailPaginationQuirk(*this))
                return { };

            auto firstLineBox = InlineIterator::firstLineBoxFor(*this);
            auto firstLineBoxOverflowTop = LayoutUnit { firstLineBox ? firstLineBox->inkOverflowLogicalTop() : 0 };
            auto firstLineUpperOverhang = std::max(-firstLineBoxOverflowTop, 0_lu);
            setPaginationStrut(remainingLogicalHeight + logicalOffset + firstLineUpperOverhang);

            return { };
        }

        return { remainingLogicalHeight, true };
    }

    if (remainingLogicalHeight == pageLogicalHeight) {
        // We're at the very top of a page or column.
        bool isFirstLine = lineBox->isFirst();
        if (!isFirstLine || offsetFromLogicalTopOfFirstPage())
            setPageBreak(logicalOffset, lineHeight);

        return { 0_lu, !isFirstLine };
    }

    return { };
}

void RenderBlockFlow::setBreakAtLineToAvoidWidow(int lineToBreak)
{
    ASSERT(lineToBreak >= 0);
    ensureRareBlockFlowData().m_lineBreakToAvoidWidow = lineToBreak;
}

void RenderBlockFlow::clearShouldBreakAtLineToAvoidWidow() const
{
    ASSERT(shouldBreakAtLineToAvoidWidow());
    if (!hasRareBlockFlowData())
        return;

    rareBlockFlowData()->m_lineBreakToAvoidWidow = -1;
}

bool RenderBlockFlow::hasNextPage(LayoutUnit logicalOffset) const
{
    ASSERT(view().frameView().layoutContext().layoutState() && view().frameView().layoutContext().layoutState()->isPaginated());

    CheckedPtr fragmentedFlow = enclosingFragmentedFlow();
    if (!fragmentedFlow)
        return true; // Printing and multi-column both make new pages to accommodate content.

    // See if we're in the last fragment.
    LayoutUnit pageOffset = offsetFromLogicalTopOfFirstPage() + logicalOffset;
    CheckedPtr fragment = fragmentedFlow->fragmentAtBlockOffset(this, pageOffset, true);
    if (!fragment)
        return false;

    // The last column set makes new columns to accommodate content.
    if (fragment->isLastFragment())
        return true;

    RenderFragmentContainer* startFragment = nullptr;
    RenderFragmentContainer* endFragment = nullptr;
    fragmentedFlow->getFragmentRangeForBox(*this, startFragment, endFragment);
    return (endFragment && fragment != endFragment);
}

LayoutUnit RenderBlockFlow::adjustForUnsplittableChild(RenderBox& child, LayoutUnit logicalOffset, LayoutUnit childBeforeMargin, LayoutUnit childAfterMargin)
{
    // When flexboxes are embedded inside a block flow, they don't perform any adjustments for unsplittable
    // children. We'll treat flexboxes themselves as unsplittable just to get them to paginate properly inside
    // a block flow.
    bool isUnsplittable = childBoxIsUnsplittableForFragmentation(child);
    if (!isUnsplittable) {
        auto* flexibleBox = dynamicDowncast<RenderFlexibleBox>(child);
        if (!(flexibleBox && !flexibleBox->isFlexibleBoxImpl()))
        return logicalOffset;
    }
    
    CheckedPtr fragmentedFlow = enclosingFragmentedFlow();
    LayoutUnit childLogicalHeight = logicalHeightForChild(child) + childBeforeMargin + childAfterMargin;
    LayoutUnit pageLogicalHeight = pageLogicalHeightForOffset(logicalOffset);
    bool hasUniformPageLogicalHeight = !fragmentedFlow || fragmentedFlow->fragmentsHaveUniformLogicalHeight();
    if (isUnsplittable)
        updateMinimumPageHeight(logicalOffset, childLogicalHeight);
    if (!pageLogicalHeight || (hasUniformPageLogicalHeight && childLogicalHeight > pageLogicalHeight)
        || !hasNextPage(logicalOffset))
        return logicalOffset;
    LayoutUnit remainingLogicalHeight = pageRemainingLogicalHeightForOffset(logicalOffset, ExcludePageBoundary);
    if (remainingLogicalHeight < childLogicalHeight) {
        if (!hasUniformPageLogicalHeight && !pushToNextPageWithMinimumLogicalHeight(remainingLogicalHeight, logicalOffset, childLogicalHeight))
            return logicalOffset;
        auto result = logicalOffset + remainingLogicalHeight;
        bool isInitialLetter = child.isFloating() && child.style().pseudoElementType() == PseudoElementType::FirstLetter && child.style().initialLetter().drop() > 0;
        if (isInitialLetter) {
            // Increase our logical height to ensure that lines all get pushed along with the letter.
            setLogicalHeight(logicalOffset + remainingLogicalHeight);
        }
        return result;
    }

    return logicalOffset;
}

bool RenderBlockFlow::pushToNextPageWithMinimumLogicalHeight(LayoutUnit& adjustment, LayoutUnit logicalOffset, LayoutUnit minimumLogicalHeight) const
{
    bool checkFragment = false;
    CheckedPtr fragmentedFlow = enclosingFragmentedFlow();
    CheckedPtr<RenderFragmentContainer> currentFragmentContainer;
    for (auto pageLogicalHeight = pageLogicalHeightForOffset(logicalOffset + adjustment); pageLogicalHeight; pageLogicalHeight = pageLogicalHeightForOffset(logicalOffset + adjustment)) {
        if (minimumLogicalHeight <= pageLogicalHeight)
            return true;
        auto adjustedOffset = logicalOffset + adjustment;
        if (!hasNextPage(adjustedOffset))
            return false;
        if (fragmentedFlow) {
            // While in layout and the columnsets are not balanced yet, we keep finding the same (infinite tall) column over and over again.
            CheckedPtr nextFragmentContainer = fragmentedFlow->fragmentAtBlockOffset(this, adjustedOffset, true);
            ASSERT(nextFragmentContainer);
            if (nextFragmentContainer == currentFragmentContainer)
                return false;
            currentFragmentContainer = nextFragmentContainer;
        }
        adjustment += pageLogicalHeight;
        checkFragment = true;
    }
    return !checkFragment;
}

void RenderBlockFlow::setPageBreak(LayoutUnit offset, LayoutUnit spaceShortage)
{
    if (CheckedPtr fragmentedFlow = enclosingFragmentedFlow())
        fragmentedFlow->setPageBreak(this, offsetFromLogicalTopOfFirstPage() + offset, spaceShortage);
}

void RenderBlockFlow::updateMinimumPageHeight(LayoutUnit offset, LayoutUnit minHeight)
{
    if (CheckedPtr fragmentedFlow = enclosingFragmentedFlow())
        fragmentedFlow->updateMinimumPageHeight(this, offsetFromLogicalTopOfFirstPage() + offset, minHeight);
}

LayoutUnit RenderBlockFlow::nextPageLogicalTop(LayoutUnit logicalOffset, PageBoundaryRule pageBoundaryRule) const
{
    LayoutUnit pageLogicalHeight = pageLogicalHeightForOffset(logicalOffset);
    if (!pageLogicalHeight)
        return logicalOffset;
    
    // The logicalOffset is in our coordinate space.  We can add in our pushed offset.
    LayoutUnit remainingLogicalHeight = pageRemainingLogicalHeightForOffset(logicalOffset);
    if (pageBoundaryRule == ExcludePageBoundary)
        return logicalOffset + (remainingLogicalHeight ? remainingLogicalHeight : pageLogicalHeight);
    return logicalOffset + remainingLogicalHeight;
}

LayoutUnit RenderBlockFlow::pageLogicalTopForOffset(LayoutUnit offset) const
{
    // Unsplittable objects clear out the pageLogicalHeight in the layout state as a way of signaling that no
    // pagination should occur. Therefore we have to check this first and bail if the value has been set to 0.
    auto* layoutState = view().frameView().layoutContext().layoutState();
    LayoutUnit pageLogicalHeight = layoutState->pageLogicalHeight();
    if (!pageLogicalHeight)
        return 0;

    LayoutUnit firstPageLogicalTop = isHorizontalWritingMode() ? layoutState->pageOffset().height() : layoutState->pageOffset().width();
    LayoutUnit blockLogicalTop = isHorizontalWritingMode() ? layoutState->layoutOffset().height() : layoutState->layoutOffset().width();

    LayoutUnit cumulativeOffset = offset + blockLogicalTop;
    if (CheckedPtr fragmentedFlow = enclosingFragmentedFlow())
        return firstPageLogicalTop + fragmentedFlow->pageLogicalTopForOffset(cumulativeOffset - firstPageLogicalTop);

    return cumulativeOffset - roundToInt(cumulativeOffset - firstPageLogicalTop) % roundToInt(pageLogicalHeight);
}

LayoutUnit RenderBlockFlow::pageLogicalHeightForOffset(LayoutUnit offset) const
{
    // Unsplittable objects clear out the pageLogicalHeight in the layout state as a way of signaling that no
    // pagination should occur. Therefore we have to check this first and bail if the value has been set to 0.
    LayoutUnit pageLogicalHeight = view().frameView().layoutContext().layoutState()->pageLogicalHeight();
    if (!pageLogicalHeight)
        return 0;
    
    // Now check for a flow thread.
    if (CheckedPtr fragmentedFlow = enclosingFragmentedFlow())
        return fragmentedFlow->pageLogicalHeightForOffset(offset + offsetFromLogicalTopOfFirstPage());
    return pageLogicalHeight;
}

LayoutUnit RenderBlockFlow::pageRemainingLogicalHeightForOffset(LayoutUnit offset, PageBoundaryRule pageBoundaryRule) const
{
    offset += offsetFromLogicalTopOfFirstPage();
    
    if (CheckedPtr fragmentedFlow = enclosingFragmentedFlow())
        return fragmentedFlow->pageRemainingLogicalHeightForOffset(offset, pageBoundaryRule);

    LayoutUnit pageLogicalHeight = view().frameView().layoutContext().layoutState()->pageLogicalHeight();
    LayoutUnit remainingHeight = pageLogicalHeight - intMod(offset, pageLogicalHeight);
    if (pageBoundaryRule == IncludePageBoundary) {
        // If includeBoundaryPoint is true the line exactly on the top edge of a
        // column will act as being part of the previous column.
        remainingHeight = intMod(remainingHeight, pageLogicalHeight);
    }
    return remainingHeight;
}

LayoutUnit RenderBlockFlow::logicalHeightForChildForFragmentation(const RenderBox& child) const
{
    return logicalHeightForChild(child);
}

void RenderBlockFlow::adjustSizeContainmentChildForPagination(RenderBox& child, LayoutUnit offset)
{
    if (!child.shouldApplySizeContainment())
        return;

    LayoutUnit childOverflowHeight = child.isHorizontalWritingMode() ? child.layoutOverflowRect().maxY() : child.layoutOverflowRect().maxX();
    LayoutUnit childLogicalHeight = std::max(child.logicalHeight(), childOverflowHeight);

    LayoutUnit remainingLogicalHeight = pageRemainingLogicalHeightForOffset(offset, ExcludePageBoundary);

    LayoutUnit spaceShortage = childLogicalHeight - remainingLogicalHeight;
    if (spaceShortage <= 0)
        return;

    if (CheckedPtr fragmentedFlow = enclosingFragmentedFlow())
        fragmentedFlow->updateSpaceShortageForSizeContainment(this, offsetFromLogicalTopOfFirstPage() + offset, spaceShortage);
}

bool RenderBlockFlow::containsFloats() const
{
    return m_placedFloats && !m_placedFloats->isEmpty();
}

bool RenderBlockFlow::containsFloat(const RenderBox& renderer) const
{
    return m_placedFloats && m_placedFloats->contains(protect(renderer.layoutBox()));
}

bool RenderBlockFlow::subtreeContainsFloat(const RenderBox& renderer) const
{
    if (containsFloat(renderer))
        return true;

    for (CheckedPtr blockFlow = RenderTraversal::firstWithin<RenderBlockFlow>(*this); blockFlow; blockFlow = RenderTraversal::next<RenderBlockFlow>(*blockFlow, this)) {
        if (blockFlow->containsFloat(renderer))
            return true;
    }

    return false;
}

bool RenderBlockFlow::subtreeContainsFloats() const
{
    if (containsFloats())
        return true;

    for (CheckedPtr blockFlow = RenderTraversal::firstWithin<RenderBlockFlow>(*this); blockFlow; blockFlow = RenderTraversal::next<RenderBlockFlow>(*blockFlow, this)) {
        if (blockFlow->containsFloats())
            return true;
    }

    return false;
}

void RenderBlockFlow::updateStylesForColumnChildren(const Style::ComputedStyle* oldStyle)
{
    auto columnsNeedLayout = oldStyle && (oldStyle->columnCount() != style().columnCount() || oldStyle->columnWidth() != style().columnWidth() || oldStyle->overflowContinue() != style().overflowContinue());
    for (CheckedPtr child = firstChildBox(); child && (child->isRenderFragmentedFlow() || child->isRenderMultiColumnSet()); child = child->nextSiblingBox()) {
        child->setStyle(Style::ComputedStyle::createAnonymousStyleWithDisplay(protect(style()), Style::DisplayType::BlockFlow));
        if (columnsNeedLayout)
            child->setNeedsLayoutAndInvalidateContentLogicalWidths();
    }
}

// A float from another block's list, for the block's list: at its position there minus the offset, whose width is on the horizontal axis in every writing mode.
static Layout::PlacedFloats::Item copiedFloatItem(const RenderBlockFlow& block, const RenderBlockFlow& fromBlock, const Layout::PlacedFloats::Item& floatItem, LayoutSize offset)
{
    CheckedRef floatBox = downcast<RenderBox>(*protect(floatItem.layoutBox())->rendererForIntegration());
    // Each list is in the inline direction of its block.
    auto fromLeftToRight = fromBlock.writingMode().isLogicalLeftInlineStart();
    auto isLeftToRight = block.writingMode().isLogicalLeftInlineStart();

    auto marginBoxSize = floatItem.marginBoxSize();
    auto marginBoxLogicalLeft = fromLeftToRight ? floatItem.marginBoxLeft().value() : fromBlock.logicalWidth() - floatItem.marginBoxRight().value();
    auto marginBoxLogicalTopLeft = LayoutPoint { marginBoxLogicalLeft, floatItem.marginBoxTop().value() } - (block.isHorizontalWritingMode() ? offset : offset.transposedSize());
    auto inlineAxisMargin = floatItem.inlineAxisMargin();
    auto marginOnLogicalLeft = fromLeftToRight ? inlineAxisMargin.start : inlineAxisMargin.end;
    auto marginBefore = floatItem.borderBoxTop().value() - floatItem.marginBoxTop().value();
    auto borderBoxLogicalWidth = block.logicalWidthForChild(floatBox);
    auto borderBoxLogicalHeight = block.logicalHeightForChild(floatBox);

    auto marginOnLogicalRight = marginBoxSize.width() - marginOnLogicalLeft - borderBoxLogicalWidth;
    auto marginStart = isLeftToRight ? marginOnLogicalLeft : marginOnLogicalRight;
    auto marginEnd = isLeftToRight ? marginOnLogicalRight : marginOnLogicalLeft;

    auto marginBoxInlineStart = isLeftToRight ? marginBoxLogicalTopLeft.x() : block.logicalWidth() - (marginBoxLogicalTopLeft.x() + marginBoxSize.width());
    auto borderBoxTopLeft = LayoutPoint { marginBoxInlineStart + marginStart, marginBoxLogicalTopLeft.y() + marginBefore };

    auto boxGeometry = Layout::BoxGeometry { };
    boxGeometry.setTopLeft(borderBoxTopLeft);
    boxGeometry.setContentBoxWidth(borderBoxLogicalWidth);
    boxGeometry.setContentBoxHeight(borderBoxLogicalHeight);
    boxGeometry.setBorder({ });
    boxGeometry.setPadding({ });
    boxGeometry.setHorizontalMargin({ marginStart, marginEnd });
    boxGeometry.setVerticalMargin({ marginBefore, marginBoxSize.height() - marginBefore - borderBoxLogicalHeight });

    auto position = (floatBox->usedStyle().floating() == UsedFloat::Left) == isLeftToRight ? Layout::PlacedFloats::Item::Position::Start : Layout::PlacedFloats::Item::Position::End;
    auto marginBoxRect = Layout::Rect { marginBoxLogicalTopLeft.y(), marginBoxInlineStart, marginBoxSize.width(), marginBoxSize.height() };
    return { protect(floatBox->layoutBox()), position, marginBoxRect, boxGeometry, borderBoxTopLeft };
}

void RenderBlockFlow::addFloatsToNewParent(RenderBlockFlow& toBlockFlow) const
{
    // When a portion of the render tree is being detached, anonymous blocks
    // will be combined as their children are deleted. In this process, the
    // anonymous block later in the tree is merged into the one preceeding it.
    // It can happen that the later block (this) contains floats that the
    // previous block (toBlockFlow) did not contain, and thus are not in the
    // float list for toBlockFlow. This can result in toBlockFlow
    // containing floats that are not in its float list, but are in
    // the float lists of siblings and parents. This can cause
    // problems when the float itself is deleted, since the deletion code
    // assumes that if a float is not in its containing block's float
    // list, it isn't in any float list. In order to
    // preserve this condition (removing it has serious performance
    // implications), we need to copy the floats from the old block
    // (this) to the new block (toBlockFlow). The float's metrics will likely
    // all be wrong, but since toBlockFlow is already marked for layout, this
    // will get fixed before anything gets displayed.
    // See bug https://bugs.webkit.org/show_bug.cgi?id=115566
    if (!m_placedFloats)
        return;

    if (protect(layoutContext())->isSkippedContentForLayout(toBlockFlow))
        return;

    for (auto& floatItem : m_placedFloats->list()) {
        CheckedRef floatBox = downcast<RenderBox>(*protect(floatItem.layoutBox())->rendererForIntegration());
        if (toBlockFlow.containsFloat(floatBox))
            continue;
        toBlockFlow.placedFloats().add(copiedFloatItem(toBlockFlow, *this, floatItem, { }));
    }
}

void RenderBlockFlow::computeInFlowOverflow(LayoutRect contentArea, OptionSet<ComputeOverflowOptions> options)
{
    RenderBlock::computeInFlowOverflow(contentArea, options);

    auto addOverflowFromFloats = [&] {
        if (!containsFloats())
            return;
        auto shouldIncludeFloats = !multiColumnFlow() && (options.contains(ComputeOverflowOptions::RecomputeFloats) || createsNewFormattingContext() || hasSelfPaintingLayer());

        // Painting and hit testing reach the floats of this block, overhanging ones included, through its ink overflow.
        // Floats with a layer of their own are included too, since the layer can stop painting itself without this block being laid out again.
        auto addInkOverflowFromOwnFloat = [&](const RenderBox& floatBox, LayoutSize offset) {
            if (paintContainmentApplies() || hasPotentiallyScrollableOverflow())
                return;
            auto floatInkOverflowRect = floatBox.visualOverflowRectForPropagation(writingMode());
            floatInkOverflowRect.move(offset);
            if (CheckedPtr fragmentedFlow = enclosingFragmentedFlow())
                fragmentedFlow->addFragmentsVisualOverflow(*this, floatInkOverflowRect);
            addVisualOverflow(floatInkOverflowRect);
        };

        for (auto& floatItem : m_placedFloats->list()) {
            CheckedRef floatBox = downcast<RenderBox>(*protect(floatItem.layoutBox())->rendererForIntegration());
            // The floats that intrude from the parent or a previous sibling add to the overflow of the block they are in.
            if (!floatBox->isDescendantOf(this))
                continue;
            auto borderBoxOffset = toLayoutSize(Layout::IntegrationUtils::toMarginAndBorderBoxVisualRect(floatItem.boxGeometry(), borderBoxSize(), writingMode()).second.location());
            if (shouldIncludeFloats)
                addOverflowFromFloatBox(floatBox, borderBoxOffset);
            if (floatBox->containingBlock() == this)
                addInkOverflowFromOwnFloat(floatBox, borderBoxOffset);
        }
    };
    addOverflowFromFloats();
}

void RenderBlockFlow::clipOutFloatingBoxes(const RenderBlock& rootBlock, const PaintInfo* paintInfo, const LayoutPoint& rootBlockPhysicalPosition, const LayoutSize& offsetFromRootBlock) const
{
    if (!m_placedFloats)
        return;

    for (auto& floatItem : m_placedFloats->list()) {
        CheckedRef floatRenderer = downcast<RenderBox>(*protect(floatItem.layoutBox())->rendererForIntegration());
        auto floatBox = Layout::IntegrationUtils::toMarginAndBorderBoxVisualRect(floatItem.boxGeometry(), borderBoxSize(), writingMode()).second;
        // Pagination may lay the float out again after it is placed, and the float paints with the size it has now.
        floatBox.setSize(floatRenderer->borderBoxSize());
        floatBox.move(offsetFromRootBlock);
        rootBlock.blockStartRelativeToPhysical(floatBox);
        floatBox.moveBy(rootBlockPhysicalPosition);
        paintInfo->context().clipOut(snappedIntRect(floatBox));
    }
}

void RenderBlockFlow::insertFloatingBoxAndMarkForLayout(RenderBox& floatBox, const MarginInfo& marginInfo)
{
    ASSERT(floatBox.isFloating());
    ASSERT(!layoutContext().isSkippedContentForLayout(*this));

    // Our location is irrelevant if we're unsplittable or no pagination is in effect. Just lay out the float.
    bool isChildRenderBlock = floatBox.isRenderBlock();
    if (isChildRenderBlock && !floatBox.needsLayout() && view().frameView().layoutContext().layoutState()->pageLogicalHeightChanged())
        floatBox.setChildNeedsLayout(MarkingBehavior::OnlyThis);

    bool needsBlockDirectionLocationSetBeforeLayout = isChildRenderBlock && view().frameView().layoutContext().layoutState()->needsBlockDirectionLocationSetBeforeLayout();
    if (!needsBlockDirectionLocationSetBeforeLayout || isWritingModeRoot()) {
        // We are unsplittable if we're a block flow root.
        floatBox.layoutIfNeeded();
    } else {
        floatBox.updateLogicalWidth();
        floatBox.computeAndSetBlockDirectionMargins(*this);
    }

    // The block lists the float already, and it stays where it is.
    if (containsFloat(floatBox))
        return;

    // The float goes into the list once it is placed.
    adjustFloatingBlock(marginInfo, floatBox, logicalWidthForChild(floatBox) + marginStartForChild(floatBox) + marginEndForChild(floatBox));
}

Layout::PlacedFloats& RenderBlockFlow::placedFloats()
{
    if (!m_placedFloats)
        m_placedFloats = makeUnique<Layout::PlacedFloats>(protect(layoutBox()));
    return *m_placedFloats;
}

void RenderBlockFlow::clearPlacedFloats()
{
    if (m_placedFloats)
        m_placedFloats->clear();
}

void RenderBlockFlow::removeFloatingBox(RenderBox& floatBox)
{
    if (m_placedFloats)
        m_placedFloats->remove(protect(floatBox.layoutBox()));
}

bool RenderBlockFlow::hasLeftFloats() const
{
    if (!m_placedFloats)
        return false;
    // The list is in the block's inline direction, as its FloatingContext is.
    return writingMode().isLogicalLeftInlineStart() ? m_placedFloats->hasStartPositioned() : m_placedFloats->hasEndPositioned();
}

bool RenderBlockFlow::hasRightFloats() const
{
    if (!m_placedFloats)
        return false;
    return writingMode().isLogicalLeftInlineStart() ? m_placedFloats->hasEndPositioned() : m_placedFloats->hasStartPositioned();
}

auto RenderBlockFlow::offsetForPositioningFloat(UsedFloat floatType, LayoutUnit logicalTop, LayoutUnit fixedOffset) const -> OffsetForPositioningFloat
{
    // The list is in the block's inline direction, as its FloatingContext is.
    auto isLeftToRight = writingMode().isLogicalLeftInlineStart();
    auto blockLogicalWidth = logicalWidth();
    auto isLeftFloat = floatType == UsedFloat::Left;
    auto result = OffsetForPositioningFloat { fixedOffset, { } };
    for (auto& floatItem : m_placedFloats->list()) {
        if ((floatItem.isStartPositioned() == isLeftToRight) != isLeftFloat)
            continue;
        // A float that takes no room vertically doesn't count, even in vertical writing modes.
        auto marginBoxSize = floatItem.marginBoxSize();
        if (!(isHorizontalWritingMode() ? marginBoxSize.height() : marginBoxSize.width()))
            continue;
        // FIXME: The float's block axis edges shouldn't need to be floored. See <https://webkit.org/b/125831> for more details.
        if (logicalTop < floatItem.marginBoxTop().value().floor() || logicalTop >= floatItem.marginBoxBottom().value().floor())
            continue;
        auto edge = [&] {
            if (isLeftFloat)
                return isLeftToRight ? floatItem.marginBoxRight().value() : blockLogicalWidth - floatItem.marginBoxLeft().value();
            return isLeftToRight ? floatItem.marginBoxLeft().value() : blockLogicalWidth - floatItem.marginBoxRight().value();
        }();
        if (isLeftFloat ? edge <= result.offset : edge >= result.offset)
            continue;
        result = { edge, floatItem.marginBoxBottom().value() - logicalTop };
    }
    return result;
}

auto RenderBlockFlow::logicalLeftOffsetForPositioningFloat(LayoutUnit logicalTop, LayoutUnit fixedOffset) const -> OffsetForPositioningFloat
{
    auto result = OffsetForPositioningFloat { fixedOffset, { } };
    if (hasLeftFloats())
        result = offsetForPositioningFloat(UsedFloat::Left, logicalTop, fixedOffset);
    result.offset = adjustLogicalLeftOffsetForLine(result.offset);
    return result;
}

auto RenderBlockFlow::logicalRightOffsetForPositioningFloat(LayoutUnit logicalTop, LayoutUnit fixedOffset) const -> OffsetForPositioningFloat
{
    auto result = OffsetForPositioningFloat { fixedOffset, { } };
    if (hasRightFloats())
        result = offsetForPositioningFloat(UsedFloat::Right, logicalTop, fixedOffset);
    result.offset = adjustLogicalRightOffsetForLine(result.offset);
    return result;
}

// The block's FloatingContext is rooted at the block and works in its inline direction, and a float child's containing block is the block itself.
static Layout::FloatingContext::ContainingBlock floatContainingBlock(const RenderBlockFlow& block)
{
    auto contentBoxLogicalLeft = block.logicalLeftOffsetForContent();
    auto contentBoxLogicalWidth = block.logicalRightOffsetForContent() - contentBoxLogicalLeft;
    auto contentBoxInlineStart = block.writingMode().isLogicalLeftInlineStart() ? contentBoxLogicalLeft : block.logicalWidth() - (contentBoxLogicalLeft + contentBoxLogicalWidth);
    return { { }, { contentBoxInlineStart, contentBoxLogicalWidth } };
}

auto RenderBlockFlow::computeLogicalLocationForFloat(RenderBox& childBox, LayoutUnit marginBoxLogicalWidth, LayoutUnit& logicalTopOffset) -> FloatLogicalLocation
{
    bool isInitialLetter = childBox.style().pseudoElementType() == PseudoElementType::FirstLetter && childBox.style().initialLetter().drop() > 0;

    if (isInitialLetter) {
        if (auto lowestInitialLetterLogicalBottom = this->lowestInitialLetterLogicalBottom()) {
            auto letterClearance =  *lowestInitialLetterLogicalBottom - logicalTopOffset;
            if (letterClearance > 0) {
                logicalTopOffset += letterClearance;
                setLogicalHeight(logicalHeight() + letterClearance);
            }
        }
    }

    auto floatLogicalLeftFromFloatingContext = [&] {
        auto isLeftToRight = writingMode().isLogicalLeftInlineStart();
        auto borderBoxInlineSize = logicalWidth();
        auto containingBlock = floatContainingBlock(*this);

        auto marginStart = marginStartForChild(childBox);
        auto marginEnd = marginEndForChild(childBox);
        auto marginBefore = marginBeforeForChild(childBox);
        auto borderBoxLogicalWidth = marginBoxLogicalWidth - marginStart - marginEnd;

        auto boxGeometry = Layout::BoxGeometry { };
        boxGeometry.setTopLeft({ containingBlock.contentBox.logicalLeft + marginStart, logicalTopOffset + marginBefore });
        boxGeometry.setContentBoxWidth(borderBoxLogicalWidth);
        boxGeometry.setContentBoxHeight(logicalHeightForChild(childBox));
        boxGeometry.setBorder({ });
        boxGeometry.setPadding({ });
        boxGeometry.setHorizontalMargin({ marginStart, marginEnd });
        boxGeometry.setVerticalMargin({ marginBefore, marginAfterForChild(childBox) });

        auto floatingContext = Layout::FloatingContext { protect(layoutBox()), placedFloats(), { }, borderBoxInlineSize };
        auto borderBoxTopLeft = floatingContext.positionForFloat(protect(childBox.layoutBox()), boxGeometry, containingBlock);

        logicalTopOffset = borderBoxTopLeft.y() - marginBefore;
        auto borderBoxLogicalLeft = isLeftToRight ? borderBoxTopLeft.x() : borderBoxInlineSize - (borderBoxTopLeft.x() + borderBoxLogicalWidth);
        return borderBoxLogicalLeft - (isLeftToRight ? marginStart : marginEnd);
    };

    auto floatLogicalLeftAlignedWithLineGrid = [&] {
        LayoutUnit logicalLeftOffset = logicalLeftOffsetForContent(); // Constant part of left offset.
        LayoutUnit logicalRightOffset = logicalRightOffsetForContent(); // Constant part of right offset.

        LayoutUnit floatLogicalWidth = std::min(marginBoxLogicalWidth, logicalRightOffset - logicalLeftOffset); // The width we look for.

        bool insideFragmentedFlow = enclosingFragmentedFlow();

        // Down to where the float that narrows the space ends, a pixel at a time when a side has no float.
        auto distanceToNextPosition = [](const OffsetForPositioningFloat& left, const OffsetForPositioningFloat& right) {
            return std::min(left.heightRemaining.value_or(1_lu), right.heightRemaining.value_or(1_lu));
        };

        if (childBox.usedStyle().floating() == UsedFloat::Left) {
            auto left = logicalLeftOffsetForPositioningFloat(logicalTopOffset, logicalLeftOffset);
            auto right = logicalRightOffsetForPositioningFloat(logicalTopOffset, logicalRightOffset);
            while (right.offset - left.offset < floatLogicalWidth) {
                logicalTopOffset += distanceToNextPosition(left, right);
                left = logicalLeftOffsetForPositioningFloat(logicalTopOffset, logicalLeftOffset);
                if (insideFragmentedFlow) {
                    // Have to re-evaluate all of our offsets, since they may have changed.
                    logicalRightOffset = logicalRightOffsetForContent(); // Constant part of right offset.
                    logicalLeftOffset = logicalLeftOffsetForContent(); // Constant part of left offset.
                    floatLogicalWidth = std::min(marginBoxLogicalWidth, logicalRightOffset - logicalLeftOffset);
                }
                right = logicalRightOffsetForPositioningFloat(logicalTopOffset, logicalRightOffset);
            }
            return std::max(logicalLeftOffset - borderAndPaddingLogicalLeft(), left.offset);
        }
        auto right = logicalRightOffsetForPositioningFloat(logicalTopOffset, logicalRightOffset);
        auto left = logicalLeftOffsetForPositioningFloat(logicalTopOffset, logicalLeftOffset);
        while (right.offset - left.offset < floatLogicalWidth) {
            logicalTopOffset += distanceToNextPosition(left, right);
            right = logicalRightOffsetForPositioningFloat(logicalTopOffset, logicalRightOffset);
            if (insideFragmentedFlow) {
                // Have to re-evaluate all of our offsets, since they may have changed.
                logicalRightOffset = logicalRightOffsetForContent(); // Constant part of right offset.
                logicalLeftOffset = logicalLeftOffsetForContent(); // Constant part of left offset.
                floatLogicalWidth = std::min(marginBoxLogicalWidth, logicalRightOffset - logicalLeftOffset);
            }
            left = logicalLeftOffsetForPositioningFloat(logicalTopOffset, logicalLeftOffset);
        }
        // Use the original width of the float here, since the local variable
        // |floatLogicalWidth| was capped to the available line width. See
        // fast/block/float/clamped-right-float.html.
        return right.offset - marginBoxLogicalWidth;
    };
    auto floatLogicalLeft = style().lineAlign() == LineAlign::None ? floatLogicalLeftFromFloatingContext() : floatLogicalLeftAlignedWithLineGrid();

    LayoutUnit childLogicalLeftMargin = writingMode().isLogicalLeftInlineStart() ? marginStartForChild(childBox) : marginEndForChild(childBox);
    LayoutUnit childBeforeMargin = marginBeforeForChild(childBox);
    
    if (isInitialLetter)
        adjustInitialLetterPosition(childBox, logicalTopOffset, childBeforeMargin);
    
    setLogicalLeftForChild(childBox, floatLogicalLeft + childLogicalLeftMargin);
    setLogicalTopForChild(childBox, logicalTopOffset + childBeforeMargin);
    return { floatLogicalLeft, childLogicalLeftMargin, childBeforeMargin };
}

void RenderBlockFlow::adjustInitialLetterPosition(RenderBox& childBox, LayoutUnit& logicalTopOffset, LayoutUnit& marginBeforeOffset)
{
    CheckedRef style = firstLineStyle();
    CheckedRef fontMetrics = style->metricsOfPrimaryFont();
    if (!fontMetrics->capHeight())
        return;

    LayoutUnit heightOfLine = lineHeight();
    LayoutUnit beforeMarginBorderPadding = childBox.borderAndPaddingBefore() + childBox.marginBefore(childBox.writingMode());
    
    // Make an adjustment to align with the cap height of a theoretical block line.
    LayoutUnit adjustment = fontMetrics->intAscent() + (heightOfLine - fontMetrics->intHeight()) / 2 - fontMetrics->intCapHeight() - beforeMarginBorderPadding;
    logicalTopOffset += adjustment;

    // For sunken and raised caps, we have to make some adjustments. Test if we're sunken or raised (dropHeightDelta will be
    // positive for raised and negative for sunken).
    int dropHeightDelta = childBox.style().initialLetter().height() - childBox.style().initialLetter().drop();

    // If we're sunken, the float needs to shift down but lines still need to avoid it. In order to do that we increase the float's margin.
    if (dropHeightDelta < 0)
        marginBeforeOffset += -dropHeightDelta * heightOfLine;
    
    // If we're raised, then we actually have to grow the height of the block, since the lines have to be pushed down as though we're placing
    // empty lines beside the first letter.
    if (dropHeightDelta > 0)
        setLogicalHeight(logicalHeight() + dropHeightDelta * heightOfLine);
}

void RenderBlockFlow::positionNewFloat(RenderBox& childBox, LayoutUnit marginBoxLogicalWidth)
{
    ASSERT(childBox.containingBlock() == this);

    LayoutUnit logicalTop = logicalHeight();
    // The float cannot start above the top position of an earlier float.
    if (auto lowestFloatTop = placedFloats().lowestTopPositionOnBlockAxis())
        logicalTop = std::max(lowestFloatTop->value(), logicalTop);

    LayoutRect oldRect = childBox.borderBoxRectInContainer();
    auto childBoxUsedClear = childBox.usedStyle().clear();
    if (childBoxUsedClear == UsedClear::Left || childBoxUsedClear == UsedClear::Both)
        logicalTop = std::max(lowestFloatLogicalBottom(UsedClear::Left), logicalTop);
    if (childBoxUsedClear == UsedClear::Right || childBoxUsedClear == UsedClear::Both)
        logicalTop = std::max(lowestFloatLogicalBottom(UsedClear::Right), logicalTop);

    auto floatLocation = computeLogicalLocationForFloat(childBox, marginBoxLogicalWidth, logicalTop);
    LayoutUnit childLogicalTop = logicalTopForChild(childBox);

    estimateFragmentRangeForBoxChild(childBox);

    childBox.markForPaginationRelayoutIfNeeded();
    childBox.layoutIfNeeded();

    auto* layoutState = view().frameView().layoutContext().layoutState();
    bool isPaginated = layoutState->isPaginated();
    if (isPaginated) {
        // If we are unsplittable and don't fit, then we need to move down.
        // We include our margins as part of the unsplittable area.
        LayoutUnit newLogicalTop = adjustForUnsplittableChild(childBox, logicalTop, childLogicalTop - logicalTop, marginAfterForChild(childBox));

        // See if we have a pagination strut that is making us move down further.
        // Note that an unsplittable child can't also have a pagination strut, so this
        // is exclusive with the case above.
        CheckedPtr childBlock = dynamicDowncast<RenderBlock>(childBox);
        if (childBlock && childBlock->paginationStrut()) {
            newLogicalTop += childBlock->paginationStrut();
            childBlock->setPaginationStrut(0);
        }

        if (newLogicalTop != logicalTop) {
            floatLocation = computeLogicalLocationForFloat(childBox, marginBoxLogicalWidth, newLogicalTop);
            if (childBlock)
                childBlock->setChildNeedsLayout(MarkingBehavior::OnlyThis);
            childBox.layoutIfNeeded();
            logicalTop = newLogicalTop;
        }

        if (updateFragmentRangeForBoxChild(childBox)) {
            childBox.setNeedsLayout(MarkingBehavior::OnlyThis);
            childBox.layoutIfNeeded();
        }
    }

    auto marginBoxLogicalHeight = logicalHeightForChildForFragmentation(childBox) + (logicalTopForChild(childBox) - logicalTop) + marginAfterForChild(childBox);

    // The placed float takes its shape from the float's layout box.
    if (ShapeOutsideInfo* shapeOutside = childBox.shapeOutsideInfo()) {
        shapeOutside->invalidateForSizeChangeIfNeeded();
        protect(childBox.layoutBox())->setShape(&shapeOutside->computedShape());
    } else if (childBox.layoutBox().shape())
        protect(childBox.layoutBox())->setShape({ });

    auto isLeftToRight = writingMode().isLogicalLeftInlineStart();
    auto borderBoxLogicalWidth = logicalWidthForChild(childBox);
    auto borderBoxLogicalHeight = logicalHeightForChild(childBox);
    auto marginOnLogicalRight = marginBoxLogicalWidth - floatLocation.marginOnLogicalLeft - borderBoxLogicalWidth;
    auto marginStart = isLeftToRight ? floatLocation.marginOnLogicalLeft : marginOnLogicalRight;
    auto marginEnd = isLeftToRight ? marginOnLogicalRight : floatLocation.marginOnLogicalLeft;
    auto marginBoxInlineStart = isLeftToRight ? floatLocation.marginBoxLogicalLeft : logicalWidth() - (floatLocation.marginBoxLogicalLeft + marginBoxLogicalWidth);

    auto boxGeometry = Layout::BoxGeometry { };
    boxGeometry.setTopLeft({ marginBoxInlineStart + marginStart, logicalTop + floatLocation.marginBefore });
    boxGeometry.setContentBoxWidth(borderBoxLogicalWidth);
    boxGeometry.setContentBoxHeight(borderBoxLogicalHeight);
    boxGeometry.setBorder({ });
    boxGeometry.setPadding({ });
    boxGeometry.setHorizontalMargin({ marginStart, marginEnd });
    boxGeometry.setVerticalMargin({ floatLocation.marginBefore, marginBoxLogicalHeight - floatLocation.marginBefore - borderBoxLogicalHeight });
    auto& placedFloats = this->placedFloats();
    // The block is the float's containing block and the FloatingContext's root.
    auto floatingContext = Layout::FloatingContext { protect(layoutBox()), placedFloats, { }, logicalWidth() };
    placedFloats.add(floatingContext.makeFloatItem(protect(childBox.layoutBox()), boxGeometry, { }));

    // If the child moved, we have to repaint it.
    if (childBox.checkForRepaintDuringLayout())
        childBox.repaintDuringLayoutIfMoved(oldRect);
}

LayoutUnit RenderBlockFlow::logicalLeftFloatOffsetForLine(LayoutUnit logicalTop, LayoutUnit fixedOffset, LayoutUnit logicalHeight) const
{
    if (!hasLeftFloats())
        return fixedOffset;

    auto leftFloatsEdge = floatEdgesFromFloatingContext(logicalTop, logicalHeight).first;
    return leftFloatsEdge ? std::max(fixedOffset, *leftFloatsEdge) : fixedOffset;
}

LayoutUnit RenderBlockFlow::logicalRightFloatOffsetForLine(LayoutUnit logicalTop, LayoutUnit fixedOffset, LayoutUnit logicalHeight) const
{
    if (!hasRightFloats())
        return fixedOffset;

    auto rightFloatsEdge = floatEdgesFromFloatingContext(logicalTop, logicalHeight).second;
    return rightFloatsEdge ? std::min(fixedOffset, *rightFloatsEdge) : fixedOffset;
}

std::pair<std::optional<LayoutUnit>, std::optional<LayoutUnit>> RenderBlockFlow::floatEdgesFromFloatingContext(LayoutUnit logicalTop, LayoutUnit logicalHeight) const
{
    auto candidateTop = Layout::AxisPosition<Layout::FormattingContextRoot> { logicalTop };
    auto candidateBottom = candidateTop + logicalHeight;
    auto floatingContext = Layout::FloatingContext { protect(layoutBox()), *m_placedFloats, { }, logicalWidth() };
    auto constraints = floatingContext.constraints(candidateTop, candidateBottom, Layout::FloatingContext::MayBeAboveLastFloat::Yes);

    // FloatingContext positions are relative to the inline start edge.
    auto isLeftToRight = writingMode().isLogicalLeftInlineStart();
    auto logicalPosition = [&](auto& constraint) -> std::optional<LayoutUnit> {
        if (!constraint)
            return { };
        return isLeftToRight ? constraint->x().value() : logicalWidth() - constraint->x().value();
    };
    if (isLeftToRight)
        return { logicalPosition(constraints.start), logicalPosition(constraints.end) };
    return { logicalPosition(constraints.end), logicalPosition(constraints.start) };
}

LayoutUnit RenderBlockFlow::nextFloatLogicalBottomBelowForBlock(LayoutUnit logicalHeight) const
{
    if (!m_placedFloats)
        return logicalHeight;

    auto nextFloatBottom = std::optional<LayoutUnit> { };
    for (auto& floatItem : m_placedFloats->list()) {
        if (!floatItem.marginBoxSize().height())
            continue;
        auto floatBottom = floatItem.marginBoxBottom().value();
        if (floatBottom > logicalHeight && (!nextFloatBottom || floatBottom < *nextFloatBottom))
            nextFloatBottom = floatBottom;
    }
    return nextFloatBottom.value_or(0_lu);
}

LayoutUnit RenderBlockFlow::lowestFloatLogicalBottom() const
{
    return lowestFloatLogicalBottom(UsedClear::Both);
}

LayoutUnit RenderBlockFlow::lowestFloatLogicalBottom(UsedClear usedClear) const
{
    if (!m_placedFloats)
        return 0;
    // The PlacedFloats list keeps the lowest float bottom on each side, the inline start and end of the block.
    auto isLeftToRight = writingMode().isLogicalLeftInlineStart();
    auto side = Clear::Both;
    if (usedClear == UsedClear::Left)
        side = isLeftToRight ? Clear::InlineStart : Clear::InlineEnd;
    else if (usedClear == UsedClear::Right)
        side = isLeftToRight ? Clear::InlineEnd : Clear::InlineStart;
    // A float that ends above the block's top counts as ending at 0, as when the block has no float.
    auto lowestPosition = m_placedFloats->lowestPositionOnBlockAxis(side);
    return lowestPosition ? std::max(0_lu, lowestPosition->value()) : 0_lu;
}

std::optional<LayoutUnit> RenderBlockFlow::lowestInitialLetterLogicalBottom() const
{
    if (!m_placedFloats)
        return { };
    auto lowestFloatBottom = std::optional<LayoutUnit> { };
    for (auto& floatItem : m_placedFloats->list()) {
        CheckedRef floatStyle = floatItem.layoutBox().style();
        if (floatStyle->pseudoElementType() == PseudoElementType::FirstLetter && floatStyle->initialLetter().drop() > 0)
            lowestFloatBottom = std::max(lowestFloatBottom.value_or(0_lu), floatItem.marginBoxBottom().value());
    }
    return lowestFloatBottom;
}

LayoutUnit RenderBlockFlow::addOverhangingFloats(RenderBlockFlow& child)
{
    ASSERT(!layoutContext().isSkippedContentForLayout(*this));
    // Prevent floats from being added to the canvas by the root element, e.g., <html>.
    if (!child.containsFloats() || child.createsNewFormattingContext())
        return 0;

    LayoutUnit childLogicalTop = child.logicalTop();
    LayoutUnit childLogicalLeft = child.logicalLeft();
    LayoutUnit lowestFloatLogicalBottom;

    auto childIsLeftToRight = child.writingMode().isLogicalLeftInlineStart();
    for (auto& floatItem : child.m_placedFloats->list()) {
        LayoutUnit floatLogicalBottom = std::min(floatItem.marginBoxBottom().value(), LayoutUnit::max() - childLogicalTop);
        LayoutUnit logicalBottom = childLogicalTop + floatLogicalBottom;
        lowestFloatLogicalBottom = std::max(lowestFloatLogicalBottom, logicalBottom);
        CheckedRef renderer = downcast<RenderBox>(*protect(floatItem.layoutBox())->rendererForIntegration());

        if (logicalBottom > logicalHeight()) {
            // If the object is not in the list, we add it now.
            if (!containsFloat(renderer)) {
                LayoutSize offset = isHorizontalWritingMode() ? LayoutSize(-childLogicalLeft, -childLogicalTop) : LayoutSize(-childLogicalTop, -childLogicalLeft);
                placedFloats().add(copiedFloatItem(*this, child, floatItem, offset));
            }
        } else {
            // Since the float doesn't overhang, it didn't get put into our list. We need to add its overflow in to the child now.
            if (renderer->isDescendantOf(&child)) {
                // The positions in the list are relative to the child's inline start edge.
                auto borderBoxLogicalLeft = childIsLeftToRight ? floatItem.borderBoxLeft().value() : child.logicalWidth() - floatItem.borderBoxLeft().value() - child.logicalWidthForChild(renderer);
                auto borderBoxLogicalTop = floatItem.borderBoxTop().value();
                child.addOverflowFromFloatBox(renderer, isHorizontalWritingMode() ? LayoutSize(borderBoxLogicalLeft, borderBoxLogicalTop) : LayoutSize(borderBoxLogicalTop, borderBoxLogicalLeft));
            }
        }
    }
    return lowestFloatLogicalBottom;
}

bool RenderBlockFlow::hasOverhangingFloat(const RenderBox& floatBox)
{
    if (!m_placedFloats || !parent())
        return false;

    for (auto& floatItem : m_placedFloats->list()) {
        if (&floatItem.layoutBox() == &floatBox.layoutBox())
            return floatItem.marginBoxBottom().value() > logicalHeight();
    }
    return false;
}

void RenderBlockFlow::addIntrudingFloats(RenderBlockFlow* previousBlock, RenderBlockFlow* container, LayoutUnit logicalLeftOffset, LayoutUnit logicalTopOffset)
{
    ASSERT(!avoidsFloats());
    ASSERT(!layoutContext().isSkippedContentForLayout(*this));

    // If we create our own block formatting context then our contents don't interact with floats outside it, even those from our parent.
    if (createsNewFormattingContext())
        return;

    // If the parent or previous sibling doesn't have any floats to add, don't bother.
    if (!previousBlock->m_placedFloats)
        return;

    logicalLeftOffset += marginLogicalLeft();

    for (auto& floatItem : previousBlock->m_placedFloats->list()) {
        if (floatItem.marginBoxBottom().value() > logicalTopOffset) {
            CheckedRef floatBox = downcast<RenderBox>(*protect(floatItem.layoutBox())->rendererForIntegration());
            if (!containsFloat(floatBox)) {
                // Applying the child's margin makes no sense in the case where the child was passed in.
                // since this margin was added already through the modification of the |logicalLeftOffset| variable
                // above. |logicalLeftOffset| will equal the margin in this case, so it's already been taken
                // into account. Only apply this code if previousBlock is the parent, since otherwise the left margin
                // will get applied twice.
                LayoutSize offset = isHorizontalWritingMode()
                    ? LayoutSize(logicalLeftOffset - (previousBlock != container ? previousBlock->marginLeft() : 0_lu), logicalTopOffset)
                    : LayoutSize(logicalTopOffset, logicalLeftOffset - (previousBlock != container ? previousBlock->marginTop() : 0_lu));

                placedFloats().add(copiedFloatItem(*this, *previousBlock, floatItem, offset));
            }
        }
    }
}

void RenderBlockFlow::markAllDescendantsWithFloatsForLayout(RenderBox* floatToRemove, bool inLayout)
{
    if (!everHadLayout() && !containsFloats())
        return;

    MarkingBehavior markParents = inLayout ? MarkingBehavior::OnlyThis : MarkingBehavior::ContainingBlockChain;
    setChildNeedsLayout(markParents);

    if (floatToRemove) {
        if (isSkippedContentRootOrSkippedContent(*this)) {
            clearNeedsLayout(HadSkippedLayout::Yes);
            // The float list of skipped content may refer to destroyed floats, so it is not searched for this one. The float state goes
            // as a whole instead, which the next layout of the content starts over anyway (see rebuildPlacedFloatsFromIntrudingFloats()).
            clearPlacedFloats();
        } else
            removeFloatingBox(*floatToRemove);
    } else if (childrenInline() && !hasBlocksInInlineLayout())
        return;

    // Iterate over our block children and mark them as needed.
    for (auto walker = InlineWalker(*this); !walker.atEnd(); walker.advance()) {
        CheckedPtr block = dynamicDowncast<RenderBlock>(walker.current());
        if (!block)
            continue;

        if (!floatToRemove && (block->isFloatingOrOutOfFlowPositioned() || block->isInline()))
            continue;
        CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(*block);
        if (!blockFlow) {
            if (block->shrinkToAvoidFloats() && block->everHadLayout())
                block->setChildNeedsLayout(markParents);
            continue;
        }
        auto shouldCheckSubtree = isSkippedContentRootOrSkippedContent(*blockFlow)
            || (floatToRemove ? blockFlow->subtreeContainsFloat(*floatToRemove) : blockFlow->subtreeContainsFloats()) || blockFlow->shrinkToAvoidFloats();
        if (shouldCheckSubtree)
            blockFlow->markAllDescendantsWithFloatsForLayout(floatToRemove, inLayout);
    }
}

void RenderBlockFlow::markSiblingsWithFloatsForLayout(RenderBox* floatToRemove)
{
    ASSERT(!floatToRemove || floatToRemove->isFloating());

    auto markSiblingsWithIntrusiveFloatForLayoutIfApplicable = [&](RenderBox& floatBoxToRemove) {
        for (CheckedPtr nextSibling = this->nextSibling(); nextSibling; nextSibling = nextSibling->nextSibling()) {
            CheckedPtr nextSiblingBlockFlow = dynamicDowncast<RenderBlockFlow>(*nextSibling);
            if (!nextSiblingBlockFlow)
                continue;
            auto shouldCheckSubtree = isSkippedContentRootOrSkippedContent(*nextSiblingBlockFlow) || nextSiblingBlockFlow->containsFloat(floatBoxToRemove);
            if (shouldCheckSubtree)
                nextSiblingBlockFlow->markAllDescendantsWithFloatsForLayout(&floatBoxToRemove);
        }
    };

    if (floatToRemove) {
        markSiblingsWithIntrusiveFloatForLayoutIfApplicable(*floatToRemove);
        return;
    }

    if (!m_placedFloats)
        return;

    for (auto& floatItem : m_placedFloats->list())
        markSiblingsWithIntrusiveFloatForLayoutIfApplicable(protect(downcast<RenderBox>(*protect(floatItem.layoutBox())->rendererForIntegration())));
}

LayoutUnit RenderBlockFlow::computedClearDeltaForChild(RenderBox& child, LayoutUnit logicalTop)
{
    // There is no need to compute clearance if we have no floats.
    if (!containsFloats())
        return 0;
    
    // At least one float is present. We need to perform the clearance computation.
    UsedClear usedClear = child.usedStyle().clear();
    bool clearSet = usedClear != UsedClear::None;
    LayoutUnit logicalBottom;
    switch (usedClear) {
    case UsedClear::None:
        break;
    case UsedClear::Left:
        logicalBottom = lowestFloatLogicalBottom(UsedClear::Left);
        break;
    case UsedClear::Right:
        logicalBottom = lowestFloatLogicalBottom(UsedClear::Right);
        break;
    case UsedClear::Both:
        logicalBottom = lowestFloatLogicalBottom();
        break;
    }

    // We also clear floats if we are too big to sit on the same line as a float (and wish to avoid floats by default).
    LayoutUnit result = clearSet ? std::max<LayoutUnit>(0, logicalBottom - logicalTop) : 0_lu;
    if (!result && child.avoidsFloats()) {
        LayoutUnit newLogicalTop = logicalTop;
        while (true) {
            LayoutUnit availableLogicalWidthAtNewLogicalTopOffset = availableLogicalWidthForLine(newLogicalTop, logicalHeightForChild(child));
            if (availableLogicalWidthAtNewLogicalTopOffset == availableLogicalWidthForContent())
                return newLogicalTop - logicalTop;

            LayoutRect borderBox = child.borderBoxRect();
            LayoutUnit childBorderBoxLogicalWidthAtOldLogicalTopOffset = isHorizontalWritingMode() ? borderBox.width() : borderBox.height();

            // FIXME: None of this is right for perpendicular writing-mode children.
            LayoutUnit childOldLogicalWidth = child.logicalWidth();
            LayoutUnit childOldMarginLeft = child.marginLeft();
            LayoutUnit childOldMarginRight = child.marginRight();
            LayoutUnit childOldLogicalTop = child.logicalTop();

            child.setLogicalTop(newLogicalTop);
            child.updateLogicalWidth();
            borderBox = child.borderBoxRect();
            LayoutUnit childBorderBoxLogicalWidth = isHorizontalWritingMode() ? borderBox.width() : borderBox.height();

            child.setLogicalTop(childOldLogicalTop);
            child.setLogicalWidth(childOldLogicalWidth);
            child.setMarginLeft(childOldMarginLeft);
            child.setMarginRight(childOldMarginRight);

            auto fitsNextToFloat = [&] {
                // The border box of a BFC must not overlap the margin box of any float (CSS 2.1 SS 9.5).
                // The child is positioned at max(marginStart, positionToAvoidFloats). The margin only
                // consumes available space to the extent it exceeds positionToAvoidFloats.
                //
                // float: right (does not fit, border box end overlaps with float)
                //
                //   |  margin left  |   border box   |
                //   |       available        |   float    |
                //
                // float: left (does fit, notice that margin box may overlap with float)
                //
                //   |  margin left  |   border box   |
                //   |   float    ||       available       |
                //
                auto childLogicalHeight = logicalHeightForChild(child);
                // No end-side float: the child's margin can only push its border box into the container's overflow, not into a float.
                if (endOffsetForLine(newLogicalTop, childLogicalHeight) <= endOffsetForContent())
                    return childBorderBoxLogicalWidth <= availableLogicalWidthAtNewLogicalTopOffset;

                auto positionToAvoidFloats = startOffsetForLine(newLogicalTop, childLogicalHeight) - startOffsetForContent();
                auto marginOffset = std::max(marginStartForChild(child), positionToAvoidFloats) - positionToAvoidFloats;
                return marginOffset + childBorderBoxLogicalWidth <= availableLogicalWidthAtNewLogicalTopOffset;
            };
            if (fitsNextToFloat()) {
                // Even though we may not be moving, if the logical width did shrink because of the presence of new floats, then
                // we need to force a relayout as though we shifted. This happens because of the dynamic addition of overhanging floats
                // from previous siblings when negative margins exist on a child (see the addOverhangingFloats call at the end of collapseMargins).
                if (childBorderBoxLogicalWidthAtOldLogicalTopOffset != childBorderBoxLogicalWidth)
                    child.setChildNeedsLayout(MarkingBehavior::OnlyThis);
                return newLogicalTop - logicalTop;
            }

            newLogicalTop = nextFloatLogicalBottomBelowForBlock(newLogicalTop);
            ASSERT(newLogicalTop >= logicalTop);
            if (newLogicalTop < logicalTop)
                break;
        }
        ASSERT_NOT_REACHED();
    }
    return result;
}

void RenderBlockFlow::addOverflowFromInlineChildren()
{
    if (CheckedPtr lineLayout = inlineLayout())
        lineLayout->collectOverflow();
}

void RenderBlockFlow::addOverflowFromInFlowChildren(OptionSet<ComputeOverflowOptions> options)
{
    if (childrenInline()) {
        addOverflowFromInlineChildren();

        // If this block is flowed inside a flow thread, make sure its overflow is propagated to the containing fragments.
        if (m_overflow) {
            if (CheckedPtr flow = enclosingFragmentedFlow())
                flow->addFragmentsVisualOverflow(*this, m_overflow->visualOverflowRect());
        }
    } else
        RenderBlock::addOverflowFromInFlowChildren(options);
}

static float lineHeightForEmptyContent(auto& style)
{
    CheckedRef fontMetrics = style.metricsOfPrimaryFont();
    auto ascent = fontMetrics->ascent();
    auto fontHeight = fontMetrics->height();
    return ascent + (style.usedLineHeight() - fontHeight) / 2.f;
}

std::optional<LayoutUnit> RenderBlockFlow::firstLineBaseline() const
{
    if (isWritingModeRoot() && !isGridItem() && !isFlexItem())
        return { };

    if (shouldApplyLayoutContainment())
        return { };

    if (!childrenInline())
        return RenderBlock::firstLineBaseline();

    if (CheckedPtr lineLayout = this->inlineLayout())
        return lineLayout->firstLineBaseline();

    if (hasLineIfEmpty()) {
        CheckedRef firstLineStyle = this->firstLineStyle();
        return LayoutUnit { borderAndPaddingBefore() + lineHeightForEmptyContent(firstLineStyle.get()) };
    }

    return { };
}

std::optional<LayoutUnit> RenderBlockFlow::lastLineBaseline() const
{
    if (isWritingModeRoot() && !isGridItem() && !isFlexItem())
        return { };

    if (shouldApplyLayoutContainment())
        return { };

    if (!childrenInline())
        return RenderBlock::lastLineBaseline();

    if (CheckedPtr lineLayout = this->inlineLayout())
        return lineLayout->lastLineBaseline();

    if (hasLineIfEmpty()) {
        CheckedRef style = this->style();
        return LayoutUnit { borderAndPaddingBefore() + lineHeightForEmptyContent(style.get()) };
    }

    return { };
}

LayoutUnit RenderBlockFlow::adjustEnclosingTopForPrecedingBlock(LayoutUnit top) const
{
    if (selectionState() != RenderObject::HighlightState::Inside && selectionState() != RenderObject::HighlightState::End)
        return top;

    if (isSelectionRoot())
        return top;

    LayoutSize offsetToBlockBefore;

    auto blockBeforeWithinSelectionRoot = [&] -> CheckedPtr<const RenderBlockFlow> {
        CheckedPtr<const RenderElement> object = this;
        CheckedPtr<const RenderObject> sibling;
        do {
            sibling = object->previousInFlowSibling();
            while (sibling) {
                CheckedPtr siblingBlock = dynamicDowncast<RenderBlock>(*sibling);
                if (siblingBlock && !siblingBlock->isSelectionRoot())
                    break;
                sibling = sibling->previousInFlowSibling();
            }

            CheckedRef objectBlock = downcast<RenderBlock>(*object);
            offsetToBlockBefore -= LayoutSize(objectBlock->logicalLeft(), objectBlock->logicalTop());
            object = object->parent();
        } while (!sibling && is<RenderBlock>(object) && !downcast<RenderBlock>(*object).isSelectionRoot());

        if (!sibling)
            return nullptr;

        CheckedPtr beforeBlock = downcast<RenderBlock>(sibling);

        offsetToBlockBefore += LayoutSize(beforeBlock->logicalLeft(), beforeBlock->logicalTop());

        CheckedPtr child = beforeBlock->lastChild();
        while (auto* childBlock = dynamicDowncast<RenderBlock>(child)) {
            beforeBlock = childBlock;
            offsetToBlockBefore += LayoutSize(beforeBlock->logicalLeft(), beforeBlock->logicalTop());
            child = beforeBlock->lastChild();
        }
        return dynamicDowncast<RenderBlockFlow>(beforeBlock);
    };

    CheckedPtr blockBefore = blockBeforeWithinSelectionRoot();
    if (!blockBefore)
        return top;

    // Do not adjust blocks sharing the same line.
    if (!offsetToBlockBefore.height())
        return top;

    if (auto lastLineBox = InlineIterator::lastLineBoxFor(*blockBefore)) {
        auto lastLineSelectionState = LineSelection::selectionState(*lastLineBox);
        if (lastLineSelectionState != RenderObject::HighlightState::Inside && lastLineSelectionState != RenderObject::HighlightState::Start)
            return top;

        auto lastLineSelectionBottom = LineSelection::logicalBottom(*lastLineBox) + offsetToBlockBefore.height();
        top = std::max(top, LayoutUnit { lastLineSelectionBottom });
    }
    return top;
}

GapRects RenderBlockFlow::inlineSelectionGaps(const RenderBlock& rootBlock, const LayoutPoint& rootBlockPhysicalPosition, const LayoutSize& offsetFromRootBlock,
    LayoutUnit& lastLogicalTop, LayoutUnit& lastLogicalLeft, LayoutUnit& lastLogicalRight, const LogicalSelectionOffsetCaches& cache, const PaintInfo* paintInfo) const
{
    ASSERT(!isSkippedContent());

    auto updateLastLogicalValues = [&](auto logicalTop, auto logicalLeft, auto logicalRight) {
        lastLogicalTop = logicalTop;
        lastLogicalLeft = logicalLeft;
        lastLogicalRight = logicalRight;
    };

    bool containsStart = selectionState() == HighlightState::Start || selectionState() == HighlightState::Both;
    if (isSkippedContentRoot(*this)) {
        if (containsStart)
            updateLastLogicalValues(blockDirectionOffset(rootBlock, offsetFromRootBlock) + logicalHeight(), logicalLeftOffsetForContent(), logicalRightOffsetForContent());
        return { };
    }

    // A line carrying nothing but a block level box still has gaps to fill: that box's own, and the ones beside it.
    auto hasInlineContent = inlineLayout() && inlineLayout()->hasContentfulInlineOrBlockLine();
    if (!hasInlineContent) {
        // Update our lastLogicalTop to be the bottom of the block. <hr>s or empty blocks with height can trip this case.
        if (containsStart)
            updateLastLogicalValues(blockDirectionOffset(rootBlock, offsetFromRootBlock) + logicalHeight(), logicalLeftSelectionOffset(rootBlock, logicalHeight(), cache), logicalRightSelectionOffset(rootBlock, logicalHeight(), cache));
        return { };
    }

    auto hasSelectedChildren = [&](const InlineIterator::LineBoxIterator& lineBox) {
        return LineSelection::selectionState(*lineBox) != RenderObject::HighlightState::None;
    };

    auto lineSelectionGap = [&](const InlineIterator::LineBoxIterator& lineBox, LayoutUnit selTop, LayoutUnit selHeight) -> GapRects {
        auto lineState = LineSelection::selectionState(*lineBox);

        bool leftGap, rightGap;
        getSelectionGapInfo(lineState, leftGap, rightGap);

        GapRects result;

        auto firstSelectedBox = [&] -> InlineIterator::LeafBoxIterator {
            for (auto& box : lineBox->leafBoxes()) {
                if (box.selectionState() != RenderObject::HighlightState::None)
                    return box;
            }
            return { };
        }();

        auto lastSelectedBox = [&] -> InlineIterator::LeafBoxIterator {
            for (auto& box : lineBox->leafBoxes() | std::views::reverse) {
                if (box.selectionState() != RenderObject::HighlightState::None)
                    return box;
            }
            return { };
        }();

        // The selected text's own background meets these gaps at the box edges, so take them the same way TextBoxPainter does.
        auto boxLogicalRect = [](const InlineIterator::LeafBoxIterator& box) {
            return LineSelection::logicalRectForPainting(box->logicalRectIgnoringInlineDirection());
        };

        if (leftGap) {
            result.uniteLeft(logicalLeftSelectionGap(rootBlock, rootBlockPhysicalPosition, offsetFromRootBlock, protect(firstSelectedBox->renderer().parent()).get(), boxLogicalRect(firstSelectedBox).x(),
                selTop, selHeight, cache, paintInfo));
        }
        if (rightGap) {
            result.uniteRight(logicalRightSelectionGap(rootBlock, rootBlockPhysicalPosition, offsetFromRootBlock, protect(lastSelectedBox->renderer().parent()).get(), boxLogicalRect(lastSelectedBox).maxX(),
                selTop, selHeight, cache, paintInfo));
        }

        // When dealing with bidi text, a non-contiguous selection region is possible.
        // e.g. The logical text aaaAAAbbb (capitals denote RTL text and non-capitals LTR) is layed out
        // visually as 3 text runs |aaa|bbb|AAA| if we select 4 characters from the start of the text the
        // selection will look like (underline denotes selection):
        // |aaa|bbb|AAA|
        //  ___       _
        // We can see that the |bbb| run is not part of the selection while the runs around it are.
        if (firstSelectedBox && firstSelectedBox != lastSelectedBox) {
            // Now fill in any gaps on the line that occurred between two selected elements.
            auto lastLogicalLeft = boxLogicalRect(firstSelectedBox).maxX();
            bool isPreviousBoxSelected = firstSelectedBox->selectionState() != RenderObject::HighlightState::None;
            for (auto box = firstSelectedBox; box; box.traverseLineRightwardOnLine()) {
                if (box->selectionState() != RenderObject::HighlightState::None) {
                    auto selectedBoxLogicalRect = boxLogicalRect(box);
                    LayoutRect logicalRect { lastLogicalLeft, selTop, selectedBoxLogicalRect.x() - lastLogicalLeft, selHeight };
                    logicalRect.move(isHorizontalWritingMode() ? offsetFromRootBlock : LayoutSize(offsetFromRootBlock.height(), offsetFromRootBlock.width()));
                    LayoutRect gapRect = rootBlock.logicalRectToPhysicalRect(rootBlockPhysicalPosition, logicalRect);
                    if (isPreviousBoxSelected && gapRect.width() > 0 && gapRect.height() > 0) {
                        if (paintInfo && box->renderer().parent()->usedStyle().visibility() == UsedVisibility::Visible)
                            Paint::fillSelectionRect(*paintInfo, snapRectToDevicePixels(gapRect, documentState().deviceScaleFactor), protect(box->renderer().parent())->selectionBackgroundColor());
                        // VisibleSelection may be non-contiguous, see comment above.
                        result.uniteCenter(gapRect);
                    }
                    lastLogicalLeft = selectedBoxLogicalRect.maxX();
                }
                if (box == lastSelectedBox)
                    break;
                isPreviousBoxSelected = box->selectionState() != RenderObject::HighlightState::None;
            }
        }

        return result;
    };

    auto childCache = LogicalSelectionOffsetCaches { *this, cache };

    InlineIterator::LineBoxIterator lastSelectedLineBox;
    auto lineBox = InlineIterator::firstLineBoxFor(*this);
    for (; lineBox && !hasSelectedChildren(lineBox); lineBox.traverseNext()) { }

    GapRects result;

    // Now paint the gaps for the lines.
    for (; lineBox && hasSelectedChildren(lineBox); lineBox.traverseNext()) {
        auto lineSelectionRect = LineSelection::logicalRectForPainting({ FloatPoint { lineBox->contentLogicalLeft(), LineSelection::logicalTopAdjustedForPrecedingBlock(*lineBox) },
            FloatPoint { lineBox->contentLogicalRight(), LineSelection::logicalBottom(*lineBox) } });
        auto selectionTop = lineSelectionRect.y();
        auto selectionHeight = lineSelectionRect.height();

        auto lineState = LineSelection::selectionState(*lineBox);

        CheckedPtr blockContainerWithOwnGaps = [&] -> CheckedPtr<RenderBlock> {
            // A block level box on a line that lays out content of its own fills its own gaps, so ask it for them
            // instead of filling gaps around it, the way blockSelectionGaps chooses between the two per block child.
            auto blockLevelBox = lineBox->blockLevelBox();
            if (!blockLevelBox || blockLevelBox->selectionState() == RenderObject::HighlightState::None)
                return { };
            CheckedPtr blockContainer = dynamicDowncast<RenderBlock>(const_cast<RenderObject&>(blockLevelBox->renderer()));
            if (!blockContainer || blockContainer->shouldPaintSelectionGaps() || blockContainer->canBeSelectionLeaf())
                return { };
            return blockContainer;
        }();

        // Fill the gap above this line the way the block path fills the gap above a block level child, from the
        // bottom of the content before it. The first selected line has no content of ours above it, so it keeps
        // deferring to whoever laid out what precedes us.
        auto fillGapAboveLine = [&] {
            if (blockContainerWithOwnGaps)
                return false;
            if (lastSelectedLineBox)
                return lineState == RenderObject::HighlightState::End || lineState == RenderObject::HighlightState::Inside;
            return !containsStart && selectionState() != HighlightState::Start && selectionState() != HighlightState::Both;
        };
        if (fillGapAboveLine())
            result.uniteCenter(blockSelectionGap(rootBlock, rootBlockPhysicalPosition, offsetFromRootBlock, lastLogicalTop, lastLogicalLeft, lastLogicalRight, selectionTop, cache, paintInfo));

        auto logicalRect = lineSelectionRect;
        logicalRect.move(isHorizontalWritingMode() ? offsetFromRootBlock : offsetFromRootBlock.transposedSize());
        LayoutRect physicalRect = rootBlock.logicalRectToPhysicalRect(rootBlockPhysicalPosition, logicalRect);
        if (blockContainerWithOwnGaps) {
            result.unite(blockContainerWithOwnGaps->selectionGaps(rootBlock, rootBlockPhysicalPosition,
                LayoutSize(offsetFromRootBlock.width() + blockContainerWithOwnGaps->x(), offsetFromRootBlock.height() + blockContainerWithOwnGaps->y()),
                lastLogicalTop, lastLogicalLeft, lastLogicalRight, childCache, paintInfo));
        } else if (!paintInfo || (isHorizontalWritingMode() && physicalRect.y() < paintInfo->rect.maxY() && physicalRect.maxY() > paintInfo->rect.y())
            || (!isHorizontalWritingMode() && physicalRect.x() < paintInfo->rect.maxX() && physicalRect.maxX() > paintInfo->rect.x()))
            result.unite(lineSelectionGap(lineBox, selectionTop, selectionHeight));

        // Fill the bottom of this line forward so the next line's gap starts from it. The block path does the same
        // per block level child; updating only after the loop leaves every line but the first with a stale value.
        auto lineSelectionBottom = LayoutUnit { LineSelection::logicalBottom(*lineBox) };
        updateLastLogicalValues(blockDirectionOffset(rootBlock, offsetFromRootBlock) + lineSelectionBottom,
            logicalLeftSelectionOffset(rootBlock, lineSelectionBottom, cache), logicalRightSelectionOffset(rootBlock, lineSelectionBottom, cache));

        lastSelectedLineBox = lineBox;
    }

    if (containsStart && !lastSelectedLineBox) {
        // VisibleSelection must start just after our last line.
        lastSelectedLineBox = InlineIterator::lastLineBoxFor(*this);
    }

    if (lastSelectedLineBox && selectionState() != HighlightState::End && selectionState() != HighlightState::Both) {
        // Update our lastY to be the bottom of the last selected line.
        auto lastLineSelectionBottom = LayoutUnit { LineSelection::logicalBottom(*lastSelectedLineBox) };
        updateLastLogicalValues(blockDirectionOffset(rootBlock, offsetFromRootBlock) + lastLineSelectionBottom, logicalLeftSelectionOffset(rootBlock, lastLineSelectionBottom, cache), logicalRightSelectionOffset(rootBlock, lastLineSelectionBottom, cache));
    }
    return result;
}

bool RenderBlockFlow::needsLayoutAfterFragmentRangeChange() const
{
    // A block without floats or that expands to enclose them won't need a relayout
    // after a fragment range change. There is no overflow content needing relayout
    // in the fragment chain because the fragment range can only shrink after the estimation.
    if (!containsFloats() || createsNewFormattingContext())
        return false;

    return true;
}

void RenderBlockFlow::setMultiColumnFlow(RenderMultiColumnFlow& fragmentedFlow)
{
    ASSERT(!hasRareBlockFlowData() || !rareBlockFlowData()->m_multiColumnFlow);
    ensureRareBlockFlowData().m_multiColumnFlow = fragmentedFlow;
}

void RenderBlockFlow::clearMultiColumnFlow()
{
    ASSERT(hasRareBlockFlowData());
    ASSERT(rareBlockFlowData()->m_multiColumnFlow);
    rareBlockFlowData()->m_multiColumnFlow = { };
}

int RenderBlockFlow::lineCount() const
{
    if (!childrenInline()) {
        ASSERT_NOT_REACHED();
        return 0;
    }
    if (inlineLayout())
        return inlineLayout()->lineCount();

    return 0;
}

bool RenderBlockFlow::containsNonZeroBidiLevel() const
{
    for (auto& lineBox : InlineIterator::lineBoxesFor(*this)) {
        for (auto& box : lineBox.leafBoxes()) {
            if (box.bidiLevel())
                return true;
        }
    }
    return false;
}

static Position positionForRun(const RenderBlockFlow& flow, InlineIterator::BoxIterator box, bool start)
{
    if (!box)
        return Position();

    if (!box->renderer().nonPseudoNode())
        return makeDeprecatedLegacyPosition(flow.nonPseudoElement(), start ? flow.caretMinOffset() : flow.caretMaxOffset());

    if (!box->isText()) {
        CheckedRef renderer = box->renderer();
        return makeDeprecatedLegacyPosition(renderer->nonPseudoNode(), start ? renderer->caretMinOffset() : renderer->caretMaxOffset());
    }

    auto textBox = InlineIterator::TextBoxIterator { box };
    return makeDeprecatedLegacyPosition(textBox->renderer().nonPseudoNode(), start ? textBox->start() : textBox->end());
}

RenderText* RenderBlockFlow::findClosestTextAtAbsolutePoint(const FloatPoint& point)
{
    // A light, non-recursive version of RenderBlock::positionForCoordinates that looks at
    // whether a point lies within the gaps between its root line boxes, to be called against
    // a node returned from elementAtPoint. We make the assumption that either the node or one
    // of its immediate children contains the root line boxes in question.
    // See <rdar://problem/6824650> for context.
    
    RenderBlock* block = this;
    
    FloatPoint localPoint = block->absoluteToLocal(point);
    
    if (!block->childrenInline()) {
        // Look among our immediate children for an alternate box that contains the point.
        for (RenderBox* child = block->firstChildBox(); child; child = child->nextSiblingBox()) {
            if (!child->borderBoxHeight() || child->usedStyle().visibility() != UsedVisibility::Visible || child->isFloatingOrOutOfFlowPositioned())
                continue;
            float top = child->y();
            
            RenderBox* nextChild = child->nextSiblingBox();
            while (nextChild && nextChild->isFloatingOrOutOfFlowPositioned())
                nextChild = nextChild->nextSiblingBox();
            if (!nextChild) {
                if (localPoint.y() >= top) {
                    block = downcast<RenderBlock>(child);
                    break;
                }
                continue;
            }
            
            float bottom = nextChild->y();
            
            if (localPoint.y() >= top && localPoint.y() < bottom) {
                if (auto* childAsBlock = dynamicDowncast<RenderBlock>(*child)) {
                    block = childAsBlock;
                    break;
                }
            }
        }
        
        if (!block->childrenInline())
            return nullptr;
        
        localPoint = block->absoluteToLocal(point);
    }
    
    CheckedRef blockFlow = downcast<RenderBlockFlow>(*block);
    
    // Only check the gaps between the root line boxes. We deliberately ignore overflow because
    // experience has shown that hit tests on an exploded text node can fail when within the
    // overflow fragment.
    auto previousRootInlineBoxBottom = std::optional<float> { };
    for (auto& box : InlineIterator::rootInlineBoxesFor(blockFlow)) {
        if (previousRootInlineBoxBottom) {
            if (localPoint.y() < *previousRootInlineBoxBottom)
                return nullptr;

            if (localPoint.y() > *previousRootInlineBoxBottom && localPoint.y() < box.logicalTop()) {
                if (auto closestBox = closestBoxForHorizontalPosition(box.lineBox(), localPoint.x())) {
                    if (auto* textRenderer = dynamicDowncast<RenderText>(closestBox->renderer())) {
                        return const_cast<RenderText*>(textRenderer);
                    }
                }
            }
        }
        previousRootInlineBoxBottom = box.logicalBottom();
    }
    return nullptr;
}

PositionWithAffinity RenderBlockFlow::positionForPointWithInlineChildren(const LayoutPoint& pointInLogicalContents, HitTestSource source)
{
    ASSERT(childrenInline());

    auto firstLineBox = InlineIterator::firstLineBoxFor(*this);

    if (!firstLineBox)
        return createPositionWithAffinity(0, Affinity::Downstream);

    bool linesAreFlipped = writingMode().isLineInverted();
    // Hit testing includes a box's physical top and left edges, which are its block-end edges in vertical-rl and horizontal-bt.
    bool boxesIncludeBlockEndEdge = writingMode().isBlockFlipped();

    // look for the closest line box in the root box which is at the passed-in y coordinate
    InlineIterator::LeafBoxIterator closestBox;
    InlineIterator::LineBoxIterator firstLineBoxWithChildren;
    InlineIterator::LineBoxIterator lastLineBoxWithChildren;
    for (auto lineBox = firstLineBox; lineBox; lineBox.traverseNext()) {
        if (!lineBox->lineLeftmostLeafBox())
            continue;
        if (!firstLineBoxWithChildren)
            firstLineBoxWithChildren = lineBox;

        if (!linesAreFlipped && lineBox->isFirstAfterPageBreak()
            && (pointInLogicalContents.y() < lineBox->logicalTop() || (boxesIncludeBlockEndEdge && pointInLogicalContents.y() == lineBox->logicalTop())))
            break;

        lastLineBoxWithChildren = lineBox;

        // check if this root line box is located at this y coordinate
        auto lineBottom = lineBox->contentLogicalBottomAdjustedForFollowingLineBox();
        if (pointInLogicalContents.y() < lineBottom || (boxesIncludeBlockEndEdge && pointInLogicalContents.y() == lineBottom)) {
            if (linesAreFlipped) {
                auto nextLineBoxWithChildren = lineBox->next();
                while (nextLineBoxWithChildren && !nextLineBoxWithChildren->lineLeftmostLeafBox())
                    nextLineBoxWithChildren.traverseNext();

                if (nextLineBoxWithChildren && nextLineBoxWithChildren->isFirstAfterPageBreak()
                    && (pointInLogicalContents.y() > nextLineBoxWithChildren->logicalTop() || (!boxesIncludeBlockEndEdge && pointInLogicalContents.y() == nextLineBoxWithChildren->logicalTop())))
                    continue;
            }
            closestBox = closestBoxForHorizontalPosition(*lineBox, pointInLogicalContents.x());
            if (closestBox)
                break;
        }
    }

    bool moveCaretToBoundary = protect(frame())->editor().behavior().shouldMoveCaretToHorizontalBoundaryWhenPastTopOrBottom();

    if (!moveCaretToBoundary && !closestBox && lastLineBoxWithChildren) {
        // y coordinate is below last root line box, pretend we hit it
        closestBox = closestBoxForHorizontalPosition(*lastLineBoxWithChildren, pointInLogicalContents.x());
    }

    if (closestBox) {
        if (moveCaretToBoundary) {
            auto firstLineWithChildrenTop = LayoutUnit { std::min(previousLineBoxContentBottomOrBorderAndPadding(*firstLineBoxWithChildren), firstLineBoxWithChildren->contentLogicalTop()) };
            if (pointInLogicalContents.y() < firstLineWithChildrenTop
                || (boxesIncludeBlockEndEdge && pointInLogicalContents.y() == firstLineWithChildrenTop)) {
                auto box = firstLineBoxWithChildren->lineLeftmostLeafBox();
                if (box->isLineBreak()) {
                    if (auto next = box->nextLineRightwardOnLineIgnoringLineBreak())
                        box = next;
                }
                // y coordinate is above first root line box, so return the start of the first
                return positionForRun(*this, box, true);
            }
        }

        // pass the box a top position that is inside it
        auto point = LayoutPoint { pointInLogicalContents.x(), contentStartInBlockDirection(closestBox->lineBox()) };
        if (!isHorizontalWritingMode())
            point = point.transposedPoint();
        if (closestBox->renderer().isBlockLevelReplacedOrAtomicInline()) {
            return positionForPointRespectingEditingBoundaries(*this, protect(const_cast<RenderBox&>(downcast<RenderBox>(closestBox->renderer()))), point, source);
        }
        return protect(const_cast<RenderObject&>(closestBox->renderer()))->positionForPoint(point, source, nullptr);
    }

    if (lastLineBoxWithChildren) {
        // We hit this case for Mac behavior when the Y coordinate is below the last box.
        if (auto blockBox = lastLineBoxWithChildren->blockLevelBox()) {
            CheckedRef childBlockRenderer = const_cast<RenderBox&>(downcast<RenderBox>(blockBox->renderer()));
            return positionForPointRespectingEditingBoundaries(*this, childBlockRenderer, pointInLogicalContents, source);
        }
        ASSERT(moveCaretToBoundary);
        InlineIterator::LineLogicalOrderCache orderCache;
        if (auto logicallyLastBox = InlineIterator::lastLeafOnLineInLogicalOrderWithNode(lastLineBoxWithChildren, orderCache))
            return positionForRun(*this, logicallyLastBox, false);
    }

    // Can't reach this. We have a root line box, but it has no kids.
    // FIXME: This should ASSERT_NOT_REACHED(), but clicking on placeholder text
    // seems to hit this code path.
    return createPositionWithAffinity(0, Affinity::Downstream);
}

Position RenderBlockFlow::positionForPoint(const LayoutPoint& point, HitTestSource source)
{
    return positionForPoint(point, source, nullptr).position();
}

PositionWithAffinity RenderBlockFlow::positionForPoint(const LayoutPoint& point, HitTestSource source, const RenderFragmentContainer*)
{
    return RenderBlock::positionForPoint(point, source, nullptr);
}

bool RenderBlockFlow::relayoutForPagination()
{
    if (!multiColumnFlow() || !multiColumnFlow()->shouldRelayoutForPagination())
        return false;
    
    multiColumnFlow()->setNeedsHeightsRecalculation(false);
    multiColumnFlow()->setInBalancingPass(true); // Prevent re-entering this method (and recursion into layout).

    bool needsRelayout;
    bool neededRelayout = false;
    bool firstPass = true;
    // Laying out again for the discarded content may change what precedes the overflow columns, so it's done once.
    bool didUpdateDiscardedContent = false;
    do {
        // Column heights may change here because of balancing. We may have to do multiple layout
        // passes, depending on how the contents is fitted to the changed column heights. In most
        // cases, laying out again twice or even just once will suffice. Sometimes we need more
        // passes than that, though, but the number of retries should not exceed the number of
        // columns, unless we have a bug.
        needsRelayout = false;
        for (CheckedPtr multicolSet = multiColumnFlow()->firstMultiColumnSet(); multicolSet; multicolSet = multicolSet->nextSiblingMultiColumnSet()) {
            if (multicolSet->recalculateColumnHeight(firstPass))
                needsRelayout = true;
            if (needsRelayout) {
                // Once a column set gets a new column height, that column set and all successive column
                // sets need to be laid out over again, since their logical top will be affected by
                // this, and therefore their column heights may change as well, at least if the multicol
                // height is constrained.
                multicolSet->setChildNeedsLayout(MarkingBehavior::OnlyThis);
            }
        }
        // The final column heights decide which overflow columns are discarded, with the content in and after them.
        if (!needsRelayout && !didUpdateDiscardedContent) {
            didUpdateDiscardedContent = true;
            needsRelayout = protect(multiColumnFlow())->updateDiscardedContent();
        }
        if (needsRelayout) {
            // Layout again. Column balancing resulted in a new height.
            neededRelayout = true;
            protect(multiColumnFlow())->setChildNeedsLayout(MarkingBehavior::OnlyThis);
            setChildNeedsLayout(MarkingBehavior::OnlyThis);
            layoutBlock(RelayoutChildren::No);
        }
        firstPass = false;
    } while (needsRelayout);
    
    multiColumnFlow()->setInBalancingPass(false);
    
    return neededRelayout;
}

bool RenderBlockFlow::hasContentfulInlineOrBlockLine() const
{
    return inlineLayout() && inlineLayout()->hasContentfulInlineOrBlockLine();
}

bool RenderBlockFlow::hasContentfulInlineLine() const
{
    return inlineLayout() && inlineLayout()->hasContentfulInlineLine();
}

bool RenderBlockFlow::hasBlocksInInlineLayout() const
{
    auto* inlineLayout = this->inlineLayout();
    return inlineLayout && inlineLayout->hasBlocks();
}

void RenderBlockFlow::destroyLineLayout()
{
    setLineLayoutPath(UndeterminedPath);
    m_lineLayout = nullptr;
}

void RenderBlockFlow::invalidateLineLayout(InvalidationReason invalidationReason)
{
    if (lineLayoutPath() == UndeterminedPath)
        return;

    auto issueNeedsLayoutIfApplicable = [&] {
        if (selfNeedsLayout() || normalChildNeedsLayout())
            return;
        // FIXME: We should just kick off a subtree layout here (if needed at all) see webkit.org/b/172947.
        setNeedsLayout();
    };

    if (inlineLayout() && !m_previousInlineLayoutContentTopAndBottomIncludingInkOverflow)
        m_previousInlineLayoutContentTopAndBottomIncludingInkOverflow = inlineContentTopAndBottomIncludingInkOverflow();

    switch (invalidationReason) {
    case InvalidationReason::InternalMove:
        if (CheckedPtr cache = document().existingAXObjectCache())
            cache->deferRecomputeIsIgnored(protect(element()).get());
        break;
    case InvalidationReason::ContentChange: {
        // Since we eagerly remove the display content here, repaints issued between this invalidation (triggered by style change/content mutation) and the subsequent layout would produce empty rects.
        repaint();
        for (auto walker = InlineWalker(*this); !walker.atEnd(); walker.advance()) {
            auto& renderer = *walker.current();
            if (!renderer.everHadLayout())
                continue;
            if (!renderer.isInFlow() && protect(inlineLayout())->contains(downcast<RenderElement>(renderer)))
                renderer.repaint();
            renderer.invalidateContentLogicalWidths();
        }
        issueNeedsLayoutIfApplicable();
        break;
    }
    case InvalidationReason::InsertionOrRemoval:
        // Since we eagerly remove the display content below, issue a repaint now to cover the previously painted inline content area.
        // FIXME: Alternatively we should be able to "detach" the display content but keep it around for subsequent repaints.
        repaint();
        setLineLayoutPath(UndeterminedPath);
        issueNeedsLayoutIfApplicable();
        break;
    default:
        break;
    }

    m_lineLayout = nullptr;
}

bool RenderBlockFlow::layoutSimpleBlockContentInInline(MarginInfo& marginInfo)
{
    if (!inlineLayout() || !inlineLayout()->hasContent())
        return false;

    if (is<RenderTableCell>(*this)) {
        // Intrinsic padding changes requires full layout to get the cell repositioned.
        return false;
    }

    if (containsFloats())
        return false;

    auto layoutBlockLevelBoxes = [&]() -> bool {
        for (auto walker = InlineWalker(*this); !walker.atEnd(); walker.advance()) {
            ASSERT(!walker.current()->selfNeedsLayout());

            CheckedRef renderer = *walker.current();
            CheckedPtr blockRenderer = dynamicDowncast<RenderBox>(renderer.get());
            if (!blockRenderer || !blockRenderer->isBlockLevelBox()) {
                // The line this content sits on consumes the margin after of the preceding block level box as the
                // spacing before the line, so nothing is left to collapse with the container's margin after.
                auto isContentfulInline = [&] {
                    if (CheckedPtr text = dynamicDowncast<RenderText>(renderer.get()))
                        return text->hasRenderedText();
                    return !renderer->isInlineBox() && !renderer->isFloatingOrOutOfFlowPositioned();
                };
                if (isContentfulInline()) {
                    marginInfo.setMargin({ }, { });
                    marginInfo.setAtBeforeSideOfBlock(false);
                }
                continue;
            }

            auto logicalHeight = blockRenderer->logicalHeight();
            auto isEligibleForBlockOnlyLayout = [&] {
                // Do not interfere with margin collapsing.
                if (!blockRenderer->isInFlow() || !logicalHeight)
                    return false;
                // FIXME: This should be some narrower test.
                if (blockRenderer->isRenderTable())
                    return false;
                if (CheckedPtr renderBlock = dynamicDowncast<RenderBlock>(*blockRenderer))
                    return !renderBlock->containsFloats();
                return true;
            };
            if (!isEligibleForBlockOnlyLayout())
                return false;

            auto displayBox = InlineIterator::boxFor(*blockRenderer);
            if (!displayBox) {
                ASSERT_NOT_REACHED();
                return false;
            }

            auto borderBoxLogicalTop = logicalTopForChild(*blockRenderer);
            auto marginBoxLogicalTop = borderBoxLogicalTop;

            if (!marginInfo.canCollapseWithMarginBefore()) {
                // Although this box is not expected to change position or size (since no self-layout is set),
                // we treat layout as starting at the box's top margin to avoid confusion when the container performs layout on it.
                // This logic is copied from estimateLogicalTopPosition.
                auto marginValues = marginValuesForChild(*blockRenderer);
                marginBoxLogicalTop -= std::max(marginInfo.positiveMargin(), marginValues.positiveMarginBefore()) - std::max(marginInfo.negativeMargin(), marginValues.negativeMarginBefore());
            }

            marginInfo = layoutBlockChildFromInlineLayout(*blockRenderer, marginBoxLogicalTop, marginInfo).marginInfo;
            auto shouldFallbackToNormalInlineLayout = [&] {
                if (logicalHeight != blockRenderer->logicalHeight())
                    return true;
                if (CheckedPtr renderBlock = dynamicDowncast<RenderBlock>(*blockRenderer))
                    return renderBlock->containsFloats();
                return false;
            };
            if (shouldFallbackToNormalInlineLayout())
                return false;
            setLogicalTopForChild(*blockRenderer, borderBoxLogicalTop);
        }
        return true;
    };

    if (!layoutBlockLevelBoxes()) {
        rebuildPlacedFloatsFromIntrudingFloats();
        return false;
    }

    protect(inlineLayout())->updateOverflow();
    return true;
}

NODELETE static bool hasSimpleStaticPositionForInlineLevelOutOfFlowChildrenByStyle(const Style::ComputedStyle& rootStyle)
{
    if (rootStyle.textAlign() != Style::TextAlign::Start)
        return false;
    if (!rootStyle.textIndent().amount.isKnownZero())
        return false;
    return true;
}

NODELETE static void setFullRepaintOnParentInlineBoxLayerIfNeeded(const RenderText& renderer)
{
    // Repaints (on self) are normally issued either during layout using LayoutRepainter inside ::layout() functions (#1)
    // or after layout, while recursing the layer tree (#2).
    // Additionally, repaint at the block level (#3) takes care of regular in-flow content.
    // However in case of text content, we don't have (#1), (#2) is primarily a geometry diff type of repaint meaning
    // no repaint happens unless content size changes (or full repaint bit is set on the layer)
    // and (#3) only works when the block container and the text content share the same layer.
    // Here we mark the parent inline box's layer dirty to trigger repaint at (#2).
    if (!renderer.needsLayout())
        return;
    auto* parent = renderer.parent();
    if (!parent) {
        ASSERT_NOT_REACHED();
        return;
    }
    if (!parent->isInline() || !parent->hasLayer())
        return;
    downcast<RenderLayerModelObject>(*parent).layer()->setRepaintStatus(RepaintStatus::NeedsFullRepaint);
}

std::pair<float, float> RenderBlockFlow::inlineContentTopAndBottomIncludingInkOverflow() const
{
    if (m_previousInlineLayoutContentTopAndBottomIncludingInkOverflow)
        return *m_previousInlineLayoutContentTopAndBottomIncludingInkOverflow;

    if (!inlineLayout())
        return { };

    auto firstLineBox = InlineIterator::firstLineBoxFor(*this);
    auto lastLineBox = InlineIterator::lastLineBoxFor(*this);
    if (!firstLineBox)
        return { };

    auto logicalTop = std::min(firstLineBox->logicalTop(), firstLineBox->contentLogicalTop());
    auto logicalBottom = std::max(lastLineBox->logicalBottom(), lastLineBox->contentLogicalBottom());

    if (!inlineLayout()->hasInkOverflow())
        return { logicalTop, logicalBottom };

    for (auto lineBox = firstLineBox; lineBox; lineBox.traverseNext()) {
        logicalTop = std::min(logicalTop, lineBox->inkOverflowLogicalTop());
        logicalBottom = std::max(logicalBottom, lineBox->inkOverflowLogicalBottom());
    }
    return { logicalTop, logicalBottom };
}

RenderBlockFlow::InlineContentStatus RenderBlockFlow::markInlineContentDirtyForLayout(RelayoutChildren relayoutChildren)
{
    auto contentNeedsNormalChildLayoutOnly = std::optional<bool> { };
    auto hasInFlowBlockLevelElement = false;
    auto hasDirtyInFlowBlockLevelElement = false;
    auto hasSimpleOutOfFlowContentOnly = !hasLineIfEmpty();
    auto hasSimpleStaticPositionForInlineLevelOutOfFlowContentByStyle = hasSimpleStaticPositionForInlineLevelOutOfFlowChildrenByStyle(style());

    for (auto walker = InlineWalker(*this); !walker.atEnd(); walker.advance()) {
        auto& renderer = *walker.current();
        auto* box = dynamicDowncast<RenderBox>(renderer);
        auto isInFlowBlockLevelElement = box && box->isBlockLevelBox() && box->isInFlow();
        hasInFlowBlockLevelElement |= isInFlowBlockLevelElement;
        hasDirtyInFlowBlockLevelElement |= (isInFlowBlockLevelElement && box->needsLayout());
        auto childNeedsLayout = !renderer.isExcludedFromNormalLayout() && (relayoutChildren == RelayoutChildren::Yes || (box && box->hasRelativeDimensions() && !box->isBlockLevelBox()));
        auto childNeedsIntrinsicWidthComputation = !renderer.isExcludedFromNormalLayout() && relayoutChildren == RelayoutChildren::Yes && box && box->shouldInvalidateContentWidths();

        if (childNeedsLayout)
            renderer.setNeedsLayout(MarkingBehavior::OnlyThis);
        if (childNeedsIntrinsicWidthComputation)
            renderer.invalidateContentLogicalWidths(MarkingBehavior::OnlyThis);
        // Inline layout decides again what line-clamp hides after the clamp point (see InlineFormattingContext::resetBoxGeometriesForDiscardedContent).
        if (CheckedPtr element = dynamicDowncast<RenderElement>(renderer); element && element->isForceHiddenByLineClamp())
            LineClampUpdater::setIsForcedHidden(*element, false);

        if (renderer.isOutOfFlowPositioned()) {
            protect(renderer.containingBlock())->addOutOfFlowBox(*box);
            // FIXME: This is only needed because of the synchronous layout call in setStaticPositionsForSimpleOutOfFlowContent
            // which itself appears to be a workaround for a bad subtree layout shown by
            // fast/block/positioning/static_out_of_flow_inside_layout_boundary.html
            CheckedRef style = downcast<RenderElement>(renderer).style();
            auto hasParentRelativeHeightOrTop = [&] {
                if (style->logicalHeight().isPercentOrCalculated() || style->logicalTop().isPercentOrCalculated())
                    return true;
                return !style->logicalBottom().isAuto();
            }();
            if (hasParentRelativeHeightOrTop)
                hasSimpleOutOfFlowContentOnly = false;

            if (hasSimpleOutOfFlowContentOnly && style->originalDisplay().isInlineType())
                hasSimpleOutOfFlowContentOnly = hasSimpleStaticPositionForInlineLevelOutOfFlowContentByStyle;
        } else
            hasSimpleOutOfFlowContentOnly = false;

        if (!renderer.needsLayout() && !renderer.hasInvalidContentLogicalWidths())
            continue;

        if (auto* renderText = dynamicDowncast<RenderText>(renderer))
            setFullRepaintOnParentInlineBoxLayerIfNeeded(*renderText);

        if (CheckedPtr inlineLevelBox = dynamicDowncast<RenderBox>(renderer)) {
            // FIXME: Move this to where the actual content change happens and call it on the parent IFC.
            auto shouldTriggerFullLayout = inlineLevelBox->isInline() && (inlineLevelBox->needsSimplifiedNormalFlowLayout() || inlineLevelBox->normalChildNeedsLayout() || inlineLevelBox->outOfFlowChildNeedsLayout()) && inlineLayout();
            if (shouldTriggerFullLayout) {
                protect(inlineLayout())->boxContentWillChange(*inlineLevelBox);
                contentNeedsNormalChildLayoutOnly = false;
            }
        }

        // Non inline box inline level elements (e.g. <img>) report self-needs-layout on style change, and RenderText also reports self-needs-layout on content change.
        // Inline boxes report normal-child-needs-layout when their children need (any) layout.
        if (renderer.needsLayout())
            contentNeedsNormalChildLayoutOnly = contentNeedsNormalChildLayoutOnly.value_or(true) && renderer.needsNormalChildOrSimplifiedLayoutOnly();

        if (isAnyOf<RenderLineBreak, RenderText>(renderer) || renderer.isInlineBox())
            renderer.clearNeedsLayout();

#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
        if (CheckedPtr cache = document().existingAXObjectCache())
            cache->onTextRunsChanged(renderer);
#endif
    }
    return { hasSimpleOutOfFlowContentOnly, hasDirtyInFlowBlockLevelElement, hasInFlowBlockLevelElement ? contentNeedsNormalChildLayoutOnly : std::nullopt };
}

std::optional<LayoutUnit> RenderBlockFlow::updateLineClampStateAndLogicalHeightAfterLayout()
{
    auto& layoutState = *view().frameView().layoutContext().layoutState();
    auto legacyLineClamp = layoutState.legacyLineClamp();
    if (!legacyLineClamp || isFloatingOrOutOfFlowPositioned())
        return { };

    CheckedRef inlineLayout = *this->inlineLayout();

    legacyLineClamp->currentLineCount += inlineLayout->lineCount();
    if (legacyLineClamp->clampedRenderer) {
        // We've already clamped this flex container at a previous flex item.
        layoutState.setLegacyLineClamp(*legacyLineClamp);
        return { };
    }

    auto clampedContentHeight = [&]() -> std::optional<LayoutUnit> {
        if (auto clampedHeight = inlineLayout->clampedContentLogicalHeight())
            return clampedHeight;
        if (legacyLineClamp->currentLineCount == legacyLineClamp->maximumLineCount) {
            // Even if we did not truncate the content, this might be our clamping position.
            return LayoutUnit { inlineLayout->contentLogicalHeight() };
        }
        return { };
    };
    if (auto logicalHeight = clampedContentHeight()) {
        legacyLineClamp->clampedContentLogicalHeight = logicalHeight;
        legacyLineClamp->clampedRenderer = this;
        layoutState.setLegacyLineClamp(*legacyLineClamp);
        return logicalHeight;
    }
    layoutState.setLegacyLineClamp(*legacyLineClamp);
    return { };
}

void RenderBlockFlow::updateRepaintTopAndBottomAfterLayout(RelayoutChildren relayoutChildren, std::optional<LayoutRect> partialRepaintRect, std::pair<float, float> oldContentTopAndBottomIncludingInkOverflow, LayoutUnit& repaintLogicalTop, LayoutUnit& repaintLogicalBottom)
{
    auto isFullLayout = selfNeedsLayout() || relayoutChildren == RelayoutChildren::Yes;
    if (isFullLayout) {
        if (!selfNeedsLayout()) {
            // In order to really trigger full repaint, the block container has to have the self layout flag set.
            // Without having it set, repaint after layout logic (see RenderElement::repaintAfterLayoutIfNeeded) only issues repaint on the diff of
            // before/after repaint bounds. It results in incorrect repaint when the inline content changes (new text) and expands the same time.
            // (it only affects shrink-to-fit type of containers).
            // FIXME: We have the exact damaged rect here, should be able to issue repaint on both inline and block directions.
            setNeedsLayout(MarkingBehavior::OnlyThis);
        }
        // Let's trigger full repaint instead for now (matching legacy line layout).
        // FIXME: We should revisit this behavior and run repaints strictly on visual overflow.
        repaintLogicalTop = { };
        repaintLogicalBottom = { };
        return;
    }

    if (partialRepaintRect) {
        repaintLogicalTop = partialRepaintRect->y();
        repaintLogicalBottom = partialRepaintRect->maxY();
        return;
    }

    auto contentTopAndBottomIncludingInkOverflow = inlineContentTopAndBottomIncludingInkOverflow();
    auto damageTopIncludingInkOverflow = std::min(oldContentTopAndBottomIncludingInkOverflow.first, contentTopAndBottomIncludingInkOverflow.first);
    auto damageBottomIncludingInkOverflow = std::max(oldContentTopAndBottomIncludingInkOverflow.second, contentTopAndBottomIncludingInkOverflow.second);

    repaintLogicalTop = std::min(LayoutUnit::fromFloatFloor(damageTopIncludingInkOverflow), borderAndPaddingBefore());
    repaintLogicalBottom = std::max(LayoutUnit::fromFloatCeil(damageBottomIncludingInkOverflow), logicalHeight());
}

void RenderBlockFlow::layoutInlineContent(RelayoutChildren relayoutChildren, LayoutUnit previousHeight, LayoutUnit& repaintLogicalTop, LayoutUnit& repaintLogicalBottom)
{
    auto inlineContentStatus = markInlineContentDirtyForLayout(relayoutChildren);
    if (inlineContentStatus.hasSimpleOutOfFlowContentOnly) {
        // Shortcut the layout.
        m_lineLayout = nullptr;

        setStaticPositionsForSimpleOutOfFlowContent();
        setLogicalHeight(borderAndPaddingLogicalHeight() + scrollbarLogicalHeight());
        return;
    }

    auto oldContentTopAndBottomIncludingInkOverflow = inlineContentTopAndBottomIncludingInkOverflow();
    m_previousInlineLayoutContentTopAndBottomIncludingInkOverflow = { };

    auto mayRunSimpleBlockContentInInlineLayout = [&] {
        if (!inlineContentStatus.onlyBlockContentNeedsLayout || !*inlineContentStatus.onlyBlockContentNeedsLayout)
            return false;
        // layoutSimpleBlockContentInInline() keeps the previous used height, which layoutBlock() would take for the content height under min-height, max-height or align-content.
        auto& logicalMinHeight = style().logicalMinHeight();
        return style().logicalMaxHeight().isNone() && (logicalMinHeight.isAuto() || logicalMinHeight.isKnownZero()) && usedStyle().alignContent().isNormal();
    };
    if (mayRunSimpleBlockContentInInlineLayout()) {
        auto marginInfo = MarginInfo { *this, MarginInfo::IgnoreScrollbarForAfterMargin::No };
        if (layoutSimpleBlockContentInInline(marginInfo)) {
            setLogicalHeight(previousHeight);
            handleAfterSideOfBlock(marginInfo, previousHeight - (borderAndPaddingLogicalHeight() + scrollbarLogicalHeight()));
            // Pass empty rect as partialRepaintRect because child blocks issue their own repaints if needed.
            updateRepaintTopAndBottomAfterLayout(relayoutChildren, LayoutRect { }, oldContentTopAndBottomIncludingInkOverflow, repaintLogicalTop, repaintLogicalBottom);
            return;
        }
    }

    CheckedRef inlineLayout = ensureInlineLayout();

    ASSERT(containingBlock() || is<RenderView>(*this));
    inlineLayout->updateFormattingContextGeometries(containingBlock() ? containingBlockLogicalWidthForContent() : LayoutUnit());

    auto marginInfo = MarginInfo { *this, MarginInfo::IgnoreScrollbarForAfterMargin::No };
    auto shouldForceFullLayout = relayoutChildren == RelayoutChildren::Yes || inlineContentStatus.hasDirtyInFlowBlockLevelElement ? LayoutIntegration::LineLayout::ForceFullLayout::Yes : LayoutIntegration::LineLayout::ForceFullLayout::No;
    auto partialRepaintRect = inlineLayout->layout(marginInfo, shouldForceFullLayout);

    auto contentBoxHeight = [&]() -> LayoutUnit {
        if (auto clampedContentHeight = updateLineClampStateAndLogicalHeightAfterLayout())
            return *clampedContentHeight;
        if (hasContentfulInlineOrBlockLine())
            return inlineLayout->contentLogicalHeight();
        if (hasLineIfEmpty())
            return lineHeight();
        return { };
    };
    auto borderBoxLogicalHeight = handleAfterSideOfBlock(marginInfo, contentBoxHeight());
    setLogicalHeight(borderBoxLogicalHeight);
    updateRepaintTopAndBottomAfterLayout(relayoutChildren, partialRepaintRect, oldContentTopAndBottomIncludingInkOverflow, repaintLogicalTop, repaintLogicalBottom);

    if (CheckedPtr cache = document().existingAXObjectCache())
        cache->onLaidOutInlineContent(*this);
}

void RenderBlockFlow::setStaticPositionsForSimpleOutOfFlowContent()
{
    ASSERT(childrenInline());
#ifndef NDEBUG
    ASSERT(!hasLineIfEmpty());
    for (auto walker = InlineWalker(*this); !walker.atEnd(); walker.advance()) {
        if (walker.current()->style().display().isInlineType()) {
            ASSERT(hasSimpleStaticPositionForInlineLevelOutOfFlowChildrenByStyle(style()));
            break;
        }
    }
#endif
    // We have nothing but out-of-flow boxes so we don't need to run the actual line layout.
    // Instead, we can just set the static positions to the point where all these boxes would end up.
    // This is a common case when using transforms to animate positioned boxes.
    auto staticPosition = LayoutPoint { borderAndPaddingStart(), borderAndPaddingBefore() };

    for (auto walker = InlineWalker(*this); !walker.atEnd(); walker.advance()) {
        CheckedRef renderer = downcast<RenderBox>(*walker.current());
        CheckedRef layer = *renderer->layer();

        ASSERT(renderer->isOutOfFlowPositioned());

        auto previousStaticPosition = LayoutPoint { layer->staticInlinePosition(), layer->staticBlockPosition() };
        auto delta = staticPosition - previousStaticPosition;
        auto hasStaticInlinePositioning = renderer->style().hasStaticInlinePosition(isHorizontalWritingMode());

        layer->setStaticInlinePosition(staticPosition.x());
        layer->setStaticBlockPosition(staticPosition.y());

        if (!delta.isZero() && hasStaticInlinePositioning)
            renderer->setChildNeedsLayout(MarkingBehavior::OnlyThis);
    }
}

#if ENABLE(TREE_DEBUGGING)
void RenderBlockFlow::outputPlacedFloats(WTF::TextStream& stream, int depth) const
{
    if (!m_placedFloats)
        return;

    for (auto& floatItem : m_placedFloats->list()) {
        int printedCharacters = 0;
        while (++printedCharacters <= depth * 2)
            stream << " ";

        stream << "             ";
        stream << "float (" << &floatItem.layoutBox() << ") margin box " << LayoutRect { { floatItem.marginBoxLeft().value(), floatItem.marginBoxTop().value() }, floatItem.marginBoxSize() };
        stream.nextLine();
    }
}

void RenderBlockFlow::outputLineTree(WTF::TextStream& stream, int depth) const
{
    if (auto* inlineLayout = this->inlineLayout())
        inlineLayout->outputLineTree(stream, depth);
}
#endif

RenderBlockFlowRareData& RenderBlockFlow::ensureRareBlockFlowData()
{
    if (hasRareBlockFlowData())
        return *m_rareBlockFlowData;
    materializeRareBlockFlowData();
    return *m_rareBlockFlowData;
}

void RenderBlockFlow::materializeRareBlockFlowData()
{
    ASSERT(!hasRareBlockFlowData());
    lazyInitialize(m_rareBlockFlowData, makeUnique<RenderBlockFlowRareData>(*this));
}

static inline bool isVisibleRenderText(const RenderObject& renderer)
{
    auto* renderText = dynamicDowncast<RenderText>(renderer);
    if (!renderText)
        return false;

    return !renderText->linesBoundingBox().isEmpty() && !renderText->text().containsOnly<isASCIIWhitespace>();
}

NODELETE static inline bool resizeTextPermitted(const RenderObject& renderer)
{
    // We disallow resizing for text input fields and textarea to address <rdar://problem/5792987> and <rdar://problem/8021123>
    for (auto* ancestor = renderer.parent(); ancestor; ancestor = ancestor->parent()) {
        // Get the first non-shadow HTMLElement and see if it's an input.
        if (auto* element = dynamicDowncast<HTMLElement>(ancestor->element()); element && !element->isInShadowTree())
            return !is<HTMLInputElement>(*element) && !is<HTMLTextAreaElement>(*element);
    }
    return true;
}

NODELETE static bool isNonBlocksOrNonFixedHeightListItems(const RenderObject& renderer)
{
    if (!renderer.isRenderBlock())
        return true;
    if (auto* renderListItem = dynamicDowncast<RenderListItem>(renderer))
        return !renderListItem->style().height().isFixed();
    return false;
}

// For now, we auto size single lines of text the same as multiple lines.
// We've been experimenting with low values for single lines of text.
static inline float oneLineTextMultiplier(RenderObject& renderer, float size)
{
    const float coefficient = textAutoSizingCoefficients(renderer.pageSettings()).oneLineTextMultiplier;
    return std::max((1.0f / log10f(size) * coefficient), 1.0f);
}

static inline float textMultiplier(RenderObject& renderer, float size)
{
    const float coefficient = textAutoSizingCoefficients(renderer.pageSettings()).multiLineTextMultiplier;
    return std::max((1.0f / log10f(size) * coefficient), 1.0f);
}

void RenderBlockFlow::adjustFontSizes(float size, float visibleWidth)
{
    LOG(TextAutosizing, "RenderBlockFlow %p adjustFontSizes, size=%f visibleWidth=%f, borderBoxWidth()=%f. Bailing: %d", this, size, visibleWidth, borderBoxWidth().toFloat(), visibleWidth >= borderBoxWidth());

    // Don't do any work if the block is smaller than the visible area.
    if (visibleWidth >= borderBoxWidth())
        return;

    unsigned lineCount = m_lineCountForTextAutosizing;
    if (lineCount == NOT_SET) {
        if (usedStyle().visibility() != UsedVisibility::Visible)
            lineCount = NO_LINE;
        else {
            auto lineCountIgnoringBlockLevelBoxes = [](const RenderBlockFlow& blockContainer) -> size_t {
                if (auto* inlineLayout = blockContainer.inlineLayout())
                    return inlineLayout->lineCountIgnoringBlockLevelBoxes();
                return blockContainer.lineCount();
            };

            size_t lineCountInBlock = 0;
            if (childrenInline())
                lineCountInBlock = lineCountIgnoringBlockLevelBoxes(*this);
            else {
                for (auto& listItem : childrenOfType<RenderListItem>(*this)) {
                    if (!listItem.childrenInline() || listItem.usedStyle().visibility() != UsedVisibility::Visible)
                        continue;
                    lineCountInBlock += lineCountIgnoringBlockLevelBoxes(listItem);
                    if (lineCountInBlock > 1)
                        break;
                }
            }
            lineCount = !lineCountInBlock ? NO_LINE : lineCountInBlock == 1 ? ONE_LINE : MULTI_LINE;
        }
    }

    ASSERT(lineCount != NOT_SET);
    if (lineCount == NO_LINE)
        return;
    
    float actualWidth = m_widthForTextAutosizing != -1 ? static_cast<float>(m_widthForTextAutosizing) : static_cast<float>(borderBoxWidth());
    float scale = visibleWidth / actualWidth;
    float minFontSize = roundf(size / scale);

    for (CheckedPtr descendant = RenderObjectTraversal::firstChild(*this); descendant; ) {
        if (!isNonBlocksOrNonFixedHeightListItems(*descendant)) {
            descendant = RenderObjectTraversal::nextSkippingChildren(*descendant, this);
            continue;
        }
        if (!isVisibleRenderText(*descendant) || !resizeTextPermitted(*descendant)) {
            descendant = RenderObjectTraversal::next(*descendant, this);
            continue;
        }

        CheckedRef text = downcast<RenderText>(*descendant);
        CheckedRef oldStyle = text->style();
        auto& fontDescription = oldStyle->fontDescription();
        float computedSize = fontDescription.computedSize();
        float scaledSize = roundf(computedSize * scale);
        if (scaledSize > 0 && scaledSize < minFontSize) {
            // Record the width of the block and the line count the first time we resize text and use it from then on for text resizing.
            // This makes text resizing consistent even if the block's width or line count changes (which can be caused by text resizing itself 5159915).
            if (m_lineCountForTextAutosizing == NOT_SET)
                m_lineCountForTextAutosizing = lineCount;
            if (m_widthForTextAutosizing == -1)
                m_widthForTextAutosizing = actualWidth;

            float lineTextMultiplier = lineCount == ONE_LINE ? oneLineTextMultiplier(text.get(), computedSize) : textMultiplier(text.get(), computedSize);
            float candidateNewSize = roundf(std::min(minFontSize, computedSize * lineTextMultiplier));

            if (candidateNewSize > computedSize && candidateNewSize != fontDescription.usedSize() && text->textNode() && oldStyle->textSizeAdjust().isAuto())
                protect(document())->textAutoSizing().addTextNode(*protect(text->textNode()), candidateNewSize);
        }

        descendant = RenderObjectTraversal::nextSkippingChildren(text.get(), this);
    }
}

void RenderBlockFlow::layoutExcludedChildren(RelayoutChildren relayoutChildren)
{
    RenderBlock::layoutExcludedChildren(relayoutChildren);

    CheckedPtr fragmentedFlow = multiColumnFlow();
    if (!fragmentedFlow)
        return;

    fragmentedFlow->setIsExcludedFromNormalLayout(true);

    setLogicalTopForChild(*fragmentedFlow, borderAndPaddingBefore());

    if (relayoutChildren == RelayoutChildren::Yes)
        fragmentedFlow->setChildNeedsLayout(MarkingBehavior::OnlyThis);

    if (fragmentedFlow->needsLayout()) {
        for (CheckedPtr columnSet = fragmentedFlow->firstMultiColumnSet(); columnSet; columnSet = columnSet->nextSiblingMultiColumnSet())
            columnSet->prepareForLayout(!fragmentedFlow->inBalancingPass());

        fragmentedFlow->invalidateFragments(MarkingBehavior::OnlyThis);
        fragmentedFlow->setNeedsHeightsRecalculation(true);
        fragmentedFlow->layout();
    } else {
        // At the end of multicol layout, relayoutForPagination() is called unconditionally, but if
        // no children are to be laid out (e.g. fixed width with layout already being up-to-date),
        // we want to prevent it from doing any work, so that the column balancing machinery doesn't
        // kick in and trigger additional unnecessary layout passes. Actually, it's not just a good
        // idea in general to not waste time on balancing content that hasn't been re-laid out; we
        // are actually required to guarantee this. The calculation of implicit breaks needs to be
        // preceded by a proper layout pass, since it's layout that sets up content runs, and the
        // runs get deleted right after every pass.
        fragmentedFlow->setNeedsHeightsRecalculation(false);
    }
    determineLogicalLeftPositionForChild(*fragmentedFlow);
}

void RenderBlockFlow::checkForPaginationLogicalHeightChange(RelayoutChildren& relayoutChildren, LayoutUnit& pageLogicalHeight, bool& pageLogicalHeightChanged)
{
    // If we don't use columns or flow threads, then bail.
    if (!isRenderFragmentedFlow() && !multiColumnFlow())
        return;
    
    // We don't actually update any of the variables. We just subclassed to adjust our column height.
    if (CheckedPtr fragmentedFlow = multiColumnFlow()) {
        LayoutUnit newColumnHeight;
        if (hasDefiniteLogicalHeight() || view().frameView().pagination().mode != Pagination::Mode::Unpaginated) {
            auto computedValues = computeLogicalHeight(0_lu, logicalTop());
            newColumnHeight = std::max<LayoutUnit>(computedValues.extent - borderAndPaddingLogicalHeight() - scrollbarLogicalHeight(), 0);
            if (fragmentedFlow->columnHeightAvailable() != newColumnHeight)
                relayoutChildren = RelayoutChildren::Yes;
        }
        fragmentedFlow->setColumnHeightAvailable(newColumnHeight);
    } else if (CheckedPtr fragmentedFlow = dynamicDowncast<RenderFragmentedFlow>(*this)) {
        // FIXME: This is a hack to always make sure we have a page logical height, if said height
        // is known. The page logical height thing in RenderLayoutState is meaningless for flow
        // thread-based pagination (page height isn't necessarily uniform throughout the flow
        // thread), but as long as it is used universally as a means to determine whether page
        // height is known or not, we need this. Page height is unknown when column balancing is
        // enabled and flow thread height is still unknown (i.e. during the first layout pass). When
        // it's unknown, we need to prevent the pagination code from assuming page breaks everywhere
        // and thereby eating every top margin. It should be trivial to clean up and get rid of this
        // hack once the old multicol implementation is gone (see also RenderView::pushLayoutStateForPagination).
        pageLogicalHeight = fragmentedFlow->isPageLogicalHeightKnown() ? 1_lu : 0_lu;

        pageLogicalHeightChanged = fragmentedFlow->pageLogicalSizeChanged();
    }
}

bool RenderBlockFlow::requiresFragmentedFlow() const
{
    return willCreateColumns();
}

void RenderBlockFlow::setComputedColumnCountAndWidth(int count, LayoutUnit width)
{
    if (!multiColumnFlow())
        return;
    multiColumnFlow()->setColumnCountAndWidth(count, width);
    multiColumnFlow()->setProgressionIsInline(style().hasInlineColumnAxis());
    multiColumnFlow()->setProgressionIsReversed(style().columnProgression() == ColumnProgression::Reverse);
}

void RenderBlockFlow::updateColumnProgressionFromStyle(const Style::ComputedStyle& style)
{
    if (!multiColumnFlow())
        return;
    
    bool needsLayout = false;
    bool oldProgressionIsInline = multiColumnFlow()->progressionIsInline();
    bool newProgressionIsInline = style.hasInlineColumnAxis();
    if (oldProgressionIsInline != newProgressionIsInline) {
        multiColumnFlow()->setProgressionIsInline(newProgressionIsInline);
        needsLayout = true;
    }

    bool oldProgressionIsReversed = multiColumnFlow()->progressionIsReversed();
    bool newProgressionIsReversed = style.columnProgression() == ColumnProgression::Reverse;
    if (oldProgressionIsReversed != newProgressionIsReversed) {
        multiColumnFlow()->setProgressionIsReversed(newProgressionIsReversed);
        needsLayout = true;
    }

    if (needsLayout)
        setNeedsLayoutAndInvalidateContentLogicalWidths();
}

LayoutUnit RenderBlockFlow::computedColumnWidth() const
{
    if (multiColumnFlow())
        return multiColumnFlow()->computedColumnWidth();
    return contentBoxLogicalWidth();
}

unsigned RenderBlockFlow::computedColumnCount() const
{
    if (multiColumnFlow())
        return multiColumnFlow()->computedColumnCount();
    
    return 1;
}

LayoutOptionalOutsets RenderBlockFlow::allowedLayoutOverflow() const
{
    LayoutOptionalOutsets allowance = RenderBox::allowedLayoutOverflow();

    if (!usedStyle().alignContent().isNormal()) {
        if (hasRareBlockFlowData()) {
            if (isHorizontalWritingMode())
                allowance.setTop(-rareBlockFlowData()->m_alignContentShift);
            else
                allowance.setLeft(-rareBlockFlowData()->m_alignContentShift);
        }
    }

    if (multiColumnFlow() && style().columnProgression() != ColumnProgression::Normal) {
        if (isHorizontalWritingMode() ^ !style().hasInlineColumnAxis())
            allowance = allowance.xFlippedCopy();
        else
            allowance = allowance.yFlippedCopy();
    }

    return allowance;
}

std::pair<LayoutUnit, LayoutUnit> RenderBlockFlow::computeInlineIntrinsicLogicalWidths() const
{
    ASSERT(!shouldApplyInlineSizeContainment());

    if (!firstChild())
        return { };

    const_cast<RenderBlockFlow&>(*this).computeAndSetLineLayoutPath();

    auto intrinsicLogicalWidths = protect(const_cast<RenderBlockFlow&>(*this).ensureInlineLayout())->computeIntrinsicWidthConstraints();
    for (auto walker = InlineWalker(*this); !walker.atEnd(); walker.advance()) {
        auto* renderer = walker.current();
        if (renderer->isOutOfFlowPositioned() || renderer->isOutsideListMarker()) {
            // Out-of-flow boxes and an outside list marker take no part in this computation, so their own content
            // widths are still to be computed.
            continue;
        }
        renderer->clearContentLogicalWidthsInvalidation();
    }
    return intrinsicLogicalWidths;
}

}
// namespace WebCore
