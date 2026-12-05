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
#include "LayoutIntegrationBlockLayout.h"

#include "AXObjectCache.h"
#include "AnchorPositionEvaluator.h"
#include "BlockFormattingContext.h"
#include "BlockFormattingUtils.h"
#include "BlockIntegrationUtils.h"
#include "FlexFormattingUtils.h"
#include "HTMLInputElement.h"
#include "InlineIteratorBoxInlines.h"
#include "InlineIteratorInlineBox.h"
#include "InlineWalker.h"
#include "LayoutIntegrationLineLayout.h"
#include "LayoutIntegrationPagination.h"
#include "LayoutRepainter.h"
#include "LayoutScope.h"
#include "LineClampUpdater.h"
#include "LocalFrameViewInlines.h"
#include "LocalFrameViewLayoutContext.h"
#include "Logging.h"
#include "MotionPath.h"
#include "PositionedLayoutConstraints.h"
#include "RelayoutScopeForScrollbarChange.h"
#include "RenderBlockFlow.h"
#include "RenderBlockInlines.h"
#include "RenderBoxInlines.h"
#include "RenderBoxModelObjectInlines.h"
#include "RenderDeprecatedFlexibleBox.h"
#include "RenderDescendantIterator.h"
#include "RenderElementInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderFlexibleBox.h"
#include "RenderGrid.h"
#include "RenderLayer.h"
#include "RenderLayerScrollableArea.h"
#include "RenderLayoutState.h"
#include "RenderListBox.h"
#include "RenderListItem.h"
#include "RenderMultiColumnFlow.h"
#include "RenderMultiColumnSet.h"
#include "RenderMultiColumnSpannerPlaceholder.h"
#include "RenderObjectInlines.h"
#include "RenderReplaced.h"
#include "RenderTableCell.h"
#include "RenderTableCellInlines.h"
#include "RenderView.h"
#include "ScrollbarUpdateScope.h"
#include "SubtreeScrollbarChangesState.h"
#include "TextBoxTrimmer.h"
#include <ranges>
#include <wtf/SetForScope.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/TextStream.h>

namespace WebCore {
namespace LayoutIntegration {

BlockLayout::BlockLayout(RenderBlockFlow& rootRenderer, ColumnBalancer* columnBalancer)
    : m_rootRenderer(rootRenderer)
    , m_columnBalancer(columnBalancer)
{
}

BlockLayout::~BlockLayout() = default;

// The block size the percentage block sizes of the children of the root resolve against (RenderBox::computePercentageLogicalHeight). In
// quirks mode that is past the containing blocks with an auto block size, without the margins, borders and padding of the body and the
// root element (quirks §3.5).
static std::optional<LayoutUnit> contentBoxBlockSizeForPercentages(const RenderBlockFlow& rootRenderer)
{
    // A table cell gives its children the block size the row gives it, once it has one, not its own (RenderTableSection::relayoutCellIfFlexed).
    if (CheckedPtr tableCell = dynamicDowncast<RenderTableCell>(rootRenderer)) {
        if (tableCell->style().logicalHeight().isPercentOrCalculated() && tableCell->table()->style().logicalHeight().isAuto())
            return { };
        return tableCell->overridingBorderBoxLogicalHeight().transform([&](auto borderBoxBlockSize) {
            return borderBoxBlockSize - tableCell->computedCSSPaddingBefore() - tableCell->computedCSSPaddingAfter() - tableCell->borderLogicalHeight() - tableCell->scrollbarLogicalHeight();
        });
    }
    auto isPerpendicular = [&](const RenderBlock& containingBlock) {
        return rootRenderer.isHorizontalWritingMode() != containingBlock.isHorizontalWritingMode();
    };
    // An auto-sized view has no definite block size: its percentages behave as auto (RenderBox::computePercentageLogicalHeight).
    if (is<RenderView>(rootRenderer) && rootRenderer.view().frameView().isAutoSizeEnabled())
        return { };
    if (!rootRenderer.skipContainingBlockForPercentHeightCalculation(rootRenderer, false))
        return rootRenderer.availableLogicalHeightForPercentageComputation();
    CheckedPtr<const RenderBox> containingBlockChild = &rootRenderer;
    CheckedPtr<const RenderBlock> containingBlock = &rootRenderer;
    auto skippedMarginsBordersAndPadding = 0_lu;
    CheckedRef layoutContext = rootRenderer.view().frameView().layoutContext();
    while (containingBlock && !is<RenderView>(*containingBlock) && rootRenderer.skipContainingBlockForPercentHeightCalculation(*containingBlock, isPerpendicular(*containingBlock))) {
        if (containingBlock->isBody() || containingBlock->isDocumentElementRenderer()) {
            auto writingMode = containingBlock->writingMode();
            skippedMarginsBordersAndPadding += containingBlock->marginBefore(writingMode) + containingBlock->marginAfter(writingMode) + containingBlock->borderAndPaddingLogicalHeight();
        }
        // Past a box that a block formatting context lays out through the render tree, what it gives the box's content
        // (LocalFrameViewLayoutContext::ContainingBlockBlockSizes).
        if (auto containingBlockBlockSizes = layoutContext->containingBlockBlockSizes(*containingBlock)) {
            return containingBlockBlockSizes->percentageBasis.transform([&](auto blockSize) {
                return std::max(0_lu, blockSize - skippedMarginsBordersAndPadding);
            });
        }
        containingBlockChild = containingBlock;
        containingBlock = containingBlock->containingBlock();
    }
    if (!containingBlock || is<RenderTableCell>(*containingBlock))
        return { };
    if (is<RenderView>(*containingBlock) && rootRenderer.view().frameView().isAutoSizeEnabled())
        return { };
    auto blockSize = isPerpendicular(*containingBlock) ? std::optional { containingBlockChild->containingBlockLogicalWidthForContent() } : containingBlock->availableLogicalHeightForPercentageComputation();
    // A flex container stretching its items knows its block size before it has one (RenderFlexibleBox::isInCrossAxisStretchLayout).
    if (CheckedPtr flexContainer = dynamicDowncast<RenderFlexibleBox>(*containingBlock); !blockSize && flexContainer && flexContainer->isInCrossAxisStretchLayout())
        blockSize = flexContainer->contentBoxLogicalHeight();
    return blockSize.transform([&](auto blockSize) {
        return std::max(0_lu, blockSize - skippedMarginsBordersAndPadding);
    });
}

// While the root's intrinsic inline sizes are measured. A root that gets its block size from the inline size being measured, through its preferred
// aspect ratio, has none for its content yet (css-sizing-4 §4.2): one with an automatic block size and inline size and no stretch from its container,
// which normal is not for a grid item with a preferred aspect ratio (css-grid-1 §6.2), whatever block size the render tree's grid gives it while it
// measures the root again, which is the size of its row (GridTrackSizingAlgorithm).
static bool blockSizeDependsOnMeasuredInlineSize(const RenderBlockFlow& rootRenderer)
{
    return rootRenderer.shouldComputeLogicalHeightFromAspectRatio() && !rootRenderer.style().logicalWidth().isSpecified()
        && !rootRenderer.hasStretchedLogicalHeight(rootRenderer.isGridItem() ? StretchingMode::Explicit : StretchingMode::Normal);
}

static std::optional<LayoutUnit> contentBoxBlockSizeForPercentagesWhileMeasured(const RenderBlockFlow& rootRenderer)
{
    if (blockSizeDependsOnMeasuredInlineSize(rootRenderer))
        return { };
    return contentBoxBlockSizeForPercentages(rootRenderer);
}

// The available block size of the root, like the one its layout starts from (constraintsForBlockContent), which the orthogonal boxes in it take
// their available inline space from.
static std::optional<LayoutUnit> availableBlockSizeWhileMeasured(const RenderBlockFlow& rootRenderer)
{
    if (blockSizeDependsOnMeasuredInlineSize(rootRenderer))
        return { };
    return rootRenderer.availableLogicalHeight(AvailableLogicalHeightType::ExcludeMarginBorderPadding);
}

static Layout::ConstraintsForBlockContent constraintsForBlockContent(const RenderBlockFlow& rootRenderer, RelayoutChildren relayoutChildren)
{
    // The root lives in its parent's formatting context, which has already decided its size. WebKit compatibility: the collapsed border halves
    // of a table cell are in the writing mode of the table (RenderTableCell::borderStart). Block content starts after those on the cell's own
    // inline-start and block-start sides (RenderBlockFlow::determineLogicalLeftPositionForChild), inline content after the physical ones on
    // those sides (BoxGeometryUpdater::setFormattingContextRootGeometry).
    auto writingMode = rootRenderer.writingMode();
    auto borderWidths = rootRenderer.borderWidths();
    auto borderStart = rootRenderer.childrenInline() ? borderWidths.start(writingMode) : rootRenderer.borderStart();
    auto borderBefore = rootRenderer.childrenInline() ? borderWidths.before(writingMode) : rootRenderer.borderBefore();
    auto contentBoxLogicalLeft = borderStart + rootRenderer.paddingStart();
    // The scrollbar in the inline axis sits between the border and the padding: the vertical one, on the left or on the right, in horizontal
    // writing modes and the horizontal one, at the bottom, in vertical writing modes. The block formatting context measures from the inline
    // start, so it counts when it is on that side, like RenderBlockFlow::determineLogicalLeftPositionForChild, which measures from the logical
    // left (top in vertical writing modes) and clamps it to the space it has.
    // With scrollbar-gutter: stable both-edges, a gutter is on that side either way.
    auto scrollbarIsOnLogicalLeft = writingMode.isHorizontal() && rootRenderer.shouldPlaceVerticalScrollbarOnLeft();
    if (rootRenderer.style().scrollbarGutter().isStableBothEdges() || scrollbarIsOnLogicalLeft == writingMode.isLogicalLeftInlineStart())
        contentBoxLogicalLeft += std::min<LayoutUnit>(rootRenderer.scrollbarLogicalWidth(), std::max(0_lu, rootRenderer.logicalWidth() - rootRenderer.borderAndPaddingLogicalWidth()));
    auto horizontalConstraints = Layout::HorizontalConstraints { contentBoxLogicalLeft, rootRenderer.contentBoxLogicalWidth() };
    return { { horizontalConstraints, borderBefore + rootRenderer.paddingBefore() }, contentBoxBlockSizeForPercentages(rootRenderer), rootRenderer.availableLogicalHeight(AvailableLogicalHeightType::ExcludeMarginBorderPadding),
        rootRenderer.availableLogicalHeight(AvailableLogicalHeightType::IncludeMarginBorderPadding), relayoutChildren == RelayoutChildren::Yes };
}

// A float or an inline-block whose content the block formatting context lays out, in inline content it keeps when nothing in it changed.
static bool isAtomicInlineLevelBoxLaidOutByBlockFormattingContext(const RenderBox& box)
{
    CheckedPtr blockContainer = dynamicDowncast<RenderBlockFlow>(box);
    if (!blockContainer)
        return false;
    return (blockContainer->isFloating() && !Layout::BlockFormattingUtils::isOrthogonalToContainingBlock(*blockContainer)) || blockContainer->isInline();
}

// The last formatted line of a box with trim-end and block-level content, a block-level box on the last line of its inline content
// included, is only known once the content is laid out, which it is again with it. That inline content is laid out again
// (TextBoxTrimmer::lastInlineFormattingContextRootForTrimEnd), and so is the inline content of the block containers on the way to the root
// that a float or an inline-block the block formatting context laid out is in, which it keeps when nothing in it changed.
static Layout::BlockLayoutState::LastFormattedLineRoots lastFormattedLineRootsForTrimEnd(const RenderBlockFlow* rootRenderer, const Layout::BlockLayoutResult& result, BlockIntegrationUtils& integrationUtils)
{
    auto lastFormattedLineRoots = Layout::BlockLayoutState::LastFormattedLineRoots { };
    auto addLastFormattedLineRoot = [&](const RenderBox& box) {
        CheckedPtr blockContainer = dynamicDowncast<RenderBlockFlow>(box);
        if (!blockContainer)
            return;
        if (CheckedPtr lastFormattedLineRoot = TextBoxTrimmer::lastInlineFormattingContextRootForTrimEnd(*blockContainer)) {
            // The inline content of the block containers on the way, which may lay it out as a block-level box in it, is not kept either.
            for (CheckedPtr<RenderBlock> ancestor = lastFormattedLineRoot; ancestor && ancestor != blockContainer; ancestor = ancestor->containingBlock())
                ancestor->setNeedsLayout(MarkingBehavior::OnlyThis);
            SUPPRESS_MEMORY_UNSAFE_CAST CheckedRef mutableBlockContainer = const_cast<RenderBlockFlow&>(*blockContainer);
            mutableBlockContainer->setNeedsLayout(MarkingBehavior::OnlyThis);
            for (CheckedPtr<const RenderBox> ancestor = blockContainer; ancestor && ancestor != rootRenderer; ancestor = ancestor->containingBlock()) {
                if (CheckedPtr containingBlock = dynamicDowncast<RenderBlockFlow>(ancestor->containingBlock()); containingBlock && isAtomicInlineLevelBoxLaidOutByBlockFormattingContext(*ancestor))
                    integrationUtils.layOutInlineContentAgain(*containingBlock);
            }
            lastFormattedLineRoots.append({ box, *lastFormattedLineRoot });
        }
    };
    if (rootRenderer)
        addLastFormattedLineRoot(*rootRenderer);
    for (auto& box : result.boxes) {
        if (!box.isLaidOutThroughRenderTree)
            addLastFormattedLineRoot(box.renderer);
    }
    return lastFormattedLineRoots;
}

// The content is laid out one page or column at a time (css-break-3 §2). The render tree keeps one rect per box in its strip of pages or
// columns, from the top of the box's first fragment to the bottom of its last one, each fragment moved by where its page starts in the strip.
// The fragmentainer of each fragment painting reads is where it is in the strip of the fragmented flow, from where the root starts in it.
static Layout::BlockLayoutResult mergeFragments(const RenderBlockFlow& root, const Vector<Layout::BlockLayoutResult>& pageResults, const Vector<LayoutUnit>& pageStripLogicalTops, LayoutUnit stripLogicalTopOfRoot = { }, bool isColumnContent = false)
{
    struct MergedBox {
        Layout::BlockLayoutResult::Box box;
        LayoutUnit stripLogicalTop;
        LayoutUnit stripLogicalBottom;
        std::pair<size_t, size_t> lastOccurrence;
    };
    auto mergedBoxes = Vector<MergedBox> { };
    auto mergedBoxIndexes = HashMap<const RenderBox*, size_t> { };
    // Where each fragment after the first of a block container with inline content starts in the strip, and the first of its lines.
    struct InlineContentFragment {
        size_t firstLineIndex { 0 };
        LayoutUnit stripLogicalTop;
    };
    auto inlineContentFragments = HashMap<const RenderBlockFlow*, Vector<InlineContentFragment>> { };
    // Where each fragment of a box is in the strip, and its block size, which painting gives the decorations of a box with
    // box-decoration-break: clone (css-break-3 §5.4), and of one whose fragments have gaps between them in the strip.
    auto boxFragments = HashMap<const RenderBox*, Vector<Layout::BlockLayoutResult::BoxFragment>> { };
    // In tree order, with where the static position is in the strip.
    auto outOfFlowBoxes = Vector<std::pair<Layout::BlockLayoutResult::OutOfFlowBox, LayoutUnit>> { };
    // The boxes past the end of the column they are in, monolithic ones and those that end with them, with where that column is in the strip,
    // and the boxes in more than one fragment, which a later fragment of a box around them laid them out in again.
    auto monolithicBoxesPastColumnEnds = Vector<std::pair<CheckedRef<const RenderBox>, LayoutUnit>> { };
    auto boxesInMoreThanOneFragment = HashSet<const RenderBox*> { };
    auto containingBlockOf = [](const RenderBox& box) -> const RenderBox* {
        return box.parent()->isInlineBox() ? box.containingBlock() : dynamicDowncast<RenderBox>(*box.parent());
    };
    for (size_t page = 0; page < pageResults.size(); ++page) {
        auto& pageResult = pageResults[page];
        auto pageStripLogicalTop = pageStripLogicalTops[page];
        if (isColumnContent) {
            for (auto& box : pageResult.boxesPastFragmentainerEnd)
                monolithicBoxesPastColumnEnds.append({ box, stripLogicalTopOfRoot + pageStripLogicalTop });
        }
        // In the root's block coordinates of the page, where each box is relative to the fragment of its containing block on the page.
        auto logicalTopsOnPage = HashMap<const RenderBox*, LayoutUnit> { };
        for (size_t index = pageResult.boxes.size(); index--;) {
            auto& box = pageResult.boxes[index];
            CheckedPtr containingBlock = containingBlockOf(box.renderer);
            // A float that went to a page after the one its containing block ends on is placed from the top of the page.
            auto containingBlockLogicalTop = containingBlock == &root ? 0_lu : logicalTopsOnPage.getOptional(containingBlock.get()).value_or(0_lu);
            auto logicalTop = containingBlockLogicalTop + Layout::BoxGeometry::borderBoxTop(box.geometry);
            logicalTopsOnPage.set(box.renderer.ptr(), logicalTop);
            auto stripLogicalTop = pageStripLogicalTop + logicalTop;
            auto stripLogicalBottom = stripLogicalTop + box.geometry.borderBoxHeight();
            if (!box.isLaidOutThroughRenderTree && box.geometry.borderBoxHeight()) {
                // A fragment a negative margin pulls above its fragmentainer is still in it.
                boxFragments.ensure(box.renderer.ptr(), [] {
                    return Vector<Layout::BlockLayoutResult::BoxFragment> { };
                }).iterator->value.append({ stripLogicalTop, box.geometry.borderBoxHeight(), stripLogicalTopOfRoot + std::max(stripLogicalTop, pageStripLogicalTop) });
            }
            auto addResult = mergedBoxIndexes.add(box.renderer.ptr(), mergedBoxes.size());
            if (addResult.isNewEntry) {
                mergedBoxes.append({ box, stripLogicalTop, stripLogicalBottom, { page, index } });
                continue;
            }
            boxesInMoreThanOneFragment.add(box.renderer.ptr());
            // A later fragment: the box ends there, with its block-end border, padding and margin.
            auto& merged = mergedBoxes[addResult.iterator->value];
            auto& geometry = merged.box.geometry;
            geometry.setVerticalBorder({ geometry.borderBefore(), box.geometry.borderAfter() });
            geometry.setVerticalPadding({ geometry.paddingBefore(), box.geometry.paddingAfter() });
            geometry.setVerticalMargin({ geometry.marginBefore(), box.geometry.marginAfter() });
            merged.box.collapsedMarginsAfter = box.collapsedMarginsAfter;
            merged.box.marginAfterIsQuirky = box.marginAfterIsQuirky;
            // An empty one does not move the end of a box whose block size of its own the fragments before used up, and whose content goes on
            // past them (BlockFormattingContext::blockSizeLeftOfItsOwn).
            if (box.geometry.borderBoxHeight())
                merged.stripLogicalBottom = stripLogicalBottom;
            merged.lastOccurrence = { page, index };
        }
        // The static position of an out-of-flow box is relative to the fragment of its parent on the page, and the content of a block container
        // that continues past its end, on a page after the one it ends on, relative to the top of the page.
        for (auto& outOfFlowBox : pageResult.outOfFlowBoxes) {
            CheckedRef parent = downcast<RenderBox>(*outOfFlowBox.renderer->parent());
            auto parentLogicalTop = parent.ptr() == &root ? 0_lu : logicalTopsOnPage.getOptional(parent.ptr()).value_or(0_lu);
            outOfFlowBoxes.append({ outOfFlowBox, pageStripLogicalTop + parentLogicalTop + outOfFlowBox.staticBlockPosition });
        }
        for (auto& fragment : pageResult.inlineContentFragments) {
            auto stripLogicalTop = pageStripLogicalTop + (fragment.blockContainer.ptr() == &root ? 0_lu : logicalTopsOnPage.getOptional(fragment.blockContainer.ptr()).value_or(0_lu));
            inlineContentFragments.ensure(fragment.blockContainer.ptr(), [] {
                return Vector<InlineContentFragment> { };
            }).iterator->value.append({ fragment.firstLineIndex, stripLogicalTop });
        }
    }
    // The lines of each fragment are relative to the fragment's border box, and move to where it is in the strip, relative to the first one.
    for (auto& [blockContainer, fragments] : inlineContentFragments) {
        CheckedRef lineLayout = *const_cast<RenderBlockFlow&>(*blockContainer).inlineLayout();
        auto blockContainerStripLogicalTop = blockContainer == &root ? 0_lu : mergedBoxes[mergedBoxIndexes.get(blockContainer)].stripLogicalTop;
        // All its lines, a last one with no content too (LineLayout::lineCount leaves that out), which moves with the fragment before it.
        auto lastLine = InlineIterator::lastLineBoxFor(*blockContainer);
        auto adjustments = Vector<LineAdjustment>(lastLine ? lastLine->lineIndex() + 1 : 0);
        for (size_t index = 0; index < fragments.size(); ++index) {
            auto endLineIndex = index + 1 < fragments.size() ? fragments[index + 1].firstLineIndex : adjustments.size();
            for (auto lineIndex = fragments[index].firstLineIndex; lineIndex < endLineIndex; ++lineIndex)
                adjustments[lineIndex] = { fragments[index].stripLogicalTop - blockContainerStripLogicalTop, lineIndex == fragments[index].firstLineIndex };
        }
        lineLayout->moveLinesInBlockDirection(adjustments);
    }
    // Post-order: a box goes after its descendants, also after a float that went to a page after the one its containing block ends on.
    auto depths = HashMap<const RenderBox*, size_t> { };
    for (auto& merged : mergedBoxes) {
        auto depth = size_t { 0 };
        for (CheckedPtr containingBlock = containingBlockOf(merged.box.renderer); containingBlock && containingBlock != &root; containingBlock = containingBlockOf(*containingBlock)) {
            ++depth;
            auto& mergedContainingBlock = mergedBoxes[mergedBoxIndexes.get(containingBlock.get())];
            mergedContainingBlock.lastOccurrence = std::max(mergedContainingBlock.lastOccurrence, merged.lastOccurrence);
        }
        depths.set(merged.box.renderer.ptr(), depth);
    }
    auto result = Layout::BlockLayoutResult { };
    auto orderedBoxes = mergedBoxes;
    std::ranges::sort(orderedBoxes, [&](auto& a, auto& b) {
        if (a.lastOccurrence != b.lastOccurrence)
            return a.lastOccurrence < b.lastOccurrence;
        return depths.get(a.box.renderer.ptr()) > depths.get(b.box.renderer.ptr());
    });
    for (auto& merged : orderedBoxes) {
        auto box = merged.box;
        CheckedPtr containingBlock = containingBlockOf(box.renderer);
        auto containingBlockStripLogicalTop = containingBlock == &root ? 0_lu : mergedBoxes[mergedBoxIndexes.get(containingBlock.get())].stripLogicalTop;
        auto& geometry = box.geometry;
        geometry.setContentBoxHeight(std::max(0_lu, merged.stripLogicalBottom - merged.stripLogicalTop - geometry.verticalBorderAndPadding() - geometry.verticalSpaceForScrollbar()));
        geometry.setTop(merged.stripLogicalTop - containingBlockStripLogicalTop);
        result.boxes.append(WTF::move(box));
    }
    for (auto& [outOfFlowBox, staticBlockPositionInStrip] : outOfFlowBoxes) {
        // For compatibility, a box in the top layer has the start of its parent for its static position wherever it is in the content, which no
        // fragment moves.
        if (RefPtr element = outOfFlowBox.renderer->element(); element && element->isInTopLayer()) [[unlikely]] {
            result.outOfFlowBoxes.append(outOfFlowBox);
            continue;
        }
        CheckedRef parent = downcast<RenderBox>(*outOfFlowBox.renderer->parent());
        auto parentStripLogicalTop = parent.ptr() == &root ? 0_lu : mergedBoxes[mergedBoxIndexes.get(parent.ptr())].stripLogicalTop;
        result.outOfFlowBoxes.append({ outOfFlowBox.renderer, outOfFlowBox.staticInlinePosition, staticBlockPositionInStrip - parentStripLogicalTop });
    }
    for (auto& pageResult : pageResults) {
        result.invisibleBoxes.appendVector(pageResult.invisibleBoxes);
        result.fragmentedBoxes.appendVector(pageResult.fragmentedBoxes);
    }
    for (auto& [renderer, fragments] : boxFragments) {
        if (fragments.size() < 2)
            continue;
        auto clonesDecorations = renderer->style().boxDecorationBreak() == BoxDecorationBreak::Clone;
        // A fragment whose block-start border and padding cross the end of its fragmentainer goes past it, over the next one.
        auto hasGaps = std::ranges::adjacent_find(fragments, [](auto& fragment, auto& nextFragment) {
            return fragment.blockOffset + fragment.blockSize < nextFragment.blockOffset;
        }) != fragments.end();
        if (!clonesDecorations && !hasGaps)
            continue;
        // The fragments of one that slices its decorations that follow each other in the strip paint as one slice of the unbroken box.
        if (!clonesDecorations) {
            auto runs = Vector<Layout::BlockLayoutResult::BoxFragment> { };
            for (auto& fragment : fragments) {
                if (!runs.isEmpty() && runs.last().blockOffset + runs.last().blockSize >= fragment.blockOffset)
                    runs.last().blockSize = std::max(runs.last().blockSize, fragment.blockOffset + fragment.blockSize - runs.last().blockOffset);
                else
                    runs.append(fragment);
            }
            fragments = WTF::move(runs);
        }
        auto borderBoxStripLogicalTop = mergedBoxes[mergedBoxIndexes.get(renderer)].stripLogicalTop;
        for (auto& fragment : fragments)
            fragment.blockOffset -= borderBoxStripLogicalTop;
        result.fragmentedBoxes.append({ *renderer, clonesDecorations, WTF::move(fragments) });
    }
    for (auto& entry : monolithicBoxesPastColumnEnds) {
        if (!boxesInMoreThanOneFragment.contains(entry.first.ptr()))
            result.boxesPastColumnEnds.append(entry);
    }
    // The root's content ends in the last fragment that has it, before those with only the content overflowing block containers with a block
    // size of their own.
    auto lastPage = pageResults.size() - 1;
    while (lastPage && pageResults[lastPage].hasOnlyParallelFlows)
        --lastPage;
    auto lastPageStripLogicalTop = pageStripLogicalTops[lastPage];
    auto rootBorderAndPaddingBefore = root.borderAndPaddingBefore();
    result.intrinsicContentBlockSize = lastPage ? std::max(0_lu, lastPageStripLogicalTop + pageResults[lastPage].intrinsicContentBlockSize - rootBorderAndPaddingBefore) : pageResults[lastPage].intrinsicContentBlockSize;
    return result;
}

// Column balancing (css-multicol-1 §7.1) of a multi-column flow the block formatting context lays out, across the layout passes of its
// multi-column container: for each column set, its part of the flow, its column block size, and what the content of its columns reported as it
// was laid out, from which the next pass takes the next column block size. The column sets get the column block sizes for the render tree
// boxes in the columns, painting and hit testing.
class ColumnBalancer {
public:
    // Where the multi-column container's content box starts, which the column sets' positions are measured from.
    ColumnBalancer(RenderMultiColumnFlow& multiColumnFlow, LayoutUnit contentBoxLogicalTop)
        : m_multiColumnFlow(multiColumnFlow)
        , m_contentBoxLogicalTop(contentBoxLogicalTop)
    {
    }

    RenderMultiColumnFlow& multiColumnFlow() const { return m_multiColumnFlow; }

    // Before the block formatting context lays the flow out, once the column sets are ready for the render tree boxes in the columns
    // (RenderMultiColumnSet::prepareForLayout, RenderMultiColumnFlow::beginContentLayout), from the column block sizes the column sets have
    // from the layout before when it keeps them.
    void beginPass(bool isFirstPass, bool keepsColumnBlockSizes = false);
    // Whether the pass lays the flow out to find the column block sizes balancing starts from.
    bool startsBalancing() const { return m_startsBalancing; }
    // Once the block formatting context laid the flow's content out: the column sets' parts of the flow, which the commit, painting and hit
    // testing read.
    void updateColumnSetPartsOfFlow();
    // Once the flow has its scrollable overflow, where its block end is.
    void endPass(LayoutUnit overflowBlockEnd);
    // Once the multi-column container laid its column sets out: where each one is, from its block-start border edge, and the largest column
    // block size the container leaves it from there.
    void setLogicalTopInContainer(const RenderMultiColumnSet&, LayoutUnit);
    void updateMaxColumnBlockSizes();
    // The next column block size of each column set, from what the pass reported; whether one changed, which takes another pass.
    bool recalculateColumnBlockSizes(bool isFirstPass);

    std::optional<LayoutUnit> columnBlockSize(const RenderMultiColumnSet*) const;
    // Like RenderMultiColumnFlow::fragmentAtBlockOffset while the flow is laid out, from the first column set.
    RenderMultiColumnSet* columnSetAtStripOffset(LayoutUnit) const;
    // Like RenderFragmentedFlow::pageRemainingLogicalHeightForOffset with ExcludePageBoundary.
    LayoutUnit remainingBlockSizeAtStripOffset(LayoutUnit) const;

    bool requiresBalancing(const RenderMultiColumnSet&) const;
    void setLogicalTopInFlow(const RenderMultiColumnSet&, LayoutUnit);
    void setLogicalBottomInFlow(const RenderMultiColumnSet&, LayoutUnit);
    void addForcedBreak(const RenderMultiColumnSet&, LayoutUnit stripLogicalOffset);
    void recordSpaceShortage(const RenderMultiColumnSet&, LayoutUnit);
    void updateMinimumColumnBlockSize(const RenderMultiColumnSet&, LayoutUnit);
    void updateSpaceShortageForSizeContainment(const RenderMultiColumnSet&, LayoutUnit);

private:
    // A part of the flow between forced breaks, and the implicit breaks balancing assumes in it (RenderMultiColumnSet::ContentRun).
    struct ContentRun {
        LayoutUnit breakOffset;
        unsigned assumedImplicitBreaks { 0 };

        LayoutUnit columnBlockSize(LayoutUnit startOffset) const { return LayoutUnit(ceilf(float(breakOffset - startOffset) / float(assumedImplicitBreaks + 1))); }
    };

    // Its part of the flow is a start and a block size, like the column set's (RenderFragmentContainer::fragmentedFlowPortionRect): a new start
    // keeps the block size, and a new end changes it.
    struct ColumnSet {
        CheckedRef<RenderMultiColumnSet> renderer;
        LayoutUnit logicalTopInFlow;
        LayoutUnit logicalHeightInFlow;
        LayoutUnit computedColumnBlockSize;
        LayoutUnit availableColumnBlockSize;
        bool isColumnBlockSizeComputed { false };
        LayoutUnit maxColumnBlockSize { RenderFragmentedFlow::maxLogicalHeight() };
        bool requiresBalancing { false };
        Vector<ContentRun, 1> contentRuns;
        LayoutUnit minSpaceShortage { RenderFragmentedFlow::maxLogicalHeight() };
        LayoutUnit minimumColumnBlockSize;
        LayoutUnit spaceShortageForSizeContainment;
        // Where the container laid it out last, or else where the render tree has it.
        std::optional<LayoutUnit> logicalTopInContainer;

        LayoutUnit logicalBottomInFlow() const { return logicalTopInFlow + logicalHeightInFlow; }
        // Whether the content before its end was laid out (RenderMultiColumnSet::hasBeenFlowed).
        bool hasBeenFlowed() const { return logicalBottomInFlow() != RenderFragmentedFlow::maxLogicalHeight(); }
    };

    ColumnSet* find(const RenderMultiColumnSet&);
    const ColumnSet* find(const RenderMultiColumnSet*) const;
    const ColumnSet* columnSetEntryAtStripOffset(LayoutUnit) const;
    unsigned usedColumnCount() const { return m_multiColumnFlow->columnCount(); }
    LayoutUnit heightAdjustedForSetOffset(const ColumnSet&, LayoutUnit) const;
    LayoutUnit maxColumnBlockSize(const ColumnSet&) const;
    void setColumnBlockSize(ColumnSet&, LayoutUnit);
    void addForcedBreak(ColumnSet&, LayoutUnit);
    unsigned columnCount(const ColumnSet&) const;
    size_t runWithTallestColumns(const ColumnSet&) const;
    void distributeImplicitBreaks(ColumnSet&);
    LayoutUnit balancedColumnBlockSize(const ColumnSet&, bool isFirstPass) const;

    const CheckedRef<RenderMultiColumnFlow> m_multiColumnFlow;
    const LayoutUnit m_contentBoxLogicalTop;
    Vector<ColumnSet, 1> m_columnSets;
    bool m_startsBalancing { false };
};

void ColumnBalancer::beginPass(bool isFirstPass, bool keepsColumnBlockSizes)
{
    m_startsBalancing = isFirstPass && !keepsColumnBlockSizes;
    if (isFirstPass) {
        m_columnSets.clear();
        for (CheckedPtr columnSet = m_multiColumnFlow->firstMultiColumnSet(); columnSet; columnSet = columnSet->nextSiblingMultiColumnSet()) {
            m_columnSets.append({ *columnSet });
            auto& entry = m_columnSets.last();
            entry.requiresBalancing = columnSet->requiresBalancing();
            entry.maxColumnBlockSize = maxColumnBlockSize(entry);
            if (keepsColumnBlockSizes) {
                entry.computedColumnBlockSize = columnSet->computedColumnHeight();
                entry.availableColumnBlockSize = columnSet->availableColumnHeight();
                entry.isColumnBlockSizeComputed = columnSet->columnHeightComputed();
            }
        }
    }
    for (auto& columnSet : m_columnSets) {
        // A column set that balances its columns starts without a column block size, which the first pass finds the content's.
        if (!columnSet.requiresBalancing)
            setColumnBlockSize(columnSet, heightAdjustedForSetOffset(columnSet, m_multiColumnFlow->columnHeightAvailable()));
        else if (isFirstPass && !keepsColumnBlockSizes) {
            columnSet.computedColumnBlockSize = 0_lu;
            columnSet.availableColumnBlockSize = 0_lu;
            columnSet.isColumnBlockSizeComputed = false;
        }
        columnSet.contentRuns.clear();
        columnSet.minSpaceShortage = RenderFragmentedFlow::maxLogicalHeight();
        columnSet.minimumColumnBlockSize = 0_lu;
        columnSet.spaceShortageForSizeContainment = 0_lu;
    }
    // Until the content is laid out, the first column set has all of the flow, and the ones after it none, past its end, like the column sets
    // get from the flow before its content is laid out (RenderMultiColumnSet::prepareForLayout, RenderFragmentedFlow::validateFragments). A
    // column set whose start the content before it gives it then ends there, with no block size, until the content gives it its end.
    for (size_t index = 0; index < m_columnSets.size(); ++index) {
        m_columnSets[index].logicalTopInFlow = index ? RenderFragmentedFlow::maxLogicalHeight() : 0_lu;
        m_columnSets[index].logicalHeightInFlow = index ? 0_lu : RenderFragmentedFlow::maxLogicalHeight();
    }
}

void ColumnBalancer::updateColumnSetPartsOfFlow()
{
    for (auto& columnSet : m_columnSets) {
        CheckedRef renderer = columnSet.renderer;
        auto portion = renderer->fragmentedFlowPortionRect();
        if (renderer->isHorizontalWritingMode()) {
            portion.setY(columnSet.logicalTopInFlow);
            portion.setHeight(columnSet.logicalHeightInFlow);
        } else {
            portion.setX(columnSet.logicalTopInFlow);
            portion.setWidth(columnSet.logicalHeightInFlow);
        }
        renderer->setFragmentedFlowPortionRect(portion);
    }
}

// The last column set takes the rest of the flow, its scrollable overflow too, which its columns past the last one hold, like
// RenderMultiColumnFlow::endContentLayout gives it (RenderMultiColumnSet::expandToEncompassFragmentedFlowContentsIfNeeded).
void ColumnBalancer::endPass(LayoutUnit overflowBlockEnd)
{
    if (m_columnSets.isEmpty())
        return;
    auto& lastColumnSet = m_columnSets.last();
    lastColumnSet.logicalHeightInFlow = lastColumnSet.logicalTopInFlow == RenderFragmentedFlow::maxLogicalHeight() ? overflowBlockEnd : overflowBlockEnd - lastColumnSet.logicalTopInFlow;
}

void ColumnBalancer::setLogicalTopInContainer(const RenderMultiColumnSet& renderer, LayoutUnit logicalTop)
{
    if (auto* columnSet = find(renderer))
        columnSet->logicalTopInContainer = logicalTop;
}

void ColumnBalancer::updateMaxColumnBlockSizes()
{
    for (auto& columnSet : m_columnSets)
        columnSet.maxColumnBlockSize = maxColumnBlockSize(columnSet);
}

bool ColumnBalancer::recalculateColumnBlockSizes(bool isFirstPass)
{
    auto columnBlockSizeChanged = false;
    for (auto& columnSet : m_columnSets) {
        // With what the render tree boxes in its columns reported.
        CheckedRef renderer = columnSet.renderer;
        auto forcedBreakOffsets = renderer->forcedBreakOffsets();
        if (!forcedBreakOffsets.isEmpty()) {
            auto contentRuns = std::exchange(columnSet.contentRuns, { });
            for (auto& contentRun : contentRuns)
                forcedBreakOffsets.append(contentRun.breakOffset);
            std::ranges::sort(forcedBreakOffsets);
            for (auto offset : forcedBreakOffsets)
                addForcedBreak(columnSet, offset);
        }
        recordSpaceShortage(renderer, renderer->minSpaceShortage());
        updateMinimumColumnBlockSize(renderer, renderer->minimumColumnHeight());
        if (auto shortage = renderer->spaceShortageForSizeContainment(); shortage > 0)
            updateSpaceShortageForSizeContainment(renderer, shortage);

        auto previousColumnBlockSize = columnSet.computedColumnBlockSize;
        if (columnSet.requiresBalancing) {
            if (isFirstPass)
                distributeImplicitBreaks(columnSet);
            setColumnBlockSize(columnSet, balancedColumnBlockSize(columnSet, isFirstPass));
        } else {
            // Its position, which the column block size depends on, may have changed.
            setColumnBlockSize(columnSet, columnSet.computedColumnBlockSize);
        }
        renderer->setColumnHeight(columnSet.computedColumnBlockSize, columnSet.availableColumnBlockSize);
        columnBlockSizeChanged |= columnSet.computedColumnBlockSize != previousColumnBlockSize;
    }
    return columnBlockSizeChanged;
}

ColumnBalancer::ColumnSet* ColumnBalancer::find(const RenderMultiColumnSet& renderer)
{
    for (auto& columnSet : m_columnSets) {
        if (columnSet.renderer.ptr() == &renderer)
            return &columnSet;
    }
    return nullptr;
}

const ColumnBalancer::ColumnSet* ColumnBalancer::find(const RenderMultiColumnSet* renderer) const
{
    for (auto& columnSet : m_columnSets) {
        if (columnSet.renderer.ptr() == renderer)
            return &columnSet;
    }
    return nullptr;
}

// Like the integration's columnBlockSize for a column set.
std::optional<LayoutUnit> ColumnBalancer::columnBlockSize(const RenderMultiColumnSet* renderer) const
{
    auto* columnSet = find(renderer);
    if (!columnSet || !columnSet->isColumnBlockSizeComputed || !columnSet->computedColumnBlockSize)
        return { };
    return columnSet->computedColumnBlockSize;
}

const ColumnBalancer::ColumnSet* ColumnBalancer::columnSetEntryAtStripOffset(LayoutUnit offset) const
{
    if (m_columnSets.isEmpty())
        return nullptr;
    size_t index = 0;
    if (offset >= m_columnSets[0].logicalTopInFlow) {
        while (offset >= m_columnSets[index].logicalBottomInFlow() && index + 1 < m_columnSets.size() && m_columnSets[index + 1].hasBeenFlowed())
            ++index;
    }
    return &m_columnSets[index];
}

RenderMultiColumnSet* ColumnBalancer::columnSetAtStripOffset(LayoutUnit offset) const
{
    auto* columnSet = columnSetEntryAtStripOffset(offset);
    return columnSet ? columnSet->renderer.ptr() : nullptr;
}

LayoutUnit ColumnBalancer::remainingBlockSizeAtStripOffset(LayoutUnit offset) const
{
    auto* columnSet = columnSetEntryAtStripOffset(offset);
    if (!columnSet)
        return 0_lu;
    auto columnBlockSize = columnSet->computedColumnBlockSize;
    // The columns past the last one too (RenderMultiColumnSet::columnIndexAtOffset with AssumeNewColumns).
    auto columnIndex = offset < columnSet->logicalTopInFlow || !columnBlockSize ? 0u : static_cast<unsigned>(static_cast<float>(offset - columnSet->logicalTopInFlow) / columnBlockSize);
    auto remainingBlockSize = columnSet->logicalTopInFlow + columnIndex * columnBlockSize + columnBlockSize - offset;
    // At a column boundary, the next column's.
    return remainingBlockSize ? remainingBlockSize : columnBlockSize;
}

bool ColumnBalancer::requiresBalancing(const RenderMultiColumnSet& renderer) const
{
    auto* columnSet = find(&renderer);
    return columnSet && columnSet->requiresBalancing;
}

void ColumnBalancer::setLogicalTopInFlow(const RenderMultiColumnSet& renderer, LayoutUnit logicalTop)
{
    if (auto* columnSet = find(renderer))
        columnSet->logicalTopInFlow = logicalTop;
}

void ColumnBalancer::setLogicalBottomInFlow(const RenderMultiColumnSet& renderer, LayoutUnit logicalBottom)
{
    if (auto* columnSet = find(renderer))
        columnSet->logicalHeightInFlow = std::max(0_lu, columnSet->logicalHeightInFlow + (logicalBottom - columnSet->logicalBottomInFlow()));
}

void ColumnBalancer::addForcedBreak(const RenderMultiColumnSet& renderer, LayoutUnit stripLogicalOffset)
{
    if (auto* columnSet = find(renderer))
        addForcedBreak(*columnSet, stripLogicalOffset);
}

// What content after a forced break needs does not count past the used column count, where it overflows (RenderMultiColumnSet::addForcedBreak).
void ColumnBalancer::addForcedBreak(ColumnSet& columnSet, LayoutUnit stripLogicalOffset)
{
    if (!columnSet.requiresBalancing)
        return;
    if (!columnSet.contentRuns.isEmpty() && stripLogicalOffset <= columnSet.contentRuns.last().breakOffset)
        return;
    if (columnSet.contentRuns.size() < usedColumnCount())
        columnSet.contentRuns.append({ stripLogicalOffset });
}

// Content of zero block size reports none (RenderMultiColumnSet::recordSpaceShortage).
void ColumnBalancer::recordSpaceShortage(const RenderMultiColumnSet& renderer, LayoutUnit spaceShortage)
{
    auto* columnSet = find(renderer);
    if (columnSet && spaceShortage > 0 && spaceShortage < columnSet->minSpaceShortage)
        columnSet->minSpaceShortage = spaceShortage;
}

void ColumnBalancer::updateMinimumColumnBlockSize(const RenderMultiColumnSet& renderer, LayoutUnit blockSize)
{
    if (auto* columnSet = find(renderer))
        columnSet->minimumColumnBlockSize = std::max(columnSet->minimumColumnBlockSize, blockSize);
}

void ColumnBalancer::updateSpaceShortageForSizeContainment(const RenderMultiColumnSet& renderer, LayoutUnit shortage)
{
    auto* columnSet = find(renderer);
    if (!columnSet)
        return;
    columnSet->spaceShortageForSizeContainment = columnSet->spaceShortageForSizeContainment <= 0 ? shortage : std::min(shortage, columnSet->spaceShortageForSizeContainment);
}

// The block size the multi-column container leaves the columns of a column set, from where the set starts in it, or up to its max-height
// (RenderMultiColumnSet::calculateMaxColumnHeight).
LayoutUnit ColumnBalancer::maxColumnBlockSize(const ColumnSet& columnSet) const
{
    if (auto availableBlockSize = m_multiColumnFlow->columnHeightAvailable())
        return heightAdjustedForSetOffset(columnSet, availableBlockSize);
    auto maxBlockSize = RenderFragmentedFlow::maxLogicalHeight();
    CheckedPtr container = columnSet.renderer->multiColumnBlockFlow();
    CheckedRef containerStyle = container->style();
    if (!containerStyle->logicalMaxHeight().isNone())
        maxBlockSize = std::min(maxBlockSize, container->computeContentLogicalHeight(containerStyle->logicalMaxHeight(), std::nullopt).value_or(maxBlockSize));
    return heightAdjustedForSetOffset(columnSet, maxBlockSize);
}

// What the container leaves of a block size below where the column set starts in its content box, never none, which would take infinitely many
// columns (RenderMultiColumnSet::heightAdjustedForSetOffset).
LayoutUnit ColumnBalancer::heightAdjustedForSetOffset(const ColumnSet& columnSet, LayoutUnit blockSize) const
{
    auto logicalTop = columnSet.logicalTopInContainer.value_or(columnSet.renderer->logicalTop());
    return std::max(blockSize - (logicalTop - m_contentBoxLogicalTop), 1_lu);
}

// No taller than the multi-column container leaves them (RenderMultiColumnSet::setAndConstrainColumnHeight).
void ColumnBalancer::setColumnBlockSize(ColumnSet& columnSet, LayoutUnit blockSize)
{
    columnSet.computedColumnBlockSize = std::min(blockSize, columnSet.maxColumnBlockSize);
    columnSet.availableColumnBlockSize = columnSet.computedColumnBlockSize;
    // The columns of a paginated view that progress in the block direction are as tall as its pages, which may be taller than the view.
    if (!m_multiColumnFlow->progressionIsInline() && columnSet.renderer->parent()->isRenderView()) {
        if (auto pageLength = columnSet.renderer->view().frameView().pagination().pageLength)
            columnSet.computedColumnBlockSize = pageLength;
    }
    columnSet.isColumnBlockSizeComputed = true;
}

// As many columns as the content of the column set takes (RenderMultiColumnSet::columnCount).
unsigned ColumnBalancer::columnCount(const ColumnSet& columnSet) const
{
    auto columnBlockSize = columnSet.computedColumnBlockSize;
    if (columnBlockSize <= 0)
        return 1;
    auto blockSizeInColumns = columnSet.logicalHeightInFlow;
    if (blockSizeInColumns <= 0)
        return 1;
    unsigned count = (blockSizeInColumns / columnBlockSize).floor();
    // The block size may be saturated.
    if (count * columnBlockSize < blockSizeInColumns)
        ++count;
    return count;
}

size_t ColumnBalancer::runWithTallestColumns(const ColumnSet& columnSet) const
{
    size_t indexWithLargestBlockSize = 0;
    auto largestBlockSize = 0_lu;
    auto previousOffset = 0_lu;
    for (size_t index = 0; index < columnSet.contentRuns.size(); ++index) {
        auto& contentRun = columnSet.contentRuns[index];
        auto blockSize = contentRun.columnBlockSize(previousOffset);
        if (largestBlockSize < blockSize) {
            largestBlockSize = blockSize;
            indexWithLargestBlockSize = index;
        }
        previousOffset = contentRun.breakOffset;
    }
    return indexWithLargestBlockSize;
}

// The content runs between the forced breaks get the implicit breaks the used column count leaves room for, each one where the columns are
// tallest (RenderMultiColumnSet::distributeImplicitBreaks).
void ColumnBalancer::distributeImplicitBreaks(ColumnSet& columnSet)
{
    addForcedBreak(columnSet, columnSet.logicalBottomInFlow());
    for (auto breakCount = columnSet.contentRuns.size(); breakCount < usedColumnCount(); ++breakCount)
        ++columnSet.contentRuns[runWithTallestColumns(columnSet)].assumedImplicitBreaks;
}

// The first pass's column block size is the lowest the content runs allow, and each pass after stretches it by the least space shortage until
// the content fits or the columns cannot get taller (RenderMultiColumnSet::calculateBalancedHeight).
LayoutUnit ColumnBalancer::balancedColumnBlockSize(const ColumnSet& columnSet, bool isFirstPass) const
{
    if (isFirstPass) {
        auto index = runWithTallestColumns(columnSet);
        auto startOffset = index ? columnSet.contentRuns[index - 1].breakOffset : columnSet.logicalTopInFlow;
        return std::max(columnSet.contentRuns[index].columnBlockSize(startOffset), columnSet.minimumColumnBlockSize);
    }
    auto sizeContainmentShortage = std::max(0_lu, columnSet.spaceShortageForSizeContainment);
    if (columnCount(columnSet) <= usedColumnCount())
        return columnSet.computedColumnBlockSize + sizeContainmentShortage;
    if (columnSet.contentRuns.size() >= usedColumnCount())
        return columnSet.computedColumnBlockSize + sizeContainmentShortage;
    if (columnSet.computedColumnBlockSize >= columnSet.maxColumnBlockSize)
        return columnSet.computedColumnBlockSize;
    if (columnSet.minSpaceShortage == RenderFragmentedFlow::maxLogicalHeight())
        return columnSet.computedColumnBlockSize + sizeContainmentShortage;
    return columnSet.computedColumnBlockSize + std::max(sizeContainmentShortage, columnSet.minSpaceShortage);
}

// Printing lays the root element out one page at a time, the first one with what is left of it below where the root starts on it, and a
// multi-column flow one column at a time (css-break-3 §2), whose block size comes from the column set of each multi-column line
// (columnBlockSize).
struct Fragmentation {
    Layout::FragmentainerConstraints::Type type;
    std::optional<LayoutUnit> firstFragmentainerBlockSize;
    std::optional<LayoutUnit> fragmentainerBlockSize;
    // The columns of a paginated view, whose break values are those of pages (RenderMultiColumnFlow::shouldCheckColumnBreaks).
    bool breaksLikePages { false };
    // The balancing of the columns of the multi-column flow the block formatting context lays out, which has their block sizes.
    ColumnBalancer* columnBalancer { nullptr };

    Layout::FragmentainerConstraints fragmentainer(Layout::FragmentainerConstraints&& fragmentainer) const
    {
        fragmentainer.breaksLikePages = breaksLikePages;
        return WTF::move(fragmentainer);
    }
};

static std::optional<Fragmentation> fragmentationForRoot(RenderBlockFlow& root, const RenderLayoutState* layoutState)
{
    if (CheckedPtr multiColumnFlow = dynamicDowncast<RenderMultiColumnFlow>(root))
        return Fragmentation { Layout::FragmentainerConstraints::Type::Column, { }, { }, !multiColumnFlow->shouldCheckColumnBreaks() };
    // A root the render tree lays out in a multi-column flow breaks across its columns, and reports what column balancing needs while they have
    // no block size yet (fragmentainerAtStripOffset), which the flow's layout state tells with a page height of its own once they have one
    // (RenderBlockFlow::checkForPaginationLogicalHeightChange), but not in a box that does not break, which takes that page height away
    // (RenderLayoutState::computePaginationInformation).
    if (CheckedPtr multiColumnFlow = dynamicDowncast<RenderMultiColumnFlow>(root.enclosingFragmentedFlow())) {
        if (!layoutState || !layoutState->isPaginated() || (!layoutState->pageLogicalHeight() && static_cast<const RenderFragmentedFlow&>(*multiColumnFlow).isPageLogicalHeightKnown()))
            return { };
        return Fragmentation { Layout::FragmentainerConstraints::Type::Column, { }, { }, !multiColumnFlow->shouldCheckColumnBreaks() };
    }
    auto pageLogicalHeight = layoutState && layoutState->isPaginated() ? layoutState->pageLogicalHeight() : 0_lu;
    if (!pageLogicalHeight)
        return { };
    auto offsetOnFirstPage = intMod(layoutState->pageLogicalOffset(&root, { }), pageLogicalHeight);
    return Fragmentation { Layout::FragmentainerConstraints::Type::Page, pageLogicalHeight - offsetOnFirstPage, pageLogicalHeight };
}

// The fragmentation of an out-of-flow box whose containing block's own layout lays it out, in the layout state of the containing block: the
// columns of the multi-column flow the containing block is in, or the pages, from where the containing block starts on its page, like
// fragmentationForRoot for a root.
static std::optional<Fragmentation> fragmentationForContainingBlock(const RenderBlock& containingBlock, const RenderLayoutState* layoutState)
{
    if (CheckedPtr multiColumnFlow = dynamicDowncast<RenderMultiColumnFlow>(containingBlock.enclosingFragmentedFlow())) {
        if (!layoutState || !layoutState->isPaginated() || (!layoutState->pageLogicalHeight() && static_cast<const RenderFragmentedFlow&>(*multiColumnFlow).isPageLogicalHeightKnown()))
            return { };
        return Fragmentation { Layout::FragmentainerConstraints::Type::Column, { }, { }, !multiColumnFlow->shouldCheckColumnBreaks() };
    }
    auto pageLogicalHeight = layoutState && layoutState->isPaginated() ? layoutState->pageLogicalHeight() : 0_lu;
    if (!pageLogicalHeight)
        return { };
    SUPPRESS_MEMORY_UNSAFE_CAST CheckedRef mutableContainingBlock = const_cast<RenderBlock&>(containingBlock);
    auto offsetOnFirstPage = intMod(layoutState->pageLogicalOffset(mutableContainingBlock.ptr(), { }), pageLogicalHeight);
    return Fragmentation { Layout::FragmentainerConstraints::Type::Page, pageLogicalHeight - offsetOnFirstPage, pageLogicalHeight };
}

// The render tree's layout state has no column block size for the flow (RenderBlockFlow::checkForPaginationLogicalHeightChange); its column
// set does (RenderMultiColumnSet::prepareForLayout), but not yet when balancing lays the content out first. Neither does the multi-column line
// before a column spanner at the start of the flow, which has no column set, nor content. Nor do columns with a block size of 0, where the
// render tree does not break (RenderBlockFlow::pageLogicalHeightForOffset).
static std::optional<LayoutUnit> columnBlockSize(const RenderMultiColumnSet* columnSet)
{
    if (!columnSet || !columnSet->columnHeightComputed() || !columnSet->computedColumnHeight())
        return { };
    return columnSet->computedColumnHeight();
}

// The multi-column flow whose columns are the fragmentainers, the root, or the one the render tree lays the root out in.
static const RenderMultiColumnFlow* columnFlowOf(const RenderBlockFlow& root, const Fragmentation& fragmentation)
{
    if (fragmentation.type != Layout::FragmentainerConstraints::Type::Column)
        return nullptr;
    if (auto* multiColumnFlow = dynamicDowncast<RenderMultiColumnFlow>(root))
        return multiColumnFlow;
    return downcast<RenderMultiColumnFlow>(root.enclosingFragmentedFlow());
}

// The fragmentainer of the root's content that content starting at a block offset in the strip goes into, the one that starts there when one
// does: its block size, none while the columns have none (columnBlockSize), and how far into it the content starts, below other content.
static Layout::FragmentainerConstraints fragmentainerAtStripOffset(const RenderBlockFlow& root, const Fragmentation& fragmentation, LayoutUnit stripLogicalOffset, bool appliesForcedBreaks, bool appliesForcedBreakAfterContent = false)
{
    auto fragmentainer = [&](std::optional<LayoutUnit> blockSize, LayoutUnit offset) {
        return fragmentation.fragmentainer({ blockSize, fragmentation.type, offset, offset > 0, appliesForcedBreaks, appliesForcedBreakAfterContent, stripLogicalOffset - offset });
    };
    if (auto* columnBalancer = fragmentation.columnBalancer) {
        auto columnHeight = columnBalancer->columnBlockSize(columnBalancer->columnSetAtStripOffset(stripLogicalOffset));
        if (!columnHeight)
            return fragmentainer({ }, { });
        return fragmentainer(columnHeight, *columnHeight - columnBalancer->remainingBlockSizeAtStripOffset(stripLogicalOffset));
    }
    if (CheckedPtr<const RenderFragmentedFlow> multiColumnFlow = columnFlowOf(root, fragmentation)) {
        auto columnHeight = columnBlockSize(dynamicDowncast<RenderMultiColumnSet>(multiColumnFlow->fragmentAtBlockOffset(nullptr, stripLogicalOffset)));
        if (!columnHeight)
            return fragmentainer({ }, { });
        return fragmentainer(columnHeight, *columnHeight - multiColumnFlow->pageRemainingLogicalHeightForOffset(stripLogicalOffset, RenderBlockFlow::ExcludePageBoundary));
    }
    auto pageBlockSize = *fragmentation.fragmentainerBlockSize;
    auto offsetInPage = intMod(stripLogicalOffset - *fragmentation.firstFragmentainerBlockSize, pageBlockSize);
    if (offsetInPage < 0)
        offsetInPage += pageBlockSize;
    return fragmentainer(pageBlockSize, offsetInPage);
}

// Each multi-column line of a multi-column flow has a column set of its own, the first one, or the one after the column spanner the line before
// ended at (RenderTreeBuilder::MultiColumn::processPossibleSpannerDescendant).
struct ColumnFragment {
    CheckedPtr<RenderMultiColumnSet> columnSet;
    bool endsWithForcedBreak { false };
    bool endsWithColumnSpanner { false };
    // A column past the last one of its column set, which column balancing does not make room for.
    bool isPastLastColumn { false };
};

// Column balancing picks the next column block size of each column set from the forced breaks in its content, the least space shortage at its
// breaks and its tallest content that cannot break (RenderMultiColumnSet::recalculateColumnHeight). It also gives each column set the part of
// the flow from the column spanner before it to the one after it, the flow itself giving the first one its start and the last one its end
// (RenderMultiColumnFlow::layout).
// The column balancer of the multi-column flow the block formatting context lays out takes them, or else the column sets, for the render tree's
// balancing of a flow it lays out.
static void updateColumnSets(const Vector<Layout::BlockLayoutResult>& columnResults, const Vector<LayoutUnit>& stripLogicalTops, const Vector<ColumnFragment>& columnFragments, ColumnBalancer* columnBalancer)
{
    for (size_t index = 0; index < columnFragments.size(); ++index) {
        auto& columnFragment = columnFragments[index];
        auto& columnResult = columnResults[index];
        auto stripLogicalBottom = stripLogicalTops[index] + columnResult.fragmentainerBlockSize;
        CheckedPtr columnSet = columnFragment.columnSet;
        if (columnFragment.endsWithColumnSpanner) {
            if (columnSet) {
                if (columnBalancer)
                    columnBalancer->setLogicalBottomInFlow(*columnSet, stripLogicalBottom);
                else
                    columnSet->setLogicalBottomInFragmentedFlow(stripLogicalBottom);
            }
            auto nextIndex = index + 1;
            while (columnFragments[nextIndex].isPastLastColumn)
                ++nextIndex;
            if (CheckedPtr nextColumnSet = columnFragments[nextIndex].columnSet) {
                if (columnBalancer)
                    columnBalancer->setLogicalTopInFlow(*nextColumnSet, stripLogicalBottom);
                else
                    nextColumnSet->setLogicalTopInFragmentedFlow(stripLogicalBottom);
            }
        }
        if (!columnSet)
            continue;
        if (columnBalancer) {
            if (!columnBalancer->requiresBalancing(*columnSet))
                continue;
            if (columnFragment.endsWithForcedBreak)
                columnBalancer->addForcedBreak(*columnSet, stripLogicalBottom);
            if (columnResult.spaceShortage)
                columnBalancer->recordSpaceShortage(*columnSet, *columnResult.spaceShortage);
            columnBalancer->updateMinimumColumnBlockSize(*columnSet, columnResult.unbreakableBlockSize);
            continue;
        }
        if (!columnSet->requiresBalancing())
            continue;
        if (columnFragment.endsWithForcedBreak)
            columnSet->addForcedBreak(stripLogicalBottom);
        if (columnResult.spaceShortage)
            columnSet->recordSpaceShortage(*columnResult.spaceShortage);
        columnSet->updateMinimumColumnHeight(columnResult.unbreakableBlockSize);
    }
}

// A box with size containment is monolithic (css-contain-2 §3.2), and column balancing also makes room for the box and its scrollable overflow in
// the column it is in, but not for a float, like the render tree, in the block axis of the columns, the root's, also for a box with a writing mode
// of its own. The render tree measures the room an in-flow box needs from where the box is before a break moves it to the next column, where it
// ends up here, which balances the columns more equally (css-multicol-1 §7.1).
static void updateSpaceShortageForSizeContainment(RenderFragmentedFlow& multiColumnFlow, const Layout::BlockLayoutResult& result, ColumnBalancer* columnBalancer)
{
    for (auto& box : result.boxes) {
        CheckedRef renderer = box.renderer;
        // Not one in the columns of a multi-column flow in the content, which that flow balances.
        if (!renderer->shouldApplySizeContainment() || renderer->isFloating() || renderer->enclosingFragmentedFlow() != &multiColumnFlow)
            continue;
        // Also when its containing block is an inline box, which places it from the inline box's first fragment.
        auto stripLogicalTop = renderer->offsetFromLogicalTopOfFirstPage();
        // In the block axis of the columns, from the block-start edge of the box, where the overflow, physical once out of the box's own
        // writing mode, ends on its other side in a flipped block flow direction.
        auto overflow = renderer->layoutOverflowRect();
        renderer->blockStartRelativeToPhysical(overflow);
        auto writingMode = multiColumnFlow.writingMode();
        auto borderBoxSize = renderer->borderBoxSize();
        auto boxBlockSize = writingMode.isHorizontal() ? borderBoxSize.height() : borderBoxSize.width();
        auto overflowBlockStart = writingMode.isHorizontal() ? overflow.y() : overflow.x();
        auto overflowBlockEnd = writingMode.isBlockFlipped() ? boxBlockSize - overflowBlockStart : (writingMode.isHorizontal() ? overflow.maxY() : overflow.maxX());
        auto blockSize = std::max(boxBlockSize, overflowBlockEnd);
        if (columnBalancer) {
            auto shortage = blockSize - columnBalancer->remainingBlockSizeAtStripOffset(stripLogicalTop);
            if (CheckedPtr columnSet = columnBalancer->columnSetAtStripOffset(stripLogicalTop); columnSet && shortage > 0)
                columnBalancer->updateSpaceShortageForSizeContainment(*columnSet, shortage);
            continue;
        }
        auto shortage = blockSize - multiColumnFlow.pageRemainingLogicalHeightForOffset(stripLogicalTop, RenderBlockFlow::ExcludePageBoundary);
        if (shortage > 0)
            multiColumnFlow.updateSpaceShortageForSizeContainment(nullptr, stripLogicalTop, shortage);
    }
}

// A line grid around a box that continues from the fragmentainer before has its rows start again at the top of this one, below the block-start
// border and padding of the box that establishes it, like the render tree snaps the first line after a break (computeFirstLineSnapAdjustment),
// but not one around the multi-column flow the box is in (BlockFormattingContext::lineGridForInlineContent).
static Layout::RootLineGrid lineGridAfterBreak(const Layout::RootLineGrid& lineGrid, LayoutUnit fragmentStripLogicalTop, const RenderBlockFlow& box)
{
    auto fragmentLineGrid = lineGrid;
    if (fragmentLineGrid.lineGrid && fragmentLineGrid.lineGrid->outsideRoot && !Layout::BlockFormattingContext::isAroundFragmentedFlow(fragmentLineGrid.lineGrid->blockContainer, box))
        fragmentLineGrid.lineGrid->outsideRoot->borderBoxOffset.setHeight(0_lu);
    fragmentLineGrid.borderBoxOffsetInLayoutState.expand(0_lu, fragmentStripLogicalTop);
    return fragmentLineGrid;
}

// The line-clamp budget goes on in the next fragmentainer with what the content of the fragmentainers before left of it.
static void continueLineClamp(Layout::BlockLayoutState& blockLayoutState, const Layout::BlockLayoutState& blockLayoutStateBefore)
{
    blockLayoutState.setLineClamp(blockLayoutStateBefore.lineClamp());
    blockLayoutState.setClampAfterBox(blockLayoutStateBefore.clampAfterBox());
}

// The content of a multi-column flow, one column at a time (css-break-3 §2): each multi-column line in the columns of its column set
// (columnBlockSize), from the start of the flow or the column spanner before it to the next spanner, and the content overflowing block
// containers with a block size of their own in the line in columns of its column set past its last one, from where the last one ends, before
// the line after the spanner.
struct MultiColumnFlowColumns {
    Vector<Layout::BlockLayoutResult> results;
    Vector<LayoutUnit> stripLogicalTops;
    Vector<ColumnFragment> columnFragments;
    bool hasFloats { false };
};

static MultiColumnFlowColumns layoutColumnsOfMultiColumnFlow(const RenderMultiColumnFlow& multiColumnFlow, const Fragmentation& fragmentation, BlockIntegrationUtils& integrationUtils, const Layout::BlockLayoutState& initialBlockLayoutState, Layout::BlockLayoutState& blockLayoutState, const Layout::ConstraintsForBlockContent& constraints, const Layout::BoxGeometry& geometry, const Layout::RootLineGrid& lineGrid, bool appliesForcedBreaks, bool keepsContentAtStart)
{
    auto columns = MultiColumnFlowColumns { };
    // The outside marker of a multi-column list item goes against the first formatted line in its columns (RenderListItem::placeOutsideMarker).
    // The layout context lists the list item while its content is laid out; only that list is written.
    auto listItemsWithOutsideMarker = Vector<CheckedRef<RenderListItem>> { };
    CheckedRef layoutContext = multiColumnFlow.view().frameView().layoutContext();
    if (CheckedPtr listItem = dynamicDowncast<RenderListItem>(multiColumnFlow.multiColumnBlockFlow()); listItem && listItem->outsideMarker()) {
        if (!layoutContext->listItemsWithOutsideMarker().containsIf([&](auto& item) { return item.get() == listItem.get(); }))
            listItemsWithOutsideMarker.append(*listItem);
    }
    auto listItemsWithOutsideMarkerScope = ListItemOutsideMarkerScope { layoutContext, listItemsWithOutsideMarker };
    CheckedPtr columnSet = dynamicDowncast<RenderMultiColumnSet>(multiColumnFlow.firstColumnSetOrSpanner());
    auto breakToken = std::optional<Layout::BlockBreakToken> { };
    auto nextStripLogicalTop = 0_lu;
    blockLayoutState = initialBlockLayoutState;
    do {
        columns.stripLogicalTops.append(nextStripLogicalTop);
        auto columnBlockLayoutState = initialBlockLayoutState;
        continueLineClamp(columnBlockLayoutState, blockLayoutState);
        auto blockSize = fragmentation.columnBalancer ? fragmentation.columnBalancer->columnBlockSize(columnSet.get()) : columnBlockSize(columnSet.get());
        auto fragmentainer = fragmentation.fragmentainer({ blockSize, fragmentation.type, 0_lu, false, appliesForcedBreaks, false, columns.stripLogicalTops.last(), keepsContentAtStart && columns.results.isEmpty() });
        auto result = Layout::BlockFormattingContext { multiColumnFlow, integrationUtils, columnBlockLayoutState }.layout(constraints, geometry, columns.results.isEmpty() ? lineGrid : lineGridAfterBreak(lineGrid, columns.stripLogicalTops.last(), multiColumnFlow), fragmentainer, breakToken ? &*breakToken : nullptr);
        columns.hasFloats |= !!columnBlockLayoutState.placedFloats();
        continueLineClamp(blockLayoutState, columnBlockLayoutState);
        breakToken = std::exchange(result.breakToken, std::nullopt);
        nextStripLogicalTop = columns.stripLogicalTops.last() + result.fragmentainerBlockSize;
        columns.results.append(WTF::move(result));
        CheckedPtr columnSpannerPlaceholder = breakToken ? downcast<RenderMultiColumnSpannerPlaceholder>(breakToken->columnSpannerPlaceholder) : nullptr;
        columns.columnFragments.append({ columnSet, breakToken && breakToken->isForced, !!columnSpannerPlaceholder });
        if (auto parallelFlowsBreakToken = breakToken ? std::exchange(breakToken->parallelFlowsPastLastColumn, nullptr) : nullptr) {
            auto columnBreakToken = std::optional { WTF::move(*parallelFlowsBreakToken) };
            auto stripLogicalTop = columns.stripLogicalTops.last() + *blockSize;
            while (columnBreakToken) {
                auto pastLastColumnBlockLayoutState = initialBlockLayoutState;
                continueLineClamp(pastLastColumnBlockLayoutState, blockLayoutState);
                auto pastLastColumnFragmentainer = fragmentation.fragmentainer({ blockSize, fragmentation.type, { }, false, appliesForcedBreaks, false, stripLogicalTop });
                auto pastLastColumnResult = Layout::BlockFormattingContext { multiColumnFlow, integrationUtils, pastLastColumnBlockLayoutState }.layout(constraints, geometry, lineGrid, pastLastColumnFragmentainer, &*columnBreakToken);
                columns.hasFloats |= !!pastLastColumnBlockLayoutState.placedFloats();
                continueLineClamp(blockLayoutState, pastLastColumnBlockLayoutState);
                columnBreakToken = std::exchange(pastLastColumnResult.breakToken, std::nullopt);
                columns.stripLogicalTops.append(stripLogicalTop);
                stripLogicalTop += pastLastColumnResult.fragmentainerBlockSize;
                columns.results.append(WTF::move(pastLastColumnResult));
                columns.columnFragments.append({ nullptr, false, false, true });
            }
        }
        if (columnSpannerPlaceholder)
            columnSet = dynamicDowncast<RenderMultiColumnSet>(columnSpannerPlaceholder->spanner()->nextSiblingBox());
    } while (breakToken);
    return columns;
}

// The content of a box that is a flow of its own in the root's content, that of an out-of-flow box or of a block formatting context root with a
// block size of its own (css-break-3 §2.1), one fragmentainer of the root at a time from where the box starts in the strip, merged into the
// strip like the root's content (BlockLayout::layout). Column balancing makes room for it too, but for its forced breaks, which the box adds
// again each time it is laid out.
static Layout::BlockLayoutResult layoutAcrossFragmentainers(const RenderBlockFlow& fragmentationRoot, const Fragmentation& fragmentation, BlockIntegrationUtils& integrationUtils, const RenderBlockFlow& box, const Layout::BlockLayoutState& initialBlockLayoutState, const Layout::ConstraintsForBlockContent& constraints, const Layout::BoxGeometry& geometry, const Layout::RootLineGrid& lineGrid, LayoutUnit borderBoxStripLogicalTop, bool appliesForcedBreaks, bool appliesForcedBreakAfterContent = false, bool keepsContentAtStart = false, Layout::BlockLayoutState* lastBlockLayoutState = nullptr)
{
    auto blockLayoutStateBefore = initialBlockLayoutState;
    auto fragmentResults = Vector<Layout::BlockLayoutResult> { };
    auto fragmentStripLogicalTops = Vector<LayoutUnit> { };
    CheckedPtr<const RenderFragmentedFlow> multiColumnFlow = columnFlowOf(fragmentationRoot, fragmentation);
    auto columnFragments = Vector<ColumnFragment> { };
    auto columnStripLogicalTops = Vector<LayoutUnit> { };
    auto breakToken = std::optional<Layout::BlockBreakToken> { };
    do {
        fragmentStripLogicalTops.append(fragmentResults.isEmpty() ? 0_lu : fragmentStripLogicalTops.last() + fragmentResults.last().fragmentainerBlockSize);
        auto stripLogicalTop = borderBoxStripLogicalTop + fragmentStripLogicalTops.last();
        auto fragmentBlockLayoutState = initialBlockLayoutState;
        continueLineClamp(fragmentBlockLayoutState, blockLayoutStateBefore);
        auto fragmentainer = fragmentainerAtStripOffset(fragmentationRoot, fragmentation, stripLogicalTop, appliesForcedBreaks, appliesForcedBreakAfterContent);
        if (keepsContentAtStart && fragmentResults.isEmpty()) {
            fragmentainer.hasContentBefore = false;
            fragmentainer.keepsContentAtStart = true;
        }
        auto fragmentResult = Layout::BlockFormattingContext { box, integrationUtils, fragmentBlockLayoutState }.layout(constraints, geometry, fragmentResults.isEmpty() ? lineGrid : lineGridAfterBreak(lineGrid, fragmentStripLogicalTops.last(), box), fragmentainer, breakToken ? &*breakToken : nullptr);
        breakToken = std::exchange(fragmentResult.breakToken, std::nullopt);
        fragmentResults.append(WTF::move(fragmentResult));
        blockLayoutStateBefore = WTF::move(fragmentBlockLayoutState);
        if (multiColumnFlow) {
            auto* columnBalancer = fragmentation.columnBalancer;
            columnFragments.append({ columnBalancer ? columnBalancer->columnSetAtStripOffset(stripLogicalTop) : dynamicDowncast<RenderMultiColumnSet>(multiColumnFlow->fragmentAtBlockOffset(nullptr, stripLogicalTop)) });
            columnStripLogicalTops.append(stripLogicalTop);
        }
    } while (breakToken);
    updateColumnSets(fragmentResults, columnStripLogicalTops, columnFragments, fragmentation.columnBalancer);
    if (lastBlockLayoutState)
        continueLineClamp(*lastBlockLayoutState, blockLayoutStateBefore);
    if (fragmentResults.size() == 1)
        return WTF::move(fragmentResults[0]);
    // None of the content fit in the first fragmentainer, below the content before the box there, which the box may go to the next one with.
    auto result = mergeFragments(box, fragmentResults, fragmentStripLogicalTops, borderBoxStripLogicalTop);
    result.isBreakBeforeContent = fragmentResults[0].isBreakBeforeContent;
    return result;
}

// A multi-column container lays out its multi-column flow before its content, the column sets and column spanners, at the start of its content
// box (RenderBlockFlow::layoutExcludedChildren), the column sets dropping the column block size balancing gave them before when it is first laid
// out (RenderMultiColumnSet::prepareForLayout). Whether it was laid out, which column balancing then makes room for.
// The multi-column flow is the content of the multi-column container, broken into its columns: a block formatting context root whose inline
// size is the column width (RenderMultiColumnFlow::initialLogicalWidth) and whose block size is that of its content
// (RenderMultiColumnFlow::computeLogicalHeight). What RenderBlockFlow::layoutBlock does for the flow around its content, which the column
// sets break into columns from where the flow's own layout state paginates (RenderLayoutState::computePaginationInformation).
void BlockLayout::layoutMultiColumnFlowContent(RenderMultiColumnFlow& multiColumnFlow, RelayoutChildren relayoutChildren, ColumnBalancer& columnBalancer)
{
    auto repainter = LayoutRepainter { multiColumnFlow };
    auto previousHeight = multiColumnFlow.logicalHeight();
    // The column width, which also tells each column set the flow's width in it (RenderFragmentedFlow::updateLogicalWidth).
    if (multiColumnFlow.recomputeLogicalWidth())
        relayoutChildren = RelayoutChildren::Yes;
    // The page logical height its layout state paginates with is only whether the column block size is known, and whether it changed
    // (RenderBlockFlow::checkForPaginationLogicalHeightChange), which the boxes the render tree lays out in the columns read.
    auto pageLogicalHeight = LayoutUnit { };
    auto pageLogicalHeightChanged = false;
    multiColumnFlow.checkForPaginationLogicalHeightChange(relayoutChildren, pageLogicalHeight, pageLogicalHeightChanged);
    {
        auto statePusher = LayoutStateMaintainer { multiColumnFlow, multiColumnFlow.locationOffset(), multiColumnFlow.isTransformed() || multiColumnFlow.hasReflection() || multiColumnFlow.writingMode().isBlockFlipped(), pageLogicalHeight, pageLogicalHeightChanged };
        multiColumnFlow.preparePaginationBeforeBlockLayout(relayoutChildren);
        auto repaintLogicalTop = LayoutUnit { };
        auto repaintLogicalBottom = LayoutUnit { };
        auto blockLayout = BlockLayout { multiColumnFlow, &columnBalancer };
        blockLayout.layout(relayoutChildren, repaintLogicalTop, repaintLogicalBottom);
        // Its overflow, from its content area, which ends where its content does.
        auto contentArea = multiColumnFlow.blockStartRelativeContentBoxRect();
        if (multiColumnFlow.writingMode().isHorizontal())
            contentArea.shiftMaxYEdgeTo(multiColumnFlow.paddingBoxLogicalBottom() - multiColumnFlow.paddingAfter());
        else
            contentArea.shiftMaxXEdgeTo(multiColumnFlow.paddingBoxLogicalBottom() - multiColumnFlow.paddingAfter());
        multiColumnFlow.updateInFlowDescendantTransformsAfterLayout();
        multiColumnFlow.computeInFlowOverflow(contentArea, multiColumnFlow.writingMode().isHorizontal() ? RenderBox::ComputeOverflowOptions::MarginsExtendContentAreaX : RenderBox::ComputeOverflowOptions::MarginsExtendContentAreaY);
        blockLayout.layoutOutOfFlowBoxes(multiColumnFlow, previousHeight != multiColumnFlow.logicalHeight() ? RelayoutChildren::Yes : relayoutChildren);
    }
    multiColumnFlow.updateLayerTransform();
    repainter.repaintAfterLayout();
    multiColumnFlow.clearNeedsLayout();
}

// Whether the flow was laid out, and whether the block formatting context did, which balances its columns.
struct MultiColumnFlowLayout {
    bool wasLaidOut { false };
    bool balancesColumns { false };
};

static MultiColumnFlowLayout layoutMultiColumnFlow(RenderBlockFlow& container, RenderMultiColumnFlow& multiColumnFlow, RelayoutChildren relayoutChildren, bool isFirstLayout, ColumnBalancer& columnBalancer)
{
    auto constraints = constraintsForBlockContent(container, relayoutChildren);
    multiColumnFlow.setLogicalTop(constraints.logicalTop());
    if (relayoutChildren == RelayoutChildren::Yes)
        multiColumnFlow.setChildNeedsLayout(MarkingBehavior::OnlyThis);
    auto flowLayout = MultiColumnFlowLayout { multiColumnFlow.needsLayout() };
    if (flowLayout.wasLaidOut) {
        for (CheckedPtr columnSet = multiColumnFlow.firstMultiColumnSet(); columnSet; columnSet = columnSet->nextSiblingMultiColumnSet())
            columnSet->prepareForLayout(isFirstLayout);
        multiColumnFlow.invalidateFragments(MarkingBehavior::OnlyThis);
        multiColumnFlow.beginContentLayout();
        columnBalancer.beginPass(isFirstLayout);
        BlockLayout::layoutMultiColumnFlowContent(multiColumnFlow, relayoutChildren, columnBalancer);
        auto overflow = multiColumnFlow.layoutOverflowRect();
        columnBalancer.endPass(multiColumnFlow.isHorizontalWritingMode() ? overflow.maxY() : overflow.maxX());
        multiColumnFlow.endContentLayout();
        flowLayout.balancesColumns = true;
    }
    // Its inline size is that of a column, from the inline start of the content box.
    auto inlineStart = constraints.horizontal().logicalLeft;
    multiColumnFlow.setLogicalLeft(container.writingMode().isLogicalLeftInlineStart() ? inlineStart : container.logicalWidth() - inlineStart - multiColumnFlow.logicalWidth());
    return flowLayout;
}

// The column count and width of a multi-column container from the inline size of its content box (css-multicol-1 §3.4), which a percentage
// column gap resolves against.
static std::pair<unsigned, LayoutUnit> columnCountAndWidth(const RenderBlockFlow& container, LayoutUnit contentBoxInlineSize)
{
    CheckedRef style = container.style();
    // A paginated view has one column, as wide as its pages when they progress in the inline direction.
    if (is<RenderView>(container)) {
        if (auto pageLength = container.view().frameView().pagination().pageLength; pageLength && style->hasInlineColumnAxis())
            return { 1, LayoutUnit { pageLength } };
        return { 1, contentBoxInlineSize };
    }
    if (container.document().paginated() || (style->columnCount().isAuto() && style->columnWidth().isAuto()) || !style->hasInlineColumnAxis())
        return { 1, contentBoxInlineSize };
    auto columnGap = style->columnGap().isNormal() ? LayoutUnit(style->fontDescription().usedSize()) : Style::evaluate<LayoutUnit>(style->columnGap(), contentBoxInlineSize, style->usedZoomForLength());
    auto columnWidth = std::max(1_lu, Style::evaluate<LayoutUnit>(style->columnWidth().tryLength().value_or(0_css_px), style->usedZoomForLength()));
    auto columnCount = std::max<unsigned>(1, style->columnCount().tryValue().value_or(1).value);
    if (style->columnWidth().isAuto())
        return { columnCount, std::max(0_lu, (contentBoxInlineSize - (columnCount - 1) * columnGap) / columnCount) };
    auto columnCountThatFits = ((contentBoxInlineSize + columnGap) / (columnWidth + columnGap)).toUnsigned();
    auto usedColumnCount = style->columnCount().isAuto() ? std::max<unsigned>(1, columnCountThatFits) : std::max<unsigned>(std::min(columnCount, columnCountThatFits), 1);
    return { usedColumnCount, ((contentBoxInlineSize + columnGap) / usedColumnCount) - columnGap };
}

// The column count and width of a multi-column container a formatting context of another kind lays out, from the inline size of its content
// box, and the block size its columns have from its definite block size (RenderBlockFlow::checkForPaginationLogicalHeightChange). Whether
// either changed, which lays its content out again.
bool BlockLayout::updateColumnSizes(RenderBlockFlow& container, LayoutUnit columnHeightAvailable)
{
    CheckedPtr multiColumnFlow = container.multiColumnFlow();
    if (!multiColumnFlow)
        return false;
    auto [columnCount, columnWidth] = columnCountAndWidth(container, container.contentBoxLogicalWidth());
    auto changed = multiColumnFlow->columnWidth() != columnWidth || multiColumnFlow->columnHeightAvailable() != columnHeightAvailable;
    container.setComputedColumnCountAndWidth(columnCount, columnWidth);
    multiColumnFlow->setColumnHeightAvailable(columnHeightAvailable);
    return changed;
}

// Where each box of a layout of the content of a multi-column flow is in the strip of columns, and how far its content goes in the block axis
// of the columns, before the commit gives it its overflow (RenderBlock::computeOverflow): its border box, the content the block formatting
// context laid out in it, which may overflow it, and the scrollable overflow the render tree gave a box it laid out, but not the content of a
// box in another writing mode, whose block axis is not that of the columns. A box that clips its overflow takes only its border box into that
// of its containing block (RenderBox::layoutOverflowRectForPropagation). The layout of an out-of-flow box in the flow has the box after its
// content, from where its containing block is in the strip.
struct MultiColumnFlowContentExtent {
    LayoutUnit stripLogicalTop;
    LayoutUnit contentBlockEnd;
};

static Vector<MultiColumnFlowContentExtent> multiColumnFlowContentExtents(const RenderMultiColumnFlow& multiColumnFlow, const Layout::BlockLayoutResult& result, bool startsBalancing, std::optional<std::pair<const RenderBox*, LayoutUnit>> outOfFlowContainingBlockStripLogicalTop = { })
{
    auto containingBlockOf = [&](const RenderBox& box) -> const RenderBox* {
        if (box.isOutOfFlowPositioned() || box.parent()->isInlineBox())
            return box.containingBlock();
        return dynamicDowncast<RenderBox>(*box.parent());
    };
    auto writingMode = multiColumnFlow.writingMode();
    auto extents = Vector<MultiColumnFlowContentExtent>(result.boxes.size());
    auto stripLogicalTops = HashMap<const RenderBox*, LayoutUnit> { };
    if (outOfFlowContainingBlockStripLogicalTop)
        stripLogicalTops.set(outOfFlowContainingBlockStripLogicalTop->first, outOfFlowContainingBlockStripLogicalTop->second);
    // The content of a box orthogonal to the columns goes along its inline axis, the block axis of the columns: where each box in it starts
    // in that axis, from the logical left of the border box of the box orthogonal to the columns.
    auto isOrthogonalToColumns = [&](const RenderBox& box) {
        return box.writingMode().isOrthogonal(writingMode);
    };
    auto inlineStartsInOrthogonalBox = HashMap<const RenderBox*, LayoutUnit> { };
    for (auto boxIndex = result.boxes.size(); boxIndex--;) {
        auto& box = result.boxes[boxIndex];
        CheckedPtr containingBlock = containingBlockOf(box.renderer);
        auto containingBlockStripLogicalTop = containingBlock == &multiColumnFlow ? 0_lu : stripLogicalTops.getOptional(containingBlock.get()).value_or(0_lu);
        extents[boxIndex].stripLogicalTop = containingBlockStripLogicalTop + Layout::BoxGeometry::borderBoxTop(box.geometry);
        stripLogicalTops.set(box.renderer.ptr(), extents[boxIndex].stripLogicalTop);
        if (containingBlock && containingBlock != &multiColumnFlow && isOrthogonalToColumns(*containingBlock) && box.renderer->writingMode() == containingBlock->writingMode()) {
            auto containingBlockInlineStart = inlineStartsInOrthogonalBox.getOptional(containingBlock.get()).value_or(0_lu);
            inlineStartsInOrthogonalBox.set(box.renderer.ptr(), containingBlockInlineStart + Layout::BoxGeometry::borderBoxLeft(box.geometry));
        }
    }
    // How far the lines of a block container in a box orthogonal to the columns, or of that box, go along its inline axis, from the block-start
    // side of its border box in the columns, like their scrollable overflow in that of the box (LineLayout::collectOverflow). Only where balancing
    // starts from, like the render tree, whose later passes do not stretch the columns for them.
    auto linesInlineEnd = [&](const RenderBox& box) -> std::optional<LayoutUnit> {
        if (!startsBalancing)
            return { };
        CheckedPtr blockContainer = dynamicDowncast<RenderBlockFlow>(box);
        CheckedPtr lineLayout = blockContainer && blockContainer->childrenInline() ? blockContainer->inlineLayout() : nullptr;
        if (!lineLayout || !lineLayout->hasContent())
            return { };
        auto overflow = lineLayout->scrollableOverflow();
        return LayoutUnit::fromFloatCeil(writingMode.isHorizontal() ? overflow.maxY() : overflow.maxX());
    };
    // The descendants of a box come before it. Not the content of a multi-column flow in it, which is in the columns of that flow.
    auto descendantsBlockEnds = HashMap<const RenderBox*, LayoutUnit> { };
    // How far the content of a box orthogonal to the columns goes along its inline axis, from its logical left, past which the content of a box
    // in it that clips its overflow does not go.
    auto inlineEndsInOrthogonalBox = HashMap<const RenderBox*, LayoutUnit> { };
    for (size_t boxIndex = 0; boxIndex < result.boxes.size(); ++boxIndex) {
        auto& box = result.boxes[boxIndex];
        CheckedRef renderer = box.renderer;
        if (renderer->enclosingFragmentedFlow() != &multiColumnFlow) {
            extents[boxIndex].contentBlockEnd = extents[boxIndex].stripLogicalTop;
            continue;
        }
        if (auto inlineStart = inlineStartsInOrthogonalBox.getOptional(renderer.ptr())) {
            auto inlineEnd = *inlineStart + box.geometry.borderBoxWidth();
            if (!renderer->hasNonVisibleOverflow()) {
                if (auto descendantsInlineEnd = inlineEndsInOrthogonalBox.getOptional(renderer.ptr()))
                    inlineEnd = std::max(inlineEnd, *descendantsInlineEnd);
                if (auto lineEnd = linesInlineEnd(renderer))
                    inlineEnd = std::max(inlineEnd, *inlineStart + *lineEnd);
            }
            CheckedPtr containingBlock = containingBlockOf(renderer);
            auto addResult = inlineEndsInOrthogonalBox.add(containingBlock.get(), inlineEnd);
            if (!addResult.isNewEntry)
                addResult.iterator->value = std::max(addResult.iterator->value, inlineEnd);
        }
        auto stripLogicalTop = extents[boxIndex].stripLogicalTop;
        auto borderBoxBlockEnd = stripLogicalTop + box.geometry.borderBoxHeight();
        extents[boxIndex].contentBlockEnd = [&] {
            if (box.isLaidOutThroughRenderTree) {
                auto overflow = renderer->layoutOverflowRect();
                renderer->blockStartRelativeToPhysical(overflow);
                auto overflowBlockStart = writingMode.isHorizontal() ? overflow.y() : overflow.x();
                return std::max(borderBoxBlockEnd, stripLogicalTop + (writingMode.isBlockFlipped() ? box.geometry.borderBoxHeight() - overflowBlockStart : (writingMode.isHorizontal() ? overflow.maxY() : overflow.maxX())));
            }
            // One orthogonal to the columns, from its logical left, the block-start side of its border box in the columns unless they flip it.
            if (isOrthogonalToColumns(renderer) && !writingMode.isBlockFlipped() && !renderer->hasNonVisibleOverflow()) {
                auto inlineEnd = inlineEndsInOrthogonalBox.getOptional(renderer.ptr());
                if (auto lineEnd = linesInlineEnd(renderer))
                    inlineEnd = std::max(inlineEnd.value_or(*lineEnd), *lineEnd);
                if (inlineEnd)
                    return std::max(borderBoxBlockEnd, stripLogicalTop + *inlineEnd);
            }
            if (renderer->writingMode() != writingMode)
                return borderBoxBlockEnd;
            auto blockEnd = std::max(borderBoxBlockEnd, stripLogicalTop + box.geometry.borderBefore() + box.geometry.paddingBefore() + box.intrinsicContentBlockSize);
            if (auto descendantsBlockEnd = descendantsBlockEnds.getOptional(renderer.ptr()))
                blockEnd = std::max(blockEnd, *descendantsBlockEnd);
            return blockEnd;
        }();
        CheckedPtr containingBlock = containingBlockOf(renderer);
        if (!containingBlock || containingBlock == &multiColumnFlow)
            continue;
        auto propagatedBlockEnd = renderer->hasNonVisibleOverflow() ? borderBoxBlockEnd : extents[boxIndex].contentBlockEnd;
        auto addResult = descendantsBlockEnds.add(containingBlock.get(), propagatedBlockEnd);
        if (!addResult.isNewEntry)
            addResult.iterator->value = std::max(addResult.iterator->value, propagatedBlockEnd);
    }
    return extents;
}

// Where the scrollable overflow of a multi-column flow ends, from its content in the strip of columns.
static LayoutUnit overflowBlockEndOfMultiColumnFlowContent(const RenderMultiColumnFlow& multiColumnFlow, const Layout::BlockLayoutResult& result, const Vector<MultiColumnFlowContentExtent>& extents)
{
    auto blockEnd = result.intrinsicContentBlockSize;
    for (size_t boxIndex = 0; boxIndex < result.boxes.size(); ++boxIndex) {
        auto& box = result.boxes[boxIndex];
        auto isInFlow = box.renderer->parent() == &multiColumnFlow || (box.renderer->parent()->isInlineBox() && box.renderer->containingBlock() == &multiColumnFlow);
        if (!isInFlow)
            continue;
        blockEnd = std::max(blockEnd, box.renderer->hasNonVisibleOverflow() ? extents[boxIndex].stripLogicalTop + box.geometry.borderBoxHeight() : extents[boxIndex].contentBlockEnd);
    }
    return blockEnd;
}

// Like updateSpaceShortageForSizeContainment, from a layout of the content of a multi-column flow that is not committed yet, with the block size
// and overflow of a box in the block axis of the columns, also of one orthogonal to them, unlike the render tree, which takes them in the box's
// own block axis then.
static void updateSpaceShortageForSizeContainment(const Layout::BlockLayoutResult& result, const Vector<MultiColumnFlowContentExtent>& extents, ColumnBalancer& columnBalancer)
{
    for (size_t boxIndex = 0; boxIndex < result.boxes.size(); ++boxIndex) {
        auto& box = result.boxes[boxIndex];
        if (!box.renderer->shouldApplySizeContainment() || box.renderer->isFloating() || box.renderer->enclosingFragmentedFlow() != &columnBalancer.multiColumnFlow())
            continue;
        auto stripLogicalTop = extents[boxIndex].stripLogicalTop;
        auto blockSize = std::max(box.geometry.borderBoxHeight(), extents[boxIndex].contentBlockEnd - stripLogicalTop);
        auto shortage = blockSize - columnBalancer.remainingBlockSizeAtStripOffset(stripLogicalTop);
        if (CheckedPtr columnSet = columnBalancer.columnSetAtStripOffset(stripLogicalTop); columnSet && shortage > 0)
            columnBalancer.updateSpaceShortageForSizeContainment(*columnSet, shortage);
    }
}

// The containing block a positioned inline box forms (css-position-3 §2.1): from the start of the padding box of its first fragment to the end
// of the padding box of its last one in the inline axis, which is the left one of the last line in right-to-left, and the padding box of the
// bounding box of its fragments in the block axis (RenderBox::containingBlockRangeForPositioned, PositionedLayoutConstraints::fixupLogicalLeftPosition),
// from where the block container whose inline content it is in is in the containing block, from its logical left and top.
static Layout::OutOfFlowContainingBlock inlineBoxContainingBlock(const RenderBoxModelObject& inlineBox, WritingMode writingMode, LayoutUnit containingBlockLogicalWidth, LayoutSize inlineContentRootOffset)
{
    CheckedRef inlineContentRoot = *inlineBox.containingBlock();
    auto firstFragment = inlineBox.firstFragmentBorderBoxRect();
    if (writingMode.isBlockFlipped())
        inlineContentRoot->physicalToBlockStartRelative(firstFragment);
    auto firstFragmentLogicalTopLeft = writingMode.isHorizontal() ? firstFragment.location() : firstFragment.location().transposedPoint();
    auto leftFragmentLogicalLeft = firstFragmentLogicalTopLeft.x();
    if (!writingMode.isLogicalLeftInlineStart()) {
        if (auto fragment = InlineIterator::lineLeftmostInlineBoxFor(inlineBox)) {
            auto firstFragmentLeft = fragment->logicalLeftIgnoringInlineDirection();
            while (auto next = std::ranges::next(fragment))
                fragment = next;
            // From the first fragment, by the distance to the last one, which the render tree rounds down with the position of the box in it.
            leftFragmentLogicalLeft += LayoutUnit::fromFloatFloor(fragment->logicalLeftIgnoringInlineDirection() - firstFragmentLeft);
        }
    }
    auto inlineSize = inlineBox.paddingBoxLogicalWidth();
    auto logicalLeft = inlineContentRootOffset.width() + leftFragmentLogicalLeft + inlineBox.borderLogicalLeft();
    auto inlineStart = writingMode.isLogicalLeftInlineStart() ? logicalLeft : containingBlockLogicalWidth - logicalLeft - inlineSize;
    auto blockStart = inlineContentRootOffset.height() + firstFragmentLogicalTopLeft.y() + inlineBox.borderBefore();
    return Layout::OutOfFlowContainingBlock { writingMode, false, inlineStart, blockStart, inlineSize, inlineBox.paddingBoxLogicalHeight() };
}

static void setInlineStaticPositionRectangle(Layout::OutOfFlowGeometry::StaticPosition&, const RenderBox& outOfFlowBox, const Layout::OutOfFlowContainingBlock&, std::optional<LayoutUnit> parentContentBoxInlineSize);
static bool startsAtEnd(WritingMode staticPositionWritingMode, FlowDirection containingBlockDirection);
static std::pair<Layout::OutOfFlowGeometry::StaticPosition::Alignment, Layout::OutOfFlowGeometry::StaticPosition::Alignment> flexStaticPositionAlignments(const RenderFlexibleBox&, const RenderBox& outOfFlowBox);
static std::optional<Layout::OutOfFlowGeometry::StaticPosition::Alignment> gridStaticPositionBlockAlignment(const RenderGrid&, const RenderBox& outOfFlowBox, const RenderBlock& containingBlock);
static std::optional<Layout::OutOfFlowGeometry::DefaultAnchor> defaultAnchor(const RenderBox& outOfFlowBox, const RenderBlock& containingBlock);

// An out-of-flow box whose containing block is in the multi-column flow of columns that balancing gives their block size, which out-of-flow
// boxes take part in (css-multicol-1 §2), and which each balancing pass lays out from the layout of the flow's content it has
// (BlockLayout::layoutMultiColumnContainerContent, layoutOutOfFlowBoxesForColumnBalancing): any box, a block container, a list item, a table,
// a flex or a grid container, a form control or a replaced element, anchor-positioned ones too, whose out-of-flow boxes are such boxes too,
// whose containing block is a block container in the block direction of the flow, a float or an inline-block too, such a box, or an inline box
// in one or in the flow, and whose static position goes to it through the boxes it is in, in any writing mode, with their relative offsets:
// the block containers, floats and inline-blocks whose geometry in the layout of the flow's content gives where they are, the content of the
// boxes their own formatting context lays out in it, and the flows of multi-column containers in it.
static bool isSupportedOutOfFlowBoxInBalancedColumns(const RenderBox& outOfFlowBox, const RenderMultiColumnFlow& multiColumnFlow)
{
    // The out-of-flow box it is in is one of those, which the layout of the box lays it out in. A positioned inline box is one from its fragments
    // in the block container whose inline content it is in, in the writing mode of the block the box is in, which is that block or one it is in.
    CheckedPtr containingBlock = dynamicDowncast<RenderBlockFlow>(outOfFlowBox.container());
    if (CheckedPtr inlineBox = dynamicDowncast<RenderBoxModelObject>(outOfFlowBox.container()); inlineBox && inlineBox->isInlineBox()) {
        containingBlock = dynamicDowncast<RenderBlockFlow>(outOfFlowBox.containingBlock());
        CheckedPtr inlineContentRoot = inlineBox->containingBlock();
        if (!containingBlock || !inlineContentRoot || inlineContentRoot->writingMode() != containingBlock->writingMode() || (inlineContentRoot != containingBlock && !inlineContentRoot->isDescendantOf(containingBlock.get())))
            return false;
        for (CheckedPtr<const RenderElement> ancestor = inlineContentRoot.get(); ancestor != containingBlock.get(); ancestor = ancestor->parent()) {
            if (CheckedPtr box = dynamicDowncast<RenderBox>(*ancestor); box && box->isOutOfFlowPositioned())
                return false;
        }
    }
    // The block containers the block formatting context lays out in the flow, floats and inline-blocks included, whose geometry is where its
    // layout of the flow's content placed them, in the writing mode of their containing block.
    auto isBlockContainerOfLayout = [&](const RenderElement& renderer) {
        CheckedPtr blockContainer = dynamicDowncast<RenderBlockFlow>(renderer);
        return blockContainer && (blockContainer->type() == RenderObject::Type::BlockFlow || blockContainer->type() == RenderObject::Type::ListItem)
            && !blockContainer->isOutOfFlowPositioned() && !blockContainer->multiColumnFlow();
    };
    // In any writing mode: one that is a writing-mode root or is in one does not break across the columns, and the box goes into them from where
    // it is in the outermost box of the layout around it.
    auto isSupportedContainingBlock = [&](const RenderBlockFlow& block) {
        if (&block == &multiColumnFlow)
            return true;
        if (!block.containingBlock())
            return false;
        if (block.isOutOfFlowPositioned())
            return (block.type() == RenderObject::Type::BlockFlow || block.type() == RenderObject::Type::ListItem) && !block.multiColumnFlow();
        return isBlockContainerOfLayout(block);
    };
    if (!containingBlock || !isSupportedContainingBlock(*containingBlock))
        return false;
    // Through the boxes between them, those of the content of a box its own formatting context lays out included, like a flex item, which that
    // layout places, and the multi-column flow of a multi-column container in the flow, from where its content is in it before its columns
    // slice it, like the render tree (RenderBox::location in the flow), but not an out-of-flow box, which its own layout places.
    if (!outOfFlowBox.isDescendantOf(containingBlock.get()))
        return false;
    for (CheckedPtr<const RenderElement> ancestor = outOfFlowBox.parent(); ancestor != containingBlock.get(); ancestor = ancestor->parent()) {
        if (CheckedPtr box = dynamicDowncast<RenderBox>(*ancestor); box && box->isOutOfFlowPositioned())
            return false;
    }
    // So are the out-of-flow boxes in it whose containing block is in it too, which its layout lays out, but not those whose containing block is
    // outside it, like a fixed positioned box in a box with a filter around it, which take no part in the balancing.
    for (CheckedPtr descendant = outOfFlowBox.firstChild(); descendant;) {
        if (!descendant->isOutOfFlowPositioned()) {
            descendant = descendant->nextInPreOrder(&outOfFlowBox);
            continue;
        }
        CheckedRef descendantBox = downcast<RenderBox>(*descendant);
        CheckedPtr descendantContainingBlock = descendantBox->containingBlock();
        if (descendantContainingBlock && descendantContainingBlock->isDescendantOf(&outOfFlowBox) && !isSupportedOutOfFlowBoxInBalancedColumns(descendantBox, multiColumnFlow))
            return false;
        descendant = descendant->nextInPreOrderAfterChildren(&outOfFlowBox);
    }
    return true;
}


// Out-of-flow descendants of a multi-column container take part in column balancing (css-multicol-1 §2), like in the render tree, which lays
// out those whose containing block is in the flow with the flow's content in each balancing pass (RenderBlock::layoutOutOfFlowBoxes from
// RenderBlockFlow::layoutBlock). The commit lays them out once the columns have their block sizes (BlockLayout::layoutOutOfFlowBoxes), and each
// pass lays them out before that, from the layout of the flow's content it has: their content breaks across the columns of the pass, which
// tells the balancer how much room it lacks (layoutAcrossFragmentainers), and their scrollable overflow goes to that of the flow, which more
// columns hold. Those are block containers whose containing block and static position are in the block containers of that layout, or in
// the flow's own inline content, in the flow's writing mode (isSupportedOutOfFlowBoxInBalancedColumns), and the out-of-flow boxes in them,
// from their own layout. Where the scrollable overflow of the flow ends with them.
enum class IsFlowContent : bool { No, Yes };
static LayoutUnit layoutOutOfFlowBoxesForColumnBalancing(RenderMultiColumnFlow& multiColumnFlow, const Layout::BoxGeometry& flowGeometry, const Fragmentation& fragmentation, BlockIntegrationUtils& integrationUtils, const Layout::BlockLayoutResult& contentResult, IsFlowContent isFlowContent, const Vector<MultiColumnFlowContentExtent>& extents, LayoutUnit overflowBlockEnd)
{
    auto boxIndexes = HashMap<const RenderBox*, size_t> { };
    for (size_t index = 0; index < contentResult.boxes.size(); ++index)
        boxIndexes.add(contentResult.boxes[index].renderer.ptr(), index);
    // With the static position of each, relative to the border box of the block container it would be in: of those between block-level boxes from
    // the block formatting context, and of those in inline content from the inline formatting context, which keeps it on their layers.
    auto outOfFlowBoxes = contentResult.outOfFlowBoxes;
    auto appendOutOfFlowBoxesInInlineContent = [&](const RenderBlockFlow& blockContainer) {
        for (auto walker = InlineWalker(blockContainer); !walker.atEnd(); walker.advance()) {
            if (CheckedPtr outOfFlowBox = dynamicDowncast<RenderBox>(*walker.current()); outOfFlowBox && outOfFlowBox->isOutOfFlowPositioned()) {
                CheckedRef layer = *outOfFlowBox->layer();
                outOfFlowBoxes.append({ *outOfFlowBox, layer->staticInlinePosition(), layer->staticBlockPosition() });
            }
        }
    };
    // Also those in the flow's own inline content, which is not one of the boxes of its layout.
    if (isFlowContent == IsFlowContent::Yes && multiColumnFlow.childrenInline())
        appendOutOfFlowBoxesInInlineContent(multiColumnFlow);
    for (auto& box : contentResult.boxes) {
        CheckedPtr blockContainer = dynamicDowncast<RenderBlockFlow>(box.renderer);
        if (blockContainer && blockContainer->childrenInline())
            appendOutOfFlowBoxesInInlineContent(*blockContainer);
    }
    // And those in the content of a box its own formatting context laid out in this layout, like a flex item, whose containing block is outside
    // it, from the static position that layout gave them, which their layer has.
    for (auto& box : contentResult.boxes) {
        if (!box.isLaidOutThroughRenderTree)
            continue;
        CheckedRef root = box.renderer;
        for (CheckedPtr<const RenderObject> descendant = root->firstChild(); descendant;) {
            CheckedPtr outOfFlowBox = dynamicDowncast<RenderBox>(*descendant);
            if (!outOfFlowBox || !outOfFlowBox->isOutOfFlowPositioned()) {
                descendant = descendant->nextInPreOrder(root.ptr());
                continue;
            }
            if (CheckedPtr containingBlock = outOfFlowBox->containingBlock(); containingBlock && containingBlock != root.ptr() && !containingBlock->isDescendantOf(root.ptr())) {
                CheckedRef layer = *outOfFlowBox->layer();
                outOfFlowBoxes.append({ *outOfFlowBox, layer->staticInlinePosition(), layer->staticBlockPosition() });
            }
            descendant = descendant->nextInPreOrderAfterChildren(root.ptr());
        }
    }
    for (auto& outOfFlowBox : outOfFlowBoxes) {
        CheckedRef renderer = outOfFlowBox.renderer;
        // A positioned inline box is the containing block from its fragments in the block container whose inline content it is in, and the
        // block its out-of-flow boxes are in is the one the inline box is in (RenderObject::containingBlock).
        CheckedPtr inlineBox = dynamicDowncast<RenderBoxModelObject>(renderer->container());
        if (inlineBox && !inlineBox->isInlineBox())
            inlineBox = nullptr;
        CheckedPtr containingBlock = inlineBox ? dynamicDowncast<RenderBlockFlow>(renderer->containingBlock()) : dynamicDowncast<RenderBlockFlow>(renderer->container());
        auto containingBlockIndex = containingBlock ? boxIndexes.getOptional(containingBlock.get()) : std::nullopt;
        // The block of a positioned inline box in the flow's own inline content is the flow.
        auto isInInlineContentOfFlow = inlineBox && containingBlock == &multiColumnFlow;
        if ((!containingBlockIndex && !isInInlineContentOfFlow) || !isSupportedOutOfFlowBoxInBalancedColumns(renderer, multiColumnFlow))
            continue;
        auto& containingBlockGeometry = isInInlineContentOfFlow ? flowGeometry : contentResult.boxes[*containingBlockIndex].geometry;
        auto geometryOf = [&](const RenderBox& box) -> const Layout::BoxGeometry* {
            auto index = boxIndexes.getOptional(&box);
            return index ? &contentResult.boxes[*index].geometry : nullptr;
        };
        // Through the block containers between them, in any writing mode, physically, each from its geometry in the writing mode of the next one,
        // with its relative offset, like staticPosition, which the renderer has, to the padding box of the containing block.
        // The flow, the block of a positioned inline box in its inline content, has no block size yet, which a point in it does not depend on: it
        // goes there and back in the same writing mode.
        // A box in the content of one its own formatting context laid out in this layout has the geometry that layout gave its renderer.
        auto physicalBorderBoxSize = [&](const RenderBox& box) -> std::optional<LayoutSize> {
            auto* geometry = &box == &multiColumnFlow ? &flowGeometry : geometryOf(box);
            CheckedPtr container = box.containingBlock();
            if (!container)
                return { };
            if (!geometry)
                return box.borderBoxSize();
            auto size = LayoutSize { geometry->borderBoxWidth(), geometry->borderBoxHeight() };
            return container->writingMode().isHorizontal() ? size : size.transposedSize();
        };
        auto nextBox = [](const RenderBox& box) -> CheckedPtr<const RenderBox> {
            CheckedPtr container = box.container();
            while (container && !is<RenderBox>(*container))
                container = container->container();
            return dynamicDowncast<RenderBox>(container);
        };
        auto inlineSize = [](WritingMode writingMode, LayoutSize physicalSize) {
            return writingMode.isHorizontal() ? physicalSize.width() : physicalSize.height();
        };
        // A physical point in a box of the layout, moved through the boxes it is in to the containing block, each from its geometry in the writing
        // mode of the next one, with its relative offset, which the renderer has.
        auto physicalPointInAncestor = [&](CheckedPtr<const RenderBox> block, LayoutPoint point, const RenderBox& ancestor) -> std::optional<LayoutPoint> {
            while (block != &ancestor) {
                auto* geometry = geometryOf(*block);
                CheckedPtr container = geometry ? block->containingBlock() : nextBox(*block);
                auto containerSize = container ? physicalBorderBoxSize(*container) : std::nullopt;
                if (!containerSize)
                    return { };
                auto containerWritingMode = container->writingMode();
                if (!geometry) {
                    // From its block-start edge, like the render tree has it (RenderBox::blockStartRelativeToPhysicalForChild).
                    auto location = block->location();
                    if (containerWritingMode.isBlockFlipped()) {
                        if (containerWritingMode.isHorizontal())
                            location.setY(containerSize->height() - block->borderBoxHeight() - location.y());
                        else
                            location.setX(containerSize->width() - block->borderBoxWidth() - location.x());
                    }
                    point.moveBy(location);
                } else {
                    auto left = Layout::BoxGeometry::borderBoxLeft(*geometry);
                    if (!containerWritingMode.isLogicalLeftInlineStart())
                        left = inlineSize(containerWritingMode, *containerSize) - left - geometry->borderBoxWidth();
                    auto top = Layout::BoxGeometry::borderBoxTop(*geometry);
                    if (containerWritingMode.isHorizontal())
                        point.move(left, containerWritingMode.isBlockFlipped() ? containerSize->height() - geometry->borderBoxHeight() - top : top);
                    else
                        point.move(containerWritingMode.isBlockFlipped() ? containerSize->width() - geometry->borderBoxHeight() - top : top, left);
                }
                point.move(block->offsetForInFlowPosition());
                block = container;
            }
            return point;
        };
        // From the logical left and the block start of the containing block.
        auto logicalPointInContainingBlock = [&](LayoutPoint point, LayoutSize containingBlockSize) {
            auto writingMode = containingBlock->writingMode();
            return writingMode.isHorizontal()
                ? LayoutPoint { point.x(), writingMode.isBlockFlipped() ? containingBlockSize.height() - point.y() : point.y() }
                : LayoutPoint { point.y(), writingMode.isBlockFlipped() ? containingBlockSize.width() - point.x() : point.x() };
        };
        // Its padding box in its own writing mode, from its borders, physically once out of the writing mode of the box it is in.
        auto outOfFlowContainingBlock = [&] {
            auto writingMode = containingBlock->writingMode();
            if (isInInlineContentOfFlow)
                return Layout::OutOfFlowContainingBlock { writingMode, containingBlock->hasPotentiallyScrollableOverflow(), containingBlockGeometry.paddingBoxLeft(), containingBlockGeometry.paddingBoxTop(), containingBlockGeometry.paddingBoxWidth(), containingBlockGeometry.paddingBoxHeight() };
            auto containerWritingMode = containingBlock->containingBlock()->writingMode();
            auto lineLeftBorder = containerWritingMode.isLogicalLeftInlineStart() ? containingBlockGeometry.borderStart() : containingBlockGeometry.borderEnd();
            auto lineRightBorder = containerWritingMode.isLogicalLeftInlineStart() ? containingBlockGeometry.borderEnd() : containingBlockGeometry.borderStart();
            auto blockStartBorder = containingBlockGeometry.borderBefore();
            auto blockEndBorder = containingBlockGeometry.borderAfter();
            // Left, top, right and bottom.
            auto borders = containerWritingMode.isHorizontal()
                ? std::array { lineLeftBorder, containerWritingMode.isBlockFlipped() ? blockEndBorder : blockStartBorder, lineRightBorder, containerWritingMode.isBlockFlipped() ? blockStartBorder : blockEndBorder }
                : std::array { containerWritingMode.isBlockFlipped() ? blockEndBorder : blockStartBorder, lineLeftBorder, containerWritingMode.isBlockFlipped() ? blockStartBorder : blockEndBorder, lineRightBorder };
            auto size = physicalBorderBoxSize(*containingBlock).value_or(LayoutSize { });
            auto paddingBoxSize = LayoutSize { size.width() - borders[0] - borders[2], size.height() - borders[1] - borders[3] };
            auto inlineStart = writingMode.isHorizontal() ? (writingMode.isLogicalLeftInlineStart() ? borders[0] : borders[2]) : (writingMode.isLogicalLeftInlineStart() ? borders[1] : borders[3]);
            auto blockStart = writingMode.isHorizontal() ? (writingMode.isBlockFlipped() ? borders[3] : borders[1]) : (writingMode.isBlockFlipped() ? borders[2] : borders[0]);
            auto logicalPaddingBoxSize = writingMode.isHorizontal() ? paddingBoxSize : paddingBoxSize.transposedSize();
            return Layout::OutOfFlowContainingBlock { writingMode, containingBlock->hasPotentiallyScrollableOverflow(), inlineStart, blockStart, logicalPaddingBoxSize.width(), logicalPaddingBoxSize.height() };
        }();
        if (inlineBox) {
            // From where the logical left and block start of the block container of its inline content is in the block, which is in the
            // writing mode of the block.
            auto inlineContentRootOffset = std::optional<LayoutSize> { LayoutSize { } };
            if (CheckedPtr inlineContentRoot = inlineBox->containingBlock(); inlineContentRoot && inlineContentRoot != containingBlock.get()) {
                auto rootSize = physicalBorderBoxSize(*inlineContentRoot);
                auto containingBlockSize = physicalBorderBoxSize(*containingBlock);
                auto writingMode = inlineContentRoot->writingMode();
                auto corner = !rootSize || !writingMode.isBlockFlipped() ? LayoutPoint { } : writingMode.isHorizontal() ? LayoutPoint { 0_lu, rootSize->height() } : LayoutPoint { rootSize->width(), 0_lu };
                auto point = rootSize && containingBlockSize ? physicalPointInAncestor(inlineContentRoot.get(), corner, *containingBlock) : std::nullopt;
                inlineContentRootOffset = point.transform([&](auto point) { return toLayoutSize(logicalPointInContainingBlock(point, *containingBlockSize)); });
            }
            if (!inlineContentRootOffset) {
                ASSERT_NOT_REACHED();
                continue;
            }
            outOfFlowContainingBlock = inlineBoxContainingBlock(*inlineBox, containingBlock->writingMode(), containingBlockGeometry.borderBoxWidth(), *inlineContentRootOffset);
        }
        auto staticPositionInContainingBlock = [&] -> std::optional<LayoutSize> {
            CheckedPtr<const RenderElement> staticPositionBlock = renderer->parent();
            while (staticPositionBlock->isInlineBox())
                staticPositionBlock = staticPositionBlock->parent();
            // A flex container's is the start of its content box, like staticPosition.
            CheckedPtr flexBox = dynamicDowncast<RenderFlexibleBox>(staticPositionBlock);
            auto position = flexBox ? LayoutSize { flexBox->startOffsetForContent(), flexBox->borderAndPaddingBefore() } : LayoutSize { outOfFlowBox.staticInlinePosition, outOfFlowBox.staticBlockPosition };
            auto containingBlockInlineStart = LayoutSize { outOfFlowContainingBlock.inlineStart, outOfFlowContainingBlock.blockStart };
            if (staticPositionBlock == containingBlock.get())
                return position - containingBlockInlineStart;
            CheckedPtr block = dynamicDowncast<RenderBox>(staticPositionBlock);
            auto blockSize = block ? physicalBorderBoxSize(*block) : std::nullopt;
            auto containingBlockSize = physicalBorderBoxSize(*containingBlock);
            if (!blockSize || !containingBlockSize)
                return { };
            // From the inline start of the block, the left or the right in vertical writing modes, and from its block start.
            auto blockWritingMode = block->writingMode();
            auto lineLeft = blockWritingMode.isLogicalLeftInlineStart() ? position.width() : inlineSize(blockWritingMode, *blockSize) - position.width();
            auto point = blockWritingMode.isHorizontal()
                ? LayoutPoint { lineLeft, blockWritingMode.isBlockFlipped() ? blockSize->height() - position.height() : position.height() }
                : LayoutPoint { blockWritingMode.isBlockFlipped() ? blockSize->width() - position.height() : position.height(), lineLeft };
            auto physicalPoint = physicalPointInAncestor(block.get(), point, *containingBlock);
            if (!physicalPoint)
                return { };
            auto logicalPoint = logicalPointInContainingBlock(*physicalPoint, *containingBlockSize);
            auto writingMode = containingBlock->writingMode();
            auto inlinePosition = writingMode.isLogicalLeftInlineStart() ? logicalPoint.x() : inlineSize(writingMode, *containingBlockSize) - logicalPoint.x();
            return LayoutSize { inlinePosition, logicalPoint.y() } - containingBlockInlineStart;
        }();
        if (!staticPositionInContainingBlock) {
            ASSERT_NOT_REACHED();
            continue;
        }
        // In the writing mode of its parent, an inline box with a direction of its own included, like staticPosition.
        auto staticPosition = Layout::OutOfFlowGeometry::StaticPosition {
            .inlinePosition = staticPositionInContainingBlock->width(),
            .blockPosition = staticPositionInContainingBlock->height(),
            .inlinePositionIsMarginBoxEnd = startsAtEnd(renderer->parent()->writingMode(), outOfFlowContainingBlock.writingMode.inlineDirection()),
            .blockPositionIsMarginBoxEnd = startsAtEnd(renderer->parent()->writingMode(), outOfFlowContainingBlock.writingMode.blockDirection())
        };
        if (CheckedPtr flexBox = dynamicDowncast<RenderFlexibleBox>(renderer->parent())) {
            std::tie(staticPosition.inlineAlignment, staticPosition.blockAlignment) = flexStaticPositionAlignments(*flexBox, renderer);
            if (flexBox->writingMode().isOrthogonal(outOfFlowContainingBlock.writingMode))
                std::swap(staticPosition.inlineAlignment, staticPosition.blockAlignment);
        } else if (CheckedPtr grid = dynamicDowncast<RenderGrid>(renderer->parent()))
            staticPosition.blockAlignment = gridStaticPositionBlockAlignment(*grid, renderer, *containingBlock);
        // In the writing mode of the box the parent is in, whose block axis is the parent's inline axis when they are orthogonal.
        auto parentContentBoxInlineSize = std::optional<LayoutUnit> { };
        if (CheckedPtr parent = dynamicDowncast<RenderBox>(renderer->parent())) {
            CheckedPtr parentContainer = parent->containingBlock();
            if (auto* geometry = geometryOf(*parent); geometry && parentContainer)
                parentContentBoxInlineSize = parent->writingMode().isOrthogonal(parentContainer->writingMode()) ? geometry->contentBoxHeight() : geometry->contentBoxWidth();
        }
        setInlineStaticPositionRectangle(staticPosition, renderer, outOfFlowContainingBlock, parentContentBoxInlineSize);
        outOfFlowContainingBlock.fillAvailableBlockSize = containingBlock->availableLogicalHeight(AvailableLogicalHeightType::ExcludeMarginBorderPadding);
        outOfFlowContainingBlock.availableBlockSizeIncludingMarginBorderPadding = containingBlock->availableLogicalHeight(AvailableLogicalHeightType::IncludeMarginBorderPadding);
        auto lineGridIndex = contentResult.outOfFlowContainingBlockLineGrids.findIf([&](auto& entry) {
            return entry.first.ptr() == containingBlock.get();
        });
        auto containingBlockLineGrid = lineGridIndex != notFound ? std::optional { contentResult.outOfFlowContainingBlockLineGrids[lineGridIndex].second } : std::nullopt;
        // Like BlockLayout::layoutOutOfFlowBoxes, the content does not break inside a box that cannot be split. The scrollable overflow of the box goes
        // to that of the flow through its containing block and the boxes the containing block is in, unless one clips it, but for that of a fixed
        // positioned box, which does not scroll with the content (RenderBlock::addOverflowFromOutOfFlowBoxes).
        auto breaksContent = !renderer->isUnsplittableForPagination();
        auto overflowReachesFlow = !renderer->isFixedPositioned();
        for (CheckedPtr<const RenderBlock> block = containingBlock.get(); block && block != &multiColumnFlow; block = block->containingBlock()) {
            breaksContent = breaksContent && !block->isUnsplittableForPagination();
            overflowReachesFlow = overflowReachesFlow && !block->hasNonVisibleOverflow() && !block->isFixedPositioned();
        }
        auto containingBlockStripLogicalTop = isInInlineContentOfFlow ? 0_lu : extents[*containingBlockIndex].stripLogicalTop;
        // Like BlockLayout::layoutOutOfFlowBoxes, which gives where the block starts in the strip to its padding box, not to an inline box.
        if (breaksContent && !inlineBox)
            outOfFlowContainingBlock.borderBoxStripLogicalTop = containingBlockStripLogicalTop;
        auto fragmentedContentLayout = Layout::BlockFormattingContext::FragmentedOutOfFlowContentLayout { [&](const RenderBlockFlow& box, const Layout::BlockLayoutState& initialBlockLayoutState, const Layout::ConstraintsForBlockContent& constraints, const Layout::BoxGeometry& geometry, const Layout::RootLineGrid& lineGrid, LayoutUnit borderBoxBlockStart) {
            return layoutAcrossFragmentainers(multiColumnFlow, fragmentation, integrationUtils, box, initialBlockLayoutState, constraints, geometry, lineGrid, containingBlockStripLogicalTop + borderBoxBlockStart, false);
        } };
        // Like LineClampUpdater, which keeps -webkit-line-clamp out of an out-of-flow block container.
        auto* renderTreeLayoutState = multiColumnFlow.view().frameView().layoutContext().layoutState();
        auto legacyLineClamp = renderTreeLayoutState ? renderTreeLayoutState->legacyLineClamp() : std::nullopt;
        if (legacyLineClamp)
            renderTreeLayoutState->setLegacyLineClamp({ });
        // A table, a flex or a grid container, which the render tree lays out, breaks its content again at the column block sizes of this pass, in
        // its containing block as this layout has it, which the render tree does not have yet.
        auto isLaidOutThroughRenderTree = Layout::BlockFormattingUtils::isLaidOutByOwnRenderTreeLayout(renderer);
        CheckedRef layoutContext = multiColumnFlow.view().frameView().layoutContext();
        if (isLaidOutThroughRenderTree) {
            integrationUtils.layOutContentInFragmentainersAgain(renderer);
            if (!inlineBox) {
                auto logicalLeftBorder = containingBlock->writingMode().isLogicalLeftInlineStart() ? containingBlockGeometry.borderStart() : containingBlockGeometry.borderEnd();
                layoutContext->setOutOfFlowContainingBlockRanges(renderer, { LayoutRange { logicalLeftBorder, containingBlockGeometry.paddingBoxWidth() }, LayoutRange { containingBlockGeometry.borderBefore(), containingBlockGeometry.paddingBoxHeight() } });
            }
        }
        auto blockLayoutState = Layout::BlockLayoutState { { } };
        // The default anchor of a box that position-area or anchor-center positions against it, where this layout has it when the anchor is in
        // it, through the boxes between it and the containing block, and otherwise where the render tree has it. Not from the fragments of an
        // inline box, which this layout gives the containing block of the box from.
        auto passDefaultAnchor = [&] -> std::optional<Layout::OutOfFlowGeometry::DefaultAnchor> {
            if (inlineBox || !Style::AnchorPositionEvaluator::isLayoutTimeAnchorPositioned(renderer->style()))
                return { };
            CheckedPtr anchor = dynamicDowncast<RenderBox>(Style::AnchorPositionEvaluator::defaultAnchorForBox(renderer));
            auto anchorIndex = anchor ? boxIndexes.getOptional(anchor.get()) : std::nullopt;
            if (!anchorIndex)
                return defaultAnchor(renderer, *containingBlock);
            auto anchorPosition = LayoutSize { };
            for (CheckedPtr<const RenderBox> box = anchor; box != containingBlock.get(); box = box->containingBlock()) {
                auto index = box ? boxIndexes.getOptional(box.get()) : std::nullopt;
                if (!index || box->writingMode() != containingBlock->writingMode())
                    return defaultAnchor(renderer, *containingBlock);
                anchorPosition.expand(Layout::BoxGeometry::borderBoxLeft(contentResult.boxes[*index].geometry), Layout::BoxGeometry::borderBoxTop(contentResult.boxes[*index].geometry));
            }
            auto& anchorGeometry = contentResult.boxes[*anchorIndex].geometry;
            return Layout::OutOfFlowGeometry::DefaultAnchor { anchorPosition.width() - outOfFlowContainingBlock.inlineStart, anchorGeometry.borderBoxWidth(), anchorPosition.height() - outOfFlowContainingBlock.blockStart, anchorGeometry.borderBoxHeight() };
        }();
        auto result = Layout::BlockFormattingContext { multiColumnFlow, integrationUtils, blockLayoutState }.layoutOutOfFlowBox(renderer, outOfFlowContainingBlock, staticPosition, passDefaultAnchor, containingBlockLineGrid, breaksContent ? &fragmentedContentLayout : nullptr);
        if (isLaidOutThroughRenderTree)
            layoutContext->clearOutOfFlowContainingBlockRanges(renderer);
        if (legacyLineClamp)
            renderTreeLayoutState->setLegacyLineClamp(legacyLineClamp);
        // The box is last, after its content.
        ASSERT(result.boxes.last().renderer.ptr() == renderer.ptr());
        // A containing block that is a writing-mode root or is in one, which does not break across the columns (RenderBox::isUnsplittableForPagination),
        // places the box in its own writing mode, which goes into the columns from where the box is, physically, in the outermost box of this
        // layout it is in, whose place in the columns is known.
        auto writingModeRootLaysOutBox = false;
        CheckedPtr<const RenderBox> outermostBox = containingBlock.get();
        for (CheckedPtr<const RenderBox> box = containingBlock.get(); box && box != &multiColumnFlow && boxIndexes.contains(box.get()); box = box->containingBlock()) {
            writingModeRootLaysOutBox = writingModeRootLaysOutBox || box->isWritingModeRoot();
            outermostBox = box;
        }
        auto resultExtents = Vector<MultiColumnFlowContentExtent> { };
        if (writingModeRootLaysOutBox && !isInInlineContentOfFlow) {
            auto& geometry = result.boxes.last().geometry;
            auto writingMode = containingBlock->writingMode();
            auto containingBlockSize = physicalBorderBoxSize(*containingBlock).value_or(LayoutSize { });
            auto lineLeft = writingMode.isLogicalLeftInlineStart() ? Layout::BoxGeometry::borderBoxLeft(geometry) : inlineSize(writingMode, containingBlockSize) - Layout::BoxGeometry::borderBoxLeft(geometry) - geometry.borderBoxWidth();
            auto top = Layout::BoxGeometry::borderBoxTop(geometry);
            auto rect = writingMode.isHorizontal()
                ? LayoutRect { lineLeft, writingMode.isBlockFlipped() ? containingBlockSize.height() - geometry.borderBoxHeight() - top : top, geometry.borderBoxWidth(), geometry.borderBoxHeight() }
                : LayoutRect { writingMode.isBlockFlipped() ? containingBlockSize.width() - geometry.borderBoxHeight() - top : top, lineLeft, geometry.borderBoxHeight(), geometry.borderBoxWidth() };
            auto location = physicalPointInAncestor(containingBlock.get(), rect.location(), *outermostBox);
            auto outermostBoxSize = physicalBorderBoxSize(*outermostBox);
            auto outermostBoxIndex = boxIndexes.getOptional(outermostBox.get());
            if (!location || !outermostBoxSize || !outermostBoxIndex) {
                ASSERT_NOT_REACHED();
                continue;
            }
            rect.setLocation(*location);
            auto flowWritingMode = multiColumnFlow.writingMode();
            auto blockStart = flowWritingMode.isHorizontal() ? (flowWritingMode.isBlockFlipped() ? outermostBoxSize->height() - rect.maxY() : rect.y()) : (flowWritingMode.isBlockFlipped() ? outermostBoxSize->width() - rect.maxX() : rect.x());
            auto stripLogicalTop = extents[*outermostBoxIndex].stripLogicalTop + blockStart;
            auto blockEnd = stripLogicalTop + (flowWritingMode.isHorizontal() ? rect.height() : rect.width());
            resultExtents = Vector<MultiColumnFlowContentExtent>(result.boxes.size(), [&](size_t) {
                return MultiColumnFlowContentExtent { stripLogicalTop, blockEnd };
            });
        } else {
            // Balancing makes room for a box with size containment and its scrollable overflow too, for compatibility.
            resultExtents = multiColumnFlowContentExtents(multiColumnFlow, result, fragmentation.columnBalancer->startsBalancing(), std::pair { containingBlock.get(), containingBlockStripLogicalTop });
            updateSpaceShortageForSizeContainment(result, resultExtents, *fragmentation.columnBalancer);
        }
        // And the out-of-flow boxes in it, from its layout.
        overflowBlockEnd = layoutOutOfFlowBoxesForColumnBalancing(multiColumnFlow, flowGeometry, fragmentation, integrationUtils, result, IsFlowContent::No, resultExtents, overflowBlockEnd);
        if (!overflowReachesFlow)
            continue;
        auto& boxExtent = resultExtents.last();
        if (writingModeRootLaysOutBox)
            overflowBlockEnd = std::max(overflowBlockEnd, boxExtent.contentBlockEnd);
        else
            overflowBlockEnd = std::max(overflowBlockEnd, renderer->hasNonVisibleOverflow() ? boxExtent.stripLogicalTop + result.boxes.last().geometry.borderBoxHeight() : boxExtent.contentBlockEnd);
    }
    return overflowBlockEnd;
}

// A multi-column flow laid out in the root's content, which its column sets get the end of, and its columns the fragments of the boxes in it,
// from the commit.
struct BlockLayout::MultiColumnFlowLayout {
    WTF_MAKE_STRUCT_TZONE_ALLOCATED(MultiColumnFlowLayout);

    ColumnBalancer columnBalancer;
    Vector<Layout::BlockLayoutResult::FragmentedBox> fragmentedBoxes;
    Vector<std::pair<CheckedRef<const RenderBox>, LayoutUnit>> boxesPastColumnEnds;
};

WTF_MAKE_STRUCT_TZONE_ALLOCATED_IMPL(BlockLayout::MultiColumnFlowLayout);

// A multi-column container in the root's content, which the block formatting context lays out like RenderBlockFlow::layoutBlock and
// BlockLayout::layout do for one the render tree lays out: its column count and width from the inline size of its content box, the block
// size its columns have from its definite block size (RenderBlockFlow::checkForPaginationLogicalHeightChange), and its multi-column flow
// and its content, the column sets and the column spanners, laid out again until column balancing no longer changes the column block sizes.
// The flow is a block formatting context root at the start of the container's content box, a column wide, whose content takes it from
// column to column. Its content layout stays open for the commit (RenderMultiColumnFlow::beginContentLayout), which gives the column sets
// where the flow ends once it has its overflow (finishMultiColumnFlowLayouts).
Layout::BlockLayoutResult BlockLayout::layoutMultiColumnContainerContent(BlockIntegrationUtils& integrationUtils, const RenderBlockFlow& container, const Layout::ConstraintsForBlockContent& constraints, const Layout::BlockLayoutState& flowBlockLayoutState, const Layout::RootLineGrid& lineGrid, NOESCAPE const Function<Layout::BlockLayoutResult()>& layoutContent)
{
    CheckedRef multiColumnFlow = *container.multiColumnFlow();
    // A layout of the container before, in this layout of the root, whose result this one replaces.
    m_multiColumnFlowLayouts.removeFirstMatching([&](auto& layout) {
        if (&layout->columnBalancer.multiColumnFlow() != multiColumnFlow.ptr())
            return false;
        multiColumnFlow->endContentLayout();
        return true;
    });
    auto [columnCount, columnWidth] = columnCountAndWidth(container, constraints.horizontal().logicalWidth);
    auto columnWidthChanged = multiColumnFlow->columnWidth() != columnWidth;
    const_cast<RenderBlockFlow&>(container).setComputedColumnCountAndWidth(columnCount, columnWidth);
    // A preferred aspect ratio gives it a definite block size from its inline size (RenderBlock::availableLogicalHeightForPercentageComputation).
    auto hasDefiniteBlockSize = !container.style().logicalHeight().isAuto() || container.style().aspectRatio().hasRatio();
    auto columnHeightAvailable = hasDefiniteBlockSize ? constraints.contentBoxBlockSize().value_or(0_lu) : 0_lu;
    auto columnHeightAvailableChanged = multiColumnFlow->columnHeightAvailable() != columnHeightAvailable;
    multiColumnFlow->setColumnHeightAvailable(columnHeightAvailable);
    // A container whose content has no dirty bits, with the same constraints as the layout that gave its columns their block sizes, keeps them,
    // and the boxes the render tree laid out in them stay as that layout left them, like the render tree, which lays out only the children that
    // need it (RenderElement::layoutIfNeeded), also in a container that needs layout itself, like a float its block container lays out again
    // (RenderBlockFlow::markInlineContentDirtyForLayout). Not when a box in it needs layout without its ancestors knowing, like the boxes whose
    // last formatted line the root found after laying them out (lastFormattedLineRootsForTrimEnd).
    auto hasBoxThatNeedsLayout = [&] {
        for (CheckedPtr<const RenderObject> renderer = container.firstChild(); renderer; renderer = renderer->nextInPreOrder(&container)) {
            if (renderer->needsLayout())
                return true;
        }
        return false;
    };
    auto keepsColumnBlockSizes = !constraints.relayoutChildren() && !columnWidthChanged && !columnHeightAvailableChanged && !hasBoxThatNeedsLayout();

    auto flowGeometry = Layout::BoxGeometry { };
    flowGeometry.setContentBoxWidth(columnWidth);
    // Percentages of the block size in it look past it to the container (RenderBox::skipContainingBlockForPercentHeightCalculation).
    auto flowConstraints = Layout::ConstraintsForBlockContent { { Layout::HorizontalConstraints { 0_lu, columnWidth }, 0_lu }, constraints.contentBoxBlockSize(), constraints.fillAvailableBlockSize(), constraints.replacedElementAvailableBlockSize(), constraints.relayoutChildren() || columnWidthChanged };
    auto layout = makeUnique<MultiColumnFlowLayout>(MultiColumnFlowLayout { ColumnBalancer { multiColumnFlow, constraints.logicalTop() }, { }, { } });
    auto& columnBalancer = layout->columnBalancer;
    auto fragmentation = Fragmentation { Layout::FragmentainerConstraints::Type::Column, { }, { }, !multiColumnFlow->shouldCheckColumnBreaks(), &columnBalancer };
    auto flowContentLayout = BlockIntegrationUtils::FragmentedContentLayout { [&](const RenderBlockFlow& box, const Layout::BlockLayoutState& initialBlockLayoutState, const Layout::ConstraintsForBlockContent& boxConstraints, const Layout::BoxGeometry& geometry, const Layout::RootLineGrid& lineGrid, LayoutUnit borderBoxStripLogicalTop, bool appliesForcedBreaks) {
        return layoutAcrossFragmentainers(multiColumnFlow, fragmentation, integrationUtils, box, initialBlockLayoutState, boxConstraints, geometry, lineGrid, borderBoxStripLogicalTop, appliesForcedBreaks);
    } };
    auto flowResult = Layout::BlockLayoutResult { };
    auto containerResult = Layout::BlockLayoutResult { };
    auto initialLegacyLineClamp = BlockIntegrationUtils::legacyLineClamp(container);
    for (auto isFirstPass = true; ; isFirstPass = false) {
        auto startsBalancing = isFirstPass && !keepsColumnBlockSizes;
        // What the column sets give the render tree, and the fragments of the flow, which they are (RenderMultiColumnSet::prepareForLayout).
        for (CheckedPtr columnSet = multiColumnFlow->firstMultiColumnSet(); columnSet; columnSet = columnSet->nextSiblingMultiColumnSet())
            columnSet->prepareForLayout(startsBalancing);
        multiColumnFlow->invalidateFragments(MarkingBehavior::OnlyThis);
        multiColumnFlow->beginContentLayout();
        columnBalancer.beginPass(isFirstPass, keepsColumnBlockSizes);
        auto balancesColumns = false;
        for (CheckedPtr columnSet = multiColumnFlow->firstMultiColumnSet(); columnSet && !balancesColumns; columnSet = columnSet->nextSiblingMultiColumnSet())
            balancesColumns = columnBalancer.requiresBalancing(*columnSet);

        // The lines of the flow's content are where the columns of this pass put them, and its floats with them, which the lines kept from a
        // layout before would not be.
        for (CheckedRef blockContainer : descendantsOfType<RenderBlockFlow>(multiColumnFlow.get())) {
            if (blockContainer->childrenInline())
                integrationUtils.layOutInlineContentAgain(blockContainer);
        }
        if (multiColumnFlow->childrenInline())
            integrationUtils.layOutInlineContentAgain(multiColumnFlow);
        // The boxes the render tree lays out in the columns break where the column block sizes of this pass have them break.
        if (isFirstPass && keepsColumnBlockSizes)
            integrationUtils.keepBoxesInFragmentainers(multiColumnFlow);
        else
            integrationUtils.layOutBoxesInFragmentainersAgain(multiColumnFlow);
        auto* fragmentedContentLayout = integrationUtils.fragmentedContentLayout();
        integrationUtils.setFragmentedContentLayout(&flowContentLayout);
        auto columns = [&] {
            // The boxes the render tree lays out in the columns paginate from the flow's layout state, which has a page logical height once the
            // column block sizes are known (RenderBlockFlow::checkForPaginationLogicalHeightChange), like BlockLayout::layoutMultiColumnFlowContent.
            auto relayoutChildren = RelayoutChildren::No;
            auto pageLogicalHeight = LayoutUnit { };
            auto pageLogicalHeightChanged = false;
            multiColumnFlow->checkForPaginationLogicalHeightChange(relayoutChildren, pageLogicalHeight, pageLogicalHeightChanged);
            auto statePusher = LayoutStateMaintainer { multiColumnFlow, multiColumnFlow->locationOffset(), true, pageLogicalHeight, pageLogicalHeightChanged };
            // A block formatting context of its own (BlockFormattingContext::layoutContentOfRoot), whose lines -webkit-line-clamp counts each
            // time it is laid out, from where the count was before.
            LayoutIntegration::BlockIntegrationUtils::restoreLegacyLineClamp(container, initialLegacyLineClamp);
            auto initialBlockLayoutState = flowBlockLayoutState;
            auto blockLayoutState = initialBlockLayoutState;
            return layoutColumnsOfMultiColumnFlow(multiColumnFlow, fragmentation, integrationUtils, initialBlockLayoutState, blockLayoutState, flowConstraints, flowGeometry, lineGrid, true, false);
        }();
        updateColumnSets(columns.results, columns.stripLogicalTops, columns.columnFragments, &columnBalancer);
        columnBalancer.updateColumnSetPartsOfFlow();
        // The inline content of the flow took the geometry of its last fragment, like the root's (BlockLayout::layoutContent).
        if (multiColumnFlow->childrenInline() && columns.results.size() > 1)
            multiColumnFlow->view().layoutState().ensureGeometryForBox(multiColumnFlow->layoutBox()) = flowGeometry;
        flowResult = mergeFragments(multiColumnFlow, columns.results, columns.stripLogicalTops, { }, true);
        auto extents = multiColumnFlowContentExtents(multiColumnFlow, flowResult, startsBalancing);
        updateSpaceShortageForSizeContainment(flowResult, extents, columnBalancer);
        auto overflowBlockEnd = overflowBlockEndOfMultiColumnFlowContent(multiColumnFlow, flowResult, extents);
        if (balancesColumns) {
            // The boxes the render tree lays out in their content paginate from the flow's layout state, like those in the flow's content.
            auto relayoutChildren = RelayoutChildren::No;
            auto pageLogicalHeight = LayoutUnit { };
            auto pageLogicalHeightChanged = false;
            multiColumnFlow->checkForPaginationLogicalHeightChange(relayoutChildren, pageLogicalHeight, pageLogicalHeightChanged);
            auto statePusher = LayoutStateMaintainer { multiColumnFlow, multiColumnFlow->locationOffset(), true, pageLogicalHeight, pageLogicalHeightChanged };
            overflowBlockEnd = layoutOutOfFlowBoxesForColumnBalancing(multiColumnFlow, flowGeometry, fragmentation, integrationUtils, flowResult, IsFlowContent::Yes, extents, overflowBlockEnd);
        }
        integrationUtils.setFragmentedContentLayout(fragmentedContentLayout);
        columnBalancer.endPass(overflowBlockEnd);

        containerResult = layoutContent();
        for (auto& box : containerResult.boxes) {
            if (CheckedPtr columnSet = dynamicDowncast<RenderMultiColumnSet>(box.renderer))
                columnBalancer.setLogicalTopInContainer(*columnSet, Layout::BoxGeometry::borderBoxTop(box.geometry));
        }
        columnBalancer.updateMaxColumnBlockSizes();
        if (!columnBalancer.recalculateColumnBlockSizes(startsBalancing))
            break;
        multiColumnFlow->endContentLayout();
    }

    // The flow before the column sets, which the commit gives where the flow ends once it has its overflow (finishMultiColumnFlowLayout),
    // before their own overflow, which takes their columns.
    auto result = WTF::move(containerResult);
    flowGeometry.setLeft(constraints.horizontal().logicalLeft);
    flowGeometry.setTop(constraints.logicalTop());
    flowGeometry.setContentBoxHeight(flowResult.intrinsicContentBlockSize);
    flowResult.boxes.append({ multiColumnFlow.get(), flowGeometry, flowResult.intrinsicContentBlockSize });
    result.boxes.insertVector(0, flowResult.boxes);
    // The out-of-flow boxes in the flow, at static positions in the strip of columns. Not none: inserting an empty vector at the front moves
    // each element onto itself and destroys it, which releases its reference (VectorTypeOperations::moveOverlapping with the same source and
    // destination).
    if (!flowResult.outOfFlowBoxes.isEmpty())
        result.outOfFlowBoxes.insertVector(0, flowResult.outOfFlowBoxes);
    layout->fragmentedBoxes = WTF::move(flowResult.fragmentedBoxes);
    layout->boxesPastColumnEnds = WTF::move(flowResult.boxesPastColumnEnds);
    m_multiColumnFlowLayouts.append(WTF::move(layout));
    return result;
}

// Like RenderMultiColumnFlow::endContentLayout, once the flow has its overflow: its last column set takes the rest of it.
void BlockLayout::finishMultiColumnFlowLayout(const RenderMultiColumnFlow& flow)
{
    if (m_multiColumnFlowLayouts.isEmpty())
        return;
    CheckedRef layoutContext = rootRenderer().view().frameView().layoutContext();
    m_multiColumnFlowLayouts.removeFirstMatching([&](auto& layout) {
        CheckedRef multiColumnFlow = layout->columnBalancer.multiColumnFlow();
        if (multiColumnFlow.ptr() != &flow)
            return false;
        auto overflow = multiColumnFlow->layoutOverflowRect();
        layout->columnBalancer.endPass(multiColumnFlow->isHorizontalWritingMode() ? overflow.maxY() : overflow.maxX());
        layout->columnBalancer.updateColumnSetPartsOfFlow();
        multiColumnFlow->endContentLayout();
        auto boxFragments = WTF::map(layout->fragmentedBoxes, [](auto& box) {
            return std::pair { box.renderer, LocalFrameViewLayoutContext::BoxFragments { box.clonesDecorations, false, WTF::map(box.fragments, [](auto& fragment) {
                return LocalFrameViewLayoutContext::BlockFragment { fragment.blockOffset, fragment.blockSize, fragment.fragmentainerPosition };
            }), { } } };
        });
        for (auto& [box, fragmentainerPosition] : layout->boxesPastColumnEnds)
            boxFragments.append({ box, LocalFrameViewLayoutContext::BoxFragments { false, false, { }, fragmentainerPosition } });
        layoutContext->setBoxFragments(multiColumnFlow, WTF::move(boxFragments), true);
        return true;
    });
}

static bool layoutStateIsFlipped(const RenderBlockFlow& root)
{
    return root.isTransformed() || root.hasReflection() || root.writingMode().isBlockFlipped();
}

// The content of a root that is in a formatting context of another kind, with its own text-box-trim, which the text-box-trim around its container
// does not reach (css-inline-3 §6.2), unlike in the render tree, where a root with text-box-trim of its own inherits the start trim of the block
// container around its container (TextBoxTrimmer), and without the content content-visibility skips, which stays as it is, and which is laid out
// once it is not skipped anymore.
void BlockLayout::layoutRootContent(RenderBlockFlow& root, RelayoutChildren relayoutChildren, const Function<LayoutUnit(LayoutUnit)>* rootBorderBoxBlockSize, LayoutUnit& repaintLogicalTop, LayoutUnit& repaintLogicalBottom)
{
    root.dirtyForLayoutFromPercentageHeightDescendantsIfBasisChanged();
    auto textBoxTrim = [&] -> std::optional<LocalFrameViewLayoutContext::TextBoxTrim> {
        auto textBoxTrim = root.style().textBoxTrim();
        if (textBoxTrim == TextBoxTrim::None)
            return { };
        auto trimsEnd = textBoxTrim == TextBoxTrim::TrimEnd || textBoxTrim == TextBoxTrim::TrimBoth;
        return LocalFrameViewLayoutContext::TextBoxTrim { textBoxTrim == TextBoxTrim::TrimStart || textBoxTrim == TextBoxTrim::TrimBoth, trimsEnd && root.childrenInline() ? &root : nullptr };
    }();
    CheckedRef layoutContext = root.view().frameView().layoutContext();
    auto textBoxTrimAround = layoutContext->textBoxTrim();
    layoutContext->setTextBoxTrim(textBoxTrim);
    if (layoutContext->isSkippedContentRootForLayout(root) || layoutContext->isSkippedContentForLayout(root)) {
        root.clearNeedsLayoutForSkippedContent();
        root.setLogicalHeight(root.borderAndPaddingLogicalHeight() + root.scrollbarLogicalHeight());
    } else {
        // A line-clamp container clamps the lines of its content (css-overflow-4 §5.2), laid out again at each possible clamp point line-clamp:
        // auto finds, from the last one on, until the content fits its block size limit, rebalanced when it is laid out as if text-wrap-style were
        // stable, and laid out again without the clamp when its content fits in the lines. The line-clamp budget around the root, which its lines
        // do not count against, stays out of it (LineClampUpdater).
        auto lineClampUpdater = LineClampUpdater { root };
        auto layoutContent = [&](RelayoutChildren relayoutChildren) {
            auto blockLayout = BlockLayout { root };
            blockLayout.m_rootBorderBoxBlockSize = rootBorderBoxBlockSize;
            blockLayout.layout(relayoutChildren, repaintLogicalTop, repaintLogicalBottom);
        };
        auto* layoutState = layoutContext->layoutState();
        layoutContent(layoutState && layoutState->lineClamp() ? RelayoutChildren::Yes : relayoutChildren);
        auto layoutContentAgain = [&] {
            for (CheckedRef descendant : descendantsOfType<RenderBox>(root))
                descendant->setNeedsLayout(MarkingBehavior::OnlyThis);
            layoutContent(RelayoutChildren::Yes);
        };
        auto clampAtAutoClampPointIfNeeded = [&] {
            auto autoClampPoints = lineClampUpdater.autoClampPoints();
            if (autoClampPoints.isEmpty())
                return false;
            // Laid out clamped, block-end margins may still take the root past the block size limit, where the clamp point is the previous one.
            do {
                lineClampUpdater.setAutoClampPoint(autoClampPoints.takeLast());
                layoutContentAgain();
            } while (!autoClampPoints.isEmpty() && !lineClampUpdater.fitsAutoClampBlockSizeLimit());
            return true;
        };
        auto didClamp = clampAtAutoClampPointIfNeeded();
        if (!didClamp && lineClampUpdater.isAutoLineClampRoot() && lineClampUpdater.hasConstrainedTextWrapContent()) {
            lineClampUpdater.setIsStableTextWrap(false);
            layoutContentAgain();
            clampAtAutoClampPointIfNeeded();
        } else if (!didClamp && lineClampUpdater.isLineClampRoot() && LineClampUpdater::contentFitsWithinMaximumLines(root)) {
            // Nothing gets clamped, but this is still a line-clamp container (e.g. its floats are clipped to its block-end content
            // edge), so the content is laid out again with no limit on the number of lines instead of without line-clamp.
            lineClampUpdater.setMaximumLines(std::numeric_limits<size_t>::max());
            layoutContentAgain();
        }
    }
    layoutContext->setTextBoxTrim(textBoxTrimAround);
}

// Its overflow, whose content area ends where its content does, before its block size, its out-of-flow boxes, laid out again when its block
// size changed, where it starts in the pages, its layer transform and its paint invalidation, once it has its size (RenderBlockFlow::layoutBlock).
void BlockLayout::finishRootLayout(RenderBlockFlow& root, LayoutUnit afterPaddingEdge, LayoutUnit previousBlockSize, RelayoutChildren relayoutChildren, LayoutRepainter& repainter, LayoutUnit repaintLogicalTop, LayoutUnit repaintLogicalBottom)
{
    {
        auto statePusher = LayoutStateMaintainer { root, root.locationOffset(), layoutStateIsFlipped(root) };
        auto contentArea = root.blockStartRelativeContentBoxRect();
        if (root.writingMode().isHorizontal())
            contentArea.shiftMaxYEdgeTo(afterPaddingEdge - root.paddingAfter());
        else
            contentArea.shiftMaxXEdgeTo(afterPaddingEdge - root.paddingAfter());
        root.updateInFlowDescendantTransformsAfterLayout();
        root.computeInFlowOverflow(contentArea, root.isHorizontalWritingMode() ? RenderBox::ComputeOverflowOptions::MarginsExtendContentAreaX : RenderBox::ComputeOverflowOptions::MarginsExtendContentAreaY);
        BlockLayout { root }.layoutOutOfFlowBoxes(root, previousBlockSize != root.logicalHeight() ? RelayoutChildren::Yes : relayoutChildren);
    }
    // Where it starts in the pages, which tells its container to lay it out again when that changes (RenderBlock::markForPaginationRelayoutIfNeeded).
    if (auto* layoutState = root.view().frameView().layoutContext().layoutState(); layoutState && layoutState->pageLogicalHeight())
        root.setPageLogicalOffset(layoutState->pageLogicalOffset(&root, root.logicalTop()));
    root.updateLayerTransform();
    if (!repainter.repaintAfterLayout())
        root.repaintInlineContentAfterLayout(repaintLogicalTop, repaintLogicalBottom);
}

// -webkit-line-clamp counts the lines of the content of a -webkit-box every time it gets laid out (RenderBlockFlow::layoutBlock).
static bool countsLegacyLineClampLines(const RenderBlockFlow& root)
{
    auto* layoutState = root.view().frameView().layoutContext().layoutState();
    return layoutState && layoutState->legacyLineClamp() && !root.isFieldset();
}

// Like RenderBlockFlow::layoutBlock for an item of a flex or grid container, a -webkit-box or a MathML box, or a box its owner places apart
// from the normal flow (a text control's placeholder, a fieldset's rendered legend, a list item's outside marker, a table caption, the shadow
// content of a replaced element), whose container gave it its inline
// size (css-flexbox-1 §9.4, §9.7, css-grid-2 §11.3), or whose own inline size, minimum and maximum, preferred aspect ratio and content in its
// grid area or its container give it its inline size, and its block size, or whose own block size, minimum and maximum, preferred aspect ratio
// and content give it its block size (CSS 2.2 §10.6.3): its content at that inline size, laid out again when the size or the border and padding
// changed (RenderBlock::recomputeLogicalWidth), and aligned in its block size, the content block size a flex container reads back
// (RenderFlexibleBox::setFlexItemContentLogicalHeightFromLayout), its margins from its style, auto ones as zero, which its container resolves
// when it aligns it (css-flexbox-1 §8.1, css-grid-2 §11.2), its overflow, which its content area ends where its content does, its out-of-flow
// boxes, and its paint invalidation.
CheckedPtr<RenderBlockFlow> BlockLayout::blockFormattingContextRoot(RenderBlock& blockContainer)
{
    for (CheckedPtr<RenderElement> ancestor = &blockContainer; ancestor; ancestor = ancestor->parent()) {
        // A block-level box in an inline box is in the block formatting context of the block container whose inline content it is in.
        if (ancestor->isInlineBox())
            continue;
        CheckedPtr root = dynamicDowncast<RenderBlockFlow>(*ancestor);
        if (!root)
            return nullptr;
        if (!root->createsNewFormattingContext() && !root->isRenderView())
            continue;
        // Not SVG text, which SVG lays out, a list box, which draws its options itself, or a column set, which has no content.
        if (root->isRenderSVGText() || root->isRenderListBox() || root->isRenderMultiColumnSet())
            return nullptr;
        return root;
    }
    return nullptr;
}

bool BlockLayout::placesOutOfFlowBox(const RenderBox& box)
{
    // Not one it sizes, which it places itself (layoutOutOfFlowIndependentFormattingContext), nor a form control, whose own code sizes it.
    return is<RenderBlockFlow>(box) && box.isOutOfFlowPositioned() && !box.overridingBorderBoxLogicalWidth() && !Layout::BlockFormattingUtils::isFormControlBlockContainer(box);
}

void BlockLayout::layoutBlockContainer(RenderBlockFlow& box, RelayoutChildren relayoutChildren)
{
    // The block formatting context lays out the out-of-flow box whole, its movement included.
    if (placesOutOfFlowBox(box))
        return layoutOutOfFlowBox(box, relayoutChildren);
    if (relayoutChildren == RelayoutChildren::No && simplifiedLayout(box))
        return;
    if (CheckedPtr cell = dynamicDowncast<RenderTableCell>(box))
        return layoutTableCell(*cell, relayoutChildren);
    if (is<RenderView>(box) || box.type() == RenderObject::Type::SVGForeignObject || box.type() == RenderObject::Type::LegacySVGForeignObject)
        return layoutViewOrForeignObject(box, relayoutChildren);
    if (Layout::BlockFormattingUtils::isFormControlBlockContainer(box))
        return layoutFormControl(box, relayoutChildren);
    layoutItem(box, relayoutChildren);
}

// Whether its owner or the formatting context of its parent lays the box out apart from the normal flow of its parent: a placeholder, a
// rendered legend, an outside marker, a table caption, the shadow content of a replaced element, a float or an inline-block, or a block
// formatting context root in the normal flow of content the block formatting context lays out.
static bool isLaidOutApartFromItsParentFlow(const RenderBlockFlow& box)
{
    if (box.isExcludedFromNormalLayout() || box.isRenderTableCaption() || is<RenderReplaced>(box.parent()) || box.isFloating() || box.isInline())
        return true;
    if (box.isOutOfFlowPositioned())
        return false;
    // A block-level box in an inline box is in the block formatting context of the block container whose inline content it is in.
    CheckedPtr<RenderElement> parent = box.parent();
    while (parent && parent->isInlineBox())
        parent = parent->parent();
    CheckedPtr parentBlockContainer = dynamicDowncast<RenderBlockFlow>(parent);
    return parentBlockContainer && BlockLayout::blockFormattingContextRoot(*parentBlockContainer);
}

void BlockLayout::layoutItem(RenderBlockFlow& root, RelayoutChildren relayoutChildren)
{
    auto repainter = LayoutRepainter { root };
    root.dirtyForLayoutFromPercentageHeightDescendantsIfBasisChanged();
    invalidateIntrinsicInlineSizesIfPercentageBasisChanged(root);
    if (countsLegacyLineClampLines(root))
        relayoutChildren = RelayoutChildren::Yes;
    // The parent, or for an inline-block in an inline box, its containing block.
    CheckedRef<RenderBox> container = is<RenderBox>(root.parent()) ? downcast<RenderBox>(*root.parent()) : *root.containingBlock();
    // A box its owner places, apart from the normal flow of its parent, is not an item of its parent.
    auto isPlacedByOwner = isLaidOutApartFromItsParentFlow(root);
    CheckedPtr flexContainer = isPlacedByOwner ? nullptr : dynamicDowncast<RenderFlexibleBox>(container);
    CheckedPtr deprecatedFlexBox = isPlacedByOwner ? nullptr : dynamicDowncast<RenderDeprecatedFlexibleBox>(container);
    auto isGridItem = !isPlacedByOwner && is<RenderGrid>(container);
    // A child of a -webkit-box or of a MathML box, but a float, and a box its owner places get their inline margins like a block-level box,
    // which auto margins and the -webkit-center, -webkit-left and -webkit-right values of text-align move it with, but for the end margin of
    // one that is over-constrained, and keep them when the -webkit-box flexes it (RenderBox::computeLogicalWidth).
    auto hasBlockLevelInlineMargins = [&] {
        // An outside marker's auto margins are zero, like an inline-block's (BlockFormattingContext::layoutOutsideMarker).
        if (root.isFloating() || root.isInline() || root.isOutsideListMarker())
            return false;
        if (isPlacedByOwner)
            return true;
#if ENABLE(MATHML)
        if (container->isRenderMathMLBlock())
            return true;
#endif
        return !!deprecatedFlexBox;
    }();
    CheckedRef style = root.style();
    auto writingMode = root.writingMode();
    auto containingBlockWritingMode = container->writingMode();
    // An orthogonal item has its block axis in the inline axis of its container, and its inline axis in the block axis (css-writing-modes-4 §7.3).
    auto isOrthogonal = writingMode.isOrthogonal(containingBlockWritingMode);
    auto containingBlockInlineSize = std::max(0_lu, root.containingBlockLogicalWidthForContent());
    auto margin = [&](auto& length) {
        return length.isAuto() ? 0_lu : Style::evaluateMinimum<LayoutUnit>(length, containingBlockInlineSize, style->usedZoomForLength());
    };
    auto borderAndPaddingInlineSize = root.borderAndPaddingLogicalWidth();
    auto borderAndPaddingBlockSize = root.borderAndPaddingLogicalHeight();
    // Its own block size, minimum and maximum, whose percentages resolve against its grid area or the definite block size of its flex
    // container, or the one its flex container gives it to resolve them against (css-flexbox-1 §9.8, css-grid-2 §11.1,
    // RenderBox::computePercentageLogicalHeight), the inline size of its grid area or container for an orthogonal item, but not when its flex
    // container measures its content block size, which they behave as auto for (FlexIntegrationUtils::computeBlockAxisContentSizeForFlexItem).
    auto percentageBasis = [&] -> std::optional<LayoutUnit> {
        if (flexContainer && root.view().frameView().layoutContext().isPercentHeightResolveDisabledFor(root))
            return { };
        if (isOrthogonal) {
            if (auto containingBlockContentInlineSize = root.overridingContainingBlockContentLogicalWidth())
                return *containingBlockContentInlineSize;
            return containingBlockInlineSize;
        }
        if (auto containingBlockContentBlockSize = root.overridingContainingBlockContentLogicalHeight())
            return *containingBlockContentBlockSize;
        return container->availableLogicalHeightForPercentageComputation();
    }();
    // stretch fits its margin box in that block size, its auto margins as zero, and -webkit-fill-available its border box in the available
    // block size of its container (css-sizing-4 §3.1, RenderBox::computeSizingKeywordLogicalContentHeightUsing).
    auto stretchFitBorderBoxBlockSizes = [&] {
        auto blockMargins = margin(style->marginBefore(writingMode)) + margin(style->marginAfter(writingMode));
        auto stretch = percentageBasis.transform([&](auto percentageBasis) {
            return std::max(0_lu, percentageBasis - blockMargins);
        });
        auto fillAvailable = isOrthogonal ? stretch : std::optional { container->availableLogicalHeight(AvailableLogicalHeightType::ExcludeMarginBorderPadding) };
        return Layout::StretchFitBorderBoxBlockSizes { .stretch = stretch, .fillAvailable = fillAvailable, .stretchFunctionMargins = blockMargins };
    }();
    // Its inline margins, auto ones as zero, but not those of a flex item its flex container gave its inline size, which keeps the ones the
    // flex container gave it (RenderBox::computeLogicalWidth). Unlike in the render tree, text-align: -webkit-center does not move it with its
    // margins, as it does not apply to flex and grid items (css-text-3 §6.1, RenderBox::computeInlineDirectionMargins).
    if (!hasBlockLevelInlineMargins && (!flexContainer || !root.overridingBorderBoxLogicalWidth())) {
        root.setMarginStart(margin(style->marginStart(containingBlockWritingMode)), containingBlockWritingMode);
        root.setMarginEnd(margin(style->marginEnd(containingBlockWritingMode)), containingBlockWritingMode);
    }
    auto borderBoxInlineSize = [&] {
        if (auto borderBoxInlineSize = root.overridingBorderBoxLogicalWidth())
            return *borderBoxInlineSize;
        // A preferred aspect ratio gives an auto inline size from a definite block size, or the one its container gives it, but not to a grid
        // item justify-self stretches (css-sizing-4 §5.1, RenderBox::shouldComputeLogicalWidthFromAspectRatio), and the min-content and
        // max-content sizes of the box, floored by the min-content size of its content when its min inline size is auto.
        auto aspectRatioBorderBoxInlineSize = [&] -> std::optional<LayoutUnit> {
            if (isGridItem && root.hasStretchedLogicalWidth(StretchingMode::Explicit))
                return { };
            if (auto borderBoxBlockSize = root.overridingBorderBoxLogicalHeight())
                return Layout::BlockFormattingUtils::aspectRatioBorderBoxInlineSize(root, *borderBoxBlockSize, borderAndPaddingInlineSize, borderAndPaddingBlockSize);
            return Layout::BlockFormattingUtils::aspectRatioBorderBoxInlineSize(root, borderAndPaddingInlineSize, borderAndPaddingBlockSize, percentageBasis, stretchFitBorderBoxBlockSizes, writingMode);
        }();
        // Its own inline size, minimum and maximum, fit-content but in a single-line column flex container that stretches it, or when
        // justify-self stretches it in its grid area (css-flexbox-1 §9.4, css-grid-2 §11.3, RenderBox::computeLogicalWidth).
        auto contentInlineSizes = [&] -> std::optional<Layout::IntrinsicWidthConstraints> {
            auto fitsContent = style->logicalWidth(writingMode).isAuto() && Layout::BlockFormattingUtils::autoInlineSizeFitsContent(root, container->style());
            if (!Layout::BlockFormattingUtils::hasIntrinsicInlineSize(root, writingMode) && !fitsContent && !Layout::BlockFormattingUtils::hasAspectRatioAutomaticMinimumInlineSize(root, aspectRatioBorderBoxInlineSize, writingMode))
                return { };
            auto sizes = BlockIntegrationUtils::independentFormattingContextIntrinsicInlineSizes(root, borderAndPaddingInlineSize);
            if (!aspectRatioBorderBoxInlineSize)
                return sizes;
            return Layout::BlockFormattingUtils::aspectRatioContentInlineSizes(root, std::max(0_lu, *aspectRatioBorderBoxInlineSize - borderAndPaddingInlineSize), sizes, borderAndPaddingInlineSize, writingMode);
        }();
        auto aspectRatioInlineSizeLimits = std::optional<std::pair<LayoutUnit, LayoutUnit>> { };
        if (!style->logicalWidth(writingMode).isSpecified())
            aspectRatioInlineSizeLimits = Layout::BlockFormattingUtils::aspectRatioInlineSizeLimits(root, borderAndPaddingInlineSize, borderAndPaddingBlockSize, percentageBasis, stretchFitBorderBoxBlockSizes, writingMode);
        // An orthogonal item fits its content into the available inline space, the block size of its grid area or container, or the initial
        // containing block's when that is indefinite, in its own writing mode, its margin percentages resolving against the inline size of its
        // container (css-writing-modes-4 §7.3.1, RenderBox::perpendicularContainingBlockLogicalHeight).
        if (isOrthogonal) {
            auto availableInlineSpace = root.perpendicularContainingBlockLogicalHeight();
            return Layout::BlockFormattingUtils::inlineSizeAndMargins(root, borderAndPaddingInlineSize, availableInlineSpace, style.get(), contentInlineSizes, aspectRatioInlineSizeLimits, aspectRatioBorderBoxInlineSize, availableInlineSpace, containingBlockInlineSize).borderBoxInlineSize;
        }
        auto inlineSizeAndMargins = Layout::BlockFormattingUtils::inlineSizeAndMargins(root, borderAndPaddingInlineSize, containingBlockInlineSize, container->style(), contentInlineSizes, aspectRatioInlineSizeLimits, aspectRatioBorderBoxInlineSize);
        if (hasBlockLevelInlineMargins) {
            root.setMarginStart(inlineSizeAndMargins.marginStart, containingBlockWritingMode);
            root.setMarginEnd(inlineSizeAndMargins.marginEnd, containingBlockWritingMode);
        }
        return inlineSizeAndMargins.borderBoxInlineSize;
    }();
    if (root.logicalWidth() != borderBoxInlineSize || root.hasBorderOrPaddingLogicalWidthChanged())
        relayoutChildren = RelayoutChildren::Yes;
    root.setLogicalWidth(borderBoxInlineSize);
    root.setShouldForceRelayoutChildren(false);
    auto previousHeight = root.logicalHeight();
    root.resetLogicalHeightBeforeLayoutIfNeeded();
    // Size containment sizes it as if it had no content, but for its contain-intrinsic-size (css-contain-2 §3.2), which is the content block
    // size a flex container reads (RenderBox::updateLogicalHeight).
    auto intrinsicBorderBoxBlockSize = [&](LayoutUnit contentBorderBoxBlockSize) {
        if (!root.shouldApplySizeContainment())
            return contentBorderBoxBlockSize;
        auto borderAndPadding = root.RenderBox::borderBefore() + root.RenderBox::paddingBefore() + root.RenderBox::borderAfter() + root.RenderBox::paddingAfter();
        return root.explicitIntrinsicInnerLogicalHeight().value_or(0_lu) + borderAndPadding + root.scrollbarLogicalHeight();
    };
    // The flex basis a flex container measures it with stands in for its own block size (css-flexbox-1 §9.2, RenderBox::computeLogicalHeight).
    auto preferredBlockSize = flexContainer ? root.overridingLogicalHeightForFlexBasisComputation().value_or(style->logicalHeight(writingMode)) : style->logicalHeight(writingMode);
    // A child of a horizontal -webkit-box with an auto block size fills its content box, margins aside, whatever its minimum and maximum, once
    // the -webkit-box stretches its children (RenderBox::computeLogicalHeight).
    auto stretchedBorderBoxBlockSize = [&] -> std::optional<LayoutUnit> {
        if (!deprecatedFlexBox || !preferredBlockSize.isAuto() || deprecatedFlexBox->style().boxOrient() != BoxOrient::Horizontal || !deprecatedFlexBox->isStretchingChildren())
            return { };
        return deprecatedFlexBox->contentBoxLogicalHeight() - margin(style->marginBefore(writingMode)) - margin(style->marginAfter(writingMode));
    }();
    // The border a fieldset's rendered legend adds is part of its block size of its own, like content (BlockFormattingContext::computeBlockSize).
    auto fieldsetIntrinsicBorder = LayoutUnit { };
    auto usedBorderBoxBlockSize = [&](LayoutUnit intrinsicBorderBoxBlockSize) {
        if (auto borderBoxBlockSize = root.overridingBorderBoxLogicalHeight())
            return *borderBoxBlockSize;
        if (stretchedBorderBoxBlockSize)
            return *stretchedBorderBoxBlockSize;
        auto borderAndPaddingBlockSizeWithoutLegend = borderAndPaddingBlockSize - fieldsetIntrinsicBorder;
        auto contentBlockSize = intrinsicBorderBoxBlockSize - borderAndPaddingBlockSizeWithoutLegend;
        // A preferred aspect ratio gives an automatic block size of its own from the inline size, the one it is measured with too, and with an
        // automatic minimum block size, a content-based one in the axis the ratio gives the size of, its content block size capped by its
        // maximum (css-sizing-4 §5.1, §5.1.2), which the legend's border adds to, like content, since the computed block size is auto (HTML,
        // the fieldset and legend elements).
        if (auto aspectRatioBlockSize = Layout::BlockFormattingUtils::aspectRatioBorderBoxBlockSize(root, root.logicalWidth(), borderAndPaddingInlineSize, borderAndPaddingBlockSize, percentageBasis, stretchFitBorderBoxBlockSizes, writingMode, std::max(0_lu, intrinsicBorderBoxBlockSize - borderAndPaddingBlockSize)))
            return *aspectRatioBlockSize;
        // In a flex item, a calc-size() with a keyword basis resolves the percentages in its calculation against the block size of its container
        // also while its flex container measures its content, and on flex-basis an auto basis is the block size property, which auto on flex-basis
        // retrieves (css-flexbox-1 §7.2.3), unless that is auto too or the same calc-size() (RenderBox::computeLogicalHeightUsingGeneric,
        // computeSizingKeywordLogicalContentHeightUsingGeneric).
        if (flexContainer && preferredBlockSize.isCalcSize() && !preferredBlockSize.isSpecified()) {
            auto basisContentBlockSize = contentBlockSize;
            auto& blockSizeProperty = style->logicalHeight(writingMode);
            auto basisIsBlockSizeProperty = root.overridingLogicalHeightForFlexBasisComputation() && preferredBlockSize.isAuto()
                && (!blockSizeProperty.isAuto() || blockSizeProperty.isCalcSize()) && !(blockSizeProperty == preferredBlockSize);
            if (basisIsBlockSizeProperty)
                basisContentBlockSize = Layout::BlockFormattingUtils::borderBoxBlockSize(root, blockSizeProperty, borderAndPaddingBlockSizeWithoutLegend, contentBlockSize, percentageBasis, stretchFitBorderBoxBlockSizes, writingMode) - borderAndPaddingBlockSizeWithoutLegend;
            auto calcPercentageBasis = percentageBasis ? *percentageBasis : container->availableLogicalHeightForPercentageComputation().value_or(0_lu);
            auto calcSizeBorderBoxBlockSize = Layout::BlockFormattingUtils::calcSizeBorderBoxSize(preferredBlockSize.calcSize(), style.get(), basisContentBlockSize + borderAndPaddingBlockSizeWithoutLegend, borderAndPaddingBlockSizeWithoutLegend, calcPercentageBasis);
            return Layout::BlockFormattingUtils::borderBoxBlockSize(root, Style::PreferredSize { CSS::Keyword::Auto { } }, borderAndPaddingBlockSizeWithoutLegend, calcSizeBorderBoxBlockSize - borderAndPaddingBlockSizeWithoutLegend, percentageBasis, stretchFitBorderBoxBlockSizes, writingMode);
        }
        return Layout::BlockFormattingUtils::borderBoxBlockSize(root, preferredBlockSize, borderAndPaddingBlockSizeWithoutLegend, contentBlockSize, percentageBasis, stretchFitBorderBoxBlockSizes, writingMode, Layout::BlockFormattingUtils::ContainingBlockIsTableCell::No);
    };
    auto borderBoxBlockSizeForContent = Function<LayoutUnit(LayoutUnit)> { [&](LayoutUnit contentBorderBoxBlockSize) {
        return usedBorderBoxBlockSize(intrinsicBorderBoxBlockSize(contentBorderBoxBlockSize));
    } };
    auto repaintLogicalTop = LayoutUnit { };
    auto repaintLogicalBottom = LayoutUnit { };
    {
        auto statePusher = LayoutStateMaintainer { root, root.locationOffset(), layoutStateIsFlipped(root) };
        // The values its container reads when it looks at its margins, which do not collapse with the container's.
        root.initMaxMarginValues();
        root.setHasMarginBeforeQuirk(style->marginBefore().hasQuirk());
        root.setHasMarginAfterQuirk(style->marginAfter().hasQuirk());
        root.setPaginationStrut(0);
        root.preparePaginationBeforeBlockLayout(relayoutChildren);
        // A fieldset puts its rendered legend in its block-start border, which grows to take it.
        if (root.isFieldset()) {
            BlockLayout { root }.layoutRenderedLegend(relayoutChildren);
            borderAndPaddingBlockSize = root.borderAndPaddingLogicalHeight();
            fieldsetIntrinsicBorder = root.intrinsicBorderForFieldset();
        }
        // The columns of a multi-column container are as tall as its definite content box, which the rendered legend of a fieldset took its
        // part of (HTML, the fieldset and legend elements), unlike in the render tree, which sizes the columns before it lays out the legend,
        // with the border the legend added in the layout before (RenderBlockFlow::checkForPaginationLogicalHeightChange).
        auto columnHeightAvailable = [&] -> LayoutUnit {
            if (!root.multiColumnFlow())
                return { };
            auto borderPaddingAndScrollbarBlockSize = borderAndPaddingBlockSize + root.scrollbarLogicalHeight();
            if (auto borderBoxBlockSize = root.overridingBorderBoxLogicalHeight())
                return std::max(0_lu, *borderBoxBlockSize - borderPaddingAndScrollbarBlockSize);
            if (Layout::BlockFormattingUtils::blockSizeBehavesAsAuto(preferredBlockSize, percentageBasis) && !stretchedBorderBoxBlockSize && !style->aspectRatio().hasRatio())
                return { };
            return std::max(0_lu, usedBorderBoxBlockSize(borderPaddingAndScrollbarBlockSize) - borderPaddingAndScrollbarBlockSize);
        }();
        if (updateColumnSizes(root, columnHeightAvailable))
            relayoutChildren = RelayoutChildren::Yes;
        layoutRootContent(root, relayoutChildren, &borderBoxBlockSizeForContent, repaintLogicalTop, repaintLogicalBottom);
    }
    // Its content area ends where its content does, before its block size (RenderBlockFlow::layoutBlock).
    auto afterPaddingEdge = root.paddingBoxLogicalBottom();
    auto contentBorderBoxBlockSize = root.logicalHeight();
    root.setLogicalHeight(intrinsicBorderBoxBlockSize(contentBorderBoxBlockSize));
    if (flexContainer)
        flexContainer->setFlexItemContentLogicalHeightFromLayout(root, root.contentBoxLogicalHeight());
    // Its container lays it out again when the block size its percentages and stretch resolve against changes.
    auto dependsOnPercentageBasis = [](auto& size) {
        return size.isPercentOrCalculated() || size.isStretch();
    };
    if (CheckedPtr block = dynamicDowncast<RenderBlock>(container); block && !root.overridingBorderBoxLogicalHeight()
        && (dependsOnPercentageBasis(preferredBlockSize) || dependsOnPercentageBasis(style->logicalMinHeight(writingMode)) || dependsOnPercentageBasis(style->logicalMaxHeight(writingMode))))
        block->addPercentHeightDescendant(root);
    auto borderBoxBlockSize = usedBorderBoxBlockSize(root.logicalHeight());
    root.setLogicalHeight(borderBoxBlockSize);
    // The inline margins of an orthogonal box that gets them like a block-level box are in its block axis, which auto margins center it in
    // with its block size (RenderBox::computeLogicalHeight).
    if (isOrthogonal && hasBlockLevelInlineMargins) {
        auto [marginStart, marginEnd] = Layout::BlockFormattingUtils::inlineMargins(root, borderBoxBlockSize, containingBlockInlineSize, container->style());
        root.setMarginStart(marginStart, containingBlockWritingMode);
        root.setMarginEnd(marginEnd, containingBlockWritingMode);
    }
    // align-content moves its content as a unit in its content box (css-align-3 §5.4), where the block formatting context laid it out already,
    // and its scrollable overflow with it.
    if (!style->alignContent().isNormal()) {
        auto alignContentShift = Layout::BlockFormattingUtils::alignContentShift(root, borderBoxBlockSize - contentBorderBoxBlockSize);
        afterPaddingEdge += alignContentShift;
        root.setAlignContentShiftForOverflow(alignContentShift);
    } else
        root.setAlignContentShiftForOverflow({ });
    root.setMarginBefore(root.usedStyle().marginBefore(containingBlockWritingMode, containingBlockInlineSize).valueOrZero(), containingBlockWritingMode);
    root.setMarginAfter(root.usedStyle().marginAfter(containingBlockWritingMode, containingBlockInlineSize).valueOrZero(), containingBlockWritingMode);
    finishRootLayout(root, afterPaddingEdge, previousHeight, relayoutChildren, repainter, repaintLogicalTop, repaintLogicalBottom);
}

// Like RenderBlockFlow::layoutBlock for a table cell, whose table gave it its inline size (CSS 2.2 §17.5.2, RenderTableCell::setCellLogicalWidth),
// and whose row gives it its block size from that of its content after this (RenderTableSection::layoutRows): its content at that inline size,
// laid out again when the size or the border and padding changed (RenderBlock::recomputeLogicalWidth), below the padding vertical-align gives
// it (RenderTableCell::computeIntrinsicPadding), its block size from its content, its overflow, its out-of-flow boxes, and its paint
// invalidation. A cell orthogonal to its table gets its block size from the table, which is the inline size of the column, and its inline size
// from its row, the block size of the row; the table measures it for the column first, at the inline size that fits its content into the
// available inline space (css-writing-modes-4 §7.3.1), like any orthogonal box, and reads its content block size back
// (RenderTableCell::minLogicalWidthForColumnSizing, computeLogicalHeight).
void BlockLayout::layoutTableCell(RenderTableCell& cell, RelayoutChildren relayoutChildren)
{
    auto repainter = LayoutRepainter { cell };
    cell.dirtyForLayoutFromPercentageHeightDescendantsIfBasisChanged();
    invalidateIntrinsicInlineSizesIfPercentageBasisChanged(cell);
    if (countsLegacyLineClampLines(cell))
        relayoutChildren = RelayoutChildren::Yes;
    auto previousInlineSize = cell.logicalWidth();
    if (auto borderBoxInlineSize = cell.overridingBorderBoxLogicalWidth())
        cell.setLogicalWidth(*borderBoxInlineSize);
    else if (cell.isComputingPreferredSize()) {
        auto borderAndPaddingInlineSize = cell.borderAndPaddingLogicalWidth();
        auto availableInlineSpace = cell.perpendicularContainingBlockLogicalHeight();
        auto contentInlineSizes = BlockIntegrationUtils::independentFormattingContextIntrinsicInlineSizes(cell, borderAndPaddingInlineSize);
        auto containingBlockInlineSize = std::max(0_lu, static_cast<RenderBox&>(cell).containingBlockLogicalWidthForContent());
        cell.setLogicalWidth(Layout::BlockFormattingUtils::inlineSizeAndMargins(cell, borderAndPaddingInlineSize, availableInlineSpace, cell.style(), contentInlineSizes, { }, { }, availableInlineSpace, containingBlockInlineSize).borderBoxInlineSize);
    }
    if (cell.logicalWidth() != previousInlineSize || cell.hasBorderOrPaddingLogicalWidthChanged())
        relayoutChildren = RelayoutChildren::Yes;
    cell.setShouldForceRelayoutChildren(false);
    // The columns of a multi-column cell are as tall as its content, its row giving it its block size after it (RenderTableCell::computeLogicalHeight).
    if (updateColumnSizes(cell, { }))
        relayoutChildren = RelayoutChildren::Yes;
    auto previousHeight = cell.logicalHeight();
    cell.resetLogicalHeightBeforeLayoutIfNeeded();
    auto repaintLogicalTop = LayoutUnit { };
    auto repaintLogicalBottom = LayoutUnit { };
    {
        auto statePusher = LayoutStateMaintainer { cell, cell.locationOffset(), layoutStateIsFlipped(cell) };
        cell.preparePaginationBeforeBlockLayout(relayoutChildren);
        layoutRootContent(cell, relayoutChildren, nullptr, repaintLogicalTop, repaintLogicalBottom);
    }
    auto afterPaddingEdge = cell.paddingBoxLogicalBottom();
    if (cell.isOrthogonal())
        cell.setLogicalHeight(static_cast<RenderBox&>(cell).computeLogicalHeight(cell.logicalHeight(), cell.logicalTop()).extent);
    cell.setMarginBefore({ });
    cell.setMarginAfter({ });
    finishRootLayout(cell, afterPaddingEdge, previousHeight, relayoutChildren, repainter, repaintLogicalTop, repaintLogicalBottom);
}

// An out-of-flow box whose containing block's own layout lays it out: its size and position from its containing block and its static position, its
// content, its overflow, its out-of-flow boxes and its paint invalidation, the way the block formatting context lays out the out-of-flow boxes of the
// containing blocks it lays out (CSS 2.2 §10.3.7, §10.6.4, css-position-3 §4): a block container, or a table, a flex or a grid container, a replaced
// element or a form control, whose own formatting context lays it out (BlockFormattingContext::layoutOutOfFlowIndependentFormattingContext), also in
// fragmented content, where the commit gives it the fragmentainers it spans (RenderFragmentedFlow::setFragmentRangeForBox). The box is laid out when
// its containing block lays out its content again, when it needs it, and when its static position may have moved: from a box between them, or in a
// flex container, which aligns it with its content (flexStaticPositionAlignments). The block formatting context aligns the box in a flex container
// and places it in its grid area itself. When only the fixed positioned boxes are laid out (RenderBlock::simplifiedLayout), so is one that needs it,
// and a fixed positioned one whose static position may have moved with an absolutely positioned box it is in (markFixedPositionBoxForLayoutIfNeeded).
// content-visibility skips the ones in a box whose content it skips, which keep their layout.
void BlockLayout::layoutOutOfFlowBoxOfOtherFormattingContext(RenderBox& outOfFlowBox, const RenderBlock& containingBlock, RelayoutChildren relayoutChildren, FixedPositionObjectsOnly fixedPositionObjectsOnly)
{
    if (containingBlock.layoutContext().isSkippedContentRootForLayout(containingBlock)) {
        outOfFlowBox.clearNeedsLayoutForSkippedContent();
        return;
    }
    CheckedRef style = outOfFlowBox.style();
    auto isHorizontalWritingMode = containingBlock.isHorizontalWritingMode();
    auto hasStaticPosition = style->hasStaticBlockPosition(isHorizontalWritingMode) || style->hasStaticInlinePosition(isHorizontalWritingMode);
    auto needsLayout = [&] {
        if (outOfFlowBox.needsLayout())
            return true;
        if (fixedPositionObjectsOnly == FixedPositionObjectsOnly::Yes)
            return outOfFlowBox.isFixedPositioned() && hasStaticPosition;
        if (relayoutChildren == RelayoutChildren::Yes || is<RenderFlexibleBox>(outOfFlowBox.parent()))
            return true;
        return outOfFlowBox.parent() != &containingBlock && hasStaticPosition;
    };
    if (!needsLayout())
        return;
    // Like RenderElement::layoutIfNeeded and RenderBlock::layout around the box's own layout, which clear its layout bits.
    auto scope = LayoutScope { outOfFlowBox };
    // In the block formatting context of the box, or of the nearest block container around it, which is in the fragmented flow it is in.
    CheckedPtr root = dynamicDowncast<RenderBlockFlow>(outOfFlowBox);
    for (CheckedPtr<RenderElement> ancestor = outOfFlowBox.parent(); !root && ancestor; ancestor = ancestor->parent())
        root = dynamicDowncast<RenderBlockFlow>(*ancestor);
    auto paintInvalidation = PaintInvalidation { };
    BlockLayout { *root }.layoutOutOfFlowBoxes(containingBlock, paintInvalidation, relayoutChildren, &outOfFlowBox);
}

void BlockLayout::layoutOutOfFlowBox(RenderBlockFlow& box, RelayoutChildren relayoutChildren)
{
    auto paintInvalidation = PaintInvalidation { };
    BlockLayout { box }.layoutOutOfFlowBoxes(*box.containingBlock(), paintInvalidation, relayoutChildren, &box);
}

// Like RenderBlockFlow::layoutBlock for a form control block container, whose own code sizes it, at the inline size its formatting context gives
// it, and the block size its theme, its rows or its inner text give it (RenderTextControl::computeLogicalHeight, RenderProgress::computeLogicalHeight),
// and which adjusts its content once the block formatting context laid it out (RenderTextControlSingleLine::layout): its placeholder, which it
// lays out itself (RenderTextControl::layoutExcludedChildren), its content, if any, at that inline size, laid out again when the size or the
// border and padding changed, aligned in its block size but in an input, its overflow, its out-of-flow boxes, and its paint invalidation.
void BlockLayout::layoutFormControl(RenderBlockFlow& control, RelayoutChildren relayoutChildren)
{
    auto repainter = LayoutRepainter { control };
    control.dirtyForLayoutFromPercentageHeightDescendantsIfBasisChanged();
    invalidateIntrinsicInlineSizesIfPercentageBasisChanged(control);
    auto previousInlineSize = control.logicalWidth();
    control.updateLogicalWidth();
    if (control.logicalWidth() != previousInlineSize || control.hasBorderOrPaddingLogicalWidthChanged())
        relayoutChildren = RelayoutChildren::Yes;
    control.setShouldForceRelayoutChildren(false);
    auto previousHeight = control.logicalHeight();
    control.resetLogicalHeightBeforeLayoutIfNeeded();
    auto repaintLogicalTop = LayoutUnit { };
    auto repaintLogicalBottom = LayoutUnit { };
    {
        auto statePusher = LayoutStateMaintainer { control, control.locationOffset(), layoutStateIsFlipped(control) };
        CheckedRef style = control.style();
        control.initMaxMarginValues();
        control.setHasMarginBeforeQuirk(style->marginBefore().hasQuirk());
        control.setHasMarginAfterQuirk(style->marginAfter().hasQuirk());
        control.setPaginationStrut(0);
        control.preparePaginationBeforeBlockLayout(relayoutChildren);
        // The block formatting context lays out the placeholder of a text control whose content it lays out (BlockFormattingContext::layoutTextControlContent).
        if (!control.isRenderTextControl())
            control.layoutExcludedChildren(relayoutChildren);
        if (control.firstChild())
            layoutRootContent(control, relayoutChildren, nullptr, repaintLogicalTop, repaintLogicalBottom);
        else {
            control.clearNeedsLayout();
            control.setLogicalHeight(control.borderAndPaddingLogicalHeight() + control.scrollbarLogicalHeight() + (control.hasLineIfEmpty() ? control.lineHeight() : 0_lu));
        }
    }
    auto afterPaddingEdge = control.paddingBoxLogicalBottom();
    auto contentBorderBoxBlockSize = control.logicalHeight();
    control.updateLogicalHeight();
    // The block formatting context laid its content out where align-content puts it, which moves its scrollable overflow too, but in an input.
    if (!control.style().alignContent().isNormal() && !is<HTMLInputElement>(control.element())) {
        auto alignContentShift = Layout::BlockFormattingUtils::alignContentShift(control, control.logicalHeight() - contentBorderBoxBlockSize);
        afterPaddingEdge += alignContentShift;
        control.setAlignContentShiftForOverflow(alignContentShift);
    } else
        control.setAlignContentShiftForOverflow({ });
    finishRootLayout(control, afterPaddingEdge, previousHeight, relayoutChildren, repainter, repaintLogicalTop, repaintLogicalBottom);
}

// The boxes in the content whose own overflow, or that of their content, changed, which the block formatting context lays out: the block
// containers in its block formatting context, and the block formatting context roots, floats and inline-blocks whose content it lays out,
// which only recompute their overflow, like the block container (RenderBlock::simplifiedLayout), but not through the render tree's block
// layout, and the boxes their own formatting context lays out (RenderBlock::simplifiedNormalFlowLayout, RenderBlockFlow::simplifiedNormalFlowLayout).
// The inline content keeps its lines, and their overflow follows (LineLayout::updateOverflow).
// A block container in the content, a block formatting context root, a float and an inline-block included, or a form control whose own code
// sizes it (layoutFormControl).
static bool isLaidOutByBlockFormattingContext(const RenderBlockFlow& blockContainer)
{
    return blockContainer.type() == RenderObject::Type::BlockFlow || blockContainer.type() == RenderObject::Type::ListItem || Layout::BlockFormattingUtils::isFormControlBlockContainer(blockContainer);
}

void BlockLayout::simplifiedLayoutOfContent(RenderBlockFlow& blockContainer)
{
    auto layoutBox = [&](RenderBox& box) {
        if (CheckedPtr childBlockContainer = dynamicDowncast<RenderBlockFlow>(box); childBlockContainer && isLaidOutByBlockFormattingContext(*childBlockContainer)
            && simplifiedLayout(*childBlockContainer))
            return;
        box.layoutIfNeeded();
    };
    if (!blockContainer.childrenInline()) {
        for (CheckedRef box : childrenOfType<RenderBox>(blockContainer)) {
            if (!box->isOutOfFlowPositioned() && box->needsLayout())
                layoutBox(box);
        }
        return;
    }
    for (auto walker = InlineWalker(blockContainer); !walker.atEnd(); walker.advance()) {
        CheckedPtr renderer = walker.current();
        if (CheckedPtr box = dynamicDowncast<RenderBox>(renderer); box && box->needsLayout() && !box->isOutOfFlowPositioned())
            layoutBox(*box);
        else if (!is<RenderBox>(*renderer))
            renderer->clearNeedsLayout();
    }
    if (CheckedPtr lineLayout = blockContainer.inlineLayout()) {
        if (auto damageRect = lineLayout->updateOverflow())
            blockContainer.repaintRectangle(*damageRect);
    }
}

// Its overflow and its out-of-flow boxes, without the render tree's simplified layout (RenderBlock::simplifiedLayout), which moves an
// out-of-flow box through its own sizing (RenderBox::tryLayoutDoingOutOfFlowMovementOnly), and its paint invalidation.
bool BlockLayout::simplifiedLayout(RenderBlockFlow& blockContainer)
{
    if (!blockContainer.canPerformSimplifiedLayout() || blockContainer.needsOutOfFlowMovementLayout() || !canLayOutContentSimplified(blockContainer))
        return false;
    auto checkForRepaint = !blockContainer.needsSimplifiedNormalFlowLayout() ? std::optional { LayoutRepainter::CheckForRepaint::No } : std::nullopt;
    auto repainter = LayoutRepainter { blockContainer, checkForRepaint };
    {
        auto statePusher = LayoutStateMaintainer { blockContainer, blockContainer.locationOffset(), layoutStateIsFlipped(blockContainer) };
        if (blockContainer.needsSimplifiedNormalFlowLayout())
            simplifiedLayoutOfContent(blockContainer);
        auto contentArea = blockContainer.hasRenderOverflow() ? blockContainer.m_overflow->contentArea() : blockContainer.blockStartRelativeContentBoxRect();
        blockContainer.computeInFlowOverflow(contentArea, RenderBox::ComputeOverflowOptions::RecomputeFloats);
        // Also the fixed positioned boxes in it, at their static positions in an absolutely positioned box that moved, which only it learns of.
        if (blockContainer.outOfFlowChildNeedsLayout() || blockContainer.canContainFixedPositionObjects()) {
            if (CheckedPtr root = blockContainer.outOfFlowBoxes() ? BlockLayout::blockFormattingContextRoot(blockContainer) : nullptr)
                BlockLayout { *root }.layoutOutOfFlowBoxes(blockContainer, RelayoutChildren::No);
        }
        blockContainer.addOverflowFromOutOfFlowBoxes();
    }
    {
        auto relayoutScope = RelayoutScopeForScrollbarChange { blockContainer, InOverflowRelayout::No };
    }
    blockContainer.clearNeedsLayout();
    repainter.repaintAfterLayout();
    return true;
}

// A block container in the content of a block formatting context root, whose auto scrollbars came or went once the flex container it is in
// committed the scroll info it delayed (RenderBlock::endAndCommitUpdateScrollInfoAfterLayoutTransaction), is laid out again by the layout of
// the root the render tree lays out, with them: through the roots whose content the block formatting context lays out, up to one it does not,
// like a flex item, whose layout places the boxes after it again too, unlike the render tree, which lays it out again on its own
// (RenderBlock::relayoutRenderBlockForScrollbarChange). Not an out-of-flow box, which its own entry lays out (layoutOutOfFlowBox), nor a box its
// owner places, like a table caption.
bool BlockLayout::relayoutForScrollbarChange(RenderBlock& block)
{
    CheckedPtr blockContainer = dynamicDowncast<RenderBlockFlow>(block);
    if (!blockContainer)
        return false;
    auto layoutRoot = [&] -> CheckedPtr<RenderBlockFlow> {
        CheckedPtr<RenderBlockFlow> root;
        for (CheckedPtr current = blockContainer.get(); current;) {
            if (current->isOutOfFlowPositioned() || current->isRenderTableCaption() || is<RenderReplaced>(current->parent()))
                return root;
            CheckedPtr<RenderElement> parent = current->parent();
            while (parent && parent->isInlineBox())
                parent = parent->parent();
            CheckedPtr parentBlockContainer = dynamicDowncast<RenderBlockFlow>(parent);
            CheckedPtr parentRoot = parentBlockContainer ? BlockLayout::blockFormattingContextRoot(*parentBlockContainer) : nullptr;
            if (!parentRoot)
                return root;
            root = parentRoot;
            current = parentRoot;
        }
        return root;
    }();
    if (!layoutRoot)
        return false;
    if (block.sizesLogicalWidthToFitContent())
        block.invalidateContentLogicalWidths();
    block.setNeedsLayout(MarkingBehavior::OnlyThis);
    for (CheckedPtr ancestor = block.parent(); ancestor && ancestor != layoutRoot.get(); ancestor = ancestor->parent())
        ancestor->setChildNeedsLayout(MarkingBehavior::OnlyThis);
    CheckedRef root = *layoutRoot;
    root->setChildNeedsLayout(MarkingBehavior::OnlyThis);
    // At the size its formatting context gave it, like a flex item its flex container sized, which only lays it out again when it lays it out
    // again itself, but not an out-of-flow box, which its containing block sizes.
    auto keepsInlineSize = !root->isOutOfFlowPositioned() && !root->overridingBorderBoxLogicalWidth();
    auto keepsBlockSize = !root->isOutOfFlowPositioned() && !root->overridingBorderBoxLogicalHeight();
    if (keepsInlineSize)
        root->setOverridingBorderBoxLogicalWidth(root->logicalWidth());
    if (keepsBlockSize)
        root->setOverridingBorderBoxLogicalHeight(root->logicalHeight());
    {
        auto scope = LayoutScope { root.get(), InOverflowRelayout::Yes };
        root->layoutBlock(RelayoutChildren::No);
    }
    if (keepsInlineSize)
        root->clearOverridingBorderBoxLogicalWidth();
    if (keepsBlockSize)
        root->clearOverridingBorderBoxLogicalHeight();
    return true;
}

bool BlockLayout::canLayOutContentSimplified(const RenderBlockFlow& blockContainer)
{
    // Not the multi-column flow of a multi-column container, which the layout of the container lays out in its columns (layoutMultiColumnFlow).
    if (CheckedPtr multiColumnFlow = blockContainer.multiColumnFlow(); multiColumnFlow && multiColumnFlow->needsLayout())
        return false;
    for (CheckedPtr<const RenderObject> descendant = blockContainer.firstChild(); descendant;) {
        // Inline boxes, which block-level boxes can be in, and text.
        CheckedPtr box = dynamicDowncast<RenderBox>(*descendant);
        if (!box) {
            descendant = descendant->nextInPreOrder(&blockContainer);
            continue;
        }
        CheckedPtr childBlockContainer = dynamicDowncast<RenderBlockFlow>(*box);
        auto isInBlockFormattingContext = childBlockContainer && (childBlockContainer->type() == RenderObject::Type::BlockFlow || childBlockContainer->type() == RenderObject::Type::ListItem)
            && !childBlockContainer->isFloatingOrOutOfFlowPositioned() && !childBlockContainer->isInline() && !childBlockContainer->createsNewFormattingContext();
        // A block formatting context root, a float or an inline-block whose content the block formatting context lays out, which it lays out
        // again when that needs more (simplifiedLayout), unlike the boxes their own formatting context lays out.
        if (!isInBlockFormattingContext && childBlockContainer && !childBlockContainer->isOutOfFlowPositioned() && childBlockContainer->needsLayout() && isLaidOutByBlockFormattingContext(*childBlockContainer)) {
            if (!childBlockContainer->canPerformSimplifiedLayout() || childBlockContainer->needsOutOfFlowMovementLayout() || !canLayOutContentSimplified(*childBlockContainer))
                return false;
            descendant = descendant->nextInPreOrderAfterChildren(&blockContainer);
            continue;
        }
        if (!isInBlockFormattingContext || !childBlockContainer->needsLayout()) {
            descendant = descendant->nextInPreOrderAfterChildren(&blockContainer);
            continue;
        }
        if (!childBlockContainer->canPerformSimplifiedLayout())
            return false;
        descendant = descendant->nextInPreOrder(&blockContainer);
    }
    return true;
}

// Like RenderBlockFlow::layoutBlock for the view, the initial containing block, whose size is that of the viewport, or the width of the page
// and the block size of its content in pages (CSS 2.2 §10.1, css-page-3 §3, RenderView::updateLogicalWidth, RenderView::computeLogicalHeight),
// or for an SVG foreignObject, whose size is that of its viewport, from its width and height attributes (SVG 2 §23.3,
// RenderSVGForeignObject::updateLogicalWidth, computeLogicalHeight): its content at that inline size, laid out again when it changed, its
// overflow, its out-of-flow boxes, and its paint invalidation.
void BlockLayout::layoutViewOrForeignObject(RenderBlockFlow& view, RelayoutChildren relayoutChildren)
{
    auto repainter = LayoutRepainter { view };
    view.dirtyForLayoutFromPercentageHeightDescendantsIfBasisChanged();
    auto previousInlineSize = view.logicalWidth();
    view.updateLogicalWidth();
    if (view.logicalWidth() != previousInlineSize || view.hasBorderOrPaddingLogicalWidthChanged())
        relayoutChildren = RelayoutChildren::Yes;
    view.setShouldForceRelayoutChildren(false);
    // The columns of a multi-column view, which is paginated, or foreignObject are as tall as its content box
    // (RenderBlockFlow::checkForPaginationLogicalHeightChange).
    if (view.multiColumnFlow()) {
        auto borderPaddingAndScrollbarBlockSize = view.borderAndPaddingLogicalHeight() + view.scrollbarLogicalHeight();
        auto columnHeightAvailable = is<RenderView>(view) || view.hasDefiniteLogicalHeight() ? std::max(0_lu, view.computeLogicalHeight(0_lu, view.logicalTop()).extent - borderPaddingAndScrollbarBlockSize) : 0_lu;
        if (updateColumnSizes(view, columnHeightAvailable))
            relayoutChildren = RelayoutChildren::Yes;
    }
    auto previousHeight = view.logicalHeight();
    view.resetLogicalHeightBeforeLayoutIfNeeded();
    auto repaintLogicalTop = LayoutUnit { };
    auto repaintLogicalBottom = LayoutUnit { };
    // The content of a foreignObject is in an SVG root, a replaced element, which is monolithic (css-break-3 §4.1): it does not break across the
    // pages or columns around it, unlike in the render tree, whose layout state paginates it (RenderLayoutState::computePaginationInformation).
    CheckedRef layoutContext = view.view().frameView().layoutContext();
    auto isMonolithic = !is<RenderView>(view) && !layoutContext->isMonolithicBox(view);
    if (isMonolithic)
        layoutContext->addMonolithicBox(view);
    {
        auto statePusher = LayoutStateMaintainer { view, view.locationOffset(), layoutStateIsFlipped(view) };
        layoutRootContent(view, relayoutChildren, nullptr, repaintLogicalTop, repaintLogicalBottom);
    }
    if (isMonolithic)
        layoutContext->removeMonolithicBox(view);
    auto afterPaddingEdge = view.paddingBoxLogicalBottom();
    view.setLogicalHeight(view.computeLogicalHeight(view.logicalHeight(), { }).extent);
    finishRootLayout(view, afterPaddingEdge, previousHeight, relayoutChildren, repainter, repaintLogicalTop, repaintLogicalBottom);
}

void BlockLayout::layout(RelayoutChildren relayoutChildren, LayoutUnit& repaintLogicalTop, LayoutUnit& repaintLogicalBottom)
{
    CheckedPtr multiColumnFlow = rootRenderer().multiColumnFlow();
    if (!multiColumnFlow)
        return layoutContent(relayoutChildren, repaintLogicalTop, repaintLogicalBottom);
    // Column balancing (css-multicol-1 §7.1): each column set that balances its columns takes a new column block size from what the content of
    // the flow reported as it was laid out (RenderMultiColumnSet::recalculateColumnHeight), and the flow and the container's content are laid out
    // again until none changes.
    auto columnBalancer = ColumnBalancer { *multiColumnFlow, rootRenderer().borderAndPaddingBefore() };
    SetForScope containerColumnBalancer { m_containerColumnBalancer, &columnBalancer };
    auto flowLayout = layoutMultiColumnFlow(rootRenderer(), *multiColumnFlow, relayoutChildren, true, columnBalancer);
    layoutContent(relayoutChildren, repaintLogicalTop, repaintLogicalBottom);
    if (!flowLayout.wasLaidOut)
        return;
    for (auto isFirstPass = true; ; isFirstPass = false) {
        auto columnBlockSizeChanged = false;
        if (flowLayout.balancesColumns) {
            columnBalancer.updateMaxColumnBlockSizes();
            columnBlockSizeChanged = columnBalancer.recalculateColumnBlockSizes(isFirstPass);
        } else {
            for (CheckedPtr columnSet = multiColumnFlow->firstMultiColumnSet(); columnSet; columnSet = columnSet->nextSiblingMultiColumnSet())
                columnBlockSizeChanged |= columnSet->recalculateColumnHeight(isFirstPass);
        }
        if (!columnBlockSizeChanged)
            return;
        multiColumnFlow->setChildNeedsLayout(MarkingBehavior::OnlyThis);
        flowLayout = layoutMultiColumnFlow(rootRenderer(), *multiColumnFlow, RelayoutChildren::No, false, columnBalancer);
        layoutContent(RelayoutChildren::No, repaintLogicalTop, repaintLogicalBottom);
    }
}

void BlockLayout::layoutContent(RelayoutChildren relayoutChildren, LayoutUnit& repaintLogicalTop, LayoutUnit& repaintLogicalBottom)
{
    // The query containers in the content that a style-interleaved layout sized are laid out from the size they had before it, like the
    // layout of each of them through the render tree (RenderBlock::layout), which the block formatting context compares its geometry with.
    RenderBlock::restoreSizesBeforeInterleavedLayout(rootRenderer());
    auto paintInvalidation = PaintInvalidation { };
    auto integrationUtils = BlockIntegrationUtils { paintInvalidation };
    integrationUtils.setRootForScrollbarChanges(rootRenderer());
    auto multiColumnContainerLayout = BlockIntegrationUtils::MultiColumnContainerLayout { [&](const RenderBlockFlow& container, const Layout::ConstraintsForBlockContent& constraints, const Layout::BlockLayoutState& flowBlockLayoutState, const Layout::RootLineGrid& lineGrid, const Function<Layout::BlockLayoutResult()>& layoutContent) {
        return layoutMultiColumnContainerContent(integrationUtils, container, constraints, flowBlockLayoutState, lineGrid, layoutContent);
    } };
    integrationUtils.setMultiColumnContainerLayout(&multiColumnContainerLayout);
    // The line-clamp budget of the root's block formatting context: the root's LineClampUpdater sets it up and reads back what the content left
    // of it. The boxes in the content laid out through the render tree do not see it, since the lines of independent formatting contexts do not
    // count (css-overflow-4 §5.2).
    auto* renderTreeLayoutState = rootRenderer().view().frameView().layoutContext().layoutState();
    auto renderTreeLineClamp = renderTreeLayoutState ? renderTreeLayoutState->lineClamp() : std::nullopt;
    if (renderTreeLineClamp)
        renderTreeLayoutState->setLineClamp({ });
    // -webkit-line-clamp keeps its count of lines in the layout state, where the content adds its lines as it gets laid out, every time
    // (BlockIntegrationUtils::legacyLineClampMaximumLines).
    auto renderTreeLegacyLineClamp = renderTreeLayoutState ? renderTreeLayoutState->legacyLineClamp() : std::nullopt;
    // The text-box-trim the root's TextBoxTrimmer sets up for its content, which does not reach into the independent formatting contexts in it
    // either.
    CheckedRef layoutContext = rootRenderer().view().frameView().layoutContext();
    auto renderTreeTextBoxTrim = layoutContext->textBoxTrim();
    layoutContext->setTextBoxTrim({ });

    // The line grid around the root, which its layout state has too (RenderLayoutState::lineGrid).
    auto rootLineGrid = BlockIntegrationUtils::lineGridForRoot(rootRenderer());

    auto hasAutoScrollbarChanges = false;
    auto layoutContentOnce = [&](Layout::BlockLayoutState::LastFormattedLineRoots&& lastFormattedLineRoots) {
        auto blockLayoutState = Layout::BlockLayoutState { { } };
        auto pagesHaveFloats = false;
        if (renderTreeLegacyLineClamp) {
            renderTreeLayoutState->setLegacyLineClamp(renderTreeLegacyLineClamp);
            blockLayoutState.setLineClamp(Layout::BlockLayoutState::LineClamp { *BlockIntegrationUtils::legacyLineClampMaximumLines(rootRenderer()), false, true });
        } else if (renderTreeLineClamp) {
            blockLayoutState.setLineClamp(Layout::BlockLayoutState::LineClamp { renderTreeLineClamp->maximumLines, renderTreeLineClamp->shouldDiscardOverflow, false, renderTreeLineClamp->isStableTextWrap, renderTreeLineClamp->hasConstrainedTextWrapContent, renderTreeLineClamp->shouldTrimEndAtClampPoint });
            blockLayoutState.setClampAfterBox(renderTreeLineClamp->clampAfterBox.get());
        }
        if (renderTreeTextBoxTrim)
            blockLayoutState.setTextBoxTrimState({ renderTreeTextBoxTrim->trimFirstFormattedLine, renderTreeTextBoxTrim->lastFormattedLineRoot.get() });
        blockLayoutState.setLastFormattedLineRoots(WTF::move(lastFormattedLineRoots));
        if (CheckedPtr lastFormattedLineRoot = blockLayoutState.lastFormattedLineRoot(rootRenderer()))
            blockLayoutState.setTextBoxTrimState({ blockLayoutState.textBoxTrimState().trimsFirstFormattedLine, lastFormattedLineRoot.get() });
        auto initialBlockLayoutState = blockLayoutState;
        auto fragmentation = fragmentationForRoot(rootRenderer(), renderTreeLayoutState);
        if (fragmentation && is<RenderMultiColumnFlow>(rootRenderer()))
            fragmentation->columnBalancer = m_columnBalancer;
        // Forced breaks apply in the normal flow of the fragmentation root only (css-break-3 §3.1), not in a float or an out-of-flow box the
        // render tree lays out in the pages.
        auto appliesForcedBreaks = [&] {
            for (CheckedPtr<const RenderBlock> box = &rootRenderer(); box && !box->isRenderView() && !box->isRenderFragmentedFlow(); box = box->containingBlock()) {
                if (box->isFloatingOrOutOfFlowPositioned())
                    return false;
            }
            return true;
        }();
        auto layoutRootContent = [&](const Layout::ConstraintsForBlockContent& constraints) {
            if (!fragmentation)
                return Layout::BlockFormattingContext { rootRenderer(), integrationUtils, blockLayoutState }.layout(constraints, BlockIntegrationUtils::rootGeometry(rootRenderer()), rootLineGrid);
            auto pageResults = Vector<Layout::BlockLayoutResult> { };
            auto pageStripLogicalTops = Vector<LayoutUnit> { };
            auto rootContentLayout = BlockIntegrationUtils::FragmentedContentLayout { [&](const RenderBlockFlow& box, const Layout::BlockLayoutState& initialBlockLayoutState, const Layout::ConstraintsForBlockContent& constraints, const Layout::BoxGeometry& geometry, const Layout::RootLineGrid& lineGrid, LayoutUnit borderBoxStripLogicalTop, bool appliesForcedBreaks) {
                return layoutAcrossFragmentainers(rootRenderer(), *fragmentation, integrationUtils, box, initialBlockLayoutState, constraints, geometry, lineGrid, borderBoxStripLogicalTop, appliesForcedBreaks);
            } };
            integrationUtils.setFragmentedContentLayout(&rootContentLayout);
            // When none of its content fits below the content before it in its first page or column, a pagination strut takes it to the next one,
            // but not a table cell or an out-of-flow box.
            auto movesWithPaginationStrut = !rootRenderer().isRenderTableCell() && !rootRenderer().isOutOfFlowPositioned();
            // A block container moves it from where its content stays. A flex or grid container leaves it there, where its content goes to the next
            // column instead (css-break-3 §4.4), but in pages its first line stays across the break, like that of any block, for compatibility: a
            // flex or grid container lays its items out before it places them (FlexIntegrationUtils::layoutFlexItemWithMainSize), and a page break
            // moved for where an item was before does not move with it.
            CheckedPtr rootParent = rootRenderer().parent();
            auto keepsContentAtStartWhenMovedInColumns = movesWithPaginationStrut && rootParent && rootParent->isRenderBlockFlow();
            auto keepsContentAtStartWhenMovedInPages = movesWithPaginationStrut;
            CheckedPtr multiColumnFlow = dynamicDowncast<RenderMultiColumnFlow>(rootRenderer());
            // A root the render tree lays out in a multi-column flow breaks across the columns from where it starts in them, like an out-of-flow
            // box in the flow, whose columns column balancing makes room for it in.
            if (!multiColumnFlow && fragmentation->type == Layout::FragmentainerConstraints::Type::Column) {
                auto stripLogicalTop = rootRenderer().offsetFromLogicalTopOfFirstPage();
                auto layoutColumns = [&](bool keepsContentAtStart) {
                    return layoutAcrossFragmentainers(rootRenderer(), *fragmentation, integrationUtils, rootRenderer(), initialBlockLayoutState, constraints, BlockIntegrationUtils::rootGeometry(rootRenderer()), rootLineGrid, stripLogicalTop, appliesForcedBreaks, appliesForcedBreaks, keepsContentAtStart, &blockLayoutState);
                };
                auto result = layoutColumns(false);
                if (result.isBreakBeforeContent && movesWithPaginationStrut) {
                    rootRenderer().setPaginationStrut(fragmentainerAtStripOffset(rootRenderer(), *fragmentation, stripLogicalTop, appliesForcedBreaks).availableBlockSize());
                    if (keepsContentAtStartWhenMovedInColumns)
                        result = layoutColumns(true);
                }
                integrationUtils.setFragmentedContentLayout(nullptr);
                pagesHaveFloats |= std::ranges::any_of(result.boxes, [](auto& box) {
                    return box.renderer->isFloating();
                });
                if (rootRenderer().childrenInline())
                    rootRenderer().view().layoutState().ensureGeometryForBox(rootRenderer().layoutBox()) = BlockIntegrationUtils::rootGeometry(rootRenderer());
                return result;
            }
            auto columnFragments = Vector<ColumnFragment> { };
            auto layoutPages = [&](bool keepsContentAtStart) {
                if (multiColumnFlow) {
                    auto columns = layoutColumnsOfMultiColumnFlow(*multiColumnFlow, *fragmentation, integrationUtils, initialBlockLayoutState, blockLayoutState, constraints, BlockIntegrationUtils::rootGeometry(rootRenderer()), rootLineGrid, appliesForcedBreaks, keepsContentAtStart);
                    pageResults = WTF::move(columns.results);
                    pageStripLogicalTops = WTF::move(columns.stripLogicalTops);
                    columnFragments = WTF::move(columns.columnFragments);
                    pagesHaveFloats |= columns.hasFloats;
                    return;
                }
                pageResults.clear();
                pageStripLogicalTops.clear();
                auto breakToken = std::optional<Layout::BlockBreakToken> { };
                auto nextPageStripLogicalTop = 0_lu;
                blockLayoutState = initialBlockLayoutState;
                do {
                    pageStripLogicalTops.append(nextPageStripLogicalTop);
                    auto pageBlockLayoutState = initialBlockLayoutState;
                    continueLineClamp(pageBlockLayoutState, blockLayoutState);
                    // The root starts below the top of its first page, a whole page, where its content may break before its first line, like a table
                    // cell's, and where content as tall as a page is not taller than one.
                    auto offsetInFirstPage = pageResults.isEmpty() ? *fragmentation->fragmentainerBlockSize - *fragmentation->firstFragmentainerBlockSize : 0_lu;
                    // Not in a table cell, which the render tree keeps to the height of its row (RenderTableSection::layoutRows).
                    auto appliesForcedBreakAfterContent = appliesForcedBreaks && !rootRenderer().isDocumentElementRenderer() && !rootRenderer().isRenderTableCell();
                    auto fragmentainer = fragmentation->fragmentainer({ fragmentation->fragmentainerBlockSize, fragmentation->type, offsetInFirstPage, false, appliesForcedBreaks, appliesForcedBreakAfterContent, pageStripLogicalTops.last() - offsetInFirstPage, keepsContentAtStart && pageResults.isEmpty() });
                    auto pageResult = Layout::BlockFormattingContext { rootRenderer(), integrationUtils, pageBlockLayoutState }.layout(constraints, BlockIntegrationUtils::rootGeometry(rootRenderer()), pageResults.isEmpty() ? rootLineGrid : lineGridAfterBreak(rootLineGrid, pageStripLogicalTops.last(), rootRenderer()), fragmentainer, breakToken ? &*breakToken : nullptr);
                    pagesHaveFloats |= !!pageBlockLayoutState.placedFloats();
                    continueLineClamp(blockLayoutState, pageBlockLayoutState);
                    breakToken = std::exchange(pageResult.breakToken, std::nullopt);
                    nextPageStripLogicalTop = pageStripLogicalTops.last() + pageResult.fragmentainerBlockSize;
                    pageResults.append(WTF::move(pageResult));
                } while (breakToken);
            };
            layoutPages(false);
            if (!multiColumnFlow && pageResults[0].isBreakBeforeContent && fragmentation->firstFragmentainerBlockSize != fragmentation->fragmentainerBlockSize && movesWithPaginationStrut) {
                rootRenderer().setPaginationStrut(*fragmentation->firstFragmentainerBlockSize);
                if (keepsContentAtStartWhenMovedInPages)
                    layoutPages(true);
            }
            integrationUtils.setFragmentedContentLayout(nullptr);
            updateColumnSets(pageResults, pageStripLogicalTops, columnFragments, fragmentation->columnBalancer);
            if (fragmentation->columnBalancer)
                fragmentation->columnBalancer->updateColumnSetPartsOfFlow();
            // The inline content of the root took the geometry of its last fragment, without the block-start border and padding of the first,
            // which the formatting context the root is in reads its geometry from, like a grid item's (BoxGeometryUpdater::updateBoxGeometryAfterIntegrationLayout).
            if (rootRenderer().childrenInline() && pageResults.size() > 1)
                rootRenderer().view().layoutState().ensureGeometryForBox(rootRenderer().layoutBox()) = BlockIntegrationUtils::rootGeometry(rootRenderer());
            return mergeFragments(rootRenderer(), pageResults, pageStripLogicalTops, { }, !!multiColumnFlow);
        };
        auto constraints = constraintsForBlockContent(rootRenderer(), relayoutChildren);
        auto result = layoutRootContent(constraints);
        // align-content moves the content as a unit in the block size the root gets from that of its content, where it is laid out again, but
        // not in a root at least as tall as a page, like the render tree does (RenderBlockFlow::layoutBlock).
        auto alignContentShift = 0_lu;
        if (!rootRenderer().style().alignContent().isNormal()) {
            auto intrinsicBorderBoxBlockSize = rootRenderer().borderAndPaddingLogicalHeight() + rootRenderer().scrollbarLogicalHeight() + result.intrinsicContentBlockSize;
            auto borderBoxBlockSize = m_rootBorderBoxBlockSize ? (*m_rootBorderBoxBlockSize)(intrinsicBorderBoxBlockSize) : rootRenderer().computeLogicalHeight(intrinsicBorderBoxBlockSize, rootRenderer().logicalTop()).extent;
            auto isAligned = !fragmentation || borderBoxBlockSize < fragmentation->fragmentainerBlockSize;
            alignContentShift = isAligned ? Layout::BlockFormattingUtils::alignContentShift(rootRenderer(), borderBoxBlockSize - intrinsicBorderBoxBlockSize) : 0_lu;
            if (alignContentShift) {
                blockLayoutState = initialBlockLayoutState;
                if (renderTreeLegacyLineClamp)
                    renderTreeLayoutState->setLegacyLineClamp(renderTreeLegacyLineClamp);
                result = layoutRootContent({ { constraints.horizontal(), constraints.logicalTop() + alignContentShift }, constraints.contentBoxBlockSize(), constraints.fillAvailableBlockSize(), constraints.replacedElementAvailableBlockSize(), constraints.relayoutChildren() });
            }
        }
        // The column sets of a multi-column root leave their columns the rest of its block size below where they start in its content box,
        // before align-content moves them (RenderMultiColumnSet::heightAdjustedForSetOffset), like those of a multi-column container in the
        // content (layoutMultiColumnContainerContent).
        if (m_containerColumnBalancer) {
            for (auto& box : result.boxes) {
                if (CheckedPtr columnSet = dynamicDowncast<RenderMultiColumnSet>(box.renderer))
                    m_containerColumnBalancer->setLogicalTopInContainer(*columnSet, Layout::BoxGeometry::borderBoxTop(box.geometry) - alignContentShift);
            }
        }
        LOG_WITH_STREAM(Layout, stream << "BlockLayout for root (" << &rootRenderer() << "): " << result);
        if (auto lineClamp = blockLayoutState.lineClamp(); lineClamp && !lineClamp->isLegacy)
            renderTreeLayoutState->setLineClamp(RenderLayoutState::LineClamp { lineClamp->maximumLines, lineClamp->shouldDiscardOverflow, blockLayoutState.clampAfterBox(), lineClamp->isStableTextWrap, lineClamp->hasConstrainedTextWrapContent, lineClamp->shouldTrimEndAtClampPoint });
        else if (renderTreeLineClamp)
            renderTreeLayoutState->setLineClamp(renderTreeLineClamp);
        hasAutoScrollbarChanges |= updateRenderers(result, paintInvalidation, constraints.relayoutChildren() ? RelayoutChildren::Yes : RelayoutChildren::No);
        auto boxFragments = WTF::map(result.fragmentedBoxes, [](auto& box) {
            return std::pair { box.renderer, LocalFrameViewLayoutContext::BoxFragments { box.clonesDecorations, false, WTF::map(box.fragments, [](auto& fragment) {
                return LocalFrameViewLayoutContext::BlockFragment { fragment.blockOffset, fragment.blockSize, fragment.fragmentainerPosition };
            }), { } } };
        });
        for (auto& [box, fragmentainerPosition] : result.boxesPastColumnEnds)
            boxFragments.append({ box, LocalFrameViewLayoutContext::BoxFragments { false, false, { }, fragmentainerPosition } });
        layoutContext->setBoxFragments(rootRenderer(), WTF::move(boxFragments), fragmentation && fragmentation->type == Layout::FragmentainerConstraints::Type::Column);
        if (blockLayoutState.placedFloats() || pagesHaveFloats)
            layoutContext->addRootWithFloatsPlacedByBlockFormattingContext(rootRenderer());
        return result;
    };
    auto result = layoutContentOnce({ });

    auto lastFormattedLineRoots = lastFormattedLineRootsForTrimEnd(&rootRenderer(), result, integrationUtils);
    if (!lastFormattedLineRoots.isEmpty())
        result = layoutContentOnce(Layout::BlockLayoutState::LastFormattedLineRoots { lastFormattedLineRoots });
    // RenderBlock::layout lays a scroll container out again, once, when its auto scrollbars come or go (RelayoutScopeForScrollbarChange). The
    // ones the block formatting context lays out take their new scrollbars when it lays out the content again, and the ones in it keep theirs
    // then. So do the boxes it gave a size from their content, which they change (SubtreeScrollbarChangesHandler).
    for (auto& change : integrationUtils.takeScrollbarChangesForContentSizes()) {
        if (change.sizesAffectedFromScrollbarChanges.contains(LogicalBoxAxis::Block)) {
            change.renderer->setNeedsLayout(MarkingBehavior::OnlyThis);
            change.renderer->markContainingBlocksForLayout(&rootRenderer());
        }
        if (change.sizesAffectedFromScrollbarChanges.contains(LogicalBoxAxis::Inline))
            change.renderer->invalidateContentLogicalWidths(MarkingBehavior::ContainingBlockChain, &rootRenderer());
        m_boxesWithAutoScrollbarChanges.append(change.renderer);
        hasAutoScrollbarChanges = true;
    }
    if (hasAutoScrollbarChanges) {
        layOutInlineContentWithAutoScrollbarChangesAgain(integrationUtils, rootRenderer());
        result = layoutContentOnce(WTF::move(lastFormattedLineRoots));
    }
    m_boxesWithAutoScrollbarChanges.clear();
    layoutContext->setTextBoxTrim(renderTreeTextBoxTrim);

    // Like updateRenderers for the block containers in the root: the inline formatting context took the overflow of the block-level boxes in
    // the root's inline content from their renderers, before they had their new geometry.
    if (CheckedPtr lineLayout = rootRenderer().inlineLayout(); lineLayout && lineLayout->hasBlocks())
        lineLayout->updateOverflow();
    // RenderBlockFlow::layoutBlock resolves the used block size of the root from this.
    rootRenderer().setLogicalHeight(rootRenderer().borderAndPaddingLogicalHeight() + rootRenderer().scrollbarLogicalHeight() + result.intrinsicContentBlockSize);
    if (auto damagedInlineContent = paintInvalidation.damagedInlineContentLogicalTopAndBottom(rootRenderer(), rootRenderer().logicalHeight())) {
        repaintLogicalTop = damagedInlineContent->logicalTop;
        repaintLogicalBottom = damagedInlineContent->logicalBottom;
        if (CheckedPtr cache = protect(rootRenderer().document())->existingAXObjectCache())
            cache->onLaidOutInlineContent(rootRenderer());
    }
}

std::pair<LayoutUnit, LayoutUnit> BlockLayout::computeIntrinsicInlineSizes(const RenderBlockFlow& rootRenderer)
{
    auto paintInvalidation = PaintInvalidation { };
    auto integrationUtils = BlockIntegrationUtils { paintInvalidation };
    auto blockLayoutState = Layout::BlockLayoutState { { } };
    // A fieldset's legend, which sits in its border and not in its content, floors them (RenderBlock::computeBlockIntrinsicLogicalWidths), but
    // not with inline size containment, which measures it as if it had no content (css-contain-2 §3.3). This takes the legend out of the content
    // too, like RenderBlock::layoutExcludedChildren.
    auto [legendMinimum, legendMaximum] = rootRenderer.shouldApplySizeOrInlineSizeContainment() ? std::pair<LayoutUnit, LayoutUnit> { } : rootRenderer.computeIntrinsicLogicalWidthsForFieldsetLegend();
    auto sizes = Layout::BlockFormattingContext { rootRenderer, integrationUtils, blockLayoutState }.computeIntrinsicInlineSizes(rootRenderer, contentBoxBlockSizeForPercentagesWhileMeasured(rootRenderer), availableBlockSizeWhileMeasured(rootRenderer));
    sizes.minimum = std::max(sizes.minimum, legendMinimum);
    sizes.maximum = std::max(sizes.maximum, legendMaximum);
    // The multi-column flow of a multi-column container, which is out of its content too, adds its contributions like a child, which the
    // container then spreads across its columns (RenderBlock::computeBlockIntrinsicLogicalWidths, RenderBlockFlow::adjustIntrinsicLogicalWidthsForColumns).
    if (CheckedPtr multiColumnFlow = rootRenderer.multiColumnFlow()) {
        sizes.minimum = std::max(sizes.minimum, multiColumnFlow->minContentLogicalWidthContribution());
        sizes.maximum = std::max(sizes.maximum, multiColumnFlow->maxContentLogicalWidthContribution());
    }

    // The render tree stops invalidating intrinsic sizes at a box whose intrinsic sizes are already invalid, expecting its ancestors to be
    // invalid too. The block formatting context does not compute the render tree's intrinsic sizes of the boxes in the root, so those that
    // are invalid stay invalid, while the root's become valid: let invalidation go past them (RenderObject::invalidateContentLogicalWidths).
    SUPPRESS_MEMORY_UNSAFE_CAST CheckedRef mutableRootRenderer = const_cast<RenderBlockFlow&>(rootRenderer);
    for (CheckedRef descendant : descendantsOfType<RenderElement>(mutableRootRenderer.get())) {
        if (!descendant->hasInvalidContentLogicalWidths())
            continue;
        descendant->clearContentLogicalWidthsInvalidation();
        descendant->invalidateContentLogicalWidths(MarkingBehavior::OnlyThis);
    }
    return { sizes.minimum, sizes.maximum };
}

bool BlockLayout::contentDependsOnBlockSize(const RenderBlockFlow& rootRenderer)
{
    auto writingMode = rootRenderer.writingMode();
    // Percentage block sizes resolve against the content box of the root through inline boxes and anonymous block boxes (CSS 2.2 §9.2.1.1,
    // §10.5). Any other box gives its content a block size of its own, which depends on the root's only when it is a percentage itself.
    // Out-of-flow boxes resolve theirs against the padding box of their containing block, which is definite either way.
    auto hasPercentageBlockSizeContent = [&] {
        for (CheckedPtr<const RenderObject> descendant = rootRenderer.firstChild(); descendant;) {
            CheckedPtr box = dynamicDowncast<RenderBox>(*descendant);
            if (box && !box->isOutOfFlowPositioned() && Layout::BlockFormattingUtils::hasPercentageBlockSize(*box, writingMode))
                return true;
            auto passesBlockSizeThrough = descendant->isInlineBox() || (box && box->isAnonymousBlock());
            descendant = passesBlockSizeThrough ? descendant->nextInPreOrder(&rootRenderer) : descendant->nextInPreOrderAfterChildren(&rootRenderer);
        }
        return false;
    };
    return hasPercentageBlockSizeContent();
}

// A flex or grid container or a table gives a root it measures the block size the percentage block sizes in the root's content resolve against
// (GridTrackSizingAlgorithm, RenderTableSection::relayoutCellIfFlexed), which the root's intrinsic inline sizes depend on where a preferred aspect
// ratio turns such a percentage into an inline size: through the content box block sizes of the boxes in between, up to the root, unless one of
// them has a block size of its own.
static bool intrinsicInlineSizesDependOnContainerGivenBlockSize(const RenderBlockFlow& root)
{
    if (!root.isFlexItemIncludingDeprecated() && !root.isGridItem() && !root.isRenderTableCell())
        return false;
    auto resolvesAgainstRoot = [&](const RenderBox& box) {
        for (CheckedPtr containingBlock = box.containingBlock(); containingBlock; containingBlock = containingBlock->containingBlock()) {
            if (containingBlock == &root)
                return true;
            CheckedRef style = containingBlock->style();
            auto writingMode = containingBlock->writingMode();
            if (!containingBlock->isAnonymous() && !Layout::BlockFormattingUtils::hasPercentageBlockSize(*containingBlock, writingMode) && (!style->logicalHeight(writingMode).isAuto() || !containingBlock->document().inQuirksMode()))
                return false;
        }
        return false;
    };
    for (CheckedPtr<const RenderObject> descendant = root.firstChild(); descendant;) {
        // Its own formatting context measures a leaf, an out-of-flow box adds nothing, and a float measures itself.
        CheckedPtr box = dynamicDowncast<RenderBox>(*descendant);
        auto isLeaf = box && Layout::BlockFormattingUtils::establishesIndependentFormattingContext(*box) && (Layout::BlockFormattingUtils::isFormControlBlockContainer(*box) || BlockIntegrationUtils::laysOutThroughRenderTree(*box));
        if (descendant->isOutOfFlowPositioned() || descendant->isFloating() || isLeaf || (box && box->isInline())) {
            descendant = descendant->nextInPreOrderAfterChildren(&root);
            continue;
        }
        if (CheckedPtr blockContainer = dynamicDowncast<RenderBlockFlow>(*descendant); blockContainer && !blockContainer->isInline()) {
            if (blockContainer->style().aspectRatio().hasRatio() && Layout::BlockFormattingUtils::hasPercentageBlockSize(*blockContainer, blockContainer->writingMode()) && resolvesAgainstRoot(*blockContainer))
                return true;
        }
        descendant = descendant->nextInPreOrder(&root);
    }
    return false;
}


void BlockLayout::invalidateIntrinsicInlineSizesIfPercentageBasisChanged(RenderBlockFlow& rootRenderer)
{
    if (!intrinsicInlineSizesDependOnContainerGivenBlockSize(rootRenderer))
        return;
    CheckedRef layoutContext = rootRenderer.view().frameView().layoutContext();
    auto percentageBasis = contentBoxBlockSizeForPercentagesWhileMeasured(rootRenderer);
    auto lastPercentageBasis = layoutContext->percentageBasisAtLastLayout(rootRenderer);
    layoutContext->setPercentageBasisAtLastLayout(rootRenderer, percentageBasis);
    if (lastPercentageBasis && *lastPercentageBasis == percentageBasis)
        return;
    rootRenderer.invalidateContentLogicalWidths();
}

// The line grid of the content of a block container in a layout state of its own, which it pushes when there is a line grid around it
// (LocalFrameViewLayoutContext::pushLayoutState).
static std::optional<Layout::LineGridInLayoutState> lineGridInLayoutStateOf(const RenderBlockFlow& blockContainer)
{
    auto lineGrid = BlockIntegrationUtils::lineGridForRoot(blockContainer);
    if (!lineGrid.lineGrid)
        return { };
    auto inLayoutState = [&](LayoutSize offset) {
        return blockContainer.writingMode().isHorizontal() ? offset : offset.transposedSize();
    };
    auto& [gridContainer, outsideRoot] = *lineGrid.lineGrid;
    auto gridOffset = lineGrid.borderBoxOffsetInLayoutState + (outsideRoot ? outsideRoot->borderBoxOffset : LayoutSize { });
    return Layout::LineGridInLayoutState { { { gridContainer, inLayoutState(gridOffset) } }, inLayoutState(lineGrid.borderBoxOffsetInLayoutState) };
}

// The line grids around a containing block whose own layout lays out its out-of-flow boxes, which a box the render tree lays out gets from the
// top layout state, its containing block's when it pushes one, as it does when a line grid is around it (LocalFrameViewLayoutContext::pushLayoutState):
// those RenderLayoutState::establishLineGrid looks for a name in, through the layout states that have one.
static std::optional<Layout::LineGridInLayoutState> lineGridInRenderTreeLayoutState(const RenderBlock& containingBlock)
{
    auto& layoutStateStack = containingBlock.view().frameView().layoutContext().layoutStateStack();
    if (layoutStateStack.isEmpty() || !layoutStateStack.last()->lineGrid())
        return { };
    auto lineGrids = Vector<Layout::LineGridInLayoutState::LineGrid> { };
    for (auto& layoutState : layoutStateStack | std::views::reverse) {
        CheckedPtr gridContainer = layoutState->lineGrid();
        if (!gridContainer)
            break;
        if (lineGrids.isEmpty() || lineGrids.last().blockContainer.ptr() != gridContainer.get())
            lineGrids.append({ *gridContainer, layoutState->lineGridOffset() });
    }
    lineGrids.reverse();
    return Layout::LineGridInLayoutState { WTF::move(lineGrids), layoutStateStack.last()->layoutOffset() };
}

void BlockLayout::layoutRenderedLegend(RelayoutChildren relayoutChildren)
{
    CheckedRef fieldset = rootRenderer();
    // The border and margin the legend added before go, like in RenderBlock::layoutExcludedChildren.
    fieldset->setIntrinsicBorderForFieldset({ });
    fieldset->setIntrinsicMarginBeforeForFieldset({ });
    auto paintInvalidation = PaintInvalidation { };
    auto integrationUtils = BlockIntegrationUtils { paintInvalidation };
    auto blockLayoutState = Layout::BlockLayoutState { { } };
    auto legendLayout = Layout::BlockFormattingContext { fieldset, integrationUtils, blockLayoutState }.layoutRenderedLegendOfRoot(constraintsForBlockContent(fieldset, relayoutChildren), BlockIntegrationUtils::rootGeometry(fieldset));
    updateRenderers(legendLayout.result, paintInvalidation, relayoutChildren);
    fieldset->setIntrinsicBorderForFieldset(legendLayout.fieldsetIntrinsicBorder);
    fieldset->setIntrinsicMarginBeforeForFieldset(legendLayout.fieldsetIntrinsicMarginBefore);
}

void BlockLayout::layoutOutOfFlowBoxes(const RenderBlock& containingBlock, RelayoutChildren relayoutChildren)
{
    // A containing block that lays out only its out-of-flow boxes does it in its own layout state (RenderBlock::simplifiedLayout).
    if (CheckedPtr blockContainer = dynamicDowncast<RenderBlockFlow>(containingBlock); blockContainer && blockContainer != &rootRenderer()) {
        if (auto lineGrid = lineGridInLayoutStateOf(*blockContainer))
            m_outOfFlowContainingBlockLineGrids.append({ *blockContainer, WTF::move(*lineGrid) });
    }
    auto paintInvalidation = PaintInvalidation { };
    layoutOutOfFlowBoxes(containingBlock, paintInvalidation, relayoutChildren);
}

// The root of the block formatting context a block container the block formatting context laid out takes part in.
static const RenderBlockFlow& blockFormattingContextRootOf(const RenderBlockFlow& blockContainer)
{
    if (blockContainer.createsNewFormattingContext())
        return blockContainer;
    CheckedPtr containingBlock = dynamicDowncast<RenderBlockFlow>(blockContainer.containingBlock());
    return containingBlock ? blockFormattingContextRootOf(*containingBlock) : blockContainer;
}

// The padding box of a block in the coordinates its children are positioned in (RenderBox::setLogicalLocation): from its left edge (top in
// vertical writing modes) in the inline axis, and from its block-start edge in the block axis, which is where the render tree measures block
// positions from in a flipped block flow direction too (RenderBox::blockStartRelativeToPhysicalForChild).
static LayoutRect logicalPaddingBoxRect(const RenderBox& box)
{
    auto writingMode = box.writingMode();
    auto paddingBox = box.paddingBoxRect();
    auto borderBoxSize = box.borderBoxSize();
    if (!writingMode.isHorizontal()) {
        paddingBox = paddingBox.transposedRect();
        borderBoxSize = borderBoxSize.transposedSize();
    }
    if (writingMode.isBlockFlipped())
        paddingBox.setY(borderBoxSize.height() - paddingBox.maxY());
    return paddingBox;
}

// How a flex container aligns an out-of-flow child in its content box in its inline and block axes, as if it were its only flex item
// (css-flexbox-1 §4.1): justify-content in the main axis and align-self in the cross axis, like FlexLayout::staticMainAxisPositionForPositionedFlexItem
// and staticCrossAxisPositionForPositionedFlexItem.
using StaticPositionAlignment = Layout::OutOfFlowGeometry::StaticPosition::Alignment;
static std::pair<StaticPositionAlignment, StaticPositionAlignment> flexStaticPositionAlignments(const RenderFlexibleBox& flexBox, const RenderBox& outOfFlowBox)
{
    using Position = StaticPositionAlignment::Position;
    CheckedRef style = flexBox.style();
    auto isColumn = style->isColumnFlexDirection();
    auto mainAxisAlignment = [&] -> StaticPositionAlignment {
        auto rectangleSize = isColumn ? flexBox.contentBoxLogicalHeight() : flexBox.contentBoxLogicalWidth();
        auto justifyContent = style->justifyContent().resolve(FlexFormattingUtils::contentAlignmentNormalBehavior());
        // With no other flex items, space-around and space-evenly center it, overflowing or not.
        if (justifyContent.distribution() == ContentDistribution::SpaceAround || justifyContent.distribution() == ContentDistribution::SpaceEvenly)
            return { rectangleSize, Position::Center };
        // A reversed flex direction swaps the main-start and main-end edges, not start and end.
        auto isReverse = style->isReverseFlexDirection();
        auto isSafe = justifyContent.overflow() == OverflowAlignment::Safe;
        switch (FlexFormattingUtils::resolveLeftRightAlignment(justifyContent, style, isReverse)) {
        case ContentPosition::Center:
            return { rectangleSize, Position::Center, isSafe };
        case ContentPosition::Start:
            return { rectangleSize, Position::Start, isSafe };
        case ContentPosition::End:
            return { rectangleSize, Position::End, isSafe };
        case ContentPosition::FlexEnd:
            return { rectangleSize, isReverse ? Position::Start : Position::End, isSafe };
        default:
            return { rectangleSize, isReverse ? Position::End : Position::Start, isSafe };
        }
    };
    auto crossAxisAlignment = [&] -> StaticPositionAlignment {
        auto rectangleSize = isColumn ? flexBox.contentBoxLogicalWidth() : flexBox.contentBoxLogicalHeight();
        auto isSafe = outOfFlowBox.style().alignSelf().resolve(style.ptr()).overflow() == OverflowAlignment::Safe;
        // wrap-reverse makes the cross-start edge the end one, which alignmentForFlexItem accounts for in flex-start and flex-end.
        switch (FlexFormattingUtils::alignmentForFlexItem(outOfFlowBox)) {
        case ItemPosition::Center:
        case ItemPosition::AnchorCenter:
            return { rectangleSize, Position::Center, isSafe };
        case ItemPosition::FlexEnd:
        // Without a baseline-sharing group, last baseline alignment falls back to end alignment (css-align-3 §4.2).
        case ItemPosition::LastBaseline:
            return { rectangleSize, Position::End, isSafe };
        case ItemPosition::Stretch:
            return { rectangleSize, FlexFormattingUtils::isWrapReverse(flexBox) ? Position::End : Position::Start, isSafe };
        default:
            return { rectangleSize, Position::Start, isSafe };
        }
    };
    if (isColumn)
        return { crossAxisAlignment(), mainAxisAlignment() };
    return { mainAxisAlignment(), crossAxisAlignment() };
}

// How a grid container aligns an out-of-flow child whose containing block is outside it in the block axis: in its content box, by an align-self
// that centers it or puts it at the end, where it fits, only when all three are horizontal and left to right (PositionedLayoutConstraints::remainingSpaceForStaticAlignment).
static std::optional<StaticPositionAlignment> gridStaticPositionBlockAlignment(const RenderGrid& grid, const RenderBox& outOfFlowBox, const RenderBlock& containingBlock)
{
    auto isHorizontalLeftToRight = [](const RenderElement& renderer) {
        auto writingMode = renderer.writingMode();
        return writingMode.isHorizontal() && writingMode.isBidiLTR();
    };
    if (!isHorizontalLeftToRight(containingBlock) || !isHorizontalLeftToRight(grid) || !isHorizontalLeftToRight(outOfFlowBox))
        return { };
    auto alignSelf = outOfFlowBox.style().alignSelf().resolve(&grid.style());
    if (alignSelf.positionType() != ItemPositionType::NonLegacy || alignSelf.overflow() != OverflowAlignment::Default)
        return { };
    switch (alignSelf.position()) {
    case ItemPosition::Center:
        return StaticPositionAlignment { grid.contentBoxLogicalHeight(), StaticPositionAlignment::Position::Center, true };
    case ItemPosition::FlexEnd:
    case ItemPosition::SelfEnd:
    case ItemPosition::End:
        return StaticPositionAlignment { grid.contentBoxLogicalHeight(), StaticPositionAlignment::Position::End, true };
    default:
        return { };
    }
}

// A point in the border box of a box from the coordinates its children are positioned in (logicalPaddingBoxRect) to physical ones, and back.
static LayoutPoint physicalPoint(const RenderBox& box, LayoutPoint logicalPoint)
{
    auto writingMode = box.writingMode();
    auto borderBoxSize = box.borderBoxSize();
    if (writingMode.isHorizontal())
        return { logicalPoint.x(), writingMode.isBlockFlipped() ? borderBoxSize.height() - logicalPoint.y() : logicalPoint.y() };
    return { writingMode.isBlockFlipped() ? borderBoxSize.width() - logicalPoint.y() : logicalPoint.y(), logicalPoint.x() };
}

static LayoutPoint logicalPoint(const RenderBox& box, LayoutPoint physicalPoint)
{
    auto writingMode = box.writingMode();
    auto borderBoxSize = box.borderBoxSize();
    if (writingMode.isHorizontal())
        return { physicalPoint.x(), writingMode.isBlockFlipped() ? borderBoxSize.height() - physicalPoint.y() : physicalPoint.y() };
    return { physicalPoint.y(), writingMode.isBlockFlipped() ? borderBoxSize.width() - physicalPoint.x() : physicalPoint.x() };
}

// The box aligns to the start of the static-position rectangle in the writing mode of the static-position containing block (css-position-3
// §3.1), which is the end of the containing block's range in an axis where that start runs the other way.
static bool startsAtEnd(WritingMode staticPositionWritingMode, FlowDirection containingBlockDirection)
{
    auto isHorizontal = [](FlowDirection direction) {
        return direction == FlowDirection::LeftToRight || direction == FlowDirection::RightToLeft;
    };
    auto inlineDirection = staticPositionWritingMode.inlineDirection();
    auto direction = isHorizontal(inlineDirection) == isHorizontal(containingBlockDirection) ? inlineDirection : staticPositionWritingMode.blockDirection();
    return direction != containingBlockDirection;
}

// The static position the in-flow layout of its parent gave the box (RenderLayer::staticInlinePosition, staticBlockPosition), relative to the
// border box of its block container, moved through the physical positions of the boxes in between, relative offsets included (like
// PositionedLayoutConstraints::computedInlineStaticDistance), to the padding box of its containing block, whose writing mode they need not have.
static Layout::OutOfFlowGeometry::StaticPosition staticPosition(const RenderBox& outOfFlowBox, const RenderBlock& containingBlock)
{
    CheckedPtr<const RenderElement> staticPositionBlock = outOfFlowBox.parent();
    while (staticPositionBlock->isInlineBox())
        staticPositionBlock = staticPositionBlock->parent();
    CheckedRef blockContainer = downcast<RenderBlock>(*staticPositionBlock);
    auto staticPositionWritingMode = blockContainer->writingMode();
    // A flex container's is the start of its content box, which the layer has until the render tree path aligns the box there
    // (FlexLayout::setStaticPositionForPositionedLayout).
    CheckedPtr flexBox = dynamicDowncast<RenderFlexibleBox>(blockContainer);
    CheckedRef layer = *outOfFlowBox.layer();
    auto staticInlinePosition = flexBox ? flexBox->startOffsetForContent() : layer->staticInlinePosition();
    auto staticBlockPosition = flexBox ? flexBox->borderAndPaddingBefore() : layer->staticBlockPosition();
    auto position = physicalPoint(blockContainer, { staticPositionWritingMode.isLogicalLeftInlineStart() ? staticInlinePosition : blockContainer->logicalWidth() - staticInlinePosition, staticBlockPosition });
    // Each box is positioned in the next one container() goes to, from its block-start edge (RenderBox::blockStartRelativeToPhysicalForChild),
    // and an out-of-flow box between them from the border box of the first fragment of a positioned inline box
    // (RenderBoxModelObject::blockStartRelativeFirstFragmentBorderBoxRect).
    auto nextBox = [](const RenderElement& renderer) -> const RenderBox* {
        auto* container = renderer.container();
        while (!is<RenderBox>(*container))
            container = container->container();
        return downcast<RenderBox>(container);
    };
    for (CheckedPtr<const RenderBox> box = blockContainer.ptr(); box != &containingBlock; box = nextBox(*box)) {
        auto location = box->location();
        if (CheckedPtr inlineBox = box->isOutOfFlowPositioned() ? dynamicDowncast<RenderBoxModelObject>(box->container()) : nullptr; inlineBox && inlineBox->isInlineBox())
            location.moveBy(inlineBox->blockStartRelativeFirstFragmentBorderBoxRect().location());
        CheckedRef container = *nextBox(*box);
        if (container->writingMode().isBlockFlipped()) {
            if (container->isHorizontalWritingMode())
                location.setY(container->borderBoxHeight() - box->borderBoxHeight() - location.y());
            else
                location.setX(container->borderBoxWidth() - box->borderBoxWidth() - location.x());
        }
        position.moveBy(location);
        position.move(box->offsetForInFlowPosition());
    }
    auto writingMode = containingBlock.writingMode();
    position = logicalPoint(containingBlock, position);
    auto paddingBox = logicalPaddingBoxRect(containingBlock);
    auto inlinePosition = writingMode.isLogicalLeftInlineStart() ? position.x() - paddingBox.x() : paddingBox.maxX() - position.x();
    auto result = Layout::OutOfFlowGeometry::StaticPosition {
        .inlinePosition = inlinePosition,
        .blockPosition = position.y() - paddingBox.y(),
        // In the writing mode of its parent, an inline box with a direction of its own included (PositionedLayoutConstraints::computeStaticPosition).
        .inlinePositionIsMarginBoxEnd = startsAtEnd(outOfFlowBox.parent()->writingMode(), writingMode.inlineDirection()),
        .blockPositionIsMarginBoxEnd = startsAtEnd(outOfFlowBox.parent()->writingMode(), writingMode.blockDirection())
    };
    if (flexBox) {
        std::tie(result.inlineAlignment, result.blockAlignment) = flexStaticPositionAlignments(*flexBox, outOfFlowBox);
        // Its inline axis is the containing block's block axis in an orthogonal flow.
        if (staticPositionWritingMode.isOrthogonal(writingMode))
            std::swap(result.inlineAlignment, result.blockAlignment);
    } else if (CheckedPtr grid = dynamicDowncast<RenderGrid>(blockContainer))
        result.blockAlignment = gridStaticPositionBlockAlignment(*grid, outOfFlowBox, containingBlock);
    return result;
}

// The static-position rectangle in the inline axis that justify-self aligns a box whose parent is a block container in, from the static position
// relative to the containing block the box is laid out in, and the writing mode that resolves the alignment (css-position-3 §4.2). Like the render
// tree, an originally inline-level box and one orthogonal to its parent align from the static position without one, the latter in the writing mode
// of the containing block (PositionedLayoutConstraints::computeStaticPosition, staticPositionContainingBlockWritingMode).
// The content box of the parent is that of a layout not committed yet when it has its inline size.
static void setInlineStaticPositionRectangle(Layout::OutOfFlowGeometry::StaticPosition& staticPosition, const RenderBox& outOfFlowBox, const Layout::OutOfFlowContainingBlock& containingBlock, std::optional<LayoutUnit> parentContentBoxInlineSize)
{
    CheckedPtr parent = dynamicDowncast<RenderBox>(outOfFlowBox.parent());
    if (!parent || !parent->isBlockContainer())
        return;
    // A box in the top layer is laid out as if it were a sibling of the root element, in the initial containing block, or the viewport, which
    // has its size, when it is fixed positioned.
    if (RefPtr element = outOfFlowBox.element(); element && element->isInTopLayer()) [[unlikely]] {
        staticPosition.inlineRectangle = std::pair { 0_lu, containingBlock.inlineSize };
        return;
    }
    auto parentWritingMode = parent->writingMode();
    if (parentWritingMode.isOrthogonal(outOfFlowBox.writingMode()) || parentWritingMode.isOrthogonal(containingBlock.writingMode))
        return;
    staticPosition.inlineAlignmentWritingMode = parentWritingMode;
    if (outOfFlowBox.style().originalDisplay().isInlineType())
        return;
    auto size = parentContentBoxInlineSize.value_or(parent->contentBoxLogicalWidth());
    auto start = staticPosition.inlinePositionIsMarginBoxEnd ? staticPosition.inlinePosition - size : staticPosition.inlinePosition;
    staticPosition.inlineRectangle = std::pair { start, start + size };
}

// The border box of the default anchor of a box that position-area or anchor-center positions against it, from the anchor's geometry in the
// render tree, which is committed by the time the containing block lays out its out-of-flow boxes (PositionedLayoutConstraints::captureAnchorGeometry).
static std::optional<Layout::OutOfFlowGeometry::DefaultAnchor> defaultAnchor(const RenderBox& outOfFlowBox, const RenderBlock& containingBlock)
{
    if (!Style::AnchorPositionEvaluator::isLayoutTimeAnchorPositioned(outOfFlowBox.style()))
        return { };
    CheckedPtr anchor = Style::AnchorPositionEvaluator::defaultAnchorForBox(outOfFlowBox);
    if (!anchor)
        return { };
    // Physical and relative to the border box of the containing block, scrolled to the start, but for a scrollbar on the left, which it takes
    // off for PositionedLayoutConstraints, whose containing block starts at the border.
    auto anchorRect = Style::AnchorPositionEvaluator::computeAnchorRectRelativeToContainingBlock(*anchor, containingBlock, outOfFlowBox);
    if (containingBlock.shouldPlaceVerticalScrollbarOnLeft())
        anchorRect.move(containingBlock.verticalScrollbarWidth(), 0);
    auto writingMode = containingBlock.writingMode();
    auto borderBoxSize = containingBlock.borderBoxSize();
    if (!writingMode.isHorizontal()) {
        anchorRect = anchorRect.transposedRect();
        borderBoxSize = borderBoxSize.transposedSize();
    }
    if (writingMode.isBlockFlipped())
        anchorRect.setY(borderBoxSize.height() - anchorRect.maxY());
    auto paddingBox = logicalPaddingBoxRect(containingBlock);
    auto inlineStart = writingMode.isLogicalLeftInlineStart() ? anchorRect.x() - paddingBox.x() : paddingBox.maxX() - anchorRect.maxX();
    return Layout::OutOfFlowGeometry::DefaultAnchor { inlineStart, anchorRect.width(), anchorRect.y() - paddingBox.y(), anchorRect.height() };
}

// The padding box of a scroll container extended to its scrollable overflow (css-position-4 §2.2), relative to its padding box. In the box's
// coordinates, which have the block start at the top or the left.
static std::optional<LayoutRect> scrollableContainingBlock(const RenderBlock& containingBlock)
{
    if (!containingBlock.hasRenderOverflow() || !containingBlock.hasPotentiallyScrollableOverflow())
        return { };
    auto rect = containingBlock.scrollablePaddingAreaOverflowRect();
    auto writingMode = containingBlock.writingMode();
    if (!writingMode.isHorizontal())
        rect = rect.transposedRect();
    auto paddingBox = logicalPaddingBoxRect(containingBlock);
    auto inlineStart = writingMode.isLogicalLeftInlineStart() ? rect.x() - paddingBox.x() : paddingBox.maxX() - rect.maxX();
    return LayoutRect { inlineStart, rect.y() - paddingBox.y(), rect.width(), rect.height() };
}

// The layout viewport and the scrollable overflow of the view, moved by how far the view is scrolled (PositionedLayoutConstraints::expandToScrollableArea),
// relative to the layout viewport.
static LayoutRect fixedPositionOverflowArea(const RenderView& renderView, const Layout::OutOfFlowContainingBlock& layoutViewport)
{
    auto writingMode = renderView.writingMode();
    auto area = renderView.scrollablePaddingAreaOverflowRect();
    area.uniteEvenIfEmpty(writingMode.isHorizontal() ? LayoutRect { 0_lu, 0_lu, layoutViewport.inlineSize, layoutViewport.blockSize } : LayoutRect { 0_lu, 0_lu, layoutViewport.blockSize, layoutViewport.inlineSize });
    CheckedRef frameView = renderView.frameView();
    area.moveBy(-frameView->constrainedScrollPosition(ScrollPosition(frameView->scrollPositionRespectingCustomFixedPosition())));
    if (!writingMode.isHorizontal())
        area = area.transposedRect();
    if (!writingMode.isLogicalLeftInlineStart())
        area.setX(layoutViewport.inlineSize - area.maxX());
    return area;
}

// The line grid of the content of the containing block, which the layout state of the root has for the root (RenderLayoutState::lineGrid).
std::optional<Layout::LineGridInLayoutState> BlockLayout::lineGridOfOutOfFlowContainingBlock(const RenderBlock& containingBlock) const
{
    auto index = m_outOfFlowContainingBlockLineGrids.findIf([&](auto& entry) {
        return entry.first.ptr() == &containingBlock;
    });
    if (index != notFound)
        return m_outOfFlowContainingBlockLineGrids[index].second;
    if (&containingBlock != &rootRenderer())
        return { };
    return lineGridInLayoutStateOf(rootRenderer());
}

// Like RenderBlock::layoutOutOfFlowBoxes once the containing block has its size: the out-of-flow boxes BlockLayout::updateRenderers registered
// on it (RenderBoxModelObject::outOfFlowBoxes()).
void BlockLayout::layoutOutOfFlowBoxes(const RenderBlock& containingBlock, PaintInvalidation& paintInvalidation, RelayoutChildren relayoutChildren, RenderBox* onlyOutOfFlowBox)
{
    auto* outOfFlowBoxes = containingBlock.outOfFlowBoxes();
    // content-visibility skips the ones in a box whose content it skips, which the commit leaves as they are.
    if ((!outOfFlowBoxes && !onlyOutOfFlowBox) || containingBlock.layoutContext().isSkippedContentRootForLayout(containingBlock))
        return;
    auto writingMode = containingBlock.writingMode();
    auto paddingBox = logicalPaddingBoxRect(containingBlock);
    auto paddingBoxInlineStart = writingMode.isLogicalLeftInlineStart() ? paddingBox.x() : containingBlock.logicalWidth() - paddingBox.maxX();
    auto paddingBoxContainingBlock = Layout::OutOfFlowContainingBlock { writingMode, containingBlock.hasPotentiallyScrollableOverflow(), paddingBoxInlineStart, paddingBox.y(), paddingBox.width(), paddingBox.height(), scrollableContainingBlock(containingBlock) };
    auto inlineBoxContainingBlock = [&](const RenderBoxModelObject& inlineBox) {
        // The fragments are in the block container whose inline content the inline box is in, which may be an anonymous block inside the
        // containing block.
        auto inlineContentRootOffset = LayoutSize { };
        for (CheckedPtr<const RenderBlock> block = inlineBox.containingBlock(); block && block != &containingBlock; block = block->containingBlock())
            inlineContentRootOffset += LayoutSize { block->logicalLeft(), block->logicalTop() };
        return LayoutIntegration::inlineBoxContainingBlock(inlineBox, writingMode, containingBlock.logicalWidth(), inlineContentRootOffset);
    };
    // Where the border box of a replaced element is in the block that keeps the out-of-flow boxes inside it.
    auto replacedElementOffset = [&](const RenderReplaced& replaced) {
        auto offset = LayoutSize { replaced.logicalLeft(), replaced.logicalTop() };
        for (CheckedPtr<const RenderBlock> block = replaced.containingBlock(); block && block != &containingBlock; block = block->containingBlock())
            offset += LayoutSize { block->logicalLeft(), block->logicalTop() };
        return offset;
    };
    // The containing block a positioned replaced element with content of its own forms (a drawable canvas): its padding box, from where it is
    // in the block that keeps the box (RenderBox::containingBlockRangeForPositioned).
    auto replacedElementContainingBlock = [&](const RenderReplaced& replaced) {
        auto offset = replacedElementOffset(replaced);
        auto inlineSize = replaced.paddingBoxLogicalWidth();
        auto logicalLeft = offset.width() + replaced.borderLogicalLeft();
        auto inlineStart = writingMode.isLogicalLeftInlineStart() ? logicalLeft : containingBlock.logicalWidth() - logicalLeft - inlineSize;
        return Layout::OutOfFlowContainingBlock { writingMode, false, inlineStart, offset.height() + replaced.borderBefore(), inlineSize, replaced.paddingBoxLogicalHeight() };
    };
    auto integrationUtils = BlockIntegrationUtils { paintInvalidation };
    auto multiColumnContainerLayout = BlockIntegrationUtils::MultiColumnContainerLayout { [&](const RenderBlockFlow& container, const Layout::ConstraintsForBlockContent& constraints, const Layout::BlockLayoutState& flowBlockLayoutState, const Layout::RootLineGrid& lineGrid, const Function<Layout::BlockLayoutResult()>& layoutContent) {
        return layoutMultiColumnContainerContent(integrationUtils, container, constraints, flowBlockLayoutState, lineGrid, layoutContent);
    } };
    integrationUtils.setMultiColumnContainerLayout(&multiColumnContainerLayout);
    auto blockLayoutState = Layout::BlockLayoutState { { } };
    auto containingBlockLineGrid = onlyOutOfFlowBox ? lineGridInRenderTreeLayoutState(containingBlock) : lineGridOfOutOfFlowContainingBlock(containingBlock);
    // In content the root breaks into fragmentainers, the content of an out-of-flow block container fragments across the ones its containing
    // block is in (css-break-3 §5.5), from where the box starts in the strip, like the root's content (BlockLayout::layout), except inside a
    // box that cannot be split, which the render tree does not paginate (RenderLayoutState::computePaginationInformation).
    CheckedRef<const RenderBlockFlow> fragmentationRoot = rootRenderer();
    auto* renderTreeLayoutState = containingBlock.view().frameView().layoutContext().layoutState();
    auto fragmentation = onlyOutOfFlowBox ? fragmentationForContainingBlock(containingBlock, renderTreeLayoutState) : fragmentationForRoot(rootRenderer(), renderTreeLayoutState);
    if (fragmentation && is<RenderMultiColumnFlow>(rootRenderer()))
        fragmentation->columnBalancer = m_columnBalancer;
    // Or the columns of the multi-column flow of a multi-column container in the root's content the containing block is in, whose layout stays
    // open until the commit finishes it (finishMultiColumnFlowLayout), with the column block sizes of that layout, like the render tree lays the
    // box out with the flow's content (RenderBlock::layoutOutOfFlowBoxes from RenderBlockFlow::layoutBlock).
    for (CheckedPtr<const RenderBlock> block = &containingBlock; block && !m_multiColumnFlowLayouts.isEmpty(); block = block->containingBlock()) {
        CheckedPtr multiColumnFlow = dynamicDowncast<RenderMultiColumnFlow>(*block);
        if (!multiColumnFlow)
            continue;
        for (auto& multiColumnFlowLayout : m_multiColumnFlowLayouts) {
            if (&multiColumnFlowLayout->columnBalancer.multiColumnFlow() != multiColumnFlow.get())
                continue;
            fragmentationRoot = *multiColumnFlow;
            fragmentation = Fragmentation { Layout::FragmentainerConstraints::Type::Column, { }, { }, !multiColumnFlow->shouldCheckColumnBreaks(), &multiColumnFlowLayout->columnBalancer };
        }
        break;
    }
    // From where the root starts in the columns of the multi-column flow the render tree lays it out in. The strip of the one box starts where
    // its containing block does in those columns, or on its page.
    auto containingBlockStripLogicalTop = 0_lu;
    if (onlyOutOfFlowBox) {
        if (fragmentation && columnFlowOf(fragmentationRoot, *fragmentation))
            containingBlockStripLogicalTop = containingBlock.offsetFromLogicalTopOfFirstPage();
    } else {
        if (fragmentation && !is<RenderMultiColumnFlow>(fragmentationRoot) && columnFlowOf(fragmentationRoot, *fragmentation))
            containingBlockStripLogicalTop = fragmentationRoot->offsetFromLogicalTopOfFirstPage();
        for (CheckedPtr<const RenderBlock> block = &containingBlock; fragmentation && block != fragmentationRoot.ptr(); block = block->containingBlock()) {
            if (block->isUnsplittableForPagination())
                fragmentation = std::nullopt;
            containingBlockStripLogicalTop += block->logicalTop();
        }
    }
    auto fragmentedContentLayout = Layout::BlockFormattingContext::FragmentedOutOfFlowContentLayout { [&](const RenderBlockFlow& box, const Layout::BlockLayoutState& initialBlockLayoutState, const Layout::ConstraintsForBlockContent& constraints, const Layout::BoxGeometry& geometry, const Layout::RootLineGrid& lineGrid, LayoutUnit borderBoxBlockStart) {
        return layoutAcrossFragmentainers(fragmentationRoot, *fragmentation, integrationUtils, box, initialBlockLayoutState, constraints, geometry, lineGrid, containingBlockStripLogicalTop + borderBoxBlockStart, false);
    } };
    // And so does the content of the block formatting context roots with a block size of their own in it.
    auto rootContentLayout = BlockIntegrationUtils::FragmentedContentLayout { [&](const RenderBlockFlow& box, const Layout::BlockLayoutState& initialBlockLayoutState, const Layout::ConstraintsForBlockContent& constraints, const Layout::BoxGeometry& geometry, const Layout::RootLineGrid& lineGrid, LayoutUnit borderBoxStripLogicalTop, bool appliesForcedBreaks) {
        return layoutAcrossFragmentainers(fragmentationRoot, *fragmentation, integrationUtils, box, initialBlockLayoutState, constraints, geometry, lineGrid, borderBoxStripLogicalTop, appliesForcedBreaks);
    } };
    if (fragmentation)
        integrationUtils.setFragmentedContentLayout(&rootContentLayout);
    // The boxes the render tree lays out in the columns of a multi-column flow the root's content has paginate from the flow's layout state, like
    // in the layout of its content (BlockLayout::layoutMultiColumnContainerContent).
    auto flowLayoutState = std::optional<LayoutStateMaintainer> { };
    if (CheckedPtr multiColumnFlow = dynamicDowncast<RenderMultiColumnFlow>(fragmentationRoot); multiColumnFlow && multiColumnFlow != &rootRenderer()) {
        SUPPRESS_MEMORY_UNSAFE_CAST CheckedRef mutableMultiColumnFlow = const_cast<RenderMultiColumnFlow&>(*multiColumnFlow);
        auto relayoutChildren = RelayoutChildren::No;
        auto pageLogicalHeight = LayoutUnit { };
        auto pageLogicalHeightChanged = false;
        mutableMultiColumnFlow->checkForPaginationLogicalHeightChange(relayoutChildren, pageLogicalHeight, pageLogicalHeightChanged);
        flowLayoutState.emplace(mutableMultiColumnFlow, multiColumnFlow->locationOffset(), true, pageLogicalHeight, pageLogicalHeightChanged);
    }
    auto layoutOutOfFlowBoxAndContent = [&](RenderBox& box) {
        CheckedRef outOfFlowBox = box;
        // Like RenderElement::layoutIfNeeded, which captures how far scrolling between an anchor-positioned box and its default anchor moves
        // it when it lays the box out. Capturing again compares with the previous capture, which tells style resolution to resolve anchor()
        // and position-visibility again. The block formatting context places a box that position-area or anchor-center positions again also
        // when it does not need layout, from where its default anchor is now, which the capture has to follow.
        CheckedRef outOfFlowBoxStyle = outOfFlowBox->style();
        auto capturesScrollSnapshots = Style::AnchorPositionEvaluator::isAnchorPositioned(outOfFlowBoxStyle) && (outOfFlowBox->needsLayout() || Style::AnchorPositionEvaluator::isLayoutTimeAnchorPositioned(outOfFlowBoxStyle));
        auto outOfFlowContainingBlock = paddingBoxContainingBlock;
        if (fragmentation)
            outOfFlowContainingBlock.borderBoxStripLogicalTop = containingBlockStripLogicalTop;
        auto boxStaticPosition = staticPosition(outOfFlowBox, containingBlock);
        auto boxDefaultAnchor = defaultAnchor(outOfFlowBox, containingBlock);
        auto flipsInlineAxis = false;
        if (CheckedPtr container = outOfFlowBox->container(); container && (container->isInlineBox() || is<RenderReplaced>(*container))) {
            if (CheckedPtr replaced = dynamicDowncast<RenderReplaced>(*container))
                outOfFlowContainingBlock = replacedElementContainingBlock(*replaced);
            else
                outOfFlowContainingBlock = inlineBoxContainingBlock(downcast<RenderBoxModelObject>(*container));
            // The static position and the default anchor are relative to the padding box of the block.
            auto inlineOffset = outOfFlowContainingBlock.inlineStart - paddingBoxContainingBlock.inlineStart;
            auto blockOffset = outOfFlowContainingBlock.blockStart - paddingBoxContainingBlock.blockStart;
            boxStaticPosition.inlinePosition -= inlineOffset;
            boxStaticPosition.blockPosition -= blockOffset;
            if (boxDefaultAnchor) {
                boxDefaultAnchor->inlineStart -= inlineOffset;
                boxDefaultAnchor->blockStart -= blockOffset;
            }
            // One with a direction of its own gives it to the containing block (css-position-3 §2.1, PositionedLayoutConstraints'
            // m_containingWritingMode), which lays the box out from its own inline start, the other side of the block's.
            if (container->writingMode().isInlineOpposing(writingMode)) {
                flipsInlineAxis = true;
                outOfFlowContainingBlock.writingMode = container->writingMode();
                outOfFlowContainingBlock.inlineStart = containingBlock.logicalWidth() - outOfFlowContainingBlock.inlineStart - outOfFlowContainingBlock.inlineSize;
                boxStaticPosition.inlinePosition = outOfFlowContainingBlock.inlineSize - boxStaticPosition.inlinePosition;
                boxStaticPosition.inlinePositionIsMarginBoxEnd = !boxStaticPosition.inlinePositionIsMarginBoxEnd;
                if (boxDefaultAnchor)
                    boxDefaultAnchor->inlineStart = outOfFlowContainingBlock.inlineSize - boxDefaultAnchor->inlineStart - boxDefaultAnchor->inlineSize;
            }
        }
        // A grid container is the grid area the grid-placement properties of the box give it, where auto lines are its padding edges
        // (css-grid-2 §9.3, RenderGrid::gridAreaRangeForOutOfFlow), and the static-position rectangle of its child (css-position-3 §4.1.2).
        if (CheckedPtr grid = dynamicDowncast<RenderGrid>(containingBlock)) {
            // Where position-area positions the box, the auto lines are the edges of the scrollable containing block it divides, which is
            // the padding box with its scrollable overflow (RenderGrid::gridAreaRangeForOutOfFlow).
            auto range = [&](Style::GridTrackSizingDirection direction, LayoutUnit paddingBoxStart, LayoutUnit paddingBoxSize) {
                CheckedRef style = outOfFlowBox->style();
                if (!style->positionArea().isNone() && style->gridItemStart(direction).isAuto() && style->gridItemEnd(direction).isAuto())
                    return LayoutRange { paddingBoxStart, paddingBoxSize };
                return grid->gridAreaRangeForOutOfFlow(outOfFlowBox, direction);
            };
            auto columns = range(Style::GridTrackSizingDirection::Columns, outOfFlowContainingBlock.inlineStart, outOfFlowContainingBlock.inlineSize);
            auto rows = range(Style::GridTrackSizingDirection::Rows, outOfFlowContainingBlock.blockStart, outOfFlowContainingBlock.blockSize);
            auto inlineOffset = columns.min() - outOfFlowContainingBlock.inlineStart;
            auto blockOffset = rows.min() - outOfFlowContainingBlock.blockStart;
            if (inlineOffset || blockOffset || columns.size() != outOfFlowContainingBlock.inlineSize || rows.size() != outOfFlowContainingBlock.blockSize) {
                outOfFlowContainingBlock.originalContainingBlock = LayoutRect { -inlineOffset, -blockOffset, outOfFlowContainingBlock.inlineSize, outOfFlowContainingBlock.blockSize };
                outOfFlowContainingBlock.inlineStart = columns.min();
                outOfFlowContainingBlock.blockStart = rows.min();
                outOfFlowContainingBlock.inlineSize = columns.size();
                outOfFlowContainingBlock.blockSize = rows.size();
                outOfFlowContainingBlock.scrollableContainingBlock = { };
            }
            if (outOfFlowBox->parent() == grid.get())
                boxStaticPosition = Layout::OutOfFlowGeometry::StaticPosition { .alignsInGridArea = true };
            else {
                boxStaticPosition.inlinePosition -= inlineOffset;
                boxStaticPosition.blockPosition -= blockOffset;
            }
            if (boxDefaultAnchor) {
                boxDefaultAnchor->inlineStart -= inlineOffset;
                boxDefaultAnchor->blockStart -= blockOffset;
            }
        }
        // The view is the initial containing block of the absolutely positioned boxes it contains, which can overflow it where it scrolls
        // (PositionedLayoutConstraints::containerAllowsInfiniteOverflow), and gives the fixed positioned ones the layout viewport
        // (RenderBox::containingBlockRangeForPositioned), from its left (top in vertical writing modes).
        if (CheckedPtr renderView = dynamicDowncast<RenderView>(containingBlock)) {
            if (outOfFlowBox->isFixedPositioned()) {
                outOfFlowContainingBlock.inlineSize = renderView->clientLogicalWidthForFixedPosition();
                outOfFlowContainingBlock.blockSize = renderView->clientLogicalHeightForFixedPosition();
                if (!writingMode.isLogicalLeftInlineStart()) {
                    outOfFlowContainingBlock.inlineStart = renderView->logicalWidth() - outOfFlowContainingBlock.inlineSize;
                    boxStaticPosition.inlinePosition -= outOfFlowContainingBlock.inlineStart;
                    if (boxDefaultAnchor)
                        boxDefaultAnchor->inlineStart -= outOfFlowContainingBlock.inlineStart;
                }
                if (boxDefaultAnchor && renderView->hasRenderOverflow())
                    outOfFlowContainingBlock.fixedPositionOverflowArea = fixedPositionOverflowArea(*renderView, outOfFlowContainingBlock);
            } else
                outOfFlowContainingBlock.isScrollContainer = true;
        }
        setInlineStaticPositionRectangle(boxStaticPosition, outOfFlowBox, outOfFlowContainingBlock, { });
        // What -webkit-fill-available resolves to in the block axis: the available block size of the containing block, which is not the
        // inset-modified containing block (RenderBox::computeSizingKeywordLogicalContentHeightUsing), and what the content of a box with an
        // auto block size gets from it (RenderBox::availableLogicalHeightUsing).
        outOfFlowContainingBlock.fillAvailableBlockSize = containingBlock.availableLogicalHeight(AvailableLogicalHeightType::ExcludeMarginBorderPadding);
        outOfFlowContainingBlock.availableBlockSizeIncludingMarginBorderPadding = containingBlock.availableLogicalHeight(AvailableLogicalHeightType::IncludeMarginBorderPadding);
        auto layoutOutOfFlowBox = [&] {
            // Like LineClampUpdater, which keeps line-clamp and -webkit-line-clamp out of an out-of-flow block container.
            auto* renderTreeLayoutState = outOfFlowBox->view().frameView().layoutContext().layoutState();
            auto clearsLineClamp = renderTreeLayoutState && is<RenderBlockFlow>(outOfFlowBox);
            auto legacyLineClamp = clearsLineClamp ? renderTreeLayoutState->legacyLineClamp() : std::nullopt;
            auto lineClamp = clearsLineClamp ? renderTreeLayoutState->lineClamp() : std::nullopt;
            if (legacyLineClamp)
                renderTreeLayoutState->setLegacyLineClamp({ });
            if (lineClamp)
                renderTreeLayoutState->setLineClamp({ });
            // Nor does the content of an out-of-flow box that cannot be split break, which it lays out whole from where it starts, nor that of a
            // multi-column container, which the fragmentainers slice where it is.
            CheckedPtr outOfFlowBlockContainer = dynamicDowncast<RenderBlockFlow>(outOfFlowBox);
            auto breaksContent = fragmentation && !outOfFlowBox->isUnsplittableForPagination() && !(outOfFlowBlockContainer && outOfFlowBlockContainer->multiColumnFlow());
            auto result = Layout::BlockFormattingContext { rootRenderer(), integrationUtils, blockLayoutState }.layoutOutOfFlowBox(outOfFlowBox, outOfFlowContainingBlock, boxStaticPosition, boxDefaultAnchor, containingBlockLineGrid, breaksContent ? &fragmentedContentLayout : nullptr);
            // Back to the inline start of the block, which the box is last in the result after its content.
            if (flipsInlineAxis) {
                auto& geometry = result.boxes.last().geometry;
                ASSERT(result.boxes.last().renderer.ptr() == outOfFlowBox.ptr());
                geometry.setLeft(containingBlock.logicalWidth() - Layout::BoxGeometry::borderBoxLeft(geometry) - geometry.borderBoxWidth());
                geometry.setHorizontalMargin({ geometry.marginEnd(), geometry.marginStart() });
            }
            // A box in a replaced element is in the coordinates of the replaced element, which positions it (RenderBox::location): from its left,
            // and its inline start in the geometry of right-to-left content.
            if (CheckedPtr replaced = dynamicDowncast<RenderReplaced>(outOfFlowBox->container())) {
                auto& geometry = result.boxes.last().geometry;
                auto offset = replacedElementOffset(*replaced);
                geometry.setLeft(Layout::BoxGeometry::borderBoxLeft(geometry) + (writingMode.isLogicalLeftInlineStart() ? -offset.width() : offset.width()));
                geometry.setTop(Layout::BoxGeometry::borderBoxTop(geometry) - offset.height());
            }
            if (legacyLineClamp)
                renderTreeLayoutState->setLegacyLineClamp(legacyLineClamp);
            if (lineClamp)
                renderTreeLayoutState->setLineClamp(lineClamp);
            LOG_WITH_STREAM(Layout, stream << "BlockLayout for out-of-flow box (" << outOfFlowBox.ptr() << "): " << result);
            auto hasAutoScrollbarChanges = updateRenderers(result, paintInvalidation, relayoutChildren);
            return std::pair { hasAutoScrollbarChanges, WTF::move(result) };
        };
        blockLayoutState.setLastFormattedLineRoots({ });
        auto [hasAutoScrollbarChanges, result] = layoutOutOfFlowBox();
        if (auto lastFormattedLineRoots = lastFormattedLineRootsForTrimEnd(nullptr, result, integrationUtils); !lastFormattedLineRoots.isEmpty()) {
            blockLayoutState.setLastFormattedLineRoots(WTF::move(lastFormattedLineRoots));
            hasAutoScrollbarChanges |= layoutOutOfFlowBox().first;
        }
        // Once more when its auto scrollbars, or those of the scroll containers in it, come or go (RelayoutScopeForScrollbarChange).
        if (hasAutoScrollbarChanges) {
            layOutInlineContentWithAutoScrollbarChangesAgain(integrationUtils, outOfFlowBox);
            layoutOutOfFlowBox();
        }
        m_boxesWithAutoScrollbarChanges.clear();
        if (capturesScrollSnapshots)
            Style::AnchorPositionEvaluator::captureScrollSnapshots(outOfFlowBox);
    };
    // One box, for a containing block whose own layout lays out its out-of-flow boxes and finishes them (layoutOutOfFlowBox).
    if (onlyOutOfFlowBox) {
        layoutOutOfFlowBoxAndContent(*onlyOutOfFlowBox);
        return;
    }
    // Laying out a box registers the out-of-flow boxes in it, which can make the list grow while it is iterated (like in RenderBlock::layoutOutOfFlowBoxes).
    for (CheckedRef outOfFlowBox : *outOfFlowBoxes)
        layoutOutOfFlowBoxAndContent(outOfFlowBox);
    SUPPRESS_MEMORY_UNSAFE_CAST CheckedRef mutableContainingBlock = const_cast<RenderBlock&>(containingBlock);
    // The transforms of the boxes that depend on where they are in their containing block (offset-path), before the overflow they extend.
    for (CheckedRef outOfFlowBox : *outOfFlowBoxes) {
        if (MotionPath::needsUpdateAfterContainingBlockLayout(outOfFlowBox->style().offsetPath()))
            outOfFlowBox->updateLayerTransform();
    }
    // Fixed positioned boxes do not scroll with the content, so they add no scrollable overflow, and a positioned inline box places the boxes from
    // its first fragment (RenderBlock::addOverflowFromOutOfFlowBoxes).
    downcast<RenderBlockFlow>(mutableContainingBlock).addOverflowFromOutOfFlowBoxes();
}

// The block formatting context lays out the boxes in the layout root again, but not the inline content it keeps when nothing in it changed
// (BlockIntegrationUtils::layoutInlineContent), which the floats and inline-blocks it lays out are in. Not by marking the boxes for layout: one
// whose scroll info a layout of its own updated again would toggle its scrollbars back.
void BlockLayout::layOutInlineContentWithAutoScrollbarChangesAgain(BlockIntegrationUtils& integrationUtils, const RenderBox& layoutRoot)
{
    for (auto& box : std::exchange(m_boxesWithAutoScrollbarChanges, { })) {
        for (CheckedPtr<const RenderBox> ancestor = box.ptr(); ancestor && ancestor != &layoutRoot; ancestor = ancestor->containingBlock()) {
            if (CheckedPtr containingBlock = dynamicDowncast<RenderBlockFlow>(ancestor->containingBlock()); containingBlock && isAtomicInlineLevelBoxLaidOutByBlockFormattingContext(*ancestor))
                integrationUtils.layOutInlineContentAgain(*containingBlock);
        }
    }
}

bool BlockLayout::updateRenderers(const Layout::BlockLayoutResult& result, PaintInvalidation& paintInvalidation, RelayoutChildren relayoutChildren)
{
    m_outOfFlowContainingBlockLineGrids.appendVector(result.outOfFlowContainingBlockLineGrids);
    auto hasAutoScrollbarChanges = false;
    // This is the only place where the block formatting context's renderers are written, and the only place where its logical
    // coordinates (from the inline start of each containing block) are mapped to the render tree's.
    auto mutableRenderer = [](const CheckedRef<const RenderBox>& renderer) -> CheckedRef<RenderBox> {
        SUPPRESS_MEMORY_UNSAFE_CAST CheckedRef mutableRenderer = const_cast<RenderBox&>(renderer.get());
        return mutableRenderer;
    };

    // The containing block of an in-flow block-level box is its parent, or the block container whose inline content it is in.
    auto containingBlockOf = [](const RenderBox& box) -> const RenderBox& {
        if (box.isOutOfFlowPositioned() || box.parent()->isInlineBox())
            return *box.containingBlock();
        return downcast<RenderBox>(*box.parent());
    };
    // The paint invalidation works from the geometry before anything is written.
    struct PreviousState {
        LayoutRect borderBoxRect;
        bool everHadLayout { false };
        bool needsLayout { false };
        LayoutRect contentBoxRect;
        LayoutRect scrollableOverflowRect;
    };
    auto previousStates = Vector<PreviousState> { };
    auto layoutRepainters = Vector<LayoutRepainter> { };
    // A box after the clamp point is hidden with its content, which is not laid out.
    for (auto& invisibleBox : result.invisibleBoxes) {
        CheckedRef renderer = mutableRenderer(invisibleBox);
        LineClampUpdater::setIsForcedHidden(renderer, true);
        LineClampUpdater::skipLayoutForForcedHidden(renderer);
    }

    previousStates.reserveInitialCapacity(result.boxes.size());
    layoutRepainters.reserveInitialCapacity(result.boxes.size());
    for (auto& box : result.boxes) {
        CheckedRef renderer = mutableRenderer(box.renderer);
        previousStates.append({ renderer->borderBoxRectInContainer(), renderer->everHadLayout(), renderer->needsLayout(), renderer->contentBoxRect(), renderer->layoutOverflowRect() });
        // The formatting context of a box laid out through the render tree invalidated it when it laid it out.
        layoutRepainters.append(LayoutRepainter { renderer, box.isLaidOutThroughRenderTree ? std::optional { LayoutRepainter::CheckForRepaint::No } : std::nullopt });
    }

    for (auto& box : result.boxes) {
        CheckedRef renderer = mutableRenderer(box.renderer);
        auto& geometry = box.geometry;
        // Margins follow the direction of the containing block.
        auto containingBlockWritingMode = containingBlockOf(renderer).writingMode();
        renderer->setMarginStart(geometry.marginStart(), containingBlockWritingMode);
        renderer->setMarginEnd(geometry.marginEnd(), containingBlockWritingMode);
        renderer->setMarginBefore(geometry.marginBefore(), containingBlockWritingMode);
        renderer->setMarginAfter(geometry.marginAfter(), containingBlockWritingMode);
        // Sizes and positions are in the writing mode of the containing block, which an orthogonal box does not share.
        auto borderBoxSize = LayoutSize { geometry.borderBoxWidth(), geometry.borderBoxHeight() };
        renderer->setBorderBoxSize(containingBlockWritingMode.isHorizontal() ? borderBoxSize : borderBoxSize.transposedSize());
        // A column set takes the column inline size and count of its multi-column flow (RenderMultiColumnSet::updateLogicalWidth), also those
        // the multi-column container gives the flow without laying it out again, like when printing starts, where it has one column.
        if (CheckedPtr columnSet = dynamicDowncast<RenderMultiColumnSet>(renderer))
            columnSet->setComputedColumnWidthAndCount(columnSet->multiColumnFlow()->columnWidth(), columnSet->multiColumnFlow()->columnCount());
        // What RenderBlockFlow::layoutBlock leaves for the parent to collapse with, when the parent is laid out by the render tree path
        // and this box is not laid out again. A box laid out through the render tree has them from its own layout, in its own writing
        // mode, which an orthogonal box does not share with the block formatting context.
        if (CheckedPtr blockFlow = box.isLaidOutThroughRenderTree ? nullptr : dynamicDowncast<RenderBlockFlow>(renderer)) {
            if (!blockFlow->floatsPlacedByBlockFormattingContext().isEmpty())
                renderer->view().frameView().layoutContext().addRootWithFloatsPlacedByBlockFormattingContext(blockFormattingContextRootOf(*blockFlow));
            if (blockFlow->writingMode().isOrthogonal(containingBlockOf(*blockFlow).writingMode())) {
                // A root orthogonal to its containing block has its own margins, in its own writing mode, which its content does not collapse
                // with (RenderBlockFlow::layoutBlock's initMaxMarginValues).
                auto marginBefore = blockFlow->marginBefore(blockFlow->writingMode());
                auto marginAfter = blockFlow->marginAfter(blockFlow->writingMode());
                blockFlow->setMaxMarginBeforeValues(std::max(0_lu, marginBefore), std::max(0_lu, -marginBefore));
                blockFlow->setMaxMarginAfterValues(std::max(0_lu, marginAfter), std::max(0_lu, -marginAfter));
                blockFlow->setHasMarginBeforeQuirk(blockFlow->style().marginBefore().hasQuirk());
                blockFlow->setHasMarginAfterQuirk(blockFlow->style().marginAfter().hasQuirk());
            } else {
                blockFlow->setMaxMarginBeforeValues(box.collapsedMarginsBefore.positive, box.collapsedMarginsBefore.negative);
                blockFlow->setMaxMarginAfterValues(box.collapsedMarginsAfter.positive, box.collapsedMarginsAfter.negative);
                blockFlow->setHasMarginBeforeQuirk(box.marginBeforeIsQuirky);
                blockFlow->setHasMarginAfterQuirk(box.marginAfterIsQuirky);
            }
        }
    }

    // The render tree measures the logical left from the left (top in vertical writing modes) edge of the containing block in
    // either direction, so placing a box in a right-to-left containing block needs the containing block's final width.
    for (auto& box : result.boxes) {
        CheckedRef renderer = mutableRenderer(box.renderer);
        auto& geometry = box.geometry;
        CheckedRef containingBlock = containingBlockOf(renderer);
        auto logicalLeft = Layout::BoxGeometry::borderBoxLeft(geometry);
        if (!containingBlock->writingMode().isLogicalLeftInlineStart())
            logicalLeft = containingBlock->logicalWidth() - logicalLeft - geometry.borderBoxWidth();
        auto location = LayoutPoint { logicalLeft, Layout::BoxGeometry::borderBoxTop(geometry) };
        auto physicalLocation = containingBlock->writingMode().isHorizontal() ? location : location.transposedPoint();
        // The render tree places a box whose containing block is a positioned inline box from the border box of the first fragment of the
        // inline box, which is in the block container whose inline content the inline box is in
        // (RenderBoxModelObject::blockStartRelativeFirstFragmentBorderBoxRect).
        if (CheckedPtr container = renderer->isOutOfFlowPositioned() ? renderer->container() : nullptr; container && container->isInlineBox()) {
            for (CheckedPtr<const RenderBlock> block = container->containingBlock(); block && block != containingBlock.ptr(); block = block->containingBlock())
                physicalLocation -= toLayoutSize(block->location());
            physicalLocation -= toLayoutSize(downcast<RenderBoxModelObject>(*container).blockStartRelativeFirstFragmentBorderBoxRect().location());
        }
        renderer->setLocation(physicalLocation);
    }

    // The column sets each box in a fragmented flow spans, which client rects and hit testing look up (RenderFragmentedFlow::computedFragmentRangeForBox),
    // and which are otherwise the one its containing block starts in, a set before a column spanner for a box after it. From where the box is in the flow,
    // which the layout state of a root around a multi-column container it lays out does not paginate (RenderBox::offsetFromLogicalTopOfFirstPage).
    for (auto& box : result.boxes) {
        CheckedRef renderer = box.renderer;
        CheckedPtr fragmentedFlow = renderer->enclosingFragmentedFlow();
        if (!fragmentedFlow || !fragmentedFlow->hasValidFragmentInfo())
            continue;
        auto blockStart = fragmentedFlow->offsetFromLogicalTopOfFirstFragment(renderer.ptr());
        auto blockEnd = blockStart + renderer->containingBlock()->logicalHeightForChild(renderer);
        fragmentedFlow->setFragmentRangeForBox(renderer, fragmentedFlow->fragmentAtBlockOffset(nullptr, blockStart, true), fragmentedFlow->fragmentAtBlockOffset(nullptr, blockEnd, true));
    }

    // What RenderBox::computePercentageLogicalHeight does for a box whose percentage block size resolves against a table cell, or looks past the
    // root: the containing block it resolves against registers it, which makes the table lay the cell out again once the row has its height
    // (RenderTableSection::relayoutCellIfFlexed), and lays it out again when that containing block lays out
    // (RenderBlockFlow::dirtyForLayoutFromPercentageHeightDescendantsIfBasisChanged). So does a float or an inline-block, and one that looks
    // past one, which are in inline content that the block formatting context keeps when nothing in it changed
    // (BlockIntegrationUtils::layoutInlineContent). The block formatting context lays the others out whenever the root lays out.
    for (auto& box : result.boxes) {
        CheckedRef renderer = mutableRenderer(box.renderer);
        if (box.isLaidOutThroughRenderTree || !Layout::BlockFormattingUtils::hasPercentageBlockSize(renderer, renderer->writingMode()))
            continue;
        auto looksPastRoot = false;
        auto looksPastAtomicInlineLevelBox = renderer->isFloating() || renderer->isInline();
        CheckedPtr containingBlock = renderer->containingBlock();
        while (containingBlock && renderer->skipContainingBlockForPercentHeightCalculation(*containingBlock, renderer->isHorizontalWritingMode() != containingBlock->isHorizontalWritingMode())) {
            looksPastRoot |= containingBlock == &rootRenderer();
            looksPastAtomicInlineLevelBox |= containingBlock->isFloating() || containingBlock->isInline();
            containingBlock = containingBlock->containingBlock();
        }
        if (containingBlock && (looksPastRoot || looksPastAtomicInlineLevelBox || is<RenderTableCell>(*containingBlock)))
            containingBlock->addPercentHeightDescendant(renderer);
    }

    // An out-of-flow child: its layer keeps the static position, and its containing block registers it, to lay it out once it has its size.
    for (auto& outOfFlowBox : result.outOfFlowBoxes) {
        CheckedRef renderer = mutableRenderer(outOfFlowBox.renderer);
        CheckedRef layer = *renderer->layer();
        if (layer->staticBlockPosition() != outOfFlowBox.staticBlockPosition) {
            layer->setStaticBlockPosition(outOfFlowBox.staticBlockPosition);
            CheckedRef style = renderer->style();
            if (style->hasStaticBlockPosition(renderer->parent()->isHorizontalWritingMode()))
                renderer->setChildNeedsLayout(MarkingBehavior::OnlyThis);
        }
        layer->setStaticInlinePosition(outOfFlowBox.staticInlinePosition);
        CheckedPtr containingBlock = renderer->containingBlock();
        containingBlock->addOutOfFlowBox(renderer);
    }

    // How far each box and its containing block moved within the root. While a box is laid out, the render tree's layout delta holds
    // that offset so that its paint invalidation sees it where it was. In reverse post-order the containing block comes before the box.
    auto locationChanges = Vector<LayoutSize>(result.boxes.size());
    auto containingBlockLocationChanges = Vector<LayoutSize>(result.boxes.size());
    // Whether the containing block of each box lays out the box again, like RenderBlockFlow::layoutBlock: its in-flow children when its content
    // box moved or changed along its inline axis, and its out-of-flow ones when it changed at all (the root and the containing block of the
    // out-of-flow boxes outside the result say so).
    auto containingBlockRelaysOutChildren = Vector<bool>(result.boxes.size());
    auto containingBlockIndexes = Vector<size_t> { };
    for (auto boxIndex = result.boxes.size(); boxIndex--;) {
        CheckedRef renderer = result.boxes[boxIndex].renderer;
        while (!containingBlockIndexes.isEmpty() && result.boxes[containingBlockIndexes.last()].renderer.ptr() != &containingBlockOf(renderer))
            containingBlockIndexes.removeLast();
        containingBlockRelaysOutChildren[boxIndex] = [&] {
            if (containingBlockIndexes.isEmpty())
                return relayoutChildren == RelayoutChildren::Yes;
            auto previousContentBox = previousStates[containingBlockIndexes.last()].contentBoxRect;
            CheckedRef containingBlock = result.boxes[containingBlockIndexes.last()].renderer;
            auto contentBox = containingBlock->contentBoxRect();
            if (renderer->isOutOfFlowPositioned())
                return previousContentBox != contentBox;
            if (containingBlock->writingMode().isHorizontal())
                return previousContentBox.x() != contentBox.x() || previousContentBox.width() != contentBox.width();
            return previousContentBox.y() != contentBox.y() || previousContentBox.height() != contentBox.height();
        }();
        containingBlockLocationChanges[boxIndex] = containingBlockIndexes.isEmpty() ? LayoutSize { } : locationChanges[containingBlockIndexes.last()];
        locationChanges[boxIndex] = containingBlockLocationChanges[boxIndex] + (previousStates[boxIndex].borderBoxRect.location() - renderer->location());
        containingBlockIndexes.append(boxIndex);
    }

    CheckedRef layoutContext = rootRenderer().view().frameView().layoutContext();
    // The layout state has the paint offset of the root only, not of the boxes inside.
    auto layoutStateDisabler = LayoutStateDisabler { layoutContext.get() };
    auto invalidateWithLayoutDelta = [&](LayoutSize layoutDelta, NOESCAPE auto&& invalidate) {
        layoutContext->addLayoutDelta(layoutDelta);
        invalidate();
        layoutContext->addLayoutDelta(-layoutDelta);
    };

    // The block containers whose inline content has inline-blocks the block formatting context laid out, whose overflow the inline formatting
    // context took from their renderers before they had their new geometry.
    auto inlineContentRootsWithLaidOutInlineBlocks = SingleThreadWeakHashSet<RenderBlock> { };
    for (auto& box : result.boxes) {
        if (!box.isLaidOutThroughRenderTree && box.renderer->isInline())
            inlineContentRootsWithLaidOutInlineBlocks.add(*box.renderer->containingBlock());
    }
    // Descendants come before their ancestors, which the overflow of the ancestors needs.
    for (size_t boxIndex = 0; boxIndex < result.boxes.size(); ++boxIndex) {
        auto& box = result.boxes[boxIndex];
        CheckedRef renderer = mutableRenderer(box.renderer);
        // The formatting context of a box laid out through the render tree did what follows for it.
        CheckedPtr blockFlow = box.isLaidOutThroughRenderTree ? nullptr : dynamicDowncast<RenderBlockFlow>(renderer);
        if (blockFlow) {
            // What RenderBlock::layoutExcludedChildren leaves: the legend's share of the fieldset's block-start border and margin.
            if (blockFlow->isFieldset()) {
                blockFlow->setIntrinsicBorderForFieldset(box.fieldsetIntrinsicBorder);
                blockFlow->setIntrinsicMarginBeforeForFieldset(box.fieldsetIntrinsicMarginBefore);
            }
            blockFlow->clearOverflow();
            // Like RenderBlockFlow::layoutBlock: a negative align-content shift moves the content above the content box, where the box allows its
            // overflow (RenderBlockFlow::allowedLayoutOverflow).
            auto appliesAlignContent = !blockFlow->style().alignContent().isNormal() && !blockFlow->isRenderTableCell() && !is<HTMLInputElement>(blockFlow->element());
            auto alignContentShift = appliesAlignContent ? Layout::BlockFormattingUtils::alignContentShift(*blockFlow, box.geometry.contentBoxHeight() - box.intrinsicContentBlockSize) : 0_lu;
            blockFlow->setAlignContentShiftForOverflow(alignContentShift);
            // Like RenderBlockFlow::layoutBlock, the content area ends where the content does, not where the box does.
            auto contentArea = blockFlow->blockStartRelativeContentBoxRect();
            auto contentBlockEnd = blockFlow->borderAndPaddingBefore() + box.intrinsicContentBlockSize + alignContentShift;
            auto isHorizontalWritingMode = blockFlow->writingMode().isHorizontal();
            if (isHorizontalWritingMode)
                contentArea.shiftMaxYEdgeTo(contentBlockEnd);
            else
                contentArea.shiftMaxXEdgeTo(contentBlockEnd);
            // The transforms of the children that depend on the size of their containing block (offset-path), before the overflow they extend.
            blockFlow->updateInFlowDescendantTransformsAfterLayout();
            // The inline formatting context took the overflow of the block-level boxes and of the inline-blocks the block formatting context laid
            // out in the inline content from their renderers, before they had their new geometry. content-visibility leaves the content it skips
            // as it is.
            if (CheckedPtr lineLayout = blockFlow->inlineLayout(); lineLayout && (lineLayout->hasBlocks() || inlineContentRootsWithLaidOutInlineBlocks.contains(*blockFlow)) && !blockFlow->layoutContext().isSkippedContentRootForLayout(*blockFlow))
                lineLayout->updateOverflow();
            blockFlow->computeInFlowOverflow(contentArea, isHorizontalWritingMode ? RenderBox::ComputeOverflowOptions::MarginsExtendContentAreaX : RenderBox::ComputeOverflowOptions::MarginsExtendContentAreaY);
            BlockIntegrationUtils::placeOutsideListMarker(*blockFlow);
            // Like RenderBlockFlow::layoutBlock, once the box has its size and its in-flow overflow. The render tree path lays them all out again
            // when its size changed.
            auto& previousState = previousStates[boxIndex];
            auto relaysOutOutOfFlowBoxes = blockFlow->isDocumentElementRenderer() || previousState.borderBoxRect.size() != renderer->borderBoxRectInContainer().size() || previousState.contentBoxRect != renderer->contentBoxRect();
            invalidateWithLayoutDelta(locationChanges[boxIndex], [&] {
                layoutOutOfFlowBoxes(*blockFlow, paintInvalidation, relaysOutOutOfFlowBoxes ? RelayoutChildren::Yes : RelayoutChildren::No);
            });
            if (CheckedPtr multiColumnFlow = dynamicDowncast<RenderMultiColumnFlow>(*blockFlow))
                finishMultiColumnFlowLayout(*multiColumnFlow);
        }
        // Like RenderBlockFlow::layoutBlock: the transform depends on the size of the box (transform-origin).
        renderer->updateLayerTransform();

        // What RenderBlockFlow::layoutBlock invalidates: changes inside the box, at the place it had before it moved.
        auto damagedInlineContent = std::optional<PaintInvalidation::LogicalTopAndBottom> { };
        if (blockFlow) {
            // The geometry is in the writing mode of the containing block, whose inline axis is the box's block axis in an orthogonal flow.
            auto blockAxisBorderAndPadding = blockFlow->writingMode().isOrthogonal(containingBlockOf(*blockFlow).writingMode()) ? box.geometry.horizontalBorderAndPadding() : box.geometry.verticalBorderAndPadding();
            damagedInlineContent = paintInvalidation.damagedInlineContentLogicalTopAndBottom(*blockFlow, blockAxisBorderAndPadding + box.intrinsicContentBlockSize);
            if (CheckedPtr cache = protect(blockFlow->document())->existingAXObjectCache(); cache && damagedInlineContent)
                cache->onLaidOutInlineContent(*blockFlow);
        }
        invalidateWithLayoutDelta(locationChanges[boxIndex], [&] {
            auto didInvalidateWholeBox = layoutRepainters[boxIndex].repaintAfterLayout();
            if (damagedInlineContent && !didInvalidateWholeBox)
                downcast<RenderBlockFlow>(renderer).repaintInlineContentAfterLayout(damagedInlineContent->logicalTop, damagedInlineContent->logicalBottom);
        });
        // What RenderBlock::layout and RenderBlock::recomputeLogicalWidth do once the box is laid out. The scroll size and position of a
        // scroll container follow its new overflow, and so do its auto scrollbars, which lay it out again when they come or go, or the
        // ancestor whose size they change (RelayoutScopeForScrollbarChange). Not when the render tree path would not lay the box out: nothing in
        // it needed layout and its containing block does not lay out its children again, unless its size, its content box (which its scrollbars
        // take space from) or its scrollable overflow changed, or its scroll size is not that of its overflow anymore, which the layout its auto
        // scrollbars coming or going started changed, measured with the scrollbars before (RenderLayerScrollableArea::updateScrollInfoAfterLayout).
        // That keeps a scroll position that scrolling moved off its snap position there (ScrollableArea::resnapAfterLayout).
        if (blockFlow) {
            auto& previousState = previousStates[boxIndex];
            auto hasStaleScrollSize = [&] {
                CheckedPtr layer = blockFlow->layer();
                CheckedPtr scrollableArea = layer ? layer->scrollableArea() : nullptr;
                auto overflowRect = blockFlow->layoutOverflowRect();
                return scrollableArea && (scrollableArea->scrollWidth() != roundToInt(overflowRect.width()) || scrollableArea->scrollHeight() != roundToInt(overflowRect.height()));
            };
            auto mayHaveNewScrollInfo = previousState.needsLayout || containingBlockRelaysOutChildren[boxIndex] || previousState.borderBoxRect.size() != renderer->borderBoxRectInContainer().size()
                || previousState.contentBoxRect != renderer->contentBoxRect() || previousState.scrollableOverflowRect != renderer->layoutOverflowRect() || hasStaleScrollSize();
            if (auto scrollbarUpdate = mayHaveNewScrollInfo ? blockFlow->updateScrollInfoAfterLayout() : std::nullopt; scrollbarUpdate && !scrollbarUpdate->autoScrollbarChanges().isEmpty()) {
                auto& autoScrollbarChanges = scrollbarUpdate->autoScrollbarChanges();
                blockFlow->repaint();
                CheckedRef style = blockFlow->style();
                if (style->overflowX() == Overflow::Auto || style->overflowY() == Overflow::Auto) {
                    auto& subtreeScrollbarChangesState = blockFlow->layoutContext().subtreeScrollbarChangesState();
                    auto sizesAffected = subtreeScrollbarChangesState && subtreeScrollbarChangesState->isEligibleForScrollbarHandlingByAncestor(*blockFlow) ? subtreeScrollbarChangesState->sizesAffectedForSubtreeRootFromScrollbarChanges(*blockFlow, autoScrollbarChanges) : EnumSet<LogicalBoxAxis> { };
                    if (!sizesAffected.isEmpty())
                        subtreeScrollbarChangesState->addRendererWithScrollbarChange(*blockFlow, sizesAffected);
                    else {
                        // One whose inline size comes from its content, like a textarea that sizes itself like its content, measures it again with
                        // its scrollbars (RenderBlock::relayoutRenderBlockForScrollbarChange), and so do the boxes sized from it.
                        if (blockFlow->sizesLogicalWidthToFitContent())
                            blockFlow->invalidateContentLogicalWidths(MarkingBehavior::ContainingBlockChain, &rootRenderer());
                        hasAutoScrollbarChanges = true;
                        m_boxesWithAutoScrollbarChanges.append(*blockFlow);
                    }
                }
            }
            blockFlow->setShouldForceRelayoutChildren(false);
        }
        renderer->invalidateBackgroundObscurationStatus();
        renderer->setScrollAnchoringSuppressionStyleChanged(false);
        // Its skipped content has had its layout skipped, and is laid out once it is not skipped anymore.
        if (blockFlow && blockFlow->layoutContext().isSkippedContentRootForLayout(*blockFlow))
            blockFlow->clearNeedsLayoutForSkippedContent();
        renderer->clearNeedsLayout();
        // What RenderMultiColumnSet::layout does once the column set has its position and size: the largest column block size the multi-column
        // container leaves it from there, and the fragments of the multi-column flow, once the last column set has them too.
        if (CheckedPtr columnSet = dynamicDowncast<RenderMultiColumnSet>(renderer))
            columnSet->updateAfterLayout();
        // What RenderListBox::layout does once the list box has its size: its scrollbar for the rows it has room for, and its scroll position.
        if (CheckedPtr listBox = dynamicDowncast<RenderListBox>(blockFlow))
            listBox->updateScrollingAfterLayout();

        // Paint invalidation of the box if it is new or moved.
        if (!renderer->checkForRepaintDuringLayout())
            continue;
        auto& previousState = previousStates[boxIndex];
        invalidateWithLayoutDelta(containingBlockLocationChanges[boxIndex], [&] {
            if (!previousState.everHadLayout)
                renderer->repaint();
            else if (!renderer->parent()->selfNeedsLayout())
                renderer->repaintDuringLayoutIfMoved(previousState.borderBoxRect);
        });
    }
    // Once the boxes have their overflow, and their containing blocks their positions.
    if (CheckedPtr multiColumnFlow = dynamicDowncast<RenderMultiColumnFlow>(rootRenderer()))
        updateSpaceShortageForSizeContainment(*multiColumnFlow, result, m_columnBalancer);
    return hasAutoScrollbarChanges;
}

} // namespace LayoutIntegration
} // namespace WebCore
