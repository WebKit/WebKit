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
#include "BlockQuirks.h"

#include "BlockFormattingConstraints.h"
#include "BlockFormattingUtils.h"
#include "LayoutBoxGeometry.h"
#include "RenderBox.h"
#include "RenderElementStyleInlines.h"
#include "RenderObjectDocument.h"
#include "StyleComputedStyle+GettersInlines.h"
#include <wtf/Borrow.h>

namespace WebCore {
namespace Layout {

bool BlockQuirks::isQuirkContainer(const RenderBox& box)
{
    return box.documentState().inQuirksMode() && box.isBody();
}

LayoutUnit BlockQuirks::bodyFillingBorderBoxBlockSize(LayoutUnit collapsedBlockStartMargin, LayoutUnit collapsedBlockEndMargin, const ConstraintsForBlockContent& constraints)
{
    if (!constraints.contentBoxBlockSize())
        return { };
    return std::max(0_lu, *constraints.contentBoxBlockSize() - collapsedBlockStartMargin - collapsedBlockEndMargin);
}

LayoutUnit BlockQuirks::bodyFillingContentBoxBlockSize(const BoxGeometry& geometry, const AdjoiningMargins& collapsedBlockStartMargins, AdjoiningMargins childrenBlockEndMargins, const ConstraintsForBlockContent& constraints)
{
    childrenBlockEndMargins.add(geometry.marginAfter());
    auto borderBoxBlockSize = bodyFillingBorderBoxBlockSize(collapsedBlockStartMargins.collapsedValue(), childrenBlockEndMargins.collapsedValue(), constraints);
    return std::max(geometry.contentBoxHeight(), borderBoxBlockSize - geometry.verticalBorderAndPadding());
}

std::optional<LayoutUnit> BlockQuirks::contentBoxBlockSizeForPercentages(const RenderBox& box, const BoxGeometry& geometry, const ConstraintsForBlockContent& constraints, WritingMode writingMode)
{
    auto blockSize = constraints.contentBoxBlockSizeForPercentages();
    if (!blockSize || (!box.isBody() && !box.isDocumentElementRenderer()))
        return blockSize;
    auto borderAndPaddingBlockSize = geometry.verticalBorderAndPadding();
    auto contentBoxBlockSize = std::max(0_lu, *blockSize - geometry.marginBefore() - geometry.marginAfter() - borderAndPaddingBlockSize);
    if (!box.stretchesToViewport())
        return contentBoxBlockSize;
    return BlockFormattingUtils::borderBoxBlockSize(box, geometry, contentBoxBlockSize, constraints, writingMode) - borderAndPaddingBlockSize;
}

void QuirkContainerMargins::addNonZeroMargins(NonZeroMargins& nonZeroMargins, NonZeroMargins otherNonZeroMargins)
{
    if (otherNonZeroMargins == NonZeroMargins::None)
        return;
    nonZeroMargins = nonZeroMargins != NonZeroMargins::NotAllQuirky && otherNonZeroMargins == NonZeroMargins::AllQuirky ? NonZeroMargins::AllQuirky : NonZeroMargins::NotAllQuirky;
}

void QuirkContainerMargins::addQuirk(NonZeroMargins& nonZeroMargins, LayoutUnit margin, bool isQuirky)
{
    if (margin)
        addNonZeroMargins(nonZeroMargins, isQuirky ? NonZeroMargins::AllQuirky : NonZeroMargins::NotAllQuirky);
}

void QuirkContainerMargins::MarginsWithQuirk::add(LayoutUnit margin, bool isQuirky)
{
    margins.add(margin);
    addQuirk(nonZeroMargins, margin, isQuirky);
}

void QuirkContainerMargins::BoxQuirks::addCollapsedBlockStartMargin(LayoutUnit margin, bool isQuirky)
{
    addQuirk(m_collapsedBlockStartNonZeroMargins, margin, isQuirky);
}

void QuirkContainerMargins::BoxQuirks::addCollapsedBlockStartMargins(const BoxQuirks& other)
{
    addNonZeroMargins(m_collapsedBlockStartNonZeroMargins, other.m_collapsedBlockStartNonZeroMargins);
}

QuirkContainerMargins::QuirkContainerMargins(const RenderBox& root)
{
    // The root's margins do not collapse with its children's, but the root can be a quirk container.
    if (BlockQuirks::isQuirkContainer(root)) {
        m_blockStartSides.append({
            .quirkContainer = root,
            .childrenMargins = { },
            .childMargins = { },
            .lastMarginsAreQuirky = false,
            .marginsCollapseWithQuirkContainer = false
        });
    }
}

// The margins an inner quirk container keeps at its block-start side collapse with the margins of the outer quirk container's current child, and are not quirky.
void QuirkContainerMargins::addInnerQuirkContainerMargins(MarginsWithQuirk& childMargins, const AdjoiningMargins& margins)
{
    childMargins.margins.add(margins);
    if (margins.collapsedValue())
        childMargins.nonZeroMargins = NonZeroMargins::NotAllQuirky;
}

bool QuirkContainerMargins::addBlockStartMargin(const RenderBox& box, BoxQuirks& boxQuirks, const RenderBox& parent, LayoutUnit margin)
{
    boxQuirks.m_endsWithQuirkBefore = std::exchange(m_endsWithQuirk, false);
    CheckedRef style = box.style();
    auto isQuirky = style->marginBefore().hasQuirk();
    boxQuirks.m_blockStartMarginIsQuirky = isQuirky;
    boxQuirks.m_blockEndMarginIsQuirky = style->marginAfter().hasQuirk();
    boxQuirks.addCollapsedBlockStartMargin(margin, isQuirky);
    // A new child of the quirk container ends the previous child's margins.
    if (isInnermostQuirkContainerAtBlockStartSide(parent))
        borrow(m_blockStartSides)->last().endChild();
    auto keepsMargin = !m_blockStartSides.isEmpty();
    if (keepsMargin)
        borrow(m_blockStartSides)->last().childMargins.add(margin, isQuirky);
    if (BlockQuirks::isQuirkContainer(box)) {
        m_blockStartSides.append({
            .quirkContainer = box,
            .childrenMargins = { },
            .childMargins = { },
            .lastMarginsAreQuirky = false,
            .marginsCollapseWithQuirkContainer = true
        });
    }
    return keepsMargin;
}

bool QuirkContainerMargins::addCollapsedThroughBlockEndMargin(const BoxQuirks& boxQuirks, LayoutUnit margin)
{
    m_endsWithQuirk = boxQuirks.m_endsWithQuirkBefore;
    if (m_blockStartSides.isEmpty())
        return false;
    borrow(m_blockStartSides)->last().childMargins.add(margin, boxQuirks.collapsedBlockStartMarginsAreQuirky());
    return true;
}

bool QuirkContainerMargins::addBlockEndMargin(const BoxQuirks& boxQuirks, LayoutUnit margin, bool collapsesWithChildren, const AdjoiningMargins& adjoiningMargins)
{
    auto isQuirky = boxQuirks.m_blockEndMarginIsQuirky;
    if (collapsesWithChildren)
        isQuirky = m_endsWithQuirk && (!margin || isQuirky);
    m_endsWithQuirk = adjoiningMargins.collapsedValue() ? isQuirky : boxQuirks.m_endsWithQuirkBefore;
    return isQuirky;
}

bool QuirkContainerMargins::dropsCollapsedBlockStartMargins(const BoxQuirks& boxQuirks, const RenderBox& parent)
{
    return BlockQuirks::isQuirkContainer(parent) && boxQuirks.collapsedBlockStartMarginsAreQuirky();
}

void QuirkContainerMargins::endBlockContainer(const RenderBox& box, AdjoiningMargins& adjoiningMargins)
{
    if (isInnermostQuirkContainerAtBlockStartSide(box))
        endInnermostBlockStartSide(BlockStartSideEnd::AtBlockEnd, adjoiningMargins);
}

void QuirkContainerMargins::separateMargins(const RenderBox& box, AdjoiningMargins& adjoiningMargins)
{
    if (!isInnermostQuirkContainerAtBlockStartSide(box)) {
        endBlockStartSides(adjoiningMargins);
        return;
    }
    // Its own block-start border or padding separates its block-start margin from its children's, and ends the block-start sides of the quirk containers around it.
    auto blockStartSide = m_blockStartSides.takeLast();
    endBlockStartSides(adjoiningMargins);
    blockStartSide.marginsCollapseWithQuirkContainer = false;
    m_blockStartSides.append(WTF::move(blockStartSide));
}

AdjoiningMargins QuirkContainerMargins::blockStartSidesMargins() const
{
    auto blockStartSidesMargins = AdjoiningMargins { };
    Borrow blockStartSides = m_blockStartSides;
    for (auto index = blockStartSides->size(); index--;) {
        auto& blockStartSide = blockStartSides[index];
        auto childMargins = blockStartSide.childMargins;
        addInnerQuirkContainerMargins(childMargins, blockStartSidesMargins);
        blockStartSidesMargins = blockStartSide.childrenMargins;
        if (!blockStartSide.marginsCollapseWithQuirkContainer || !childMargins.areQuirky())
            blockStartSidesMargins.add(childMargins.margins);
    }
    return blockStartSidesMargins;
}

bool QuirkContainerMargins::leavesOutLastChildBlockEndMargin(const RenderBox& box) const
{
    return BlockQuirks::isQuirkContainer(box) && m_endsWithQuirk;
}

void QuirkContainerMargins::BlockStartSide::endChild()
{
    auto margins = std::exchange(childMargins, { });
    if (marginsCollapseWithQuirkContainer) {
        if (!margins.areQuirky())
            childrenMargins.add(margins.margins);
        return;
    }
    // The last child with margins decides whether content ending the block-start side drops them.
    if (margins.margins.collapsedValue())
        lastMarginsAreQuirky = margins.areQuirky();
    childrenMargins.add(margins.margins);
}

AdjoiningMargins QuirkContainerMargins::BlockStartSide::end(BlockStartSideEnd end)
{
    endChild();
    if (end == BlockStartSideEnd::AtBlockEnd || !lastMarginsAreQuirky)
        return childrenMargins;
    return { };
}

bool QuirkContainerMargins::isInnermostQuirkContainerAtBlockStartSide(const RenderBox& box) const
{
    return !m_blockStartSides.isEmpty() && m_blockStartSides.last().quirkContainer.ptr() == &box;
}

void QuirkContainerMargins::endInnermostBlockStartSide(BlockStartSideEnd end, AdjoiningMargins& adjoiningMargins)
{
    auto margins = m_blockStartSides.takeLast().end(end);
    if (m_blockStartSides.isEmpty())
        adjoiningMargins.add(margins);
    else
        addInnerQuirkContainerMargins(borrow(m_blockStartSides)->last().childMargins, margins);
}

void QuirkContainerMargins::endBlockStartSides(AdjoiningMargins& adjoiningMargins)
{
    while (!m_blockStartSides.isEmpty())
        endInnermostBlockStartSide(BlockStartSideEnd::AtContent, adjoiningMargins);
}

}
}
