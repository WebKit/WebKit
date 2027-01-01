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
#include "RenderBoxInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderObjectDocument.h"
#include "StyleComputedStyle+GettersInlines.h"

namespace WebCore {
namespace Layout {

bool BlockMarginCollapse::marginsCollapseThrough(const BoxState& boxState, const ConstraintsForBlockContent& constraints, WritingMode writingMode)
{
    auto& geometry = boxState.geometry;
    if (geometry.borderAndPaddingAfter())
        return false;
    CheckedRef box = boxState.box;
    // Quirks mode: a body that fills its parent to a positive block size separates its margins. Only its own block-end margin counts here, not its children's.
    auto collapsedBlockStartMargin = boxState.collapsedMargins.collapsedBlockStartMargins().collapsedValue();
    if (box->stretchesToViewport() && BlockQuirks::bodyFillingBorderBoxBlockSize(collapsedBlockStartMargin, geometry.marginAfter(), constraints) > 0)
        return false;
    CheckedRef style = box->style();
    // A calc() min-height counts as not zero, whatever it resolves to.
    auto& minimumBlockSize = style->logicalMinHeight(writingMode);
    if (minimumBlockSize.isKnownPositive() || minimumBlockSize.isCalculated())
        return false;
    auto& blockSize = style->logicalHeight(writingMode);
    // Stretch, also as the basis of a calc-size(), is not a "zero or 'auto' computed 'height'" or a "zero computed 'min-height'" (CSS 2.2 §8.3.1), also where it resolves to zero or behaves as auto.
    if (minimumBlockSize.isStretch() || blockSize.isStretch())
        return false;
    // "For the purpose of margin collapsing, if the block axis is the ratio-dependent axis, it is not considered to have a computed block-size of auto." (css-sizing-4 §4.2.1)
    if (BlockFormattingUtils::isBlockAxisRatioDependent(box, constraints, writingMode))
        return false;
    // Where size containment or an empty editing host gives an empty box a positive block size, its margins stay apart, like a line box keeps them (CSS 2.2 §8.3.1).
    auto contentBlockSize = box->shouldApplySizeContainment() ? std::optional { box->explicitIntrinsicInnerLogicalHeight().value_or(0_lu) } : BlockFormattingUtils::emptyContentBlockSize(box);
    if (contentBlockSize && BlockFormattingUtils::borderBoxBlockSize(box, geometry, *contentBlockSize, constraints, writingMode) > 0)
        return false;
    // CSS 2.2 §8.3.1 predates calc-size(), which "acts like this keyword" (css-sizing-4 §7) but can size a box without content: a positive size keeps the margins apart, and a calc-size() height without a keyword basis that resolves to zero counts as zero.
    if (blockSize.isCalcSize() || minimumBlockSize.isCalcSize()) {
        if (BlockFormattingUtils::borderBoxBlockSize(box, geometry, 0_lu, constraints, writingMode) > 0)
            return false;
        if (blockSize.isCalcSize() && blockSize.isSpecified())
            return true;
    }
    return blockSize.isKnownZero() || BlockFormattingUtils::blockSizeBehavesAsAuto(blockSize, constraints);
}

BlockMarginCollapse::BlockMarginCollapse(const RenderBox& root)
{
    if (root.documentState().inQuirksMode())
        m_quirkContainerMargins.emplace(root);
}

LayoutUnit BlockMarginCollapse::collapsedMarginEndForCollapsedThroughBox() const
{
    if (!m_quirkContainerMargins)
        return collapsedMarginEnd();
    auto margins = m_adjoiningMargins;
    margins.add(m_quirkContainerMargins->blockStartSidesMargins());
    return m_adjoiningMarginsStart + margins.collapsedValue();
}

void BlockMarginCollapse::resetAdjoiningMargins(LayoutUnit adjoiningMarginsStart)
{
    m_adjoiningMargins = { };
    m_adjoiningMarginsStart = adjoiningMarginsStart;
}

LayoutUnit BlockMarginCollapse::separateMargins(const BoxState& boxState)
{
    if (m_quirkContainerMargins)
        m_quirkContainerMargins->separateMargins(boxState.box, m_adjoiningMargins);
    return collapsedMarginEnd();
}

void BlockMarginCollapse::startBlockContainer(BoxState& boxState, const BoxState& parentBoxState)
{
    auto blockStartMargin = boxState.geometry.marginBefore();
    auto& collapsedMargins = boxState.collapsedMargins;
    collapsedMargins.m_collapsedBlockStartMargins.add(blockStartMargin);
    collapsedMargins.m_blockStartMarginCollapsesWithParent = !parentBoxState.borderBoxBlockStart;
    if (m_quirkContainerMargins && m_quirkContainerMargins->addBlockStartMargin(boxState.box, collapsedMargins.m_quirks, parentBoxState.box, blockStartMargin))
        return;
    m_adjoiningMargins.add(blockStartMargin);
}

void BlockMarginCollapse::endBlockContainer(const BoxState& boxState, BoxState& parentBoxState)
{
    if (m_quirkContainerMargins)
        m_quirkContainerMargins->endBlockContainer(boxState.box, m_adjoiningMargins);
    if (!blockStartMarginsCollapseWithParent(boxState, parentBoxState))
        return;
    auto& collapsedMargins = boxState.collapsedMargins;
    parentBoxState.collapsedMargins.m_collapsedBlockStartMargins.add(collapsedMargins.m_collapsedBlockStartMargins);
    if (m_quirkContainerMargins)
        parentBoxState.collapsedMargins.m_quirks.addCollapsedBlockStartMargins(collapsedMargins.m_quirks);
}

void BlockMarginCollapse::addCollapsedThroughBlockEndMargin(const BoxState& boxState, BoxState& parentBoxState)
{
    auto blockEndMargin = boxState.geometry.marginAfter();
    auto& collapsedMargins = boxState.collapsedMargins;
    if (blockStartMarginsCollapseWithParent(boxState, parentBoxState)) {
        parentBoxState.collapsedMargins.m_collapsedBlockStartMargins.add(blockEndMargin);
        if (m_quirkContainerMargins)
            parentBoxState.collapsedMargins.m_quirks.addCollapsedBlockStartMargin(blockEndMargin, collapsedMargins.m_quirks.collapsedBlockStartMarginsAreQuirky());
    }
    if (m_quirkContainerMargins && m_quirkContainerMargins->addCollapsedThroughBlockEndMargin(collapsedMargins.m_quirks, blockEndMargin))
        return;
    m_adjoiningMargins.add(blockEndMargin);
}

bool BlockMarginCollapse::addBlockEndMargin(const BoxState& boxState, bool collapsesWithChildren)
{
    // "bottom margin of a last in-flow child and bottom margin of its parent if the parent has 'auto' computed height". Otherwise the box
    // separates the margins before it from the ones after it.
    if (!collapsesWithChildren)
        m_adjoiningMargins = { };
    auto& geometry = boxState.geometry;
    auto margin = geometry.marginAfter();
    m_adjoiningMargins.add(margin);
    m_adjoiningMarginsStart = *boxState.borderBoxBlockStart + geometry.borderBoxHeight();
    return m_quirkContainerMargins && m_quirkContainerMargins->addBlockEndMargin(boxState.collapsedMargins.m_quirks, margin, collapsesWithChildren, m_adjoiningMargins);
}

LayoutUnit BlockMarginCollapse::rootContentBoxBlockEnd(const RenderBox& root)
{
    if (!m_quirkContainerMargins)
        return collapsedMarginEnd();
    m_quirkContainerMargins->endBlockContainer(root, m_adjoiningMargins);
    return m_quirkContainerMargins->leavesOutLastChildBlockEndMargin(root) ? m_adjoiningMarginsStart : collapsedMarginEnd();
}

bool BlockMarginCollapse::blockStartMarginsCollapseWithParent(const BoxState& boxState, const BoxState& parentBoxState) const
{
    auto& collapsedMargins = boxState.collapsedMargins;
    if (!collapsedMargins.m_blockStartMarginCollapsesWithParent)
        return false;
    return !m_quirkContainerMargins || !QuirkContainerMargins::dropsCollapsedBlockStartMargins(collapsedMargins.m_quirks, parentBoxState.box);
}

}
}
