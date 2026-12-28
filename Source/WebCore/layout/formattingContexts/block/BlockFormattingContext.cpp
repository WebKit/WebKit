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

BlockLayoutResult BlockFormattingContext::layout(const ConstraintsForInFlowContent& constraints)
{
    ASSERT(m_containingBlockStates.isEmpty());
    auto result = BlockLayoutResult { };
    auto horizontalConstraints = constraints.horizontal();
    m_containingBlockStates.append({
        .blockContainer = root(),
        .geometry = { },
        .inlineRange = { horizontalConstraints.logicalLeft, horizontalConstraints.logicalWidth },
        .contentBoxBlockStart = constraints.logicalTop(),
        .blockStartForNextChild = constraints.logicalTop()
    });
    // FIXME: Keep the block items across layouts and invalidate them on tree and formatting context participation changes.
    layoutBlockItems(BlockItemsBuilder { root() }.build(), result);

    ASSERT(m_containingBlockStates.size() == 1);
    Borrow containingBlockStates = m_containingBlockStates;
    const auto& rootState = containingBlockStates->last();
    result.maxContentBlockSize = rootState.blockStartForNextChild - rootState.contentBoxBlockStart;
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
    m_containingBlockStates.append(WTF::move(blockContainerState));
}

ContainingBlockState BlockFormattingContext::computeBlockContainerState(const RenderBox& blockContainer, const ContainingBlockState& containingBlockState) const
{
    auto geometry = computeBorderAndPadding(blockContainer, containingBlockState.inlineRange.size());
    computeInlineSizeAndMargins(blockContainer, containingBlockState, geometry);
    // FIXME: Collapse margins in the block axis (CSS 2.2 §8.3.1).
    geometry.setTopLeft({ containingBlockState.inlineRange.min() + geometry.marginStart(), containingBlockState.blockStartForNextChild });
    return {
        .blockContainer = blockContainer,
        .geometry = geometry,
        .inlineRange = { geometry.borderAndPaddingStart(), geometry.contentBoxWidth() },
        .contentBoxBlockStart = geometry.borderAndPaddingBefore(),
        .blockStartForNextChild = geometry.borderAndPaddingBefore()
    };
}

void BlockFormattingContext::handleBlockContainerEnd(const RenderBox& blockContainer, BlockLayoutResult& result)
{
    auto blockContainerState = m_containingBlockStates.takeLast();
    ASSERT(blockContainerState.blockContainer.ptr() == &blockContainer);
    auto maxContentBlockSize = blockContainerState.blockStartForNextChild - blockContainerState.contentBoxBlockStart;
    auto& geometry = blockContainerState.geometry;
    computeBlockSize(blockContainer, maxContentBlockSize, geometry);
    m_containingBlockStates.last().blockStartForNextChild = BoxGeometry::borderBoxTop(geometry) + geometry.borderBoxHeight();
    result.boxes.append({ blockContainer, WTF::move(geometry), maxContentBlockSize });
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
    CheckedRef containingBlockStyle = containingBlockState.blockContainer->style();
    auto [borderBoxInlineSize, marginStart, marginEnd] = BlockFormattingUtils::inlineSizeAndMargins(box, geometry.horizontalBorderAndPadding(), containingBlockState.inlineRange.size(), containingBlockStyle.get());
    geometry.setContentBoxWidth(borderBoxInlineSize - geometry.horizontalBorderAndPadding());
    // Unlike border and padding, the inline-start and inline-end margins follow the direction of the containing block.
    geometry.setHorizontalMargin({ marginStart, marginEnd });
    // Block-axis margins are zero or auto here: "If 'margin-top', or 'margin-bottom' are auto, their used value is 0." (CSS 2.2 §10.6.3)
    geometry.setVerticalMargin({ });
}

void BlockFormattingContext::computeBlockSize(const RenderBox& box, LayoutUnit maxContentBlockSize, BoxGeometry& geometry) const
{
    auto borderAndPaddingBlockSize = geometry.verticalBorderAndPadding();
    auto blockSize = BlockFormattingUtils::borderBoxBlockSize(box, borderAndPaddingBlockSize, maxContentBlockSize, root().writingMode());
    geometry.setContentBoxHeight(blockSize - borderAndPaddingBlockSize);
}

}
}
