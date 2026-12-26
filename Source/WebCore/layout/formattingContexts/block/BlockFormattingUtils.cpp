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
#include "BlockFormattingUtils.h"

#include "RenderBox.h"
#include "RenderElementStyleInlines.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "UsedStyle.h"

namespace WebCore {
namespace Layout {

static LayoutUnit borderBoxSizeFor(const auto& size, const Style::ComputedStyle& style, LayoutUnit borderAndPadding)
{
    auto value = Style::evaluate<LayoutUnit>(size, 0_lu, style.usedZoomForLength());
    if (style.boxSizing() == BoxSizing::BorderBox)
        return std::max(value, borderAndPadding);
    return value + borderAndPadding;
}

// Like RenderBox::computeLogicalWidth, the inline-end margin of an over-constrained box keeps its value in a scroll container, where it adds
// to the scrollable overflow.
static bool ignoresInlineEndMarginWhenOverConstrained(const Style::ComputedStyle& containingBlockStyle)
{
    auto isScrollContainer = [](Overflow overflow) {
        return overflow != Overflow::Visible && overflow != Overflow::Clip;
    };
    return !isScrollContainer(containingBlockStyle.overflowX()) && !isScrollContainer(containingBlockStyle.overflowY());
}

auto BlockFormattingUtils::inlineSizeAndMargins(const RenderBox& box, LayoutUnit borderAndPaddingInlineSize, LayoutUnit containingBlockInlineSize, const Style::ComputedStyle& containingBlockStyle) -> InlineSizeAndMargins
{
    auto writingMode = containingBlockStyle.writingMode();
    CheckedRef style = box.style();
    auto usedStyle = UsedStyle { box };
    auto usedMarginStart = usedStyle.marginStart(writingMode, containingBlockInlineSize);
    auto usedMarginEnd = usedStyle.marginEnd(writingMode, containingBlockInlineSize);
    auto marginStart = usedMarginStart.valueOrZero();
    auto marginEnd = usedMarginEnd.valueOrZero();

    // An auto inline size is the stretch-fit inline size, auto margins as zero (css-sizing-3 §4.2).
    auto& inlineSize = style->logicalWidth(writingMode);
    auto borderBoxInlineSize = inlineSize.isAuto() ? std::max(borderAndPaddingInlineSize, containingBlockInlineSize - marginStart - marginEnd) : borderBoxSizeFor(inlineSize, style.get(), borderAndPaddingInlineSize);

    if (borderBoxInlineSize < containingBlockInlineSize) {
        if (usedMarginStart.isAuto() && usedMarginEnd.isAuto()) {
            marginStart = std::max(0_lu, (containingBlockInlineSize - borderBoxInlineSize) / 2);
            marginEnd = containingBlockInlineSize - borderBoxInlineSize - marginStart;
        } else if (usedMarginEnd.isAuto())
            marginEnd = containingBlockInlineSize - borderBoxInlineSize - marginStart;
        else if (usedMarginStart.isAuto())
            marginStart = containingBlockInlineSize - borderBoxInlineSize - marginEnd;
    }
    if (containingBlockInlineSize && ignoresInlineEndMarginWhenOverConstrained(containingBlockStyle))
        marginEnd = containingBlockInlineSize - borderBoxInlineSize - marginStart;
    return { borderBoxInlineSize, marginStart, marginEnd };
}

LayoutUnit BlockFormattingUtils::borderBoxBlockSize(const RenderBox& box, LayoutUnit borderAndPaddingBlockSize, LayoutUnit maxContentBlockSize, WritingMode writingMode)
{
    CheckedRef style = box.style();
    auto& blockSize = style->logicalHeight(writingMode);
    if (blockSize.isAuto())
        return maxContentBlockSize + borderAndPaddingBlockSize;
    return borderBoxSizeFor(blockSize, style.get(), borderAndPaddingBlockSize);
}

}
}
