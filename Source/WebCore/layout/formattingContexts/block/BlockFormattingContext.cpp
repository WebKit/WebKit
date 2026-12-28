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
#include "BlockItemsBuilder.h"
#include "RenderBlockFlow.h"
#include "RenderBoxInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderObjectInlines.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "UsedStyle.h"
#include <wtf/Borrow.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {
namespace Layout {

WTF_MAKE_TZONE_ALLOCATED_IMPL(BlockFormattingContext);

BlockFormattingContext::BlockFormattingContext(const RenderBlockFlow& root)
    : m_root(root)
{
}

BlockLayoutResult BlockFormattingContext::layout(const ConstraintsForBlockContent& constraints)
{
    ASSERT(m_containingBlockStates.isEmpty());
    auto result = BlockLayoutResult { };
    auto horizontalConstraints = constraints.horizontal();
    m_containingBlockStates.append({
        .blockContainer = root(),
        .geometry = { },
        .inlineRange = { horizontalConstraints.logicalLeft, horizontalConstraints.logicalWidth },
        .borderBoxBlockStart = 0_lu,
        .blockStartBorderAndPadding = constraints.logicalTop(),
        .contentBoxBlockSize = constraints.contentBoxBlockSize(),
        .margins = { }
    });
    // "Margins of elements that establish new block formatting contexts [...] do not collapse with their in-flow children." (CSS 2.2 §8.3.1)
    m_marginCollapse.resetAdjoiningMargins(m_containingBlockStates.last().contentBoxBlockStart());
    // FIXME: Keep the block items across layouts and invalidate them on tree and formatting context participation changes.
    layoutBlockItems(BlockItemsBuilder { root() }.build(), result);

    ASSERT(m_containingBlockStates.size() == 1);
    // "If it has block-level children, the height is the distance between the top margin-edge of the topmost block-level child box and the
    // bottom margin-edge of the bottommost block-level child box." (CSS 2.2 §10.6.7) Negative margins may pull that above the content box top.
    result.maxContentBlockSize = std::max(0_lu, m_marginCollapse.collapsedMarginEnd() - m_containingBlockStates.last().contentBoxBlockStart());
    return result;
}

void BlockFormattingContext::layoutBlockItems(const BlockItemList& blockItems, BlockLayoutResult& result)
{
    for (auto& blockItem : borrow(blockItems)) {
        CheckedRef box = blockItem.box();
        switch (blockItem.type()) {
        case BlockItem::Type::BlockContainerStart:
            handleBlockContainerStart(box);
            break;
        case BlockItem::Type::BlockContainerEnd:
            handleBlockContainerEnd(box, result);
            break;
        }
    }
}

void BlockFormattingContext::handleBlockContainerStart(const RenderBox& blockContainer)
{
    // Appending may move the stack, so the containing block's state is borrowed only while the new state is built.
    auto blockContainerState = computeBlockContainerState(blockContainer, borrow(m_containingBlockStates)->last());
    m_marginCollapse.startBlockContainer(blockContainerState, borrow(m_containingBlockStates)->last());
    if (blockContainerState.blockStartBorderAndPadding)
        resolveBorderBoxBlockStarts(blockContainerState);
    m_containingBlockStates.append(WTF::move(blockContainerState));
}

ContainingBlockState BlockFormattingContext::computeBlockContainerState(const RenderBox& blockContainer, const ContainingBlockState& containingBlockState) const
{
    auto geometry = computeBorderAndPadding(blockContainer, containingBlockState.inlineRange.size());
    computeInlineSizeAndMargins(blockContainer, containingBlockState, geometry);
    geometry.setLeft(containingBlockState.inlineRange.min() + geometry.marginStart());
    return {
        .blockContainer = blockContainer,
        .geometry = geometry,
        .inlineRange = { geometry.borderAndPaddingStart(), geometry.contentBoxWidth() },
        .borderBoxBlockStart = { },
        .blockStartBorderAndPadding = geometry.borderAndPaddingBefore(),
        .contentBoxBlockSize = BlockFormattingUtils::definiteContentBoxBlockSize(blockContainer, geometry, containingBlockState.contentBoxBlockSize, root().writingMode()),
        .margins = { }
    };
}

void BlockFormattingContext::handleBlockContainerEnd(const RenderBox& blockContainer, BlockLayoutResult& result)
{
    auto blockContainerState = m_containingBlockStates.takeLast();
    ASSERT(blockContainerState.blockContainer.ptr() == &blockContainer);
    Borrow containingBlockStates = m_containingBlockStates;
    auto& containingBlockState = containingBlockStates->last();
    m_marginCollapse.endBlockContainer(blockContainerState, containingBlockState);
    // Nothing in its content separated its block-start margin from its block-end margin. Unless its own block size, block-end border or padding
    // does, the margins collapse through it.
    if (!blockContainerState.borderBoxBlockStart && !BlockMarginCollapse::marginsCollapseThrough(blockContainer, blockContainerState.geometry, containingBlockState.contentBoxBlockSize, root().writingMode()))
        resolveBorderBoxBlockStarts(blockContainerState);
    placeInContainingBlock(blockContainer, WTF::move(blockContainerState), result);
}

void BlockFormattingContext::placeInContainingBlock(const RenderBox& box, ContainingBlockState&& blockContainerState, BlockLayoutResult& result)
{
    Borrow containingBlockStates = m_containingBlockStates;
    auto& containingBlockState = containingBlockStates->last();
    ASSERT(containingBlockState.borderBoxBlockStart || !blockContainerState.borderBoxBlockStart);
    auto& geometry = blockContainerState.geometry;
    auto& collapsedBlockStartMargins = blockContainerState.margins.collapsedBlockStartMargins();

    if (!blockContainerState.borderBoxBlockStart) {
        computeBlockSize(box, { }, containingBlockState, geometry);
        ASSERT(!geometry.borderBoxHeight());
        // "If the element's margins are collapsed with its parent's top margin, the top border edge of the box is defined to be the same as
        // the parent's. Otherwise, [...] The position of the element's top border edge is the same as it would have been if the element had
        // a non-zero bottom border." (CSS 2.2 §8.3.1)
        if (containingBlockState.borderBoxBlockStart)
            geometry.setTop(m_marginCollapse.collapsedMarginEnd() - *containingBlockState.borderBoxBlockStart);
        else
            geometry.setTop({ });
        m_marginCollapse.addCollapsedThroughBlockEndMargin(blockContainerState, containingBlockState);
        auto collapsedBlockEndMargins = AdjoiningMargins { };
        collapsedBlockEndMargins.add(geometry.marginAfter());
        result.boxes.append({ box, WTF::move(geometry), { }, collapsedBlockStartMargins, collapsedBlockEndMargins });
        return;
    }

    CheckedRef style = box.style();
    auto writingMode = root().writingMode();
    auto blockEndMarginCollapsesWithChildren = !geometry.borderAndPaddingAfter() && BlockFormattingUtils::blockSizeBehavesAsAuto(style->logicalHeight(writingMode), containingBlockState.contentBoxBlockSize);
    // "the bottom edge of the bottom (possibly collapsed) margin of its last in-flow child, if the child's bottom margin does not collapse
    // with the element's bottom margin", "the bottom border edge of the last in-flow child whose top margin doesn't collapse with the
    // element's bottom margin" (CSS 2.2 §10.6.3). Negative margins may pull that above the content box top.
    auto contentBoxBlockEnd = blockEndMarginCollapsesWithChildren ? m_marginCollapse.adjoiningMarginsStart() : m_marginCollapse.collapsedMarginEnd();
    auto maxContentBlockSize = std::max(0_lu, contentBoxBlockEnd - blockContainerState.contentBoxBlockStart());
    computeBlockSize(box, maxContentBlockSize, containingBlockState, geometry);
    // "The bottom margin of an in-flow block box with a 'height' of 'auto' and a 'min-height' of zero collapses with its last in-flow
    // block-level child's bottom margin" (CSS 2.2 §8.3.1). Like RenderBlockFlow::layoutBlock, any min-height or max-height that changes
    // the auto block size separates them.
    auto minimumOrMaximumBlockSizeSeparatesMargins = geometry.contentBoxHeight() != maxContentBlockSize;
    auto borderBoxBlockStart = *blockContainerState.borderBoxBlockStart;
    m_marginCollapse.addBlockEndMargin(geometry.marginAfter(), blockEndMarginCollapsesWithChildren && !minimumOrMaximumBlockSizeSeparatesMargins, borderBoxBlockStart + geometry.borderBoxHeight());
    geometry.setTop(borderBoxBlockStart - *containingBlockState.borderBoxBlockStart);
    result.boxes.append({ box, WTF::move(geometry), maxContentBlockSize, collapsedBlockStartMargins, m_marginCollapse.adjoiningMargins() });
}

// "no line boxes, no clearance, no padding and no border separate them" (CSS 2.2 §8.3.1): the block container separates the adjoining margins
// from the ones that follow, so they collapse into one margin. It ends at the top border edge of the block container and of the block
// containers still waiting for theirs, whose margins were part of it. The margins that follow start at its content box top.
void BlockFormattingContext::resolveBorderBoxBlockStarts(ContainingBlockState& blockContainerState)
{
    ASSERT(!blockContainerState.borderBoxBlockStart);
    auto borderBoxBlockStart = m_marginCollapse.collapsedMarginEnd();
    blockContainerState.borderBoxBlockStart = borderBoxBlockStart;
    Borrow containingBlockStates = m_containingBlockStates;
    for (auto index = containingBlockStates->size(); index--;) {
        auto& containingBlockState = containingBlockStates[index];
        if (containingBlockState.borderBoxBlockStart)
            break;
        containingBlockState.borderBoxBlockStart = borderBoxBlockStart;
    }
    m_marginCollapse.resetAdjoiningMargins(blockContainerState.contentBoxBlockStart());
}

BoxGeometry BlockFormattingContext::computeBorderAndPadding(const RenderBox& box, LayoutUnit containingBlockInlineSize) const
{
    auto writingMode = box.writingMode();
    auto geometry = BoxGeometry { };
    auto usedStyle = UsedStyle { box };
    auto borderWidths = usedStyle.borderWidths();
    geometry.setBorder({
        { borderWidths.start(writingMode), borderWidths.end(writingMode) },
        { borderWidths.before(writingMode), borderWidths.after(writingMode) }
    });
    // Percentages refer to the inline size of the containing block, on every side (CSS 2.2 §8.4).
    geometry.setPadding({
        { usedStyle.paddingStart(containingBlockInlineSize), usedStyle.paddingEnd(containingBlockInlineSize) },
        { usedStyle.paddingBefore(containingBlockInlineSize), usedStyle.paddingAfter(containingBlockInlineSize) }
    });
    return geometry;
}

void BlockFormattingContext::computeInlineSizeAndMargins(const RenderBox& box, const ContainingBlockState& containingBlockState, BoxGeometry& geometry) const
{
    auto writingMode = root().writingMode();
    auto containingBlockInlineSize = containingBlockState.inlineRange.size();
    auto usedStyle = UsedStyle { box };
    // Percentages "refer to width of containing block" (CSS 2.2 §8.3). "If 'margin-top', or 'margin-bottom' are auto, their used value is 0."
    // (CSS 2.2 §10.6.3)
    geometry.setVerticalMargin({ usedStyle.marginBefore(writingMode, containingBlockInlineSize).valueOrZero(), usedStyle.marginAfter(writingMode, containingBlockInlineSize).valueOrZero() });
    CheckedRef containingBlockStyle = containingBlockState.blockContainer->style();
    auto [borderBoxInlineSize, marginStart, marginEnd] = BlockFormattingUtils::inlineSizeAndMargins(box, geometry.horizontalBorderAndPadding(), containingBlockInlineSize, containingBlockStyle.get());
    geometry.setContentBoxWidth(borderBoxInlineSize - geometry.horizontalBorderAndPadding());
    // Unlike border and padding, the inline-start and inline-end margins follow the direction of the containing block.
    geometry.setHorizontalMargin({ marginStart, marginEnd });
}

void BlockFormattingContext::computeBlockSize(const RenderBox& box, LayoutUnit maxContentBlockSize, const ContainingBlockState& containingBlockState, BoxGeometry& geometry) const
{
    auto borderAndPaddingBlockSize = geometry.verticalBorderAndPadding();
    auto blockSize = BlockFormattingUtils::borderBoxBlockSize(box, borderAndPaddingBlockSize, maxContentBlockSize, containingBlockState.contentBoxBlockSize, root().writingMode());
    geometry.setContentBoxHeight(blockSize - borderAndPaddingBlockSize);
}

}
}
