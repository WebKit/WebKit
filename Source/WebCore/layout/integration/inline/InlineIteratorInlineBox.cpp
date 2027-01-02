/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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
#include "InlineIteratorInlineBox.h"

#include "LayoutIntegrationLineLayout.h"
#include "RenderBlockFlowInlines.h"
#include "StyleComputedStyle+GettersInlines.h"

namespace WebCore::InlineIterator {

static_assert(std::ranges::bidirectional_range<InlineBoxRange> && std::ranges::common_range<InlineBoxRange> && std::ranges::view<InlineBoxRange> && std::ranges::borrowed_range<InlineBoxRange>);

InlineBox::InlineBox(const LayoutIntegration::InlineContent& inlineContent, size_t boxIndex)
    : Box(inlineContent, boxIndex)
{
}

RectEdges<bool> InlineBox::closedEdges() const
{
    RectEdges<bool> closedEdges { true };
    if (style()->boxDecorationBreak() == BoxDecorationBreak::Clone)
        return closedEdges;
    auto writingMode = style()->writingMode();
    // Layout knows whether a fragment of an inline box has its start/end (the root inline box is not fragmented this way).
    if (displayBox().isNonRootInlineBox()) {
        closedEdges.setStart(displayBox().isFirstFragment(), writingMode);
        closedEdges.setEnd(displayBox().isLastFragment(), writingMode);
        return closedEdges;
    }
    bool isFirst = !nextInlineBoxLineLeftward();
    bool isLast = !nextInlineBoxLineRightward();
    closedEdges.setStart(isFirst, writingMode);
    closedEdges.setEnd(isLast, writingMode);
    return closedEdges;
};

InlineBoxIterator InlineBox::nextInlineBoxLineRightward() const
{
    return std::ranges::next(InlineBoxIterator { *this });
}

InlineBoxIterator InlineBox::nextInlineBoxLineLeftward() const
{
    return std::ranges::prev(InlineBoxIterator { *this });
}

InlineBoxIterator InlineBox::iterator() const
{
    return { *this };
}

LeafBoxIterator InlineBox::firstLeafBox() const
{
    auto first = std::ranges::next(LeafBoxIterator { *this });
    if (!first || first->boxIndex() >= endOfDescendantsIndex())
        return { };
    return first;
}

LeafBoxIterator InlineBox::lastLeafBox() const
{
    // FIXME: Get the last box index directly from the display box.
    LeafBoxIterator last;
    for (auto& box : leafDescendants())
        last = box;
    return last;
}

size_t InlineBox::endOfDescendantsIndex() const
{
    auto end = *this;
    end.traverseNextBoxOnLineSkippingChildren();
    if (end.atEnd())
        return line().firstBoxIndex() + line().boxCount();
    return end.boxIndex();
}

BoxRange<BoxIterator> InlineBox::descendants() const
{
    auto end = endOfDescendantsIndex();
    if (boxIndex() + 1 == end)
        return { };
    return { BoxIterator { Box { inlineContent(), boxIndex() + 1 } }, end };
}

LeafBoxRange InlineBox::leafDescendants() const
{
    auto end = endOfDescendantsIndex();
    auto first = std::ranges::next(LeafBoxIterator { *this });
    if (!first || first->boxIndex() >= end)
        return { };
    return { first, end };
}

InlineBoxIterator lineLeftmostInlineBoxFor(const RenderBoxModelObject& inlineBox)
{
    if (CheckedPtr lineLayout = LayoutIntegration::LineLayout::containing(inlineBox))
        return lineLayout->firstInlineBoxFor(inlineBox);
    return { };
}

InlineBoxRange inlineBoxesFor(const RenderBoxModelObject& inlineBox)
{
    return { lineLeftmostInlineBoxFor(inlineBox) };
}

InlineBoxIterator firstRootInlineBoxFor(const RenderBlockFlow& block)
{
    if (CheckedPtr lineLayout = block.inlineLayout())
        return lineLayout->firstRootInlineBox();
    return { };
}

InlineBoxRange rootInlineBoxesFor(const RenderBlockFlow& block)
{
    return { firstRootInlineBoxFor(block) };
}

InlineBox inlineBoxFor(const LayoutIntegration::InlineContent& content, const InlineDisplay::Box& box)
{
    return inlineBoxFor(content, content.indexForBox(box));
}

InlineBox inlineBoxFor(const LayoutIntegration::InlineContent& content, size_t boxIndex)
{
    ASSERT(content.displayContent().boxes[boxIndex].isInlineBox());
    return { content, boxIndex };
}

}
