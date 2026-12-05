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
#include "BlockFormattingContext.h"

#include "BlockFormattingUtils.h"
#include "BlockIntegrationUtils.h"
#include "BlockItemsBuilder.h"
#include "BlockStepSizing.h"
#include "Element.h"
#include "FloatingContext.h"
#include "FontCascadeInlines.h"
#include "InlineContentConstrainer.h"
#include "LayoutIntegrationBoxGeometryUpdater.h"
#include "LineClampUpdater.h"
#include "LocalFrameViewInlines.h"
#include "LocalFrameViewLayoutContext.h"
#include "OutOfFlowGeometry.h"
#include "RenderBlockFlow.h"
#include "RenderBoxInlines.h"
#include "RenderDescendantIterator.h"
#include "RenderElementStyleInlines.h"
#include "RenderLayoutState.h"
#include "RenderListItem.h"
#include "RenderMultiColumnSet.h"
#include "RenderMultiColumnSpannerPlaceholder.h"
#include "RenderObjectInlines.h"
#include "RenderReplaced.h"
#include "RenderTable.h"
#include "RenderTableCell.h"
#include "RenderView.h"
#include "ReplacedGeometry.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "StylePrimitiveNumericTypes+EvaluationMinimum.h"
#include "StyleUnevaluatedCalcSize.h"
#include "UsedStyle.h"
#include <ranges>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/TextStream.h>

namespace WebCore {
namespace Layout {

WTF_MAKE_TZONE_ALLOCATED_IMPL(BlockBreakToken);
WTF_MAKE_TZONE_ALLOCATED_IMPL(BlockFormattingContext);

// The margin-trim of a multi-column container trims the margins at the edges of its content, which is in its multi-column flow (css-box-4 §3.3),
// unlike in the render tree, where the flow has none.
static Style::MarginTrim marginTrimOf(const RenderBlockFlow& blockContainer)
{
    if (CheckedPtr multiColumnFlow = dynamicDowncast<RenderMultiColumnFlow>(blockContainer))
        return multiColumnFlow->multiColumnBlockFlow()->style().marginTrim();
    return blockContainer.style().marginTrim();
}

static BlockFormattingUtils::ContainingBlockIsTableCell containingBlockIsTableCell(const ContainingBlockState& containingBlockState)
{
    return containingBlockState.blockContainer->isRenderTableCell() ? BlockFormattingUtils::ContainingBlockIsTableCell::Yes : BlockFormattingUtils::ContainingBlockIsTableCell::No;
}

// What the percentage block sizes of a box resolve against: the content box block size of its containing block. A table cell is a root
// whose content box block size is the one the row gives it (constraintsForBlockContent); before it has one, a child that scrolls its
// overflow gets zero when the cell or the table has a block size (RenderBox::computePercentageLogicalHeight, tableCellShouldHaveZeroInitialSize).
static std::optional<LayoutUnit> percentageBasis(const RenderBox& box, const ContainingBlockState& containingBlockState)
{
    CheckedPtr tableCell = dynamicDowncast<RenderTableCell>(containingBlockState.blockContainer);
    if (!tableCell || containingBlockState.contentBoxBlockSize || !box.scrollsOverflowY())
        return containingBlockState.contentBoxBlockSize;
    auto& cellBlockSize = tableCell->style().logicalHeight();
    if (tableCell->table()->style().logicalHeight().isAuto() && (cellBlockSize.isAuto() || cellBlockSize.isPercentOrCalculated()))
        return { };
    return 0_lu;
}

// The content box block size the percentage block sizes in the content of a box resolve against while its inline sizes are measured, but
// not one a preferred aspect ratio would give it from the inline size being measured (RenderBlock::availableLogicalHeightForPercentageComputation).
static std::optional<LayoutUnit> contentBoxBlockSizeWhileMeasured(const RenderBox& box, const BoxGeometry& geometry, std::optional<LayoutUnit> containingBlockContentBoxBlockSize, const StretchFitBorderBoxBlockSizes& stretchFitBorderBoxBlockSizes, WritingMode writingMode, BlockFormattingUtils::ContainingBlockIsTableCell containingBlockIsTableCell = BlockFormattingUtils::ContainingBlockIsTableCell::No)
{
    CheckedRef style = box.style();
    if (style->aspectRatio().hasRatio() && style->logicalHeight(writingMode).isAuto())
        return { };
    return BlockFormattingUtils::definiteContentBoxBlockSize(box, geometry, containingBlockContentBoxBlockSize, stretchFitBorderBoxBlockSizes, writingMode, containingBlockIsTableCell);
}

// What stretch block sizes resolve against. The children of a table cell stretch to the block size the cell has from its style when that is
// fixed, not to the one the row gives it, which only percentages resolve against (RenderBox::isBlockSizeResolvableForStretch), and like those
// without the intrinsic padding of its vertical alignment.
static std::optional<LayoutUnit> stretchFitBasis(const ContainingBlockState& containingBlockState)
{
    CheckedPtr tableCell = dynamicDowncast<RenderTableCell>(containingBlockState.blockContainer);
    if (!tableCell)
        return BlockFormattingUtils::stretchFitBasis(containingBlockState.blockContainer, containingBlockState.contentBoxBlockSize);
    if (!tableCell->style().logicalHeight().isFixed())
        return { };
    auto& geometry = containingBlockState.geometry;
    auto borderAndPaddingBlockSize = geometry.verticalBorderAndPadding() - tableCell->intrinsicPaddingBefore() - tableCell->intrinsicPaddingAfter();
    auto borderBoxBlockSize = BlockFormattingUtils::borderBoxBlockSize(*tableCell, borderAndPaddingBlockSize, { }, { }, { }, tableCell->writingMode());
    return std::max(0_lu, borderBoxBlockSize - borderAndPaddingBlockSize - tableCell->scrollbarLogicalHeight());
}

// A box that continues in this fragmentainer from its start, without its block-start margin, border and padding (box-decoration-break: slice),
// with what the fragmentainers before took of it (css-break-3 §4): its content starts below the rest of its block-start border and padding
// when they crossed the end of the fragmentainer before. With box-decoration-break: clone the fragment has its block-start border and padding,
// but not its margin, which is truncated (css-break-3 §5.2, §5.4).
static void continueFromFragmentainerBefore(ContainingBlockState& boxState, const ContainingBlockState::ConsumedBlockSize& consumedBlockSize)
{
    auto& geometry = boxState.geometry;
    geometry.setVerticalMargin({ { }, geometry.marginAfter() });
    if (!consumedBlockSize.clonesDecorations) {
        geometry.setVerticalBorder({ { }, geometry.borderAfter() });
        geometry.setVerticalPadding({ { }, geometry.paddingAfter() });
    }
    boxState.borderAndPaddingBefore = consumedBlockSize.borderAndPaddingBeforeLeft();
    boxState.blockEndChildren.contentBoxLogicalTop = boxState.borderAndPaddingBefore;
    boxState.consumedBlockSize = consumedBlockSize;
}

BlockFormattingContext::BlockFormattingContext(const RenderBlockFlow& root, LayoutIntegration::BlockIntegrationUtils& integrationUtils, BlockLayoutState& blockLayoutState)
    : m_root(root)
    , m_integrationUtils(integrationUtils)
    , m_blockLayoutState(blockLayoutState)
{
}

BlockLayoutResult BlockFormattingContext::layout(const ConstraintsForBlockContent& constraints, const BoxGeometry& rootGeometry, const RootLineGrid& rootLineGrid, std::optional<FragmentainerConstraints> fragmentainer, const BlockBreakToken* breakToken)
{
    m_rootLineGrid = rootLineGrid;
    setRowStartInColumnsOfLineGrid();
    m_fragmentainer = fragmentainer;
    m_incomingBreakToken = breakToken;
    // The line of its own the marker of a list item gets in quirks mode goes above its content, in its first fragment, and its content block
    // size includes it (RenderListItem::layoutExcludedChildren).
    auto ownLineBlockSize = breakToken ? 0_lu : LayoutIntegration::BlockIntegrationUtils::outsideListMarkerOwnLineBlockSize(root());
    auto contentConstraints = !ownLineBlockSize ? constraints : ConstraintsForBlockContent { { constraints.horizontal(), constraints.logicalTop() + ownLineBlockSize }, constraints.contentBoxBlockSize(), constraints.fillAvailableBlockSize(), constraints.replacedElementAvailableBlockSize(), constraints.relayoutChildren() };
    // A text control lays out its placeholder apart from its normal flow, once its content is laid out (layoutTextControlContent).
    auto isTextControl = root().isRenderTextControl();
    CheckedPtr textControlPlaceholder = isTextControl ? LayoutIntegration::BlockIntegrationUtils::excludeTextControlPlaceholderFromNormalLayout(root()) : nullptr;
    if (isTextControl)
        LayoutIntegration::BlockIntegrationUtils::clearTextControlInnerContainerBlockSize(root());
    auto layoutRootContent = [&] {
        auto result = layoutContent(contentConstraints, rootGeometry);
        result.intrinsicContentBlockSize += ownLineBlockSize;
        if (isTextControl)
            layoutTextControlContent(rootGeometry, textControlPlaceholder.get(), contentConstraints, result);
        return result;
    };
    // Floats placed from a provisional top beside or below floats from before may go elsewhere from the top the margins give their block
    // container: the content is laid out again with those tops, like the render tree path lays out a block that moved while its floats were
    // placed again.
    auto initialBlockLayoutState = m_blockLayoutState;
    auto initialLegacyLineClamp = LayoutIntegration::BlockIntegrationUtils::legacyLineClamp(root());
    auto result = layoutRootContent();
    if (!m_needsLayoutWithResolvedBorderBoxLogicalTops)
        return result;
    m_needsLayoutWithResolvedBorderBoxLogicalTops = false;
    m_isLayingOutWithResolvedBorderBoxLogicalTops = true;
    m_blockLayoutState = WTF::move(initialBlockLayoutState);
    LayoutIntegration::BlockIntegrationUtils::restoreLegacyLineClamp(root(), initialLegacyLineClamp);
    return layoutRootContent();
}

static bool hasForcedBreakAfterContent(const RenderBox& root, FragmentainerConstraints::Type);

BlockLayoutResult BlockFormattingContext::layoutContent(const ConstraintsForBlockContent& constraints, const BoxGeometry& rootGeometry)
{
    ASSERT(m_blockLayoutState.containingBlockStates().isEmpty());
    auto result = BlockLayoutResult { };
    m_fragmentainerHasContent = m_fragmentainer && m_fragmentainer->hasContentBefore;
    m_marginsAdjoinUnforcedBreak = m_incomingBreakToken && !m_incomingBreakToken->isForced;
    m_unsplittableBoxesLaidOutWithBreaks.clear();
    m_pushedFloats.clear();
    m_continuingFloats.clear();
    m_floatContents.clear();
    m_floatsInFragmentainer.clear();
    m_floatBoxCount = 0;
    m_spaceShortage = { };
    m_unbreakableBlockSize = { };
    m_parallelFlowBreakTokens.clear();
    m_parallelFlowBreak = std::nullopt;
    m_parallelFlow = std::nullopt;
    m_inlineBreakTokenToResume = nullptr;
    m_openBlockFormattingContextRootToResume = nullptr;
    m_blockStepExtraSpaceToResume = std::nullopt;
    m_rootBlockStepExtraSpace = std::nullopt;
    m_blockStepExtraSpaceAtBreak = std::nullopt;
    m_blockLevelBoxBreakTokenToResume = nullptr;
    m_blockLevelBoxBreakToken = nullptr;
    m_columnSpannerBreakInBlockLevelBox = std::nullopt;
    m_forcedBreakAfterBlockLevelBox = false;
    m_contentEndsWithMonolithicOverflow = false;
    m_slicedMonolithicOverflowLogicalBottom = std::nullopt;
    m_blockLayoutState.containingBlockStates().append(containingBlockStateForRoot(constraints, rootGeometry));
    // The root continues from the fragmentainer before without its block-start border and padding (box-decoration-break: slice).
    if (m_incomingBreakToken)
        continueFromFragmentainerBefore(m_blockLayoutState.containingBlockStates().last(), m_incomingBreakToken->rootConsumedBlockSize);
    m_blockLayoutState.containingBlockStates().last().lineGrid = m_rootLineGrid.lineGrid;
    m_blockLayoutState.marginCollapse().startBlockFormattingContextRoot(m_blockLayoutState.containingBlockStates().last());
    // The outside marker of a root list item, in its first fragment, like that of a list item in the content (handleBlockContainerStart).
    if (!m_incomingBreakToken)
        layoutOutsideMarker(root(), m_blockLayoutState.containingBlockStates().last());
    // The margins of a box that establishes a block formatting context do not collapse with its children's (CSS 2.2 §8.3.1).
    m_blockLayoutState.marginCollapse().resetAdjoiningMargins(m_blockLayoutState.containingBlockStates().last().contentBoxLogicalTop());
    // margin-trim discards the margins at the block-start and block-end edges of the content (css-box-4 §3.3.1), which a fragment of the
    // root after the first one does not start with.
    auto marginTrim = marginTrimOf(root());
    if (marginTrim.contains(Style::MarginTrimSide::BlockStart) && !m_incomingBreakToken)
        m_blockLayoutState.marginCollapse().setTrimsMarginsAtBlockStartEdge(true);

    // FIXME: Keep the block items across layouts and invalidate them on tree and formatting context participation changes.
    auto blockItems = BlockItemList { };
    if (!root().childrenInline())
        blockItems = BlockItemsBuilder { root() }.build();
    auto startIndex = size_t { 0 };
    if (m_incomingBreakToken) {
        placeFloatsFromFragmentainerBefore(result);
        // The content overflowing block containers with a block size of their own goes first, and the content after them from the start of the
        // fragmentainer too.
        for (auto& parallelFlow : m_incomingBreakToken->parallelFlows)
            layoutParallelFlow(blockItems, parallelFlow, result);
        result.hasOnlyParallelFlows = m_incomingBreakToken->hasOnlyParallelFlows;
        m_fragmentainerHasContent = m_fragmentainer->hasContentBefore;
        m_marginsAdjoinUnforcedBreak = !m_incomingBreakToken->isForced;
        m_inlineBreakTokenToResume = m_incomingBreakToken->inlineBreakToken ? &*m_incomingBreakToken->inlineBreakToken : nullptr;
        m_blockLevelBoxBreakTokenToResume = m_incomingBreakToken->blockLevelBoxBreakToken.get();
        m_openBlockFormattingContextRootToResume = m_incomingBreakToken->openBlockFormattingContextRoot ? &*m_incomingBreakToken->openBlockFormattingContextRoot : nullptr;
        resumeAfterBreak(*m_incomingBreakToken);
        startIndex = m_incomingBreakToken->blockItemIndex;
        // Content from the fragmentainer before overflows into this one: the content continues below it, which a break before the next box
        // may follow.
        if (auto blockOffset = m_incomingBreakToken->blockOffset) {
            m_blockLayoutState.marginCollapse().resetAdjoiningMargins(blockOffset, m_incomingBreakToken->marginsAfterOverflow);
            m_fragmentainerHasContent = true;
            // The margins after it do not adjoin the break, which is before it.
            m_marginsAdjoinUnforcedBreak = false;
        }
    }
    // A root with only inline-level content establishes an inline formatting context for it (CSS Display 3), whose lines that do not fit
    // continue in the next fragmentainer. The content is one block item, after which only the floats that went to the next fragmentainer
    // continue.
    auto blockItemCount = root().childrenInline() ? 1 : blockItems.size();
    if (root().childrenInline()) {
        if (!startIndex) {
            // Below content before it, its first lines may go to the next fragmentainer with it to keep orphans and widows (css-break-3 §4.4).
            auto inlineContentBreak = handleInlineContent(root(), result, !m_incomingBreakToken && m_fragmentainerHasContent);
            auto isForcedBreak = std::exchange(m_forcedBreakAfterBlockLevelBox, false);
            if (auto columnSpannerBreak = std::exchange(m_columnSpannerBreakInBlockLevelBox, std::nullopt))
                endMultiColumnLineInInlineContent(*columnSpannerBreak, WTF::move(inlineContentBreak), 0, result);
            else if (inlineContentBreak) {
                result.isBreakBeforeContent = !m_incomingBreakToken && !inlineContentBreak->breaksInside;
                auto& breakToken = endFragmentainer(0, isForcedBreak, result);
                breakToken.inlineBreakToken = WTF::move(inlineContentBreak->breakToken);
                breakToken.blockLevelBoxBreakToken = WTF::move(inlineContentBreak->blockLevelBoxBreakToken);
            }
        }
    } else
        layoutBlockItems(blockItems, result, startIndex);
    if (m_fragmentainer && !result.breakToken && (!m_pushedFloats.isEmpty() || !m_continuingFloats.isEmpty()))
        endFragmentainer(blockItemCount, false, result);
    // The floats that go to the next fragmentainer have nothing in this one, nor does their content.
    auto isInPushedFloat = [&](const RenderBox& box) {
        return m_pushedFloats.containsIf([&](auto& pushedFloat) {
            return pushedFloat.box.ptr() == &box || box.isDescendantOf(pushedFloat.box.ptr());
        });
    };
    result.boxes.removeAllMatching([&](auto& box) {
        return isInPushedFloat(box.renderer);
    });
    result.outOfFlowBoxes.removeAllMatching([&](auto& outOfFlowBox) {
        return isInPushedFloat(outOfFlowBox.renderer);
    });

    ASSERT(m_blockLayoutState.containingBlockStates().size() == 1);
    result.spaceShortage = m_spaceShortage;
    result.unbreakableBlockSize = m_unbreakableBlockSize;
    // The content continues in the next fragmentainer: the root's fragment fills this one (css-break-3 §4.1). The root ends in it when only
    // the content overflowing block containers with a block size of their own does.
    auto parallelFlowsBreakToken = std::optional<BlockBreakToken> { };
    if (!result.breakToken && !m_parallelFlowBreakTokens.isEmpty()) {
        auto blockSize = m_fragmentainer->availableBlockSize();
        parallelFlowsBreakToken = BlockBreakToken { blockItemCount, { }, { }, false, { }, false };
        parallelFlowsBreakToken->overflowingFloats = floatsOverflowingFragmentainer(blockSize);
        parallelFlowsBreakToken->parallelFlows = std::exchange(m_parallelFlowBreakTokens, { });
        parallelFlowsBreakToken->hasOnlyParallelFlows = true;
        result.fragmentainerBlockSize = blockSize;
    }
    if (result.breakToken) {
        auto& rootState = m_blockLayoutState.containingBlockStates().last();
        result.intrinsicContentBlockSize = std::max(0_lu, result.fragmentainerBlockSize - rootState.contentBoxLogicalTop());
        m_blockLayoutState.containingBlockStates().clear();
        return result;
    }
    // The content of the root ends at the bottom margin edge of its last in-flow child (CSS 2.2 §10.6.7), except for a quirky one in a
    // quirk container. Negative margins may pull that above its content box top.
    auto& rootState = m_blockLayoutState.containingBlockStates().last();
    if (marginTrim.contains(Style::MarginTrimSide::BlockEnd)) {
        m_blockLayoutState.marginCollapse().resetAdjoiningMargins(m_blockLayoutState.marginCollapse().logicalTop());
        placeChildrenAtTrimmedBlockEnd(WTF::move(rootState.blockEndChildren), result);
    }
    m_blockLayoutState.marginCollapse().endBlockFormattingContextRoot(rootState);
    auto contentLogicalBottom = BlockMarginCollapse::isQuirkContainer(root()) && m_blockLayoutState.marginCollapse().endsWithQuirk() ? m_blockLayoutState.marginCollapse().logicalTop() : m_blockLayoutState.marginCollapse().collapsedLogicalBottom();
    // The content of a block formatting context root also ends below the bottom margin edge of its floats, except in a line-clamp container
    // (CSS 2.2 §10.6.7).
    if (auto* placedFloats = m_blockLayoutState.placedFloats(); placedFloats && !root().establishesLineClampContainer()) {
        if (auto floatsLogicalBottom = placedFloats->lowestPositionOnBlockAxis(); floatsLogicalBottom && floatsLogicalBottom->value() > contentLogicalBottom)
            contentLogicalBottom = std::max(contentLogicalBottom, logicalBottomOfFloatsExtendingRoot(*placedFloats, contentLogicalBottom, result));
    }
    if (m_fragmentainer && m_fragmentainer->appliesForcedBreakAfterContent && m_fragmentainer->blockSize && hasForcedBreakAfterContent(root(), m_fragmentainer->breakType()))
        contentLogicalBottom = std::max(contentLogicalBottom, m_fragmentainer->availableBlockSize());
    result.intrinsicContentBlockSize = std::max(0_lu, contentLogicalBottom - rootState.contentBoxLogicalTop());
    addLineGridOfOutOfFlowContainingBlock(root(), rootState, result);
    appendOutsideMarkerResult(root(), result);
    m_blockLayoutState.containingBlockStates().clear();
    result.breakToken = WTF::move(parallelFlowsBreakToken);
    return result;
}

// A box that cannot be split across fragmentainers (css-break-3 §4.4): monolithic content, and a box with break-inside: avoid, or the avoid
// value of the fragmentainer's type.
static bool isUnsplittableForPagination(const RenderBox& box, FragmentainerConstraints::Type type)
{
    auto breakInside = box.style().breakInside();
    return box.isUnsplittableForPagination() || breakInside == BreakInside::Avoid || breakInside == (type == FragmentainerConstraints::Type::Page ? BreakInside::AvoidPage : BreakInside::AvoidColumn);
}

// A monolithic box in the content of a multi-column flow, which a column paints whole, past its end when it does not fit, where it takes no
// room in the columns after it (css-multicol-1 §8.1, LocalFrameViewLayoutContext::paintsColumnsFromFragments). Not one in a page yet, nor in
// a box the render tree lays out in the columns, which paint it sliced, like the render tree.
bool BlockFormattingContext::paintsMonolithicOverflow(const RenderBox& box) const
{
    return m_fragmentainer && m_fragmentainer->type == FragmentainerConstraints::Type::Column && root().isRenderMultiColumnFlow() && box.isUnsplittableForPagination();
}

void BlockFormattingContext::addSlicedMonolithicOverflow(const RenderBox& box, LayoutUnit logicalTop, LayoutUnit logicalBottom, LayoutUnit fragmentainerEnd)
{
    if (m_fragmentainer->type != FragmentainerConstraints::Type::Page || !box.isUnsplittableForPagination() || logicalTop >= fragmentainerEnd || logicalBottom <= fragmentainerEnd)
        return;
    m_slicedMonolithicOverflowLogicalBottom = std::max(m_slicedMonolithicOverflowLogicalBottom.value_or(logicalBottom), logicalBottom);
}

// A block formatting context root the block formatting context lays out, whose content breaks like that of a block container (css-break-3 §4.1),
// unless it is monolithic, or a multi-column container, which the fragmentainers slice where it is like the render tree does (its columns do not
// continue in a new row of column boxes in the next fragmentainer, css-multicol-1 §8.1).
static bool hasFragmentableContent(const RenderBox& box)
{
    CheckedPtr blockContainer = dynamicDowncast<RenderBlockFlow>(box);
    return blockContainer && !LayoutIntegration::BlockIntegrationUtils::laysOutThroughRenderTree(*blockContainer) && !box.isUnsplittableForPagination() && !blockContainer->multiColumnFlow();
}

// A block size of its own, which the content does not give it, and which the content may overflow.
static bool hasBlockSizeOfItsOwn(const RenderBox& box)
{
    CheckedRef style = box.style();
    auto writingMode = box.writingMode();
    return !style->logicalHeight(writingMode).isAuto() || !style->logicalMaxHeight(writingMode).isNone();
}

// A table, a flex container (-webkit-box included), a grid container or a MathML box, whose content the render tree breaks across the
// fragmentainers itself, from where the box goes (LayoutIntegration::BlockIntegrationUtils::layoutIndependentFormattingContext), unless it is
// monolithic, and so does a multi-column container in columns, and a column set or a frameset, whose columns or frames the fragmentainers
// slice where it is, like the content of an empty block container with a block size.
static bool hasContentFragmentedByRenderTree(const RenderBox& box, const std::optional<FragmentainerConstraints>& fragmentainer)
{
    if (!fragmentainer || box.isUnsplittableForPagination())
        return false;
    if (BlockFormattingUtils::isLaidOutByOwnRenderTreeLayout(box) || box.isRenderMultiColumnSet() || box.isRenderFrameSet())
        return true;
    CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(box);
    if (!blockFlow)
        return false;
    if (blockFlow->multiColumnFlow())
        return fragmentainer->type == FragmentainerConstraints::Type::Column;
    // So does a block formatting context root the block formatting context lays out through the render tree, in the normal flow or floating,
    // unless the block formatting context lays out the content of the float (BlockFormattingContext::laysOutFloatContent), and a progress or
    // meter element.
    if (blockFlow->isFloating() && !BlockFormattingUtils::isOrthogonalToContainingBlock(*blockFlow))
        return false;
    auto isLaidOutAsRoot = blockFlow->createsNewFormattingContext() || BlockFormattingUtils::isFormControlBlockContainer(*blockFlow);
    return isLaidOutAsRoot && !blockFlow->isOutOfFlowPositioned() && LayoutIntegration::BlockIntegrationUtils::laysOutThroughRenderTree(*blockFlow);
}

// Nothing in a block container that cannot be split breaks while it may fit in a fragmentainer as a whole (css-break-3 §4.4): it goes to the
// next one, or, when it does not fit where it starts, it is laid out again breaking inside like any box, and so is what continues of it in the
// fragmentainers after.
bool BlockFormattingContext::breaksInside(std::span<const ContainingBlockState> containingBlockStates) const
{
    return std::ranges::all_of(containingBlockStates, [&](auto& state) {
        return state.consumedBlockSize || !isUnsplittableForPagination(state.blockContainer, m_fragmentainer->breakType()) || m_unsplittableBoxesLaidOutWithBreaks.containsIf([&](auto& box) {
            return box.ptr() == state.blockContainer.ptr();
        });
    });
}

// One whose content the render tree breaks, unless it avoids breaks inside while it fits in a fragmentainer, like a flex container, which goes
// to the next one like a box that cannot be split.
bool BlockFormattingContext::breaksContentThroughRenderTree(const RenderBox& box) const
{
    if (!hasContentFragmentedByRenderTree(box, m_fragmentainer))
        return false;
    auto avoidsBreaksInside = isUnsplittableForPagination(box, m_fragmentainer->breakType()) || box.type() == RenderObject::Type::FlexibleBox;
    return !avoidsBreaksInside || m_unsplittableBoxesLaidOutWithBreaks.containsIf([&](auto& laidOutWithBreaks) {
        return laidOutWithBreaks.ptr() == &box;
    });
}

// The break-before of a block-level box and the break-after of the in-flow box before it, where the break-before of a first in-flow child and
// the break-after of a last one propagate to their parent (css-break-3 §3.1), but not those of flex and grid items, which flex and grid layout
// apply (css-flexbox-1 §12), in the render tree here, nor those of the content of monolithic boxes, which does not break (css-break-3 §4.1).
// Forced breaks do not propagate to a layout containment box (css-contain-2 §3.2), nor do they have a break point between it and its first
// in-flow child to go to (css-break-3 §4.1).
enum class BreakValues : bool { All, Forced };
static bool keepsBreaksInside(const RenderBox& container, BreakValues values)
{
    return container.isFlexibleBoxIncludingDeprecated() || container.isRenderGrid() || container.isUnsplittableForPagination() || (values == BreakValues::Forced && container.shouldApplyLayoutContainment());
}

template<typename Matches>
static bool hasBreakValueBefore(const RenderBox& box, BreakValues values, const Matches& matches)
{
    auto keepsBreaksInside = [&](const RenderBox& container) {
        return WebCore::Layout::keepsBreaksInside(container, values);
    };
    for (CheckedPtr<const RenderBox> child = &box; !child->previousInFlowSibling();) {
        CheckedPtr parent = dynamicDowncast<RenderBox>(child->parent());
        if (!parent)
            break;
        if (keepsBreaksInside(*parent))
            return false;
        child = WTF::move(parent);
    }
    for (CheckedPtr<const RenderBox> first = &box; first; first = keepsBreaksInside(*first) ? nullptr : dynamicDowncast<RenderBox>(first->firstInFlowChild())) {
        if (matches(first->style().breakBefore()))
            return true;
    }
    for (CheckedPtr last = dynamicDowncast<RenderBox>(box.previousInFlowSibling()); last; last = keepsBreaksInside(*last) ? nullptr : dynamicDowncast<RenderBox>(last->lastInFlowChild())) {
        if (matches(last->style().breakAfter()))
            return true;
    }
    return false;
}

// A page break in pages, and a column break in columns (css-break-3 §3.1). Columns are the only fragmentainers of their content, also in
// pages, where the page break values do nothing, like in the render tree. In pages, a change of page value forces one too (css-page-3, Using
// named pages).
static bool hasForcedBreakBefore(const RenderBox& box, FragmentainerConstraints::Type type)
{
    if (type == FragmentainerConstraints::Type::Page) {
        if (CheckedPtr parent = dynamicDowncast<RenderBlockFlow>(box.parent()); parent && BlockFormattingUtils::pageValuesForceBreakBefore(*parent, box))
            return true;
    }
    return hasBreakValueBefore(box, BreakValues::Forced, [&](BreakBetween value) {
        return type == FragmentainerConstraints::Type::Page ? alwaysPageBreak(value) : value == BreakBetween::Column;
    });
}

// The break-after of a box, and that of its last in-flow box, which propagates to it (css-break-3 §3.1).
static bool hasForcedBreakAfter(const RenderBox& box, FragmentainerConstraints::Type type)
{
    for (CheckedPtr last = &box; last; last = keepsBreaksInside(*last, BreakValues::Forced) ? nullptr : dynamicDowncast<RenderBox>(last->lastInFlowChild())) {
        auto value = last->style().breakAfter();
        if (type == FragmentainerConstraints::Type::Page ? alwaysPageBreak(value) : value == BreakBetween::Column)
            return true;
    }
    return false;
}

static bool hasForcedBreakAfterContent(const RenderBox& root, FragmentainerConstraints::Type type)
{
    CheckedPtr last = dynamicDowncast<RenderBox>(root.lastInFlowChild());
    return last && hasForcedBreakAfter(*last, type);
}

// Rule 1 of css-break-3 §4.4: no unforced break between boxes whose break-before or break-after avoid it.
static bool avoidsBreakBefore(const RenderBox& box, FragmentainerConstraints::Type type)
{
    return hasBreakValueBefore(box, BreakValues::All, [&](BreakBetween value) {
        return value == BreakBetween::Avoid || value == (type == FragmentainerConstraints::Type::Page ? BreakBetween::AvoidPage : BreakBetween::AvoidColumn);
    });
}

// A block container with box-decoration-break: clone, each fragment of which has its border and padding, also at a break (css-break-3 §5.4).
static bool clonesDecorations(const ContainingBlockState& state)
{
    return state.blockContainer->style().boxDecorationBreak() == BoxDecorationBreak::Clone && !state.isLaidOutThroughRenderTree;
}

// What the fragmentainers before took of a box, and this one too, which takes a fragment of fragmentBlockSize of its border box.
static ContainingBlockState::ConsumedBlockSize consumedBlockSizeThrough(const std::optional<ContainingBlockState::ConsumedBlockSize>& consumedBefore, LayoutUnit borderAndPaddingBefore, LayoutUnit fragmentBlockSize)
{
    auto consumed = consumedBefore.value_or(ContainingBlockState::ConsumedBlockSize { { }, { }, borderAndPaddingBefore });
    return { consumed.borderBox + fragmentBlockSize, consumed.contentBox + std::max(0_lu, fragmentBlockSize - consumed.borderAndPaddingBeforeLeft()), consumed.borderAndPaddingBefore };
}

// The same for a block container, whose fragment has, when it clones its decorations, the block-start border and padding it has in this
// fragmentainer and the block-end ones it clones at the break (clonedBlockEnd) around its content.
static ContainingBlockState::ConsumedBlockSize consumedBlockSizeThrough(const ContainingBlockState& state, LayoutUnit fragmentBlockSize, LayoutUnit clonedBlockEnd)
{
    if (!clonesDecorations(state))
        return consumedBlockSizeThrough(state.consumedBlockSize, state.geometry.borderAndPaddingBefore(), fragmentBlockSize);
    auto consumed = state.consumedBlockSize.value_or(ContainingBlockState::ConsumedBlockSize { { }, { }, state.geometry.borderAndPaddingBefore(), true });
    auto fragmentContentBlockSize = std::max(0_lu, fragmentBlockSize - state.geometry.borderAndPaddingBefore() - clonedBlockEnd);
    return { consumed.borderBox + fragmentBlockSize, consumed.contentBox + fragmentContentBlockSize, consumed.borderAndPaddingBefore, true };
}

// The fragment of a box that continues in the next fragmentainer fills the rest of this one, without its block-end margin, border and padding
// (box-decoration-break: slice, css-break-3 §4.1), or with its block-end border and padding when it clones them there.
static void sliceAtFragmentainerEnd(BoxGeometry& geometry, LayoutUnit fragmentBlockSize, bool clonesBlockEnd = false)
{
    geometry.setVerticalMargin({ geometry.marginBefore(), { } });
    if (!clonesBlockEnd) {
        geometry.setVerticalBorder({ geometry.borderBefore(), { } });
        geometry.setVerticalPadding({ geometry.paddingBefore(), { } });
    }
    geometry.setContentBoxHeight(std::max(0_lu, fragmentBlockSize - geometry.verticalBorderAndPadding() - geometry.verticalSpaceForScrollbar()));
}

// "The effect is as though the element were rendered with no breaks present, and then sliced by the breaks afterward" (box-decoration-break:
// slice, css-break-3 §5.4): after a break inside its block-end padding and border, the fragment of a box has the part of them the fragmentainers
// before did not take, border first.
static void sliceBlockEndAfterBreak(BoxGeometry& geometry, LayoutUnit fragmentBlockSize)
{
    auto blockEndLeft = std::max(0_lu, fragmentBlockSize - geometry.borderAndPaddingBefore());
    if (blockEndLeft >= geometry.borderAndPaddingAfter())
        return;
    auto borderAfter = std::min(geometry.borderAfter(), blockEndLeft);
    geometry.setVerticalBorder({ geometry.borderBefore(), borderAfter });
    geometry.setVerticalPadding({ geometry.paddingBefore(), blockEndLeft - borderAfter });
}

// The block containers open at the break continue in this fragmentainer from its start, with their text-box-trim, which trims the end of their
// last formatted line, and the start of their first one only when it is still to come.
void BlockFormattingContext::resumeAfterBreak(const BlockBreakToken& breakToken)
{
    auto& containingBlockStates = m_blockLayoutState.containingBlockStates();
    auto withFirstFormattedLineTrimmedFromBreak = [&](TextBoxTrimState state) {
        state.trimsFirstFormattedLine = state.trimsFirstFormattedLine && breakToken.trimsFirstFormattedLine;
        return state;
    };
    m_blockLayoutState.setTextBoxTrimState(withFirstFormattedLineTrimmedFromBreak(m_blockLayoutState.textBoxTrimState()));
    m_blockStepExtraSpaceToResume = breakToken.blockStepExtraSpace;
    for (auto& openBlockContainer : breakToken.openBlockContainers) {
        CheckedRef blockContainer = openBlockContainer.blockContainer;
        auto blockContainerState = containingBlockStateAtBlockStart(blockContainer);
        // Its block-start border and padding, which the first fragment has, keep the start trim of an ancestor from the content after it.
        startTextBoxTrim(downcast<RenderBlockFlow>(blockContainer), blockContainerState);
        m_blockLayoutState.setTextBoxTrimState(withFirstFormattedLineTrimmedFromBreak(m_blockLayoutState.textBoxTrimState()));
        continueFromFragmentainerBefore(blockContainerState, openBlockContainer.consumedBlockSize);
        // A fragment that clones them leaves out its block-start border and padding when they would leave no room for its content: "if more
        // room is still needed, cloned margins/border/padding are truncated at the block-start side as well" (css-break-3 §4.4).
        auto contentLogicalTop = containingBlockStates.last().contentBoxLogicalTop();
        if (openBlockContainer.consumedBlockSize.clonesDecorations && contentLogicalTop + blockContainerState.borderAndPaddingBefore >= m_fragmentainer->availableBlockSize()) {
            auto& geometry = blockContainerState.geometry;
            geometry.setVerticalBorder({ { }, geometry.borderAfter() });
            geometry.setVerticalPadding({ { }, geometry.paddingAfter() });
            blockContainerState.borderAndPaddingBefore = { };
            blockContainerState.blockEndChildren.contentBoxLogicalTop = { };
        }
        // It starts at the start of the content box of the one around it, below the block-start border and padding a fragment that clones
        // them has.
        m_blockLayoutState.marginCollapse().resetAdjoiningMargins(contentLogicalTop);
        m_blockLayoutState.marginCollapse().startBlockContainer(blockContainerState, containingBlockStates.last(), { });
        resolveBorderBoxLogicalTops(blockContainerState);
        containingBlockStates.append(WTF::move(blockContainerState));
    }
}

// The content overflowing a block container with a block size of its own continues from the start of the fragmentainer, in the block container
// and its ancestors, which ended in a fragmentainer before and have no fragment in this one, up to the end of the block container
// (css-break-3 §2.1).
void BlockFormattingContext::layoutParallelFlow(const BlockItemList& rootBlockItems, const BlockBreakToken& breakToken, BlockLayoutResult& result)
{
    // One in a block-level box in inline content continues in the box's own block items (layoutBlockLevelBoxInInlineContent).
    CheckedPtr blockLevelBox = breakToken.parallelFlowBlockLevelBox;
    auto blockLevelBoxItems = blockLevelBox ? BlockItemsBuilder { root() }.buildForBlockLevelBoxInInlineContent(*blockLevelBox) : BlockItemList { };
    auto& blockItems = blockLevelBox ? blockLevelBoxItems : rootBlockItems;
    auto& containingBlockStates = m_blockLayoutState.containingBlockStates();
    ASSERT(containingBlockStates.size() == 1);
    auto marginCollapse = m_blockLayoutState.marginCollapse();
    auto textBoxTrimState = m_blockLayoutState.textBoxTrimState();
    m_fragmentainerHasContent = m_fragmentainer->hasContentBefore;
    m_marginsAdjoinUnforcedBreak = !breakToken.isForced;
    m_inlineBreakTokenToResume = breakToken.inlineBreakToken ? &*breakToken.inlineBreakToken : nullptr;
    m_blockLevelBoxBreakTokenToResume = breakToken.blockLevelBoxBreakToken.get();
    m_openBlockFormattingContextRootToResume = breakToken.openBlockFormattingContextRoot ? &*breakToken.openBlockFormattingContextRoot : nullptr;
    resumeAfterBreak(breakToken);
    CheckedRef blockContainer = *breakToken.parallelFlowBlockContainer;
    // The one of a block formatting context root continues in the root, which ended in a fragmentainer before and has no fragment in this one
    // either (addParallelFlowOfRoot).
    auto& startItem = blockItems[breakToken.blockItemIndex];
    auto isInRoot = startItem.type() == BlockItem::Type::IndependentFormattingContextRoot && &startItem.renderer() == blockContainer.ptr();
    auto outsideStateCount = size_t { 1 };
    if (isInRoot)
        outsideStateCount = containingBlockStates.size() + 1;
    else {
        while (containingBlockStates[outsideStateCount - 1].blockContainer.ptr() != blockContainer.ptr())
            ++outsideStateCount;
    }
    m_parallelFlow = ParallelFlow { blockContainer, outsideStateCount, blockLevelBox };
    if (auto blockOffset = breakToken.blockOffset) {
        m_blockLayoutState.marginCollapse().resetAdjoiningMargins(blockOffset, breakToken.marginsAfterOverflow);
        m_fragmentainerHasContent = true;
        // The margins after it do not adjoin the break, which is before it.
        m_marginsAdjoinUnforcedBreak = false;
    }
    if (isInRoot) {
        auto boxCount = result.boxes.size();
        layoutBlockItems(blockItems, result, breakToken.blockItemIndex, breakToken.blockItemIndex + 1);
        result.boxes.removeFirstMatching([&](auto& box) {
            return box.renderer.ptr() == blockContainer.ptr();
        }, boxCount);
    } else {
        auto endIndex = breakToken.blockItemIndex;
        while (blockItems[endIndex].type() != BlockItem::Type::BlockContainerEnd || &blockItems[endIndex].renderer() != blockContainer.ptr())
            ++endIndex;
        layoutBlockItems(blockItems, result, breakToken.blockItemIndex, endIndex);
    }
    m_parallelFlow = std::nullopt;
    containingBlockStates.shrink(1);
    m_blockLayoutState.marginCollapse() = WTF::move(marginCollapse);
    m_blockLayoutState.setTextBoxTrimState(WTF::move(textBoxTrimState));
}

// The flows parallel to the content after a block formatting context root whose own content ended in the fragmentainer, of the content
// overflowing the block containers with a block size of their own in it, continue in the next fragmentainer in the root, from its block item,
// in its ancestors, which have no fragment there either (layoutParallelFlow).
void BlockFormattingContext::addParallelFlowOfRoot(const RenderBox& root, size_t blockItemIndex, const BoxGeometry& rootGeometry, LayoutUnit rootLogicalTop, BlockBreakToken&& contentBreakToken)
{
    auto blockSize = m_fragmentainer->availableBlockSize();
    auto& containingBlockStates = m_blockLayoutState.containingBlockStates();
    auto breakToken = BlockBreakToken { blockItemIndex, { }, { }, false, { }, false };
    auto fragmentEnds = fragmentEndsOfOpenBlockContainers(blockSize);
    for (size_t index = 1; index < containingBlockStates.size(); ++index) {
        auto& state = containingBlockStates[index];
        auto borderBoxLogicalTop = state.borderBoxLogicalTop.value_or(0_lu);
        breakToken.openBlockContainers.append({ state.blockContainer, consumedBlockSizeThrough(state, std::max(0_lu, fragmentEnds[index].fragmentEnd - borderBoxLogicalTop), fragmentEnds[index].clonedBlockEnd) });
    }
    breakToken.parallelFlowBlockContainer = &root;
    auto consumedBlockSize = consumedBlockSizeThrough(std::nullopt, rootGeometry.borderAndPaddingBefore(), std::max(0_lu, blockSize - rootLogicalTop));
    breakToken.openBlockFormattingContextRoot = BlockBreakToken::OpenBlockFormattingContextRoot { consumedBlockSize, rootGeometry, makeUnique<BlockBreakToken>(WTF::move(contentBreakToken)), { } };
    m_parallelFlowBreakTokens.append(makeUniqueRef<BlockBreakToken>(WTF::move(breakToken)));
}

// Where the fragment of each block container open in the walk ends when the fragmentainer ends: above the block-end border and padding the
// fragments of the block containers around it that clone them have there (css-break-3 §5.4), but not those of the block containers outside a
// parallel flow, which have no fragment in this fragmentainer, nor those of one whose block size of its own ends it in this fragmentainer,
// whose block-end border and padding are not at a break, and which the content overflowing it goes past. A fragment leaves out the ones that
// would leave no room for its content, which then could not go on in the next fragmentainer: "if more room is still needed, cloned
// margins/border/padding at the block-end side are truncated" (css-break-3 §4.4). The last entry is where the content of the innermost one ends.
auto BlockFormattingContext::fragmentEndsOfOpenBlockContainers(LayoutUnit fragmentainerEnd) const -> Vector<FragmentEnd>
{
    auto& containingBlockStates = m_blockLayoutState.containingBlockStates();
    auto firstStateIndex = m_parallelFlow ? std::max<size_t>(1, m_parallelFlow->outsideStateCount) : 1;
    auto fragmentEnds = Vector<FragmentEnd>(containingBlockStates.size() + 1);
    for (size_t index = 0; index < containingBlockStates.size(); ++index) {
        fragmentEnds[index].fragmentEnd = fragmentainerEnd;
        auto& state = containingBlockStates[index];
        if (index < firstStateIndex || !clonesDecorations(state))
            continue;
        auto borderBoxLogicalTop = state.borderBoxLogicalTop.value_or(0_lu);
        if (auto blockSizeLeft = blockSizeLeftOfItsOwn(state, containingBlockStates[index - 1]); blockSizeLeft && state.borderBoxLogicalTop && borderBoxLogicalTop + *blockSizeLeft <= fragmentainerEnd)
            continue;
        auto clonedBlockEnd = state.geometry.borderAndPaddingAfter();
        if (fragmentainerEnd - clonedBlockEnd <= borderBoxLogicalTop + state.borderAndPaddingBefore)
            continue;
        fragmentEnds[index].clonedBlockEnd = clonedBlockEnd;
        fragmentainerEnd -= clonedBlockEnd;
    }
    fragmentEnds.last().fragmentEnd = fragmentainerEnd;
    return fragmentEnds;
}

// The end of the fragmentainer for the content at the current position of the walk, in the block containers open there.
LayoutUnit BlockFormattingContext::fragmentainerEndForContent() const
{
    return fragmentEndsOfOpenBlockContainers(m_fragmentainer->availableBlockSize()).last().fragmentEnd;
}

LayoutUnit BlockFormattingContext::stripLogicalTopOfRoot() const
{
    return m_fragmentainer ? m_fragmentainer->stripLogicalTop + m_fragmentainer->rootBlockOffset : 0_lu;
}

// What a block size leaves of a block container that clones its block-start and block-end border and padding (css-break-3 §5.4), each of its
// fragments having all of them: of its content box, or, with box-sizing: border-box and a block size of its own, of its border box, which the
// cloned border and padding of the fragments before took their share of.
static LayoutUnit clonedFragmentBlockSize(const RenderBox& blockContainer, const BoxGeometry& wholeGeometry, const ContainingBlockState::ConsumedBlockSize& consumedBlockSize)
{
    auto borderAndPadding = wholeGeometry.verticalBorderAndPadding();
    if (blockContainer.style().boxSizing() == BoxSizing::BorderBox && hasBlockSizeOfItsOwn(blockContainer))
        return std::max(borderAndPadding, wholeGeometry.borderBoxHeight() - consumedBlockSize.borderBox);
    return borderAndPadding + std::max(0_lu, wholeGeometry.contentBoxHeight() - consumedBlockSize.contentBox);
}

// A block container with a block size of its own, which its content does not give it, ends where that block size puts it, also when its
// content goes on past the end of the fragmentainer.
// What the block size of its own leaves of a block container after the fragmentainers before, with its content going on past the end of this
// one.
std::optional<LayoutUnit> BlockFormattingContext::blockSizeLeftOfItsOwn(const ContainingBlockState& blockContainerState, const ContainingBlockState& parentState) const
{
    CheckedRef blockContainer = blockContainerState.blockContainer;
    if (!hasBlockSizeOfItsOwn(blockContainer) || blockContainerState.isLaidOutThroughRenderTree)
        return { };
    auto contentBlockSizePastEnd = LayoutUnit::max() / 4;
    auto geometry = blockContainerState.geometry;
    if (auto& consumedBlockSize = blockContainerState.consumedBlockSize; consumedBlockSize && consumedBlockSize->clonesDecorations) {
        computeBlockSize(blockContainer, contentBlockSizePastEnd + consumedBlockSize->contentBox, parentState, geometry);
        return clonedFragmentBlockSize(blockContainer, geometry, *consumedBlockSize);
    }
    auto consumedBorderBoxBlockSize = 0_lu;
    if (auto& consumedBlockSize = blockContainerState.consumedBlockSize) {
        geometry.setVerticalPadding({ consumedBlockSize->borderAndPaddingBefore, geometry.paddingAfter() });
        contentBlockSizePastEnd += consumedBlockSize->contentBox;
        consumedBorderBoxBlockSize = consumedBlockSize->borderBox;
    }
    computeBlockSize(blockContainer, contentBlockSizePastEnd, parentState, geometry);
    return std::max(0_lu, geometry.borderBoxHeight() - consumedBorderBoxBlockSize);
}

// The column spanner the multi-column line before this one ended at, whose placeholder and the ones before it the walk has passed.
const RenderBox* BlockFormattingContext::lastColumnSpannerPlaceholder() const
{
    if (!m_incomingBreakToken)
        return nullptr;
    return m_incomingBreakToken->columnSpannerPlaceholder ? m_incomingBreakToken->columnSpannerPlaceholder.get() : m_incomingBreakToken->lastColumnSpannerPlaceholder.get();
}

// Not one with a column spanner still to come in its content, which ends the multi-column line: the content after the block container comes
// after the spanner (css-multicol-1 §6.1), not alongside the overflow.
bool BlockFormattingContext::endsInFragmentainer(const ContainingBlockState& blockContainerState, const ContainingBlockState& parentState, LayoutUnit fragmentainerEnd) const
{
    auto blockSizeLeft = blockSizeLeftOfItsOwn(blockContainerState, parentState);
    if (!blockSizeLeft || *blockContainerState.borderBoxLogicalTop + *blockSizeLeft > fragmentainerEnd)
        return false;
    // The placeholders in the content come in tree order, those up to the last one the walk passed behind it.
    CheckedRef blockContainer = blockContainerState.blockContainer;
    CheckedPtr passedPlaceholder = lastColumnSpannerPlaceholder();
    auto isBehind = passedPlaceholder && passedPlaceholder->isDescendantOf(blockContainer.ptr());
    for (auto& placeholder : descendantsOfType<RenderMultiColumnSpannerPlaceholder>(blockContainer.get())) {
        if (!isBehind)
            return false;
        isBehind = &placeholder != passedPlaceholder.get();
    }
    return true;
}

static PlacedFloats::Item movedFloat(const PlacedFloats::Item&, LayoutSize offset, const Box* layoutBox);

// The floats taller than the rest of the fragmentainer, which overflow into the next one, in its coordinates.
PlacedFloats::List BlockFormattingContext::floatsOverflowingFragmentainer(LayoutUnit fragmentainerBlockSize) const
{
    auto floats = PlacedFloats::List { };
    if (auto* placedFloats = m_blockLayoutState.placedFloats()) {
        for (auto& floatItem : placedFloats->list()) {
            if (floatItem.absoluteRectWithMargin().bottom() > fragmentainerBlockSize)
                floats.append(movedFloat(floatItem, { 0_lu, -fragmentainerBlockSize }, floatItem.layoutBoxIfExists()));
        }
    }
    return floats;
}

// The walk stops at a break: the block containers open there fill the rest of the fragmentainer, and the next fragmentainer resumes from the
// block item and those block containers (css-break-3 §4.1). A column of a multi-column line that ends at a column spanner ends where its
// content does, and so does a fragmentainer that ends inside a block formatting context root, where the root's content ends in it. A break in
// the content of a block container with a block size of its own whose end is in the fragmentainer, the innermost one, only ends the flow of
// its content, which continues in the next fragmentainer, and the walk goes on from the block container's end (css-break-3 §2.1), where the
// content after it may break in another one around it.
BlockBreakToken& BlockFormattingContext::endFragmentainer(size_t blockItemIndex, bool isForced, BlockLayoutResult& result, std::optional<LayoutUnit> contentLogicalBottom, std::optional<LayoutUnit> innermostContentBoxLogicalBottom)
{
    // The outside markers of the list items that continue in the next fragmentainer join the result in this one, where the list items start
    // (handleBlockContainerEnd), but not those of the list items the break went back before.
    m_outsideMarkerResults.removeAllMatching([&](auto& entry) {
        auto& [marker, geometry, contentResult] = entry;
        auto isOpen = m_blockLayoutState.containingBlockStates().containsIf([&](auto& state) {
            return state.blockContainer.ptr() == marker->parent();
        });
        if (isOpen) {
            auto intrinsicContentBlockSize = contentResult.intrinsicContentBlockSize;
            appendFloatContentResult(WTF::move(contentResult), result);
            result.boxes.append({ marker, geometry, intrinsicContentBlockSize, { }, { }, false, false, false });
        }
        return true;
    });
    auto blockSize = contentLogicalBottom.value_or(m_fragmentainer->blockSize ? m_fragmentainer->availableBlockSize() : m_blockLayoutState.marginCollapse().logicalTop());
    // Not below monolithic content, whose overflow takes no room in the next fragmentainer.
    auto blockOffset = contentLogicalBottom || m_contentEndsWithMonolithicOverflow ? 0_lu : std::max(0_lu, m_blockLayoutState.marginCollapse().logicalTop() - blockSize);
    auto breakToken = BlockBreakToken { blockItemIndex, { }, { }, isForced, blockOffset, m_blockLayoutState.textBoxTrimState().trimsFirstFormattedLine };
    breakToken.lastColumnSpannerPlaceholder = lastColumnSpannerPlaceholder();
    if (blockOffset)
        breakToken.marginsAfterOverflow = m_blockLayoutState.marginCollapse().adjoiningMargins();
    if (m_blockStepExtraSpaceAtBreak && m_blockStepExtraSpaceAtBreak->first == blockItemIndex)
        breakToken.blockStepExtraSpace = m_blockStepExtraSpaceAtBreak->second;
    auto& containingBlockStates = m_blockLayoutState.containingBlockStates();
    // The fragment of a block container fills the rest of the fragmentainer, above the cloned block-end border and padding of those around it,
    // but no more than its block size of its own leaves, which one with a column spanner in it that ends there does not take a parallel flow
    // for (endsInFragmentainer).
    auto fragmentEnds = fragmentEndsOfOpenBlockContainers(blockSize);
    auto fragmentBlockSize = [&](size_t stateIndex, const ContainingBlockState& state, const ContainingBlockState& parentState, LayoutUnit borderBoxLogicalTop) {
        auto fragmentBlockSize = std::max(0_lu, fragmentEnds[stateIndex].fragmentEnd - borderBoxLogicalTop);
        if (auto blockSizeLeft = blockSizeLeftOfItsOwn(state, parentState))
            return std::min(fragmentBlockSize, *blockSizeLeft);
        return fragmentBlockSize;
    };
    auto consumedBlockSize = [&](size_t stateIndex, const ContainingBlockState& state, const ContainingBlockState& parentState, LayoutUnit borderBoxLogicalTop) {
        return consumedBlockSizeThrough(state, fragmentBlockSize(stateIndex, state, parentState, borderBoxLogicalTop), fragmentEnds[stateIndex].clonedBlockEnd);
    };
    // In a parallel flow, the block container it is the content of and its ancestors have no fragment in this fragmentainer. In the walk of a
    // block-level box in inline content, the walk around it goes on in the inline content, which ends the fragmentainer with the line of the
    // box (InlineBreakToken::continuesBlockContent).
    auto outsideStateCount = m_parallelFlow ? m_parallelFlow->outsideStateCount : 1;
    auto walkStateCount = m_blockLevelBoxOutsideStateCount.value_or(1);
    // The innermost one resolves those of the ones around it waiting for theirs.
    if (containingBlockStates.size() > 1 && !containingBlockStates.last().borderBoxLogicalTop)
        resolveBorderBoxLogicalTops(containingBlockStates.last());
    // In the walk of a block-level box in inline content, only the box and the boxes in it, whose overflow goes on alongside the inline content
    // after the box.
    auto parallelFlowStateIndex = std::optional<size_t> { };
    if (m_fragmentainer->blockSize) {
        auto lowestStateIndex = std::max(outsideStateCount, m_blockLevelBoxOutsideStateCount.value_or(0));
        for (auto index = containingBlockStates.size(); index-- > lowestStateIndex && !parallelFlowStateIndex;) {
            if (endsInFragmentainer(containingBlockStates[index], containingBlockStates[index - 1], fragmentEnds[index].fragmentEnd))
                parallelFlowStateIndex = index;
        }
    }
    // The innermost one ends its content box above the end of the fragmentainer when only its block-end padding and border cross it, which
    // take the rest of the fragmentainer, not its content, unless it clones them, which its fragment has besides its content.
    auto blockEndInFragmentainer = innermostContentBoxLogicalBottom && !fragmentEnds[containingBlockStates.size() - 1].clonedBlockEnd ? std::max(0_lu, blockSize - *innermostContentBoxLogicalBottom) : 0_lu;
    while (containingBlockStates.size() > (parallelFlowStateIndex ? *parallelFlowStateIndex + 1 : walkStateCount)) {
        auto stateIndex = containingBlockStates.size() - 1;
        auto blockContainerState = containingBlockStates.takeLast();
        auto& containingBlockState = containingBlockStates.last();
        auto borderBoxLogicalTop = *blockContainerState.borderBoxLogicalTop;
        auto consumed = consumedBlockSize(stateIndex, blockContainerState, containingBlockState, borderBoxLogicalTop);
        consumed.contentBox -= std::min(consumed.contentBox, std::exchange(blockEndInFragmentainer, 0_lu));
        breakToken.openBlockContainers.insert(0, { blockContainerState.blockContainer, consumed });
        // The walk goes on without them: what their starts set up for their content ends with them.
        if (parallelFlowStateIndex)
            endBlockContainerContent(blockContainerState.blockContainer, blockContainerState);
        if (containingBlockStates.size() < outsideStateCount)
            continue;
        auto geometry = blockContainerState.geometry;
        sliceAtFragmentainerEnd(geometry, fragmentBlockSize(stateIndex, blockContainerState, containingBlockState, borderBoxLogicalTop), !!fragmentEnds[stateIndex].clonedBlockEnd);
        geometry.setTop(borderBoxLogicalTop - containingBlockState.borderBoxLogicalTop.value_or(0_lu));
        result.boxes.append({ blockContainerState.blockContainer, WTF::move(geometry), { }, blockContainerState.margins.collapsedMarginsBefore(), { }, blockContainerState.margins.collapsedMarginsBeforeAreQuirky(), false, false });
    }
    if (parallelFlowStateIndex) {
        // They have no fragment in the parallel flow, nor the block-start border and padding of one.
        for (auto index = *parallelFlowStateIndex; index; --index) {
            auto& state = containingBlockStates[index];
            auto consumed = consumedBlockSize(index, state, containingBlockStates[index - 1], *state.borderBoxLogicalTop);
            consumed.clonesDecorations = false;
            breakToken.openBlockContainers.insert(0, { state.blockContainer, consumed });
        }
        CheckedRef blockContainer = containingBlockStates[*parallelFlowStateIndex].blockContainer;
        breakToken.parallelFlowBlockContainer = blockContainer.ptr();
        if (m_blockLevelBoxOutsideStateCount)
            breakToken.parallelFlowBlockLevelBox = containingBlockStates[*m_blockLevelBoxOutsideStateCount].blockContainer.ptr();
        else if (m_parallelFlow)
            breakToken.parallelFlowBlockLevelBox = m_parallelFlow->blockLevelBox;
        // Its content goes on past the end of the fragmentainer, and the margins adjoining the break are truncated.
        m_blockLayoutState.marginCollapse().resetAdjoiningMargins(std::max(m_blockLayoutState.marginCollapse().logicalTop(), blockSize));
        m_parallelFlowBreak = ParallelFlowBreak { blockContainer, blockItemIndex };
        m_parallelFlowBreakTokens.append(makeUniqueRef<BlockBreakToken>(WTF::move(breakToken)));
        return m_parallelFlowBreakTokens.last();
    }
    if (m_blockLevelBoxOutsideStateCount) {
        m_blockLevelBoxBreakToken = makeUnique<BlockBreakToken>(WTF::move(breakToken));
        return *m_blockLevelBoxBreakToken;
    }
    if (m_parallelFlow) {
        breakToken.parallelFlowBlockContainer = m_parallelFlow->blockContainer.ptr();
        breakToken.parallelFlowBlockLevelBox = m_parallelFlow->blockLevelBox;
        m_parallelFlowBreakTokens.append(makeUniqueRef<BlockBreakToken>(WTF::move(breakToken)));
        return m_parallelFlowBreakTokens.last();
    }
    result.fragmentainerBlockSize = blockSize;
    breakToken.rootConsumedBlockSize = consumedBlockSizeThrough(containingBlockStates.last().consumedBlockSize, containingBlockStates.last().geometry.borderAndPaddingBefore(), std::max(0_lu, blockSize));
    breakToken.pushedFloats = m_pushedFloats;
    breakToken.overflowingFloats = floatsOverflowingFragmentainer(blockSize);
    // The floats that go to the next fragmentainer or continue there go in the fragments of the block containers around them that continue
    // there.
    auto openBlockContainersAround = [&](const RenderBox& floatBox) {
        auto openBlockContainers = Vector<BlockBreakToken::OpenBlockContainer> { };
        for (auto& openBlockContainer : breakToken.openBlockContainers) {
            if (floatBox.isDescendantOf(openBlockContainer.blockContainer.ptr()))
                openBlockContainers.append(openBlockContainer);
        }
        return openBlockContainers;
    };
    for (auto& pushedFloat : breakToken.pushedFloats)
        pushedFloat.openBlockContainers = openBlockContainersAround(pushedFloat.box);
    for (auto& continuingFloat : m_continuingFloats) {
        continuingFloat.openBlockContainers = openBlockContainersAround(continuingFloat.box);
        breakToken.overflowingFloats.removeAllMatching([&](auto& floatItem) {
            return floatItem.layoutBoxIfExists() == &continuingFloat.box->layoutBox();
        });
    }
    breakToken.continuingFloats = std::exchange(m_continuingFloats, { });
    breakToken.parallelFlows = std::exchange(m_parallelFlowBreakTokens, { });
    result.breakToken = WTF::move(breakToken);
    return *result.breakToken;
}

// The bottom margin edge of the lowest float that takes the content of the root below this end. For compatibility, a float in an in-flow
// child of the root that the child's border box contains does not, which only matters when negative margins after the child pull the end
// of the content above the child's bottom: a float extends a block formatting context root only past the children it overhangs.
LayoutUnit BlockFormattingContext::logicalBottomOfFloatsExtendingRoot(const PlacedFloats& placedFloats, LayoutUnit contentLogicalBottom, const BlockLayoutResult& result) const
{
    auto childBorderBoxLogicalBottom = [&](const RenderBox& child) -> std::optional<LayoutUnit> {
        for (auto& box : result.boxes | std::views::reverse) {
            if (box.renderer.ptr() == &child)
                return BoxGeometry::borderBoxTop(box.geometry) + box.geometry.borderBoxHeight();
        }
        return { };
    };
    auto logicalBottom = contentLogicalBottom;
    for (auto& floatItem : placedFloats.list()) {
        auto floatLogicalBottom = floatItem.marginBoxBottom().value();
        if (floatLogicalBottom <= logicalBottom)
            continue;
        if (CheckedPtr floatBox = floatItem.layoutBoxIfExists(); floatBox && !m_fragmentainer) {
            CheckedPtr<const RenderElement> child = downcast<RenderElement>(floatBox->rendererForIntegration());
            for (CheckedPtr parent = child->parent(); parent && parent != &root(); parent = parent->parent())
                child = parent;
            if (CheckedPtr childBox = dynamicDowncast<RenderBox>(child); childBox && childBox.get() != floatBox->rendererForIntegration() && !childBox->isFloatingOrOutOfFlowPositioned()) {
                if (auto childLogicalBottom = childBorderBoxLogicalBottom(*childBox); childLogicalBottom && floatLogicalBottom <= *childLogicalBottom)
                    continue;
            }
        }
        logicalBottom = floatLogicalBottom;
    }
    return logicalBottom;
}

// The multi-column line ends at a column spanner in a block-level box in inline content, after the line of the box, where the inline content
// continues in the next one, or after the inline content, when the spanner ended it.
void BlockFormattingContext::endMultiColumnLineInInlineContent(const ColumnSpannerBreak& columnSpannerBreak, std::optional<InlineContentBreak>&& inlineContentBreak, size_t inlineContentIndex, BlockLayoutResult& result)
{
    auto& breakToken = endFragmentainer(inlineContentBreak ? inlineContentIndex : inlineContentIndex + 1, true, result, columnSpannerBreak.multiColumnLineLogicalBottom);
    breakToken.columnSpannerPlaceholder = columnSpannerBreak.placeholder.ptr();
    if (!inlineContentBreak)
        return;
    breakToken.inlineBreakToken = WTF::move(inlineContentBreak->breakToken);
    breakToken.blockLevelBoxBreakToken = WTF::move(inlineContentBreak->blockLevelBoxBreakToken);
}

// Each multi-column line of a multi-column container is a block-level box of its own (css-multicol-1 §2), whose content ends below the content
// before the spanner, its floats included, like the content of a block formatting context root (CSS 2.2 §10.6.7), which the clear: both of
// the placeholder does in the render tree path (RenderMultiColumnSpannerPlaceholder::createAnonymous). The placeholder sits there, without a
// block size.
LayoutUnit BlockFormattingContext::placeColumnSpannerPlaceholder(const RenderBox& placeholder, BlockLayoutResult& result)
{
    auto& containingBlockState = m_blockLayoutState.containingBlockStates().last();
    if (!containingBlockState.borderBoxLogicalTop)
        resolveBorderBoxLogicalTops(containingBlockState);
    auto logicalBottom = m_blockLayoutState.marginCollapse().collapsedLogicalBottom();
    if (auto* placedFloats = m_blockLayoutState.placedFloats()) {
        if (auto floatsLogicalBottom = placedFloats->lowestPositionOnBlockAxis())
            logicalBottom = std::max(logicalBottom, floatsLogicalBottom->value());
    }
    // It has no size: the render tree does not lay it out.
    auto geometry = BoxGeometry { };
    geometry.setTopLeft({ containingBlockState.inlineRange.min(), logicalBottom - *containingBlockState.borderBoxLogicalTop });
    geometry.setContentBoxSize({ });
    result.boxes.append({ placeholder, WTF::move(geometry), { }, { }, { }, false, false, false });
    return logicalBottom;
}

void BlockFormattingContext::layoutBlockItems(const BlockItemList& blockItems, BlockLayoutResult& result, size_t startIndex, std::optional<size_t> endIndex)
{
    // The content of a block container with a line-clamp budget of its own that ends at its clamp point is laid out again without the budget,
    // from the state the block formatting context had at its start.
    struct ClampedContent {
        CheckedRef<const RenderBox> blockContainer;
        size_t startIndex { 0 };
        BlockLayoutState blockLayoutState;
        size_t boxCount { 0 };
        size_t outOfFlowBoxCount { 0 };
        size_t invisibleBoxCount { 0 };
    };
    auto clampedContents = Vector<ClampedContent> { };
    auto blockContainerEndIndex = [&](size_t startIndex) {
        auto index = startIndex + 1;
        while (blockItems[index].type() != BlockItem::Type::BlockContainerEnd || &blockItems[index].renderer() != &blockItems[startIndex].renderer())
            ++index;
        return index;
    };
    // Fragmentation: where the walk was at the start of each block container open in this fragmentainer, and before the box it lays out, to go
    // back to when the box does not fit (css-break-3 §4).
    struct BreakPoint {
        CheckedRef<const RenderBox> box;
        size_t index { 0 };
        BlockLayoutState blockLayoutState;
        size_t boxCount { 0 };
        size_t outOfFlowBoxCount { 0 };
        size_t invisibleBoxCount { 0 };
        size_t inlineContentFragmentCount { 0 };
        size_t pushedFloatCount { 0 };
        size_t continuingFloatCount { 0 };
        size_t floatBoxCount { 0 };
        size_t parallelFlowBreakTokenCount { 0 };
        bool fragmentainerHadContent { false };
        bool marginsAdjoinedUnforcedBreak { false };
    };
    auto blockContainerBreakPoints = Vector<BreakPoint> { };
    auto breakPointAt = [&](const RenderBox& box, size_t index) {
        return BreakPoint { box, index, m_blockLayoutState, result.boxes.size(), result.outOfFlowBoxes.size(), result.invisibleBoxes.size(), result.inlineContentFragments.size(), m_pushedFloats.size(), m_continuingFloats.size(), m_floatBoxCount, m_parallelFlowBreakTokens.size(), m_fragmentainerHasContent, m_marginsAdjoinUnforcedBreak };
    };
    auto goBackTo = [&](BreakPoint& breakPoint) {
        m_blockLayoutState = WTF::move(breakPoint.blockLayoutState);
        result.boxes.shrink(breakPoint.boxCount);
        result.outOfFlowBoxes.shrink(breakPoint.outOfFlowBoxCount);
        result.invisibleBoxes.shrink(breakPoint.invisibleBoxCount);
        result.inlineContentFragments.shrink(breakPoint.inlineContentFragmentCount);
        m_pushedFloats.shrink(breakPoint.pushedFloatCount);
        m_continuingFloats.shrink(breakPoint.continuingFloatCount);
        m_floatBoxCount = breakPoint.floatBoxCount;
        m_parallelFlowBreakTokens.shrink(breakPoint.parallelFlowBreakTokenCount);
        m_fragmentainerHasContent = breakPoint.fragmentainerHadContent;
        m_marginsAdjoinUnforcedBreak = breakPoint.marginsAdjoinedUnforcedBreak;
    };
    // An unforced break before the first box in a block container goes before the block container: there is no break point between the
    // content edge and the first box without a gap between them (css-break-3 §4.1), also past floats before the box, which take no space and
    // go with it, unless the box went below floats, clearing them or avoiding them: that leaves a gap, where a break may go. This is the
    // outermost block container that starts at the break point, if any.
    auto startsBelowContentEdge = [&](const RenderBox& child, const RenderBox& container) {
        auto& states = m_blockLayoutState.containingBlockStates();
        auto stateOf = [&](const RenderBox& box) -> const ContainingBlockState* {
            auto index = states.findIf([&](auto& state) {
                return state.blockContainer.ptr() == &box;
            });
            return index == notFound ? nullptr : &states[index];
        };
        auto* containerState = stateOf(container);
        if (!containerState)
            return false;
        // A block container still open, whose top is in the root's coordinates, or the box laid out last, relative to its containing block.
        if (auto* childState = stateOf(child))
            return childState->borderBoxLogicalTop && containerState->borderBoxLogicalTop && *childState->borderBoxLogicalTop - childState->geometry.marginBefore() > containerState->contentBoxLogicalTop();
        if (!result.boxes.isEmpty() && result.boxes.last().renderer.ptr() == &child) {
            auto& geometry = result.boxes.last().geometry;
            return BoxGeometry::borderBoxTop(geometry) - geometry.marginBefore() > containerState->borderAndPaddingBefore;
        }
        // Before its layout, where clearance would take it below them.
        return child.style().clear() != Clear::None;
    };
    // A block container that clearance took past the end of the fragmentainer, below floats in it, goes to the next one with its content,
    // also when only those floats are before it.
    auto startsPastFragmentainerEnd = [&](const RenderBox& container) {
        auto& states = m_blockLayoutState.containingBlockStates();
        auto index = states.findIf([&](auto& state) {
            return state.blockContainer.ptr() == &container;
        });
        return index != notFound && states[index].borderBoxLogicalTop && *states[index].borderBoxLogicalTop >= fragmentainerEndForContent();
    };
    auto propagatedBreakPointIndex = [&](BreakPoint& breakPoint) {
        auto propagatedIndex = std::optional<size_t> { };
        CheckedPtr containerBox = breakPoint.blockLayoutState.containingBlockStates().last().blockContainer.ptr();
        auto* childBreakPoint = &breakPoint;
        for (auto index = blockContainerBreakPoints.size(); index--;) {
            auto& containerBreakPoint = blockContainerBreakPoints[index];
            auto hasBoxesBefore = containerBreakPoint.boxCount - containerBreakPoint.floatBoxCount != breakPoint.boxCount - breakPoint.floatBoxCount;
            auto* placedFloats = m_blockLayoutState.placedFloats();
            auto hasFloats = containerBreakPoint.floatBoxCount != childBreakPoint->floatBoxCount || (placedFloats && !placedFloats->isEmpty()) || !m_pushedFloats.isEmpty();
            auto isBelowFloatsBefore = hasFloats && startsBelowContentEdge(childBreakPoint->box, containerBreakPoint.box);
            if (containerBox.get() != containerBreakPoint.box.ptr() || hasBoxesBefore || isBelowFloatsBefore)
                break;
            if (!containerBreakPoint.fragmentainerHadContent && !(hasFloats && startsPastFragmentainerEnd(containerBreakPoint.box)))
                break;
            propagatedIndex = index;
            childBreakPoint = &containerBreakPoint;
            containerBox = containerBreakPoint.blockLayoutState.containingBlockStates().last().blockContainer.ptr();
        }
        return propagatedIndex;
    };
    // The last break point before a block-level box that rule 1 allows, where a break it does not allow goes instead (css-break-3 §4.4).
    auto lastAllowedBreakPoint = std::optional<BreakPoint> { };
    auto isBlockLevelBoxStart = [&](size_t index) {
        return blockItems[index].type() == BlockItem::Type::BlockContainerStart || blockItems[index].type() == BlockItem::Type::IndependentFormattingContextRoot;
    };
    // After a break in the content of a block container with a block size of its own whose end is in the fragmentainer (endFragmentainer),
    // the walk goes on from the end of the block container, without the break points in its content.
    auto parallelFlowEndIndex = [&] -> std::optional<size_t> {
        auto parallelFlowBreak = std::exchange(m_parallelFlowBreak, std::nullopt);
        if (!parallelFlowBreak)
            return std::nullopt;
        CheckedRef blockContainer = parallelFlowBreak->blockContainer;
        auto index = parallelFlowBreak->blockItemIndex;
        while (blockItems[index].type() != BlockItem::Type::BlockContainerEnd || &blockItems[index].renderer() != blockContainer.ptr())
            ++index;
        while (!blockContainerBreakPoints.isEmpty() && blockContainerBreakPoints.last().box.ptr() != blockContainer.ptr())
            blockContainerBreakPoints.removeLast();
        auto blockContainerStartIndex = blockContainerBreakPoints.isEmpty() ? 0 : blockContainerBreakPoints.last().index;
        if (lastAllowedBreakPoint && lastAllowedBreakPoint->index > blockContainerStartIndex)
            lastAllowedBreakPoint = std::nullopt;
        return index;
    };
    auto breakBefore = [&](BreakPoint&& breakPoint, bool isForced) -> std::optional<size_t> {
        if (!isForced) {
            if (auto propagatedIndex = propagatedBreakPointIndex(breakPoint)) {
                breakPoint = WTF::move(blockContainerBreakPoints[*propagatedIndex]);
                blockContainerBreakPoints.shrink(*propagatedIndex);
            }
            if (isBlockLevelBoxStart(breakPoint.index) && avoidsBreakBefore(breakPoint.box, m_fragmentainer->breakType()) && lastAllowedBreakPoint)
                breakPoint = *std::exchange(lastAllowedBreakPoint, std::nullopt);
        }
        auto index = breakPoint.index;
        goBackTo(breakPoint);
        endFragmentainer(index, isForced, result);
        if (auto endIndex = parallelFlowEndIndex())
            return endIndex;
        if (!m_blockLevelBoxOutsideStateCount)
            result.isBreakBeforeContent = !m_incomingBreakToken && !index;
        return std::nullopt;
    };
    // A box below the end of the fragmentainer goes to the next one, also with no content before it when its block-start margins cross the end:
    // they adjoin the break, and are truncated in the next one (css-break-3 §5.2).
    auto isBelowFragmentainerEnd = [](BreakPoint& breakPoint, LayoutUnit logicalTop, LayoutUnit blockSize) {
        return logicalTop >= blockSize && (breakPoint.fragmentainerHadContent || breakPoint.blockLayoutState.marginCollapse().logicalTop() < blockSize);
    };
    // The border box of the box last added to the result, in the root's block coordinates.
    auto lastBoxLogicalTopAndBottom = [&] {
        auto& geometry = result.boxes.last().geometry;
        auto logicalTop = m_blockLayoutState.containingBlockStates().last().borderBoxLogicalTop.value_or(0_lu) + BoxGeometry::borderBoxTop(geometry);
        return std::pair { logicalTop, logicalTop + geometry.borderBoxHeight() };
    };

    for (size_t index = startIndex; index < endIndex.value_or(blockItems.size()); ++index) {
        auto& blockItem = blockItems[index];
        CheckedRef box = blockItem.renderer();
        // The content of a list item with an outside marker may hold the marker's first formatted line, also inside a box laid out on its own.
        auto listItemsWithOutsideMarkerScope = ListItemOutsideMarkerScope { root().view().frameView().layoutContext(), LayoutIntegration::BlockIntegrationUtils::listItemsWithOutsideMarker(m_blockLayoutState.containingBlockStates()) };
        // The states of the block containers below the root around the block item, the one it ends included.
        auto containingBlockStates = m_blockLayoutState.containingBlockStates().span().subspan(1);
        // The multi-column line ends there, unless floats that went to the next column or continue there, or content past the end of this one,
        // take it on into the next column. The margins after a spanner stay, like those at the start of a block formatting context root.
        if (blockItem.type() == BlockItem::Type::ColumnSpannerPlaceholder) {
            auto breakPoint = breakPointAt(box, index);
            auto multiColumnLineLogicalBottom = placeColumnSpannerPlaceholder(box, result);
            if (!m_pushedFloats.isEmpty() || hasFloatsContinuingInNextFragmentainer() || (breakPoint.fragmentainerHadContent && multiColumnLineLogicalBottom > fragmentainerEndForContent())) {
                if (auto endIndex = breakBefore(WTF::move(breakPoint), false)) {
                    index = *endIndex - 1;
                    continue;
                }
                return;
            }
            auto& breakToken = endFragmentainer(index + 1, true, result, multiColumnLineLogicalBottom);
            breakToken.columnSpannerPlaceholder = box.ptr();
            if (m_blockLevelBoxOutsideStateCount)
                m_columnSpannerBreakInBlockLevelBox = ColumnSpannerBreak { box, multiColumnLineLogicalBottom };
            // The content overflowing block containers with a block size of their own goes on in more columns of the column set past its last
            // one, where it is in the strip of the columns, not after the spanner (RenderMultiColumnSet::columnIndexAtOffset).
            if (m_fragmentainer->blockSize && !breakToken.parallelFlows.isEmpty()) {
                auto parallelFlowsBreakToken = makeUnique<BlockBreakToken>(BlockBreakToken { blockItems.size(), { }, { }, false, { }, false });
                parallelFlowsBreakToken->parallelFlows = std::exchange(breakToken.parallelFlows, { });
                parallelFlowsBreakToken->hasOnlyParallelFlows = true;
                breakToken.parallelFlowsPastLastColumn = WTF::move(parallelFlowsBreakToken);
            }
            ASSERT(!m_parallelFlowBreak);
            return;
        }
        // A block-level box after the clamp point is not laid out, nor anything in it, also in fragmented content, and neither are the floats among
        // them, which the inline formatting context hides in inline content (LineClampUpdater::skipLayoutForForcedHidden).
        auto startsBoxOrFloat = isBlockLevelBoxStart(index) || blockItem.type() == BlockItem::Type::Float;
        if (startsBoxOrFloat && isAfterClampPoint()) {
            result.invisibleBoxes.append(box);
            if (blockItem.type() == BlockItem::Type::BlockContainerStart)
                index = blockContainerEndIndex(index);
            continue;
        }
        // A box an earlier clamp point hid is visible again.
        if (startsBoxOrFloat && box->isForceHiddenByLineClamp())
            LayoutIntegration::BlockIntegrationUtils::showBoxHiddenByLineClamp(box);
        if (m_fragmentainer && (blockItem.type() == BlockItem::Type::BlockContainerStart || blockItem.type() == BlockItem::Type::IndependentFormattingContextRoot) && breaksInside(containingBlockStates)) {
            // A box that clears floats that went to the next fragmentainer goes there too, below them, but not one that clears only the other
            // side (CSS 2.2 §9.5.2).
            // Not where no content took block size in the fragmentainer yet, zero-height boxes included, like in the render tree (the next page
            // after the top of a page is that page).
            auto isForcedBreak = m_fragmentainerHasContent && m_fragmentainer->appliesForcedBreaks && hasForcedBreakBefore(box, m_fragmentainer->breakType())
                && m_blockLayoutState.marginCollapse().logicalTop() > -m_fragmentainer->rootBlockOffset;
            auto clearsPushedFloat = [&] {
                auto clear = box->usedStyle().clear();
                return m_pushedFloats.containsIf([&](auto& pushedFloat) {
                    return clear == UsedClear::Both || (clear == UsedClear::Left) == (pushedFloat.box->usedStyle().floating() == UsedFloat::Left);
                });
            };
            if (isForcedBreak || (box->usedStyle().clear() != UsedClear::None && clearsPushedFloat())) {
                if (auto endIndex = breakBefore(breakPointAt(box, index), isForcedBreak)) {
                    index = *endIndex - 1;
                    continue;
                }
                return;
            }
            auto breakPoint = breakPointAt(box, index);
            if (m_fragmentainerHasContent && !propagatedBreakPointIndex(breakPoint) && !avoidsBreakBefore(box, m_fragmentainer->breakType()))
                lastAllowedBreakPoint = breakPoint;
            if (blockItem.type() == BlockItem::Type::BlockContainerStart) {
                blockContainerBreakPoints.append(WTF::move(breakPoint));
                handleBlockContainerStart(box);
                // Its block-start border and padding separate the margins inside it from the break.
                if (m_blockLayoutState.containingBlockStates().last().geometry.borderAndPaddingBefore())
                    m_marginsAdjoinUnforcedBreak = false;
                continue;
            }
            auto* resumedRoot = m_openBlockFormattingContextRootToResume;
            auto rootContentBreak = handleIndependentFormattingContextRoot(box, result);
            // The extra space of the block step of the root goes to the next fragmentainer with it.
            auto breakBeforeRoot = [&, blockStepExtraSpace = std::exchange(m_rootBlockStepExtraSpace, std::nullopt)](BreakPoint&& breakPoint) {
                if (blockStepExtraSpace)
                    m_blockStepExtraSpaceAtBreak = std::pair { index, *blockStepExtraSpace };
                auto endIndex = breakBefore(WTF::move(breakPoint), false);
                m_blockStepExtraSpaceAtBreak = std::nullopt;
                return endIndex;
            };
            handleBlockLevelBoxEnd(box);
            auto [logicalTop, logicalBottom] = lastBoxLogicalTopAndBottom();
            auto blockSize = fragmentainerEndForContent();
            if (rootContentBreak) {
                // A block formatting context root whose content breaks goes to the next fragmentainer when none of its content fits below
                // the content before it, and otherwise breaks inside like a block container, when its content does, or when it crosses the
                // end of the fragmentainer (css-break-3 §4.1).
                if (isBelowFragmentainerEnd(breakPoint, logicalTop, blockSize) || (breakPoint.fragmentainerHadContent && rootContentBreak->isBreakBeforeContent)) {
                    if (auto endIndex = breakBeforeRoot(WTF::move(breakPoint))) {
                        index = *endIndex - 1;
                        continue;
                    }
                    return;
                }
                auto& geometry = result.boxes.last().geometry;
                auto& contentBreakToken = rootContentBreak->breakToken;
                // Only the content overflowing block containers with a block size of their own in it goes on past the end of the fragmentainer:
                // the root ends where its content does, and that content is a flow parallel to the content after the root (css-break-3 §2.1).
                if (contentBreakToken && contentBreakToken->hasOnlyParallelFlows) {
                    addParallelFlowOfRoot(box, index, geometry, logicalTop, WTF::move(*contentBreakToken));
                    contentBreakToken = std::nullopt;
                }
                // Not when only its block-end border and padding, and the space of its scrollbar there, are left, which overflow the fragmentainer.
                if (contentBreakToken || (logicalBottom > blockSize && logicalTop < blockSize && logicalBottom - geometry.borderAfter() - geometry.paddingAfter() - geometry.verticalSpaceForScrollbar() > logicalTop)) {
                    auto fragmentainerEnd = contentBreakToken ? logicalTop + rootContentBreak->fragmentainerBlockSize : blockSize;
                    auto openRoot = BlockBreakToken::OpenBlockFormattingContextRoot { consumedBlockSizeThrough(resumedRoot ? std::optional { resumedRoot->consumedBlockSize } : std::nullopt, geometry.borderAndPaddingBefore(), fragmentainerEnd - logicalTop), geometry, { }, { } };
                    auto isForced = contentBreakToken && contentBreakToken->isForced;
                    openRoot.lineClamp = rootContentBreak->lineClamp;
                    if (contentBreakToken)
                        openRoot.contentBreakToken = makeUnique<BlockBreakToken>(WTF::move(*contentBreakToken));
                    else {
                        // Its content continues below the rest of its block-start border and padding.
                        auto contentLogicalTop = logicalTop + (resumedRoot ? resumedRoot->consumedBlockSize.borderAndPaddingBeforeLeft() : geometry.borderAndPaddingBefore());
                        auto contentLogicalBottom = contentLogicalTop + result.boxes.last().intrinsicContentBlockSize;
                        openRoot.overflowingContentBlockSize = std::max(0_lu, contentLogicalBottom - std::max(blockSize, contentLogicalTop));
                    }
                    sliceAtFragmentainerEnd(geometry, fragmentainerEnd - logicalTop);
                    endFragmentainer(index, isForced, result, fragmentainerEnd).openBlockFormattingContextRoot = WTF::move(openRoot);
                    if (auto endIndex = parallelFlowEndIndex()) {
                        index = *endIndex - 1;
                        continue;
                    }
                    return;
                }
                m_fragmentainerHasContent = true;
                m_marginsAdjoinUnforcedBreak = false;
                continue;
            }
            // A box whose content the render tree broke across the pages crosses their ends where it is, and the content after it goes below it,
            // unless its first lines do not fit below the content before it, for which the render tree gives it a pagination strut that takes it
            // to the next fragmentainer.
            if (breaksContentThroughRenderTree(box) && logicalTop < blockSize) {
                if (CheckedPtr block = dynamicDowncast<RenderBlock>(box); block && block->paginationStrut() && breakPoint.fragmentainerHadContent) {
                    if (auto endIndex = breakBeforeRoot(WTF::move(breakPoint))) {
                        index = *endIndex - 1;
                        continue;
                    }
                    return;
                }
                m_fragmentainerHasContent = true;
                m_marginsAdjoinUnforcedBreak = false;
                continue;
            }
            // Content that does not fit goes to the next fragmentainer, unless it is taller than one, but not monolithic content in a column,
            // which overflows the next one less from its start, and paints whole there (css-break-3 §4.4, paintsColumnsFromFragments).
            // A flex container that moves like content that cannot be split does not make balanced columns as tall as it is, which only such
            // content does.
            if (box->type() != RenderObject::Type::FlexibleBox || isUnsplittableForPagination(box, m_fragmentainer->breakType()))
                addUnbreakableBlockSize(logicalBottom - logicalTop);
            if (isBelowFragmentainerEnd(breakPoint, logicalTop, blockSize) || (breakPoint.fragmentainerHadContent && logicalBottom > blockSize && (logicalBottom - logicalTop <= m_fragmentainer->wholeBlockSize() || paintsMonolithicOverflow(box)))) {
                addSpaceShortage(logicalBottom - blockSize);
                if (auto endIndex = breakBeforeRoot(WTF::move(breakPoint))) {
                    index = *endIndex - 1;
                    continue;
                }
                return;
            }
            // A block formatting context root that only avoids breaks inside it is laid out again breaking inside, like a block container,
            // when it does not fit where it starts.
            if (logicalBottom > blockSize && (hasFragmentableContent(box) || (hasContentFragmentedByRenderTree(box, m_fragmentainer) && !breaksContentThroughRenderTree(box)))) {
                m_unsplittableBoxesLaidOutWithBreaks.append(box);
                goBackTo(breakPoint);
                // The loop moves on to the box again.
                --index;
                continue;
            }
            if (logicalTop < blockSize && logicalBottom > blockSize && paintsMonolithicOverflow(box)) {
                m_contentEndsWithMonolithicOverflow = true;
                result.boxesPastFragmentainerEnd.append(box);
            }
            addSlicedMonolithicOverflow(box, logicalTop, logicalBottom, blockSize);
            m_fragmentainerHasContent = true;
            m_marginsAdjoinUnforcedBreak = false;
            continue;
        }
        if (m_fragmentainer && blockItem.type() == BlockItem::Type::BlockContainerEnd && breaksInside(containingBlockStates.first(containingBlockStates.size() - 1))) {
            auto endBreakPoint = breakPointAt(box, index);
            auto startBreakPoint = !blockContainerBreakPoints.isEmpty() && blockContainerBreakPoints.last().box.ptr() == box.ptr() ? std::optional { blockContainerBreakPoints.takeLast() } : std::nullopt;
            auto isUnsplittable = !breaksInside(containingBlockStates.last(1));
            handleBlockContainerEnd(box, result);
            handleBlockLevelBoxEnd(box);
            auto [logicalTop, logicalBottom] = lastBoxLogicalTopAndBottom();
            auto blockSize = fragmentainerEndForContent();
            if (isUnsplittable)
                addUnbreakableBlockSize(logicalBottom - logicalTop);
            auto canBreakBefore = startBreakPoint && startBreakPoint->fragmentainerHadContent;
            if ((startBreakPoint && isBelowFragmentainerEnd(*startBreakPoint, logicalTop, blockSize)) || (canBreakBefore && logicalBottom > blockSize && isUnsplittable && (logicalBottom - logicalTop <= m_fragmentainer->wholeBlockSize() || paintsMonolithicOverflow(box)))) {
                addSpaceShortage(logicalBottom - blockSize);
                if (auto endIndex = breakBefore(WTF::move(*startBreakPoint), false)) {
                    index = *endIndex - 1;
                    continue;
                }
                return;
            }
            // Not one with size containment, which is monolithic (css-contain-2 §3.2): it has no possible break points (css-break-3 §4.1).
            if (logicalBottom > blockSize && isUnsplittable && startBreakPoint && !box->isUnsplittableForPagination()) {
                m_unsplittableBoxesLaidOutWithBreaks.append(box);
                auto startIndex = startBreakPoint->index;
                goBackTo(*startBreakPoint);
                // The loop moves on to the block container's start.
                index = startIndex - 1;
                continue;
            }
            // A box that crosses the end of the fragmentainer breaks inside: its fragment fills the rest of it, and the rest of the box continues
            // in the next one (css-break-3 §4.1), also when only its block-end padding and border cross the end, which the break slices, but not
            // when they are all of the box that is left, which overflow the fragmentainer.
            auto& geometry = result.boxes.last().geometry;
            auto contentBoxLogicalBottom = logicalBottom - geometry.borderAndPaddingAfter();
            // One that clones them breaks only inside its content box, whose fragments have them all, while it has content left.
            auto breakableLogicalTop = box->style().boxDecorationBreak() == BoxDecorationBreak::Clone ? logicalTop + geometry.borderAndPaddingBefore() : logicalTop;
            // Not one whose content box ends past the end of the fragmentainer only because monolithic content at its start overflows it: the box
            // ends with it, and the content after it goes to the next one.
            auto contentOverflowsFragmentainer = m_contentEndsWithMonolithicOverflow && contentBoxLogicalBottom > blockSize && !hasBlockSizeOfItsOwn(box) && geometry.contentBoxHeight() <= result.boxes.last().intrinsicContentBlockSize;
            // Nor one that clones them and ends inside monolithic content that overflows the page, which the pages slice with it, like the
            // render tree, which slices both.
            auto endsInSlicedMonolithicOverflow = box->style().boxDecorationBreak() == BoxDecorationBreak::Clone && m_slicedMonolithicOverflowLogicalBottom && logicalBottom <= *m_slicedMonolithicOverflowLogicalBottom;
            if (logicalBottom > blockSize && logicalTop < blockSize && contentBoxLogicalBottom > breakableLogicalTop && !isUnsplittable && !contentOverflowsFragmentainer && !endsInSlicedMonolithicOverflow) {
                addSpaceShortage(logicalBottom - blockSize);
                goBackTo(endBreakPoint);
                endFragmentainer(index, false, result, { }, contentBoxLogicalBottom);
                if (auto endIndex = parallelFlowEndIndex()) {
                    index = *endIndex - 1;
                    continue;
                }
                return;
            }
            if (logicalTop < blockSize && logicalBottom > blockSize && ((isUnsplittable && paintsMonolithicOverflow(box)) || contentOverflowsFragmentainer)) {
                m_contentEndsWithMonolithicOverflow = true;
                result.boxesPastFragmentainerEnd.append(box);
            }
            addSlicedMonolithicOverflow(box, logicalTop, logicalBottom, blockSize);
            if (logicalBottom > logicalTop)
                m_fragmentainerHasContent = true;
            m_marginsAdjoinUnforcedBreak = m_marginsAdjoinUnforcedBreak && logicalBottom <= logicalTop;
            continue;
        }
        if (m_fragmentainer && blockItem.type() == BlockItem::Type::InlineContent) {
            auto breakPoint = breakPointAt(box, index);
            auto* resumedInlineBreakToken = m_inlineBreakTokenToResume;
            // The lines may go to the next fragmentainer with their block container to keep orphans and widows, when rule 1 allows a break
            // before it, or before a box before it (css-break-3 §4.4).
            auto propagatedIndex = propagatedBreakPointIndex(breakPoint);
            auto isBreakBeforeAllowed = !resumedInlineBreakToken && propagatedIndex && (!avoidsBreakBefore(blockContainerBreakPoints[*propagatedIndex].box, m_fragmentainer->breakType()) || lastAllowedBreakPoint);
            auto inlineContentBreak = handleInlineContent(box, result, isBreakBeforeAllowed);
            auto isForcedBreak = std::exchange(m_forcedBreakAfterBlockLevelBox, false);
            if (auto columnSpannerBreak = std::exchange(m_columnSpannerBreakInBlockLevelBox, std::nullopt)) {
                endMultiColumnLineInInlineContent(*columnSpannerBreak, WTF::move(inlineContentBreak), index, result);
                return;
            }
            if (!inlineContentBreak)
                continue;
            if (inlineContentBreak->breaksInside) {
                auto& breakToken = endFragmentainer(index, isForcedBreak, result);
                breakToken.inlineBreakToken = WTF::move(inlineContentBreak->breakToken);
                breakToken.blockLevelBoxBreakToken = WTF::move(inlineContentBreak->blockLevelBoxBreakToken);
            } else if (!resumedInlineBreakToken) {
                // A first line that does not fit takes the block container with it, like a first box.
                if (auto endIndex = breakBefore(WTF::move(breakPoint), false)) {
                    index = *endIndex - 1;
                    continue;
                }
                return;
            } else {
                // The block-level box a break was in has content at the start of the fragmentainer, which stays.
                ASSERT(!resumedInlineBreakToken->continuesBlockContent);
                goBackTo(breakPoint);
                endFragmentainer(index, false, result).inlineBreakToken = *resumedInlineBreakToken;
            }
            if (auto endIndex = parallelFlowEndIndex()) {
                index = *endIndex - 1;
                continue;
            }
            return;
        }
        switch (blockItem.type()) {
        case BlockItem::Type::BlockContainerStart:
            if (startsLineClamp(box) && !isLaidOutWithoutLineClamp(box))
                clampedContents.append({ box, index, m_blockLayoutState, result.boxes.size(), result.outOfFlowBoxes.size(), result.invisibleBoxes.size() });
            handleBlockContainerStart(box);
            break;
        case BlockItem::Type::BlockContainerEnd:
            if (!clampedContents.isEmpty() && clampedContents.last().blockContainer.ptr() == box.ptr()) {
                auto clampedContent = clampedContents.takeLast();
                if (LineClampUpdater::contentFitsWithinMaximumLines(downcast<RenderBlockFlow>(box))) {
                    m_blockLayoutState = WTF::move(clampedContent.blockLayoutState);
                    result.boxes.shrink(clampedContent.boxCount);
                    result.outOfFlowBoxes.shrink(clampedContent.outOfFlowBoxCount);
                    result.invisibleBoxes.shrink(clampedContent.invisibleBoxCount);
                    m_blockContainersLaidOutWithoutLineClamp.append(box);
                    // The loop moves on to the block container's start.
                    index = clampedContent.startIndex - 1;
                    continue;
                }
            }
            handleBlockContainerEnd(box, result);
            handleBlockLevelBoxEnd(box);
            break;
        case BlockItem::Type::InlineContent:
            handleInlineContent(box, result);
            break;
        case BlockItem::Type::IndependentFormattingContextRoot:
            handleIndependentFormattingContextRoot(box, result);
            handleBlockLevelBoxEnd(box);
            break;
        case BlockItem::Type::Float:
            handleFloat(box, result);
            break;
        case BlockItem::Type::OutOfFlowBox:
            handleOutOfFlowBox(box, result);
            break;
        case BlockItem::Type::ColumnSpannerPlaceholder:
            ASSERT_NOT_REACHED();
            break;
        }
    }
}

// max-lines gives the content of a block container a line-clamp budget of its own, which -webkit-line-clamp on a block container does not,
// and nor does max-lines in the content of a -webkit-box with -webkit-line-clamp, where only a line-clamp container, an independent formatting
// context the block formatting context does not lay out, clamps (LineClampUpdater).
bool BlockFormattingContext::startsLineClamp(const RenderBox& blockContainer) const
{
    CheckedRef style = blockContainer.style();
    if (auto lineClamp = m_blockLayoutState.lineClamp(); lineClamp && lineClamp->isLegacy)
        return false;
    return !style->maxLines().isAuto() && style->overflowContinue() != OverflowContinue::WebkitLegacy;
}

// Not a multi-column container, whose lines are in its columns, which max-lines does not clamp, and where continue: collapse behaves as normal
// (css-overflow-4 §5.2, §5.3). Nor does continue: discard keep its overflow columns from being rendered, like in the render tree
// (RenderBlockFlow::establishesLineClampContainer), unlike what the spec has it do (css-overflow-4 §5.3.2).
bool BlockFormattingContext::clampsContentOfRoot(const RenderBlockFlow& root)
{
    CheckedRef style = root.style();
    if (LineClampUpdater::isAutoLineClampRoot(root))
        return true;
    return !style->maxLines().isAuto() && style->overflowContinue() != OverflowContinue::WebkitLegacy && !root.multiColumnFlow();
}

// max-lines gives the content of a block formatting context root a line-clamp budget of its own, but not to a multi-column container, nor in
// the content of a -webkit-box with -webkit-line-clamp, where only a line-clamp container clamps its lines, which the -webkit-box does not
// count then (css-overflow-4 §5.2, LineClampUpdater). Its content takes its lines off the budget as it gets laid out, so none of it can be kept
// from before.
bool BlockFormattingContext::startsLineClampOfRootContent(const RenderBlockFlow& root, BlockLayoutState& contentBlockLayoutState) const
{
    auto isInLegacyLineClamp = m_blockLayoutState.lineClamp() && m_blockLayoutState.lineClamp()->isLegacy;
    if (!clampsContentOfRoot(root) || (isInLegacyLineClamp && !LineClampUpdater::shouldDiscardOverflow(root)))
        return false;
    // Until the content gives line-clamp: auto its clamp point, it is laid out as before the clamp point, as if text-wrap-style were stable.
    if (LineClampUpdater::isAutoLineClampRoot(root)) {
        contentBlockLayoutState.setLineClamp(BlockLayoutState::LineClamp { std::numeric_limits<size_t>::max(), true, false, true, false, LineClampUpdater::hasTextBoxTrimEnd(root) });
        return true;
    }
    contentBlockLayoutState.setLineClamp(BlockLayoutState::LineClamp { static_cast<size_t>(root.style().maxLines().tryValue()->value), LineClampUpdater::shouldDiscardOverflow(root), false, false, false, LineClampUpdater::hasTextBoxTrimEnd(root) });
    return true;
}

// The content of a root that clamps its lines, laid out again without the budget when it fits in them, or with line-clamp: auto, at each possible
// clamp point from the last one on until it fits its block size limit, and laid out again as if text-wrap-style were not stable when it
// constrained the wrapping of lines that all fit, which can make it taller, from where the content starts in the root's border box, all of its
// inline content again each time (css-overflow-4 §5.2). The initial block layout state it is laid out from again is the one of the last layout.
BlockLayoutResult BlockFormattingContext::layoutContentOfRootWithItsLineClamp(const RenderBlockFlow& root, BlockLayoutState& blockLayoutState, BlockLayoutState& initialBlockLayoutState, LayoutUnit borderAndPaddingBefore, NOESCAPE const Function<BlockLayoutResult()>& layoutContent)
{
    auto result = layoutContent();
    auto layoutContentAgain = [&](std::optional<BlockLayoutState::LineClamp> lineClamp, const RenderBox* clampAfterBox) {
        for (CheckedRef blockContainer : descendantsOfType<RenderBlockFlow>(root)) {
            if (blockContainer->childrenInline())
                integrationUtils().layOutInlineContentAgain(blockContainer);
        }
        initialBlockLayoutState.setLineClamp(lineClamp);
        initialBlockLayoutState.setClampAfterBox(clampAfterBox);
        blockLayoutState = initialBlockLayoutState;
        result = layoutContent();
    };
    if (!LineClampUpdater::isAutoLineClampRoot(root)) {
        if (LineClampUpdater::contentFitsWithinMaximumLines(root))
            layoutContentAgain({ }, nullptr);
        return result;
    }
    auto lineClamp = *initialBlockLayoutState.lineClamp();
    auto clampAtAutoClampPointIfNeeded = [&] {
        // Where the boxes are in the layout the renderers do not have yet.
        auto clampPoints = LineClampUpdater::autoClampPoints(root, borderAndPaddingBefore + result.intrinsicContentBlockSize, [&](const RenderBox& box) {
            for (auto& resultBox : result.boxes) {
                if (resultBox.renderer.ptr() == &box)
                    return std::pair { BoxGeometry::borderBoxTop(resultBox.geometry), resultBox.geometry.borderBoxHeight() };
            }
            return std::pair { box.logicalTop(), box.logicalHeight() };
        });
        if (clampPoints.isEmpty())
            return false;
        // Laid out clamped, block-end margins may still take the root past the block size limit, where the clamp point is the previous one.
        do {
            WTF::switchOn(clampPoints.takeLast(), [&](size_t maximumLines) {
                layoutContentAgain(BlockLayoutState::LineClamp { maximumLines, lineClamp.shouldDiscardOverflow, false, false, false, lineClamp.shouldTrimEndAtClampPoint }, nullptr);
            }, [&](const CheckedRef<const RenderBox>& clampAfterBox) {
                layoutContentAgain(BlockLayoutState::LineClamp { std::numeric_limits<size_t>::max(), lineClamp.shouldDiscardOverflow, false, false, false, lineClamp.shouldTrimEndAtClampPoint }, clampAfterBox.ptr());
            });
        } while (!clampPoints.isEmpty() && !LineClampUpdater::fitsAutoClampBlockSizeLimit(root, borderAndPaddingBefore + result.intrinsicContentBlockSize));
        return true;
    };
    if (!clampAtAutoClampPointIfNeeded() && blockLayoutState.lineClamp() && blockLayoutState.lineClamp()->hasConstrainedTextWrapContent) {
        lineClamp.isStableTextWrap = false;
        lineClamp.hasConstrainedTextWrapContent = false;
        layoutContentAgain(lineClamp, nullptr);
        clampAtAutoClampPointIfNeeded();
    }
    return result;
}

bool BlockFormattingContext::isLaidOutWithoutLineClamp(const RenderBox& blockContainer) const
{
    return m_blockContainersLaidOutWithoutLineClamp.containsIf([&](auto& laidOutBlockContainer) {
        return laidOutBlockContainer.ptr() == &blockContainer;
    });
}

// Until the block container's end, where the lines of its inline content come off the budget around it, unless its content fit in its own
// budget and was laid out again without it (LineClampUpdater::resetLineClamp).
void BlockFormattingContext::startLineClamp(const RenderBox& blockContainer)
{
    if (!startsLineClamp(blockContainer))
        return;
    m_blockLayoutState.lineClampsToRestore().append({ blockContainer, m_blockLayoutState.lineClamp(), m_blockLayoutState.clampAfterBox() });
    m_blockLayoutState.setClampAfterBox(nullptr);
    if (isLaidOutWithoutLineClamp(blockContainer)) {
        m_blockLayoutState.setLineClamp({ });
        ++m_lineClampContainersLaidOutAgainCount;
        return;
    }
    auto maximumLines = static_cast<size_t>(blockContainer.style().maxLines().tryValue()->value);
    CheckedRef block = downcast<RenderBlock>(blockContainer);
    m_blockLayoutState.setLineClamp(BlockLayoutState::LineClamp { maximumLines, LineClampUpdater::shouldDiscardOverflow(block), false, false, false, LineClampUpdater::hasTextBoxTrimEnd(block) });
}

void BlockFormattingContext::endLineClamp(const RenderBox& blockContainer)
{
    auto& lineClampsToRestore = m_blockLayoutState.lineClampsToRestore();
    if (lineClampsToRestore.isEmpty() || lineClampsToRestore.last().blockContainer.ptr() != &blockContainer)
        return;
    auto lineClampToRestore = lineClampsToRestore.takeLast();
    auto lineClamp = lineClampToRestore.lineClamp;
    if (isLaidOutWithoutLineClamp(blockContainer)) {
        ASSERT(m_lineClampContainersLaidOutAgainCount);
        --m_lineClampContainersLaidOutAgainCount;
    } else if (lineClamp) {
        CheckedRef blockFlow = downcast<RenderBlockFlow>(blockContainer);
        auto lineCount = blockFlow->childrenInline() ? static_cast<size_t>(blockFlow->lineCount()) : 0;
        lineClamp->maximumLines -= std::min(lineClamp->maximumLines, lineCount);
        if (auto contentLineClamp = m_blockLayoutState.lineClamp())
            lineClamp->hasConstrainedTextWrapContent |= contentLineClamp->hasConstrainedTextWrapContent;
    }
    m_blockLayoutState.setLineClamp(lineClamp);
    m_blockLayoutState.setClampAfterBox(lineClampToRestore.clampAfterBox.get());
}

// "Any in-flow or floating boxes that follow the clamp point in the box tree" are invisible boxes (css-overflow-4 §5.3.1): the content before
// them took all the lines of the line-clamp budget.
bool BlockFormattingContext::isAfterClampPoint() const
{
    auto lineClamp = m_blockLayoutState.lineClamp();
    return lineClamp && lineClamp->shouldDiscardOverflow && !lineClamp->maximumLines;
}

// The clamp point may be right after a block-level box, which no line box precedes (LineClampUpdater::autoClampPoints).
void BlockFormattingContext::handleBlockLevelBoxEnd(const RenderBox& box)
{
    if (m_blockLayoutState.clampAfterBox() != &box)
        return;
    auto lineClamp = *m_blockLayoutState.lineClamp();
    m_blockLayoutState.setLineClamp(BlockLayoutState::LineClamp { 0, lineClamp.shouldDiscardOverflow, false, false, false, lineClamp.shouldTrimEndAtClampPoint });
    m_blockLayoutState.setClampAfterBox(nullptr);
}

// The root's floats for placing a float or a box with clear, whose inline-start and inline-end values resolve against the inline direction of
// its containing block (UsedStyle::floating), which the floating context takes from its root (FloatingContext::isStartPositioned). Positions
// stay in the root's coordinates.
FloatingContext BlockFormattingContext::floatingContextForSidesOf(const RenderBox& box, const PlacedFloats& floats) const
{
    CheckedRef containingBlock = *box.containingBlock();
    return { containingBlock->layoutBox(), floats, { }, m_blockLayoutState.containingBlockStates().first().geometry.borderBoxWidth() };
}

// Before its block-start margin joins the adjoining margins: clearance is decided once the margins give the block container its top, its
// hypothetical position (CSS 2.2 §9.5.2).
std::optional<ContainingBlockState::Clearance> BlockFormattingContext::clearanceAtBlockStart(const RenderBox& blockContainer) const
{
    auto* placedFloats = m_blockLayoutState.placedFloats();
    if (!blockContainer.layoutBox().hasFloatClear() || !placedFloats || placedFloats->isEmpty())
        return { };
    // The floats waiting for their block container's top are where that top would be now, and go with it.
    auto& pendingFloats = m_blockLayoutState.pendingFloats();
    auto blockEndOfFloatsToClear = [&](NOESCAPE const Function<bool(const PlacedFloats::Item&)>& includesFloat) -> std::optional<LayoutUnit> {
        auto floats = PlacedFloats { root().layoutBox() };
        for (auto& floatItem : placedFloats->list()) {
            if (includesFloat(floatItem))
                floats.add(floatItem);
        }
        if (floats.isEmpty())
            return { };
        if (auto blockEnd = floatingContextForSidesOf(blockContainer, floats).blockEndOfFloatsToClear(blockContainer.layoutBox()))
            return blockEnd->value();
        return { };
    };
    auto isPending = [&](auto& floatItem) {
        return pendingFloats.containsIf([&](auto& pending) {
            return pending.floatBoxes.containsIf([&](auto& floatBox) {
                return floatBox.ptr() == floatItem.layoutBoxIfExists();
            });
        });
    };
    auto clearance = ContainingBlockState::Clearance { .marginsBeforeLogicalBottom = m_blockLayoutState.marginCollapse().collapsedLogicalBottomAtContent() };
    if (auto floatsLogicalBottom = blockEndOfFloatsToClear([&](auto& floatItem) { return !isPending(floatItem); }))
        clearance.floatsLogicalBottom = *floatsLogicalBottom;
    for (auto& pending : pendingFloats) {
        auto pendingFloatsLogicalBottom = blockEndOfFloatsToClear([&](auto& floatItem) {
            return pending.floatBoxes.containsIf([&](auto& floatBox) {
                return floatBox.ptr() == floatItem.layoutBoxIfExists();
            });
        });
        if (pendingFloatsLogicalBottom)
            clearance.pendingFloats.append({ pending.blockContainer, *pendingFloatsLogicalBottom - pending.provisionalBorderBoxLogicalTop });
    }
    if (clearance.floatsLogicalBottom == LayoutUnit::min() && clearance.pendingFloats.isEmpty())
        return { };
    return clearance;
}

void BlockFormattingContext::handleBlockContainerStart(const RenderBox& blockContainer)
{
    LayoutIntegration::BlockIntegrationUtils::invalidateContentInlineSizesBeforeLayout(blockContainer, m_blockLayoutState.containingBlockStates().last().relayoutChildren);
    auto clearance = clearanceAtBlockStart(blockContainer);
    auto blockContainerState = containingBlockStateAtBlockStart(blockContainer);
    // The descendants marked for a new basis lose the intrinsic inline sizes that depend on it (through aspect ratios), which the inline
    // size may come from (RenderBlockFlow::layoutBlock marks them before it computes the width).
    if (LayoutIntegration::BlockIntegrationUtils::markPercentageHeightDescendantsForLayout(downcast<RenderBlockFlow>(blockContainer), blockContainerState.contentBoxBlockSize))
        blockContainerState = containingBlockStateAtBlockStart(blockContainer);
    m_blockLayoutState.marginCollapse().startBlockContainer(blockContainerState, m_blockLayoutState.containingBlockStates().last(), blockContainerState.geometry.marginBefore());
    blockContainerState.clearance = clearance;
    layoutOutsideMarker(blockContainer, blockContainerState);
    // The line of its own the marker of a list item gets in quirks mode is room above its block children that its block size includes, like
    // block-start padding (RenderListItem::layoutExcludedChildren).
    if (auto ownLineBlockSize = LayoutIntegration::BlockIntegrationUtils::outsideListMarkerOwnLineBlockSize(blockContainer)) {
        auto& geometry = blockContainerState.geometry;
        geometry.setVerticalPadding({ geometry.paddingBefore() + ownLineBlockSize, geometry.paddingAfter() });
        blockContainerState.borderAndPaddingBefore += ownLineBlockSize;
    }
    if (blockContainerState.geometry.borderAndPaddingBefore())
        resolveBorderBoxLogicalTops(blockContainerState);
    startTextBoxTrim(downcast<RenderBlockFlow>(blockContainer), blockContainerState);
    startLineClamp(blockContainer);
    // Trim-end on the line-clamp container or on a block between it and this one applies to the last line before the clamp point, which may be
    // in this block, unless block-end padding or border is in between (css-inline-3 §6.2, LineClampUpdater).
    if (auto lineClamp = m_blockLayoutState.lineClamp(); lineClamp && !lineClamp->isLegacy) {
        blockContainerState.trimsEndAtClampPointToRestore = lineClamp->shouldTrimEndAtClampPoint;
        lineClamp->shouldTrimEndAtClampPoint = LineClampUpdater::shouldTrimEndAtClampPoint(downcast<RenderBlock>(blockContainer), lineClamp->shouldTrimEndAtClampPoint);
        m_blockLayoutState.setLineClamp(lineClamp);
    }
    // Its margin-trim discards the margins at the block-start edge of its content, its first child's block-start margin and the ones that
    // collapse with it (css-box-4 §3.3.1).
    auto marginTrim = blockContainer.style().marginTrim();
    if (marginTrim.contains(Style::MarginTrimSide::BlockStart)) {
        blockContainerState.trimsMarginsAtBlockStartEdgeToRestore = m_blockLayoutState.marginCollapse().trimsMarginsAtBlockStartEdge();
        m_blockLayoutState.marginCollapse().setTrimsMarginsAtBlockStartEdge(true);
    }
    if (marginTrim.contains(Style::MarginTrimSide::BlockEnd) && !blockContainerState.borderBoxLogicalTop)
        blockContainerState.adjoiningMarginsAtContentStart = m_blockLayoutState.marginCollapse().adjoiningMargins();
    m_blockLayoutState.containingBlockStates().append(WTF::move(blockContainerState));
    if (!blockContainer.firstChild())
        handleEmptyEditableContent(blockContainer, m_blockLayoutState.containingBlockStates().last());
}

// The content of an empty editable block container is as tall as a line, for the caret (RenderBlock::hasLineIfEmpty), and separates its margins
// like a line box does (CSS 2.2 §8.3.1).
void BlockFormattingContext::handleEmptyEditableContent(const RenderBox& blockContainer, ContainingBlockState& blockContainerState)
{
    auto contentBlockSize = BlockFormattingUtils::emptyEditableContentBlockSize(blockContainer);
    if (!contentBlockSize)
        return;
    if (!blockContainerState.borderBoxLogicalTop)
        resolveBorderBoxLogicalTops(blockContainerState);
    m_blockLayoutState.marginCollapse().resetAdjoiningMargins(blockContainerState.contentBoxLogicalTop() + *contentBlockSize);
}

// The text-box-trim of a block container applies to its content (TextBoxTrimmer). A block-start border or padding keeps the start trim of
// an ancestor from it, and from the content after it.
TextBoxTrimState BlockFormattingContext::textBoxTrimStateFor(const RenderBlockFlow& blockContainer, const TextBoxTrimState& ancestorState) const
{
    auto textBoxTrim = blockContainer.style().textBoxTrim();
    auto trimsEnd = textBoxTrim == TextBoxTrim::TrimEnd || textBoxTrim == TextBoxTrim::TrimBoth;
    // The last formatted line is in its own inline content, unless its first layout tells it is in block-level content, a block-level box on
    // the last line included.
    CheckedPtr<const RenderBlockFlow> lastFormattedLineRoot;
    if (trimsEnd) {
        lastFormattedLineRoot = m_blockLayoutState.lastFormattedLineRoot(blockContainer);
        if (!lastFormattedLineRoot && blockContainer.childrenInline())
            lastFormattedLineRoot = &blockContainer;
    }
    return {
        textBoxTrim == TextBoxTrim::TrimStart || textBoxTrim == TextBoxTrim::TrimBoth || ancestorState.trimsFirstFormattedLine,
        lastFormattedLineRoot ? lastFormattedLineRoot : ancestorState.lastFormattedLineRoot
    };
}

void BlockFormattingContext::startTextBoxTrim(const RenderBlockFlow& blockContainer, ContainingBlockState& blockContainerState)
{
    auto state = m_blockLayoutState.textBoxTrimState();
    if (state.trimsFirstFormattedLine && blockContainerState.geometry.borderAndPaddingBefore())
        state.trimsFirstFormattedLine = false;
    if (blockContainer.style().textBoxTrim() == TextBoxTrim::None) {
        m_blockLayoutState.setTextBoxTrimState(WTF::move(state));
        return;
    }
    blockContainerState.textBoxTrimStateToRestore = state;
    m_blockLayoutState.setTextBoxTrimState(textBoxTrimStateFor(blockContainer, state));
}

void BlockFormattingContext::endTextBoxTrim(const RenderBlockFlow& blockContainer, ContainingBlockState& blockContainerState)
{
    if (auto& state = blockContainerState.textBoxTrimStateToRestore) {
        m_blockLayoutState.setTextBoxTrimState(WTF::move(*state));
        return;
    }
    // Only the first formatted line gets its start trimmed, which a ruby annotation or an anonymous block without content on its first line
    // is not part of.
    auto state = m_blockLayoutState.textBoxTrimState();
    if (!state.trimsFirstFormattedLine || blockContainer.style().display() == Style::DisplayType::RubyText || LayoutIntegration::BlockIntegrationUtils::isAnonymousBlockWithoutContentfulFirstLine(blockContainer))
        return;
    state.trimsFirstFormattedLine = false;
    m_blockLayoutState.setTextBoxTrimState(WTF::move(state));
}

// What the start of a block container set up for its content ends with it.
void BlockFormattingContext::endBlockContainerContent(const RenderBox& blockContainer, ContainingBlockState& blockContainerState)
{
    endTextBoxTrim(downcast<RenderBlockFlow>(blockContainer), blockContainerState);
    if (auto trimsEnd = blockContainerState.trimsEndAtClampPointToRestore; trimsEnd && m_blockLayoutState.lineClamp()) {
        auto lineClamp = m_blockLayoutState.lineClamp();
        lineClamp->shouldTrimEndAtClampPoint = *trimsEnd;
        m_blockLayoutState.setLineClamp(lineClamp);
    }
    endLineClamp(blockContainer);
    if (auto trimsMargins = blockContainerState.trimsMarginsAtBlockStartEdgeToRestore) {
        auto& marginCollapse = m_blockLayoutState.marginCollapse();
        marginCollapse.setTrimsMarginsAtBlockStartEdge(*trimsMargins && marginCollapse.trimsMarginsAtBlockStartEdge());
    }
}

// The outside marker of a list item and the content of it come before the list item in the result, which places the marker once the list
// item has its geometry.
void BlockFormattingContext::appendOutsideMarkerResult(const RenderBox& listItem, BlockLayoutResult& result)
{
    m_outsideMarkerResults.removeAllMatching([&](auto& entry) {
        auto& [marker, geometry, contentResult] = entry;
        if (marker->parent() != &listItem)
            return false;
        auto intrinsicContentBlockSize = contentResult.intrinsicContentBlockSize;
        appendFloatContentResult(WTF::move(contentResult), result);
        result.boxes.append({ marker, geometry, intrinsicContentBlockSize, { }, { }, false, false, false });
        return true;
    });
}

void BlockFormattingContext::handleBlockContainerEnd(const RenderBox& blockContainer, BlockLayoutResult& result)
{
    appendOutsideMarkerResult(blockContainer, result);
    auto blockContainerState = m_blockLayoutState.containingBlockStates().takeLast();
    ASSERT(blockContainerState.blockContainer.ptr() == &blockContainer);
    endBlockContainerContent(blockContainer, blockContainerState);
    addLineGridOfOutOfFlowContainingBlock(blockContainer, blockContainerState, result);
    auto& containingBlockState = m_blockLayoutState.containingBlockStates().last();
    m_blockLayoutState.marginCollapse().endBlockContainer(blockContainerState, containingBlockState);
    // Nothing in its content separated the block-start margin from the block-end margin. Unless the box's own height, block-end
    // border or padding does, the margins collapse through it.
    auto marginsCollapseThrough = [&] {
        if (blockContainer.stretchesToViewport()) {
            // Quirks mode: an empty body still stretches to the viewport (RenderBlock::isSelfCollapsingBlock checks the height it gets).
            auto margins = m_blockLayoutState.marginCollapse().adjoiningMargins();
            margins.add(blockContainerState.geometry.marginAfter());
            if (viewportStretchedBorderBoxBlockSize(blockContainerState.margins.collapsedMarginsBefore().collapsedValue(), margins.collapsedValue(), containingBlockState) > 0)
                return false;
        }
        return BlockMarginCollapse::marginsCollapseThrough(blockContainer, blockContainerState.geometry, percentageBasis(blockContainer, containingBlockState), stretchFitBorderBoxBlockSizes(blockContainerState.geometry, containingBlockState), root().writingMode());
    };
    if (!blockContainerState.borderBoxLogicalTop && !marginsCollapseThrough())
        resolveBorderBoxLogicalTops(blockContainerState);
    placeInContainingBlock(blockContainer, WTF::move(blockContainerState), result);
}

// The start in the root's logical coordinates of an inline range of a block container's, from the inline start of its border box in its own
// direction, and the other way around: mirrored in its border box when its inline direction is the opposite of the root's.
static LayoutUnit inlineStartInRoot(const ContainingBlockState& blockContainerState, LayoutUnit start, LayoutUnit size)
{
    if (!blockContainerState.hasInlineDirectionOppositeToRoot)
        return blockContainerState.borderBoxLogicalLeftInRoot + start;
    return blockContainerState.borderBoxLogicalLeftInRoot + blockContainerState.geometry.borderBoxWidth() - start - size;
}

static LayoutUnit inlineStartInBlockContainer(const ContainingBlockState& blockContainerState, LayoutUnit startInRoot, LayoutUnit size)
{
    if (!blockContainerState.hasInlineDirectionOppositeToRoot)
        return startInRoot - blockContainerState.borderBoxLogicalLeftInRoot;
    return blockContainerState.borderBoxLogicalLeftInRoot + blockContainerState.geometry.borderBoxWidth() - startInRoot - size;
}

// The part of the content box of a block container that the floats leave between two block positions in the root, in its own coordinates.
static std::pair<LayoutUnit, LayoutUnit> spaceBesideFloats(const FloatingContext& floatingContext, const ContainingBlockState& blockContainerState, LayoutUnit top, LayoutUnit bottom)
{
    auto constraints = floatingContext.constraints(AxisPosition<FormattingContextRoot> { top }, AxisPosition<FormattingContextRoot> { bottom }, FloatingContext::MayBeAboveLastFloat::Yes);
    auto start = blockContainerState.inlineRange.min();
    auto end = blockContainerState.inlineRange.max();
    // The floats at the start of the root are at the end of a block container whose inline direction is the opposite.
    auto startEdge = constraints.start ? std::optional { inlineStartInBlockContainer(blockContainerState, constraints.start->x().value(), 0_lu) } : std::nullopt;
    auto endEdge = constraints.end ? std::optional { inlineStartInBlockContainer(blockContainerState, constraints.end->x().value(), 0_lu) } : std::nullopt;
    if (blockContainerState.hasInlineDirectionOppositeToRoot)
        std::swap(startEdge, endEdge);
    if (startEdge)
        start = std::max(start, *startEdge);
    if (endEdge)
        end = std::min(end, *endEdge);
    return { start, end };
}

// A float in the coordinates of a border box of this inline size whose inline direction is the opposite: its start and end, and its margins,
// swap sides.
static PlacedFloats::Item mirroredFloat(const PlacedFloats::Item& floatItem, LayoutUnit borderBoxInlineSize)
{
    auto localGeometry = floatItem.boxGeometry();
    auto absoluteGeometry = BoxGeometry { localGeometry };
    absoluteGeometry.setHorizontalMargin({ localGeometry.marginEnd(), localGeometry.marginStart() });
    auto borderBox = floatItem.absoluteBorderBoxRect();
    absoluteGeometry.setTopLeft({ borderBoxInlineSize - borderBox.left() - borderBox.width(), borderBox.top() });
    auto position = floatItem.isStartPositioned() ? PlacedFloats::Item::Position::End : PlacedFloats::Item::Position::Start;
    if (CheckedPtr layoutBox = floatItem.layoutBoxIfExists())
        return { *layoutBox, position, absoluteGeometry, BoxGeometry::borderBoxTopLeft(localGeometry), floatItem.placedByLine() };
    return { position, absoluteGeometry, BoxGeometry::borderBoxTopLeft(localGeometry), RefPtr { floatItem.shape() } };
}

// A float in the coordinates of a border box offset by this from the one it is in; without its box, as a float from outside the inline
// formatting context it goes to (PlacedFloats::Item::isInFormattingContextOf).
static PlacedFloats::Item movedFloat(const PlacedFloats::Item& floatItem, LayoutSize offset, const Box* layoutBox)
{
    auto localGeometry = floatItem.boxGeometry();
    auto absoluteGeometry = BoxGeometry { localGeometry };
    absoluteGeometry.setTopLeft(floatItem.absoluteBorderBoxRect().topLeft() + offset);
    auto position = floatItem.isStartPositioned() ? PlacedFloats::Item::Position::Start : PlacedFloats::Item::Position::End;
    if (layoutBox)
        return { *layoutBox, position, absoluteGeometry, BoxGeometry::borderBoxTopLeft(localGeometry), floatItem.placedByLine() };
    return { position, absoluteGeometry, BoxGeometry::borderBoxTopLeft(localGeometry), RefPtr { floatItem.shape() } };
}

static PlacedFloats::Item floatWithoutShape(const PlacedFloats::Item& floatItem)
{
    auto localGeometry = floatItem.boxGeometry();
    auto absoluteGeometry = BoxGeometry { localGeometry };
    absoluteGeometry.setTopLeft(floatItem.absoluteBorderBoxRect().topLeft());
    auto position = floatItem.isStartPositioned() ? PlacedFloats::Item::Position::Start : PlacedFloats::Item::Position::End;
    return { position, absoluteGeometry, BoxGeometry::borderBoxTopLeft(localGeometry), nullptr };
}

// A float from outside the inline content it intrudes into, in the coordinates of the border box of the content's block container, which is
// offset by this from the root's.
static PlacedFloats::Item intrudingFloat(const PlacedFloats::Item& floatItem, const ContainingBlockState& blockContainerState, LayoutSize offset)
{
    auto geometry = floatItem.boxGeometry();
    auto localTopLeft = BoxGeometry::borderBoxTopLeft(geometry);
    geometry.setTopLeft(floatItem.absoluteBorderBoxRect().topLeft() + offset);
    auto position = floatItem.isStartPositioned() ? PlacedFloats::Item::Position::Start : PlacedFloats::Item::Position::End;
    auto floatInBlockContainer = PlacedFloats::Item { position, geometry, localTopLeft, RefPtr { floatItem.shape() } };
    // The inline content of a block container is in its own inline direction.
    if (blockContainerState.hasInlineDirectionOppositeToRoot)
        return mirroredFloat(floatInBlockContainer, blockContainerState.geometry.borderBoxWidth());
    return floatInBlockContainer;
}

// The border box of a block container being laid out in the root, from its top when it is known, and otherwise from where the margins collapsed
// so far put it: the floats placed from there wait for it (placePendingFloats).
LayoutSize BlockFormattingContext::borderBoxOffsetInRoot(const ContainingBlockState& blockContainerState)
{
    auto borderBoxLogicalTop = [&] {
        if (auto borderBoxLogicalTop = blockContainerState.borderBoxLogicalTop)
            return *borderBoxLogicalTop;
        for (auto& [blockContainer, resolvedBorderBoxLogicalTop] : m_resolvedBorderBoxLogicalTops) {
            if (blockContainer.ptr() == blockContainerState.blockContainer.ptr())
                return resolvedBorderBoxLogicalTop;
        }
        return m_blockLayoutState.marginCollapse().collapsedLogicalBottom();
    };
    return { blockContainerState.borderBoxLogicalLeftInRoot, borderBoxLogicalTop() };
}

// The floats placed in a block container, in the coordinates of the root, that the block formatting context does not have yet. While the
// block container's top is not known, they wait for it.
void BlockFormattingContext::addFloats(PlacedFloats::List&& floats, const ContainingBlockState& blockContainerState)
{
    auto& placedFloats = m_blockLayoutState.ensurePlacedFloats(root().layoutBox());
    auto& pendingFloats = m_blockLayoutState.pendingFloats();
    auto pendingFloatCount = size_t { 0 };
    for (auto& pending : pendingFloats)
        pendingFloatCount += pending.floatBoxes.size();
    auto isPlacedAgainstOtherFloats = placedFloats.list().size() > pendingFloatCount;
    auto provisionalBorderBoxLogicalTop = borderBoxOffsetInRoot(blockContainerState).height();
    // Also the ones of this block container placed from another provisional top, before margins that collapse through boxes after them
    // moved it.
    auto isPlacedAgainstOtherPendingFloats = pendingFloats.containsIf([&](auto& pending) {
        return pending.blockContainer.ptr() != blockContainerState.blockContainer.ptr() || pending.provisionalBorderBoxLogicalTop != provisionalBorderBoxLogicalTop;
    });
    auto addedFloats = Vector<CheckedRef<const Box>> { };
    for (auto& floatItem : floats) {
        CheckedPtr floatBox = floatItem.layoutBoxIfExists();
        if (!floatBox)
            continue;
        auto isPlaced = placedFloats.list().containsIf([&](auto& placedFloat) {
            return placedFloat.layoutBoxIfExists() == floatBox.get();
        });
        if (isPlaced)
            continue;
        placedFloats.add(WTF::move(floatItem));
        addedFloats.append(*floatBox);
    }
    if (!blockContainerState.borderBoxLogicalTop && !addedFloats.isEmpty())
        pendingFloats.append({ blockContainerState.blockContainer, WTF::move(addedFloats), provisionalBorderBoxLogicalTop, isPlacedAgainstOtherFloats, isPlacedAgainstOtherPendingFloats });
}

// The floats in the inline content of the innermost block container, in the coordinates of its border box: the content placed them before a
// block-level box in it, or after the last one.
PlacedFloats::Item BlockFormattingContext::inlineContentFloatInRoot(const PlacedFloats::Item& floatItem)
{
    auto& blockContainerState = m_blockLayoutState.containingBlockStates().last();
    auto offsetInRoot = borderBoxOffsetInRoot(blockContainerState);
    if (blockContainerState.hasInlineDirectionOppositeToRoot)
        return movedFloat(mirroredFloat(floatItem, blockContainerState.geometry.borderBoxWidth()), offsetInRoot, floatItem.layoutBoxIfExists());
    return movedFloat(floatItem, offsetInRoot, floatItem.layoutBoxIfExists());
}

void BlockFormattingContext::addInlineContentFloats(const PlacedFloats::List& floats)
{
    addFloats(WTF::map(floats, [&](auto& floatItem) {
        return inlineContentFloatInRoot(floatItem);
    }), m_blockLayoutState.containingBlockStates().last());
}

auto BlockFormattingContext::handleInlineContent(const RenderBox& blockContainer, BlockLayoutResult& result, bool isBreakBeforeAllowed) -> std::optional<InlineContentBreak>
{
    auto& containingBlockStates = m_blockLayoutState.containingBlockStates();
    auto& blockContainerState = containingBlockStates.last();
    ASSERT(blockContainerState.blockContainer.ptr() == &blockContainer);
    // The block-level boxes in the content add states of their own while it is laid out, which can move the block container's state, and the
    // geometry with it.
    auto geometry = blockContainerState.geometry;
    // The start of its first formatted line, and the end of the last one, are trimmed, the other way around on lines the block flow inverts.
    auto& textBoxTrimState = m_blockLayoutState.textBoxTrimState();
    auto textBoxTrim = BlockLayoutState::TextBoxTrim { };
    auto isLineInverted = blockContainer.writingMode().isLineInverted();
    if (textBoxTrimState.trimsFirstFormattedLine)
        textBoxTrim.add(isLineInverted ? BlockLayoutState::TextBoxTrimSide::End : BlockLayoutState::TextBoxTrimSide::Start);
    if (textBoxTrimState.lastFormattedLineRoot == &blockContainer)
        textBoxTrim.add(isLineInverted ? BlockLayoutState::TextBoxTrimSide::Start : BlockLayoutState::TextBoxTrimSide::End);
    m_blockLayoutState.setTextBoxTrim(textBoxTrim);
    m_blockLayoutState.setTextBoxEdge(blockContainer.style().textBoxEdge());
    // While the line-clamp container looks for its auto clamp point, its content is laid out as if 'text-wrap-style' were 'stable', and it
    // lays out again what that constrained.
    if (auto lineClamp = m_blockLayoutState.lineClamp(); lineClamp && lineClamp->isStableTextWrap && InlineContentConstrainer::constrainsContent(blockContainer.style())) {
        lineClamp->hasConstrainedTextWrapContent = true;
        m_blockLayoutState.setLineClamp(lineClamp);
    }
    // The floats that intrude into the content and those in it are placed from the block container's border box in the root, whose top the
    // line boxes at the start of the content resolve before it is laid out. Without them the margins stay open, for a block-level box in the
    // content too, and the floats go where the block container's top would be if they did not (CSS 2.2 §8.3.1, §9.5.1).
    CheckedRef inlineContentRoot = downcast<RenderBlockFlow>(blockContainer);
    auto* placedFloats = m_blockLayoutState.placedFloats();
    auto hasFloats = (placedFloats && !placedFloats->isEmpty()) || LayoutIntegration::BlockIntegrationUtils::inlineContentHasFloats(inlineContentRoot);
    auto offsetInRoot = LayoutSize { };
    auto intrudingFloats = PlacedFloats::List { };
    if (hasFloats) {
        if (!blockContainerState.borderBoxLogicalTop && LayoutIntegration::BlockIntegrationUtils::inlineContentMakesLineBoxesBeforeBlockLevelBoxes(inlineContentRoot))
            resolveBorderBoxLogicalTops(blockContainerState);
        offsetInRoot = borderBoxOffsetInRoot(blockContainerState);
        if (placedFloats) {
            for (auto& floatItem : placedFloats->list())
                intrudingFloats.append(intrudingFloat(floatItem, blockContainerState, -offsetInRoot));
        }
    }
    // The lines snap to the line grid from the block container's border box, from where the margins so far put it while its top is not known
    // (only floats would give it clearance).
    m_blockLayoutState.setLineGrid(lineGridForInlineContent(blockContainerState, !!m_inlineBreakTokenToResume));
    // An initial letter in the content clears the ones that intrude into it from before, which the inline formatting context gets as the
    // bottom of the lowest one from the top of the content.
    auto intrusiveInitialLetterLogicalBottom = std::optional<LayoutUnit> { };
    if (placedFloats) {
        for (auto& floatItem : placedFloats->list()) {
            CheckedPtr floatBox = floatItem.layoutBoxIfExists();
            if (!floatBox || floatBox->style().pseudoElementType() != PseudoElementType::FirstLetter || floatBox->style().initialLetter().drop() <= 0)
                continue;
            auto marginBoxLogicalBottom = floatItem.absoluteRectWithMargin().bottom();
            if (marginBoxLogicalBottom <= offsetInRoot.height())
                continue;
            auto logicalBottom = marginBoxLogicalBottom - offsetInRoot.height() - blockContainerState.borderAndPaddingBefore;
            intrusiveInitialLetterLogicalBottom = std::max(intrusiveInitialLetterLogicalBottom.value_or(logicalBottom), logicalBottom);
        }
    }
    m_blockLayoutState.setIntrusiveInitialLetterLogicalBottom(intrusiveInitialLetterLogicalBottom);
    // -webkit-line-clamp gives the content what is left of the count of lines in the -webkit-box, which the boxes the render tree lays out
    // add to as well (BlockIntegrationUtils::legacyLineClampMaximumLines).
    auto isInLegacyLineClampContext = m_blockLayoutState.lineClamp() && m_blockLayoutState.lineClamp()->isLegacy;
    if (isInLegacyLineClampContext) {
        if (auto maximumLines = LayoutIntegration::BlockIntegrationUtils::legacyLineClampMaximumLines(inlineContentRoot))
            m_blockLayoutState.setLineClamp(BlockLayoutState::LineClamp { *maximumLines, false, true });
    }
    // The lines that do not fit in the fragmentainer continue in the next one (css-break-3 §4.1), from where they stopped in the one before,
    // below what monolithic content from there overflows into this one.
    auto constraints = constraintsForInlineContent(blockContainer, blockContainerState);
    auto* inlineBreakToken = std::exchange(m_inlineBreakTokenToResume, nullptr);
    // The lines of the fragmentainers before took their part of the line-clamp budget already, which the inline formatting context counts
    // again from the start of the content.
    auto lineCountBeforeBreak = inlineBreakToken && inlineBreakToken->previousLine ? inlineBreakToken->previousLine->lineIndex + 1 : 0;
    if (auto lineClamp = m_blockLayoutState.lineClamp(); lineClamp && lineCountBeforeBreak) {
        lineClamp->maximumLines += lineCountBeforeBreak;
        m_blockLayoutState.setLineClamp(lineClamp);
    }
    // Content that starts with a block-level box, whose block-start margin may still collapse with the block container's, breaks from the top
    // the block container got the first time the content was laid out (m_resolvedBorderBoxLogicalTops).
    auto isFragmented = m_fragmentainer && breaksInside(containingBlockStates.span().subspan(1));
    auto resolvedBorderBoxLogicalTop = std::optional<LayoutUnit> { };
    auto needsFragmentainerEndFromResolvedTop = false;
    if (isFragmented && !LayoutIntegration::BlockIntegrationUtils::inlineContentMakesLineBoxesBeforeBlockLevelBoxes(inlineContentRoot)) {
        isFragmented = false;
        if (LayoutIntegration::BlockIntegrationUtils::inlineContentStartsWithBlockLevelBox(inlineContentRoot)) {
            auto index = m_resolvedBorderBoxLogicalTops.findIf([&](auto& entry) {
                return entry.first.ptr() == &blockContainer;
            });
            if (blockContainerState.borderBoxLogicalTop)
                isFragmented = true;
            else if (index != notFound) {
                resolvedBorderBoxLogicalTop = m_resolvedBorderBoxLogicalTops[index].second;
                isFragmented = true;
            } else
                needsFragmentainerEndFromResolvedTop = true;
        }
    }
    if (isFragmented) {
        if (!blockContainerState.borderBoxLogicalTop && !resolvedBorderBoxLogicalTop)
            resolveBorderBoxLogicalTops(blockContainerState);
        // The lines from the fragmentainers before count from where they stopped.
        if (inlineBreakToken)
            blockContainerState.lineCountThroughLastBlockLevelBox = inlineBreakToken->previousLine ? inlineBreakToken->previousLine->lineIndex + 1 : 0;
        if (inlineBreakToken && m_incomingBreakToken->blockOffset > blockContainerState.contentBoxLogicalTop()) {
            auto logicalTop = constraints.logicalTop() + m_incomingBreakToken->blockOffset - blockContainerState.contentBoxLogicalTop();
            constraints = { { constraints.horizontal(), logicalTop }, constraints.contentBoxLineLeftEdge(), constraints.formattingRootBorderBoxSize() };
        }
        // orphans and widows constrain the breaks only when set.
        auto lineCount = [](const auto& value) -> size_t {
            auto integer = value.tryValue();
            return integer ? integer->value : 1;
        };
        CheckedRef style = blockContainer.style();
        auto borderBoxLogicalTop = blockContainerState.borderBoxLogicalTop.value_or(resolvedBorderBoxLogicalTop.value_or(0_lu));
        // The first line is not at the start of the fragmentainer below the block-start margins, borders and padding of the boxes that start
        // in it, where it goes to the next one when it does not fit, like the render tree moves it, unless those end past the end of the
        // fragmentainer, which the block container breaks at itself.
        auto contentLogicalTop = borderBoxLogicalTop + blockContainerState.borderAndPaddingBefore;
        auto hasContentBefore = m_fragmentainerHasContent || (!m_fragmentainer->keepsContentAtStart && contentLogicalTop > -m_fragmentainer->rootBlockOffset && contentLogicalTop < m_fragmentainer->availableBlockSize());
        using ForcedBreaks = ConstraintsForInlineContent::FragmentainerEnd::ForcedBreaks;
        auto forcedBreaks = !m_fragmentainer->appliesForcedBreaks ? ForcedBreaks::None : m_fragmentainer->breakType() == FragmentainerConstraints::Type::Page ? ForcedBreaks::Page : ForcedBreaks::Column;
        constraints.setFragmentainerEnd(ConstraintsForInlineContent::FragmentainerEnd { fragmentainerEndForContent() - borderBoxLogicalTop, hasContentBefore, m_fragmentainer->wholeBlockSize(), isBreakBeforeAllowed, lineCount(style->orphans()), lineCount(style->widows()), !m_pushedFloats.isEmpty(), forcedBreaks });
    } else
        ASSERT(!inlineBreakToken);
    auto floatsInFragmentainerBeforeContent = m_floatsInFragmentainer.size();
    auto listItemsWithOutsideMarkerScope = ListItemOutsideMarkerScope { root().view().frameView().layoutContext(), LayoutIntegration::BlockIntegrationUtils::listItemsWithOutsideMarker(m_blockLayoutState.containingBlockStates()) };
    auto inlineContentLayoutResult = integrationUtils().layoutInlineContent(inlineContentRoot, constraints, geometry, blockContainerState.contentBoxBlockSize, blockContainerState.fillAvailableBlockSize, blockContainerState.replacedElementAvailableBlockSize, orthogonalFlowAvailableInlineSpace(blockContainerState), blockContainerState.relayoutChildren || m_isLayingOutWithResolvedBorderBoxLogicalTops || m_lineClampContainersLaidOutAgainCount, m_blockLayoutState, intrudingFloats, lineGridInLayoutState(blockContainerState, borderBoxLogicalLeftAndTopInRoot(blockContainerState)), *this, result, inlineBreakToken);
    // Its lines are relative to the fragment of the block container, also when they start in one after its first.
    if (inlineBreakToken || blockContainerState.consumedBlockSize)
        result.inlineContentFragments.append({ inlineContentRoot, inlineContentLayoutResult.firstLineIndex });
    // The floats the inline formatting context placed whose content the block formatting context laid out join the result with that content,
    // where they went, but not those that go to the next fragmentainer, which it lays out again there.
    for (auto& floatItem : inlineContentLayoutResult.floats) {
        CheckedPtr floatBox = floatItem.layoutBoxIfExists();
        auto index = floatBox ? m_inlineContentFloatResults.findIf([&](auto& entry) {
            return &entry.first->layoutBox() == floatBox.get();
        }) : notFound;
        if (index == notFound)
            continue;
        CheckedRef box = m_inlineContentFloatResults[index].first;
        auto& floatContentLayout = m_inlineContentFloatResults[index].second;
        auto startsInNextFragmentainer = !!floatContentLayout.offsetPastFragmentainerEnd;
        if (auto* content = floatContent(*floatBox))
            continueFloat(box.get(), BlockBreakToken::PushedFloat::Content { content->content }, floatContentLayout, floatItem.boxGeometry(), inlineContentFloatInRoot(floatItem), containingBlockForFloats(containingBlockStates.last()));
        if (startsInNextFragmentainer)
            continue;
        auto contentResult = std::exchange(floatContentLayout.result, { });
        auto intrinsicContentBlockSize = contentResult.intrinsicContentBlockSize;
        appendFloatContentResult(WTF::move(contentResult), result);
        appendNestedRoot(box, floatItem.boxGeometry(), intrinsicContentBlockSize, false, result);
    }
    // Not those of the inline content around a block-level box in this content, which this one was laid out for.
    m_inlineContentFloatResults.removeAllMatching([&](auto& entry) {
        return entry.first->containingBlock() == inlineContentRoot.ptr();
    });
    // So do the inline-blocks, where the inline formatting context put them, which has the physical axes, the block axis from the block-start
    // edge, and the inline axis from the left, the top in vertical writing modes.
    m_inlineBlockResults.removeAllMatching([&](auto& entry) {
        auto& [box, geometry, contentResult] = entry;
        if (box->containingBlock() != inlineContentRoot.ptr())
            return false;
        auto location = LayoutIntegration::BlockIntegrationUtils::atomicInlineBoxLocation(inlineContentRoot, box);
        if (!location)
            return true;
        auto writingMode = inlineContentRoot->writingMode();
        auto logicalLocation = writingMode.isHorizontal() ? *location : location->transposedPoint();
        geometry.setTopLeft({ writingMode.isLogicalLeftInlineStart() ? logicalLocation.x() : blockContainerState.geometry.borderBoxWidth() - logicalLocation.x() - geometry.borderBoxWidth(), logicalLocation.y() });
        auto intrinsicContentBlockSize = contentResult.intrinsicContentBlockSize;
        appendFloatContentResult(WTF::move(contentResult), result);
        appendNestedRoot(box, BoxGeometry { geometry }, intrinsicContentBlockSize, false, result);
        return true;
    });
    // The block-level box the break is in, if any, continues in the next fragmentainer.
    m_blockLevelBoxBreakTokenToResume = nullptr;
    auto blockLevelBoxBreakToken = std::exchange(m_blockLevelBoxBreakToken, nullptr);
    if (!inlineContentLayoutResult.breakToken || !inlineContentLayoutResult.breakToken->continuesBlockContent)
        blockLevelBoxBreakToken = nullptr;
    // Its content is laid out again with the fragmentainer end from the top it got.
    if (needsFragmentainerEndFromResolvedTop) {
        m_resolvedBorderBoxLogicalTops.append({ blockContainer, borderBoxOffsetInRoot(containingBlockStates.last()).height() });
        m_needsLayoutWithResolvedBorderBoxLogicalTops = true;
    }
    addUnbreakableBlockSize(inlineContentLayoutResult.unbreakableLinesBlockSize);
    for (auto& floatItem : inlineContentLayoutResult.pushedFloats) {
        auto* content = floatContent(*floatItem.layoutBoxIfExists());
        auto floatInFragmentainer = m_floatsInFragmentainer.reverseFindIf([&](auto& entry) {
            return entry.box.ptr() == floatItem.layoutBoxIfExists();
        });
        auto renderTreeLayout = floatInFragmentainer != notFound ? m_floatsInFragmentainer[floatInFragmentainer].renderTreeLayout : std::nullopt;
        m_pushedFloats.append({ downcast<RenderBox>(*floatItem.layoutBoxIfExists()->rendererForIntegration()), inlineContentFloatInRoot(floatItem), content ? std::optional { content->content } : std::nullopt, containingBlockForFloats(blockContainerState), WTF::move(renderTreeLayout) });
        if (floatInFragmentainer != notFound)
            m_pushedFloats.last().orthogonalRoot = m_floatsInFragmentainer[floatInFragmentainer].orthogonalRoot;
    }
    auto inlineContentBreak = std::optional<InlineContentBreak> { };
    if (inlineContentLayoutResult.breakToken) {
        addSpaceShortage(LayoutUnit { inlineContentLayoutResult.breakToken->spaceShortage });
        // Its line boxes are content in the fragmentainer, and so are the floats it placed, which stay there, while the lines that fit neither
        // beside nor below them go to the next one: there is a break between a float and the in-flow content after it (css-break-3 §4.1). So
        // does a first line the floats beside the start of the content leave no room for, which goes below them: the gap above it is where the
        // break goes (class C), later than the one before the block container, and the render tree keeps the block container there too (the
        // first line takes the pagination strut).
        auto startsBelowFloats = [&] {
            if (inlineContentLayoutResult.hasLineBoxes || inlineBreakToken)
                return false;
            auto contentLogicalTop = constraints.logicalTop();
            auto contentLogicalLeft = constraints.horizontal().logicalLeft;
            auto contentLogicalRight = contentLogicalLeft + constraints.horizontal().logicalWidth;
            return intrudingFloats.containsIf([&](auto& floatItem) {
                auto marginBox = floatItem.absoluteRectWithMargin();
                return marginBox.top() <= contentLogicalTop && marginBox.bottom() > contentLogicalTop && marginBox.left() < contentLogicalRight && marginBox.right() > contentLogicalLeft;
            });
        };
        auto breaksInside = inlineContentLayoutResult.hasLineBoxes || !inlineContentLayoutResult.floats.isEmpty() || startsBelowFloats();
        inlineContentBreak = InlineContentBreak { WTF::move(*inlineContentLayoutResult.breakToken), breaksInside, WTF::move(blockLevelBoxBreakToken) };
        if (!breaksInside)
            return inlineContentBreak;
    }
    if (m_fragmentainer && inlineContentLayoutResult.hasLineBoxes) {
        m_fragmentainerHasContent = true;
        m_marginsAdjoinUnforcedBreak = false;
    }
    addInlineContentFloats(inlineContentLayoutResult.floats);
    if (m_fragmentainer) {
        for (auto& floatItem : inlineContentLayoutResult.floats) {
            // Not one this layout of the content laid out through the render tree already (layoutFloatInInlineContentThroughRenderTree).
            auto isInFragmentainer = std::ranges::any_of(m_floatsInFragmentainer.subspan(floatsInFragmentainerBeforeContent), [&](auto& entry) {
                return entry.box.ptr() == floatItem.layoutBoxIfExists();
            });
            if (isInFragmentainer)
                continue;
            m_floatsInFragmentainer.append({ *floatItem.layoutBoxIfExists(), containingBlockForFloats(blockContainerState) });
            auto orthogonalFloat = m_orthogonalFloatsInInlineContent.findIf([&](auto& entry) {
                return &entry.box->layoutBox() == floatItem.layoutBoxIfExists();
            });
            if (orthogonalFloat != notFound)
                m_floatsInFragmentainer.last().orthogonalRoot = m_orthogonalFloatsInInlineContent[orthogonalFloat].orthogonalRoot;
        }
    }
    // The inline formatting context does not break content without line boxes: its floats go to the next fragmentainer from here when they do
    // not fit, once the block container's top is known (placePendingFloats otherwise).
    if (m_fragmentainer && !constraints.fragmentainerEnd() && containingBlockStates.last().borderBoxLogicalTop) {
        pushFloatsThatDoNotFit(WTF::map(inlineContentLayoutResult.floats, [](auto& floatItem) {
            return CheckedRef { *floatItem.layoutBoxIfExists() };
        }));
    }
    // The floats of a line-clamp container are clipped to its block-end content edge, those the inline formatting context hid after the
    // clamp point included.
    if (auto lineClamp = m_blockLayoutState.lineClamp(); lineClamp && lineClamp->shouldDiscardOverflow) {
        for (auto& floatItem : inlineContentLayoutResult.floats) {
            if (CheckedPtr floatBox = floatItem.layoutBoxIfExists())
                LayoutIntegration::BlockIntegrationUtils::setFloatClippedByLineClamp(downcast<RenderBox>(*floatBox->rendererForIntegration()), true);
        }
    }
    if (isInLegacyLineClampContext) {
        auto consumedContentBlockSize = blockContainerState.consumedBlockSize ? blockContainerState.consumedBlockSize->contentBox : 0_lu;
        if (auto clampedContentBlockSize = LayoutIntegration::BlockIntegrationUtils::updateLegacyLineClampAfterInlineContent(inlineContentRoot, lineCountBeforeBreak, consumedContentBlockSize))
            inlineContentLayoutResult.contentBlockSize = *clampedContentBlockSize;
    } else if (auto lineClamp = m_blockLayoutState.lineClamp()) {
        // The content takes its lines off the line-clamp budget (LineClampUpdater) once, also the lines of a block container that goes to the
        // next fragmentainer, unlike the render tree, which takes them off again when it lays the block container out again where pagination
        // moves it, and clamps one line early then.
        lineClamp->maximumLines -= std::min(lineClamp->maximumLines, inlineContentLayoutResult.lineCount);
        m_blockLayoutState.setLineClamp(lineClamp);
    }
    auto& blockContainerStateAfterLayout = containingBlockStates.last();
    auto& marginCollapse = m_blockLayoutState.marginCollapse();
    if (auto& margins = inlineContentLayoutResult.marginsOfKeptBlockLevelBoxes) {
        // The content separates the block-start margin, with the margins at its start, from the margins at its end.
        if (!blockContainerStateAfterLayout.borderBoxLogicalTop) {
            marginCollapse.addKeptContentMarginsBefore(blockContainerStateAfterLayout, margins->before);
            resolveBorderBoxLogicalTops(blockContainerStateAfterLayout);
        }
        auto contentLogicalBottom = blockContainerStateAfterLayout.contentBoxLogicalTop() + inlineContentLayoutResult.contentBlockSize;
        if (inlineContentLayoutResult.endsWithBlockLevelBox)
            marginCollapse.resetAdjoiningMargins(contentLogicalBottom, margins->after, margins->afterAreQuirky);
        else
            marginCollapse.resetAdjoiningMarginsAfterLineBoxes(contentLogicalBottom);
        return inlineContentBreak;
    }
    // Content that ends with a block-level box leaves the margins after it open (CSS 2.2 §8.3.1).
    if (!inlineContentLayoutResult.hasLineBoxes || inlineContentLayoutResult.endsWithBlockLevelBox)
        return inlineContentBreak;
    blockContainerStateAfterLayout.blockEndChildren = { { }, { }, blockContainerStateAfterLayout.borderAndPaddingBefore };
    // The first line box separates the block-start margin from what follows (CSS 2.2 §8.3.1).
    if (!blockContainerStateAfterLayout.borderBoxLogicalTop)
        resolveBorderBoxLogicalTops(blockContainerStateAfterLayout);
    marginCollapse.resetAdjoiningMarginsAfterLineBoxes(blockContainerStateAfterLayout.contentBoxLogicalTop() + inlineContentLayoutResult.contentBlockSize);
    return inlineContentBreak;
}

// A block-level box in inline content is laid out like a child of the block container, between the line boxes before and after it (CSS 2.2
// §9.2.1.1).
BlockLevelBoxInInlineContent BlockFormattingContext::layoutBlockLevelBoxInInlineContent(const RenderBox& box, LayoutUnit lineLogicalTop, size_t lineCount, size_t lineCountForLineClamp, PlacedFloats& inlineContentFloats, BlockLayoutResult& result)
{
    auto& containingBlockStates = m_blockLayoutState.containingBlockStates();
    auto& blockContainerState = containingBlockStates.last();
    ASSERT(blockContainerState.blockContainer.ptr() == box.containingBlock());
    // The line boxes before it separate its block-start margin from the margins before them (CSS 2.2 §8.3.1), and are content before it in
    // the fragmentainer, which a break before it needs.
    if (lineCount > blockContainerState.lineCountThroughLastBlockLevelBox) {
        if (!blockContainerState.borderBoxLogicalTop)
            resolveBorderBoxLogicalTops(blockContainerState);
        m_blockLayoutState.marginCollapse().separateMarginsAtLineBox(*blockContainerState.borderBoxLogicalTop + lineLogicalTop);
        if (m_fragmentainer)
            m_fragmentainerHasContent = true;
    }
    // The box avoids the floats the lines before it placed.
    addInlineContentFloats(inlineContentFloats.list());
    // Its own line is one more line with content.
    blockContainerState.lineCountThroughLastBlockLevelBox = lineCount + 1;
    // The inline content keeps its text-box-trim. A box after the first formatted line does not trim its start (TextBoxTrimStartDisabler).
    auto inlineContentTextBoxTrim = m_blockLayoutState.textBoxTrim();
    auto inlineContentTextBoxEdge = m_blockLayoutState.textBoxEdge();
    auto textBoxTrimStateToRestore = std::optional<TextBoxTrimState> { };
    if (lineCount && m_blockLayoutState.textBoxTrimState().trimsFirstFormattedLine) {
        textBoxTrimStateToRestore = m_blockLayoutState.textBoxTrimState();
        m_blockLayoutState.setTextBoxTrimState({ false, textBoxTrimStateToRestore->lastFormattedLineRoot });
    }
    // The inline formatting context counts its lines against the line-clamp budget it started with, and the box takes its own off what is left
    // of it (layoutWithFormattingContextForBlockInInline).
    auto lineClamp = m_blockLayoutState.lineClamp();
    auto remainingLines = lineClamp ? lineClamp->maximumLines - std::min(lineClamp->maximumLines, lineCountForLineClamp) : 0;
    if (lineClamp) {
        auto lineClampForBox = *lineClamp;
        lineClampForBox.maximumLines = remainingLines;
        m_blockLayoutState.setLineClamp(lineClampForBox);
    }
    auto stateCount = containingBlockStates.size();
    // In fragmented content, its content breaks at the end of the fragmentainer, which then ends with its line, and continues on the first
    // line of the next one, from where it stopped (InlineBreakToken::continuesBlockContent).
    auto blockItems = BlockItemsBuilder { root() }.buildForBlockLevelBoxInInlineContent(box);
    auto blockLevelBoxOutsideStateCount = std::exchange(m_blockLevelBoxOutsideStateCount, stateCount);
    auto startIndex = size_t { 0 };
    if (auto* breakToken = std::exchange(m_blockLevelBoxBreakTokenToResume, nullptr)) {
        m_marginsAdjoinUnforcedBreak = !breakToken->isForced;
        m_inlineBreakTokenToResume = breakToken->inlineBreakToken ? &*breakToken->inlineBreakToken : nullptr;
        m_blockLevelBoxBreakTokenToResume = breakToken->blockLevelBoxBreakToken.get();
        m_openBlockFormattingContextRootToResume = breakToken->openBlockFormattingContextRoot ? &*breakToken->openBlockFormattingContextRoot : nullptr;
        resumeAfterBreak(*breakToken);
        startIndex = breakToken->blockItemIndex;
        if (auto blockOffset = breakToken->blockOffset) {
            m_blockLayoutState.marginCollapse().resetAdjoiningMargins(blockOffset, breakToken->marginsAfterOverflow);
            m_fragmentainerHasContent = true;
            // The margins after it do not adjoin the break, which is before it.
            m_marginsAdjoinUnforcedBreak = false;
        }
    }
    layoutBlockItems(blockItems, result, startIndex);
    m_blockLevelBoxOutsideStateCount = blockLevelBoxOutsideStateCount;
    ASSERT_UNUSED(stateCount, containingBlockStates.size() == stateCount);
    // A break before the box takes its line to the next fragmentainer, where it is laid out (the inline formatting context breaks before
    // the line).
    if (m_blockLevelBoxBreakToken && !m_blockLevelBoxBreakToken->blockItemIndex && m_blockLevelBoxBreakToken->openBlockContainers.isEmpty() && !m_blockLevelBoxBreakToken->openBlockFormattingContextRoot) {
        m_blockLevelBoxBreakToken = nullptr;
        m_blockLayoutState.setTextBoxTrim(inlineContentTextBoxTrim);
        m_blockLayoutState.setTextBoxEdge(inlineContentTextBoxEdge);
        if (textBoxTrimStateToRestore)
            m_blockLayoutState.setTextBoxTrimState(WTF::move(*textBoxTrimStateToRestore));
        return { { }, lineLogicalTop, { }, 0, true, false };
    }
    // A column spanner that ends the box ends the fragmentainer after the line of the box, where the box has nothing left.
    auto breaksAfter = m_blockLevelBoxBreakToken && m_blockLevelBoxBreakToken->columnSpannerPlaceholder && m_blockLevelBoxBreakToken->blockItemIndex == blockItems.size() && m_blockLevelBoxBreakToken->openBlockContainers.isEmpty();
    if (breaksAfter)
        m_blockLevelBoxBreakToken = nullptr;
    // So does a forced break after it, which is one between the block box it is in and that of the content after it (CSS 2.2 §9.2.1.1,
    // css-break-3 §3.1).
    if (!m_blockLevelBoxBreakToken && m_fragmentainer && m_fragmentainer->appliesForcedBreaks && hasForcedBreakAfter(box, m_fragmentainer->breakType())) {
        breaksAfter = true;
        m_forcedBreakAfterBlockLevelBox = true;
    }
    auto breaksInside = !!m_blockLevelBoxBreakToken;
    ASSERT(result.boxes.last().renderer.ptr() == &box);
    m_blockLayoutState.setTextBoxTrim(inlineContentTextBoxTrim);
    m_blockLayoutState.setTextBoxEdge(inlineContentTextBoxEdge);
    if (textBoxTrimStateToRestore)
        m_blockLayoutState.setTextBoxTrimState(WTF::move(*textBoxTrimStateToRestore));
    auto boxLineCount = size_t { 0 };
    if (lineClamp) {
        auto lineClampAfterBox = *m_blockLayoutState.lineClamp();
        boxLineCount = remainingLines - std::min(remainingLines, lineClampAfterBox.maximumLines);
        lineClamp->hasConstrainedTextWrapContent |= lineClampAfterBox.hasConstrainedTextWrapContent;
        m_blockLayoutState.setLineClamp(lineClamp);
    }

    // Without a top, the block container's margins still collapse with what is after the box, which collapsed through.
    auto& blockContainerStateAfterLayout = containingBlockStates.last();
    // The lines after the box snap to the line grid from where the block container is now, which the inline content of the box changed.
    m_blockLayoutState.setLineGrid(lineGridForInlineContent(blockContainerStateAfterLayout, false));
    // The lines after the box avoid the floats in it too, and the ones from outside the block container, from where its top is now.
    auto offsetInRoot = borderBoxOffsetInRoot(blockContainerStateAfterLayout);
    auto floats = PlacedFloats::List { };
    for (auto& floatItem : m_blockLayoutState.ensurePlacedFloats(root().layoutBox()).list()) {
        auto inlineContentFloat = inlineContentFloats.list().findIf([&](auto& inlineContentFloat) {
            return inlineContentFloat.layoutBoxIfExists() && inlineContentFloat.layoutBoxIfExists() == floatItem.layoutBoxIfExists();
        });
        floats.append(inlineContentFloat != notFound ? inlineContentFloats.list()[inlineContentFloat] : intrudingFloat(floatItem, blockContainerStateAfterLayout, -offsetInRoot));
    }
    inlineContentFloats.clear();
    for (auto& floatItem : floats)
        inlineContentFloats.add(WTF::move(floatItem));
    auto& marginCollapse = m_blockLayoutState.marginCollapse();
    auto& geometry = result.boxes.last().geometry;
    // Its fragment fills the rest of the fragmentainer, and the margins adjoining the break are truncated (css-break-3 §5.2).
    if (breaksInside || breaksAfter)
        return { geometry, BoxGeometry::borderBoxTop(geometry) + geometry.borderBoxHeight(), { }, boxLineCount, false, breaksInside, breaksAfter };
    auto marginsCollapseWithBlockContainerTop = !blockContainerStateAfterLayout.borderBoxLogicalTop;
    auto marginState = BlockLayoutState::MarginState { };
    marginState.adjoiningMargins = marginCollapse.adjoiningMargins();
    marginState.atBlockContainerStart = marginsCollapseWithBlockContainerTop;
    marginState.blockContainerMarginBeforeCollapsesWithContent = marginsCollapseWithBlockContainerTop;
    return {
        geometry,
        marginsCollapseWithBlockContainerTop ? lineLogicalTop : marginCollapse.logicalTop() - *blockContainerStateAfterLayout.borderBoxLogicalTop,
        marginState,
        boxLineCount
    };
}

// block-step-size rounds the margin box block size up to a multiple of the step, the extra space going to the margins (css-rhythm-1 §2).
// Only the margin box insertion is supported, as on the render tree path.
static std::optional<LayoutUnit> blockStepSize(const RenderBox& box)
{
    CheckedRef style = box.style();
    auto blockStepSize = style->blockStepSize().tryLength();
    if (!blockStepSize || !BlockStepSizing::childHasSupportedStyle(style.get()))
        return { };
    return Style::evaluate<LayoutUnit>(*blockStepSize, style->usedZoomForLength());
}

// A box gets clearance once its margins collapsed, which takes them out of its parent's block-start margin: the outermost of the block
// containers waiting for their top that has clear goes below the floats when its hypothetical position, where the margins put it, is above
// them, without the margins of a block container inside it that goes below floats too (CSS 2.2 §9.5.2, §8.3.1). The ones around it go to
// where the margins before it put them, and the ones inside it go with it, or below the floats they clear from there, where the floats
// waiting for a block container's top are where that block container's top is.
auto BlockFormattingContext::borderBoxLogicalTopsWaitingForTop(std::span<const ContainingBlockState* const> statesWaitingForTop, LayoutUnit marginsLogicalBottom) const -> BorderBoxLogicalTops
{
    auto count = statesWaitingForTop.size();
    auto tops = BorderBoxLogicalTops { };
    tops.borderBoxLogicalTops.fill(marginsLogicalBottom, count);
    tops.hasClearance.fill(false, count);
    auto outermostClearedIndex = std::optional<size_t> { };
    auto hypotheticalBorderBoxLogicalTop = marginsLogicalBottom;
    for (size_t index = 0; index < count; ++index) {
        auto& clearance = statesWaitingForTop[index]->clearance;
        if (!clearance || hypotheticalBorderBoxLogicalTop >= clearance->floatsLogicalBottomFor(hypotheticalBorderBoxLogicalTop))
            continue;
        outermostClearedIndex = index;
        hypotheticalBorderBoxLogicalTop = clearance->marginsBeforeLogicalBottom;
    }
    if (!outermostClearedIndex)
        return tops;

    auto& clearance = *statesWaitingForTop[*outermostClearedIndex]->clearance;
    auto containingBlocksLogicalTop = clearance.marginsBeforeLogicalBottom;
    auto borderBoxLogicalTop = clearance.floatsLogicalBottomFor(containingBlocksLogicalTop);
    for (auto index = *outermostClearedIndex + 1; index < count; ++index)
        tops.borderBoxLogicalTops[index] = containingBlocksLogicalTop;
    tops.borderBoxLogicalTops[*outermostClearedIndex] = borderBoxLogicalTop;
    tops.hasClearance[*outermostClearedIndex] = true;
    for (auto index = *outermostClearedIndex; index--;) {
        if (auto& innerClearance = statesWaitingForTop[index]->clearance) {
            auto floatsLogicalBottom = innerClearance->floatsLogicalBottomFor([&](const RenderBox& blockContainer) {
                for (auto outerIndex = index + 1; outerIndex < count; ++outerIndex) {
                    CheckedRef outerBlockContainer = statesWaitingForTop[outerIndex]->blockContainer;
                    if (&blockContainer == outerBlockContainer.ptr() || blockContainer.isDescendantOf(outerBlockContainer.ptr()))
                        return tops.borderBoxLogicalTops[outerIndex];
                }
                return containingBlocksLogicalTop;
            });
            if (borderBoxLogicalTop < floatsLogicalBottom) {
                borderBoxLogicalTop = floatsLogicalBottom;
                tops.hasClearance[index] = true;
            }
        }
        tops.borderBoxLogicalTops[index] = borderBoxLogicalTop;
    }
    return tops;
}

// The block containers waiting for their top, from the innermost one.
Vector<const ContainingBlockState*> BlockFormattingContext::statesWaitingForTop() const
{
    auto states = Vector<const ContainingBlockState*> { };
    for (auto& containingBlockState : m_blockLayoutState.containingBlockStates() | std::views::reverse) {
        if (containingBlockState.borderBoxLogicalTop)
            break;
        states.append(&containingBlockState);
    }
    return states;
}

// Where resolveBorderBoxLogicalTops would put the next box, without clearance of its own, and the block containers waiting for their top. A
// box that separates margins ends the block-start sides of the quirk containers, whose margins then count, the box's own included.
auto BlockFormattingContext::hypotheticalPosition(EndsQuirkContainerBlockStartSides endsQuirkContainerBlockStartSides) const -> HypotheticalPosition
{
    auto& marginCollapse = m_blockLayoutState.marginCollapse();
    auto marginsLogicalBottom = endsQuirkContainerBlockStartSides == EndsQuirkContainerBlockStartSides::Yes ? marginCollapse.collapsedLogicalBottomAtContent() : marginCollapse.collapsedLogicalBottom();
    auto states = statesWaitingForTop();
    auto tops = borderBoxLogicalTopsWaitingForTop(states, marginsLogicalBottom);
    auto position = HypotheticalPosition { states.isEmpty() ? marginsLogicalBottom : tops.borderBoxLogicalTops.first(), { } };
    for (size_t index = 0; index < states.size(); ++index)
        position.blockContainerLogicalTops.append({ states[index]->blockContainer, tops.borderBoxLogicalTops[index] });
    return position;
}

// The floats placed so far, where the ones waiting for their block container's top are where that top would be at the hypothetical position
// of the next box.
PlacedFloats BlockFormattingContext::floatsAtHypotheticalPosition(const HypotheticalPosition& position) const
{
    auto& pendingFloats = m_blockLayoutState.pendingFloats();
    auto floats = PlacedFloats { root().layoutBox() };
    for (auto& floatItem : m_blockLayoutState.placedFloats()->list()) {
        auto pending = pendingFloats.findIf([&](auto& pending) {
            return pending.floatBoxes.containsIf([&](auto& floatBox) {
                return floatBox.ptr() == floatItem.layoutBoxIfExists();
            });
        });
        if (pending == notFound) {
            floats.add(floatItem);
            continue;
        }
        // They go with the innermost block container around them that waits for its top (placePendingFloats).
        CheckedRef blockContainer = pendingFloats[pending].blockContainer;
        auto borderBoxLogicalTop = position.borderBoxLogicalTop;
        for (auto& [outerBlockContainer, outerBorderBoxLogicalTop] : position.blockContainerLogicalTops) {
            if (blockContainer.ptr() == outerBlockContainer.ptr() || blockContainer->isDescendantOf(outerBlockContainer.ptr())) {
                borderBoxLogicalTop = outerBorderBoxLogicalTop;
                break;
            }
        }
        floats.add(movedFloat(floatItem, { 0_lu, borderBoxLogicalTop - pendingFloats[pending].provisionalBorderBoxLogicalTop }, floatItem.layoutBoxIfExists()));
    }
    return floats;
}

// The content box of a border box, which the scrollbars take space from, up to all of the padding box (RenderBox::paddingBoxWidth). The
// border box stays the sum of its parts, which a padding the box does not use (a table with collapsed borders) leaves negative.
static void setContentBoxInlineSize(BoxGeometry& geometry, LayoutUnit borderBoxInlineSize)
{
    auto scrollbarInlineSize = std::min(geometry.horizontalSpaceForScrollbar(), std::max(0_lu, borderBoxInlineSize - geometry.horizontalBorder()));
    geometry.setHorizontalSpaceForScrollbar(scrollbarInlineSize);
    geometry.setContentBoxWidth(borderBoxInlineSize - geometry.horizontalBorderAndPadding() - scrollbarInlineSize);
}

static void setContentBoxBlockSize(BoxGeometry& geometry, LayoutUnit borderBoxBlockSize)
{
    auto scrollbarBlockSize = std::min(geometry.verticalSpaceForScrollbar(), std::max(0_lu, borderBoxBlockSize - geometry.verticalBorder()));
    geometry.setVerticalSpaceForScrollbar(scrollbarBlockSize);
    geometry.setContentBoxHeight(borderBoxBlockSize - geometry.verticalBorderAndPadding() - scrollbarBlockSize);
}

static bool decidesItsOwnInlineSize(const RenderBox&, WritingMode);

// The inline size a box whose own formatting context decides it gets from the space beside the floats, which the block formatting context
// computes for it: an auto one, which stretches into the space or fits the content into it (RenderBox::shrinkToAvoidFloats), and stretch
// (RenderBox::computeSizingKeywordLogicalWidthUsing). Not the one of a table, which shrinks into the space itself, or of a replaced element.
static bool hasInlineSizeFromSpaceBesideFloats(const RenderBox& box, WritingMode writingMode)
{
    // An orthogonal box gets the size in the root's inline axis from its own layout, its block size.
    if (is<RenderTable>(box) || box.isRenderReplaced() || box.writingMode().isOrthogonal(writingMode))
        return false;
    CheckedRef style = box.style();
    return style->logicalWidth(writingMode).isAuto() || style->logicalWidth(writingMode).isStretch() || style->logicalMinWidth(writingMode).isStretch() || style->logicalMaxWidth(writingMode).isStretch();
}

// The stretch inline size, min inline size or max inline size of a block-level replaced element, which its own formatting context resolves to the
// stretch-fit inline size the block formatting context gives it, the one in the space beside the floats (RenderReplaced::computeReplacedLogicalWidthUsing).
// Not -webkit-fill-available, which takes the containing block's, nor in an orthogonal flow, where the floats are in the box's block axis.
static bool hasStretchFitInlineSizeBesideFloats(const RenderBox& box, WritingMode writingMode)
{
    if (!(box.isRenderReplaced() || box.isRenderOrLegacyRenderSVGRoot()) || box.isFloating() || box.writingMode().isOrthogonal(writingMode))
        return false;
    CheckedRef style = box.style();
    auto isStretch = [](auto& size) {
        return size.isStretch() && !size.isFillAvailable();
    };
    return isStretch(style->logicalWidth(writingMode)) || isStretch(style->logicalMinWidth(writingMode)) || isStretch(style->logicalMaxWidth(writingMode));
}

// The stretch-fit inline size of a border box in a space beside the floats in the content box of the containing block: a float may sit in a
// positive margin, and a negative one adds to it.
static LayoutUnit stretchFitBorderBoxInlineSizeInSpace(LayoutUnit spaceStart, LayoutUnit spaceEnd, LayoutUnit contentBoxStart, LayoutUnit contentBoxEnd, LayoutUnit marginStart, LayoutUnit marginEnd)
{
    auto marginInFloats = [](LayoutUnit margin, LayoutUnit floatsInlineSize) {
        return std::min(std::max(0_lu, margin), floatsInlineSize);
    };
    return spaceEnd - spaceStart - marginStart - marginEnd + marginInFloats(marginStart, spaceStart - contentBoxStart) + marginInFloats(marginEnd, contentBoxEnd - spaceEnd);
}

// A box that establishes a formatting context of its own, a table or a block-level replaced element goes beside the floats before it without
// overlapping their margin boxes, or below them (CSS 2.2 §9.5): from where the margins put it, its hypothetical position, and then at the
// bottom of one float after the other, until it fits the space the floats leave beside its border box. An auto inline size stretches into
// that space (css-sizing-3 §4.2), and the block size depends on it, so the box is laid out again when the space is narrower below the top: at
// most twice for each position. A box that goes below its hypothetical position has clearance: its margins no longer collapse with the ones
// before it (CSS 2.2 §8.3.1). Returns the block size of its content.
template<typename LayoutContent>
std::optional<LayoutUnit> BlockFormattingContext::placeBesideFloats(const RenderBox& box, ContainingBlockState& boxState, LayoutUnit marginsBeforeLogicalBottom, const LayoutContent& layoutContent)
{
    auto& containingBlockState = m_blockLayoutState.containingBlockStates().last();
    // The box separates margins, which puts it where the margins kept at the block-start side of a quirk container count when one of them, its
    // own too, is not quirky.
    auto hypotheticalPosition = this->hypotheticalPosition(EndsQuirkContainerBlockStartSides::Yes);
    auto hypotheticalBorderBoxLogicalTop = hypotheticalPosition.borderBoxLogicalTop;
    auto& pendingFloats = m_blockLayoutState.pendingFloats();
    auto floats = floatsAtHypotheticalPosition(hypotheticalPosition);
    // It goes beside the margin boxes of the floats, not their shapes, which only line boxes wrap around (csswg-drafts issue 1970).
    auto marginBoxFloats = PlacedFloats { root().layoutBox() };
    for (auto& floatItem : floats.list())
        marginBoxFloats.add(floatWithoutShape(floatItem));
    auto& rootState = m_blockLayoutState.containingBlockStates().first();
    auto floatingContext = FloatingContext { root().layoutBox(), marginBoxFloats, { }, rootState.geometry.borderBoxWidth() };

    // The space the floats leave in the content box of the containing block, in its coordinates.
    auto contentBoxStart = containingBlockState.inlineRange.min();
    auto contentBoxEnd = containingBlockState.inlineRange.max();
    auto spaceBetween = [&](LayoutUnit top, LayoutUnit bottom) {
        auto [spaceStart, spaceEnd] = spaceBesideFloats(floatingContext, containingBlockState, top, bottom);
        return spaceOnLineGridColumns(containingBlockState, spaceStart, spaceEnd);
    };

    // Its inline size and margins in a space, and where its border box starts in it, like RenderBlockFlow::determineLogicalLeftPositionForChild:
    // auto margins share the space (RenderBox::computeLogicalWidth with containingBlockAvailableLineWidth), and otherwise a float may sit in
    // a positive start margin, and a negative one pulls the box back only where no float is. A stretch-fit size, of an auto inline size too,
    // goes to the end of the space, or to a positive end margin, and negative margins add to it, while percentages still refer to the
    // containing block.
    CheckedRef style = box.style();
    auto writingMode = root().writingMode();
    CheckedRef containingBlockStyle = containingBlockState.blockContainer->style();
    auto& marginStartLength = style->marginStart(containingBlockStyle->writingMode());
    auto& marginEndLength = style->marginEnd(containingBlockStyle->writingMode());
    auto hasAutoInlineMargin = marginStartLength.isAuto() || marginEndLength.isAuto();
    auto marginFor = [&](auto& length) {
        return length.isAuto() ? 0_lu : Style::evaluateMinimum<LayoutUnit>(length, containingBlockState.inlineRange.size(), style->usedZoomForLength());
    };
    auto marginStart = hasAutoInlineMargin ? 0_lu : marginFor(marginStartLength);
    auto marginEnd = hasAutoInlineMargin ? 0_lu : marginFor(marginEndLength);
    CheckedPtr blockContainer = dynamicDowncast<RenderBlockFlow>(box);
    auto isLaidOutThroughRenderTree = !blockContainer || LayoutIntegration::BlockIntegrationUtils::laysOutThroughRenderTree(*blockContainer);
    auto hasOwnInlineSize = isLaidOutThroughRenderTree && decidesItsOwnInlineSize(box, writingMode);
    // A table with an auto inline size is no wider than the space, which it floors to its min-content size itself (RenderTable::updateLogicalWidth),
    // so it keeps the inline size it has in the containing block when that fits.
    auto shrinksIntoSpace = is<RenderTable>(box) && box.shrinkToAvoidFloats();
    auto hasInlineSizeFromSpace = hasOwnInlineSize && hasInlineSizeFromSpaceBesideFloats(box, writingMode);
    // A replaced element takes the stretch-fit inline size in the space from where it starts, down its block size when that does not depend on
    // its inline size, with the margins it has without the floats (RenderReplaced::computeReplacedLogicalWidthUsing).
    auto hasStretchFitInlineSizeFromSpace = hasStretchFitInlineSizeBesideFloats(box, writingMode);
    auto narrowsDownBlockSize = !hasStretchFitInlineSizeFromSpace || !BlockFormattingUtils::blockSizeBehavesAsAuto(style->logicalHeight(writingMode), containingBlockState.contentBoxBlockSize);
    // The auto margins of an orthogonal box, which are in its block axis, share the containing block, not the space beside the floats
    // (RenderBox::computeLogicalHeight with a perpendicular containing block).
    auto autoMarginsInlineSize = [&](LayoutUnit spaceInlineSize) {
        return box.writingMode().isOrthogonal(writingMode) ? containingBlockState.inlineRange.size() : spaceInlineSize;
    };
    struct Placement {
        BoxGeometry geometry;
        LayoutUnit spaceStart;
        LayoutUnit spaceEnd;
        std::optional<LayoutUnit> borderBoxInlineSize { };
        std::optional<LayoutUnit> stretchFitBorderBoxInlineSize { };
    };
    auto laidOutState = std::optional<ContainingBlockState> { };
    auto laidOutContentBlockSize = std::optional<LayoutUnit> { };
    auto laidOutGivenBorderBoxInlineSize = std::optional<LayoutUnit> { };
    auto laidOutGivenStretchFitBorderBoxInlineSize = std::optional<LayoutUnit> { };
    // The content of a box in a line grid snaps to it from where the box is, and the content of a box in a fragmentainer breaks where its end
    // is from there, so a box that would go elsewhere is laid out again there.
    auto contentDependsOnPosition = (containingBlockState.lineGrid && !box.isUnsplittableForPagination()) || (m_fragmentainer && hasFragmentableContent(box)) || hasContentFragmentedByRenderTree(box, m_fragmentainer);
    auto layoutBorderBoxLogicalTop = hypotheticalBorderBoxLogicalTop;
    auto laidOutBorderBoxLogicalTop = std::optional<LayoutUnit> { };
    auto containingBlockBorderBoxInlineSize = std::optional<LayoutUnit> { };
    // An auto start margin is in the space, and so is the start margin -webkit-center centers the box with, a float may sit in a positive one,
    // and a negative one pulls the box back only where no float is (RenderBlockFlow::determineLogicalLeftPositionForChild).
    auto borderBoxStartInSpace = [&](LayoutUnit spaceStart, const BoxGeometry& geometry) {
        if (marginStartLength.isAuto() || containingBlockStyle->textAlign() == Style::TextAlign::WebKitCenter)
            return spaceStart + geometry.marginStart();
        if (spaceStart > contentBoxStart)
            return std::max(contentBoxStart + geometry.marginStart(), spaceStart);
        return contentBoxStart + geometry.marginStart();
    };
    auto placementIn = [&](LayoutUnit spaceStart, LayoutUnit spaceEnd) {
        auto geometry = boxState.geometry;
        auto stretchFitInlineSize = stretchFitBorderBoxInlineSizeInSpace(spaceStart, spaceEnd, contentBoxStart, contentBoxEnd, marginStart, marginEnd);
        if (!hasOwnInlineSize) {
            computeInlineSizeAndMargins(box, containingBlockState, geometry, stretchFitInlineSize + marginStart + marginEnd);
            // The margins that align it share the space, which a float in a margin does not add to (RenderBox::computeInlineDirectionMargins
            // with containingBlockAvailableLineWidth).
            auto [alignedMarginStart, alignedMarginEnd] = BlockFormattingUtils::inlineMargins(box, geometry.borderBoxWidth(), containingBlockState.inlineRange.size(), containingBlockStyle, autoMarginsInlineSize(spaceEnd - spaceStart));
            geometry.setHorizontalMargin({ alignedMarginStart, alignedMarginEnd });
            // Where it goes in the space, which -webkit-line-align puts its lines on the columns of the line grid from.
            geometry.setLeft(borderBoxStartInSpace(spaceStart, geometry) + BlockFormattingUtils::justifySelfOffset(box, geometry.borderBoxWidth(), geometry.marginStart(), geometry.marginEnd(), containingBlockState.inlineRange.size(), containingBlockStyle));
            return Placement { WTF::move(geometry), spaceStart, spaceEnd };
        }
        auto borderBoxInlineSize = std::optional<LayoutUnit> { };
        if (shrinksIntoSpace && containingBlockBorderBoxInlineSize && stretchFitInlineSize < *containingBlockBorderBoxInlineSize)
            borderBoxInlineSize = stretchFitInlineSize;
        else if (hasInlineSizeFromSpace) {
            // Its own formatting context would take the space beside the floats from the containing block, where the block formatting
            // context keeps them.
            computeInlineSizeAndMargins(box, containingBlockState, geometry, stretchFitInlineSize + marginStart + marginEnd);
            borderBoxInlineSize = geometry.borderBoxWidth();
        }
        auto stretchFitInlineSizeFromSpace = std::optional<LayoutUnit> { };
        if (hasStretchFitInlineSizeFromSpace)
            stretchFitInlineSizeFromSpace = stretchFitBorderBoxInlineSizeInSpace(spaceStart, spaceEnd, contentBoxStart, contentBoxEnd, marginFor(marginStartLength), marginFor(marginEndLength));
        return Placement { WTF::move(geometry), spaceStart, spaceEnd, borderBoxInlineSize, stretchFitInlineSizeFromSpace };
    };
    // The box laid out for a placement, and its border box block size.
    auto layoutFor = [&](const Placement& placement) {
        auto hasInlineSize = [&] {
            if (hasOwnInlineSize)
                return laidOutGivenBorderBoxInlineSize == placement.borderBoxInlineSize && laidOutGivenStretchFitBorderBoxInlineSize == placement.stretchFitBorderBoxInlineSize;
            return laidOutState->geometry.borderBoxWidth() == placement.geometry.borderBoxWidth();
        };
        if (laidOutState && hasInlineSize() && (!contentDependsOnPosition || laidOutBorderBoxLogicalTop == layoutBorderBoxLogicalTop))
            return laidOutState->geometry.borderBoxHeight();
        auto state = containingBlockStateFor(box, placement.geometry, containingBlockState);
        state.margins = boxState.margins;
        if (contentDependsOnPosition)
            state.borderBoxLogicalTop = layoutBorderBoxLogicalTop;
        laidOutContentBlockSize = layoutContent(state, placement.borderBoxInlineSize, placement.stretchFitBorderBoxInlineSize).first;
        state.borderBoxLogicalTop = { };
        laidOutBorderBoxLogicalTop = layoutBorderBoxLogicalTop;
        laidOutGivenBorderBoxInlineSize = placement.borderBoxInlineSize;
        laidOutGivenStretchFitBorderBoxInlineSize = placement.stretchFitBorderBoxInlineSize;
        if (!state.isLaidOutThroughRenderTree)
            computeBlockSize(box, laidOutContentBlockSize.value_or(0_lu), containingBlockState, state.geometry);
        laidOutState = WTF::move(state);
        return laidOutState->geometry.borderBoxHeight();
    };
    // Whether the border box fits the space beside the floats at a position, for its whole block size, which it is laid out for. Floats
    // further down narrow that space, which an auto inline size then stretches into, once more at most.
    auto placementAt = [&](LayoutUnit top) -> std::pair<Placement, bool> {
        layoutBorderBoxLogicalTop = top;
        auto [spaceStart, spaceEnd] = spaceBetween(top, top);
        auto placement = placementIn(spaceStart, spaceEnd);
        auto blockSize = layoutFor(placement);
        for (auto attempt = 0; narrowsDownBlockSize && attempt < 2; ++attempt) {
            auto [rangeStart, rangeEnd] = spaceBetween(top, top + blockSize);
            if (rangeStart == placement.spaceStart && rangeEnd == placement.spaceEnd)
                break;
            placement = placementIn(rangeStart, rangeEnd);
            blockSize = layoutFor(placement);
        }
        std::tie(placement.spaceStart, placement.spaceEnd) = spaceBetween(top, top + blockSize);
        if (placement.spaceStart == contentBoxStart && placement.spaceEnd == contentBoxEnd)
            return { WTF::move(placement), true };
        // Beside a float at the end, the start margin takes the part of the space that the floats at the start leave in it. Floats past the
        // content box leave no space, which an empty box still fits.
        auto spaceInlineSize = std::max(0_lu, placement.spaceEnd - placement.spaceStart);
        auto borderBoxInlineSize = laidOutState->geometry.borderBoxWidth();
        if (placement.spaceEnd >= contentBoxEnd)
            return { WTF::move(placement), borderBoxInlineSize <= spaceInlineSize };
        auto usedMarginStart = !hasAutoInlineMargin ? marginStart : hasOwnInlineSize ? BlockFormattingUtils::inlineMargins(box, borderBoxInlineSize, autoMarginsInlineSize(spaceInlineSize), containingBlockStyle).first : placement.geometry.marginStart();
        auto floatsAtStart = placement.spaceStart - contentBoxStart;
        auto marginStartInSpace = std::max(usedMarginStart, floatsAtStart) - floatsAtStart;
        return { WTF::move(placement), marginStartInSpace + borderBoxInlineSize <= spaceInlineSize };
    };
    auto nextFloatLogicalBottom = [&](LayoutUnit top) -> std::optional<LayoutUnit> {
        auto bottom = std::optional<LayoutUnit> { };
        for (auto& floatItem : floats.list()) {
            auto floatBottom = floatItem.absoluteRectWithMargin().bottom();
            if (floatBottom > top && (!bottom || floatBottom < *bottom))
                bottom = floatBottom;
        }
        return bottom;
    };

    if (shrinksIntoSpace) {
        layoutFor(placementIn(contentBoxStart, contentBoxEnd));
        containingBlockBorderBoxInlineSize = laidOutState->geometry.borderBoxWidth();
    }

    auto borderBoxLogicalTop = hypotheticalBorderBoxLogicalTop;
    // Its clear comes first.
    if (box.layoutBox().hasFloatClear()) {
        if (auto floatsLogicalBottom = floatingContextForSidesOf(box, floats).blockEndOfFloatsToClear(box.layoutBox()))
            borderBoxLogicalTop = std::max(borderBoxLogicalTop, floatsLogicalBottom->value());
    }
    auto [placement, fits] = placementAt(borderBoxLogicalTop);
    while (!fits) {
        auto nextTop = nextFloatLogicalBottom(borderBoxLogicalTop);
        if (!nextTop)
            break;
        borderBoxLogicalTop = *nextTop;
        std::tie(placement, fits) = placementAt(borderBoxLogicalTop);
    }
    layoutFor(placement);
    boxState = WTF::move(*laidOutState);
    auto& geometry = boxState.geometry;
    // The layout for an earlier space of the same inline size stays, with the margins in this one.
    if (!hasOwnInlineSize)
        geometry.setHorizontalMargin({ placement.geometry.marginStart(), placement.geometry.marginEnd() });
    else {
        // Its own formatting context decided its inline size (layoutIndependentFormattingContextThroughRenderTree): the margins that align it
        // are in the space.
        auto [usedMarginStart, usedMarginEnd] = BlockFormattingUtils::inlineMargins(box, geometry.borderBoxWidth(), containingBlockState.inlineRange.size(), containingBlockStyle, autoMarginsInlineSize(placement.spaceEnd - placement.spaceStart));
        geometry.setHorizontalMargin({ usedMarginStart, usedMarginEnd });
    }
    // Its end margin still takes what makes the equality true in the containing block, past the floats (RenderBox::computeLogicalWidth).
    if (containingBlockState.inlineRange.size() && BlockFormattingUtils::ignoresEndMarginWhenOverConstrained(box, containingBlockStyle))
        geometry.setHorizontalMargin({ geometry.marginStart(), containingBlockState.inlineRange.size() - geometry.borderBoxWidth() - geometry.marginStart() });
    // justify-self moves it from there by the free space in the containing block, not in the space beside the floats.
    geometry.setLeft(borderBoxStartInSpace(placement.spaceStart, geometry) + BlockFormattingUtils::justifySelfOffset(box, geometry.borderBoxWidth(), geometry.marginStart(), geometry.marginEnd(), containingBlockState.inlineRange.size(), containingBlockStyle));
    // Below the hypothetical position the floats put it, as clearance would (resolveBorderBoxLogicalTops).
    if (borderBoxLogicalTop > hypotheticalBorderBoxLogicalTop) {
        if (pendingFloats.isEmpty())
            boxState.clearance = ContainingBlockState::Clearance { borderBoxLogicalTop, { }, marginsBeforeLogicalBottom };
        else
            boxState.clearance = ContainingBlockState::Clearance { LayoutUnit::min(), { { containingBlockState.blockContainer, borderBoxLogicalTop - hypotheticalBorderBoxLogicalTop } }, marginsBeforeLogicalBottom };
    }
    return laidOutContentBlockSize;
}

auto BlockFormattingContext::handleIndependentFormattingContextRoot(const RenderBox& box, BlockLayoutResult& result) -> std::optional<RootContentBreak>
{
    auto rootState = containingBlockStateAtBlockStart(box);
    auto* openRoot = std::exchange(m_openBlockFormattingContextRootToResume, nullptr);
    auto resumedBlockStepExtraSpace = std::exchange(m_blockStepExtraSpaceToResume, std::nullopt);
    if (openRoot) {
        // It keeps the inline position and size it has beside the floats in the fragmentainers before, like in the render tree, where it
        // has one for all its fragments.
        auto geometry = rootState.geometry;
        geometry.setHorizontalMargin({ openRoot->geometry.marginStart(), openRoot->geometry.marginEnd() });
        geometry.setContentBoxWidth(openRoot->geometry.contentBoxWidth());
        geometry.setLeft(BoxGeometry::borderBoxLeft(openRoot->geometry));
        rootState = containingBlockStateFor(box, geometry, m_blockLayoutState.containingBlockStates().last());
        continueFromFragmentainerBefore(rootState, openRoot->consumedBlockSize);
    }
    // Its content breaks in the fragmentainer below the content before it, from where it stopped in the fragmentainer before.
    auto fragmentsContent = m_fragmentainer && hasFragmentableContent(box) && breaksInside(std::span { &rootState, 1 });
    auto rootContentBreak = fragmentsContent ? std::optional { RootContentBreak { } } : std::nullopt;
    auto rootSpaceShortage = std::optional<LayoutUnit> { };
    auto rootUnbreakableBlockSize = LayoutUnit { };
    // Its margins do not collapse with its children's, nor through it, even when it is empty (CSS 2.2 §8.3.1). With a block step, they
    // collapse once the block size is known, which its content, in a formatting context of its own, does not depend on the position for, and
    // so do those of a fieldset, once its own layout has placed its legend, whose block-start margin it takes (RenderBlock::marginBefore).
    auto stepSize = blockStepSize(box);
    // When its content breaks, the render tree rounds its margin box as it is where the margins of its style put it, breaks included, and puts
    // it where the margins with the extra space put it, where it is laid out again, and where its first line may not fit, which takes it to
    // the next fragmentainer, with the extra space in its block-end margin. css-rhythm-1 §2 rounds each fragment instead.
    auto stepsAcrossBreaks = stepSize && m_fragmentainer && breaksInside(std::span { &rootState, 1 }) && (hasFragmentableContent(box) || breaksContentThroughRenderTree(box));
    // A fieldset whose content breaks has the block-start margin of its rendered legend before it is laid out: its content breaks from where its
    // border box is, in the first fragmentainer, the only one with the legend.
    auto fieldsetLegendMarginBefore = box.isFieldset() && fragmentsContent ? std::optional { openRoot || renderedLegendMarginSide(box) != RenderedLegendMarginSide::BlockStart ? 0_lu : renderedLegendMarginBefore(downcast<RenderBlockFlow>(box), rootState.inlineRange.size()) } : std::nullopt;
    // A column set, with no margins, separates the margins around it unless it has no columns, when they collapse through it like through an
    // empty block container, as those of adjacent column spanners do (css-multicol-1 §6.1).
    auto collapsesMarginsOnceLaidOut = (stepSize && !stepsAcrossBreaks) || (box.isFieldset() && !fieldsetLegendMarginBefore) || box.isRenderMultiColumnSet();
    auto measuresBlockSizeAcrossBreaks = false;
    auto contentBlockSizeAcrossBreaks = std::optional<LayoutUnit> { };

    // A block formatting context root the block formatting context lays out adds the boxes in its content to the result, which another layout
    // of it replaces.
    auto resultBoxCount = result.boxes.size();
    auto orthogonalRootIntrinsicContentBlockSize = std::optional<LayoutUnit> { };
    auto fieldsetIntrinsicBorder = std::optional<LayoutUnit> { };
    auto fieldsetIntrinsicMarginBefore = LayoutUnit { };
    auto fieldsetLegendMarginAfter = LayoutUnit { };
    auto resultOutOfFlowBoxCount = result.outOfFlowBoxes.size();
    auto resultInlineContentFragmentCount = result.inlineContentFragments.size();
    auto resultInvisibleBoxCount = result.invisibleBoxes.size();
    auto layoutContent = [&](ContainingBlockState& state, std::optional<LayoutUnit> borderBoxInlineSize, std::optional<LayoutUnit> stretchFitBorderBoxInlineSize) {
        result.boxes.shrink(resultBoxCount);
        result.outOfFlowBoxes.shrink(resultOutOfFlowBoxCount);
        result.inlineContentFragments.shrink(resultInlineContentFragmentCount);
        result.invisibleBoxes.shrink(resultInvisibleBoxCount);
        auto contentBlockSize = std::optional<LayoutUnit> { };
        auto legendMarginBefore = LayoutUnit { };
        auto legendMarginBeforeFromLegend = std::optional<LayoutUnit> { };
        CheckedPtr root = dynamicDowncast<RenderBlockFlow>(box);
        if (CheckedPtr columnSet = dynamicDowncast<RenderMultiColumnSet>(box)) {
            // Its columns, as tall as column balancing or the multi-column container makes them, give it its block size
            // (RenderMultiColumnSet::computeLogicalHeight).
            contentBlockSize = columnSet->availableColumnHeight();
        } else if (root && laysOutOrthogonalRoot(*root)) {
            orthogonalRootIntrinsicContentBlockSize = layoutOrthogonalRoot(*root, m_blockLayoutState.containingBlockStates().last(), state, result);
            contentBlockSize = state.geometry.contentBoxHeight();
            if (root->isFieldset())
                fieldsetIntrinsicBorder = renderedLegendIntrinsicBorder(*root, state.geometry);
        } else if (!root || LayoutIntegration::BlockIntegrationUtils::laysOutThroughRenderTree(*root)) {
            legendMarginBefore = layoutIndependentFormattingContextThroughRenderTree(box, m_blockLayoutState.containingBlockStates().last(), state, borderBoxInlineSize, stretchFitBorderBoxInlineSize);
            contentBlockSize = state.geometry.contentBoxHeight();
        } else if (openRoot && !openRoot->contentBreakToken) {
            // Only the rest of its block size continues from the fragmentainer before, below its content that overflows into this one.
            contentBlockSize = openRoot->overflowingContentBlockSize;
        } else if (!root->firstChild())
            contentBlockSize = BlockFormattingUtils::emptyEditableContentBlockSize(box);
        else if (root->layoutContext().isSkippedContentRootForLayout(*root)) {
            // content-visibility skips its content, which stays as it is, and size containment sizes the box.
            contentBlockSize = 0_lu;
        } else {
            LayoutIntegration::BlockIntegrationUtils::markPercentageHeightDescendantsForLayout(*root, state.contentBoxBlockSize);
            // Its content is in a formatting context of its own; a block formatting context gets a block layout state of its own, with its own
            // text-box-trim only, whose start trim a block-start border or padding keeps from the content after it too, and the last formatted
            // lines of the boxes with trim-end in it.
            auto blockLayoutState = BlockLayoutState { { } };
            blockLayoutState.setLastFormattedLineRoots(Vector { m_blockLayoutState.lastFormattedLineRoots() });
            // -webkit-line-clamp counts the lines in it too, unlike line-clamp, but not those of a fieldset (LineClampUpdater).
            if (auto lineClamp = m_blockLayoutState.lineClamp(); lineClamp && lineClamp->isLegacy && !root->isFieldset())
                blockLayoutState.setLineClamp(lineClamp);
            auto clampsOwnContent = startsLineClampOfRootContent(*root, blockLayoutState);
            if (clampsOwnContent) {
                // Its content continues with what is left of the budget in the fragmentainers after the first one.
                if (openRoot && openRoot->lineClamp)
                    blockLayoutState.setLineClamp(openRoot->lineClamp);
                state.relayoutChildren = true;
            }
            if (root->style().textBoxTrim() != TextBoxTrim::None) {
                auto textBoxTrimState = m_blockLayoutState.textBoxTrimState();
                if (textBoxTrimState.trimsFirstFormattedLine && state.geometry.borderAndPaddingBefore()) {
                    textBoxTrimState.trimsFirstFormattedLine = false;
                    m_blockLayoutState.setTextBoxTrimState(textBoxTrimState);
                }
                blockLayoutState.setTextBoxTrimState(textBoxTrimStateFor(*root, textBoxTrimState));
            }
            // A fieldset puts its rendered legend in its block-start border, which grows to take it, in its first fragment. The border has no
            // possible break point (css-break-3 §4.1): a fieldset whose legend does not fit below the content before it goes to the next
            // fragmentainer with its content, unlike in the render tree, which leaves the legend across the break.
            if (root->isFieldset() && !openRoot) {
                auto [intrinsicBorder, legendMarginBefore] = root->isWritingModeRoot() ? layoutRenderedLegendOfWritingModeRoot(*root, state, result) : layoutRenderedLegend(*root, state, result);
                fieldsetIntrinsicBorder = intrinsicBorder;
                if (renderedLegendMarginSide(*root) == RenderedLegendMarginSide::BlockEnd) {
                    fieldsetLegendMarginAfter = legendMarginBefore;
                    legendMarginBeforeFromLegend = 0_lu;
                } else {
                    fieldsetIntrinsicMarginBefore = legendMarginBefore;
                    legendMarginBeforeFromLegend = legendMarginBefore;
                }
            }
            auto horizontalConstraints = HorizontalConstraints { state.inlineRange.min(), state.inlineRange.size() };
            auto initialBlockLayoutState = blockLayoutState;
            // The render tree path shifts the content instead of laying it out again, which would count its lines again.
            auto initialLegacyLineClamp = LayoutIntegration::BlockIntegrationUtils::legacyLineClamp(box);
            auto layoutRootContent = [&](LayoutUnit shift, std::optional<LayoutUnit> borderBoxStripLogicalTop = { }) {
                auto constraints = ConstraintsForBlockContent { { horizontalConstraints, state.borderAndPaddingBefore + shift }, state.contentBoxBlockSize, state.fillAvailableBlockSize, state.replacedElementAvailableBlockSize, state.relayoutChildren };
                auto fragmentainer = std::optional<FragmentainerConstraints> { };
                if (fragmentsContent) {
                    auto rootBlockOffset = m_fragmentainer->rootBlockOffset + *state.borderBoxLogicalTop;
                    // The content of one with a block size of its own is a flow parallel to the content after it (css-break-3 §2.1), which
                    // breaks across the fragmentainers from where the root starts, also past where the root ends, while the root breaks like a
                    // block container of that block size.
                    if (auto* fragmentedContentLayout = integrationUtils().fragmentedContentLayout(); fragmentedContentLayout && (borderBoxStripLogicalTop || hasBlockSizeOfItsOwn(box)))
                        return (*fragmentedContentLayout)(*root, blockLayoutState, constraints, state.geometry, rootLineGridForNestedRoot(state), borderBoxStripLogicalTop.value_or(m_fragmentainer->stripLogicalTop + rootBlockOffset), m_fragmentainer->appliesForcedBreaks);
                    fragmentainer = FragmentainerConstraints { m_fragmentainer->blockSize, m_fragmentainer->type, rootBlockOffset, m_fragmentainerHasContent, m_fragmentainer->appliesForcedBreaks, false, m_fragmentainer->stripLogicalTop };
                    fragmentainer->breaksLikePages = m_fragmentainer->breaksLikePages;
                }
                auto lineGrid = rootLineGridForNestedRoot(state);
                // A multi-column container in columns, which the columns slice where it is, breaks its content across them, like the render tree:
                // the column spanners break like any box, and the column sets are sliced like boxes with no content.
                if (m_fragmentainer && !fragmentsContent && root->multiColumnFlow() && hasContentFragmentedByRenderTree(*root, m_fragmentainer) && state.borderBoxLogicalTop) {
                    if (auto* fragmentedContentLayout = integrationUtils().fragmentedContentLayout()) {
                        auto borderBoxStripLogicalTop = m_fragmentainer->stripLogicalTop + m_fragmentainer->rootBlockOffset + *state.borderBoxLogicalTop;
                        return layoutContentOfRoot(*root, constraints, blockLayoutState, lineGrid, [&] {
                            return (*fragmentedContentLayout)(*root, blockLayoutState, constraints, state.geometry, lineGrid, borderBoxStripLogicalTop, m_fragmentainer->appliesForcedBreaks);
                        });
                    }
                }
                return layoutContentOfRoot(*root, constraints, blockLayoutState, lineGrid, [&] {
                    return BlockFormattingContext { *root, integrationUtils(), blockLayoutState }.layout(constraints, state.geometry, lineGrid, fragmentainer, openRoot ? openRoot->contentBreakToken.get() : nullptr);
                });
            };
            auto rootResult = clampsOwnContent ? layoutContentOfRootWithItsLineClamp(*root, blockLayoutState, initialBlockLayoutState, state.borderAndPaddingBefore, [&] {
                return layoutRootContent({ });
            }) : layoutRootContent({ });
            // Whether none of the content fits below the content before the root, which does not depend on where align-content moves it.
            auto isBreakBeforeContent = rootResult.isBreakBeforeContent;
            // align-content moves the content as a unit in the block size the root gets from that of its content, where it is laid out again,
            // but not one at least as tall as a fragmentainer, like the render tree does (RenderBlockFlow::layoutBlock), and not a fieldset's
            // rendered legend, which is in its border, not in its content box (css-align-3 §5.4), unlike in the render tree.
            if (!root->style().alignContent().isNormal()) {
                auto geometry = state.geometry;
                computeBlockSize(box, rootResult.intrinsicContentBlockSize, m_blockLayoutState.containingBlockStates().last(), geometry);
                auto isAligned = !m_fragmentainer || geometry.borderBoxHeight() < m_fragmentainer->wholeBlockSize();
                if (auto shift = isAligned ? BlockFormattingUtils::alignContentShift(box, geometry.contentBoxHeight() - rootResult.intrinsicContentBlockSize) : 0_lu) {
                    blockLayoutState = initialBlockLayoutState;
                    LayoutIntegration::BlockIntegrationUtils::restoreLegacyLineClamp(box, initialLegacyLineClamp);
                    rootResult = layoutRootContent(shift);
                }
            }
            // The block size its content gives it across the breaks, which the render tree has for the box, from the start of the next
            // fragmentainer when none of its content fits below the content before it, which a pagination strut takes it to.
            if (measuresBlockSizeAcrossBreaks) {
                contentBlockSizeAcrossBreaks = std::nullopt;
                auto borderBoxStripLogicalTop = std::optional<LayoutUnit> { };
                if (isBreakBeforeContent && m_fragmentainerHasContent && m_fragmentainer->blockSize)
                    borderBoxStripLogicalTop = m_fragmentainer->stripLogicalTop + *m_fragmentainer->blockSize;
                else if (rootResult.breakToken && !rootResult.breakToken->hasOnlyParallelFlows)
                    borderBoxStripLogicalTop = m_fragmentainer->stripLogicalTop + m_fragmentainer->rootBlockOffset + *state.borderBoxLogicalTop;
                if (borderBoxStripLogicalTop) {
                    blockLayoutState = initialBlockLayoutState;
                    contentBlockSizeAcrossBreaks = layoutRootContent({ }, borderBoxStripLogicalTop).intrinsicContentBlockSize;
                }
            }
            result.boxes.appendVector(WTF::move(rootResult.boxes));
            result.fragmentedBoxes.appendVector(WTF::move(rootResult.fragmentedBoxes));
            result.invisibleBoxes.appendVector(WTF::move(rootResult.invisibleBoxes));
            contentBlockSize = rootResult.intrinsicContentBlockSize;
            result.outOfFlowBoxes.appendVector(WTF::move(rootResult.outOfFlowBoxes));
            result.outOfFlowContainingBlockLineGrids.appendVector(WTF::move(rootResult.outOfFlowContainingBlockLineGrids));
            if (fragmentsContent) {
                result.inlineContentFragments.appendVector(WTF::move(rootResult.inlineContentFragments));
                rootContentBreak = RootContentBreak { WTF::move(rootResult.breakToken), isBreakBeforeContent, rootResult.fragmentainerBlockSize, clampsOwnContent ? blockLayoutState.lineClamp() : std::nullopt };
                rootSpaceShortage = rootResult.spaceShortage;
                rootUnbreakableBlockSize = rootResult.unbreakableBlockSize;
            }
        }
        if (legendMarginBeforeFromLegend)
            legendMarginBefore = *legendMarginBeforeFromLegend;
        return std::pair { contentBlockSize, legendMarginBefore };
    };

    auto contentBlockSize = std::optional<LayoutUnit> { };
    auto legendMarginBefore = LayoutUnit { };
    auto isLaidOut = false;
    auto* placedFloats = m_blockLayoutState.placedFloats();
    auto isAfterFloats = !openRoot && placedFloats && !placedFloats->isEmpty();
    auto blockStepExtraSpace = std::optional<LayoutUnit> { };
    if (stepsAcrossBreaks) {
        auto& geometry = rootState.geometry;
        if (openRoot)
            geometry.setVerticalMargin({ geometry.marginBefore(), openRoot->geometry.marginAfter() });
        else {
            blockStepExtraSpace = resumedBlockStepExtraSpace;
            if (!blockStepExtraSpace) {
                auto initialBlockLayoutState = m_blockLayoutState;
                auto initialRootState = rootState;
                auto marginsBeforeLogicalBottom = m_blockLayoutState.marginCollapse().collapsedLogicalBottomAtContent();
                m_blockLayoutState.marginCollapse().startBlockContainer(rootState, m_blockLayoutState.containingBlockStates().last(), geometry.marginBefore());
                measuresBlockSizeAcrossBreaks = true;
                if (isAfterFloats)
                    contentBlockSize = placeBesideFloats(box, rootState, marginsBeforeLogicalBottom, layoutContent);
                else {
                    resolveBorderBoxLogicalTops(rootState);
                    contentBlockSize = layoutContent(rootState, { }, { }).first;
                }
                measuresBlockSizeAcrossBreaks = false;
                auto borderBoxBlockSize = rootState.geometry.borderBoxHeight();
                if (!rootState.isLaidOutThroughRenderTree) {
                    auto measuredGeometry = rootState.geometry;
                    computeBlockSize(box, contentBlockSizeAcrossBreaks.value_or(contentBlockSize.value_or(0_lu)), m_blockLayoutState.containingBlockStates().last(), measuredGeometry);
                    borderBoxBlockSize = measuredGeometry.borderBoxHeight();
                }
                blockStepExtraSpace = BlockStepSizing::computeExtraSpace(*stepSize, initialRootState.geometry.marginBefore() + borderBoxBlockSize + initialRootState.geometry.marginAfter());
                m_blockLayoutState = WTF::move(initialBlockLayoutState);
                rootState = WTF::move(initialRootState);
            }
            // Not in a block-start margin truncated at an unforced break.
            if (blockStepExtraSpace) {
                auto halfExtraSpace = *blockStepExtraSpace / 2;
                geometry.setVerticalMargin({ geometry.marginBefore() + (m_marginsAdjoinUnforcedBreak ? 0_lu : halfExtraSpace), geometry.marginAfter() + halfExtraSpace });
            }
        }
    }
    auto stepMarginBefore = rootState.geometry.marginBefore();
    auto stepMarginAfter = rootState.geometry.marginAfter();
    if (!collapsesMarginsOnceLaidOut) {
        auto marginsBeforeLogicalBottom = m_blockLayoutState.marginCollapse().collapsedLogicalBottomAtContent();
        m_blockLayoutState.marginCollapse().startBlockContainer(rootState, m_blockLayoutState.containingBlockStates().last(), rootState.geometry.marginBefore() + fieldsetLegendMarginBefore.value_or(0_lu));
        if (isAfterFloats) {
            contentBlockSize = placeBesideFloats(box, rootState, marginsBeforeLogicalBottom, layoutContent);
            isLaidOut = true;
        }
        resolveBorderBoxLogicalTops(rootState);
    } else if (isAfterFloats) {
        // It is laid out beside the floats where the margins of its style put it first, then its margins take what that layout adds to them
        // and it goes beside the floats from where they put it, laid out again for the space there.
        auto initialBlockLayoutState = m_blockLayoutState;
        auto initialRootState = rootState;
        auto layoutContentKeepingLegendMargin = [&](ContainingBlockState& state, std::optional<LayoutUnit> borderBoxInlineSize, std::optional<LayoutUnit> stretchFitBorderBoxInlineSize) {
            auto contentLayoutResult = layoutContent(state, borderBoxInlineSize, stretchFitBorderBoxInlineSize);
            legendMarginBefore = contentLayoutResult.second;
            return contentLayoutResult;
        };
        m_blockLayoutState.marginCollapse().startBlockContainer(rootState, m_blockLayoutState.containingBlockStates().last(), rootState.geometry.marginBefore());
        placeBesideFloats(box, rootState, m_blockLayoutState.marginCollapse().collapsedLogicalBottomAtContent(), layoutContentKeepingLegendMargin);
        auto marginBefore = initialRootState.geometry.marginBefore();
        auto marginAfter = initialRootState.geometry.marginAfter();
        if (stepSize) {
            auto halfExtraSpace = BlockStepSizing::computeExtraSpace(*stepSize, marginBefore + rootState.geometry.borderBoxHeight() + marginAfter) / 2;
            marginBefore += halfExtraSpace;
            marginAfter += halfExtraSpace;
        }
        m_blockLayoutState = WTF::move(initialBlockLayoutState);
        rootState = WTF::move(initialRootState);
        auto marginsBeforeLogicalBottom = m_blockLayoutState.marginCollapse().collapsedLogicalBottomAtContent();
        m_blockLayoutState.marginCollapse().startBlockContainer(rootState, m_blockLayoutState.containingBlockStates().last(), marginBefore + legendMarginBefore);
        contentBlockSize = placeBesideFloats(box, rootState, marginsBeforeLogicalBottom, layoutContent);
        rootState.geometry.setVerticalMargin({ marginBefore, marginAfter });
        resolveBorderBoxLogicalTops(rootState);
        isLaidOut = true;
    }
    if (!isLaidOut)
        std::tie(contentBlockSize, legendMarginBefore) = layoutContent(rootState, { }, { });

    if (stepsAcrossBreaks) {
        rootState.geometry.setVerticalMargin({ stepMarginBefore, stepMarginAfter });
        m_rootBlockStepExtraSpace = blockStepExtraSpace;
    } else if (stepSize && !isAfterFloats) {
        auto& geometry = rootState.geometry;
        if (!rootState.isLaidOutThroughRenderTree)
            computeBlockSize(box, contentBlockSize.value_or(0_lu), m_blockLayoutState.containingBlockStates().last(), geometry);
        auto halfExtraSpace = BlockStepSizing::computeExtraSpace(*stepSize, geometry.marginBefore() + geometry.borderBoxHeight() + geometry.marginAfter()) / 2;
        geometry.setVerticalMargin({ geometry.marginBefore() + halfExtraSpace, geometry.marginAfter() + halfExtraSpace });
        m_blockLayoutState.marginCollapse().startBlockContainer(rootState, m_blockLayoutState.containingBlockStates().last(), geometry.marginBefore());
        resolveBorderBoxLogicalTops(rootState);
    } else if (collapsesMarginsOnceLaidOut && !isAfterFloats) {
        m_blockLayoutState.marginCollapse().startBlockContainer(rootState, m_blockLayoutState.containingBlockStates().last(), rootState.geometry.marginBefore() + legendMarginBefore);
        if (!box.isRenderMultiColumnSet() || contentBlockSize.value_or(0_lu))
            resolveBorderBoxLogicalTops(rootState);
    }
    if (contentBlockSize && rootState.borderBoxLogicalTop)
        m_blockLayoutState.marginCollapse().resetAdjoiningMargins(rootState.contentBoxLogicalTop() + *contentBlockSize);
    if (fieldsetLegendMarginAfter)
        rootState.geometry.setVerticalMargin({ rootState.geometry.marginBefore(), rootState.geometry.marginAfter() + fieldsetLegendMarginAfter });
    m_blockLayoutState.marginCollapse().endBlockContainer(rootState, m_blockLayoutState.containingBlockStates().last());
    placeInContainingBlock(box, WTF::move(rootState), result);
    if (fieldsetIntrinsicBorder) {
        auto& rootBox = result.boxes.last();
        ASSERT(rootBox.renderer.ptr() == &box);
        rootBox.fieldsetIntrinsicBorder = *fieldsetIntrinsicBorder;
        rootBox.fieldsetIntrinsicMarginBefore = fieldsetIntrinsicMarginBefore;
    }
    // Placed like a box its own formatting context sizes, it is one the block formatting context laid out, in its own writing mode.
    if (orthogonalRootIntrinsicContentBlockSize) {
        auto& rootBox = result.boxes.last();
        ASSERT(rootBox.renderer.ptr() == &box);
        rootBox.isLaidOutThroughRenderTree = false;
        rootBox.intrinsicContentBlockSize = *orthogonalRootIntrinsicContentBlockSize;
    }
    if (rootSpaceShortage)
        addSpaceShortage(*rootSpaceShortage);
    addUnbreakableBlockSize(rootUnbreakableBlockSize);
    return rootContentBreak;
}

// The inline size of a box laid out through the render tree that its own formatting context decides: of a table (CSS 2.2 §17.5.2), of a
// replaced element (§10.3.4), of a frameset, which takes the size of the viewport (RenderFrameSet::layout), of a MathML box, which takes the
// width of its content, or centers it in the stretch-fit inline size with display: block (RenderMathMLRow::layoutBlock,
// RenderMathMLMath::layoutBlock), of a box that fits its content, like a float or a button (RenderBox::sizesLogicalWidthToFitContent), or
// that has a sizing keyword inline size, which it resolves with its own intrinsic sizes (css-sizing-3 §5.1), and of an orthogonal box, for
// which it is the block size (css-writing-modes-4 §7.3).
static bool decidesItsOwnInlineSize(const RenderBox& box, WritingMode writingMode)
{
#if ENABLE(MATHML)
    if (box.isRenderMathMLBlock())
        return true;
#endif
    return is<RenderTable>(box) || box.isRenderReplaced() || box.isRenderOrLegacyRenderSVGRoot() || box.isRenderFrameSet() || box.sizesLogicalWidthToFitContent() || BlockFormattingUtils::hasIntrinsicInlineSize(box, writingMode)
        || box.writingMode().isOrthogonal(writingMode) || box.style().aspectRatio().hasRatio();
}

// Everything that belongs to the block formatting context is computed here: the margins, the position, the containing block and, for a box
// whose inline size its own formatting context does not decide, or the stretch inline sizes of a replaced element, the stretch-fit inline size. The rest comes back from the box's own formatting
// context, laid out through the render tree, which lays out its content: the inline size it decides (decidesItsOwnInlineSize), unless it is
// a table that shrinks into the space beside floats (placeBesideFloats), the block size, border and padding, and what it adds to the
// block-start margin, which collapses with the others once the box is laid out.
LayoutUnit BlockFormattingContext::layoutIndependentFormattingContextThroughRenderTree(const RenderBox& box, const ContainingBlockState& containingBlockState, ContainingBlockState& boxState, std::optional<LayoutUnit> borderBoxInlineSize, std::optional<LayoutUnit> stretchFitBorderBoxInlineSize, std::optional<LayoutSize> placedBorderBoxLogicalLeftAndTopInRoot, const BlockBreakToken::PushedFloat::RenderTreeLayout* pushedFloat)
{
    auto containingBlockInlineSize = containingBlockState.inlineRange.size();
    auto& geometry = boxState.geometry;
    auto containingBlockBlockSize = [&] -> std::optional<LayoutUnit> {
        if (box.writingMode().isOrthogonal(root().writingMode()))
            return orthogonalFlowAvailableInlineSpace(containingBlockState);
        // In quirks mode a stretch block size, which takes the block size of the containing block like a percentage, does not look past it.
        if (box.document().inQuirksMode() && BlockFormattingUtils::hasOnlyStretchBlockSizes(box))
            return stretchFitBasis(containingBlockState);
        if (box.isRenderReplaced() && box.document().inQuirksMode())
            return containingBlockState.replacedElementAvailableBlockSize;
        return containingBlockState.contentBoxBlockSize;
    };
    // The one in the content box of the containing block, away from floats.
    auto stretchFitInlineSize = [&] -> std::optional<LayoutUnit> {
        if (stretchFitBorderBoxInlineSize || !hasStretchFitInlineSizeBesideFloats(box, root().writingMode()))
            return stretchFitBorderBoxInlineSize;
        CheckedRef style = box.style();
        CheckedRef containingBlockStyle = containingBlockState.blockContainer->style();
        auto margin = [&](auto& length) {
            return length.isAuto() ? 0_lu : Style::evaluateMinimum<LayoutUnit>(length, containingBlockInlineSize, style->usedZoomForLength());
        };
        auto containingBlockWritingMode = containingBlockStyle->writingMode();
        return containingBlockInlineSize - margin(style->marginStart(containingBlockWritingMode)) - margin(style->marginEnd(containingBlockWritingMode));
    };
    auto constraints = ConstraintsForIndependentFormattingContext {
        .containingBlockInlineSize = containingBlockInlineSize,
        .containingBlockBlockSize = containingBlockBlockSize(),
        .relayoutChildren = containingBlockState.relayoutChildren,
        .borderBoxInlineSize = decidesItsOwnInlineSize(box, root().writingMode()) ? borderBoxInlineSize : std::optional { geometry.borderBoxWidth() },
        .stretchFitBorderBoxInlineSize = stretchFitInlineSize(),
        .marginBefore = geometry.marginBefore(),
        .marginAfter = geometry.marginAfter(),
        .containingBlockMarginBefore = containingBlockState.geometry.marginBefore(),
        .containingBlockMarginAfter = containingBlockState.geometry.marginAfter(),
        // Percentages that look past the box to a table cell behave as auto (RenderBox::computePercentageLogicalHeight).
        .contentPercentageBasis = containingBlockIsTableCell(containingBlockState) == BlockFormattingUtils::ContainingBlockIsTableCell::Yes ? std::nullopt : containingBlockState.contentBoxBlockSize,
        .containingBlockAvailableBlockSize = containingBlockState.fillAvailableBlockSize,
        .containingBlockAvailableBlockSizeIncludingMarginBorderPadding = containingBlockState.replacedElementAvailableBlockSize
    };
    if (auto borderBoxSize = replacedBorderBoxSize(box, containingBlockState, geometry, constraints)) {
        constraints.borderBoxInlineSize = borderBoxSize->width();
        constraints.borderBoxBlockSize = borderBoxSize->height();
    }
    // Its content snaps to the line grid around it from where the box is (a block is placed before its layout).
    auto offsetInRoot = [&] {
        if (placedBorderBoxLogicalLeftAndTopInRoot)
            return *placedBorderBoxLogicalLeftAndTopInRoot;
        return logicalLeftAndTopInRoot(inlineStartInRoot(containingBlockState, BoxGeometry::borderBoxLeft(geometry), geometry.borderBoxWidth()), geometry.borderBoxWidth(), borderBoxOffsetInRoot(boxState).height());
    };
    // And its content breaks across the pages from there, also that of a flex container, which only avoids breaks inside it where it starts
    // while it fits in a fragmentainer.
    if (hasContentFragmentedByRenderTree(box, m_fragmentainer))
        constraints.borderBoxStripLogicalTop = m_fragmentainer->stripLogicalTop + m_fragmentainer->rootBlockOffset + offsetInRoot().height();
    auto lineGrid = std::optional<LineGridInLayoutState> { };
    auto layout = [&] {
        // The containing block of a float that went to the next fragmentainer is not in the states there yet, where the line grids stay.
        if (pushedFloat) {
            lineGrid = pushedFloat->lineGrid;
            if (lineGrid)
                lineGrid->boxBorderBoxOffset = offsetInLayoutState(offsetInRoot());
        } else
            lineGrid = lineGridForBoxLaidOutThroughRenderTree(box, containingBlockState, offsetInRoot());
        auto layoutResult = integrationUtils().layoutIndependentFormattingContext(box, constraints, lineGrid);
        geometry.setBorder(layoutResult.border);
        geometry.setPadding(layoutResult.padding);
        setContentBoxInlineSize(geometry, layoutResult.borderBoxInlineSize);
        setContentBoxBlockSize(geometry, layoutResult.borderBoxBlockSize);
        CheckedRef containingBlockStyle = containingBlockState.blockContainer->style();
        auto [marginStart, marginEnd] = BlockFormattingUtils::inlineMargins(box, layoutResult.borderBoxInlineSize, containingBlockInlineSize, containingBlockStyle);
        geometry.setHorizontalMargin({ marginStart, marginEnd });
        computeLogicalLeft(box, containingBlockState, geometry);
        return layoutResult.legendMarginBefore;
    };
    auto legendMarginBefore = layout();
    boxState.borderAndPaddingBefore = geometry.borderAndPaddingBefore();
    boxState.isLaidOutThroughRenderTree = true;
    return legendMarginBefore;
}

// Whether the percentage block sizes of a box resolve against a table cell, through anonymous blocks (like BlockIntegrationUtils'
// percentagesResolveAgainstTableCell), where the render tree has a quirk for replaced elements.
static bool percentagesResolveAgainstTableCell(const RenderBox& containingBlock)
{
    CheckedPtr<const RenderBox> ancestor = &containingBlock;
    while (ancestor && ancestor->isAnonymousBlock())
        ancestor = ancestor->containingBlock();
    return ancestor && ancestor->isRenderTableCell();
}

// The size of a replaced element in normal flow or floating, from its natural size, which is all its own formatting context reads
// (ReplacedGeometry). An SVG root, the root of the formatting context of its SVG content, sizes itself, and for now so do one orthogonal to its
// containing block and one whose percentage block sizes reach a table cell.
std::optional<LayoutSize> BlockFormattingContext::replacedBorderBoxSize(const RenderBox& box, const ContainingBlockState& containingBlockState, const BoxGeometry& geometry, const ConstraintsForIndependentFormattingContext& constraints) const
{
    CheckedPtr replaced = dynamicDowncast<RenderReplaced>(box);
    if (!replaced || replaced->isRenderOrLegacyRenderSVGRoot() || box.writingMode().isOrthogonal(root().writingMode()))
        return { };
    if (percentagesResolveAgainstTableCell(containingBlockState.blockContainer) && box.hasRelativeLogicalHeight())
        return { };
    LayoutIntegration::BlockIntegrationUtils::registerPercentageBlockSizeReplacedElement(box);
    auto inlineBorderAndPadding = geometry.horizontalBorderAndPadding();
    auto blockBorderAndPadding = geometry.verticalBorderAndPadding();
    auto stretchFitInlineSize = constraints.stretchFitBorderBoxInlineSize.value_or([&] {
        CheckedRef style = box.style();
        auto margin = [&](auto& length) {
            return length.isAuto() ? 0_lu : Style::evaluateMinimum<LayoutUnit>(length, constraints.containingBlockInlineSize, style->usedZoomForLength());
        };
        return constraints.containingBlockInlineSize - margin(style->marginStart()) - margin(style->marginEnd());
    }());
    auto stretchBlockSizes = stretchFitBorderBoxBlockSizes(geometry, containingBlockState);
    auto replacedContainingBlock = ReplacedGeometry::ContainingBlock {
        .renderer = containingBlockState.blockContainer,
        .inlineSize = constraints.containingBlockInlineSize,
        .percentageBasis = constraints.containingBlockBlockSize,
        .stretchFitBorderBoxInlineSize = stretchFitInlineSize,
        .stretchBorderBoxBlockSize = stretchBlockSizes.stretch,
        .fillAvailableBorderBoxBlockSize = stretchBlockSizes.fillAvailable,
        .defaultObjectSize = { constraints.containingBlockInlineSize, containingBlockState.replacedElementAvailableBlockSize },
        .tableCellAvailableBlockSize = BlockFormattingUtils::replacedPercentageBlockSizeReachesTableCell(box) ? constraints.containingBlockBlockSize : std::nullopt
    };
    auto replacedGeometry = ReplacedGeometry { *replaced, replacedContainingBlock, inlineBorderAndPadding, blockBorderAndPadding };
    auto contentBoxInlineSize = replacedGeometry.contentBoxInlineSize();
    return LayoutSize { contentBoxInlineSize + inlineBorderAndPadding, replacedGeometry.contentBoxBlockSize(contentBoxInlineSize) + blockBorderAndPadding };
}

// The size of an out-of-flow replaced element (css-position-3 §4.3): like one in normal flow (CSS 2.2 §10.3.8, §10.6.5), with percentages of the
// padding box of the containing block, into which an automatic inline size without a natural one stretches, less the insets when neither is auto,
// and stretch into the inset-modified containing block.
std::optional<LayoutSize> BlockFormattingContext::outOfFlowReplacedBorderBoxSize(const RenderBox& box, const OutOfFlowContainingBlock& containingBlock, const OutOfFlowGeometry& outOfFlowGeometry, const BoxGeometry& geometry) const
{
    CheckedPtr replaced = dynamicDowncast<RenderReplaced>(box);
    if (!replaced || replaced->isRenderOrLegacyRenderSVGRoot() || box.writingMode().isOrthogonal(containingBlock.writingMode))
        return { };
    CheckedRef style = box.style();
    auto zoom = style->usedZoomForLength();
    auto& insetStart = style->logicalLeft();
    auto& insetEnd = style->logicalRight();
    auto hasBothInlineInsets = !insetStart.isAuto() && !insetEnd.isAuto();
    auto insetModifiedInlineSize = containingBlock.inlineSize;
    if (hasBothInlineInsets)
        insetModifiedInlineSize -= Style::evaluate<LayoutUnit>(insetStart, containingBlock.inlineSize, zoom) + Style::evaluate<LayoutUnit>(insetEnd, containingBlock.inlineSize, zoom);
    auto inlineBorderAndPadding = geometry.horizontalBorderAndPadding();
    auto blockBorderAndPadding = geometry.verticalBorderAndPadding();
    auto replacedContainingBlock = ReplacedGeometry::ContainingBlock {
        .renderer = *box.containingBlock(),
        .inlineSize = containingBlock.inlineSize,
        .percentageBasis = containingBlock.blockSize,
        .stretchFitBorderBoxInlineSize = outOfFlowGeometry.stretchFitBorderBoxInlineSize(),
        .stretchBorderBoxBlockSize = std::max(0_lu, outOfFlowGeometry.stretchFitBorderBoxBlockSize()),
        .fillAvailableBorderBoxBlockSize = containingBlock.fillAvailableBlockSize,
        .defaultObjectSize = { containingBlock.inlineSize, containingBlock.availableBlockSizeIncludingMarginBorderPadding.value_or(containingBlock.blockSize) },
        .tableCellAvailableBlockSize = { },
        .outOfFlowInsetModifiedInlineSize = insetModifiedInlineSize,
        .outOfFlowHasBothInlineInsets = hasBothInlineInsets
    };
    auto replacedGeometry = ReplacedGeometry { *replaced, replacedContainingBlock, inlineBorderAndPadding, blockBorderAndPadding };
    auto contentBoxInlineSize = replacedGeometry.contentBoxInlineSize();
    return LayoutSize { contentBoxInlineSize + inlineBorderAndPadding, replacedGeometry.contentBoxBlockSize(contentBoxInlineSize) + blockBorderAndPadding };
}

// The block-axis margins, border, padding and content box block size of a fragment of a box.
static void setBlockAxisGeometry(BoxGeometry& geometry, const BoxGeometry& fragmentGeometry)
{
    geometry.setVerticalMargin({ fragmentGeometry.marginBefore(), fragmentGeometry.marginAfter() });
    geometry.setVerticalBorder({ fragmentGeometry.borderBefore(), fragmentGeometry.borderAfter() });
    geometry.setVerticalPadding({ fragmentGeometry.paddingBefore(), fragmentGeometry.paddingAfter() });
    geometry.setContentBoxHeight(fragmentGeometry.contentBoxHeight());
}

void BlockFormattingContext::handleFloat(const RenderBox& box, BlockLayoutResult& result)
{
    ASSERT(m_blockLayoutState.containingBlockStates().last().blockContainer.ptr() == box.parent());
    // A float before the clamp point of a line-clamp container is clipped to its block-end content edge (css-overflow-4 §5.3.1).
    auto lineClamp = m_blockLayoutState.lineClamp();
    LayoutIntegration::BlockIntegrationUtils::setFloatClippedByLineClamp(box, lineClamp && lineClamp->shouldDiscardOverflow);
    // Its own formatting context lays it out at its shrink-to-fit inline size (CSS 2.2 §10.3.5), unless the block formatting context lays out
    // its content, once it knows where the float goes.
    auto boxState = containingBlockStateAtBlockStart(box);
    auto& containingBlockState = m_blockLayoutState.containingBlockStates().last();
    auto laysOutContent = laysOutFloatContent(box);
    auto laysOutOrthogonalContent = !laysOutContent && laysOutOrthogonalFloat(box);
    // Like an inline-block (layoutInlineBlock), the descendants marked for a new basis lose the intrinsic inline sizes that depend on it.
    if (laysOutContent && LayoutIntegration::BlockIntegrationUtils::markPercentageHeightDescendantsForLayout(downcast<RenderBlockFlow>(box), boxState.contentBoxBlockSize))
        boxState = containingBlockStateAtBlockStart(box);
    auto contentResult = BlockLayoutResult { };
    auto floatStateBeforeLayout = boxState;
    if (laysOutOrthogonalContent) {
        auto orthogonalLayout = layoutContentOfOrthogonalRoot(downcast<RenderBlockFlow>(box), containingBlockState, boxState);
        boxState.geometry = orthogonalLayout.geometry;
        contentResult = WTF::move(orthogonalLayout.contentResult);
    } else if (!laysOutContent)
        layoutIndependentFormattingContextThroughRenderTree(box, containingBlockState, boxState);
    auto& geometry = boxState.geometry;
    computeFloatMargins(box, containingBlockState, geometry);
    // A fieldset laid out through the render tree goes where the margins of its style put it, which the render tree adds its legend's margin to
    // in block-level content (RenderBlock::marginBefore).
    if (laysOutContent || laysOutOrthogonalContent)
        addRenderedLegendMargin(box, geometry);

    // It goes no higher than where it would be if it were not floating, below the margins before it, unless they still collapse with the
    // containing block's top, which it then goes to (CSS 2.2 §9.5.1 rules 4 and 5).
    auto containingBlockOffsetInRoot = borderBoxOffsetInRoot(containingBlockState);
    auto marginBoxLogicalTop = containingBlockState.borderBoxLogicalTop ? m_blockLayoutState.marginCollapse().collapsedLogicalBottom() - *containingBlockState.borderBoxLogicalTop : containingBlockState.borderAndPaddingBefore;
    geometry.setTop(marginBoxLogicalTop + geometry.marginBefore());
    auto& placedFloats = m_blockLayoutState.ensurePlacedFloats(root().layoutBox());
    auto floatingContext = floatingContextForSidesOf(box, placedFloats);
    // In the root's logical coordinates, which mirror those of a containing block whose inline direction is the opposite.
    auto isOpposite = containingBlockState.hasInlineDirectionOppositeToRoot;
    auto containingBlockInlineSize = containingBlockState.geometry.borderBoxWidth();
    auto containingBlock = containingBlockForFloats(containingBlockState);
    auto geometryInRoot = geometry;
    if (isOpposite)
        geometryInRoot.setHorizontalMargin({ geometry.marginEnd(), geometry.marginStart() });
    geometryInRoot.setTopLeft(floatingContext.positionForFloat(box.layoutBox(), geometryInRoot, containingBlock));
    // -webkit-line-align puts it against the edges of the space beside the floats on the columns of the line grid, lower down while its margin
    // box, no wider than the content box, does not fit between them.
    if (containingBlockState.lineGrid && containingBlockState.blockContainer->style().lineAlign() != LineAlign::None) {
        auto marginBoxLogicalTop = containingBlockOffsetInRoot.height() + BoxGeometry::borderBoxTop(geometryInRoot) - geometry.marginBefore();
        auto spaceAt = [&](LayoutUnit top) {
            auto [spaceStart, spaceEnd] = spaceBesideFloats(floatingContext, containingBlockState, top, top);
            return spaceOnLineGridColumns(containingBlockState, spaceStart, spaceEnd);
        };
        auto marginBoxInlineSize = std::min(geometry.marginBoxWidth(), containingBlockState.inlineRange.size());
        auto [spaceStart, spaceEnd] = spaceAt(marginBoxLogicalTop);
        while (spaceEnd - spaceStart < marginBoxInlineSize) {
            auto nextFloatLogicalBottom = std::optional<LayoutUnit> { };
            for (auto& floatItem : placedFloats.list()) {
                auto floatLogicalBottom = floatItem.absoluteRectWithMargin().bottom();
                if (floatLogicalBottom > marginBoxLogicalTop && (!nextFloatLogicalBottom || floatLogicalBottom < *nextFloatLogicalBottom))
                    nextFloatLogicalBottom = floatLogicalBottom;
            }
            if (!nextFloatLogicalBottom)
                break;
            marginBoxLogicalTop = *nextFloatLogicalBottom;
            std::tie(spaceStart, spaceEnd) = spaceAt(marginBoxLogicalTop);
        }
        auto isAtInlineStart = (box.usedStyle().floating() == UsedFloat::Left) == containingBlockState.blockContainer->writingMode().isLogicalLeftInlineStart();
        auto borderBoxStart = (isAtInlineStart ? spaceStart : spaceEnd - marginBoxInlineSize) + geometry.marginStart();
        geometryInRoot.setTopLeft({ isOpposite ? containingBlockInlineSize - borderBoxStart - geometry.borderBoxWidth() : borderBoxStart, marginBoxLogicalTop - containingBlockOffsetInRoot.height() + geometry.marginBefore() });
    }
    // Its content snaps to the line grid around it from where it goes (a float is placed before its layout), where it stays, and the render
    // tree breaks it across the fragmentainers from there.
    auto isLaidOutThroughRenderTree = !laysOutContent && !laysOutOrthogonalContent;
    auto contentIsFragmentedByRenderTree = isLaidOutThroughRenderTree && hasContentFragmentedByRenderTree(box, m_fragmentainer);
    if (isLaidOutThroughRenderTree && (contentIsFragmentedByRenderTree || lineGridForBoxLaidOutThroughRenderTree(box, containingBlockState, { }))) {
        auto placedOffsetInRoot = logicalLeftAndTopInRoot(containingBlockOffsetInRoot.width() + BoxGeometry::borderBoxLeft(geometryInRoot), geometry.borderBoxWidth(), containingBlockOffsetInRoot.height() + BoxGeometry::borderBoxTop(geometryInRoot));
        auto placedGeometry = geometry;
        layoutIndependentFormattingContextThroughRenderTree(box, containingBlockState, boxState, { }, { }, placedOffsetInRoot);
        geometry.setHorizontalMargin({ placedGeometry.marginStart(), placedGeometry.marginEnd() });
        geometry.setVerticalMargin({ placedGeometry.marginBefore(), placedGeometry.marginAfter() });
        auto topLeft = BoxGeometry::borderBoxTopLeft(geometryInRoot);
        geometryInRoot.setContentBoxSize(geometry.contentBoxSize());
        geometryInRoot.setTopLeft(topLeft);
    }
    auto floatContentLayout = std::optional<FloatContentLayout> { };
    auto floatContent = std::optional<BlockBreakToken::PushedFloat::Content> { };
    if (laysOutOrthogonalContent)
        LayoutIntegration::BlockIntegrationUtils::setShapeOutside(box, geometry, containingBlockState.blockContainer->writingMode(), containingBlockState.inlineRange.size());
    if (laysOutContent) {
        auto content = BlockBreakToken::PushedFloat::Content { containingBlockState, boxState, m_fragmentainer && breaksInside(m_blockLayoutState.containingBlockStates().span().subspan(1)) };
        auto borderBoxLogicalTopInRoot = containingBlockOffsetInRoot.height() + BoxGeometry::borderBoxTop(geometryInRoot);
        setLineGridOfFloatContent(content, logicalLeftAndTopInRoot(containingBlockOffsetInRoot.width() + BoxGeometry::borderBoxLeft(geometryInRoot), geometry.borderBoxWidth(), borderBoxLogicalTopInRoot));
        floatContentLayout = layoutFloatContent(downcast<RenderBlockFlow>(box), content, borderBoxLogicalTopInRoot);
        contentResult = std::exchange(floatContentLayout->result, { });
        setBlockAxisGeometry(geometry, floatContentLayout->fragmentGeometry);
        setBlockAxisGeometry(geometryInRoot, floatContentLayout->fragmentGeometry);
        m_floatContents.removeFirstMatching([&](auto& floatContent) {
            return floatContent.box.ptr() == &box;
        });
        floatContent = content;
        m_floatContents.append({ box, WTF::move(content), contentResult.isBreakBeforeContent });
        LayoutIntegration::BlockIntegrationUtils::setShapeOutside(box, geometry, containingBlockState.blockContainer->writingMode(), containingBlockState.inlineRange.size());
    }
    if (m_fragmentainer) {
        auto renderTreeLayout = std::optional<BlockBreakToken::PushedFloat::RenderTreeLayout> { };
        if (contentIsFragmentedByRenderTree) {
            auto placedOffsetInRoot = logicalLeftAndTopInRoot(containingBlockOffsetInRoot.width() + BoxGeometry::borderBoxLeft(geometryInRoot), geometry.borderBoxWidth(), containingBlockOffsetInRoot.height() + BoxGeometry::borderBoxTop(geometryInRoot));
            renderTreeLayout = { containingBlockState, boxState, lineGridForBoxLaidOutThroughRenderTree(box, containingBlockState, placedOffsetInRoot) };
        }
        m_floatsInFragmentainer.append({ box.layoutBox(), containingBlock, WTF::move(renderTreeLayout) });
        if (laysOutOrthogonalContent)
            m_floatsInFragmentainer.last().orthogonalRoot = BlockBreakToken::PushedFloat::OrthogonalRoot { containingBlockState, WTF::move(floatStateBeforeLayout) };
    }
    auto floatItem = floatingContext.makeFloatItem(box.layoutBox(), geometryInRoot, containingBlock.borderBoxTopLeft);
    auto borderBoxLeft = BoxGeometry::borderBoxLeft(geometryInRoot);
    geometry.setTopLeft({ isOpposite ? containingBlockInlineSize - borderBoxLeft - geometry.borderBoxWidth() : borderBoxLeft, BoxGeometry::borderBoxTop(geometryInRoot) });
    auto startsInNextFragmentainer = floatContentLayout && floatContentLayout->offsetPastFragmentainerEnd;
    if (floatContentLayout)
        continueFloat(box, WTF::move(*floatContent), *floatContentLayout, geometry, floatItem, containingBlock);
    addFloats({ WTF::move(floatItem) }, containingBlockState);
    // One that does not fit in the fragmentainer goes to the next one, once the top of its containing block is known (placePendingFloats).
    if (containingBlockState.borderBoxLogicalTop)
        pushFloatsThatDoNotFit(Vector<CheckedRef<const Box>> { box.layoutBox() });
    if (startsInNextFragmentainer)
        return;
    m_floatBoxCount += contentResult.boxes.size() + 1;
    auto intrinsicContentBlockSize = contentResult.intrinsicContentBlockSize;
    appendFloatContentResult(WTF::move(contentResult), result);
    appendNestedRoot(box, WTF::move(geometry), intrinsicContentBlockSize, isLaidOutThroughRenderTree, result);
}

// A floating or inline-block fieldset has what its rendered legend adds to its block-start border and margin, like one in the normal flow, whose
// renderer keeps the margin on its block-start side apart from its own (RenderBlock::layoutExcludedChildren), which its geometry has
// (addRenderedLegendMargin).
void BlockFormattingContext::appendNestedRoot(const RenderBox& box, BoxGeometry&& geometry, LayoutUnit intrinsicContentBlockSize, bool isLaidOutThroughRenderTree, BlockLayoutResult& result) const
{
    auto fieldsetIntrinsicBorder = 0_lu;
    auto fieldsetIntrinsicMarginBefore = 0_lu;
    if (box.isFieldset() && !isLaidOutThroughRenderTree) {
        fieldsetIntrinsicBorder = renderedLegendIntrinsicBorder(box, geometry);
        if (renderedLegendMarginSide(box) == RenderedLegendMarginSide::BlockStart) {
            fieldsetIntrinsicMarginBefore = renderedLegendMarginBefore(downcast<RenderBlockFlow>(box), geometry.contentBoxWidth());
            geometry.setVerticalMargin({ geometry.marginBefore() - fieldsetIntrinsicMarginBefore, geometry.marginAfter() });
        }
    }
    result.boxes.append({ box, WTF::move(geometry), intrinsicContentBlockSize, { }, { }, false, false, isLaidOutThroughRenderTree });
    result.boxes.last().fieldsetIntrinsicBorder = fieldsetIntrinsicBorder;
    result.boxes.last().fieldsetIntrinsicMarginBefore = fieldsetIntrinsicMarginBefore;
}

// What its rendered legend added to the block-start border of a fieldset (layoutRenderedLegend), from its geometry in the axes of the root, which
// has the block-start border of an orthogonal one at its inline start (layoutContentOfOrthogonalRoot).
LayoutUnit BlockFormattingContext::renderedLegendIntrinsicBorder(const RenderBox& fieldset, const BoxGeometry& geometry) const
{
    auto borderBefore = fieldset.writingMode().isOrthogonal(root().writingMode()) ? geometry.borderStart() : geometry.borderBefore();
    return std::max(0_lu, borderBefore - UsedStyle { fieldset }.borderWidthBefore());
}

// The margin box of a fieldset in the normal flow starts at the block-start margin edge of its rendered legend (HTML, the fieldset and legend
// elements), on the block-start side of the fieldset, which a writing-mode root has on another side of its containing block, whose sides its
// margins follow: its block-end side, for one whose block flow direction is the opposite, or one of its inline sides, for an orthogonal one.
// Unlike in the render tree, which puts the legend's margin in the block-start margin of the fieldset in the writing mode it is read in
// (RenderBlock::marginBefore).
auto BlockFormattingContext::renderedLegendMarginSide(const RenderBox& fieldset) const -> RenderedLegendMarginSide
{
    auto writingMode = fieldset.writingMode();
    CheckedPtr containingBlock = fieldset.containingBlock();
    auto containingBlockWritingMode = containingBlock ? containingBlock->writingMode() : root().writingMode();
    if (writingMode.blockDirection() == containingBlockWritingMode.blockDirection())
        return RenderedLegendMarginSide::BlockStart;
    if (!writingMode.isOrthogonal(containingBlockWritingMode))
        return RenderedLegendMarginSide::BlockEnd;
    return writingMode.blockDirection() == containingBlockWritingMode.inlineDirection() ? RenderedLegendMarginSide::InlineStart : RenderedLegendMarginSide::InlineEnd;
}

// The margin box of a floating or inline-block fieldset starts at the margin edge of its rendered legend too, where the legend's margin joins
// the fieldset's margin on that side, from where the fieldset is placed (HTML, the fieldset and legend elements: the space for the block-start
// border is the legend's margin box when that is larger). Unlike in the render tree, which does it only for a float in block-level content
// (where its placement reads RenderBlock::marginBefore), not for one in inline content or an inline-block, which the inline formatting context
// places with the margins of their style (BoxGeometryUpdater).
void BlockFormattingContext::addRenderedLegendMargin(const RenderBox& box, BoxGeometry& geometry) const
{
    CheckedPtr fieldset = dynamicDowncast<RenderBlockFlow>(box);
    if (!fieldset || !fieldset->isFieldset())
        return;
    auto side = renderedLegendMarginSide(*fieldset);
    auto isOrthogonal = side == RenderedLegendMarginSide::InlineStart || side == RenderedLegendMarginSide::InlineEnd;
    auto legendMargin = renderedLegendMarginBefore(*fieldset, isOrthogonal ? geometry.contentBoxHeight() : geometry.contentBoxWidth());
    switch (side) {
    case RenderedLegendMarginSide::BlockStart:
        geometry.setVerticalMargin({ geometry.marginBefore() + legendMargin, geometry.marginAfter() });
        break;
    case RenderedLegendMarginSide::BlockEnd:
        geometry.setVerticalMargin({ geometry.marginBefore(), geometry.marginAfter() + legendMargin });
        break;
    case RenderedLegendMarginSide::InlineStart:
        geometry.setHorizontalMargin({ geometry.marginStart() + legendMargin, geometry.marginEnd() });
        break;
    case RenderedLegendMarginSide::InlineEnd:
        geometry.setHorizontalMargin({ geometry.marginStart(), geometry.marginEnd() + legendMargin });
        break;
    }
}

// The rendered legend of a fieldset that is a writing-mode root is laid out in the fieldset's writing mode, which its margins are in, like the
// fieldset's content.
std::pair<LayoutUnit, LayoutUnit> BlockFormattingContext::layoutRenderedLegendOfWritingModeRoot(const RenderBlockFlow& fieldset, ContainingBlockState& fieldsetState, BlockLayoutResult& result)
{
    auto blockLayoutState = BlockLayoutState { { } };
    blockLayoutState.setLastFormattedLineRoots(Vector { m_blockLayoutState.lastFormattedLineRoots() });
    blockLayoutState.containingBlockStates().append(fieldsetState);
    auto fieldsetFormattingContext = BlockFormattingContext { fieldset, integrationUtils(), blockLayoutState };
    return fieldsetFormattingContext.layoutRenderedLegend(fieldset, fieldsetState, result);
}

// The content of a float in this fragmentainer joins the result, where the fragmentainer breaks like the content around the float, and column
// balancing makes room for it.
void BlockFormattingContext::appendFloatContentResult(BlockLayoutResult&& contentResult, BlockLayoutResult& result)
{
    result.boxes.appendVector(WTF::move(contentResult.boxes));
    result.invisibleBoxes.appendVector(WTF::move(contentResult.invisibleBoxes));
    result.outOfFlowBoxes.appendVector(WTF::move(contentResult.outOfFlowBoxes));
    result.outOfFlowContainingBlockLineGrids.appendVector(WTF::move(contentResult.outOfFlowContainingBlockLineGrids));
    result.inlineContentFragments.appendVector(WTF::move(contentResult.inlineContentFragments));
    result.fragmentedBoxes.appendVector(WTF::move(contentResult.fragmentedBoxes));
    if (contentResult.spaceShortage)
        addSpaceShortage(*contentResult.spaceShortage);
    addUnbreakableBlockSize(contentResult.unbreakableBlockSize);
}

// Its auto margins are zero, and none of its margins collapse or fill the containing block (CSS 2.2 §10.3.5, §10.6.6).
void BlockFormattingContext::computeFloatMargins(const RenderBox& box, const ContainingBlockState& containingBlockState, BoxGeometry& geometry) const
{
    CheckedRef style = box.style();
    auto writingMode = containingBlockState.blockContainer->writingMode();
    auto margin = [&](auto& length) {
        return length.isAuto() ? 0_lu : Style::evaluateMinimum<LayoutUnit>(length, containingBlockState.inlineRange.size(), style->usedZoomForLength());
    };
    geometry.setHorizontalMargin({ margin(style->marginStart(writingMode)), margin(style->marginEnd(writingMode)) });
    geometry.setVerticalMargin({ margin(style->marginBefore(writingMode)), margin(style->marginAfter(writingMode)) });
}

std::optional<BoxGeometry> BlockFormattingContext::geometryForFloatInInlineContent(const RenderBox& box)
{
    // One orthogonal to its containing block is laid out before the inline formatting context places it (handleFloat).
    if (laysOutOrthogonalFloat(box)) {
        // The inline formatting context asks for it again when it places it, from the same block start: laid out again, the content the render
        // tree lays out in it would start from where this layout left it, which a table, for one, does not lay out the same way twice
        // (RenderTableSection::layoutRows).
        auto laidOutFloat = m_inlineContentFloatResults.findIf([&](auto& entry) {
            return entry.first.ptr() == &box;
        });
        if (laidOutFloat != notFound)
            return m_inlineContentFloatResults[laidOutFloat].second.fragmentGeometry;
        auto& containingBlockState = m_blockLayoutState.containingBlockStates().last();
        auto floatState = containingBlockStateAtBlockStart(box);
        auto orthogonalLayout = layoutContentOfOrthogonalRoot(downcast<RenderBlockFlow>(box), containingBlockState, floatState);
        computeFloatMargins(box, containingBlockState, orthogonalLayout.geometry);
        addRenderedLegendMargin(box, orthogonalLayout.geometry);
        LayoutIntegration::BlockIntegrationUtils::setShapeOutside(box, orthogonalLayout.geometry, containingBlockState.blockContainer->writingMode(), containingBlockState.inlineRange.size());
        m_inlineContentFloatResults.removeFirstMatching([&](auto& entry) {
            return entry.first.ptr() == &box;
        });
        auto floatContentLayout = FloatContentLayout { };
        floatContentLayout.result = WTF::move(orthogonalLayout.contentResult);
        floatContentLayout.fragmentGeometry = orthogonalLayout.geometry;
        m_inlineContentFloatResults.append({ box, WTF::move(floatContentLayout) });
        m_orthogonalFloatsInInlineContent.removeFirstMatching([&](auto& entry) {
            return entry.box.ptr() == &box;
        });
        m_orthogonalFloatsInInlineContent.append({ box, BlockBreakToken::PushedFloat::OrthogonalRoot { containingBlockState, WTF::move(floatState) } });
        return orthogonalLayout.geometry;
    }
    if (!laysOutFloatContent(box))
        return { };
    auto boxState = containingBlockStateAtBlockStart(box);
    if (LayoutIntegration::BlockIntegrationUtils::markPercentageHeightDescendantsForLayout(downcast<RenderBlockFlow>(box), boxState.contentBoxBlockSize))
        boxState = containingBlockStateAtBlockStart(box);
    computeFloatMargins(box, m_blockLayoutState.containingBlockStates().last(), boxState.geometry);
    addRenderedLegendMargin(box, boxState.geometry);
    return boxState.geometry;
}

std::optional<bool> BlockFormattingContext::layoutContentOfFloatInInlineContent(const RenderBox& box, BoxGeometry& geometry)
{
    auto& containingBlockStates = m_blockLayoutState.containingBlockStates();
    auto& containingBlockState = containingBlockStates.last();
    ASSERT(containingBlockState.blockContainer.ptr() == box.containingBlock());
    if (laysOutOrthogonalFloat(box))
        return { };
    if (!laysOutFloatContent(box))
        return layoutFloatInInlineContentThroughRenderTree(box, geometry);
    // The layout of its content gives the box the geometry of the root of that content, in the layout state the inline formatting context
    // reads this geometry from too, which keeps where the box went and its margins.
    auto placedGeometry = geometry;
    auto content = BlockBreakToken::PushedFloat::Content { containingBlockState, containingBlockStateFor(box, placedGeometry, containingBlockState), m_fragmentainer && breaksInside(containingBlockStates.span().subspan(1)) };
    auto containingBlockOffsetInRoot = borderBoxOffsetInRoot(containingBlockState);
    auto borderBoxLogicalTopInRoot = borderBoxLogicalLeftAndTopInRoot(containingBlockState).height() + BoxGeometry::borderBoxTop(placedGeometry);
    auto inlineStart = containingBlockState.hasInlineDirectionOppositeToRoot ? containingBlockState.geometry.borderBoxWidth() - BoxGeometry::borderBoxLeft(placedGeometry) - placedGeometry.borderBoxWidth() : BoxGeometry::borderBoxLeft(placedGeometry);
    setLineGridOfFloatContent(content, logicalLeftAndTopInRoot(containingBlockOffsetInRoot.width() + inlineStart, placedGeometry.borderBoxWidth(), borderBoxLogicalTopInRoot));
    auto floatContentLayout = layoutFloatContent(downcast<RenderBlockFlow>(box), content, borderBoxLogicalTopInRoot);
    setBlockAxisGeometry(placedGeometry, floatContentLayout.fragmentGeometry);
    geometry = placedGeometry;
    LayoutIntegration::BlockIntegrationUtils::setShapeOutside(box, placedGeometry, containingBlockState.blockContainer->writingMode(), containingBlockState.inlineRange.size());
    auto isBreakBeforeContent = floatContentLayout.result.isBreakBeforeContent;
    m_floatContents.removeFirstMatching([&](auto& floatContent) {
        return floatContent.box.ptr() == &box;
    });
    m_floatContents.append({ box, WTF::move(content), isBreakBeforeContent });
    m_inlineContentFloatResults.removeFirstMatching([&](auto& entry) {
        return entry.first.ptr() == &box;
    });
    m_inlineContentFloatResults.append({ box, WTF::move(floatContentLayout) });
    if (m_fragmentainer && goesWholeToNextFragmentainer(box, placedGeometry.marginBoxHeight()))
        return { };
    return isBreakBeforeContent;
}

// The render tree breaks the content of a table, a flex container or a grid container that floats across the fragmentainers from where the
// inline formatting context placed it, like a float in block-level content (handleFloat), where it lays it out again, and it stays there, a
// flex container included, which the render tree only moves to the next fragmentainer in block-level content.
std::optional<bool> BlockFormattingContext::layoutFloatInInlineContentThroughRenderTree(const RenderBox& box, BoxGeometry& geometry)
{
    if (!hasContentFragmentedByRenderTree(box, m_fragmentainer))
        return { };
    auto& containingBlockState = m_blockLayoutState.containingBlockStates().last();
    auto boxState = containingBlockStateFor(box, geometry, containingBlockState);
    auto containingBlockOffsetInRoot = borderBoxOffsetInRoot(containingBlockState);
    auto inlineStart = containingBlockState.hasInlineDirectionOppositeToRoot ? containingBlockState.geometry.borderBoxWidth() - BoxGeometry::borderBoxLeft(geometry) - geometry.borderBoxWidth() : BoxGeometry::borderBoxLeft(geometry);
    auto placedOffsetInRoot = logicalLeftAndTopInRoot(containingBlockOffsetInRoot.width() + inlineStart, geometry.borderBoxWidth(), borderBoxLogicalLeftAndTopInRoot(containingBlockState).height() + BoxGeometry::borderBoxTop(geometry));
    // Its layout gives it the geometry of its renderer, which is not where the inline formatting context placed it.
    auto placedGeometry = geometry;
    layoutIndependentFormattingContextThroughRenderTree(box, containingBlockState, boxState, { }, { }, placedOffsetInRoot);
    placedGeometry.setContentBoxHeight(boxState.geometry.contentBoxHeight());
    geometry = placedGeometry;
    auto lineGrid = lineGridForBoxLaidOutThroughRenderTree(box, containingBlockState, placedOffsetInRoot);
    m_floatsInFragmentainer.append({ box.layoutBox(), containingBlockForFloats(containingBlockState), BlockBreakToken::PushedFloat::RenderTreeLayout { containingBlockState, WTF::move(boxState), WTF::move(lineGrid) } });
    return false;
}

// The block formatting context lays out an inline-block, also in fragmented content, where it is monolithic (css-break-3 §4.1): its content
// does not break, like in the render tree, which lays it out unpaginated (RenderLayoutState::computePaginationInformation), and in a line grid,
// which its content does not snap to, like in the render tree (RenderLayoutState::propagateLineGridInfo).
bool BlockFormattingContext::laysOutInlineBlock(const RenderBox& box) const
{
    return is<RenderBlockFlow>(box) && box.isInline() && !box.isFloatingOrOutOfFlowPositioned();
}

// A fieldset's rendered legend is a block formatting context of its own at the inline size that fits its content, which the fieldset puts in
// its block-start border, where text-align places it in the inline axis, centered on the border in the block axis, and the border grows to
// take its block size and its block-end margin, and the fieldset's block-start margin its block-start margin (HTML, the fieldset and legend
// elements; RenderBlock::layoutExcludedChildren). The legend and its content join the result before the fieldset, whose border and content
// box start this moves down.
std::pair<LayoutUnit, LayoutUnit> BlockFormattingContext::layoutRenderedLegend(const RenderBlockFlow& fieldset, ContainingBlockState& fieldsetState, BlockLayoutResult& result)
{
    LayoutIntegration::BlockIntegrationUtils::excludeRenderedLegendFromNormalLayout(fieldset);
    CheckedPtr legend = fieldset.findFieldsetLegend();
    if (!legend)
        return { };
    // Its margins resolve like those of a block-level box, auto ones included.
    auto geometry = computeBorderAndPadding(*legend, fieldsetState.inlineRange.size());
    computeInlineSizeAndMargins(*legend, fieldsetState, geometry);
    auto legendState = containingBlockStateFor(*legend, geometry, fieldsetState);
    // A legend whose content the block formatting context does not lay out, like a flex or grid container or a table, its own formatting
    // context lays out through the render tree, like a block formatting context root in the normal flow. Its lines, in a formatting context
    // of its own, do not count against the line-clamp budget of the fieldset (css-overflow-4 §5.2), unlike in the render tree.
    CheckedPtr legendBlockContainer = dynamicDowncast<RenderBlockFlow>(*legend);
    auto laysOutContent = !!legendBlockContainer;
    auto contentResult = BlockLayoutResult { };
    if (laysOutContent && legend->writingMode().isOrthogonal(fieldset.writingMode())) {
        // One orthogonal to the fieldset is sized like a block-level orthogonal box (layoutOrthogonalRoot), with the margins of a block-level box.
        auto marginBefore = legendState.geometry.marginBefore();
        auto marginAfter = legendState.geometry.marginAfter();
        auto orthogonalLayout = layoutContentOfOrthogonalRoot(*legendBlockContainer, fieldsetState, legendState);
        auto& orthogonalGeometry = orthogonalLayout.geometry;
        auto [marginStart, marginEnd] = BlockFormattingUtils::inlineMargins(*legend, orthogonalGeometry.borderBoxWidth(), fieldsetState.inlineRange.size(), fieldset.style());
        orthogonalGeometry.setHorizontalMargin({ marginStart, marginEnd });
        orthogonalGeometry.setVerticalMargin({ marginBefore, marginAfter });
        legendState.geometry = orthogonalGeometry;
        contentResult = WTF::move(orthogonalLayout.contentResult);
    } else if (laysOutContent)
        contentResult = layoutContentOfNestedRoot(*legendBlockContainer, legendState, fieldsetState);
    else
        layoutIndependentFormattingContextThroughRenderTree(*legend, fieldsetState, legendState);
    auto& legendGeometry = legendState.geometry;
    if (trimsMarginOfRenderedLegend(fieldset, Style::MarginTrimSide::BlockStart))
        legendGeometry.setVerticalMargin({ { }, legendGeometry.marginAfter() });
    if (trimsMarginOfRenderedLegend(fieldset, Style::MarginTrimSide::BlockEnd))
        legendGeometry.setVerticalMargin({ legendGeometry.marginBefore(), { } });

    auto& fieldsetGeometry = fieldsetState.geometry;
    auto fieldsetBorderBoxInlineSize = fieldsetGeometry.borderBoxWidth();
    auto legendBorderBoxInlineSize = legendGeometry.borderBoxWidth();
    auto isLeftToRight = fieldset.writingMode().isLogicalLeftInlineStart();
    // From the inline start of the fieldset's border box, in its direction.
    auto inlineStart = [&] {
        auto textAlign = legend->style().textAlign();
        if (textAlign == Style::TextAlign::Center) {
            auto freeSpace = fieldsetBorderBoxInlineSize - legendBorderBoxInlineSize;
            // The extra pixel goes to the end side in both directions.
            return isLeftToRight ? freeSpace / 2 : freeSpace - freeSpace / 2;
        }
        auto isAtEnd = isLeftToRight ? textAlign == Style::TextAlign::Right : textAlign == Style::TextAlign::Left;
        if (isAtEnd)
            return fieldsetBorderBoxInlineSize - fieldsetGeometry.borderAndPaddingEnd() - legendBorderBoxInlineSize;
        return fieldsetGeometry.borderAndPaddingStart() + legendGeometry.marginStart();
    }();
    auto fieldsetBorderBefore = fieldsetGeometry.borderBefore();
    auto legendBorderBoxBlockSize = legendGeometry.borderBoxHeight();
    auto borderBoxBlockStart = std::max(0_lu, (fieldsetBorderBefore - legendBorderBoxBlockSize) / 2);
    legendGeometry.setTopLeft({ inlineStart, borderBoxBlockStart });
    auto intrinsicBorder = std::max(0_lu, borderBoxBlockStart + legendBorderBoxBlockSize + legendGeometry.marginAfter() - fieldsetBorderBefore);
    auto intrinsicMarginBefore = std::max(0_lu, legendGeometry.marginBefore());

    auto intrinsicContentBlockSize = contentResult.intrinsicContentBlockSize;
    appendFloatContentResult(WTF::move(contentResult), result);
    result.boxes.append({ *legend, legendGeometry, intrinsicContentBlockSize, { }, { }, false, false, !laysOutContent });

    if (intrinsicBorder) {
        fieldsetGeometry.setVerticalBorder({ fieldsetBorderBefore + intrinsicBorder, fieldsetGeometry.borderAfter() });
        fieldsetState.borderAndPaddingBefore += intrinsicBorder;
        // It takes room from the content box of a block size of its own (computeBlockSize).
        if (fieldsetState.contentBoxBlockSize)
            fieldsetState.contentBoxBlockSize = std::max(0_lu, *fieldsetState.contentBoxBlockSize - intrinsicBorder);
    }
    return { intrinsicBorder, intrinsicMarginBefore };
}

auto BlockFormattingContext::layoutRenderedLegendOfRoot(const ConstraintsForBlockContent& constraints, const BoxGeometry& rootGeometry) -> RenderedLegendLayout
{
    // The legend's containing block is the root, like for its content.
    auto rootState = containingBlockStateForRoot(constraints, rootGeometry);
    m_blockLayoutState.containingBlockStates().append(rootState);
    auto legendLayout = RenderedLegendLayout { };
    std::tie(legendLayout.fieldsetIntrinsicBorder, legendLayout.fieldsetIntrinsicMarginBefore) = layoutRenderedLegend(root(), rootState, legendLayout.result);
    m_blockLayoutState.containingBlockStates().removeLast();
    return legendLayout;
}

// margin-trim on a fieldset trims the block-start margin of its first in-flow child, and the block-end margin of its last one (css-box-4 §3.3.1),
// those of its rendered legend when that is the first or the last one, like in the render tree (RenderBlockFlow::shouldTrimChildMargin), which
// also trims those at the edges of the content then.
bool BlockFormattingContext::trimsMarginOfRenderedLegend(const RenderBlockFlow& fieldset, Style::MarginTrimSide side)
{
    if (!fieldset.isFieldset() || !fieldset.style().marginTrim().contains(side))
        return false;
    CheckedPtr legend = fieldset.findFieldsetLegend();
    if (!legend)
        return false;
    return (side == Style::MarginTrimSide::BlockStart ? fieldset.firstInFlowChildBox() : fieldset.lastInFlowChildBox()) == legend.get();
}

// The block-start margin of a fieldset's rendered legend, which the fieldset takes (layoutRenderedLegend), before the legend is laid out: a
// percentage refers to the inline size of the fieldset's content box, and auto is zero (computeInlineSizeAndMargins).
LayoutUnit BlockFormattingContext::renderedLegendMarginBefore(const RenderBlockFlow& fieldset, LayoutUnit fieldsetContentBoxInlineSize) const
{
    CheckedPtr legend = dynamicDowncast<RenderBlockFlow>(fieldset.findFieldsetLegend());
    if (!legend || trimsMarginOfRenderedLegend(fieldset, Style::MarginTrimSide::BlockStart))
        return { };
    CheckedRef style = legend->style();
    auto& marginBefore = style->marginBefore(fieldset.writingMode());
    if (marginBefore.isAuto())
        return { };
    return std::max(0_lu, Style::evaluateMinimum<LayoutUnit>(marginBefore, fieldsetContentBoxInlineSize, style->usedZoomForLength()));
}

// The block formatting context lays out the content of a block container orthogonal to its containing block in the normal flow, also in
// fragmented content, where it is monolithic (css-break-3 §4.1): its content does not break, like in the render tree, which lays it out
// unpaginated (RenderLayoutState::computePaginationInformation).
bool BlockFormattingContext::laysOutOrthogonalRoot(const RenderBlockFlow& box) const
{
    return box.writingMode().isOrthogonal(root().writingMode()) && !box.isFloatingOrOutOfFlowPositioned() && !box.isInline();
}

// A block container orthogonal to its containing block establishes a block formatting context in its own writing mode (css-writing-modes-4
// §3.1), at the inline size that fits its content into the available inline space (§7.3), which is the block size of the containing block
// when that is definite and the initial containing block's otherwise (§7.3.1). Its block size, from its content, is its size in the inline
// axis of the containing block, where its percentage block sizes resolve (RenderBox::computePercentageLogicalHeight). Its geometry goes to
// the containing block's axes, like an out-of-flow one's (transposeToContainingBlockAxes), and its content joins the result before it.
// While its containing block is being measured, the percentages of the containing block's inline size are cyclic (css-sizing-3 §5.2.1): its
// margins and padding resolve them against zero, which is the inline size the containing block state has then, and its block size behaves as
// auto, like stretch.
auto BlockFormattingContext::layoutContentOfOrthogonalRoot(const RenderBlockFlow& box, const ContainingBlockState& containingBlockState, const ContainingBlockState& state, ContainingBlockIsMeasured containingBlockIsMeasured) -> OrthogonalRootLayout
{
    CheckedRef style = box.style();
    auto writingMode = box.writingMode();
    auto zoom = style->usedZoomForLength();
    auto containingBlockInlineSize = containingBlockState.inlineRange.size();
    auto isMeasured = containingBlockIsMeasured == ContainingBlockIsMeasured::Yes;
    auto blockSizePercentageBasis = isMeasured ? std::nullopt : std::optional { containingBlockInlineSize };
    auto availableInlineSpace = orthogonalFlowAvailableInlineSpace(containingBlockState);
    auto ownGeometry = computeBorderAndPadding(box, containingBlockInlineSize);
    auto margin = [&](auto& length) {
        return length.isAuto() ? 0_lu : Style::evaluateMinimum<LayoutUnit>(length, containingBlockInlineSize, zoom);
    };
    auto blockAxisMargins = margin(style->marginBefore(writingMode)) + margin(style->marginAfter(writingMode));
    auto stretchBorderBoxBlockSize = std::max(0_lu, containingBlockInlineSize - blockAxisMargins);
    auto stretchFitSizes = isMeasured ? StretchFitBorderBoxBlockSizes { } : StretchFitBorderBoxBlockSizes { .stretch = stretchBorderBoxBlockSize, .fillAvailable = stretchBorderBoxBlockSize };
    auto contentBoxBlockSize = BlockFormattingUtils::definiteContentBoxBlockSize(box, ownGeometry, blockSizePercentageBasis, stretchFitSizes, writingMode);

    auto blockLayoutState = BlockLayoutState { { } };
    blockLayoutState.setLastFormattedLineRoots(Vector { m_blockLayoutState.lastFormattedLineRoots() });
    auto contentFormattingContext = BlockFormattingContext { box, integrationUtils(), blockLayoutState };
    if (style->textBoxTrim() != TextBoxTrim::None)
        blockLayoutState.setTextBoxTrimState(contentFormattingContext.textBoxTrimStateFor(box, { }));
    // Its scrollbars take part in the sizes of its content (RenderBlock::computeIntrinsicLogicalWidths), and so do its columns.
    auto contentAvailableBlockSize = isMeasured ? std::nullopt : std::optional { contentBoxBlockSize.value_or(std::max(0_lu, stretchBorderBoxBlockSize - ownGeometry.verticalBorderAndPadding())) };
    // The code of a form control like a text control measures it, with its scrollbars.
    auto contentInlineSizes = IntrinsicWidthConstraints { };
    if (LayoutIntegration::BlockIntegrationUtils::hasIntrinsicInlineSizesOfItsOwn(box))
        contentInlineSizes = LayoutIntegration::BlockIntegrationUtils::independentFormattingContextIntrinsicInlineSizes(box, ownGeometry.horizontalBorderAndPadding());
    else {
        contentInlineSizes = contentFormattingContext.computeIntrinsicInlineSizes(box, contentBoxBlockSize, contentAvailableBlockSize);
        contentInlineSizes = contentFormattingContext.multiColumnContainerIntrinsicInlineSizes(box, contentInlineSizes, contentBoxBlockSize);
        auto scrollbarInlineSize = LayoutUnit { box.intrinsicScrollbarLogicalWidthIncludingGutter() };
        contentInlineSizes = IntrinsicWidthConstraints { contentInlineSizes.minimum + scrollbarInlineSize, contentInlineSizes.maximum + scrollbarInlineSize };
    }
    // Percentages of its inline sizes resolve against the available inline space, which is in the same axis, and those of its margins against
    // the inline size of the containing block. Its stretch inline size is the stretch-fit size in the block axis of the containing block,
    // where its margins that would collapse with the containing block's count as zero (css-sizing-3 §4.2).
    auto availableInlineSize = [&] {
        auto& inlineSize = style->logicalWidth(writingMode);
        if (!inlineSize.isStretch() || inlineSize.isFillAvailable())
            return availableInlineSpace;
        auto stretch = stretchFitBorderBoxBlockSizes(state.geometry, containingBlockState).stretch;
        return stretch ? *stretch + margin(style->marginStart(writingMode)) + margin(style->marginEnd(writingMode)) : availableInlineSpace;
    }();
    // A preferred aspect ratio gives an auto inline size from a definite block size, whose percentages resolve against the inline size of the
    // containing block, in the same axis, and the min-content and max-content sizes of the box (computeInlineSizeAndMargins).
    auto horizontalBorderAndPadding = ownGeometry.horizontalBorderAndPadding();
    auto verticalBorderAndPadding = ownGeometry.verticalBorderAndPadding();
    auto aspectRatioBorderBoxInlineSize = BlockFormattingUtils::aspectRatioBorderBoxInlineSize(box, horizontalBorderAndPadding, verticalBorderAndPadding, blockSizePercentageBasis, stretchFitSizes, writingMode);
    if (aspectRatioBorderBoxInlineSize)
        contentInlineSizes = BlockFormattingUtils::aspectRatioContentInlineSizes(box, std::max(0_lu, *aspectRatioBorderBoxInlineSize - horizontalBorderAndPadding), contentInlineSizes, horizontalBorderAndPadding, writingMode);
    auto aspectRatioInlineSizeLimits = std::optional<std::pair<LayoutUnit, LayoutUnit>> { };
    if (!style->logicalWidth(writingMode).isSpecified())
        aspectRatioInlineSizeLimits = BlockFormattingUtils::aspectRatioInlineSizeLimits(box, horizontalBorderAndPadding, verticalBorderAndPadding, blockSizePercentageBasis, stretchFitSizes, writingMode);
    auto borderBoxInlineSize = BlockFormattingUtils::inlineSizeAndMargins(box, horizontalBorderAndPadding, availableInlineSpace, style.get(), contentInlineSizes, aspectRatioInlineSizeLimits, aspectRatioBorderBoxInlineSize, availableInlineSize, containingBlockInlineSize).borderBoxInlineSize;
    // The theme of a meter sizes it for that inline size (computeInlineSizeAndMargins).
    setContentBoxInlineSize(ownGeometry, LayoutIntegration::BlockIntegrationUtils::themeAdjustedBorderBoxInlineSize(box, borderBoxInlineSize));
    // Its available inline space can be the size of the initial containing block, which the view lays the box out again for when it changes
    // (RenderBox::perpendicularContainingBlockLogicalHeight registers it).
    LayoutIntegration::BlockIntegrationUtils::registerOrthogonalBoxForLayout(box);

    auto contentResult = BlockLayoutResult { };
    // A fieldset puts its rendered legend in its block-start border, which grows to take it, which takes room from the content box of a block
    // size of its own, and adds to an auto one, like content (layoutRenderedLegend).
    auto fieldsetIntrinsicBorder = 0_lu;
    if (box.isFieldset()) {
        auto horizontalConstraints = HorizontalConstraints { ownGeometry.borderAndPaddingStart() + scrollbarInlineStartSpace(box, ownGeometry), ownGeometry.contentBoxWidth() };
        auto legendLayout = contentFormattingContext.layoutRenderedLegendOfRoot({ { horizontalConstraints, ownGeometry.borderAndPaddingBefore() }, contentBoxBlockSize, { }, { } }, ownGeometry);
        fieldsetIntrinsicBorder = legendLayout.fieldsetIntrinsicBorder;
        contentResult = WTF::move(legendLayout.result);
        ownGeometry.setVerticalBorder({ ownGeometry.borderBefore() + fieldsetIntrinsicBorder, ownGeometry.borderAfter() });
        if (contentBoxBlockSize)
            contentBoxBlockSize = std::max(0_lu, *contentBoxBlockSize - fieldsetIntrinsicBorder);
    }
    auto layoutContent = Function<BlockLayoutResult(LayoutUnit)> { };
    if (box.firstChild() && !box.layoutContext().isSkippedContentRootForLayout(box)) {
        LayoutIntegration::BlockIntegrationUtils::markPercentageHeightDescendantsForLayout(box, contentBoxBlockSize);
        auto fillAvailableBlockSize = contentBoxBlockSize.value_or(std::max(0_lu, stretchBorderBoxBlockSize - ownGeometry.verticalBorderAndPadding()));
        auto horizontalConstraints = HorizontalConstraints { ownGeometry.borderAndPaddingStart() + scrollbarInlineStartSpace(box, ownGeometry), ownGeometry.contentBoxWidth() };
        // The line-clamp budget around it stays out of it (LineClampUpdater).
        auto clampsOwnContent = startsLineClampOfRootContent(box, blockLayoutState);
        auto relayoutChildren = clampsOwnContent || LayoutIntegration::BlockIntegrationUtils::contentBoxInlineSizeChanged(box, ownGeometry.contentBoxWidth());
        auto initialBlockLayoutState = blockLayoutState;
        // Its content snaps to the line grid it establishes with the -webkit-line-grid name it has, if any, but not to the one around it, which
        // does not reach a writing mode root (lineGridFor).
        auto lineGrid = RootLineGrid { };
        lineGrid.lineGrid = state.lineGrid;
        layoutContent = [&, horizontalConstraints, fillAvailableBlockSize, clampsOwnContent, relayoutChildren, initialBlockLayoutState, lineGrid](LayoutUnit shift) mutable {
            blockLayoutState = initialBlockLayoutState;
            auto constraints = ConstraintsForBlockContent { { horizontalConstraints, ownGeometry.borderAndPaddingBefore() + shift }, contentBoxBlockSize, fillAvailableBlockSize, contentBoxBlockSize.value_or(stretchBorderBoxBlockSize), relayoutChildren };
            auto layoutRootContent = [&] {
                return contentFormattingContext.layoutContentOfRoot(box, constraints, blockLayoutState, lineGrid, [&] {
                    return contentFormattingContext.layout(constraints, ownGeometry, lineGrid);
                });
            };
            // Laid out again where align-content moves it, with the line-clamp budget the first layout found for it.
            return clampsOwnContent && !shift ? layoutContentOfRootWithItsLineClamp(box, blockLayoutState, initialBlockLayoutState, ownGeometry.borderAndPaddingBefore(), [&] {
                return layoutRootContent();
            }) : layoutRootContent();
        };
    } else if (!box.firstChild()) {
        // An empty editable one is as tall as a line, for the caret (RenderBlock::hasLineIfEmpty), like handleIndependentFormattingContextRoot.
        if (auto emptyContentBlockSize = BlockFormattingUtils::emptyEditableContentBlockSize(box))
            contentResult.intrinsicContentBlockSize = *emptyContentBlockSize;
    }
    auto rootContentResult = layoutContent ? std::optional { layoutContent({ }) } : std::nullopt;
    if (rootContentResult)
        contentResult.intrinsicContentBlockSize = rootContentResult->intrinsicContentBlockSize;
    // Size containment sizes it as if it had no content (css-contain-2 §3.2), like computeBlockSize.
    auto contentBlockSize = box.shouldApplySizeContainment() ? box.explicitIntrinsicInnerLogicalHeight().value_or(0_lu) : contentResult.intrinsicContentBlockSize + fieldsetIntrinsicBorder;
    // The code of a text control or a list box gives it the block size it has as if it had its content, with its scrollbar (computeBlockSize).
    auto scrollbarBlockSize = ownGeometry.verticalSpaceForScrollbar();
    if (auto formControlContentBlockSize = LayoutIntegration::BlockIntegrationUtils::formControlIntrinsicContentBlockSize(box)) {
        contentBlockSize = *formControlContentBlockSize;
        scrollbarBlockSize = { };
    }
    auto borderBoxBlockSize = BlockFormattingUtils::borderBoxBlockSize(box, ownGeometry.verticalBorderAndPadding() - fieldsetIntrinsicBorder, contentBlockSize + scrollbarBlockSize, blockSizePercentageBasis, stretchFitSizes, writingMode);
    // While its containing block is measured, the inline size its block size percentages resolve against is cyclic, which a minimum block size
    // resolves against zero in its contribution (css-sizing-3 §5.2.1).
    if (isMeasured && style->logicalMinHeight(writingMode).isPercentOrCalculated()) {
        if (auto minimumBlockSize = BlockFormattingUtils::minimumBorderBoxBlockSize(box, ownGeometry.verticalBorderAndPadding() - fieldsetIntrinsicBorder, 0_lu, writingMode))
            borderBoxBlockSize = std::max(borderBoxBlockSize, *minimumBlockSize);
    }
    // The theme of a meter or a progress element sizes it for that block size (computeBlockSize).
    setContentBoxBlockSize(ownGeometry, LayoutIntegration::BlockIntegrationUtils::themeAdjustedBorderBoxBlockSize(box, ownGeometry.borderBoxWidth(), borderBoxBlockSize));
    // A preferred aspect ratio gives an auto block size from the inline size (computeBlockSize).
    auto aspectRatioIntrinsicContentBlockSize = box.shouldApplySizeContainment() ? contentBlockSize : contentResult.intrinsicContentBlockSize;
    if (auto aspectRatioBlockSize = BlockFormattingUtils::aspectRatioBorderBoxBlockSize(box, ownGeometry.borderBoxWidth(), horizontalBorderAndPadding, ownGeometry.verticalBorderAndPadding(), blockSizePercentageBasis, stretchFitSizes, writingMode, aspectRatioIntrinsicContentBlockSize))
        setContentBoxBlockSize(ownGeometry, *aspectRatioBlockSize);
    // align-content moves the content as a unit in the block size it gets, where it is laid out again (RenderBlockFlow::layoutBlock).
    if (rootContentResult && !style->alignContent().isNormal()) {
        if (auto shift = BlockFormattingUtils::alignContentShift(box, ownGeometry.contentBoxHeight() - rootContentResult->intrinsicContentBlockSize))
            rootContentResult = layoutContent(shift);
    }
    if (rootContentResult)
        appendFloatContentResult(WTF::move(*rootContentResult), contentResult);
    // In the containing block's axes, without margins.
    auto geometry = ownGeometry;
    geometry.setBorder({ { ownGeometry.borderBefore(), ownGeometry.borderAfter() }, { ownGeometry.borderStart(), ownGeometry.borderEnd() } });
    geometry.setPadding({ { ownGeometry.paddingBefore(), ownGeometry.paddingAfter() }, { ownGeometry.paddingStart(), ownGeometry.paddingEnd() } });
    geometry.setContentBoxSize({ ownGeometry.contentBoxHeight(), ownGeometry.contentBoxWidth() });
    geometry.setSpaceForScrollbar({ ownGeometry.verticalSpaceForScrollbar(), ownGeometry.horizontalSpaceForScrollbar() });
    return { geometry, WTF::move(contentResult) };
}

LayoutUnit BlockFormattingContext::layoutOrthogonalRoot(const RenderBlockFlow& box, const ContainingBlockState& containingBlockState, ContainingBlockState& state, BlockLayoutResult& result)
{
    auto [orthogonalGeometry, contentResult] = layoutContentOfOrthogonalRoot(box, containingBlockState, state);
    auto intrinsicContentBlockSize = contentResult.intrinsicContentBlockSize;
    appendFloatContentResult(WTF::move(contentResult), result);

    auto& geometry = state.geometry;
    auto marginBefore = geometry.marginBefore();
    auto marginAfter = geometry.marginAfter();
    geometry = orthogonalGeometry;
    auto containingBlockInlineSize = containingBlockState.inlineRange.size();
    CheckedRef containingBlockStyle = containingBlockState.blockContainer->style();
    // The margin box of a fieldset starts at the block-start margin edge of its rendered legend, on one of its inline sides here
    // (renderedLegendMarginSide), whose margins follow the direction of the containing block.
    auto legendMarginBefore = box.isFieldset() ? renderedLegendMarginBefore(box, geometry.contentBoxHeight()) : 0_lu;
    auto [marginStart, marginEnd] = BlockFormattingUtils::inlineMargins(box, geometry.borderBoxWidth() + legendMarginBefore, containingBlockInlineSize, containingBlockStyle.get());
    if (renderedLegendMarginSide(box) == RenderedLegendMarginSide::InlineStart)
        marginStart += legendMarginBefore;
    else
        marginEnd += legendMarginBefore;
    geometry.setHorizontalMargin({ marginStart, marginEnd });
    geometry.setVerticalMargin({ marginBefore, marginAfter });
    computeLogicalLeft(box, containingBlockState, geometry);
    // Like a box its own formatting context sizes (layoutIndependentFormattingContextThroughRenderTree), which the placement does not size again.
    state.borderAndPaddingBefore = geometry.borderAndPaddingBefore();
    state.isLaidOutThroughRenderTree = true;
    return intrinsicContentBlockSize;
}

// The contribution of a block container orthogonal to the block container being measured to its intrinsic sizes (css-sizing-3 §5.2): its block
// size, from its content, which the block formatting context lays out (layoutContentOfOrthogonalRoot) in the available inline space the block
// size of the block container being measured gives it, or the initial containing block's (css-writing-modes-4 §7.3.1). That layout is not kept:
// the inline content in it is laid out again where the box is laid out. One that does not need layout, or only for its out-of-flow boxes, which
// do not change its size, has the block size of its last layout (RenderBox::computeIntrinsicLogicalHeight). None for one whose own formatting
// context measures it.
std::optional<LayoutUnit> BlockFormattingContext::orthogonalBlockContainerBlockSizeWhileMeasured(const RenderBox& box, const RenderBox& containingBlock, std::optional<LayoutUnit> containingBlockContentBoxBlockSize, std::optional<LayoutUnit> containingBlockAvailableBlockSize) const
{
    CheckedPtr blockContainer = dynamicDowncast<RenderBlockFlow>(box);
    if (!blockContainer || !box.writingMode().isOrthogonal(containingBlock.writingMode()))
        return { };
    if (!box.selfNeedsLayout() && !box.normalChildNeedsLayout())
        return box.logicalHeight();

    auto viewSize = root().view().frameView().layoutSize();
    auto availableBlockSize = containingBlockAvailableBlockSize.value_or(containingBlockContentBoxBlockSize.value_or(LayoutUnit { root().writingMode().isHorizontal() ? viewSize.height() : viewSize.width() }));
    auto containingBlockState = ContainingBlockState {
        .blockContainer = containingBlock,
        .geometry = computeBorderAndPadding(containingBlock, 0_lu),
        .contentBoxBlockSize = containingBlockContentBoxBlockSize,
        .fillAvailableBlockSize = availableBlockSize,
        .replacedElementAvailableBlockSize = availableBlockSize
    };
    auto boxState = ContainingBlockState { .blockContainer = box, .geometry = computeBorderAndPadding(box, 0_lu) };
    auto blockLayoutState = BlockLayoutState { { } };
    auto blockSize = BlockFormattingContext { root(), integrationUtils(), blockLayoutState }.layoutContentOfOrthogonalRoot(*blockContainer, containingBlockState, boxState, ContainingBlockIsMeasured::Yes).geometry.borderBoxWidth();
    if (blockContainer->childrenInline())
        integrationUtils().layOutInlineContentAgain(*blockContainer);
    for (CheckedRef descendant : descendantsOfType<RenderBlockFlow>(*blockContainer)) {
        if (descendant->childrenInline())
            integrationUtils().layOutInlineContentAgain(descendant);
    }
    return blockSize;
}

// A single-line text control centers its inner text in its content box in the block axis, by its first line box, and puts its placeholder,
// which it lays out apart from its normal flow, over the inner text, at its inline size, centered on it by its first line box too
// (RenderTextControlSingleLine::layout). A textarea puts it at the start of its content box, at its inline size
// (RenderTextControlMultiLine::layoutExcludedChildren).
void BlockFormattingContext::layoutTextControlContent(const BoxGeometry& textControlGeometry, const RenderBox* placeholder, const ConstraintsForBlockContent& constraints, BlockLayoutResult& result)
{
    auto& textControl = root();
    auto horizontalConstraints = constraints.horizontal();
    // Its auto block size does not come from its content (RenderTextControl::computeLogicalHeight), also when it is laid out on its own, where
    // the content box block size the root passes on to percentages is that of its containing block, unless its parent formatting context
    // gives it its block size, like a flex container.
    auto writingMode = textControl.writingMode();
    // An out-of-flow one has the block size its insets give it too.
    auto hasAutoBlockSize = textControl.style().logicalHeight(writingMode).isAuto() && !textControl.overridingBorderBoxLogicalHeight()
        && !(textControl.isOutOfFlowPositioned() && constraints.contentBoxBlockSize());
    auto contentBoxBlockSize = hasAutoBlockSize ? BlockFormattingUtils::definiteContentBoxBlockSize(textControl, textControlGeometry, { }, { }, writingMode) : constraints.contentBoxBlockSize();
    // A flex or grid container gives it the block size of its border box, which its content box comes from, not what percentages resolve against.
    if (auto borderBoxBlockSize = textControl.overridingBorderBoxLogicalHeight())
        contentBoxBlockSize = std::max(0_lu, *borderBoxBlockSize - textControlGeometry.verticalBorderAndPadding() - textControlGeometry.verticalSpaceForScrollbar());
    CheckedPtr container = LayoutIntegration::BlockIntegrationUtils::textControlInnerContainer(textControl);
    CheckedPtr innerText = container ? nullptr : LayoutIntegration::BlockIntegrationUtils::textControlInnerText(textControl);
    auto boxIndex = [&](const RenderBox* box) {
        return result.boxes.findIf([&](auto& entry) {
            return entry.renderer.ptr() == box;
        });
    };
    auto containerIndex = container ? boxIndex(container.get()) : notFound;
    auto innerTextIndex = innerText ? boxIndex(innerText.get()) : notFound;
    if ((container && containerIndex == notFound) || (innerText && innerTextIndex == notFound))
        return;
    // Where the placeholder goes: over the inner text of an input, at the start of the content box of a textarea.
    auto placeholderArea = LayoutRect { horizontalConstraints.logicalLeft, constraints.logicalTop(), horizontalConstraints.logicalWidth, 0_lu };
    auto placeholderIsAtLogicalLeftOfBorderBox = false;
    // Its own formatting context put the inner text in the container, from its left, which the inline start of a right-to-left text control is not.
    auto innerTextInlineStartInContainer = [&] {
        auto innerTextRect = LayoutIntegration::BlockIntegrationUtils::textControlInnerTextRectInInnerContainer(textControl);
        return textControl.writingMode().isLogicalLeftInlineStart() ? innerTextRect.x() : result.boxes[containerIndex].geometry.borderBoxWidth() - innerTextRect.maxX();
    };
    if (container) {
        auto innerTextRect = LayoutIntegration::BlockIntegrationUtils::textControlInnerTextRectInInnerContainer(textControl);
        placeholderArea = { BoxGeometry::borderBoxLeft(result.boxes[containerIndex].geometry) + innerTextInlineStartInContainer(), 0_lu, innerTextRect.width(), 0_lu };
    } else if (innerText) {
        auto& innerTextGeometry = result.boxes[innerTextIndex].geometry;
        placeholderArea = { BoxGeometry::borderBoxLeft(innerTextGeometry), 0_lu, innerTextGeometry.borderBoxWidth(), 0_lu };
    } else if (textControl.isRenderTextControlSingleLine()) {
        // Without an inner text, like when the author hides its container, the placeholder of an input has no inline size either, at the logical
        // left of its border box (RenderTextControlSingleLine::layout).
        placeholderArea = { };
        placeholderIsAtLogicalLeftOfBorderBox = true;
    }
    // The placeholder, at the inline size of the inner text, is laid out before the inner text is centered: one that sizes itself like its
    // content is as tall as its placeholder too, unless it has a block size of its own (RenderTextControl::computeLogicalHeight), and centers
    // the inner text in that block size.
    auto textControlState = ContainingBlockState {
        .blockContainer = textControl,
        .geometry = { },
        .inlineRange = { horizontalConstraints.logicalLeft, horizontalConstraints.logicalWidth },
        .borderBoxLogicalLeftInRoot = { },
        .hasInlineDirectionOppositeToRoot = false,
        .borderBoxLogicalTop = 0_lu,
        .borderAndPaddingBefore = constraints.logicalTop(),
        .contentBoxBlockSize = !contentBoxBlockSize && container ? std::optional { result.boxes[containerIndex].geometry.borderBoxHeight() } : contentBoxBlockSize,
        .fillAvailableBlockSize = constraints.fillAvailableBlockSize(),
        .replacedElementAvailableBlockSize = constraints.replacedElementAvailableBlockSize()
    };
    auto placeholderState = std::optional<ContainingBlockState> { };
    auto placeholderContentResult = std::optional<BlockLayoutResult> { };
    auto placeholderContentBlockSize = std::optional<LayoutUnit> { };
    if (placeholder) {
        auto geometry = computeBorderAndPadding(*placeholder, horizontalConstraints.logicalWidth);
        setContentBoxInlineSize(geometry, std::max(0_lu, placeholderArea.width() - geometry.horizontalBorderAndPadding()));
        geometry.setHorizontalMargin({ });
        geometry.setVerticalMargin({ });
        geometry.setLeft(placeholderArea.x());
        if (placeholderIsAtLogicalLeftOfBorderBox && !writingMode.isLogicalLeftInlineStart())
            geometry.setLeft(textControlGeometry.borderBoxWidth() - geometry.borderBoxWidth());
        placeholderState = containingBlockStateFor(*placeholder, geometry, textControlState);
        placeholderContentResult = layoutContentOfNestedRoot(downcast<RenderBlockFlow>(*placeholder), *placeholderState, textControlState);
        CheckedRef style = textControl.style();
        if (style->fieldSizing() == FieldSizing::Content && !style->logicalHeight(writingMode).isSpecified())
            placeholderContentBlockSize = placeholderState->geometry.borderBoxHeight() - textControlGeometry.verticalBorderAndPadding() - textControlGeometry.verticalSpaceForScrollbar();
    }
    if (container) {
        // The container of the inner text and the decorations, laid out by its own formatting context, takes the block size of the content
        // box when it is shorter, and of the border box at most, or that of the inner text and a strong password button, and is centered in
        // the content box.
        auto& containerGeometry = result.boxes[containerIndex].geometry;
        auto containerBlockSize = containerGeometry.borderBoxHeight();
        // One that sizes itself like its content gets its content box block size from the container, and from its placeholder.
        if (!contentBoxBlockSize)
            contentBoxBlockSize = std::max(containerBlockSize, placeholderContentBlockSize.value_or(0_lu));
        auto borderBoxBlockSize = *contentBoxBlockSize + textControlGeometry.verticalBorderAndPadding() + textControlGeometry.verticalSpaceForScrollbar();
        // An inner text taller than the border box takes the block size of the content box, in a container laid out again with all its content.
        // Like the text control's own layout (RenderTextControlSingleLine::layout), the block size of the container still comes from the inner
        // text it had before, so it then takes that of the border box.
        auto shrinksInnerText = LayoutIntegration::BlockIntegrationUtils::shrinkTextControlInnerText(textControl, *contentBoxBlockSize, borderBoxBlockSize);
        auto blockSize = containerBlockSize > borderBoxBlockSize ? borderBoxBlockSize : std::max(containerBlockSize, *contentBoxBlockSize);
        auto innerTextBlockSize = shrinksInnerText ? contentBoxBlockSize : std::nullopt;
        if (auto strongPasswordContainerBlockSize = LayoutIntegration::BlockIntegrationUtils::textControlStrongPasswordContainerBlockSize(textControl, innerTextBlockSize))
            blockSize = *strongPasswordContainerBlockSize;
        if (blockSize != containerBlockSize || shrinksInnerText) {
            auto containerConstraints = ConstraintsForIndependentFormattingContext {
                .containingBlockInlineSize = horizontalConstraints.logicalWidth,
                .containingBlockBlockSize = contentBoxBlockSize,
                .relayoutChildren = shrinksInnerText,
                .borderBoxInlineSize = containerGeometry.borderBoxWidth(),
                .borderBoxBlockSize = blockSize,
                .stretchFitBorderBoxInlineSize = { },
                .marginBefore = containerGeometry.marginBefore(),
                .marginAfter = containerGeometry.marginAfter(),
                .containingBlockMarginBefore = { },
                .containingBlockMarginAfter = { },
                .contentPercentageBasis = contentBoxBlockSize,
                .containingBlockAvailableBlockSize = *contentBoxBlockSize,
                .containingBlockAvailableBlockSizeIncludingMarginBorderPadding = borderBoxBlockSize,
                .borderBoxStripLogicalTop = { }
            };
            integrationUtils().layoutIndependentFormattingContext(*container, containerConstraints, { });
            containerGeometry.setContentBoxHeight(std::max(0_lu, blockSize - containerGeometry.verticalBorderAndPadding() - containerGeometry.verticalSpaceForScrollbar()));
        }
        containerGeometry.setTop(BoxGeometry::borderBoxTop(containerGeometry) + (*contentBoxBlockSize / 2 - blockSize / 2));
        auto innerTextRect = LayoutIntegration::BlockIntegrationUtils::textControlInnerTextRectInInnerContainer(textControl);
        placeholderArea = { BoxGeometry::borderBoxLeft(containerGeometry) + innerTextInlineStartInContainer(), BoxGeometry::borderBoxTop(containerGeometry) + innerTextRect.y(), innerTextRect.width(), innerTextRect.height() };
    } else if (innerText) {
        auto& innerTextGeometry = result.boxes[innerTextIndex].geometry;
        auto innerTextBlockSize = LayoutIntegration::BlockIntegrationUtils::firstLineBoxBlockSize(*innerText).value_or(innerTextGeometry.borderBoxHeight());
        auto centeringBlockSize = contentBoxBlockSize;
        if (!centeringBlockSize && placeholderContentBlockSize && textControl.isRenderTextControlSingleLine())
            centeringBlockSize = std::max(result.intrinsicContentBlockSize, *placeholderContentBlockSize);
        if (centeringBlockSize && *centeringBlockSize != innerTextBlockSize)
            innerTextGeometry.setTop(BoxGeometry::borderBoxTop(innerTextGeometry) + (*centeringBlockSize / 2 - innerTextBlockSize / 2));
        placeholderArea = { BoxGeometry::borderBoxLeft(innerTextGeometry), BoxGeometry::borderBoxTop(innerTextGeometry), innerTextGeometry.borderBoxWidth(), innerTextGeometry.borderBoxHeight() };
    }
    if (!placeholder)
        return;
    // Centered on the inner text by its first line box (RenderTextControlSingleLine::layout).
    auto& placeholderGeometry = placeholderState->geometry;
    auto placeholderTop = placeholderArea.y();
    if (placeholderArea.height()) {
        auto placeholderBlockSize = LayoutIntegration::BlockIntegrationUtils::firstLineBoxBlockSize(downcast<RenderBlockFlow>(*placeholder)).value_or(placeholderGeometry.borderBoxHeight());
        placeholderTop += placeholderArea.height() / 2 - placeholderBlockSize / 2;
    }
    placeholderGeometry.setTop(placeholderTop);
    if (placeholderContentBlockSize)
        result.intrinsicContentBlockSize = std::max(result.intrinsicContentBlockSize, *placeholderContentBlockSize);
    auto contentResult = WTF::move(*placeholderContentResult);
    auto intrinsicContentBlockSize = contentResult.intrinsicContentBlockSize;
    appendFloatContentResult(WTF::move(contentResult), result);
    result.boxes.append({ *placeholder, placeholderGeometry, intrinsicContentBlockSize, { }, { }, false, false, false });
}

// The content of a block formatting context root nested in this one, outside fragmentation and line grids, and its block size from it
// (CSS 2.2 §10.6.7).
BlockLayoutResult BlockFormattingContext::layoutContentOfNestedRoot(const RenderBlockFlow& box, ContainingBlockState& boxState, const ContainingBlockState& containingBlockState, const RootLineGrid& lineGrid)
{
    // With a block layout state of its own and its own text-box-trim only, like a float (layoutFloatContent).
    auto blockLayoutState = BlockLayoutState { { } };
    blockLayoutState.setLastFormattedLineRoots(Vector { m_blockLayoutState.lastFormattedLineRoots() });
    if (box.style().textBoxTrim() != TextBoxTrim::None)
        blockLayoutState.setTextBoxTrimState(textBoxTrimStateFor(box, { }));
    auto clampsOwnContent = startsLineClampOfRootContent(box, blockLayoutState);
    auto initialBlockLayoutState = blockLayoutState;
    auto layoutContent = [&](LayoutUnit shift) {
        auto constraints = ConstraintsForBlockContent { { HorizontalConstraints { boxState.inlineRange.min(), boxState.inlineRange.size() }, boxState.borderAndPaddingBefore + shift }, boxState.contentBoxBlockSize, boxState.fillAvailableBlockSize, boxState.replacedElementAvailableBlockSize, boxState.relayoutChildren || clampsOwnContent };
        return layoutContentOfRoot(box, constraints, blockLayoutState, lineGrid, [&] {
            return BlockFormattingContext { box, integrationUtils(), blockLayoutState }.layout(constraints, boxState.geometry, lineGrid);
        });
    };
    auto result = clampsOwnContent ? layoutContentOfRootWithItsLineClamp(box, blockLayoutState, initialBlockLayoutState, boxState.borderAndPaddingBefore, [&] {
        return layoutContent({ });
    }) : layoutContent({ });
    computeBlockSize(box, result.intrinsicContentBlockSize, containingBlockState, boxState.geometry);
    // align-content moves the content as a unit in the block size it gets from its content, where it is laid out again (RenderBlockFlow::layoutBlock).
    if (!box.style().alignContent().isNormal()) {
        if (auto shift = BlockFormattingUtils::alignContentShift(box, boxState.geometry.contentBoxHeight() - result.intrinsicContentBlockSize)) {
            blockLayoutState = initialBlockLayoutState;
            result = layoutContent(shift);
        }
    }
    return result;
}

// The outside marker of a list item is a block formatting context of its own, at the inline size that fits its content, laid out before the
// content of the list item, whose first formatted line it goes against (css-lists-3 §3.1, RenderListItem::layoutOutsideMarker). It joins the
// result before the list item (handleBlockContainerEnd), which places it once the line has its position (RenderListItem::placeOutsideMarker).
void BlockFormattingContext::layoutOutsideMarker(const RenderBox& listItem, const ContainingBlockState& listItemState)
{
    CheckedPtr listItemRenderer = dynamicDowncast<RenderListItem>(listItem);
    CheckedPtr marker = listItemRenderer ? listItemRenderer->outsideMarker() : nullptr;
    if (!marker)
        return;
    auto geometry = computeBorderAndPadding(*marker, listItemState.inlineRange.size());
    computeInlineSizeAndMargins(*marker, listItemState, geometry);
    computeFloatMargins(*marker, listItemState, geometry);
    auto markerState = containingBlockStateFor(*marker, geometry, listItemState);
    // Its content snaps to no line grid: its line goes against the first formatted line of the list item, which snaps to the one around the list
    // item (css-line-grid-1 §3.1), unlike in the render tree, which snaps it where the marker is before it places it (RenderListItem::layoutOutsideMarker).
    auto result = layoutContentOfNestedRoot(*marker, markerState, listItemState);
    LayoutIntegration::BlockIntegrationUtils::updateOutsideListMarkerLayoutBounds(listItem, markerState.geometry.borderBoxHeight());
    m_outsideMarkerResults.removeFirstMatching([&](auto& entry) {
        return entry.box.ptr() == marker.get();
    });
    m_outsideMarkerResults.append({ *marker, markerState.geometry, WTF::move(result) });
}

// The inline formatting context places an atomic inline-level box from its line-over side, which is the block-end one of the geometry the
// block formatting context gives it where its containing block inverts its lines (vertical-lr, horizontal-bt).
static BoxGeometry lineRelativeGeometry(const RenderBox& box, BoxGeometry geometry)
{
    if (!box.containingBlock()->writingMode().isLineInverted())
        return geometry;
    geometry.setVerticalMargin({ geometry.marginAfter(), geometry.marginBefore() });
    geometry.setVerticalBorder({ geometry.borderAfter(), geometry.borderBefore() });
    geometry.setVerticalPadding({ geometry.paddingAfter(), geometry.paddingBefore() });
    return geometry;
}

// An inline-block is a block formatting context of its own (CSS 2.2 §9.4.1) at the inline size that fits its content (§10.3.9), whose auto
// margins are zero (§10.3.9, §10.6.6) and whose block size comes from its content (§10.6.6, §10.6.7). The inline formatting context aligns it
// by the baseline of its last line box (§10.8.1). A ruby annotation box is one too, which the inline formatting context may stretch to the
// inline size of its base (RubyFormattingContext::sizeAnnotationBox).
std::optional<BoxGeometry> BlockFormattingContext::layoutInlineBlock(const RenderBox& box, std::optional<LayoutUnit> borderBoxInlineSize)
{
    if (!laysOutInlineBlock(box))
        return { };
    auto& containingBlockState = m_blockLayoutState.containingBlockStates().last();
    ASSERT(containingBlockState.blockContainer.ptr() == box.containingBlock());
    CheckedRef blockContainer = downcast<RenderBlockFlow>(box);
    // One orthogonal to its containing block is sized like a block-level one (layoutOrthogonalRoot), at the inline size that fits its content
    // into the available inline space, and its block size from its content, and has no baseline in the line (BoxGeometryUpdater::setInlineBlockBaseline
    // synthesizes it from its margin box). A ruby annotation box keeps that size: the inline size the inline formatting context stretches it to
    // (RubyFormattingContext::sizeAnnotationBox) is in its block axis, which its content gives its size.
    if (box.writingMode().isOrthogonal(containingBlockState.blockContainer->writingMode())) {
        auto [geometry, result] = layoutContentOfOrthogonalRoot(blockContainer, containingBlockState, containingBlockStateAtBlockStart(box));
        computeFloatMargins(box, containingBlockState, geometry);
        addRenderedLegendMargin(box, geometry);
        auto lineGeometry = lineRelativeGeometry(box, geometry);
        LayoutIntegration::BoxGeometryUpdater::setInlineBlockBaseline(blockContainer, lineGeometry, [&](const RenderBox& laidOutBox) -> const BoxGeometry* {
            return &laidOutBox == &box ? &lineGeometry : nullptr;
        });
        m_inlineBlockResults.removeFirstMatching([&](auto& entry) {
            return entry.box.ptr() == &box;
        });
        m_inlineBlockResults.append({ box, geometry, WTF::move(result) });
        return lineGeometry;
    }
    auto initialGeometry = [&] {
        auto geometry = containingBlockStateAtBlockStart(box).geometry;
        if (borderBoxInlineSize)
            geometry.setContentBoxWidth(std::max(0_lu, *borderBoxInlineSize - geometry.horizontalBorderAndPadding()));
        computeFloatMargins(box, containingBlockState, geometry);
        return geometry;
    };
    auto geometry = initialGeometry();
    auto boxState = containingBlockStateFor(box, geometry, containingBlockState);
    // The descendants marked for a new basis lose the intrinsic inline sizes that depend on it (through aspect ratios), which the inline size
    // comes from (RenderBlockFlow::layoutBlock marks them before it computes the width).
    if (LayoutIntegration::BlockIntegrationUtils::markPercentageHeightDescendantsForLayout(blockContainer, boxState.contentBoxBlockSize)) {
        geometry = initialGeometry();
        boxState = containingBlockStateFor(box, geometry, containingBlockState);
    }
    // A fieldset puts its rendered legend in its block-start border, which grows to take it, in its own writing mode.
    auto legendResult = BlockLayoutResult { };
    if (blockContainer->isFieldset()) {
        if (blockContainer->isWritingModeRoot())
            layoutRenderedLegendOfWritingModeRoot(blockContainer, boxState, legendResult);
        else
            layoutRenderedLegend(blockContainer, boxState, legendResult);
    }
    // Its content snaps to the line grid it establishes with the -webkit-line-grid name it has, if any, but not to the one around it (lineGridFor).
    auto lineGrid = RootLineGrid { };
    lineGrid.lineGrid = boxState.lineGrid;
    auto result = layoutContentOfNestedRoot(blockContainer, boxState, containingBlockState, lineGrid);
    appendFloatContentResult(WTF::move(legendResult), result);
    geometry = boxState.geometry;
    addRenderedLegendMargin(box, geometry);
    auto lineGeometry = lineRelativeGeometry(box, geometry);
    LayoutIntegration::BoxGeometryUpdater::setInlineBlockBaseline(blockContainer, lineGeometry, [&](const RenderBox& laidOutBox) -> const BoxGeometry* {
        if (&laidOutBox == &box)
            return &lineGeometry;
        auto index = result.boxes.findIf([&](auto& resultBox) {
            return resultBox.renderer.ptr() == &laidOutBox;
        });
        return index == notFound ? nullptr : &result.boxes[index].geometry;
    });
    m_inlineBlockResults.removeFirstMatching([&](auto& entry) {
        return entry.box.ptr() == &box;
    });
    m_inlineBlockResults.append({ box, geometry, WTF::move(result) });
    return lineGeometry;
}

// The content of a float the block formatting context lays out snaps to the line grid around it from where the float goes, where it stays
// when the float goes to the next fragmentainer (a float is placed before its layout).
void BlockFormattingContext::setLineGridOfFloatContent(BlockBreakToken::PushedFloat::Content& content, LayoutSize borderBoxOffsetInRoot)
{
    content.lineGrid = rootLineGridForNestedRoot(content.floatState, borderBoxOffsetInRoot);
    content.lineGridBorderBoxStripLogicalTop = stripLogicalTopOfRoot() + borderBoxOffsetInRoot.height();
}

// The block formatting context lays out the content of a float that is a block container, which breaks as a flow of its own in fragmented
// content (css-break-3 §2.1), unless it cannot be split (layoutFloatContent).
bool BlockFormattingContext::laysOutFloatContent(const RenderBox& box) const
{
    if (m_fragmentainer && !integrationUtils().fragmentedContentLayout())
        return false;
    return is<RenderBlockFlow>(box) && box.isFloating() && !BlockFormattingUtils::isOrthogonalToContainingBlock(box);
}

// A float orthogonal to its containing block, which is sized like a block-level one (layoutContentOfOrthogonalRoot) before it is placed, and is
// monolithic (css-break-3 §4.1): it goes to the next fragmentainer whole when it does not fit (pushesFloat), where it is laid out again.
bool BlockFormattingContext::laysOutOrthogonalFloat(const RenderBox& box) const
{
    return is<RenderBlockFlow>(box) && box.isFloating() && BlockFormattingUtils::isOrthogonalToContainingBlock(box);
}

// The content of a float is a block formatting context of its own (CSS 2.2 §9.4.1), at the inline size that fits it (§10.3.5), and the float
// gets its block size from it (§10.6.7). Unless the float is in a box that cannot be split, it breaks like a block container in the fragment
// of its containing block, one fragmentainer at a time from where the float goes, without the forced breaks of the boxes in the normal flow
// (css-break-3 §2.1, §3.1): in this one up to where the content of its containing block ends, above the cloned block-end border and padding
// of the block containers around it (§5.4), and its own when it clones them, from where it continues from the one before (contentBreakToken,
// none when only its block size of its own is left).
auto BlockFormattingContext::layoutFloatContent(const RenderBlockFlow& box, BlockBreakToken::PushedFloat::Content& content, LayoutUnit borderBoxLogicalTopInRoot, const BlockBreakToken::ContinuingFloat* continuingFloat, bool mayStartInNextFragmentainer) -> FloatContentLayout
{
    auto* contentBreakToken = continuingFloat ? continuingFloat->contentBreakToken.get() : nullptr;
    auto hasContentLeft = !continuingFloat || continuingFloat->hasContentLeft;
    auto contentBlockSizeLeft = continuingFloat ? continuingFloat->contentBlockSizeLeft : 0_lu;
    LayoutIntegration::BlockIntegrationUtils::markPercentageHeightDescendantsForLayout(box, content.floatState.contentBoxBlockSize);
    auto isContinuation = !!content.floatState.consumedBlockSize;
    // A fieldset puts its rendered legend in its block-start border, which grows to take it, in its first fragment, each time the float is laid
    // out there, from the state it has without the legend.
    auto legendResult = BlockLayoutResult { };
    auto fieldsetState = std::optional<ContainingBlockState> { };
    if (box.isFieldset() && !isContinuation && hasContentLeft) {
        fieldsetState = content.floatState;
        if (box.isWritingModeRoot())
            layoutRenderedLegendOfWritingModeRoot(box, *fieldsetState, legendResult);
        else
            layoutRenderedLegend(box, *fieldsetState, legendResult);
    }
    auto& floatState = fieldsetState ? *fieldsetState : content.floatState;
    // With a block layout state of its own and its own text-box-trim only, like an out-of-flow box (layoutOutOfFlowBox).
    auto blockLayoutState = BlockLayoutState { { } };
    blockLayoutState.setLastFormattedLineRoots(Vector { m_blockLayoutState.lastFormattedLineRoots() });
    if (box.style().textBoxTrim() != TextBoxTrim::None)
        blockLayoutState.setTextBoxTrimState(textBoxTrimStateFor(box, { }));
    // The line-clamp budget around it stays out of it (LineClampUpdater). Its content continues with what is left of its own in the
    // fragmentainers after the first one.
    auto clampsOwnContent = startsLineClampOfRootContent(box, blockLayoutState);
    if (clampsOwnContent && continuingFloat) {
        blockLayoutState.setLineClamp(continuingFloat->lineClamp);
        blockLayoutState.setClampAfterBox(continuingFloat->clampAfterBox.get());
    }
    auto horizontalConstraints = HorizontalConstraints { floatState.inlineRange.min(), floatState.inlineRange.size() };
    auto initialBlockLayoutState = blockLayoutState;
    auto borderBoxStripLogicalTop = stripLogicalTopOfRoot() + borderBoxLogicalTopInRoot;
    // The line grid stays where it is when the float goes to the next fragmentainer, and its rows start again at the top of the fragment where
    // the float continues, below the block-start border and padding of the box that establishes it, but not one around the fragmented flow.
    auto lineGrid = content.lineGrid;
    if (auto offset = borderBoxStripLogicalTop - content.lineGridBorderBoxStripLogicalTop) {
        if (lineGrid.lineGrid && lineGrid.lineGrid->outsideRoot) {
            if (!isContinuation)
                lineGrid.lineGrid->outsideRoot->borderBoxOffset.shrink(0_lu, offset);
            else if (!isAroundFragmentedFlow(lineGrid.lineGrid->blockContainer, box))
                lineGrid.lineGrid->outsideRoot->borderBoxOffset.setHeight(0_lu);
        }
        lineGrid.borderBoxOffsetInLayoutState.expand(0_lu, offset);
    }
    auto constraintsForContent = [&](LayoutUnit shift) {
        return ConstraintsForBlockContent { { horizontalConstraints, floatState.borderAndPaddingBefore + shift }, floatState.contentBoxBlockSize, floatState.fillAvailableBlockSize, floatState.replacedElementAvailableBlockSize, floatState.relayoutChildren || clampsOwnContent };
    };
    // One that avoids breaks inside goes to the next fragmentainer whole when it fits in one (goesWholeToNextFragmentainer), and breaks only
    // when it is taller (css-break-3 §4.4).
    // Nor does that of a multi-column container, which the fragmentainers slice where it is (hasContentFragmentedByRenderTree), nor that of
    // monolithic content (css-break-3 §4.1), which goes to the next fragmentainer whole when it does not fit (pushesFloat), like in the render
    // tree, which lays it out unpaginated (RenderLayoutState::computePaginationInformation).
    auto breaksInside = content.breaks && !box.multiColumnFlow() && !box.isUnsplittableForPagination();
    if (breaksInside && m_fragmentainer->blockSize && !isContinuation && isUnsplittableForPagination(box, m_fragmentainer->breakType())) {
        auto measuringBlockLayoutState = initialBlockLayoutState;
        auto wholeGeometry = floatState.geometry;
        auto wholeResult = BlockFormattingContext { box, integrationUtils(), measuringBlockLayoutState }.layout(constraintsForContent({ }), wholeGeometry, lineGrid);
        computeBlockSize(box, wholeResult.intrinsicContentBlockSize, content.containingBlockState, wholeGeometry);
        breaksInside = !goesWholeToNextFragmentainer(box, wholeGeometry.marginBoxHeight());
    }
    // In content past the end of the fragmentainer, below block-start border and padding of a box around it that crossed the end, which the
    // strip of fragmentainers breaks, its content breaks across the fragmentainers from where it is in the strip, like that content.
    auto& containingBlockState = m_blockLayoutState.containingBlockStates().last();
    auto isPastFragmentainerEnd = breaksInside && m_fragmentainer->blockSize && !isContinuation && borderBoxOffsetInRoot(containingBlockState).height() + containingBlockState.borderAndPaddingBefore >= m_fragmentainer->availableBlockSize();
    auto breaks = breaksInside && m_fragmentainer->blockSize && !isPastFragmentainerEnd;
    auto fragmentEnd = m_fragmentainer ? fragmentainerEndForContent() : LayoutUnit::max();
    auto clonedBlockEnd = breaks && clonesDecorations(floatState) ? floatState.geometry.borderAndPaddingAfter() : 0_lu;
    auto layoutContent = [&](LayoutUnit shift) {
        auto constraints = constraintsForContent(shift);
        if (!breaksInside) {
            return layoutContentOfRoot(box, constraints, blockLayoutState, lineGrid, [&] {
                return BlockFormattingContext { box, integrationUtils(), blockLayoutState }.layout(constraints, floatState.geometry, lineGrid);
            });
        }
        if (isPastFragmentainerEnd)
            return (*integrationUtils().fragmentedContentLayout())(box, blockLayoutState, constraints, floatState.geometry, lineGrid, borderBoxStripLogicalTop, false);
        auto rootBlockOffset = m_fragmentainer->rootBlockOffset + borderBoxLogicalTopInRoot;
        auto blockSize = m_fragmentainer->blockSize ? std::optional { m_fragmentainer->rootBlockOffset + fragmentEnd - clonedBlockEnd } : std::nullopt;
        auto fragmentainer = FragmentainerConstraints { blockSize, m_fragmentainer->type, rootBlockOffset, !isContinuation && rootBlockOffset > 0, false, false, m_fragmentainer->stripLogicalTop };
        fragmentainer.breaksLikePages = m_fragmentainer->breaksLikePages;
        return BlockFormattingContext { box, integrationUtils(), blockLayoutState }.layout(constraints, floatState.geometry, lineGrid, fragmentainer, contentBreakToken);
    };
    // One that goes past the end of the fragmentainer starts in the next one, where its content goes, like in the strip of fragmentainers,
    // unless nothing is above it in this one, which the content of each fragmentainer makes progress through (css-break-3 §4.4).
    auto startsPastFragmentainerEnd = breaks && !isContinuation && mayStartInNextFragmentainer && borderBoxLogicalTopInRoot >= fragmentEnd;
    // line-clamp: auto clamps at the possible clamp point where all of its content across the fragmentainers fits its block size limit, which
    // the content in each of them clamps at then.
    auto clampsAtAutoClampPoint = clampsOwnContent && LineClampUpdater::isAutoLineClampRoot(box);
    if (clampsAtAutoClampPoint && breaks && !isContinuation && hasContentLeft) {
        auto wholeBlockLayoutState = initialBlockLayoutState;
        auto wholeGeometry = floatState.geometry;
        layoutContentOfRootWithItsLineClamp(box, wholeBlockLayoutState, initialBlockLayoutState, floatState.borderAndPaddingBefore, [&] {
            return (*integrationUtils().fragmentedContentLayout())(box, wholeBlockLayoutState, constraintsForContent({ }), wholeGeometry, lineGrid, borderBoxStripLogicalTop, false);
        });
        blockLayoutState = initialBlockLayoutState;
    }
    auto result = BlockLayoutResult { };
    if (hasContentLeft && !startsPastFragmentainerEnd) {
        result = clampsOwnContent && !(clampsAtAutoClampPoint && breaks) ? layoutContentOfRootWithItsLineClamp(box, blockLayoutState, initialBlockLayoutState, floatState.borderAndPaddingBefore, [&] {
            return layoutContent({ });
        }) : layoutContent({ });
    }
    if (!hasContentLeft)
        result.intrinsicContentBlockSize = contentBlockSizeLeft;
    computeBlockSize(box, result.intrinsicContentBlockSize, content.containingBlockState, floatState.geometry);
    // align-content moves the content as a unit in the block size the float gets from that of its content, where it is laid out again, but
    // not in one at least as tall as a fragmentainer, like the render tree does (RenderBlockFlow::layoutBlock), nor in a fragment after the first.
    auto contentShift = 0_lu;
    if (hasContentLeft && !isContinuation && !box.style().alignContent().isNormal() && (!m_fragmentainer || floatState.geometry.borderBoxHeight() < m_fragmentainer->wholeBlockSize())) {
        if (auto shift = BlockFormattingUtils::alignContentShift(box, floatState.geometry.contentBoxHeight() - result.intrinsicContentBlockSize)) {
            blockLayoutState = initialBlockLayoutState;
            contentShift = shift;
            result = layoutContent(shift);
        }
    }
    auto fragmentGeometry = floatState.geometry;
    computeBlockSizeAfterBreaks(box, floatState, result.intrinsicContentBlockSize, content.containingBlockState, fragmentGeometry);
    auto floatContentLayout = FloatContentLayout { { }, fragmentGeometry, { }, { }, false, { }, { }, { } };
    if (startsPastFragmentainerEnd)
        floatContentLayout.offsetPastFragmentainerEnd = borderBoxLogicalTopInRoot - fragmentEnd;
    // It continues in the next fragmentainer when its content does, or its block size of its own crosses the end of this one, unless none of
    // its content fits here, where it goes to the next one whole, or this one has no room for a fragment after its first, which then takes
    // all of what its block size leaves. Its fragment fills the rest of this one, but no more than its block size of its own leaves.
    auto fragmentBlockSize = std::max(0_lu, fragmentEnd - borderBoxLogicalTopInRoot);
    auto crossesFragmentainerEnd = borderBoxLogicalTopInRoot + fragmentGeometry.borderBoxHeight() > fragmentEnd && (fragmentBlockSize || !isContinuation);
    if (breaks && !result.isBreakBeforeContent && (startsPastFragmentainerEnd || result.breakToken || crossesFragmentainerEnd)) {
        // The content beside it and after it avoids and clears all of it, which goes on past the end of the fragmentainer, where its margin box
        // ends in the strip of fragmentainers, which its content laid out across them from where the float goes tells, like the render tree
        // has it, and which this fragment's margin box ends at then. Its content is laid out in this fragmentainer again after that, which the
        // renderers of its content keep.
        auto marginBoxStripLogicalBottom = continuingFloat ? continuingFloat->marginBoxStripLogicalBottom : 0_lu;
        if (!continuingFloat) {
            auto wholeBlockLayoutState = initialBlockLayoutState;
            auto wholeGeometry = floatState.geometry;
            auto wholeResult = (*integrationUtils().fragmentedContentLayout())(box, wholeBlockLayoutState, constraintsForContent(contentShift), wholeGeometry, lineGrid, borderBoxStripLogicalTop, false);
            computeBlockSize(box, wholeResult.intrinsicContentBlockSize, content.containingBlockState, wholeGeometry);
            marginBoxStripLogicalBottom = borderBoxStripLogicalTop + wholeGeometry.borderBoxHeight() + wholeGeometry.marginAfter();
            if (hasContentLeft && !startsPastFragmentainerEnd) {
                blockLayoutState = initialBlockLayoutState;
                result = layoutContent(contentShift);
            }
        }
        if (auto blockSizeLeft = blockSizeLeftOfItsOwn(floatState, content.containingBlockState))
            fragmentBlockSize = std::min(fragmentBlockSize, *blockSizeLeft);
        floatContentLayout.fragmentGeometry = floatState.geometry;
        sliceAtFragmentainerEnd(floatContentLayout.fragmentGeometry, fragmentBlockSize, !!clonedBlockEnd);
        floatContentLayout.consumedBlockSize = consumedBlockSizeThrough(floatState, fragmentBlockSize, clonedBlockEnd);
        if (auto contentBreakToken = std::exchange(result.breakToken, std::nullopt))
            floatContentLayout.contentBreakToken = makeUnique<BlockBreakToken>(WTF::move(*contentBreakToken));
        floatContentLayout.hasContentLeft = hasContentLeft && (startsPastFragmentainerEnd || floatContentLayout.contentBreakToken);
        if (!floatContentLayout.hasContentLeft) {
            auto contentBlockSize = floatState.consumedBlockSize.value_or(ContainingBlockState::ConsumedBlockSize { }).contentBox + result.intrinsicContentBlockSize;
            floatContentLayout.contentBlockSizeLeft = std::max(0_lu, contentBlockSize - floatContentLayout.consumedBlockSize->contentBox);
            // What the fragment took past the end of its content is of its block-end padding and border, which the fragments after have less of.
            floatContentLayout.consumedBlockSize->contentBox = std::min(floatContentLayout.consumedBlockSize->contentBox, contentBlockSize);
        }
        floatContentLayout.marginBoxStripLogicalBottom = marginBoxStripLogicalBottom;
        if (clampsOwnContent) {
            floatContentLayout.lineClamp = blockLayoutState.lineClamp();
            floatContentLayout.clampAfterBox = blockLayoutState.clampAfterBox();
        }
        auto& fragment = floatContentLayout.fragmentGeometry;
        auto fragmentMarginBoxStripLogicalBottom = borderBoxStripLogicalTop + fragment.borderBoxHeight() + fragment.marginAfter();
        if (floatContentLayout.marginBoxStripLogicalBottom > fragmentMarginBoxStripLogicalBottom)
            fragment.setVerticalMargin({ fragment.marginBefore(), floatContentLayout.marginBoxStripLogicalBottom - borderBoxStripLogicalTop - fragment.borderBoxHeight() });
        else
            floatContentLayout.marginBoxStripLogicalBottom = fragmentMarginBoxStripLogicalBottom;
    }
    if (fieldsetState && !startsPastFragmentainerEnd)
        appendFloatContentResult(WTF::move(legendResult), result);
    floatContentLayout.result = WTF::move(result);
    return floatContentLayout;
}

// A float that continues from the fragmentainer before goes on at its start, before the content there (css-break-3 §2.1), in the fragments of
// the block containers around it that continue here, below the block-start border and padding of those that clone theirs (§5.4), at the start
// of the content box of the innermost one, where its inline position stays, and its content goes up to where the content of that one ends.
// The block containers around a float from the fragmentainer before that continue in this one, which it goes in, resumed for it only.
void BlockFormattingContext::withOpenBlockContainers(const Vector<BlockBreakToken::OpenBlockContainer>& openBlockContainers, NOESCAPE const Function<void()>& function)
{
    auto& containingBlockStates = m_blockLayoutState.containingBlockStates();
    auto stateCount = containingBlockStates.size();
    auto marginCollapse = m_blockLayoutState.marginCollapse();
    auto textBoxTrimState = m_blockLayoutState.textBoxTrimState();
    auto blockStepExtraSpaceToResume = m_blockStepExtraSpaceToResume;
    auto breakToken = BlockBreakToken { 0, { }, { }, false, { }, false };
    breakToken.openBlockContainers = openBlockContainers;
    resumeAfterBreak(breakToken);
    function();
    containingBlockStates.shrink(stateCount);
    m_blockLayoutState.marginCollapse() = WTF::move(marginCollapse);
    m_blockLayoutState.setTextBoxTrimState(WTF::move(textBoxTrimState));
    m_blockStepExtraSpaceToResume = blockStepExtraSpaceToResume;
}

// The containing block of a float from the fragmentainer before, here or at the start of the fragmentainer when it has no fragment here.
FloatingContext::ContainingBlock BlockFormattingContext::containingBlockForFloatFromFragmentainerBefore(const ContainingBlockState& containingBlockStateBefore, const FloatingContext::ContainingBlock& containingBlockBefore)
{
    for (auto& state : m_blockLayoutState.containingBlockStates()) {
        if (state.blockContainer.ptr() == containingBlockStateBefore.blockContainer.ptr())
            return containingBlockForFloats(state);
    }
    return { Point<FormattingContextRoot> { LayoutPoint { containingBlockBefore.borderBoxTopLeft.x().value(), 0_lu } }, containingBlockBefore.contentBox };
}

void BlockFormattingContext::layoutContinuingFloat(const BlockBreakToken::ContinuingFloat& continuingFloat, BlockLayoutResult& result)
{
    CheckedRef box = continuingFloat.box;
    auto content = continuingFloat.content;
    auto& floatItemBefore = continuingFloat.floatItem;
    auto& placedFloats = m_blockLayoutState.ensurePlacedFloats(root().layoutBox());
    auto floatingContext = floatingContextForSidesOf(box, placedFloats);
    auto geometryInRoot = floatItemBefore.boxGeometry();
    geometryInRoot.setHorizontalMargin(floatItemBefore.inlineAxisMargin());
    geometryInRoot.setVerticalMargin({ { }, geometryInRoot.marginAfter() });
    auto containingBlock = FloatingContext::ContainingBlock { };
    auto floatContentLayout = FloatContentLayout { };
    withOpenBlockContainers(continuingFloat.openBlockContainers, [&] {
        containingBlock = containingBlockForFloatFromFragmentainerBefore(content.containingBlockState, continuingFloat.containingBlock);
        auto contentLogicalTop = m_blockLayoutState.containingBlockStates().last().contentBoxLogicalTop();
        geometryInRoot.setTopLeft({ floatItemBefore.absoluteBorderBoxRect().left() - containingBlock.borderBoxTopLeft.x().value(), contentLogicalTop - containingBlock.borderBoxTopLeft.y().value() });
        // One that starts here goes as far below the start as it was past the end of the fragmentainer before, which the rest of the block-start
        // border and padding that crossed it may take already, beside or below the floats here, without its block-start margin, which the break
        // truncates (css-break-3 §5.2), and it may start past the end of this one too when floats are above it.
        auto mayStartInNextFragmentainer = false;
        if (auto offset = continuingFloat.offsetPastFragmentainerEnd) {
            geometryInRoot.setTop(std::max(contentLogicalTop, *offset) - containingBlock.borderBoxTopLeft.y().value());
            geometryInRoot.setTopLeft(floatingContext.positionForFloat(box->layoutBox(), geometryInRoot, containingBlock));
            auto& floatGeometry = content.floatState.geometry;
            floatGeometry.setVerticalMargin({ { }, floatGeometry.marginAfter() });
            content.floatState.consumedBlockSize = std::nullopt;
            mayStartInNextFragmentainer = BoxGeometry::borderBoxTop(geometryInRoot) > contentLogicalTop - containingBlock.borderBoxTopLeft.y().value();
        } else
            continueFromFragmentainerBefore(content.floatState, *content.floatState.consumedBlockSize);
        auto borderBoxLogicalTopInRoot = containingBlock.borderBoxTopLeft.y().value() + BoxGeometry::borderBoxTop(geometryInRoot);
        floatContentLayout = layoutFloatContent(downcast<RenderBlockFlow>(box), content, borderBoxLogicalTopInRoot, &continuingFloat, mayStartInNextFragmentainer);
    });
    setBlockAxisGeometry(geometryInRoot, floatContentLayout.fragmentGeometry);
    auto floatItem = floatingContext.makeFloatItem(box->layoutBox(), geometryInRoot, containingBlock.borderBoxTopLeft);
    // Relative to its containing block, in its inline direction, or to the root when that has no fragment here.
    auto geometry = continuingFloat.geometry;
    setBlockAxisGeometry(geometry, floatContentLayout.fragmentGeometry);
    auto borderBoxLeft = BoxGeometry::borderBoxLeft(geometryInRoot);
    auto& containingBlockState = content.containingBlockState;
    geometry.setTopLeft({ containingBlockState.hasInlineDirectionOppositeToRoot ? containingBlockState.geometry.borderBoxWidth() - borderBoxLeft - geometry.borderBoxWidth() : borderBoxLeft, BoxGeometry::borderBoxTop(geometryInRoot) });
    auto contentResult = std::exchange(floatContentLayout.result, { });
    auto startsInNextFragmentainer = !!floatContentLayout.offsetPastFragmentainerEnd;
    continueFloat(box, WTF::move(content), floatContentLayout, geometry, floatItem, containingBlock);
    placedFloats.add(WTF::move(floatItem));
    if (startsInNextFragmentainer)
        return;
    auto intrinsicContentBlockSize = contentResult.intrinsicContentBlockSize;
    appendFloatContentResult(WTF::move(contentResult), result);
    result.boxes.append({ box, WTF::move(geometry), intrinsicContentBlockSize, { }, { }, false, false, false });
}

bool BlockFormattingContext::hasFloatsContinuingInNextFragmentainer() const
{
    return !m_continuingFloats.isEmpty() || m_inlineContentFloatResults.containsIf([](auto& entry) {
        return entry.second.consumedBlockSize && !entry.second.offsetPastFragmentainerEnd;
    });
}

// A float whose content or block size of its own continues in the next fragmentainer goes on there (layoutContinuingFloat), unless it goes
// there whole (pushFloatsThatDoNotFit).
void BlockFormattingContext::continueFloat(const RenderBox& box, BlockBreakToken::PushedFloat::Content&& content, FloatContentLayout& floatContentLayout, const BoxGeometry& geometry, const PlacedFloats::Item& floatItem, const FloatingContext::ContainingBlock& containingBlock)
{
    m_continuingFloats.removeFirstMatching([&](auto& continuingFloat) {
        return continuingFloat.box.ptr() == &box;
    });
    if (!floatContentLayout.consumedBlockSize)
        return;
    content.floatState.consumedBlockSize = floatContentLayout.consumedBlockSize;
    m_continuingFloats.append({ box, { }, WTF::move(content), geometry, floatItem, containingBlock, std::exchange(floatContentLayout.contentBreakToken, nullptr), floatContentLayout.hasContentLeft, floatContentLayout.contentBlockSizeLeft, floatContentLayout.marginBoxStripLogicalBottom, floatContentLayout.offsetPastFragmentainerEnd, floatContentLayout.lineClamp, floatContentLayout.clampAfterBox });
}

const BlockFormattingContext::FloatContent* BlockFormattingContext::floatContent(const Box& floatBox) const
{
    auto index = m_floatContents.findIf([&](auto& floatContent) {
        return &floatContent.box->layoutBox() == &floatBox;
    });
    return index == notFound ? nullptr : &m_floatContents[index];
}

void BlockFormattingContext::handleOutOfFlowBox(const RenderBox& box, BlockLayoutResult& result)
{
    auto& parentState = m_blockLayoutState.containingBlockStates().last();
    ASSERT(parentState.blockContainer.ptr() == box.parent());
    CheckedRef parentStyle = parentState.blockContainer->style();
    auto isLeftToRight = parentStyle->writingMode().isBidiLTR();
    // Boxes in the top layer use the initial containing block as their static position rectangle (css-position-4 §2.1).
    if (RefPtr element = box.element(); element && element->isInTopLayer()) [[unlikely]] {
        result.outOfFlowBoxes.append({ box, { }, { } });
        return;
    }

    // Where the block-start margin edge of the box would be with position: static. While the parent still waits for its top, that is its
    // content box top, which its block-start margins collapse with.
    auto staticBlockPosition = parentState.borderBoxLogicalTop ? m_blockLayoutState.marginCollapse().collapsedLogicalBottom() - *parentState.borderBoxLogicalTop : parentState.borderAndPaddingBefore;

    // A box that was inline-level before it got blockified goes where text-align puts the start of a line, beside the floats at its static
    // position.
    auto lineRange = [&] {
        auto& inlineRange = parentState.inlineRange;
        auto* placedFloats = m_blockLayoutState.placedFloats();
        auto lineStart = inlineRange.min();
        auto lineEnd = inlineRange.max();
        if (placedFloats && !placedFloats->isEmpty()) {
            auto& rootState = m_blockLayoutState.containingBlockStates().first();
            auto hypotheticalPosition = this->hypotheticalPosition();
            auto floats = floatsAtHypotheticalPosition(hypotheticalPosition);
            auto staticBlockPositionInRoot = hypotheticalPosition.borderBoxLogicalTop;
            auto floatingContext = FloatingContext { root().layoutBox(), floats, { }, rootState.geometry.borderBoxWidth() };
            std::tie(lineStart, lineEnd) = spaceBesideFloats(floatingContext, parentState, staticBlockPositionInRoot, staticBlockPositionInRoot);
        }
        std::tie(lineStart, lineEnd) = spaceOnLineGridColumns(parentState, lineStart, lineEnd);
        return LayoutRange { lineStart, lineEnd - lineStart };
    };
    auto staticInlinePosition = [&] {
        if (!box.style().originalDisplay().isInlineType())
            return parentState.inlineRange.min();
        auto inlineRange = lineRange();
        switch (parentStyle->textAlign()) {
        case Style::TextAlign::Left:
        case Style::TextAlign::WebKitLeft:
            return isLeftToRight ? inlineRange.min() : inlineRange.max();
        case Style::TextAlign::Right:
        case Style::TextAlign::WebKitRight:
            return isLeftToRight ? inlineRange.max() : inlineRange.min();
        case Style::TextAlign::Center:
        case Style::TextAlign::WebKitCenter:
            return inlineRange.min() + inlineRange.size() / 2;
        case Style::TextAlign::End:
            return inlineRange.max();
        case Style::TextAlign::Justify:
        case Style::TextAlign::Start:
            break;
        }
        return inlineRange.min();
    };
    result.outOfFlowBoxes.append({ box, staticInlinePosition(), staticBlockPosition });
}

// The result is in the logical coordinates of the containing block, whose inline axis is the box's block axis in an orthogonal flow. Border and
// padding keep the box's own sides, and the scrollbars their physical axes.
static void transposeToContainingBlockAxes(BoxGeometry& geometry, OutOfFlowGeometry::AxisGeometry& inlineAxis, OutOfFlowGeometry::AxisGeometry& blockAxis)
{
    std::swap(inlineAxis, blockAxis);
    geometry.setBorder({ { geometry.borderBefore(), geometry.borderAfter() }, { geometry.borderStart(), geometry.borderEnd() } });
    geometry.setPadding({ { geometry.paddingBefore(), geometry.paddingAfter() }, { geometry.paddingStart(), geometry.paddingEnd() } });
    geometry.setContentBoxSize({ geometry.contentBoxHeight(), geometry.contentBoxWidth() });
    geometry.setSpaceForScrollbar({ geometry.verticalSpaceForScrollbar(), geometry.horizontalSpaceForScrollbar() });
}

// A replaced element, a table, a flex container, a WebVTT cue box, a form control or a block container whose content the block formatting
// context does not lay out as a nested root, whose own formatting context lays it out through the render tree; the block formatting context
// places it, and sizes it when it is neither replaced nor a table (css-position-3 §4.3), from its content when its block size is auto.
BlockLayoutResult BlockFormattingContext::layoutOutOfFlowIndependentFormattingContext(const RenderBox& root, const OutOfFlowContainingBlock& containingBlock, const OutOfFlowGeometry::StaticPosition& staticPosition, const std::optional<OutOfFlowGeometry::DefaultAnchor>& defaultAnchor, const std::optional<LineGridInLayoutState>& containingBlockLineGrid)
{
    auto geometry = computeBorderAndPadding(root, containingBlock.inlineSize);
    auto outOfFlowGeometry = OutOfFlowGeometry { root, { containingBlock.inlineSize, containingBlock.blockSize, containingBlock.writingMode, containingBlock.isScrollContainer, containingBlock.scrollableContainingBlock, containingBlock.fillAvailableBlockSize, containingBlock.fixedPositionOverflowArea, containingBlock.originalContainingBlock }, staticPosition, defaultAnchor, geometry.horizontalBorderAndPadding(), geometry.verticalBorderAndPadding() };
    // In content broken into fragmentainers, the render tree breaks the content of the box from where it goes, unless it cannot be split or is a
    // multi-column container, which the render tree does not break across pages, and lays it out again where it goes when its estimate of
    // where that is was wrong, like for a box whose block-end edge places it.
    CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(root);
    auto breaksContent = containingBlock.borderBoxStripLogicalTop && !root.isUnsplittableForPagination() && !root.isRenderVTTCue() && !(blockFlow && blockFlow->multiColumnFlow());
    auto borderBoxStripLogicalTop = [&](LayoutUnit borderBoxBlockStart) -> std::optional<LayoutUnit> {
        if (!breaksContent)
            return { };
        return *containingBlock.borderBoxStripLogicalTop + containingBlock.blockStart + borderBoxBlockStart;
    };
    auto [inlineAxis, blockAxis] = [&] -> std::pair<OutOfFlowGeometry::AxisGeometry, OutOfFlowGeometry::AxisGeometry> {
        // A replaced element from its natural size and aspect ratio (CSS 2.2 §10.3.8, §10.6.5), and a table from its columns, which do not
        // stretch it (css-position-3 §4.3, RenderTable::updateLogicalWidth).
        if (root.isRenderReplaced() || root.isRenderOrLegacyRenderSVGRoot() || is<RenderTable>(root)) {
            // The content of a table snaps to the line grid around it from where it would go with no size.
            auto estimatedBorderBoxBlockStart = outOfFlowGeometry.computeReplacedBlockAxisGeometry({ }).borderBoxStart;
            auto lineGrid = lineGridForOutOfFlowBox(root, containingBlock, containingBlockLineGrid, containingBlock.inlineStart + outOfFlowGeometry.computeReplacedInlineAxisGeometry({ }).borderBoxStart, containingBlock.blockStart + estimatedBorderBoxBlockStart, { });
            auto replacedSize = outOfFlowReplacedBorderBoxSize(root, containingBlock, outOfFlowGeometry, geometry);
            auto replacedInlineSize = replacedSize.transform([](auto size) { return size.width(); });
            auto replacedBlockSize = replacedSize.transform([](auto size) { return size.height(); });
            auto borderBoxSize = integrationUtils().layoutOutOfFlowIndependentFormattingContext(root, replacedInlineSize, replacedBlockSize, { }, lineGrid, borderBoxStripLogicalTop(estimatedBorderBoxBlockStart));
            auto blockAxis = outOfFlowGeometry.computeReplacedBlockAxisGeometry(borderBoxSize.height());
            if (breaksContent && blockAxis.borderBoxStart != estimatedBorderBoxBlockStart) {
                borderBoxSize = integrationUtils().layoutOutOfFlowIndependentFormattingContext(root, replacedInlineSize, replacedBlockSize, { }, lineGrid, borderBoxStripLogicalTop(blockAxis.borderBoxStart));
                blockAxis = outOfFlowGeometry.computeReplacedBlockAxisGeometry(borderBoxSize.height());
            }
            return { outOfFlowGeometry.computeReplacedInlineAxisGeometry(borderBoxSize.width()), blockAxis };
        }
        auto contentInlineSizes = std::optional<IntrinsicWidthConstraints> { };
        if (outOfFlowGeometry.needsContentInlineSizes())
            contentInlineSizes = LayoutIntegration::BlockIntegrationUtils::independentFormattingContextIntrinsicInlineSizes(root, geometry.horizontalBorderAndPadding());
        auto inlineAxis = outOfFlowGeometry.computeInlineAxisGeometry(contentInlineSizes);
        auto borderBoxBlockSize = outOfFlowGeometry.definiteContentBoxBlockSize().transform([&](auto contentBoxBlockSize) {
            return contentBoxBlockSize + geometry.verticalBorderAndPadding();
        });
        // A WebVTT cue box positions itself once laid out (RenderVTTCue::positionCueBox: the cue box positioning of the WebVTT rendering rules),
        // from the inline position and the block position the block formatting context gives it.
        if (root.isRenderVTTCue()) {
            auto borderBoxSize = integrationUtils().layoutOutOfFlowIndependentFormattingContext(root, inlineAxis.borderBoxSize, { }, containingBlock.inlineStart + inlineAxis.borderBoxStart);
            auto blockAxis = outOfFlowGeometry.computeBlockAxisGeometry(borderBoxSize.height() - geometry.verticalBorderAndPadding(), inlineAxis.borderBoxSize);
            LayoutIntegration::BlockIntegrationUtils::positionWebVTTCueBox(root, containingBlock.blockStart + blockAxis.borderBoxStart);
            return { inlineAxis, blockAxis };
        }
        // Its content snaps to the line grid around it from where it goes before it is laid out.
        auto borderBoxBlockStart = outOfFlowGeometry.computeBlockAxisGeometry(borderBoxBlockSize.value_or(geometry.verticalBorderAndPadding()) - geometry.verticalBorderAndPadding(), inlineAxis.borderBoxSize).borderBoxStart;
        auto lineGrid = lineGridForOutOfFlowBox(root, containingBlock, containingBlockLineGrid, containingBlock.inlineStart + inlineAxis.borderBoxStart, containingBlock.blockStart + borderBoxBlockStart, inlineAxis.borderBoxSize);
        auto borderBoxSize = integrationUtils().layoutOutOfFlowIndependentFormattingContext(root, inlineAxis.borderBoxSize, borderBoxBlockSize, { }, lineGrid, borderBoxStripLogicalTop(borderBoxBlockStart));
        auto blockAxis = outOfFlowGeometry.computeBlockAxisGeometry(borderBoxSize.height() - geometry.verticalBorderAndPadding(), inlineAxis.borderBoxSize);
        if (breaksContent && blockAxis.borderBoxStart != borderBoxBlockStart) {
            borderBoxSize = integrationUtils().layoutOutOfFlowIndependentFormattingContext(root, inlineAxis.borderBoxSize, borderBoxBlockSize, { }, lineGrid, borderBoxStripLogicalTop(blockAxis.borderBoxStart));
            blockAxis = outOfFlowGeometry.computeBlockAxisGeometry(borderBoxSize.height() - geometry.verticalBorderAndPadding(), inlineAxis.borderBoxSize);
        }
        return { inlineAxis, blockAxis };
    }();
    setContentBoxInlineSize(geometry, inlineAxis.borderBoxSize);
    setContentBoxBlockSize(geometry, blockAxis.borderBoxSize);
    // In the logical coordinates of the containing block, like layoutOutOfFlowBox.
    if (outOfFlowGeometry.isOrthogonal())
        transposeToContainingBlockAxes(geometry, inlineAxis, blockAxis);
    geometry.setHorizontalMargin({ inlineAxis.marginStart, inlineAxis.marginEnd });
    geometry.setLeft(containingBlock.inlineStart + inlineAxis.borderBoxStart);
    geometry.setVerticalMargin({ blockAxis.marginStart, blockAxis.marginEnd });
    geometry.setTop(containingBlock.blockStart + blockAxis.borderBoxStart);
    // And it stays where its own layout leaves it.
    if (root.isRenderVTTCue()) {
        auto location = LayoutIntegration::BlockIntegrationUtils::borderBoxLogicalLocation(root);
        geometry.setLeft(location.x());
        geometry.setTop(location.y());
    }

    auto margins = [](LayoutUnit margin) {
        auto adjoiningMargins = AdjoiningMargins { };
        adjoiningMargins.add(margin);
        return adjoiningMargins;
    };
    auto result = BlockLayoutResult { };
    result.boxes.append({ root, geometry, geometry.contentBoxHeight(), margins(geometry.marginBefore()), margins(geometry.marginAfter()), false, false, true });
    return result;
}

BlockLayoutResult BlockFormattingContext::layoutOutOfFlowBox(const RenderBox& outOfFlowBox, const OutOfFlowContainingBlock& containingBlock, const OutOfFlowGeometry::StaticPosition& staticPosition, const std::optional<OutOfFlowGeometry::DefaultAnchor>& defaultAnchor, const std::optional<LineGridInLayoutState>& containingBlockLineGrid, const FragmentedOutOfFlowContentLayout* fragmentedContentLayout)
{
    if (!is<RenderBlockFlow>(outOfFlowBox) || outOfFlowBox.isRenderVTTCue() || LayoutIntegration::BlockIntegrationUtils::laysOutThroughRenderTree(outOfFlowBox))
        return layoutOutOfFlowIndependentFormattingContext(outOfFlowBox, containingBlock, staticPosition, defaultAnchor, containingBlockLineGrid);
    auto result = BlockLayoutResult { };
    CheckedRef box = downcast<RenderBlockFlow>(outOfFlowBox);
    // In the box's own writing mode, which its content is laid out in.
    auto geometry = computeBorderAndPadding(box, containingBlock.inlineSize);
    auto outOfFlowGeometry = OutOfFlowGeometry { box, { containingBlock.inlineSize, containingBlock.blockSize, containingBlock.writingMode, containingBlock.isScrollContainer, containingBlock.scrollableContainingBlock, containingBlock.fillAvailableBlockSize, containingBlock.fixedPositionOverflowArea, containingBlock.originalContainingBlock }, staticPosition, defaultAnchor, geometry.horizontalBorderAndPadding(), geometry.verticalBorderAndPadding() };

    // The box establishes an independent formatting context for its content, a block formatting context with a block layout state of its own,
    // in the box's writing mode, with the last formatted lines of the boxes with trim-end in it.
    auto blockLayoutState = BlockLayoutState { { } };
    blockLayoutState.setLastFormattedLineRoots(Vector { m_blockLayoutState.lastFormattedLineRoots() });
    auto contentFormattingContext = BlockFormattingContext { box, integrationUtils(), blockLayoutState };
    // Its own text-box-trim only: its lines are not the first or last formatted line of the boxes it is in, which only look into their in-flow
    // children (css-pseudo-4 §2.1.1). The render tree path gives it a start trim an ancestor has not used yet (TextBoxTrimmer).
    if (box->style().textBoxTrim() != TextBoxTrim::None)
        blockLayoutState.setTextBoxTrimState(contentFormattingContext.textBoxTrimStateFor(box, { }));
    // The percentage block sizes in its content resolve against the block size its insets or its own block size give it, when that does not
    // depend on the inline size being measured.
    auto contentInlineSizes = std::optional<IntrinsicWidthConstraints> { };
    // The code of a form control like a text control measures it, with its scrollbars.
    auto hasIntrinsicInlineSizesOfItsOwn = LayoutIntegration::BlockIntegrationUtils::hasIntrinsicInlineSizesOfItsOwn(box);
    if (outOfFlowGeometry.needsContentInlineSizes() && hasIntrinsicInlineSizesOfItsOwn)
        contentInlineSizes = LayoutIntegration::BlockIntegrationUtils::independentFormattingContextIntrinsicInlineSizes(box, geometry.horizontalBorderAndPadding());
    else if (outOfFlowGeometry.needsContentInlineSizes()) {
        auto measuredContentBoxBlockSize = outOfFlowGeometry.definiteContentBoxBlockSize().transform([&](auto contentBoxBlockSize) {
            return std::max(0_lu, contentBoxBlockSize - geometry.verticalSpaceForScrollbar());
        });
        contentInlineSizes = contentFormattingContext.computeIntrinsicInlineSizes(box, measuredContentBoxBlockSize);
        contentInlineSizes = multiColumnContainerIntrinsicInlineSizes(box, *contentInlineSizes, measuredContentBoxBlockSize);
    }
    // Its scrollbars take part in the sizes of its content (RenderBlock::computeIntrinsicLogicalWidths).
    if (contentInlineSizes && !hasIntrinsicInlineSizesOfItsOwn) {
        auto scrollbarInlineSize = LayoutUnit { box->intrinsicScrollbarLogicalWidthIncludingGutter() };
        contentInlineSizes = IntrinsicWidthConstraints { contentInlineSizes->minimum + scrollbarInlineSize, contentInlineSizes->maximum + scrollbarInlineSize };
    }
    auto inlineAxis = outOfFlowGeometry.computeInlineAxisGeometry(contentInlineSizes);
    // The theme sizes a meter or a progress element from the border box its insets and size give it, which stays where they put it
    // (RenderMeter::updateLogicalWidth, RenderMeter::computeLogicalHeight, RenderProgress::computeLogicalHeight).
    inlineAxis.borderBoxSize = LayoutIntegration::BlockIntegrationUtils::themeAdjustedBorderBoxInlineSize(box, inlineAxis.borderBoxSize);
    setContentBoxInlineSize(geometry, inlineAxis.borderBoxSize);
    auto contentBoxBlockSize = outOfFlowGeometry.definiteContentBoxBlockSize(inlineAxis.borderBoxSize).transform([&](auto contentBoxBlockSize) {
        return std::max(0_lu, contentBoxBlockSize - geometry.verticalSpaceForScrollbar());
    });
    // A fieldset puts its rendered legend in its block-start border, which grows to take it, which takes room from the content box of a block
    // size of its own, and adds to an auto one, like content (layoutRenderedLegend).
    auto fieldsetIntrinsicBorder = 0_lu;
    if (box->isFieldset()) {
        auto horizontalConstraints = HorizontalConstraints { geometry.borderAndPaddingStart() + scrollbarInlineStartSpace(box, geometry), geometry.contentBoxWidth() };
        auto legendLayout = contentFormattingContext.layoutRenderedLegendOfRoot({ { horizontalConstraints, geometry.borderAndPaddingBefore() }, contentBoxBlockSize, { }, { } }, geometry);
        fieldsetIntrinsicBorder = legendLayout.fieldsetIntrinsicBorder;
        appendFloatContentResult(WTF::move(legendLayout.result), result);
        geometry.setVerticalBorder({ geometry.borderBefore() + fieldsetIntrinsicBorder, geometry.borderAfter() });
        if (contentBoxBlockSize)
            contentBoxBlockSize = std::max(0_lu, *contentBoxBlockSize - fieldsetIntrinsicBorder);
    }

    auto intrinsicContentBlockSize = LayoutUnit { };
    // Where the content broke across the fragmentainers from.
    auto fragmentedContentBorderBoxBlockStart = std::optional<LayoutUnit> { };
    // content-visibility skips the content of a box, which stays as it is.
    if (box->firstChild() && !box->layoutContext().isSkippedContentRootForLayout(box)) {
        LayoutIntegration::BlockIntegrationUtils::markPercentageHeightDescendantsForLayout(box, contentBoxBlockSize);
        auto horizontalConstraints = HorizontalConstraints { geometry.borderAndPaddingStart() + scrollbarInlineStartSpace(box, geometry), geometry.contentBoxWidth() };
        // The available block size of its content is its own definite block size, and otherwise the one of its containing block, less its block
        // margins, border and padding for -webkit-fill-available (RenderBox::availableLogicalHeightUsing).
        auto fillAvailableBlockSize = contentBoxBlockSize.value_or([&] {
            auto writingMode = box->writingMode();
            auto margin = [&](auto& margin) {
                return margin.isAuto() ? 0_lu : Style::evaluateMinimum<LayoutUnit>(margin, containingBlock.inlineSize, box->style().usedZoomForLength());
            };
            return containingBlock.fillAvailableBlockSize.value_or(0_lu) - margin(box->style().marginBefore(writingMode)) - margin(box->style().marginAfter(writingMode)) - geometry.verticalBorderAndPadding();
        }());
        auto replacedElementAvailableBlockSize = contentBoxBlockSize.value_or(containingBlock.availableBlockSizeIncludingMarginBorderPadding.value_or(0_lu));
        auto relayoutChildren = LayoutIntegration::BlockIntegrationUtils::contentBoxInlineSizeChanged(box, geometry.contentBoxWidth());
        // Its content snaps to the line grid around it from where it goes before it is laid out, without content, like the render tree path,
        // which lays it out again where it goes but keeps the lines.
        auto borderBoxBlockStart = outOfFlowGeometry.computeBlockAxisGeometry(fieldsetIntrinsicBorder + geometry.verticalSpaceForScrollbar(), inlineAxis.borderBoxSize).borderBoxStart;
        auto lineGrid = lineGridForOutOfFlowBox(box, containingBlock, containingBlockLineGrid, containingBlock.inlineStart + inlineAxis.borderBoxStart, containingBlock.blockStart + borderBoxBlockStart, inlineAxis.borderBoxSize);
        auto rootLineGrid = rootLineGridForOutOfFlowBox(box, lineGrid);
        // The line-clamp budget around it stays out of it (LineClampUpdater).
        auto clampsOwnContent = startsLineClampOfRootContent(box, blockLayoutState);
        auto contentConstraints = ConstraintsForBlockContent { { horizontalConstraints, geometry.borderAndPaddingBefore() }, contentBoxBlockSize, fillAvailableBlockSize, replacedElementAvailableBlockSize, relayoutChildren || clampsOwnContent };
        auto initialBlockLayoutState = blockLayoutState;
        auto layoutContent = [&] {
            if (!fragmentedContentLayout) {
                return layoutContentOfRoot(box, contentConstraints, blockLayoutState, rootLineGrid, [&] {
                    return contentFormattingContext.layout(contentConstraints, geometry, rootLineGrid);
                });
            }
            // In fragmented content, from where it goes. When that depends on its block size, it is where the whole content puts it, which is
            // right unless the box crosses the end of a fragmentainer: breaking its content there makes it taller, which would move it and change
            // where its content breaks (css-break-3 §5.5 does not require that to be right), unlike in the render tree, which places it from the
            // block size its broken content gives it.
            fragmentedContentBorderBoxBlockStart = borderBoxBlockStart;
            if (outOfFlowGeometry.blockAxisBorderBoxStartDependsOnSize()) {
                auto wholeContentBlockLayoutState = blockLayoutState;
                auto wholeContentBlockSize = BlockFormattingContext { box, integrationUtils(), wholeContentBlockLayoutState }.layout(contentConstraints, geometry, rootLineGrid).intrinsicContentBlockSize;
                fragmentedContentBorderBoxBlockStart = outOfFlowGeometry.computeBlockAxisGeometry(wholeContentBlockSize + fieldsetIntrinsicBorder + geometry.verticalSpaceForScrollbar(), inlineAxis.borderBoxSize).borderBoxStart;
            }
            return (*fragmentedContentLayout)(box, blockLayoutState, contentConstraints, geometry, rootLineGrid, containingBlock.blockStart + *fragmentedContentBorderBoxBlockStart);
        };
        auto contentResult = clampsOwnContent ? layoutContentOfRootWithItsLineClamp(box, blockLayoutState, initialBlockLayoutState, geometry.borderAndPaddingBefore(), [&] {
            return layoutContent();
        }) : layoutContent();
        intrinsicContentBlockSize = contentResult.intrinsicContentBlockSize;
        result.invisibleBoxes.appendVector(WTF::move(contentResult.invisibleBoxes));
        result.boxes.appendVector(WTF::move(contentResult.boxes));
        result.outOfFlowBoxes.appendVector(WTF::move(contentResult.outOfFlowBoxes));
        result.outOfFlowContainingBlockLineGrids.appendVector(WTF::move(contentResult.outOfFlowContainingBlockLineGrids));
    } else if (auto contentBlockSize = BlockFormattingUtils::emptyEditableContentBlockSize(box))
        intrinsicContentBlockSize = *contentBlockSize;
    // Size containment sizes the box as if it had no content (css-contain-2 §3.2, RenderBox::overrideLogicalHeightForSizeContainment).
    if (box->shouldApplySizeContainment())
        intrinsicContentBlockSize = box->explicitIntrinsicInnerLogicalHeight().value_or(0_lu);
    // The code of a text control or a list box gives it the block size it has as if it had its content, with its scrollbar (computeBlockSize).
    auto scrollbarBlockSize = geometry.verticalSpaceForScrollbar();
    if (auto formControlContentBlockSize = LayoutIntegration::BlockIntegrationUtils::formControlIntrinsicContentBlockSize(box)) {
        intrinsicContentBlockSize = *formControlContentBlockSize;
        scrollbarBlockSize = { };
    }

    auto blockAxis = outOfFlowGeometry.computeBlockAxisGeometry(intrinsicContentBlockSize + fieldsetIntrinsicBorder + scrollbarBlockSize, inlineAxis.borderBoxSize);
    blockAxis.borderBoxSize = LayoutIntegration::BlockIntegrationUtils::themeAdjustedBorderBoxBlockSize(box, inlineAxis.borderBoxSize, blockAxis.borderBoxSize);
    setContentBoxBlockSize(geometry, blockAxis.borderBoxSize);

    if (outOfFlowGeometry.isOrthogonal())
        transposeToContainingBlockAxes(geometry, inlineAxis, blockAxis);
    geometry.setHorizontalMargin({ inlineAxis.marginStart, inlineAxis.marginEnd });
    geometry.setLeft(containingBlock.inlineStart + inlineAxis.borderBoxStart);
    geometry.setVerticalMargin({ blockAxis.marginStart, blockAxis.marginEnd });
    // A box whose content broke across the fragmentainers stays where it broke from, where the fragments merge into the strip.
    geometry.setTop(containingBlock.blockStart + fragmentedContentBorderBoxBlockStart.value_or(blockAxis.borderBoxStart));

    auto margins = [](LayoutUnit margin) {
        auto adjoiningMargins = AdjoiningMargins { };
        adjoiningMargins.add(margin);
        return adjoiningMargins;
    };
    result.boxes.append({ box, geometry, intrinsicContentBlockSize, margins(geometry.marginBefore()), margins(geometry.marginAfter()), false, false, false });
    // Its renderer keeps what the legend adds to its block-start border and margin, which does not move it, apart from its own (appendNestedRoot).
    if (box->isFieldset()) {
        result.boxes.last().fieldsetIntrinsicBorder = fieldsetIntrinsicBorder;
        result.boxes.last().fieldsetIntrinsicMarginBefore = renderedLegendMarginBefore(box, geometry.contentBoxWidth());
    }
    return result;
}

ContainingBlockState BlockFormattingContext::containingBlockStateForRoot(const ConstraintsForBlockContent& constraints, const BoxGeometry& rootGeometry) const
{
    auto horizontalConstraints = constraints.horizontal();
    return {
        .blockContainer = root(),
        .geometry = rootGeometry,
        .inlineRange = { horizontalConstraints.logicalLeft, horizontalConstraints.logicalWidth },
        .borderBoxLogicalLeftInRoot = { },
        .hasInlineDirectionOppositeToRoot = false,
        .borderBoxLogicalTop = 0_lu,
        .borderAndPaddingBefore = constraints.logicalTop(),
        .contentBoxBlockSize = constraints.contentBoxBlockSize(),
        .fillAvailableBlockSize = constraints.fillAvailableBlockSize(),
        .replacedElementAvailableBlockSize = constraints.replacedElementAvailableBlockSize(),
        .margins = { },
        .isLaidOutThroughRenderTree = false,
        .relayoutChildren = constraints.relayoutChildren(),
        .lineCountThroughLastBlockLevelBox = 0,
        .blockEndChildren = { { }, { }, constraints.logicalTop() }
    };
}

ContainingBlockState BlockFormattingContext::containingBlockStateFor(const RenderBox& blockContainer, const BoxGeometry& geometry, const ContainingBlockState& parentState) const
{
    auto contentBoxBlockSize = BlockFormattingUtils::definiteContentBoxBlockSize(blockContainer, geometry, percentageBasis(blockContainer, parentState), stretchFitBorderBoxBlockSizes(geometry, parentState), root().writingMode(), containingBlockIsTableCell(parentState));
    return {
        .blockContainer = blockContainer,
        .geometry = geometry,
        .inlineRange = { geometry.borderAndPaddingStart() + scrollbarInlineStartSpace(blockContainer, geometry), geometry.contentBoxWidth() },
        .borderBoxLogicalLeftInRoot = inlineStartInRoot(parentState, BoxGeometry::borderBoxLeft(geometry), geometry.borderBoxWidth()),
        .hasInlineDirectionOppositeToRoot = blockContainer.writingMode().isLogicalLeftInlineStart() != root().writingMode().isLogicalLeftInlineStart(),
        .borderBoxLogicalTop = { },
        .borderAndPaddingBefore = geometry.borderAndPaddingBefore(),
        .contentBoxBlockSize = contentBoxBlockSize,
        .fillAvailableBlockSize = BlockFormattingUtils::availableBlockSize(blockContainer, geometry, contentBoxBlockSize, parentState.contentBoxBlockSize, parentState.fillAvailableBlockSize, stretchFitBorderBoxBlockSizes(geometry, parentState), root().writingMode(), AvailableLogicalHeightType::ExcludeMarginBorderPadding),
        .replacedElementAvailableBlockSize = BlockFormattingUtils::availableBlockSize(blockContainer, geometry, contentBoxBlockSize, parentState.contentBoxBlockSize, parentState.replacedElementAvailableBlockSize, stretchFitBorderBoxBlockSizes(geometry, parentState), root().writingMode(), AvailableLogicalHeightType::IncludeMarginBorderPadding),
        .margins = { },
        .isLaidOutThroughRenderTree = false,
        // -webkit-line-clamp counts the lines of everything in it again (RenderBlockFlow::layoutBlock).
        .relayoutChildren = LayoutIntegration::BlockIntegrationUtils::contentBoxInlineSizeChanged(blockContainer, geometry.contentBoxWidth()) || (m_blockLayoutState.lineClamp() && m_blockLayoutState.lineClamp()->isLegacy),
        .lineCountThroughLastBlockLevelBox = 0,
        .blockEndChildren = { { }, { }, geometry.borderAndPaddingBefore() },
        .lineGrid = lineGridFor(blockContainer, parentState)
    };
}

// Like RenderLayoutState::propagateLineGridInfo and establishLineGrid: the line grid around a box that cannot be split across pages does not
// reach its content, and a block container with a -webkit-line-grid name snaps its content to the nearest line grid around it with that
// name, or establishes one.
std::optional<ContainingBlockState::LineGrid> BlockFormattingContext::lineGridFor(const RenderBox& blockContainer, const ContainingBlockState& parentState) const
{
    auto lineGrid = blockContainer.isUnsplittableForPagination() ? std::nullopt : parentState.lineGrid;
    CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(blockContainer);
    auto& name = blockContainer.style().lineGrid();
    if (!blockFlow || name.isNone())
        return lineGrid;
    auto establishedLineGrid = ContainingBlockState::LineGrid { *blockFlow, { } };
    if (!lineGrid)
        return establishedLineGrid;
    if (lineGrid->blockContainer->style().lineGrid() == name)
        return lineGrid;
    CheckedPtr<const RenderBlockFlow> currentGridContainer = lineGrid->blockContainer.ptr();
    for (auto& state : m_blockLayoutState.containingBlockStates() | std::views::reverse) {
        if (state.lineGrid && state.lineGrid->blockContainer.ptr() == currentGridContainer)
            continue;
        if (!state.lineGrid)
            return establishedLineGrid;
        currentGridContainer = state.lineGrid->blockContainer.ptr();
        if (currentGridContainer->style().lineGrid() == name)
            return state.lineGrid;
    }
    if (m_rootLineGrid.isInLayoutStateOfRoot) {
        if (auto lineGridOutsideRoot = LayoutIntegration::BlockIntegrationUtils::lineGridOutsideRoot(root(), name, *currentGridContainer))
            return lineGridOutsideRoot;
        return establishedLineGrid;
    }
    // Those around a root that the block formatting context around it lays out.
    auto& lineGridsAroundRoot = m_rootLineGrid.lineGridsAroundRoot;
    auto index = lineGridsAroundRoot.reverseFindIf([&](auto& lineGridAround) {
        return lineGridAround.blockContainer->style().lineGrid() == name;
    });
    if (index == notFound)
        return establishedLineGrid;
    auto& [gridContainer, borderBoxOffsetInLayoutState] = lineGridsAroundRoot[index];
    auto logicalBorderBoxOffset = root().writingMode().isHorizontal() ? borderBoxOffsetInLayoutState : borderBoxOffsetInLayoutState.transposedSize();
    return ContainingBlockState::LineGrid { gridContainer, ContainingBlockState::LineGrid::OutsideRoot { logicalBorderBoxOffset - m_rootLineGrid.borderBoxOffsetInLayoutState, gridContainer->borderAndPaddingBefore() } };
}

// From the left of the root's border box, like the offsets of the render tree layout state (RenderLayoutState::layoutOffset).
LayoutSize BlockFormattingContext::logicalLeftAndTopInRoot(LayoutUnit inlineStartInRoot, LayoutUnit borderBoxInlineSize, LayoutUnit logicalTopInRoot) const
{
    if (root().writingMode().isLogicalLeftInlineStart())
        return { inlineStartInRoot, logicalTopInRoot };
    return { m_blockLayoutState.containingBlockStates().first().geometry.borderBoxWidth() - inlineStartInRoot - borderBoxInlineSize, logicalTopInRoot };
}

LayoutSize BlockFormattingContext::borderBoxLogicalLeftAndTopInRoot(const ContainingBlockState& blockContainerState)
{
    if (&blockContainerState == &m_blockLayoutState.containingBlockStates().first())
        return { };
    auto offsetInRoot = borderBoxOffsetInRoot(blockContainerState);
    return logicalLeftAndTopInRoot(offsetInRoot.width(), blockContainerState.geometry.borderBoxWidth(), offsetInRoot.height());
}

// The line grid of the content of a block container, and the ones around it, from a box's border box in the root, in the coordinates of the render
// tree layout state.
// In the coordinates of the render tree's layout state, from the logical left.
LayoutSize BlockFormattingContext::offsetInLayoutState(LayoutSize offsetInRoot) const
{
    auto offset = m_rootLineGrid.borderBoxOffsetInLayoutState + offsetInRoot;
    return root().writingMode().isHorizontal() ? offset : offset.transposedSize();
}

std::optional<LineGridInLayoutState> BlockFormattingContext::lineGridInLayoutState(const ContainingBlockState& containingBlockState, LayoutSize borderBoxOffset)
{
    if (!containingBlockState.lineGrid)
        return { };
    // From the containing block to the root, which those around the root follow, unless one in between has none, which ends the search for a
    // name. The containing block is in the containing block states, or the state of a box being laid out whose parent is the last one.
    auto& containingBlockStates = m_blockLayoutState.containingBlockStates();
    auto isInContainingBlockStates = containingBlockStates.containsIf([&](auto& state) {
        return &state == &containingBlockState;
    });
    auto states = Vector<const ContainingBlockState*> { };
    if (!isInContainingBlockStates)
        states.append(&containingBlockState);
    auto skipsInnerStates = isInContainingBlockStates;
    for (auto& state : containingBlockStates | std::views::reverse) {
        if (skipsInnerStates) {
            if (&state != &containingBlockState)
                continue;
            skipsInnerStates = false;
        }
        states.append(&state);
    }
    auto innerStateCount = size_t { 0 };
    while (innerStateCount < states.size() && states[innerStateCount]->lineGrid)
        ++innerStateCount;
    auto lineGrids = Vector<LineGridInLayoutState::LineGrid> { };
    auto addLineGrid = [&](const RenderBlockFlow& blockContainer, LayoutSize offset) {
        if (lineGrids.isEmpty() || lineGrids.last().blockContainer.ptr() != &blockContainer)
            lineGrids.append({ blockContainer, offset });
    };
    if (innerStateCount == states.size()) {
        for (auto& lineGrid : m_rootLineGrid.lineGridsAroundRoot)
            addLineGrid(lineGrid.blockContainer, lineGrid.borderBoxOffset);
    }
    // The block container that establishes a line grid in the root is in the states, which may not be in the containing block states anymore.
    auto gridContainerOffset = [&](const ContainingBlockState::LineGrid& lineGrid) {
        if (lineGrid.outsideRoot)
            return lineGrid.outsideRoot->borderBoxOffset;
        for (auto* state : states) {
            if (state->blockContainer.ptr() == lineGrid.blockContainer.ptr())
                return borderBoxLogicalLeftAndTopInRoot(*state);
        }
        return lineGridBorderBoxOffsetAndBorderAndPaddingBefore(lineGrid).first;
    };
    for (auto index = innerStateCount; index--;) {
        auto& lineGrid = *states[index]->lineGrid;
        addLineGrid(lineGrid.blockContainer, offsetInLayoutState(gridContainerOffset(lineGrid)));
    }
    return LineGridInLayoutState { WTF::move(lineGrids), offsetInLayoutState(borderBoxOffset) };
}

// -webkit-line-align puts the edges of the space the block-level boxes in a block container go in, and the out-of-flow boxes that were inline-level,
// on the columns of the line grid of its content, from the border box of the block container that establishes it, the start pushed in and the end
// pulled back to the nearest column (RenderBlock::adjustLogicalLeftOffsetForLine, adjustLogicalRightOffsetForLine).
std::pair<LayoutUnit, LayoutUnit> BlockFormattingContext::spaceOnLineGridColumns(const ContainingBlockState& blockContainerState, LayoutUnit start, LayoutUnit end)
{
    auto& lineGrid = blockContainerState.lineGrid;
    CheckedRef blockContainer = blockContainerState.blockContainer;
    if (!lineGrid || blockContainer->style().lineAlign() == LineAlign::None || lineGrid->blockContainer->writingMode().computedWritingMode() != blockContainer->writingMode().computedWritingMode())
        return { start, end };
    float columnWidth = lineGrid->blockContainer->style().fontCascade().primaryFont().maxCharWidth();
    if (!columnWidth)
        return { start, end };
    auto offset = borderBoxLogicalLeftAndTopInRoot(blockContainerState).width() - lineGridBorderBoxOffsetAndBorderAndPaddingBefore(*lineGrid).first.width();
    // From the left of the block container's border box, like the columns.
    auto isLeftToRight = blockContainer->writingMode().isLogicalLeftInlineStart();
    auto borderBoxInlineSize = blockContainerState.geometry.borderBoxWidth();
    auto left = isLeftToRight ? start : borderBoxInlineSize - end;
    auto right = isLeftToRight ? end : borderBoxInlineSize - start;
    left += fmodf(columnWidth - fmodf((left + offset).toFloat(), columnWidth), columnWidth);
    right -= ceilf(fmodf(fmodf((right + offset).toFloat(), columnWidth), columnWidth));
    if (isLeftToRight)
        return { left, right };
    return { borderBoxInlineSize - right, borderBoxInlineSize - left };
}

// A box the render tree lays out on its own gets the line grid around it from the layout state of its containing block, which the block
// formatting context lays out, unless it cannot be split across pages (RenderLayoutState::propagateLineGridInfo).
std::optional<LineGridInLayoutState> BlockFormattingContext::lineGridForBoxLaidOutThroughRenderTree(const RenderBox& box, const ContainingBlockState& containingBlockState, LayoutSize borderBoxOffset)
{
    if (box.isUnsplittableForPagination())
        return { };
    return lineGridInLayoutState(containingBlockState, borderBoxOffset);
}

std::pair<LayoutSize, LayoutUnit> BlockFormattingContext::lineGridBorderBoxOffsetAndBorderAndPaddingBefore(const ContainingBlockState::LineGrid& lineGrid)
{
    if (auto& outsideRoot = lineGrid.outsideRoot)
        return { outsideRoot->borderBoxOffset, outsideRoot->borderAndPaddingBefore };
    auto& containingBlockStates = m_blockLayoutState.containingBlockStates();
    auto gridContainerState = containingBlockStates.findIf([&](auto& state) {
        return state.blockContainer.ptr() == lineGrid.blockContainer.ptr();
    });
    if (gridContainerState == notFound) {
        ASSERT_NOT_REACHED();
        return { };
    }
    return { borderBoxLogicalLeftAndTopInRoot(containingBlockStates[gridContainerState]), containingBlockStates[gridContainerState].borderAndPaddingBefore };
}

// A block formatting context root the block formatting context lays out snaps its content to the line grid from its border box, where the
// margins put it before it is laid out, and so does the content of a float the block formatting context lays out, from where the float goes.
std::optional<ContainingBlockState::LineGrid> BlockFormattingContext::lineGridForNestedRoot(const ContainingBlockState& rootState, LayoutSize borderBoxOffsetInRoot)
{
    auto& lineGrid = rootState.lineGrid;
    if (!lineGrid)
        return { };
    if (lineGrid->blockContainer.ptr() == rootState.blockContainer.ptr())
        return ContainingBlockState::LineGrid { lineGrid->blockContainer, { } };
    auto [gridOffset, borderAndPaddingBefore] = lineGridBorderBoxOffsetAndBorderAndPaddingBefore(*lineGrid);
    auto rowStartInColumns = lineGrid->outsideRoot ? lineGrid->outsideRoot->rowStartInColumns : std::nullopt;
    return ContainingBlockState::LineGrid { lineGrid->blockContainer, ContainingBlockState::LineGrid::OutsideRoot { gridOffset - borderBoxOffsetInRoot, borderAndPaddingBefore, rowStartInColumns } };
}

// The line grid of the content of a block formatting context root the block formatting context lays out, or of a float, and the ones around it.
RootLineGrid BlockFormattingContext::rootLineGridForNestedRoot(const ContainingBlockState& rootState, std::optional<LayoutSize> borderBoxOffsetInRoot)
{
    auto offsetInRoot = borderBoxOffsetInRoot.value_or(borderBoxLogicalLeftAndTopInRoot(rootState));
    auto lineGridsAround = lineGridInLayoutState(m_blockLayoutState.containingBlockStates().last(), offsetInRoot);
    return {
        lineGridForNestedRoot(rootState, offsetInRoot),
        m_rootLineGrid.borderBoxOffsetInLayoutState + offsetInRoot,
        false,
        lineGridsAround ? WTF::move(lineGridsAround->lineGrids) : Vector<LineGridInLayoutState::LineGrid> { }
    };
}

// The line grid of the content of a block container that out-of-flow boxes in the content may have as their containing block, which they are
// laid out with once the content is: one that is positioned, or the one around a positioned inline box (RenderObject::containingBlock).
void BlockFormattingContext::addLineGridOfOutOfFlowContainingBlock(const RenderBox& blockContainer, const ContainingBlockState& blockContainerState, BlockLayoutResult& result)
{
    if (!blockContainerState.lineGrid)
        return;
    if (auto lineGrid = lineGridInLayoutState(blockContainerState, borderBoxLogicalLeftAndTopInRoot(blockContainerState)))
        result.outOfFlowContainingBlockLineGrids.append({ blockContainer, WTF::move(*lineGrid) });
}

// An out-of-flow box gets the line grid of the content of its containing block unless it cannot be split across pages, from where it goes in its
// containing block, in the coordinates of the render tree layout state (RenderLayoutState::computeOffsets).
std::optional<LineGridInLayoutState> BlockFormattingContext::lineGridForOutOfFlowBox(const RenderBox& box, const OutOfFlowContainingBlock& containingBlock, const std::optional<LineGridInLayoutState>& containingBlockLineGrid, LayoutUnit borderBoxInlineStart, LayoutUnit borderBoxBlockStart, LayoutUnit borderBoxInlineSize) const
{
    if (!containingBlockLineGrid || box.isUnsplittableForPagination())
        return { };
    // From the left of the border box of the containing block, which has its size.
    CheckedRef containingBlockRenderer = *box.containingBlock();
    auto logicalLeft = containingBlock.writingMode.isLogicalLeftInlineStart() ? borderBoxInlineStart : containingBlockRenderer->logicalWidth() - borderBoxInlineStart - borderBoxInlineSize;
    auto offset = LayoutSize { logicalLeft, borderBoxBlockStart };
    if (!containingBlock.writingMode.isHorizontal())
        offset = offset.transposedSize();
    return LineGridInLayoutState { containingBlockLineGrid->lineGrids, containingBlockLineGrid->boxBorderBoxOffset + offset };
}

// The line grid an out-of-flow box whose content the block formatting context lays out snaps its content to: the one around it, or the nearest
// one around it with the name the box has, unless the box establishes that one (RenderLayoutState::establishLineGrid).
RootLineGrid BlockFormattingContext::rootLineGridForOutOfFlowBox(const RenderBox& box, const std::optional<LineGridInLayoutState>& lineGrid) const
{
    CheckedRef blockFlow = downcast<RenderBlockFlow>(box);
    CheckedRef style = box.style();
    auto& name = style->lineGrid();
    auto establishedLineGrid = name.isNone() ? std::nullopt : std::optional { ContainingBlockState::LineGrid { blockFlow, { } } };
    if (!lineGrid || lineGrid->lineGrids.isEmpty())
        return { establishedLineGrid, { }, false, { } };
    auto isHorizontal = box.writingMode().isHorizontal();
    auto logicalOffset = [&](LayoutSize offset) {
        return isHorizontal ? offset : offset.transposedSize();
    };
    auto borderBoxOffset = logicalOffset(lineGrid->boxBorderBoxOffset);
    auto lineGridsAround = lineGrid->lineGrids;
    auto index = lineGridsAround.size() - 1;
    if (!name.isNone() && lineGridsAround[index].blockContainer->style().lineGrid() != name) {
        index = lineGridsAround.reverseFindIf([&](auto& lineGridAround) {
            return lineGridAround.blockContainer->style().lineGrid() == name;
        });
        if (index == notFound)
            return { establishedLineGrid, borderBoxOffset, false, WTF::move(lineGridsAround) };
        auto namedLineGrid = lineGridsAround[index];
        lineGridsAround.append(WTF::move(namedLineGrid));
        index = lineGridsAround.size() - 1;
    }
    CheckedRef gridContainer = lineGridsAround[index].blockContainer;
    auto outsideRoot = ContainingBlockState::LineGrid::OutsideRoot { logicalOffset(lineGridsAround[index].borderBoxOffset) - borderBoxOffset, gridContainer->borderAndPaddingBefore() };
    return { ContainingBlockState::LineGrid { gridContainer, outsideRoot }, borderBoxOffset, false, WTF::move(lineGridsAround) };
}

// The rows of a line grid around a multi-column flow whose first row is above the flow start in the columns after the first one as far below
// their top as the first row below the top of the flow.
void BlockFormattingContext::setRowStartInColumnsOfLineGrid()
{
    auto& lineGrid = m_rootLineGrid.lineGrid;
    if (!lineGrid || !lineGrid->outsideRoot || lineGrid->outsideRoot->rowStartInColumns)
        return;
    CheckedPtr multiColumnFlow = dynamicDowncast<RenderMultiColumnFlow>(root());
    if (!multiColumnFlow || !multiColumnFlow->progressionIsInline())
        return;
    auto& outsideRoot = *lineGrid->outsideRoot;
    auto firstRowTop = outsideRoot.borderBoxOffset.height() + outsideRoot.borderAndPaddingBefore;
    auto rowHeight = LayoutUnit::fromFloatCeil(lineGrid->blockContainer->style().usedLineHeight());
    if (firstRowTop >= 0 || !roundToInt(rowHeight))
        return;
    outsideRoot.rowStartInColumns = rowHeight - roundToInt(-firstRowTop) % roundToInt(rowHeight);
}

bool BlockFormattingContext::isAroundFragmentedFlow(const RenderBox& gridContainer, const RenderBox& box)
{
    auto* fragmentedFlow = box.enclosingFragmentedFlow();
    return fragmentedFlow && gridContainer.enclosingFragmentedFlow() != fragmentedFlow;
}

// What the inline formatting context snaps the lines of a block container to (RenderBlockFlow's lineGrid): the line grid in the same writing
// mode, from the offset of the block container's border box to the one of the block container that establishes it.
std::optional<BlockLayoutState::LineGrid> BlockFormattingContext::lineGridForInlineContent(const ContainingBlockState& blockContainerState, bool continuesFromBreak)
{
    auto& lineGrid = blockContainerState.lineGrid;
    if (!lineGrid)
        return { };
    CheckedRef gridContainer = lineGrid->blockContainer;
    if (gridContainer->writingMode().computedWritingMode() != blockContainerState.blockContainer->writingMode().computedWritingMode())
        return { };
    // The rows start at the content box of the block container that establishes the line grid. Its fragments after the first have no
    // block-start border and padding, from where the rows start at the top of the fragmentainer, except for lines that continue from the
    // fragmentainer before, which start below the block-start border and padding there, like the render tree snaps the first line after a
    // break and moves the lines after it with it.
    auto [gridOffset, topRowOffset] = lineGridBorderBoxOffsetAndBorderAndPaddingBefore(*lineGrid);
    CheckedRef gridStyle = gridContainer->style();
    auto rowHeight = LayoutUnit::fromFloatCeil(gridStyle->usedLineHeight());
    // So do those of one around the root that starts above the fragmentainer, like the render tree snaps lines from the top of the page when it
    // is below the first row (RenderBlockFlow's pageLogicalTopForOffset in lineGrid), except one around the multi-column flow the root is in,
    // whose rows start at the first one below the top of the first column, and in the columns after it, as far below their top, plus the
    // border and padding before of the block container that establishes it, for compatibility: the first line after a break snaps by its
    // baseline also with -webkit-line-snap: contain, unlike in the inline formatting context.
    if (lineGrid->outsideRoot && m_fragmentainer) {
        auto fragmentainerTop = -m_fragmentainer->rootBlockOffset;
        if (!isAroundFragmentedFlow(gridContainer, root())) {
            if (gridOffset.height() < fragmentainerTop)
                gridOffset.setHeight(fragmentainerTop);
        } else if (m_incomingBreakToken && roundToInt(rowHeight))
            gridOffset.setHeight(fragmentainerTop + lineGrid->outsideRoot->rowStartInColumns.value_or(0_lu));
        else if (auto firstRowTop = gridOffset.height() + topRowOffset; firstRowTop < fragmentainerTop && roundToInt(rowHeight)) {
            gridOffset.setHeight(fragmentainerTop + rowHeight - roundToInt(fragmentainerTop - firstRowTop) % roundToInt(rowHeight));
            topRowOffset = 0_lu;
        }
    }
    if (continuesFromBreak && !lineGrid->outsideRoot) {
        auto& containingBlockStates = m_blockLayoutState.containingBlockStates();
        auto gridContainerState = containingBlockStates.findIf([&](auto& state) {
            return state.blockContainer.ptr() == lineGrid->blockContainer.ptr();
        });
        if (gridContainerState != notFound && containingBlockStates[gridContainerState].consumedBlockSize)
            topRowOffset = containingBlockStates[gridContainerState].consumedBlockSize->borderAndPaddingBefore;
    }
    Ref primaryFont = gridStyle->fontCascade().primaryFont();
    auto columnWidth = primaryFont->maxCharWidth();
    return BlockLayoutState::LineGrid { borderBoxLogicalLeftAndTopInRoot(blockContainerState), gridOffset, columnWidth, rowHeight, topRowOffset, WTF::move(primaryFont), { }, { } };
}

BoxGeometry BlockFormattingContext::computeBorderAndPadding(const RenderBox& box, LayoutUnit containingBlockInlineSize) const
{
    CheckedRef style = box.style();
    // Start and end follow the box's own direction. A box whose writing mode differs from its parent's establishes
    // a new block formatting context, so the block flow direction is the root's.
    auto writingMode = box.writingMode();

    auto geometry = BoxGeometry { };
    auto usedStyle = UsedStyle { box };
    geometry.setBorder({
        { usedStyle.borderWidthStart(), usedStyle.borderWidthEnd() },
        { usedStyle.borderWidthBefore(), usedStyle.borderWidthAfter() }
    });
    // Percentages refer to the inline size of the containing block, on every side (CSS 2.2 §8.4).
    auto padding = [&](auto& paddingEdge) {
        return Style::evaluateMinimum<LayoutUnit>(paddingEdge, containingBlockInlineSize, style->usedZoomForLength());
    };
    geometry.setPadding({
        { padding(style->paddingStart(writingMode)), padding(style->paddingEnd(writingMode)) },
        { padding(style->paddingBefore(writingMode)), padding(style->paddingAfter(writingMode)) }
    });
    // The scrollbars of a scroll container take space from its padding box, between it and the border, which its content box gives up
    // (RenderBox::verticalScrollbarWidth, horizontalScrollbarHeight), twice in the inline axis with scrollbar-gutter: stable both-edges
    // (RenderBox::contentBoxWidth).
    if (box.hasNonVisibleOverflow()) {
        auto spaceForScrollbars = LayoutSize { box.verticalScrollbarWidth(), box.horizontalScrollbarHeight() };
        if (!writingMode.isHorizontal())
            spaceForScrollbars = spaceForScrollbars.transposedSize();
        if (style->scrollbarGutter().isStableBothEdges())
            spaceForScrollbars.setWidth(spaceForScrollbars.width() * 2);
        geometry.setSpaceForScrollbar(spaceForScrollbars);
    }
    return geometry;
}

// Where the content box of a scroll container starts in its padding box: past a vertical scrollbar on its inline-start side, or past the
// gutter on that side with scrollbar-gutter: stable both-edges (RenderBlockFlow::determineLogicalLeftPositionForChild).
LayoutUnit BlockFormattingContext::scrollbarInlineStartSpace(const RenderBox& box, const BoxGeometry& geometry) const
{
    auto inlineSpace = geometry.horizontalSpaceForScrollbar();
    if (!inlineSpace)
        return { };
    if (box.style().scrollbarGutter().isStableBothEdges())
        return inlineSpace / 2;
    // In the box's own direction, which border and padding follow.
    auto writingMode = box.writingMode();
    auto isOnLogicalLeft = writingMode.isHorizontal() && box.shouldPlaceVerticalScrollbarOnLeft();
    return isOnLogicalLeft == writingMode.isLogicalLeftInlineStart() ? inlineSpace : 0_lu;
}

void BlockFormattingContext::computeInlineSizeAndMargins(const RenderBox& box, const ContainingBlockState& containingBlockState, BoxGeometry& geometry, std::optional<LayoutUnit> availableInlineSize) const
{
    CheckedRef style = box.style();
    auto writingMode = root().writingMode();
    auto containingBlockInlineSize = containingBlockState.inlineRange.size();
    // Percentages refer to the inline size of the containing block, and auto margins are zero in the block direction (CSS 2.2 §8.3, §10.6.3).
    auto blockDirectionMargin = [&](auto& marginEdge) {
        return marginEdge.isAuto() ? 0_lu : Style::evaluateMinimum<LayoutUnit>(marginEdge, containingBlockInlineSize, style->usedZoomForLength());
    };
    geometry.setVerticalMargin({ blockDirectionMargin(style->marginBefore(writingMode)), blockDirectionMargin(style->marginAfter(writingMode)) });
    // The inline size and margins come once its own formatting context has decided the inline size (layoutIndependentFormattingContextThroughRenderTree).
    CheckedPtr blockContainer = dynamicDowncast<RenderBlockFlow>(box);
    auto isLaidOutThroughRenderTree = !blockContainer || (BlockFormattingUtils::establishesIndependentFormattingContext(*blockContainer) && LayoutIntegration::BlockIntegrationUtils::laysOutThroughRenderTree(*blockContainer) && !laysOutFloatContent(box) && !laysOutInlineBlock(box) && !box.isOutsideListMarker());
    if (isLaidOutThroughRenderTree && decidesItsOwnInlineSize(box, writingMode) && !(availableInlineSize && hasInlineSizeFromSpaceBesideFloats(box, writingMode)))
        return;

    CheckedRef containingBlockStyle = containingBlockState.blockContainer->style();
    // A preferred aspect ratio gives an auto inline size from a definite block size, and the min-content and max-content sizes of the box,
    // floored by the min-content size of its content when its min inline size is auto (RenderBox::applyAutomaticContentBasedMinimumSize).
    auto horizontalBorderAndPadding = geometry.horizontalBorderAndPadding();
    auto aspectRatioBorderBoxInlineSize = BlockFormattingUtils::aspectRatioBorderBoxInlineSize(box, horizontalBorderAndPadding, geometry.verticalBorderAndPadding(), containingBlockState.contentBoxBlockSize, stretchFitBorderBoxBlockSizes(geometry, containingBlockState), writingMode);
    auto contentInlineSizes = [&] -> std::optional<IntrinsicWidthConstraints> {
        auto fitsContent = style->logicalWidth(writingMode).isAuto() && BlockFormattingUtils::autoInlineSizeFitsContent(box, containingBlockStyle);
        if (!BlockFormattingUtils::hasIntrinsicInlineSize(box, writingMode) && !fitsContent && !BlockFormattingUtils::hasAspectRatioAutomaticMinimumInlineSize(box, aspectRatioBorderBoxInlineSize, writingMode))
            return { };
        auto sizes = [&] {
            // Its own formatting context measures a box it lays out, with its scrollbars, and so does the code of a text control or a file input.
            if (isLaidOutThroughRenderTree || LayoutIntegration::BlockIntegrationUtils::hasIntrinsicInlineSizesOfItsOwn(box))
                return LayoutIntegration::BlockIntegrationUtils::independentFormattingContextIntrinsicInlineSizes(box, horizontalBorderAndPadding);
            // The scrollbars that come or go in its content change these (RenderBlock::layout).
            integrationUtils().trackScrollbarChangesForContentSizes();
            auto contentBoxBlockSize = contentBoxBlockSizeWhileMeasured(box, geometry, percentageBasis(box, containingBlockState), stretchFitBorderBoxBlockSizes(geometry, containingBlockState), writingMode, containingBlockIsTableCell(containingBlockState));
            auto availableBlockSize = BlockFormattingUtils::availableBlockSize(box, geometry, contentBoxBlockSize, containingBlockState.contentBoxBlockSize, containingBlockState.fillAvailableBlockSize, stretchFitBorderBoxBlockSizes(geometry, containingBlockState), writingMode, AvailableLogicalHeightType::ExcludeMarginBorderPadding);
            // One that establishes a block formatting context is measured in it, in its own writing mode, like RenderBlockFlow::computeIntrinsicLogicalWidths
            // measures it as a root.
            auto sizes = [&] {
                if (!BlockFormattingUtils::establishesIndependentFormattingContext(*blockContainer))
                    return computeIntrinsicInlineSizes(*blockContainer, contentBoxBlockSize, availableBlockSize);
                auto blockLayoutState = BlockLayoutState { { } };
                auto sizes = BlockFormattingContext { *blockContainer, integrationUtils(), blockLayoutState }.computeIntrinsicInlineSizes(*blockContainer, contentBoxBlockSize, availableBlockSize);
                return multiColumnContainerIntrinsicInlineSizes(*blockContainer, sizes, contentBoxBlockSize);
            }();
            // With its scrollbars (RenderBlockFlow::computeIntrinsicLogicalWidths).
            auto scrollbarInlineSize = LayoutUnit { box.intrinsicScrollbarLogicalWidthIncludingGutter() };
            return IntrinsicWidthConstraints { sizes.minimum + scrollbarInlineSize, sizes.maximum + scrollbarInlineSize };
        }();
        if (!aspectRatioBorderBoxInlineSize)
            return sizes;
        return BlockFormattingUtils::aspectRatioContentInlineSizes(box, std::max(0_lu, *aspectRatioBorderBoxInlineSize - horizontalBorderAndPadding), sizes, horizontalBorderAndPadding, writingMode);
    }();
    // They apply to an inline size that is not a length or a percentage.
    auto aspectRatioInlineSizeLimits = std::optional<std::pair<LayoutUnit, LayoutUnit>> { };
    if (!style->logicalWidth(writingMode).isSpecified())
        aspectRatioInlineSizeLimits = BlockFormattingUtils::aspectRatioInlineSizeLimits(box, geometry.horizontalBorderAndPadding(), geometry.verticalBorderAndPadding(), containingBlockState.contentBoxBlockSize, stretchFitBorderBoxBlockSizes(geometry, containingBlockState), writingMode);
    auto [borderBoxInlineSize, marginStart, marginEnd] = BlockFormattingUtils::inlineSizeAndMargins(box, geometry.horizontalBorderAndPadding(), containingBlockInlineSize, containingBlockStyle, contentInlineSizes, aspectRatioInlineSizeLimits, aspectRatioBorderBoxInlineSize, availableInlineSize);
    // The theme of a meter sizes it for that inline size, once its margins have it (RenderMeter::updateLogicalWidth).
    setContentBoxInlineSize(geometry, LayoutIntegration::BlockIntegrationUtils::themeAdjustedBorderBoxInlineSize(box, borderBoxInlineSize));
    // Unlike border and padding, start and end margins follow the direction of the containing block.
    geometry.setHorizontalMargin({ marginStart, marginEnd });
}

// The multi-column flow is out of the container's content, and adds its sizes like a child, which the container then turns into those of its
// columns, with their gaps (RenderBlock::computeBlockIntrinsicLogicalWidths, RenderBlockFlow::adjustIntrinsicLogicalWidthsForColumns, whose
// percentage column gap resolves against the inline size the container had last).
BlockLayoutResult BlockFormattingContext::layoutContentOfRoot(const RenderBlockFlow& root, const ConstraintsForBlockContent& constraints, BlockLayoutState& blockLayoutState, const RootLineGrid& rootLineGrid, NOESCAPE const Function<BlockLayoutResult()>& layoutContent)
{
    // A style-interleaved layout only needs the size of a query container whose descendants do not have their style yet: its content, which
    // keeps its layout bits, is not laid out, and its block size is the one of its last layout, unless size containment gives it (RenderBlock::layout).
    if (LayoutIntegration::BlockIntegrationUtils::skipsContentForInterleavedLayout(root)) {
        auto result = BlockLayoutResult { };
        result.intrinsicContentBlockSize = std::max(0_lu, root.logicalHeight() - root.borderAndPaddingLogicalHeight() - root.scrollbarLogicalHeight());
        return result;
    }
    if (!root.multiColumnFlow())
        return layoutContent();
    auto* multiColumnContainerLayout = integrationUtils().multiColumnContainerLayout();
    ASSERT(multiColumnContainerLayout);
    if (!multiColumnContainerLayout)
        return layoutContent();
    // Its text-box-trim trims its first and last formatted lines, which are in the flow, at the start of its first column and at the end of its
    // last one, like in the render tree (TextBoxTrimmer), not the first and last formatted lines of every column (css-inline-3 §6.2).
    auto flowTextBoxTrimState = blockLayoutState.textBoxTrimState();
    auto textBoxTrim = root.style().textBoxTrim();
    if (textBoxTrim == TextBoxTrim::TrimEnd || textBoxTrim == TextBoxTrim::TrimBoth) {
        CheckedRef multiColumnFlow = *root.multiColumnFlow();
        if (CheckedPtr lastFormattedLineRoot = blockLayoutState.lastFormattedLineRoot(multiColumnFlow))
            flowTextBoxTrimState.lastFormattedLineRoot = lastFormattedLineRoot;
        else if (multiColumnFlow->childrenInline())
            flowTextBoxTrimState.lastFormattedLineRoot = multiColumnFlow.ptr();
    }
    // The flow is a block formatting context of its own, which knows the last formatted lines of the boxes with trim-end in it, and whose lines
    // do not count against the line-clamp budget around the container, being in an independent formatting context (css-overflow-4 §5.2), unlike
    // in the render tree, which clamps them. -webkit-line-clamp counts them, like the lines of the other roots in it, and puts its ellipsis on
    // the clamped line among them, unlike the render tree, which leaves it out in the columns.
    auto flowBlockLayoutState = BlockLayoutState { { } };
    flowBlockLayoutState.setLastFormattedLineRoots(Vector { blockLayoutState.lastFormattedLineRoots() });
    flowBlockLayoutState.setTextBoxTrimState(WTF::move(flowTextBoxTrimState));
    if (auto lineClamp = blockLayoutState.lineClamp(); lineClamp && lineClamp->isLegacy)
        flowBlockLayoutState.setLineClamp(lineClamp);
    auto initialBlockLayoutState = blockLayoutState;
    return (*multiColumnContainerLayout)(root, constraints, flowBlockLayoutState, lineGridOfMultiColumnFlow(root, rootLineGrid, { constraints.horizontal().logicalLeft, constraints.logicalTop() }), [&] {
        blockLayoutState = initialBlockLayoutState;
        return layoutContent();
    });
}

// The multi-column flow starts at the content box of its container, whose content snaps to the line grid of the container's content, which the
// container establishes, or the one around it, which the container's grid name may find (RenderLayoutState::establishLineGrid).
RootLineGrid BlockFormattingContext::lineGridOfMultiColumnFlow(const RenderBlockFlow& container, const RootLineGrid& containerLineGrid, LayoutSize flowBorderBoxOffset)
{
    auto flowLineGrid = RootLineGrid { { }, containerLineGrid.borderBoxOffsetInLayoutState + flowBorderBoxOffset, false, containerLineGrid.lineGridsAroundRoot };
    if (auto& lineGrid = containerLineGrid.lineGrid) {
        auto outsideRoot = lineGrid->outsideRoot.value_or(ContainingBlockState::LineGrid::OutsideRoot { { }, container.borderAndPaddingBefore() });
        outsideRoot.borderBoxOffset -= flowBorderBoxOffset;
        flowLineGrid.lineGrid = ContainingBlockState::LineGrid { lineGrid->blockContainer, outsideRoot };
    }
    if (!container.style().lineGrid().isNone()) {
        auto offsetInLayoutState = containerLineGrid.borderBoxOffsetInLayoutState;
        flowLineGrid.lineGridsAroundRoot.append({ container, container.writingMode().isHorizontal() ? offsetInLayoutState : offsetInLayoutState.transposedSize() });
    }
    return flowLineGrid;
}

// The sizes of a multi-column container from those of its content in its columns, also one with columns but no multi-column flow, like an
// empty one or generated content, which has no content in them (RenderBlockFlow::adjustIntrinsicLogicalWidthsForColumns).
IntrinsicWidthConstraints BlockFormattingContext::multiColumnContainerIntrinsicInlineSizes(const RenderBlockFlow& container, IntrinsicWidthConstraints contentSizes, std::optional<LayoutUnit> contentBoxBlockSize) const
{
    CheckedPtr multiColumnFlow = container.multiColumnFlow();
    if (!multiColumnFlow && !container.style().specifiesColumns())
        return contentSizes;
    // With inline size containment, it measures as if it had no content, the flow included (css-contain-2 §3.3): as its contain-intrinsic-inline-size,
    // or as empty columns, with their gaps, without one (RenderBlockFlow::computeIntrinsicLogicalWidths).
    auto isContained = container.shouldApplySizeOrInlineSizeContainment();
    if (isContained && container.explicitIntrinsicInnerLogicalWidth())
        return contentSizes;
    auto flowSizes = IntrinsicWidthConstraints { };
    if (!isContained && multiColumnFlow) {
        auto blockLayoutState = BlockLayoutState { { } };
        flowSizes = BlockFormattingContext { *multiColumnFlow, integrationUtils(), blockLayoutState }.computeIntrinsicInlineSizes(*multiColumnFlow, contentBoxBlockSize);
    }
    auto minimum = std::max(contentSizes.minimum, flowSizes.minimum);
    auto maximum = std::max({ minimum, contentSizes.maximum, flowSizes.maximum });
    CheckedRef style = container.style();
    if (style->columnCount().isAuto() && style->columnWidth().isAuto())
        return { minimum, maximum };
    auto columnCount = style->columnCount().tryValue().value_or(1).value;
    auto& columnGap = style->columnGap();
    auto gaps = (columnCount - 1) * (columnGap.isNormal() ? LayoutUnit(style->fontDescription().usedSize()) : Style::evaluate<LayoutUnit>(columnGap, container.contentBoxLogicalWidth(), style->usedZoomForLength()));
    auto columnWidth = LayoutUnit { };
    if (auto columnWidthLength = style->columnWidth().tryLength()) {
        columnWidth = Style::evaluate<LayoutUnit>(*columnWidthLength, style->usedZoomForLength());
        minimum = std::min(minimum, columnWidth);
    } else
        minimum = minimum * columnCount + gaps;
    // An auto column count counts as one, which it is unless the block size is constrained or the content has forced breaks.
    maximum = std::max(maximum, columnWidth) * columnCount + gaps;
    return { minimum, maximum };
}

IntrinsicWidthConstraints BlockFormattingContext::computeIntrinsicInlineSizes(const RenderBlockFlow& blockContainer, std::optional<LayoutUnit> contentBoxBlockSize, std::optional<LayoutUnit> availableBlockSize) const
{
    // While its inline size is measured, percentages against it in its content are cyclic (css-sizing-3 §5.2.1), which a grid container in it
    // asks the layout context about (containingBlockInlineSizeDependsOnContent), like RenderBox::computeIntrinsicLogicalWidthContributionsIfNeeded.
    CheckedRef layoutContext = blockContainer.view().frameView().layoutContext();
    std::optional<IntrinsicLogicalWidthComputationScope> intrinsicWidthComputationScope;
    if (!layoutContext->isComputingIntrinsicLogicalWidthFor(blockContainer))
        intrinsicWidthComputationScope.emplace(layoutContext, blockContainer);
    auto sizes = computeContentIntrinsicInlineSizes(blockContainer, contentBoxBlockSize, availableBlockSize);
    // A fieldset's legend, which sits in its border and not in its content, floors them (RenderBlock::computeBlockIntrinsicLogicalWidths), but
    // not with inline size containment, which measures the fieldset as if it had no content (css-contain-2 §3.3).
    if (blockContainer.isFieldset() && !blockContainer.shouldApplySizeOrInlineSizeContainment()) {
        auto [legendMinimum, legendMaximum] = [&] -> std::pair<LayoutUnit, LayoutUnit> {
            // One orthogonal to the fieldset contributes its block size, which the block formatting context measures, with its fixed margins,
            // outside the scrollbars the caller adds (RenderBlock::computeIntrinsicLogicalWidthsForFieldsetLegend).
            CheckedPtr legend = blockContainer.findFieldsetLegend();
            auto blockSize = legend && legend->writingMode().isOrthogonal(blockContainer.writingMode()) ? orthogonalBlockContainerBlockSizeWhileMeasured(*legend, blockContainer, contentBoxBlockSize, availableBlockSize) : std::nullopt;
            if (!blockSize)
                return blockContainer.computeIntrinsicLogicalWidthsForFieldsetLegend();
            auto usedStyle = legend->usedStyle();
            auto writingMode = blockContainer.writingMode();
            auto contribution = *blockSize + usedStyle.marginStart(writingMode, 0_lu).valueOrZero() + usedStyle.marginEnd(writingMode, 0_lu).valueOrZero() - LayoutUnit { blockContainer.intrinsicScrollbarLogicalWidthIncludingGutter() };
            return { contribution, contribution };
        }();
        sizes = { std::max(sizes.minimum, legendMinimum), std::max(sizes.maximum, legendMaximum) };
    }
    // A text control that sizes itself like its content measures its placeholder too, which it lays out apart from its normal flow
    // (layoutTextControlContent), like a block-level box of its content (RenderBlock::computeBlockIntrinsicLogicalWidths), within its scrollbars.
    if (blockContainer.isRenderTextControl() && !blockContainer.shouldApplySizeOrInlineSizeContainment()) {
        if (CheckedPtr placeholder = LayoutIntegration::BlockIntegrationUtils::textControlPlaceholder(blockContainer))
            sizes = { std::max(sizes.minimum, placeholder->minContentLogicalWidthContribution()), std::max(sizes.maximum, placeholder->maxContentLogicalWidthContribution()) };
    }
    if (BlockFormattingUtils::isScrollingHorizontalMarquee(blockContainer))
        sizes.minimum = { };
    return sizes;
}

// A box with inline size containment measures as if it had no content, by contain-intrinsic-inline-size (css-contain-2 §3.3,
// RenderBlockFlow::computeIntrinsicLogicalWidths).
static std::optional<IntrinsicWidthConstraints> containedIntrinsicInlineSizes(const RenderBox& box)
{
    if (!box.shouldApplySizeOrInlineSizeContainment())
        return { };
    auto inlineSize = box.explicitIntrinsicInnerLogicalWidth().value_or(0_lu);
    return IntrinsicWidthConstraints { inlineSize, inlineSize };
}

// Goes through the block items of the block container's content the way layout does, collecting the outer min-content and max-content
// contributions of the boxes in it (§5.2).
IntrinsicWidthConstraints BlockFormattingContext::computeContentIntrinsicInlineSizes(const RenderBlockFlow& blockContainer, std::optional<LayoutUnit> contentBoxBlockSize, std::optional<LayoutUnit> availableBlockSize) const
{
    if (auto sizes = containedIntrinsicInlineSizes(blockContainer))
        return *sizes;
    if (blockContainer.childrenInline()) {
        if (!blockContainer.firstChild())
            return { };
        return LayoutIntegration::BlockIntegrationUtils::inlineContentIntrinsicInlineSizes(blockContainer, contentBoxBlockSize, [&](auto& box) {
            return orthogonalBlockContainerBlockSizeWhileMeasured(box, blockContainer, contentBoxBlockSize, availableBlockSize);
        });
    }

    auto writingMode = root().writingMode();
    // The outer size: the inline size, clamped by the min and max inline sizes, plus border, padding and margins, where auto margins and
    // percentages, which are cyclic here, count as zero and percentage inline sizes as auto (§5.2.1). The render tree path resolves percentage
    // padding against the inline size its containing block got from the last layout instead, so the box grows every time it measures it again.
    auto inlineMargins = [&](const RenderBox& box) {
        CheckedRef style = box.style();
        auto margin = [&](auto& margin) {
            return margin.isAuto() ? 0_lu : Style::evaluateMinimum<LayoutUnit>(margin, 0_lu, style->usedZoomForLength());
        };
        return std::pair { margin(style->marginStart(writingMode)), margin(style->marginEnd(writingMode)) };
    };
    auto outerInlineSizes = [&](const RenderBox& box, IntrinsicWidthConstraints contentSizes, std::optional<LayoutUnit> containingBlockContentBoxBlockSize) -> IntrinsicWidthConstraints {
        CheckedRef style = box.style();
        // The scrollbars of a scroll container take part in the sizes of its content (RenderBlockFlow::computeIntrinsicLogicalWidths).
        auto scrollbarInlineSize = LayoutUnit { box.intrinsicScrollbarLogicalWidthIncludingGutter() };
        contentSizes = { contentSizes.minimum + scrollbarInlineSize, contentSizes.maximum + scrollbarInlineSize };
        auto zoom = style->usedZoomForLength();
        auto borderAndPadding = computeBorderAndPadding(box, 0_lu).horizontalBorderAndPadding();
        auto verticalBorderAndPadding = computeBorderAndPadding(box, 0_lu).verticalBorderAndPadding();
        // A preferred aspect ratio gives the min-content and max-content sizes of the box from a definite block size, floored by the min-content
        // size of its content when its min inline size is auto (RenderBox::applyAutomaticContentBasedMinimumSize).
        auto aspectRatioBorderBoxInlineSize = BlockFormattingUtils::aspectRatioBorderBoxInlineSize(box, borderAndPadding, verticalBorderAndPadding, containingBlockContentBoxBlockSize, { }, writingMode);
        auto boxSizes = [&] {
            if (!aspectRatioBorderBoxInlineSize)
                return contentSizes;
            return BlockFormattingUtils::aspectRatioContentInlineSizes(box, std::max(0_lu, *aspectRatioBorderBoxInlineSize - borderAndPadding), contentSizes, borderAndPadding, writingMode);
        }();
        // A calc-size() resolves its calculation with the sizes of its basis, where percentages are cyclic (RenderBlock::logicalWidthContributionsForSize).
        auto calcSizeContentBoxSizes = [&](auto& size, IntrinsicWidthConstraints basisSizes) {
            auto calcSize = size.calcSize();
            auto resolve = [&](LayoutUnit contentBoxSize) {
                return BlockFormattingUtils::calcSizeBorderBoxSize(calcSize, style.get(), contentBoxSize + borderAndPadding, borderAndPadding, 0_lu) - borderAndPadding;
            };
            return IntrinsicWidthConstraints { resolve(basisSizes.minimum), resolve(basisSizes.maximum) };
        };
        // A fixed size, or a calc-size() without a percentage in its basis, which would make it behave like that percentage (css-values-5 §11).
        auto isFixed = [](auto& size) {
            return size.isFixed() || (size.isCalcSize() && size.isSpecified() && !size.calcSize().basisHasPercentage());
        };
        // A size under a min-content and under a max-content constraint: a fixed size, or the box's own for the sizing keywords and for auto,
        // which stretch behaves as here (css-sizing-3 §4.2), when they are the basis of a calc-size().
        // A stretch() sizes the margin box, whatever the box-sizing, its margins resolved against zero here (css-sizing-4 §3.1).
        auto stretchFunctionContentBoxSize = [&](LayoutUnit value) {
            auto [marginStart, marginEnd] = inlineMargins(box);
            return std::max(0_lu, value - marginStart - marginEnd - borderAndPadding);
        };
        auto contentBoxSizes = [&](auto& size, IntrinsicWidthConstraints ownSizes, std::optional<IntrinsicWidthConstraints> autoSizes) -> std::optional<IntrinsicWidthConstraints> {
            // A fit-content() clamps the stretch() of a fixed argument between the box's own sizes. A percentage argument is cyclic here, where
            // it is fit-content, and max-content as a maximum and min-content as a minimum (css-sizing-4 §5.2.1).
            if (size.isFitContentFunction()) {
                if (auto fixedArgument = size.fitContentArgument().tryFixed()) {
                    auto value = std::clamp(stretchFunctionContentBoxSize(LayoutUnit { fixedArgument->resolveZoom(zoom) }), ownSizes.minimum, ownSizes.maximum);
                    return IntrinsicWidthConstraints { value, value };
                }
                if constexpr (std::same_as<std::remove_cvref_t<decltype(size)>, Style::MaximumSize>)
                    return IntrinsicWidthConstraints { ownSizes.maximum, ownSizes.maximum };
                if constexpr (std::same_as<std::remove_cvref_t<decltype(size)>, Style::MinimumSize>)
                    return IntrinsicWidthConstraints { ownSizes.minimum, ownSizes.minimum };
                return ownSizes;
            }
            if (isFixed(size)) {
                auto value = Style::evaluate<LayoutUnit>(size, 0_lu, zoom);
                if (size.isStretchFunction())
                    value = stretchFunctionContentBoxSize(value);
                else
                    value = std::max(0_lu, style->boxSizing() == BoxSizing::BorderBox ? value - borderAndPadding : value);
                return IntrinsicWidthConstraints { value, value };
            }
            auto keywordSizes = [&] -> std::optional<IntrinsicWidthConstraints> {
                if (size.isMinContent())
                    return IntrinsicWidthConstraints { ownSizes.minimum, ownSizes.minimum };
                if (size.isMaxContent())
                    return IntrinsicWidthConstraints { ownSizes.maximum, ownSizes.maximum };
                if (size.isFitContent())
                    return ownSizes;
                return { };
            }();
            if (!size.isCalcSize() || size.isSpecified())
                return keywordSizes;
            return (keywordSizes ? keywordSizes : autoSizes).transform([&](auto basisSizes) {
                return calcSizeContentBoxSizes(size, basisSizes);
            });
        };
        // An inline size that is not fixed is the one the aspect ratio gives (RenderBlock::computePreferredLogicalWidths), the basis of a calc-size().
        auto& inlineSize = style->logicalWidth(writingMode);
        auto [minimum, maximum] = boxSizes;
        if (isFixed(inlineSize) || !aspectRatioBorderBoxInlineSize) {
            if (auto sizes = contentBoxSizes(inlineSize, boxSizes, boxSizes))
                std::tie(minimum, maximum) = std::pair { sizes->minimum, sizes->maximum };
        } else if (inlineSize.isCalcSize() && !inlineSize.isSpecified()) {
            auto sizes = calcSizeContentBoxSizes(inlineSize, boxSizes);
            std::tie(minimum, maximum) = std::pair { sizes.minimum, sizes.maximum };
        }
        // A preferred aspect ratio that gives the auto block size transfers the definite min and max block sizes (RenderBox::applyTransferredMinMaxSizesFromAspectRatio).
        // The sizing keywords of the min and max inline sizes are the box's own sizes with them, which an indefinite maximum does not cap
        // (css-sizing-4 §5.3, RenderBox::constrainIntrinsicLogicalWidthsByMinMax).
        auto transferredBoxSizes = boxSizes;
        if (!isFixed(inlineSize) && style->logicalHeight(writingMode).isAuto()) {
            if (auto limits = BlockFormattingUtils::aspectRatioInlineSizeLimits(box, borderAndPadding, verticalBorderAndPadding, containingBlockContentBoxBlockSize, { }, writingMode)) {
                auto transferredMinimum = std::max(0_lu, limits->first - borderAndPadding);
                auto transferredMaximum = limits->second == LayoutUnit::max() ? LayoutUnit::max() : std::max(0_lu, limits->second - borderAndPadding);
                minimum = std::clamp(minimum, transferredMinimum, transferredMaximum);
                maximum = std::clamp(maximum, transferredMinimum, transferredMaximum);
                transferredBoxSizes = { std::clamp(boxSizes.minimum, transferredMinimum, transferredMaximum), std::clamp(boxSizes.maximum, transferredMinimum, transferredMaximum) };
            }
        }
        if (auto sizes = contentBoxSizes(style->logicalMaxWidth(writingMode), transferredBoxSizes, { })) {
            minimum = std::min(minimum, sizes->minimum);
            maximum = std::min(maximum, sizes->maximum);
        }
        // The automatic minimum is zero, unless a preferred aspect ratio gives the inline size, where it is in the box's sizes already.
        auto automaticMinimumSizes = std::optional<IntrinsicWidthConstraints> { };
        if (!BlockFormattingUtils::hasAspectRatioAutomaticMinimumInlineSize(box, aspectRatioBorderBoxInlineSize, writingMode))
            automaticMinimumSizes = IntrinsicWidthConstraints { };
        if (auto sizes = contentBoxSizes(style->logicalMinWidth(writingMode), transferredBoxSizes, automaticMinimumSizes)) {
            minimum = std::max(minimum, sizes->minimum);
            maximum = std::max(maximum, sizes->maximum);
        }
        auto [marginStart, marginEnd] = inlineMargins(box);
        auto outerSpace = borderAndPadding + marginStart + marginEnd;
        return { minimum + outerSpace, maximum + outerSpace };
    };

    // Each block container collects the contributions of its children between its start and end. In the max-content inline size, the floats
    // among them go side by side, and so does a box after them that avoids floats (CSS 2.2 §9.5), with its content when it is inline, while
    // another box goes below them (RenderBlock::computeBlockIntrinsicLogicalWidths), an output or a legend outside a fieldset too.
    // The percentage block sizes in the content of a block container resolve against its content box block size, which comes down from the
    // block container being measured, and the orthogonal boxes in it take their available inline space from its available block size, which
    // does too when the block container being measured has one.
    struct BlockContainerSizes {
        CheckedRef<const RenderBox> blockContainer;
        std::optional<LayoutUnit> contentBoxBlockSize;
        std::optional<LayoutUnit> availableBlockSize;
        IntrinsicWidthConstraints sizes { };
        LayoutUnit leftFloatsMaximum { };
        LayoutUnit rightFloatsMaximum { };
    };

    auto addContribution = [&](BlockContainerSizes& container, const RenderBox& box, IntrinsicWidthConstraints contribution) {
        auto avoidsFloats = BlockFormattingUtils::establishesIndependentFormattingContext(box) || (box.isAnonymousBlock() && box.childrenInline());
        auto& sizes = container.sizes;
        if (box.isFloating() || avoidsFloats) {
            auto floatsMaximum = container.leftFloatsMaximum + container.rightFloatsMaximum;
            auto clear = box.usedStyle().clear();
            if (clear == UsedClear::Left || clear == UsedClear::Both) {
                sizes.maximum = std::max(sizes.maximum, floatsMaximum);
                container.leftFloatsMaximum = { };
            }
            if (clear == UsedClear::Right || clear == UsedClear::Both) {
                sizes.maximum = std::max(sizes.maximum, floatsMaximum);
                container.rightFloatsMaximum = { };
            }
        }
        sizes.minimum = std::max(sizes.minimum, contribution.minimum);
        if (box.isFloating()) {
            (box.usedStyle().floating() == UsedFloat::Left ? container.leftFloatsMaximum : container.rightFloatsMaximum) += contribution.maximum;
            return;
        }
        auto maximum = contribution.maximum;
        if (avoidsFloats) {
            // A float may sit in a positive margin, and a negative one overlaps it. The margins go on the sides the direction of the containing
            // block of the block container being measured gives them, as on the render tree path.
            auto [marginStart, marginEnd] = inlineMargins(box);
            CheckedPtr containingBlock = container.blockContainer->containingBlock();
            auto isLeftToRight = !containingBlock || containingBlock->writingMode().isLogicalLeftInlineStart();
            auto [marginLeft, marginRight] = isLeftToRight ? std::pair { marginStart, marginEnd } : std::pair { marginEnd, marginStart };
            auto besideFloats = [](LayoutUnit floatsMaximum, LayoutUnit margin) {
                return margin > 0 ? std::max(floatsMaximum, margin) : floatsMaximum + margin;
            };
            maximum = contribution.maximum - marginStart - marginEnd + besideFloats(container.leftFloatsMaximum, marginLeft) + besideFloats(container.rightFloatsMaximum, marginRight);
            maximum = std::max(maximum, container.leftFloatsMaximum + container.rightFloatsMaximum);
        } else
            sizes.maximum = std::max(sizes.maximum, container.leftFloatsMaximum + container.rightFloatsMaximum);
        container.leftFloatsMaximum = { };
        container.rightFloatsMaximum = { };
        sizes.maximum = std::max(sizes.maximum, maximum);
    };
    auto contentSizes = [](BlockContainerSizes&& container) {
        auto sizes = container.sizes;
        sizes.maximum = std::max(sizes.maximum, container.leftFloatsMaximum + container.rightFloatsMaximum);
        return sizes;
    };
    auto withMargins = [&](const RenderBox& box, IntrinsicWidthConstraints contributions) -> IntrinsicWidthConstraints {
        auto [marginStart, marginEnd] = inlineMargins(box);
        return { contributions.minimum + marginStart + marginEnd, contributions.maximum + marginStart + marginEnd };
    };

    auto blockContainerSizes = Vector<BlockContainerSizes> { { blockContainer, contentBoxBlockSize, availableBlockSize } };
    auto contentBoxBlockSizeOf = [&](const RenderBox& box) {
        return contentBoxBlockSizeWhileMeasured(box, computeBorderAndPadding(box, 0_lu), blockContainerSizes.last().contentBoxBlockSize, { }, writingMode);
    };
    // Its block margins, which percentages are cyclic for here, take from the available block size of its containing block, like in layout
    // (containingBlockStateFor).
    auto availableBlockSizeOf = [&](const RenderBox& box, std::optional<LayoutUnit> boxContentBoxBlockSize) -> std::optional<LayoutUnit> {
        auto& containingBlock = blockContainerSizes.last();
        if (!containingBlock.availableBlockSize)
            return { };
        CheckedRef style = box.style();
        auto margin = [&](auto& margin) {
            return margin.isAuto() ? 0_lu : Style::evaluateMinimum<LayoutUnit>(margin, 0_lu, style->usedZoomForLength());
        };
        auto geometry = computeBorderAndPadding(box, 0_lu);
        geometry.setVerticalMargin({ margin(style->marginBefore(writingMode)), margin(style->marginAfter(writingMode)) });
        return BlockFormattingUtils::availableBlockSize(box, geometry, boxContentBoxBlockSize, containingBlock.contentBoxBlockSize, *containingBlock.availableBlockSize, { }, writingMode, AvailableLogicalHeightType::ExcludeMarginBorderPadding);
    };
    auto orthogonalBlockContainerBlockSize = [&](const RenderBox& box) {
        auto& containingBlock = blockContainerSizes.last();
        return orthogonalBlockContainerBlockSizeWhileMeasured(box, containingBlock.blockContainer, containingBlock.contentBoxBlockSize, containingBlock.availableBlockSize);
    };
    for (auto& blockItem : BlockItemsBuilder { blockContainer }.build()) {
        CheckedRef box = blockItem.renderer();
        switch (blockItem.type()) {
        case BlockItem::Type::BlockContainerStart: {
            auto boxContentBoxBlockSize = contentBoxBlockSizeOf(box);
            blockContainerSizes.append({ box, boxContentBoxBlockSize, availableBlockSizeOf(box, boxContentBoxBlockSize) });
            break;
        }
        case BlockItem::Type::InlineContent: {
            auto inlineContentSizes = LayoutIntegration::BlockIntegrationUtils::inlineContentIntrinsicInlineSizes(downcast<RenderBlockFlow>(box), blockContainerSizes.last().contentBoxBlockSize, [&](auto& atomicInlineLevelBox) {
                return orthogonalBlockContainerBlockSize(atomicInlineLevelBox);
            });
            auto& sizes = blockContainerSizes.last().sizes;
            sizes.minimum = std::max(sizes.minimum, inlineContentSizes.minimum);
            sizes.maximum = std::max(sizes.maximum, inlineContentSizes.maximum);
            break;
        }
        case BlockItem::Type::BlockContainerEnd: {
            auto sizes = contentSizes(blockContainerSizes.takeLast());
            if (auto containedSizes = containedIntrinsicInlineSizes(box))
                sizes = *containedSizes;
            addContribution(blockContainerSizes.last(), box, outerInlineSizes(box, sizes, blockContainerSizes.last().contentBoxBlockSize));
            break;
        }
        case BlockItem::Type::IndependentFormattingContextRoot:
            if (auto blockSize = orthogonalBlockContainerBlockSize(box)) {
                addContribution(blockContainerSizes.last(), box, withMargins(box, { *blockSize, *blockSize }));
                break;
            }
            if (LayoutIntegration::BlockIntegrationUtils::laysOutThroughRenderTree(box) || LayoutIntegration::BlockIntegrationUtils::hasIntrinsicInlineSizesOfItsOwn(box)) {
                // Its own formatting context measures a box it lays out, against the size of the containing block only where coverage keeps
                // it out (canComputeContentInlineSizes), and so does the code of a text control or a file input.
                addContribution(blockContainerSizes.last(), box, withMargins(box, LayoutIntegration::BlockIntegrationUtils::independentFormattingContextIntrinsicInlineSizeContributions(box, blockContainerSizes.last().contentBoxBlockSize)));
                break;
            }
            addContribution(blockContainerSizes.last(), box, outerInlineSizes(box, [&] {
                CheckedRef root = downcast<RenderBlockFlow>(box);
                auto contentBoxBlockSize = contentBoxBlockSizeOf(box);
                return multiColumnContainerIntrinsicInlineSizes(root, computeIntrinsicInlineSizes(root, contentBoxBlockSize, availableBlockSizeOf(box, contentBoxBlockSize)), contentBoxBlockSize);
            }(), blockContainerSizes.last().contentBoxBlockSize));
            break;
        case BlockItem::Type::Float:
            if (auto blockSize = orthogonalBlockContainerBlockSize(box)) {
                addContribution(blockContainerSizes.last(), box, withMargins(box, { *blockSize, *blockSize }));
                break;
            }
            // Its own formatting context lays it out, and measures it (handleFloat).
            addContribution(blockContainerSizes.last(), box, withMargins(box, LayoutIntegration::BlockIntegrationUtils::independentFormattingContextIntrinsicInlineSizeContributions(box, blockContainerSizes.last().contentBoxBlockSize)));
            break;
        case BlockItem::Type::OutOfFlowBox:
            // Out-of-flow boxes do not contribute to the intrinsic sizes of their parent (css-sizing-3 §5.2).
            break;
        case BlockItem::Type::ColumnSpannerPlaceholder:
            // The multi-column container measures the spanner, and the floats before the placeholder do not go beside the ones after it, which it
            // clears (RenderMultiColumnSpannerPlaceholder::createAnonymous).
            addContribution(blockContainerSizes.last(), box, { });
            break;
        }
    }
    ASSERT(blockContainerSizes.size() == 1);
    auto sizes = contentSizes(blockContainerSizes.takeLast());
    sizes.minimum = std::max(0_lu, sizes.minimum);
    sizes.maximum = std::max(sizes.minimum, sizes.maximum);
    return sizes;
}

void BlockFormattingContext::computeLogicalLeft(const RenderBox& box, const ContainingBlockState& containingBlockState, BoxGeometry& geometry) const
{
    // The box is placed from the inline start of its containing block, so an over-constrained box ignores its end margin (CSS 2.2 §10.3.3),
    // and justify-self moves it in the space its margin box leaves.
    CheckedRef containingBlockStyle = containingBlockState.blockContainer->style();
    auto justifySelfOffset = BlockFormattingUtils::justifySelfOffset(box, geometry.borderBoxWidth(), geometry.marginStart(), geometry.marginEnd(), containingBlockState.inlineRange.size(), containingBlockStyle);
    geometry.setLeft(containingBlockState.inlineRange.min() + geometry.marginStart() + justifySelfOffset);
}

// The containing block's definite content box block size less the margins, where a margin that collapses with the containing block's, which has no
// border or padding on that side and is not a block formatting context root, counts as zero (css-sizing-3 §4.2).
StretchFitBorderBoxBlockSizes BlockFormattingContext::stretchFitBorderBoxBlockSizes(const BoxGeometry& geometry, const ContainingBlockState& containingBlockState) const
{
    auto sizes = StretchFitBorderBoxBlockSizes { .fillAvailable = containingBlockState.fillAvailableBlockSize, .stretchFunctionMargins = geometry.marginBefore() + geometry.marginAfter() };
    auto containingBlockContentBoxBlockSize = stretchFitBasis(containingBlockState);
    if (!containingBlockContentBoxBlockSize)
        return sizes;
    auto marginBefore = geometry.marginBefore();
    auto marginAfter = geometry.marginAfter();
    // The margins of a block-level box in inline content stay (RenderBox's marginForStretchInParentBlockAxis).
    CheckedPtr containingBlock = dynamicDowncast<RenderBlockFlow>(containingBlockState.blockContainer);
    if (containingBlock && !containingBlock->createsNewFormattingContext() && !containingBlock->childrenInline()) {
        auto& containingBlockGeometry = containingBlockState.geometry;
        if (!containingBlockGeometry.borderAndPaddingBefore())
            marginBefore = { };
        if (!containingBlockGeometry.borderAndPaddingAfter())
            marginAfter = { };
    }
    sizes.stretch = std::max(0_lu, *containingBlockContentBoxBlockSize - marginBefore - marginAfter);
    return sizes;
}

// A box that continues from the fragmentainers before gets what its block size leaves after them (css-break-3 §4.1), with all of its block-start
// and block-end border and padding when it clones them (css-break-3 §5.4).
void BlockFormattingContext::computeBlockSizeAfterBreaks(const RenderBox& box, const ContainingBlockState& boxState, LayoutUnit intrinsicContentBlockSize, const ContainingBlockState& containingBlockState, BoxGeometry& geometry) const
{
    auto& consumedBlockSize = boxState.consumedBlockSize;
    if (!consumedBlockSize || boxState.isLaidOutThroughRenderTree)
        return;
    auto wholeGeometry = geometry;
    if (consumedBlockSize->clonesDecorations) {
        computeBlockSize(box, consumedBlockSize->contentBox + intrinsicContentBlockSize, containingBlockState, wholeGeometry);
        geometry.setContentBoxHeight(std::max(0_lu, clonedFragmentBlockSize(box, wholeGeometry, *consumedBlockSize) - geometry.verticalBorderAndPadding() - geometry.verticalSpaceForScrollbar()));
        return;
    }
    wholeGeometry.setVerticalPadding({ consumedBlockSize->borderAndPaddingBefore, geometry.paddingAfter() });
    // A fieldset's block-start border took the room of its rendered legend in the first fragment, from the content box of a block size of its
    // own (computeBlockSize), which the fragments after continue without.
    if (box.isFieldset()) {
        auto paddingBefore = computeBorderAndPadding(box, containingBlockState.inlineRange.size()).paddingBefore();
        wholeGeometry.setVerticalBorder({ std::max(0_lu, consumedBlockSize->borderAndPaddingBefore - paddingBefore), geometry.borderAfter() });
        wholeGeometry.setVerticalPadding({ std::min(paddingBefore, consumedBlockSize->borderAndPaddingBefore), geometry.paddingAfter() });
    }
    computeBlockSize(box, consumedBlockSize->contentBox + intrinsicContentBlockSize, containingBlockState, wholeGeometry);
    auto fragmentBlockSize = std::max(0_lu, wholeGeometry.borderBoxHeight() - consumedBlockSize->borderBox);
    sliceBlockEndAfterBreak(geometry, fragmentBlockSize);
    geometry.setContentBoxHeight(std::max(0_lu, fragmentBlockSize - geometry.verticalBorderAndPadding() - geometry.verticalSpaceForScrollbar()));
}

void BlockFormattingContext::computeBlockSize(const RenderBox& box, LayoutUnit intrinsicContentBlockSize, const ContainingBlockState& containingBlockState, BoxGeometry& geometry) const
{
    // A box with size containment is sized as if it had no content, by contain-intrinsic-block-size (css-contain-2 §3.2,
    // RenderBox::overrideLogicalHeightForSizeContainment).
    if (box.shouldApplySizeContainment())
        intrinsicContentBlockSize = box.explicitIntrinsicInnerLogicalHeight().value_or(0_lu);
    auto borderAndPaddingBlockSize = geometry.verticalBorderAndPadding();
    // An auto block size takes the scrollbar in the block axis too (RenderBlockFlow::layoutBlock).
    auto scrollbarBlockSize = geometry.verticalSpaceForScrollbar();
    // The code of a text control or a list box gives it the block size it has as if it had its content, the scrollbar its style asks for
    // included (RenderTextControl::computeLogicalHeight, RenderListBox::computeLogicalHeight).
    if (auto formControlContentBlockSize = LayoutIntegration::BlockIntegrationUtils::formControlIntrinsicContentBlockSize(box)) {
        intrinsicContentBlockSize = *formControlContentBlockSize;
        scrollbarBlockSize = { };
    }
    // The border a fieldset's rendered legend adds to its block-start one (layoutRenderedLegend) takes room from the content box of a block size
    // of its own, which does not grow with it (HTML, the fieldset and legend elements), and adds to an auto one, but not to the one size
    // containment gives it as if it had no content, which it takes room from (RenderBox::overrideLogicalHeightForSizeContainment).
    auto fieldsetIntrinsicBorder = box.isFieldset() ? std::max(0_lu, geometry.borderBefore() - UsedStyle { box }.borderWidthBefore()) : 0_lu;
    auto contentFieldsetIntrinsicBorder = box.shouldApplySizeContainment() ? 0_lu : fieldsetIntrinsicBorder;
    auto blockSize = BlockFormattingUtils::borderBoxBlockSize(box, borderAndPaddingBlockSize - fieldsetIntrinsicBorder, intrinsicContentBlockSize + scrollbarBlockSize + contentFieldsetIntrinsicBorder, percentageBasis(box, containingBlockState), stretchFitBorderBoxBlockSizes(geometry, containingBlockState), root().writingMode(), containingBlockIsTableCell(containingBlockState));
    if (auto aspectRatioBlockSize = BlockFormattingUtils::aspectRatioBorderBoxBlockSize(box, geometry.borderBoxWidth(), geometry.horizontalBorderAndPadding(), borderAndPaddingBlockSize, containingBlockState.contentBoxBlockSize, stretchFitBorderBoxBlockSizes(geometry, containingBlockState), root().writingMode(), intrinsicContentBlockSize, fieldsetIntrinsicBorder))
        blockSize = *aspectRatioBlockSize;
    // The theme of a meter or a progress element sizes it for that block size (RenderMeter::computeLogicalHeight, RenderProgress::computeLogicalHeight).
    blockSize = LayoutIntegration::BlockIntegrationUtils::themeAdjustedBorderBoxBlockSize(box, geometry.borderBoxWidth(), blockSize);
    setContentBoxBlockSize(geometry, blockSize);
}

ConstraintsForInlineContent BlockFormattingContext::constraintsForInlineContent(const RenderBox& blockContainer, const ContainingBlockState& blockContainerState) const
{
    // Like the line boxes the inline formatting context produces, these are relative to the border box of the block container, in its own direction.
    auto& geometry = blockContainerState.geometry;
    auto horizontalConstraints = HorizontalConstraints { blockContainerState.inlineRange.min(), blockContainerState.inlineRange.size() };
    auto visualLeft = blockContainer.writingMode().isLogicalLeftInlineStart() ? geometry.borderAndPaddingStart() : geometry.borderAndPaddingEnd();
    // The vertical scrollbar of a scroll container sits between its left border and padding (LayoutIntegration::BoxGeometryUpdater::formattingContextConstraints),
    // which is in the block axis in vertical writing modes, and so does one of the gutters with scrollbar-gutter: stable both-edges.
    if (blockContainer.style().scrollbarGutter().isStableBothEdges())
        visualLeft += geometry.horizontalSpaceForScrollbar() / 2;
    else if (blockContainer.shouldPlaceVerticalScrollbarOnLeft() && blockContainer.writingMode().isHorizontal())
        visualLeft += geometry.horizontalSpaceForScrollbar();
    // The physical size of the border box, of which the inline formatting context only needs the inline size (InlineDisplayLineBuilder's
    // mapLineRectLogicalToVisual).
    auto borderBoxSize = blockContainer.writingMode().isHorizontal() ? LayoutSize { geometry.borderBoxWidth(), 0_lu } : LayoutSize { 0_lu, geometry.borderBoxWidth() };
    return { { horizontalConstraints, blockContainerState.borderAndPaddingBefore }, visualLeft, borderBoxSize };
}

ContainingBlockState BlockFormattingContext::containingBlockStateAtBlockStart(const RenderBox& box) const
{
    auto& containingBlockState = m_blockLayoutState.containingBlockStates().last();
    auto geometry = computeBorderAndPadding(box, containingBlockState.inlineRange.size());
    computeInlineSizeAndMargins(box, containingBlockState, geometry);
    // The margins adjoining an unforced break are truncated (css-break-3 §5.2).
    if (m_marginsAdjoinUnforcedBreak)
        geometry.setVerticalMargin({ { }, geometry.marginAfter() });
    computeLogicalLeft(box, containingBlockState, geometry);
    return containingBlockStateFor(box, geometry, containingBlockState);
}

// Quirks mode: body is at least as tall as the viewport leaves it inside html (RenderBox::computeLogicalHeight).
// The available inline space of an orthogonal box, the block size of its containing block (css-writing-modes-4 §7.3.1). The initial
// containing block's size stands in for an indefinite one, and caps it when it is not auto, or in quirks mode, where an auto one is the
// available block size of the containing block like for percentages (RenderBox::perpendicularContainingBlockLogicalHeight).
LayoutUnit BlockFormattingContext::orthogonalFlowAvailableInlineSpace(const ContainingBlockState& containingBlockState) const
{
    CheckedRef containingBlock = containingBlockState.blockContainer;
    CheckedRef style = containingBlock->style();
    auto writingMode = root().writingMode();
    auto& blockSize = style->logicalHeight(writingMode);
    if (blockSize.isFixed())
        return containingBlockState.fillAvailableBlockSize;
    // The size the parent formatting context gives the root, like the render tree's overriding size.
    if (containingBlock.ptr() == &root() && root().overridingBorderBoxLogicalHeight())
        return containingBlockState.contentBoxBlockSize.value_or(containingBlockState.fillAvailableBlockSize);
    auto viewSize = root().view().frameView().layoutSize();
    auto initialContainingBlockSize = LayoutUnit { writingMode.isHorizontal() ? viewSize.height() : viewSize.width() };
    auto& maximumBlockSize = style->logicalMaxHeight(writingMode);
    // A multi-column flow gets its block size from its columns (RenderBox::perpendicularContainingBlockLogicalHeight).
    auto isIndefinite = blockSize.isAuto() && (maximumBlockSize.isNone() || maximumBlockSize.isMaxContent()) && !containingBlock->document().inQuirksMode() && !style->aspectRatio().hasRatio() && !is<RenderMultiColumnFlow>(containingBlock);
    if (isIndefinite)
        return initialContainingBlockSize;
    // A preferred aspect ratio gives an auto block size from the inline size, in quirks mode too.
    auto availableBlockSize = containingBlockState.fillAvailableBlockSize;
    if (style->aspectRatio().hasRatio()) {
        auto& geometry = containingBlockState.geometry;
        auto borderBoxBlockSize = (blockSize.isAuto() || blockSize.isIntrinsic()) ? BlockFormattingUtils::aspectRatioBorderBoxBlockSize(containingBlock, geometry.borderBoxWidth(), geometry.horizontalBorderAndPadding(), geometry.verticalBorderAndPadding(), { }, { }, writingMode) : std::nullopt;
        if (auto contentBoxBlockSize = borderBoxBlockSize ? std::optional { *borderBoxBlockSize - geometry.verticalBorderAndPadding() } : containingBlockState.contentBoxBlockSize)
            availableBlockSize = *contentBoxBlockSize;
    }
    return std::min(availableBlockSize, initialContainingBlockSize);
}

// Quirks mode: the root element and the body stretch to the viewport less their margins and the margins, borders and padding of their containing
// block, the view, which has none, or the root element (RenderBox::computeLogicalHeight). Those of the root element are in its geometry before
// its renderer has them.
LayoutUnit BlockFormattingContext::viewportStretchedBorderBoxBlockSize(LayoutUnit collapsedMarginBefore, LayoutUnit collapsedMarginAfter, const ContainingBlockState& containingBlockState) const
{
    auto& containingBlock = containingBlockState.geometry;
    auto spaceAround = collapsedMarginBefore + collapsedMarginAfter + containingBlock.marginBefore() + containingBlock.marginAfter() + containingBlock.verticalBorderAndPadding();
    CheckedRef view = root().view();
    return view->pageOrViewLogicalHeight() - spaceAround;
}

// A box with clear whose margins collapse through it goes to the bottom of the floats, the margins before it give the containing blocks
// waiting for their top theirs, and its margins collapse with the ones after it from there, though not with its containing block's block-end
// margin (CSS 2.2 §8.3.1, §9.5.2).
void BlockFormattingContext::placeCollapsedThroughBoxWithClearance(const RenderBox& box, ContainingBlockState&& blockContainerState, std::span<const ContainingBlockState* const> statesWaitingForTop, const BorderBoxLogicalTops& tops, BlockLayoutResult& result)
{
    auto& containingBlockState = m_blockLayoutState.containingBlockStates().last();
    auto floatsLogicalBottom = tops.borderBoxLogicalTops.first();
    if (!containingBlockState.borderBoxLogicalTop) {
        m_blockLayoutState.marginCollapse().endQuirkContainerBlockStartSide(containingBlockState);
        auto index = size_t { 1 };
        for (auto& state : m_blockLayoutState.containingBlockStates() | std::views::reverse) {
            if (state.borderBoxLogicalTop)
                break;
            state.borderBoxLogicalTop = tops.borderBoxLogicalTops[index];
            if (tops.hasClearance[index])
                BlockMarginCollapse::separateFromContainingBlockMarginBefore(state);
            state.clearance = { };
            ++index;
        }
    }
    placePendingFloats(statesWaitingForTop, tops);
    placePendingFloats(*containingBlockState.borderBoxLogicalTop);

    auto& geometry = blockContainerState.geometry;
    computeBlockSize(box, { }, containingBlockState, geometry);
    geometry.setTop(floatsLogicalBottom - *containingBlockState.borderBoxLogicalTop);
    auto margins = blockContainerState.margins.collapsedMarginsBefore();
    margins.add(geometry.marginAfter());
    // They start above it by its collapsed block-start margin, which the clearance includes.
    m_blockLayoutState.marginCollapse().resetAdjoiningMargins(floatsLogicalBottom - blockContainerState.margins.collapsedMarginsBefore().collapsedValue(), margins);
    containingBlockState.endsWithClearedBoxCollapsedThrough = true;
    auto collapsedMarginsAfter = AdjoiningMargins { };
    collapsedMarginsAfter.add(geometry.marginAfter());
    result.boxes.append({ box, WTF::move(geometry), { }, blockContainerState.margins.collapsedMarginsBefore(), collapsedMarginsAfter, blockContainerState.margins.collapsedMarginsBeforeAreQuirky(), box.style().marginAfter().hasQuirk(), false });
}

void BlockFormattingContext::placeInContainingBlock(const RenderBox& box, ContainingBlockState&& blockContainerState, BlockLayoutResult& result)
{
    auto& containingBlockState = m_blockLayoutState.containingBlockStates().last();
    // A box is placed once its containing block's top is known, and the result is relative to that top, not to the root's.
    ASSERT(containingBlockState.borderBoxLogicalTop || !blockContainerState.borderBoxLogicalTop);
    auto& geometry = blockContainerState.geometry;
    auto& collapsedMarginsBefore = blockContainerState.margins.collapsedMarginsBefore();

    if (!blockContainerState.borderBoxLogicalTop && blockContainerState.clearance) {
        // With the containing blocks waiting for their top, which may have clearance of their own.
        auto statesWaitingForTop = this->statesWaitingForTop();
        statesWaitingForTop.insert(0, &blockContainerState);
        auto tops = borderBoxLogicalTopsWaitingForTop(statesWaitingForTop, m_blockLayoutState.marginCollapse().collapsedLogicalBottomForCollapsedThroughBox());
        if (tops.hasClearance.first())
            return placeCollapsedThroughBoxWithClearance(box, WTF::move(blockContainerState), statesWaitingForTop, tops, result);
    }
    if (!blockContainerState.borderBoxLogicalTop) {
        // Its margin-trim at the block-end edge discards the margins of its content, which all collapse with its last child's block-end margin.
        if (auto& margins = blockContainerState.adjoiningMarginsAtContentStart)
            m_blockLayoutState.marginCollapse().resetAdjoiningMargins(m_blockLayoutState.marginCollapse().logicalTop(), *margins);
        // The margins collapse through the box, which has no height and leaves them open. Its top border edge is its parent's when they
        // include the parent's block-start margin, and otherwise where it would be with a non-zero bottom border (CSS 2.2 §8.3.1).
        computeBlockSize(box, { }, containingBlockState, geometry);
        ASSERT(!geometry.borderBoxHeight());
        if (containingBlockState.borderBoxLogicalTop) {
            auto borderBoxLogicalTop = m_blockLayoutState.marginCollapse().collapsedLogicalBottomForCollapsedThroughBox();
            geometry.setTop(borderBoxLogicalTop - *containingBlockState.borderBoxLogicalTop);
            // The floats waiting for a top are in the box or in the boxes the margins collapsed through inside it.
            placePendingFloats(borderBoxLogicalTop);
        } else
            geometry.setTop({ });
        m_blockLayoutState.marginCollapse().addCollapsedThroughBlockEndMargin(blockContainerState, containingBlockState, geometry.marginAfter());
        auto collapsedMarginsAfter = AdjoiningMargins { };
        collapsedMarginsAfter.add(geometry.marginAfter());
        result.boxes.append({ box, WTF::move(geometry), { }, collapsedMarginsBefore, collapsedMarginsAfter, blockContainerState.margins.collapsedMarginsBeforeAreQuirky(), box.style().marginAfter().hasQuirk(), false });
        containingBlockState.blockEndChildren.collapsedThroughChildren.append(result.boxes.size() - 1);
        return;
    }

    containingBlockState.endsWithClearedBoxCollapsedThrough = false;
    // The content ends at the bottom border edge of the last in-flow child whose margins do not collapse with the box's block-end margin,
    // or below the collapsed margin after it when that margin does not collapse with the box's (CSS 2.2 §10.6.3).
    CheckedRef style = box.style();
    auto writingMode = root().writingMode();
    // A box that is not a block container establishes a formatting context of its own.
    CheckedPtr blockContainer = dynamicDowncast<RenderBlockFlow>(box);
    auto establishesBlockFormattingContext = [&] {
        return !blockContainer || blockContainer->createsNewFormattingContext();
    };
    // Its margin-trim discards the margins at the block-end edge of its content, its last child's block-end margin and the ones that collapse
    // with it (css-box-4 §3.3.1).
    auto trimsMarginsAtBlockEnd = !establishesBlockFormattingContext() && style->marginTrim().contains(Style::MarginTrimSide::BlockEnd);
    if (trimsMarginsAtBlockEnd) {
        m_blockLayoutState.marginCollapse().resetAdjoiningMargins(m_blockLayoutState.marginCollapse().logicalTop());
        placeChildrenAtTrimmedBlockEnd(WTF::move(blockContainerState.blockEndChildren), result);
    }
    auto marginAfterCollapsesWithChildren = !establishesBlockFormattingContext() && !geometry.borderAndPaddingAfter() && BlockFormattingUtils::blockSizeBehavesAsAuto(style->logicalHeight(writingMode), containingBlockState.contentBoxBlockSize)
        && !blockContainerState.endsWithClearedBoxCollapsedThrough;
    // A quirk container leaves out a quirky margin after its last child.
    auto contentBoxLogicalBottom = marginAfterCollapsesWithChildren || (BlockMarginCollapse::isQuirkContainer(box) && m_blockLayoutState.marginCollapse().endsWithQuirk()) ? m_blockLayoutState.marginCollapse().logicalTop() : m_blockLayoutState.marginCollapse().collapsedLogicalBottom();
    // Negative margins may pull that above the content box top.
    auto intrinsicContentBlockSize = std::max(0_lu, contentBoxLogicalBottom - blockContainerState.contentBoxLogicalTop());
    // A box laid out through the render tree has its block size from its own formatting context already.
    if (!blockContainerState.isLaidOutThroughRenderTree)
        computeBlockSize(box, intrinsicContentBlockSize, containingBlockState, geometry);
    computeBlockSizeAfterBreaks(box, blockContainerState, intrinsicContentBlockSize, containingBlockState, geometry);
    if (box.stretchesToViewport()) {
        auto collapsedMarginAfter = geometry.marginAfter();
        if (marginAfterCollapsesWithChildren) {
            auto margins = m_blockLayoutState.marginCollapse().adjoiningMargins();
            margins.add(geometry.marginAfter());
            collapsedMarginAfter = margins.collapsedValue();
        }
        auto stretchedBorderBoxBlockSize = viewportStretchedBorderBoxBlockSize(collapsedMarginsBefore.collapsedValue(), collapsedMarginAfter, containingBlockState);
        // A fragment after the first gets what the stretched block size leaves after the fragmentainers before.
        if (auto& consumedBlockSize = blockContainerState.consumedBlockSize)
            stretchedBorderBoxBlockSize -= consumedBlockSize->borderBox;
        geometry.setContentBoxHeight(std::max(geometry.contentBoxHeight(), stretchedBorderBoxBlockSize - geometry.verticalBorderAndPadding()));
    }

    // WebKit compatibility (RenderBlockFlow::layoutBlock): the block-end margin still collapses with the last child's when min-height is
    // not zero, unless it made the box taller than its content.
    auto minimumBlockSizeSeparatesMargins = style->logicalHeight(writingMode).isAuto() && !style->logicalMinHeight(writingMode).isPossiblyZero() && geometry.contentBoxHeight() > intrinsicContentBlockSize;
    // What follows is placed below the bottom border edge, also when min/max-height moved that away from where the content ends.
    auto borderBoxLogicalTop = *blockContainerState.borderBoxLogicalTop;
    auto marginAfterIsQuirky = m_blockLayoutState.marginCollapse().addBlockEndMargin(blockContainerState, geometry.marginAfter(), style->marginAfter().hasQuirk(), marginAfterCollapsesWithChildren && !minimumBlockSizeSeparatesMargins, borderBoxLogicalTop + geometry.borderBoxHeight());

    geometry.setTop(borderBoxLogicalTop - *containingBlockState.borderBoxLogicalTop);
    result.boxes.append({ box, WTF::move(geometry), intrinsicContentBlockSize, collapsedMarginsBefore, m_blockLayoutState.marginCollapse().adjoiningMargins(), blockContainerState.margins.collapsedMarginsBeforeAreQuirky(), marginAfterIsQuirky, blockContainerState.isLaidOutThroughRenderTree });
    auto boxIndex = result.boxes.size() - 1;
    containingBlockState.blockEndChildren = { { }, boxIndex, containingBlockState.blockEndChildren.contentBoxLogicalTop };
    // Its block-end margin collapses with the margins at the block-end edge of its content, which margin-trim at the block-end edge of an ancestor
    // discards too.
    auto ancestorTrimsMarginsAtBlockEnd = std::ranges::any_of(m_blockLayoutState.containingBlockStates(), [](auto& state) {
        CheckedPtr blockContainer = dynamicDowncast<RenderBlockFlow>(state.blockContainer);
        return blockContainer && marginTrimOf(*blockContainer).contains(Style::MarginTrimSide::BlockEnd);
    });
    if (marginAfterCollapsesWithChildren && !trimsMarginsAtBlockEnd && ancestorTrimsMarginsAtBlockEnd)
        m_blockLayoutState.blockEndChildren().append({ boxIndex, WTF::move(blockContainerState.blockEndChildren) });
}

// margin-trim at the block-end edge of a block container discards the margins that placed the children whose margins collapse through them
// at the end of its content, also in its last child when its block-end margin collapses with them: they go to the bottom border edge of the
// child before them (CSS 2.2 §8.3.1, css-box-4 §3.3.1).
void BlockFormattingContext::placeChildrenAtTrimmedBlockEnd(BlockEndChildren&& children, BlockLayoutResult& result)
{
    auto logicalTop = children.contentBoxLogicalTop;
    if (children.lastChild) {
        auto& lastChildGeometry = result.boxes[*children.lastChild].geometry;
        logicalTop = BoxGeometry::borderBoxTop(lastChildGeometry) + lastChildGeometry.borderBoxHeight();
    }
    for (auto index : children.collapsedThroughChildren) {
        auto& box = result.boxes[index];
        moveFloatsInside(box.renderer, logicalTop - BoxGeometry::borderBoxTop(box.geometry));
        box.geometry.setTop(logicalTop);
    }
    if (!children.lastChild)
        return;
    auto& blockEndChildren = m_blockLayoutState.blockEndChildren();
    auto lastChildEntry = blockEndChildren.findIf([&](auto& entry) {
        return entry.first == *children.lastChild;
    });
    if (lastChildEntry == notFound)
        return;
    auto lastChildChildren = WTF::move(blockEndChildren[lastChildEntry].second);
    blockEndChildren.removeAt(lastChildEntry);
    placeChildrenAtTrimmedBlockEnd(WTF::move(lastChildChildren), result);
}

// The floats in a box that moves in the block axis go with it, where the content after it avoids them (placeChildrenAtTrimmedBlockEnd).
void BlockFormattingContext::moveFloatsInside(const RenderBox& box, LayoutUnit blockOffset)
{
    auto* placedFloats = m_blockLayoutState.placedFloats();
    if (!blockOffset || !placedFloats)
        return;
    auto floats = PlacedFloats { root().layoutBox() };
    for (auto& floatItem : placedFloats->list()) {
        CheckedPtr floatBox = floatItem.layoutBoxIfExists();
        if (floatBox && floatBox->rendererForIntegration()->isDescendantOf(&box))
            floats.add(movedFloat(floatItem, { 0_lu, blockOffset }, floatBox.get()));
        else
            floats.add(floatItem);
    }
    m_blockLayoutState.ensurePlacedFloats(root().layoutBox()) = WTF::move(floats);
}

// The block container separates the adjoining margins from the margins that follow (CSS 2.2 §8.3.1), so they collapse into one margin. It
// ends at the top border edge of the block container and of every block container still waiting for its top (which have no block-start
// border or padding, so their margins were part of it). The margins that follow start at the block container's content box top.
void BlockFormattingContext::resolveBorderBoxLogicalTops(ContainingBlockState& blockContainerState)
{
    ASSERT(!blockContainerState.borderBoxLogicalTop);
    m_blockLayoutState.marginCollapse().endQuirkContainerBlockStartSide(blockContainerState);
    auto borderBoxLogicalTop = m_blockLayoutState.marginCollapse().collapsedLogicalBottom();
    // The block containers waiting for their top, from the innermost one. It is still on the stack when its line boxes separate the margins.
    auto statesWaitingForTop = Vector<ContainingBlockState*> { };
    auto& containingBlockStates = m_blockLayoutState.containingBlockStates();
    if (containingBlockStates.isEmpty() || &containingBlockStates.last() != &blockContainerState)
        statesWaitingForTop.append(&blockContainerState);
    for (auto& containingBlockState : containingBlockStates | std::views::reverse) {
        if (containingBlockState.borderBoxLogicalTop)
            break;
        statesWaitingForTop.append(&containingBlockState);
    }
    auto constStatesWaitingForTop = statesWaitingForTop.map([](auto* state) -> const ContainingBlockState* {
        return state;
    });
    auto tops = borderBoxLogicalTopsWaitingForTop(constStatesWaitingForTop, borderBoxLogicalTop);
    for (size_t index = 0; index < statesWaitingForTop.size(); ++index) {
        auto& state = *statesWaitingForTop[index];
        state.borderBoxLogicalTop = tops.borderBoxLogicalTops[index];
        // Its margins no longer collapse with the ones before them.
        if (tops.hasClearance[index])
            BlockMarginCollapse::separateFromContainingBlockMarginBefore(state);
        state.clearance = { };
    }
    m_blockLayoutState.marginCollapse().resetAdjoiningMargins(blockContainerState.contentBoxLogicalTop());
    placePendingFloats(constStatesWaitingForTop, tops);
}

// The floats waiting for a top are in block containers whose margins collapsed through them into these, and go with the innermost one around
// them.
void BlockFormattingContext::placePendingFloats(std::span<const ContainingBlockState* const> statesWaitingForTop, const BorderBoxLogicalTops& tops)
{
    for (size_t index = 0; index < statesWaitingForTop.size(); ++index)
        placePendingFloats(tops.borderBoxLogicalTops[index], statesWaitingForTop[index]->blockContainer.ptr());
}

void BlockFormattingContext::placePendingFloats(LayoutUnit borderBoxLogicalTop, const RenderBox* blockContainer)
{
    auto& pendingFloats = m_blockLayoutState.pendingFloats();
    if (pendingFloats.isEmpty())
        return;
    auto& placedFloats = m_blockLayoutState.ensurePlacedFloats(root().layoutBox());
    auto floats = placedFloats.list();
    auto didMoveFloats = false;
    // Only the ones in the block container and inside it when there is one.
    auto pendingFloatsToPlace = Vector<BlockLayoutState::PendingFloats> { };
    pendingFloats.removeAllMatching([&](auto& pending) {
        if (blockContainer && pending.blockContainer.ptr() != blockContainer && !pending.blockContainer->isDescendantOf(blockContainer))
            return false;
        pendingFloatsToPlace.append(WTF::move(pending));
        return true;
    });
    auto movesPendingFloats = pendingFloatsToPlace.containsIf([&](auto& pending) {
        return pending.provisionalBorderBoxLogicalTop != borderBoxLogicalTop;
    });
    for (auto& pending : pendingFloatsToPlace) {
        auto offset = LayoutSize { 0_lu, borderBoxLogicalTop - pending.provisionalBorderBoxLogicalTop };
        if (offset.isZero()) {
            // The pending floats they went beside or below move.
            m_needsLayoutWithResolvedBorderBoxLogicalTops |= movesPendingFloats && pending.isPlacedAgainstOtherPendingFloats;
            continue;
        }
        auto resolvedBorderBoxLogicalTop = m_resolvedBorderBoxLogicalTops.findIf([&](auto& entry) {
            return entry.first.ptr() == pending.blockContainer.ptr();
        });
        if (resolvedBorderBoxLogicalTop == notFound) {
            m_resolvedBorderBoxLogicalTops.append({ pending.blockContainer, borderBoxLogicalTop });
            // The content of a float that breaks across the fragmentainers broke from the provisional top.
            auto hasBrokenFloatContent = pending.floatBoxes.containsIf([&](auto& floatBox) {
                auto* content = floatContent(floatBox);
                return (content && content->content.breaks) || hasContentFragmentedByRenderTree(downcast<RenderBox>(*floatBox->rendererForIntegration()), m_fragmentainer);
            });
            m_needsLayoutWithResolvedBorderBoxLogicalTops |= pending.isPlacedAgainstOtherFloats || pending.isPlacedAgainstOtherPendingFloats || hasBrokenFloatContent;
        }
        for (auto& floatItem : floats) {
            auto isPending = pending.floatBoxes.containsIf([&](auto& floatBox) {
                return floatBox.ptr() == floatItem.layoutBoxIfExists();
            });
            if (isPending)
                floatItem = movedFloat(floatItem, offset, floatItem.layoutBoxIfExists());
        }
        didMoveFloats = true;
    }
    if (didMoveFloats) {
        placedFloats.clear();
        for (auto& floatItem : floats)
            placedFloats.add(WTF::move(floatItem));
    }
    for (auto& pending : pendingFloatsToPlace)
        pushFloatsThatDoNotFit(pending.floatBoxes);
}

// A float that does not fit in the fragmentainer goes to the start of the next one, unless it is at the start of this one or taller than one,
// and so do the floats after it, which go no higher (CSS 2.2 §9.5.1 rule 5).
bool BlockFormattingContext::pushesFloat(const PlacedFloats::Item& floatItem) const
{
    if (!m_fragmentainer || !breaksInside(m_blockLayoutState.containingBlockStates().span().subspan(1)))
        return false;
    if (!m_pushedFloats.isEmpty())
        return true;
    // Not one with only the block-start border and padding of the boxes around it, or other floats, above it in the fragmentainer, like
    // monolithic content at its start.
    if (!m_fragmentainerHasContent && !m_fragmentainer->hasContentBefore)
        return false;
    // Forced breaks apply to floats in the normal flow of the root too (css-break-3 §3.1), but not where no content took block size in the
    // fragmentainer yet.
    auto marginBox = floatItem.absoluteRectWithMargin();
    if (m_fragmentainer->appliesForcedBreaks && LayoutUnit { marginBox.top() } > -m_fragmentainer->rootBlockOffset) {
        CheckedRef box = downcast<RenderBox>(*floatItem.layoutBoxIfExists()->rendererForIntegration());
        auto breakBefore = box->style().breakBefore();
        if (m_fragmentainer->breakType() == FragmentainerConstraints::Type::Page ? alwaysPageBreak(breakBefore) : breakBefore == BreakBetween::Column)
            return true;
    }
    // None of one that starts at the end of the fragmentainer fits there.
    if (marginBox.height() && LayoutUnit { marginBox.top() } >= fragmentainerEndForContent())
        return true;
    // One whose content breaks goes when none of it fits, at the break before the float (css-break-3 §4.1), like the render tree moves it with
    // the pagination strut of its first line, also in inline content, unlike the render tree's line layout, which keeps it where it is.
    if (auto* content = floatContent(*floatItem.layoutBoxIfExists()); content && content->content.breaks && !goesWholeToNextFragmentainer(content->box, marginBox.height()))
        return content->isBreakBeforeContent;
    // One whose content the render tree broke crosses the ends of the fragmentainers where it is, unless none of it fit, for which the render
    // tree gives a block container a pagination strut that takes the float to the next fragmentainer, but not in inline content, whose floats
    // the render tree's line layout keeps where they are.
    if (CheckedRef box = downcast<RenderBox>(*floatItem.layoutBoxIfExists()->rendererForIntegration()); breaksContentThroughRenderTree(box)) {
        CheckedPtr block = dynamicDowncast<RenderBlock>(box);
        return block && block->paginationStrut() && !box->containingBlock()->childrenInline();
    }
    return marginBox.bottom() > fragmentainerEndForContent() && marginBox.height() <= m_fragmentainer->wholeBlockSize();
}

// A float that avoids breaks inside goes to the next fragmentainer whole when it does not fit, like content that cannot be split, unless it is
// taller than a fragmentainer, where it breaks anyway (css-break-3 §4.4).
bool BlockFormattingContext::goesWholeToNextFragmentainer(const RenderBox& floatBox, LayoutUnit marginBoxBlockSize) const
{
    return isUnsplittableForPagination(floatBox, m_fragmentainer->breakType()) && marginBoxBlockSize <= m_fragmentainer->wholeBlockSize();
}

void BlockFormattingContext::addSpaceShortage(LayoutUnit spaceShortage)
{
    if (spaceShortage > 0)
        m_spaceShortage = std::min(m_spaceShortage.value_or(spaceShortage), spaceShortage);
}

// In the logical coordinates of the root, which mirror those of a containing block whose inline direction is the opposite.
FloatingContext::ContainingBlock BlockFormattingContext::containingBlockForFloats(const ContainingBlockState& containingBlockState)
{
    auto contentBoxStart = containingBlockState.hasInlineDirectionOppositeToRoot ? containingBlockState.geometry.borderBoxWidth() - containingBlockState.inlineRange.max() : containingBlockState.inlineRange.min();
    return { Point<FormattingContextRoot> { toLayoutPoint(borderBoxOffsetInRoot(containingBlockState)) }, { contentBoxStart, containingBlockState.inlineRange.size() } };
}

void BlockFormattingContext::pushFloatsThatDoNotFit(std::span<const CheckedRef<const Box>> floatBoxes)
{
    if (!m_fragmentainer || !m_blockLayoutState.placedFloats())
        return;
    auto& placedFloats = m_blockLayoutState.ensurePlacedFloats(root().layoutBox());
    for (auto& floatBox : floatBoxes) {
        auto index = placedFloats.list().findIf([&](auto& floatItem) {
            return floatItem.layoutBoxIfExists() == floatBox.ptr();
        });
        if (index == notFound)
            continue;
        auto* content = floatContent(floatBox);
        if ((!content || !content->content.breaks) && !breaksContentThroughRenderTree(downcast<RenderBox>(*floatBox->rendererForIntegration())))
            addUnbreakableBlockSize(LayoutUnit { placedFloats.list()[index].absoluteRectWithMargin().height() });
        if (!pushesFloat(placedFloats.list()[index]))
            continue;
        auto floatInFragmentainer = m_floatsInFragmentainer.reverseFindIf([&](auto& entry) {
            return entry.box.ptr() == floatBox.ptr();
        });
        ASSERT(floatInFragmentainer != notFound);
        if (floatInFragmentainer == notFound)
            continue;
        auto& placedFloat = m_floatsInFragmentainer[floatInFragmentainer];
        m_pushedFloats.append({ downcast<RenderBox>(*floatBox->rendererForIntegration()), placedFloats.list()[index], content ? std::optional { content->content } : std::nullopt, placedFloat.containingBlock, placedFloat.renderTreeLayout });
        m_pushedFloats.last().orthogonalRoot = placedFloat.orthogonalRoot;
        m_continuingFloats.removeFirstMatching([&](auto& continuingFloat) {
            return &continuingFloat.box->layoutBox() == floatBox.ptr();
        });
        placedFloats.remove(floatBox);
    }
}

// The floats from the fragmentainer before: the ones that overflow into this one, and the ones that did not fit there, at the start of this
// one in their order, beside the floats there, where their containing block starts too when it continues here.
void BlockFormattingContext::placeFloatsFromFragmentainerBefore(BlockLayoutResult& result)
{
    if (m_incomingBreakToken->overflowingFloats.isEmpty() && m_incomingBreakToken->continuingFloats.isEmpty() && m_incomingBreakToken->pushedFloats.isEmpty())
        return;
    auto& placedFloats = m_blockLayoutState.ensurePlacedFloats(root().layoutBox());
    for (auto& floatItem : m_incomingBreakToken->overflowingFloats)
        placedFloats.add(floatItem);
    for (auto& continuingFloat : m_incomingBreakToken->continuingFloats)
        layoutContinuingFloat(continuingFloat, result);
    for (auto& pushedFloat : m_incomingBreakToken->pushedFloats) {
        // As high as it fits beside the floats at the start of this fragmentainer, like the render tree places it again from the top of the
        // next page, below the block-start border and padding of the block containers around it that continue here and clone theirs.
        auto geometry = pushedFloat.floatItem.boxGeometry();
        auto containingBlock = FloatingContext::ContainingBlock { };
        auto floatingContext = floatingContextForSidesOf(pushedFloat.box, placedFloats);
        // Its content breaks from where it goes now.
        auto contentResult = BlockLayoutResult { };
        auto floatContentLayout = std::optional<FloatContentLayout> { };
        withOpenBlockContainers(pushedFloat.openBlockContainers, [&] {
            containingBlock = pushedFloat.content ? containingBlockForFloatFromFragmentainerBefore(pushedFloat.content->containingBlockState, pushedFloat.containingBlock) : FloatingContext::ContainingBlock { Point<FormattingContextRoot> { LayoutPoint { pushedFloat.containingBlock.borderBoxTopLeft.x().value(), 0_lu } }, pushedFloat.containingBlock.contentBox };
            auto contentLogicalTop = m_blockLayoutState.containingBlockStates().last().contentBoxLogicalTop();
            geometry.setTopLeft({ BoxGeometry::borderBoxLeft(geometry), contentLogicalTop - containingBlock.borderBoxTopLeft.y().value() + geometry.marginBefore() });
            geometry.setTopLeft(floatingContext.positionForFloat(pushedFloat.box->layoutBox(), geometry, containingBlock));
            auto borderBoxLogicalTop = containingBlock.borderBoxTopLeft.y().value() + BoxGeometry::borderBoxTop(geometry);
            if (auto content = pushedFloat.content) {
                floatContentLayout = layoutFloatContent(downcast<RenderBlockFlow>(pushedFloat.box), *content, borderBoxLogicalTop);
                contentResult = std::exchange(floatContentLayout->result, { });
                setBlockAxisGeometry(geometry, floatContentLayout->fragmentGeometry);
                LayoutIntegration::BlockIntegrationUtils::setShapeOutside(pushedFloat.box, geometry, content->containingBlockState.blockContainer->writingMode(), content->containingBlockState.inlineRange.size());
                m_floatContents.append({ pushedFloat.box, WTF::move(*content), false });
            } else if (auto& orthogonalRoot = pushedFloat.orthogonalRoot)
                contentResult = layoutContentOfOrthogonalRoot(downcast<RenderBlockFlow>(pushedFloat.box), orthogonalRoot->containingBlockState, orthogonalRoot->floatState).contentResult;
            else if (auto& renderTreeLayout = pushedFloat.renderTreeLayout) {
                auto floatState = renderTreeLayout->floatState;
                auto placedOffsetInRoot = logicalLeftAndTopInRoot(containingBlock.borderBoxTopLeft.x().value() + BoxGeometry::borderBoxLeft(geometry), geometry.borderBoxWidth(), borderBoxLogicalTop);
                layoutIndependentFormattingContextThroughRenderTree(pushedFloat.box, renderTreeLayout->containingBlockState, floatState, { }, { }, placedOffsetInRoot, &*renderTreeLayout);
                geometry.setContentBoxHeight(floatState.geometry.contentBoxHeight());
            }
        });
        auto floatItem = floatingContext.makeFloatItem(pushedFloat.box->layoutBox(), geometry, containingBlock.borderBoxTopLeft);
        if (floatContentLayout)
            continueFloat(pushedFloat.box.get(), BlockBreakToken::PushedFloat::Content { *pushedFloat.content }, *floatContentLayout, geometry, floatItem, containingBlock);
        placedFloats.add(WTF::move(floatItem));
        auto intrinsicContentBlockSize = contentResult.intrinsicContentBlockSize;
        appendFloatContentResult(WTF::move(contentResult), result);
        appendNestedRoot(pushedFloat.box, WTF::move(geometry), intrinsicContentBlockSize, !pushedFloat.content && !pushedFloat.orthogonalRoot, result);
    }
}

TextStream& operator<<(TextStream& stream, const BlockLayoutResult& result)
{
    stream << "intrinsic content block size " << result.intrinsicContentBlockSize;
    for (auto& box : result.boxes) {
        auto borderBox = BoxGeometry::borderBoxRect(box.geometry);
        CheckedRef renderer = box.renderer;
        stream.nextLine();
        stream << renderer->renderName() << " at (" << borderBox.left() << "," << borderBox.top() << ") size " << borderBox.width() << "x" << borderBox.height()
            << " margins (" << box.geometry.marginBefore() << " " << box.geometry.marginEnd() << " " << box.geometry.marginAfter() << " " << box.geometry.marginStart() << ")";
    }
    return stream;
}

}
}
