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

#include "BlockFormattingConstraints.h"
#include "LayoutBoxGeometry.h"
#include "RenderBox.h"
#include "RenderElementStyleInlines.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "UsedStyle.h"

namespace WebCore {
namespace Layout {

static LayoutUnit borderBoxSizeFor(const Style::PreferredSize::Numeric& size, const Style::ComputedStyle& style, LayoutUnit borderAndPadding, LayoutUnit percentageBasis)
{
    auto value = Style::evaluate<LayoutUnit>(size, percentageBasis, style.usedZoomForLength());
    if (style.boxSizing() == BoxSizing::BorderBox)
        return std::max(value, borderAndPadding);
    return value + borderAndPadding;
}

// None for auto and none.
template<typename SizeType>
static std::optional<LayoutUnit> borderBoxInlineSizeFor(const SizeType& size, const Style::ComputedStyle& style, LayoutUnit borderAndPaddingInlineSize, LayoutUnit containingBlockInlineSize)
{
    return size.switchOnUsingNumeric(
        [&](const typename SizeType::Numeric& numeric) -> std::optional<LayoutUnit> {
            return borderBoxSizeFor(numeric, style, borderAndPaddingInlineSize, containingBlockInlineSize);
        },
        [](const CSS::Keyword::Auto&) -> std::optional<LayoutUnit> {
            return { };
        },
        [](const CSS::Keyword::None&) -> std::optional<LayoutUnit> {
            return { };
        },
        [](const auto&) -> std::optional<LayoutUnit> {
            // The coverage check leaves the sizing keywords, calc-size(), stretch() and fit-content() to render tree layout.
            ASSERT_NOT_REACHED();
            return { };
        });
}

// None for auto and none, and for a percentage when the containing block's block size is not definite: "If the height of the containing block is not specified explicitly (i.e., it depends on content height), and this element is not absolutely positioned, the value computes to 'auto'." (CSS 2.2 §10.5)
template<typename SizeType>
static std::optional<LayoutUnit> borderBoxBlockSizeFor(const SizeType& size, const Style::ComputedStyle& style, LayoutUnit borderAndPaddingBlockSize, std::optional<LayoutUnit> containingBlockContentBoxBlockSize)
{
    return size.switchOnUsingNumeric(
        [&](const typename SizeType::Numeric& numeric) -> std::optional<LayoutUnit> {
            if (numeric.isPercentOrCalculated() && !containingBlockContentBoxBlockSize)
                return { };
            return borderBoxSizeFor(numeric, style, borderAndPaddingBlockSize, containingBlockContentBoxBlockSize.value_or(0_lu));
        },
        [](const CSS::Keyword::Auto&) -> std::optional<LayoutUnit> {
            return { };
        },
        [](const CSS::Keyword::None&) -> std::optional<LayoutUnit> {
            return { };
        },
        [](const auto&) -> std::optional<LayoutUnit> {
            // The coverage check leaves the sizing keywords the callers do not resolve, calc-size(), stretch() and fit-content() to render tree layout.
            ASSERT_NOT_REACHED();
            return { };
        });
}

// The inline-end margin of an over-constrained box keeps its value in a scroll container, where it adds to the scrollable overflow.
static bool ignoresInlineEndMarginWhenOverConstrained(const Style::ComputedStyle& containingBlockStyle)
{
    auto isScrollContainer = [](Overflow overflow) {
        return overflow != Overflow::Visible && overflow != Overflow::Clip;
    };
    return !isScrollContainer(containingBlockStyle.overflowX()) && !isScrollContainer(containingBlockStyle.overflowY());
}

static LayoutUnit blockSizeFromAspectRatio(const Style::ComputedStyle& style, LayoutUnit borderBoxInlineSize, LayoutUnit borderAndPaddingInlineSize, LayoutUnit borderAndPaddingBlockSize)
{
    auto ratio = style.logicalAspectRatio();
    if (style.boxSizingForAspectRatio() == BoxSizing::BorderBox)
        return std::max(borderAndPaddingBlockSize, LayoutUnit(borderBoxInlineSize / ratio));
    return LayoutUnit((borderBoxInlineSize - borderAndPaddingInlineSize) / ratio) + borderAndPaddingBlockSize;
}

static LayoutUnit inlineSizeFromAspectRatio(const Style::ComputedStyle& style, LayoutUnit borderBoxBlockSize, LayoutUnit borderAndPaddingInlineSize, LayoutUnit borderAndPaddingBlockSize)
{
    auto ratio = style.logicalAspectRatio();
    if (style.boxSizingForAspectRatio() == BoxSizing::BorderBox)
        return std::max(borderAndPaddingInlineSize, LayoutUnit(borderBoxBlockSize * ratio));
    return LayoutUnit((borderBoxBlockSize - borderAndPaddingBlockSize) * ratio) + borderAndPaddingInlineSize;
}

auto BlockFormattingUtils::inlineSizeAndMargins(const RenderBox& box, const BoxGeometry& geometry, const ConstraintsForBlockContent& constraints, const Style::ComputedStyle& containingBlockStyle) -> InlineSizeAndMargins
{
    auto writingMode = containingBlockStyle.writingMode();
    auto containingBlockInlineSize = constraints.horizontal().logicalWidth;
    CheckedRef style = box.style();
    auto usedStyle = UsedStyle { box };
    auto usedMarginStart = usedStyle.marginStart(writingMode, containingBlockInlineSize);
    auto usedMarginEnd = usedStyle.marginEnd(writingMode, containingBlockInlineSize);
    auto marginStart = usedMarginStart.valueOrZero();
    auto marginEnd = usedMarginEnd.valueOrZero();
    auto borderAndPaddingInlineSize = geometry.horizontalBorderAndPadding();

    // An auto inline size is the stretch-fit inline size, auto margins as zero (css-sizing-3 §4.2).
    auto& inlineSize = style->logicalWidth(writingMode);
    auto borderBoxInlineSize = borderBoxInlineSizeFor(inlineSize, style.get(), borderAndPaddingInlineSize, containingBlockInlineSize).value_or(std::max(borderAndPaddingInlineSize, containingBlockInlineSize - marginStart - marginEnd));
    auto maximumInlineSize = borderBoxInlineSizeFor(style->logicalMaxWidth(writingMode), style.get(), borderAndPaddingInlineSize, containingBlockInlineSize);
    auto minimumInlineSize = borderBoxInlineSizeFor(style->logicalMinWidth(writingMode), style.get(), borderAndPaddingInlineSize, containingBlockInlineSize);
    // "Sizing constraints in either axis (the origin axis) are transferred through the preferred aspect ratio and applied to any indefinite minimum, maximum, or preferred size in the other axis" (css-sizing-4 §4.4), which an auto inline size and its auto min and max inline sizes are.
    if (style->aspectRatio().hasRatio() && inlineSize.isAuto()) {
        auto borderAndPaddingBlockSize = geometry.verticalBorderAndPadding();
        auto transferredMinimumInlineSize = std::optional<LayoutUnit> { };
        // "First, any definite minimum size is converted and transferred from the origin to destination axis. This transferred minimum is capped by any definite preferred or maximum size in the destination axis."
        if (auto minimumBlockSize = borderBoxBlockSizeFor(style->logicalMinHeight(writingMode), style.get(), borderAndPaddingBlockSize, constraints.contentBoxBlockSizeForPercentages()))
            transferredMinimumInlineSize = std::min(inlineSizeFromAspectRatio(style.get(), *minimumBlockSize, borderAndPaddingInlineSize, borderAndPaddingBlockSize), maximumInlineSize.value_or(LayoutUnit::max()));
        auto transferredMaximumInlineSize = std::optional<LayoutUnit> { };
        // "Then, any definite maximum size is converted and transferred from the origin to destination. This transferred maximum is floored by any definite preferred or minimum size in the destination axis as well as by the transferred minimum, if any."
        if (auto maximumBlockSize = borderBoxBlockSizeFor(style->logicalMaxHeight(writingMode), style.get(), borderAndPaddingBlockSize, constraints.contentBoxBlockSizeForPercentages()))
            transferredMaximumInlineSize = std::max({ inlineSizeFromAspectRatio(style.get(), *maximumBlockSize, borderAndPaddingInlineSize, borderAndPaddingBlockSize), minimumInlineSize.value_or(0_lu), transferredMinimumInlineSize.value_or(0_lu) });
        if (!minimumInlineSize)
            minimumInlineSize = transferredMinimumInlineSize;
        if (!maximumInlineSize)
            maximumInlineSize = transferredMaximumInlineSize;
    }
    if (maximumInlineSize)
        borderBoxInlineSize = std::min(borderBoxInlineSize, *maximumInlineSize);
    if (minimumInlineSize)
        borderBoxInlineSize = std::max(borderBoxInlineSize, *minimumInlineSize);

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

LayoutUnit BlockFormattingUtils::borderBoxBlockSize(const RenderBox& box, const BoxGeometry& geometry, std::optional<LayoutUnit> maxContentBlockSize, const ConstraintsForBlockContent& constraints, WritingMode writingMode)
{
    CheckedRef style = box.style();
    auto borderAndPaddingBlockSize = geometry.verticalBorderAndPadding();
    auto maxContentBorderBoxBlockSize = maxContentBlockSize.transform([&](auto blockSize) {
        return blockSize + borderAndPaddingBlockSize;
    });
    // For a block container, the min-content block size "is equivalent to the max-content block size", and the fit-content block size is clamped between the two (css-sizing-3 §2.1), so all three keywords resolve to the block size of the content.
    auto resolve = [&](const auto& size) {
        return size.isIntrinsic() ? maxContentBorderBoxBlockSize : borderBoxBlockSizeFor(size, style.get(), borderAndPaddingBlockSize, constraints.contentBoxBlockSizeForPercentages());
    };
    auto maximumBlockSize = resolve(style->logicalMaxHeight(writingMode));
    auto minimumBlockSize = resolve(style->logicalMinHeight(writingMode));
    auto blockSize = resolve(style->logicalHeight(writingMode)).value_or(maxContentBorderBoxBlockSize.value_or(borderAndPaddingBlockSize));
    if (isBlockAxisRatioDependent(box, constraints, writingMode)) {
        blockSize = blockSizeFromAspectRatio(style.get(), geometry.borderBoxWidth(), geometry.horizontalBorderAndPadding(), borderAndPaddingBlockSize);
        // "the automatic minimum size in the ratio-dependent axis of a box with a preferred aspect ratio that is neither a replaced element, nor a scroll container in that axis, is its min-content size capped by its maximum size" (css-sizing-4 §4.3)
        if (style->logicalMinHeight(writingMode).isAuto() && maxContentBorderBoxBlockSize)
            minimumBlockSize = std::min(*maxContentBorderBoxBlockSize, maximumBlockSize.value_or(LayoutUnit::max()));
    }
    if (maximumBlockSize)
        blockSize = std::min(blockSize, *maximumBlockSize);
    if (minimumBlockSize)
        blockSize = std::max(blockSize, *minimumBlockSize);
    return blockSize;
}

bool BlockFormattingUtils::blockSizeBehavesAsAuto(const Style::PreferredSize& blockSize, const ConstraintsForBlockContent& constraints)
{
    // min-content and max-content: "for a box's block size, unless otherwise specified, this is equivalent to its automatic size" (css-sizing-3 §3.2), and so is fit-content for a block container.
    return blockSize.isAuto() || blockSize.isIntrinsic() || (blockSize.isPercentOrCalculated() && !constraints.contentBoxBlockSizeForPercentages());
}

// "The axis in which the preferred size calculation depends on this aspect ratio is called the ratio-dependent axis" (https://www.w3.org/TR/css-sizing-4/#ratio-dependent-axis): the block axis, with a block size that behaves as auto.
bool BlockFormattingUtils::isBlockAxisRatioDependent(const RenderBox& box, const ConstraintsForBlockContent& constraints, WritingMode writingMode)
{
    CheckedRef style = box.style();
    return style->aspectRatio().hasRatio() && blockSizeBehavesAsAuto(style->logicalHeight(writingMode), constraints);
}

std::optional<LayoutUnit> BlockFormattingUtils::definiteContentBoxBlockSize(const RenderBox& box, const BoxGeometry& geometry, const ConstraintsForBlockContent& constraints, WritingMode writingMode)
{
    // "Anonymous block boxes are ignored when resolving percentage values that would refer to it: the closest non-anonymous ancestor box is
    // used instead." (CSS 2.2 §9.2.1.1)
    if (box.isAnonymousBlock())
        return constraints.contentBoxBlockSize();
    // A block size that behaves as auto is indefinite, unless the block axis is the ratio-dependent axis, whose size "is definite if its input sizes are also definite" (css-sizing-4 §4.2), as the inline size is.
    if (blockSizeBehavesAsAuto(box.style().logicalHeight(writingMode), constraints) && !isBlockAxisRatioDependent(box, constraints, writingMode))
        return { };
    return std::max(0_lu, borderBoxBlockSize(box, geometry, { }, constraints, writingMode) - geometry.verticalBorderAndPadding());
}

}
}
