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
#include "BlockMarginCollapse.h"

#include "BlockFormattingContext.h"
#include "BlockFormattingUtils.h"
#include "LayoutBoxGeometry.h"
#include "RenderBox.h"
#include "RenderElementStyleInlines.h"
#include "StyleComputedStyle+GettersInlines.h"

namespace WebCore {
namespace Layout {

bool BlockMarginCollapse::marginsCollapseThrough(const RenderBox& box, const BoxGeometry& geometry, std::optional<LayoutUnit> containingBlockContentBoxBlockSize, WritingMode writingMode)
{
    if (geometry.borderAndPaddingAfter())
        return false;
    CheckedRef style = box.style();
    // Like RenderBlock::isSelfCollapsingBlock, a calc() min-height counts as not zero.
    auto& minimumBlockSize = style->logicalMinHeight(writingMode);
    if (minimumBlockSize.isKnownPositive() || minimumBlockSize.isCalculated())
        return false;
    auto& blockSize = style->logicalHeight(writingMode);
    return blockSize.isKnownZero() || BlockFormattingUtils::blockSizeBehavesAsAuto(blockSize, containingBlockContentBoxBlockSize);
}

void BlockMarginCollapse::resetAdjoiningMargins(LayoutUnit adjoiningMarginsStart)
{
    m_adjoiningMargins = { };
    m_adjoiningMarginsStart = adjoiningMarginsStart;
}

void BlockMarginCollapse::startBlockContainer(ContainingBlockState& blockContainerState, const ContainingBlockState& containingBlockState)
{
    auto blockStartMargin = blockContainerState.geometry.marginBefore();
    m_adjoiningMargins.add(blockStartMargin);
    auto& margins = blockContainerState.margins;
    margins.m_collapsedBlockStartMargins.add(blockStartMargin);
    margins.m_blockStartMarginCollapsesWithContainingBlock = !containingBlockState.borderBoxBlockStart;
}

void BlockMarginCollapse::endBlockContainer(const ContainingBlockState& blockContainerState, ContainingBlockState& containingBlockState)
{
    auto& margins = blockContainerState.margins;
    if (margins.m_blockStartMarginCollapsesWithContainingBlock)
        containingBlockState.margins.m_collapsedBlockStartMargins.add(margins.m_collapsedBlockStartMargins);
}

void BlockMarginCollapse::addCollapsedThroughBlockEndMargin(const ContainingBlockState& blockContainerState, ContainingBlockState& containingBlockState)
{
    auto blockEndMargin = blockContainerState.geometry.marginAfter();
    m_adjoiningMargins.add(blockEndMargin);
    if (blockContainerState.margins.m_blockStartMarginCollapsesWithContainingBlock)
        containingBlockState.margins.m_collapsedBlockStartMargins.add(blockEndMargin);
}

void BlockMarginCollapse::addBlockEndMargin(LayoutUnit margin, bool collapsesWithChildren, LayoutUnit borderBoxBlockEnd)
{
    // "bottom margin of a last in-flow child and bottom margin of its parent if the parent has 'auto' computed height". Otherwise the box
    // separates the margins before it from the ones after it.
    if (!collapsesWithChildren)
        m_adjoiningMargins = { };
    m_adjoiningMargins.add(margin);
    m_adjoiningMarginsStart = borderBoxBlockEnd;
}

}
}
