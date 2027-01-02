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
#include "StyleUnevaluatedCalcSize.h"
#include "UsedStyle.h"

namespace WebCore {
namespace Layout {

static LayoutUnit borderBoxSizeForLength(LayoutUnit value, const Style::ComputedStyle& style, LayoutUnit borderAndPadding)
{
    if (style.boxSizing() == BoxSizing::BorderBox)
        return std::max(value, borderAndPadding);
    return value + borderAndPadding;
}

static LayoutUnit borderBoxSizeFor(const Style::PreferredSize::Numeric& size, const Style::ComputedStyle& style, LayoutUnit borderAndPadding, LayoutUnit percentageBasis)
{
    return borderBoxSizeForLength(Style::evaluate<LayoutUnit>(size, percentageBasis, style.usedZoomForLength()), style, borderAndPadding);
}

// A calc-size() resolves "by substituting in the used value of the calc-size basis for the size keyword in the calc-size calculation, and evaluating any percentages normally (if they are definite) or against 0px (if they are not)" (css-sizing-4 §7.1), here in the box box-sizing selects.
static LayoutUnit calcSizeBorderBoxSize(const Style::UnevaluatedCalcSize& calcSize, const Style::ComputedStyle& style, LayoutUnit basisBorderBoxSize, LayoutUnit borderAndPadding, LayoutUnit percentageBasis)
{
    auto zoom = style.usedZoomForLength();
    if (style.boxSizing() == BoxSizing::BorderBox)
        return std::max(borderAndPadding, LayoutUnit::fromFloatRound(calcSize.evaluate(percentageBasis, zoom, basisBorderBoxSize)));
    return LayoutUnit::fromFloatRound(calcSize.evaluate(percentageBasis, zoom, std::max(0_lu, basisBorderBoxSize - borderAndPadding))) + borderAndPadding;
}

// A percentage that behaves as auto when the containing block's block size is not definite (CSS 2.2 §10.5). Of a calc-size(), only one in the basis does, which the calc-size() "acts like" (css-sizing-4 §7); those in the calc-size calculation resolve against 0px then (§7.1).
static bool isPercentageOfContainingBlock(const auto& size)
{
    if (size.isCalcSize())
        return size.isSpecified() && size.calcSize().basisHasPercentage();
    return size.isPercentOrCalculated();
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
            // The callers resolve the sizing keywords, calc-size(), stretch() and fit-content(), or the coverage check leaves them to render tree layout.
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

auto BlockFormattingUtils::inlineSizeAndMargins(const RenderBox& box, const BoxGeometry& geometry, const ConstraintsForBlockContent& constraints, const Style::ComputedStyle& containingBlockStyle, std::optional<IntrinsicWidthConstraints> intrinsicInlineSizes) -> InlineSizeAndMargins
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

    // An auto or stretch inline size is the stretch-fit inline size, auto margins as zero (css-sizing-3 §4.2).
    auto stretchFitInlineSize = std::max(borderAndPaddingInlineSize, containingBlockInlineSize - marginStart - marginEnd);
    // "fit-content: Use the fit-content size" (css-sizing-3 §3.2), "max(min-content size, min(max-content size, stretch-fit size))" (§2.1), or for fit-content() "with the available space replaced by stretch() into the specified argument" (css-sizing-4 §3.2).
    auto fitContentBorderBoxInlineSize = [&](LayoutUnit availableBorderBoxInlineSize) {
        ASSERT(intrinsicInlineSizes);
        return std::max(intrinsicInlineSizes->minimum + borderAndPaddingInlineSize, std::min(intrinsicInlineSizes->maximum + borderAndPaddingInlineSize, availableBorderBoxInlineSize));
    };
    // The size of a sizing keyword, also as the basis of a calc-size(), none for auto and none. "min-content: Use the min-content size", "max-content: Use the max-content size" (css-sizing-3 §3.2).
    auto sizingKeywordBorderBoxInlineSize = [&](const auto& size) -> std::optional<LayoutUnit> {
        if (size.isStretch())
            return stretchFitInlineSize;
        if (!size.isIntrinsic())
            return { };
        ASSERT(intrinsicInlineSizes);
        if (size.isMinContent())
            return intrinsicInlineSizes->minimum + borderAndPaddingInlineSize;
        if (size.isMaxContent())
            return intrinsicInlineSizes->maximum + borderAndPaddingInlineSize;
        return fitContentBorderBoxInlineSize(stretchFitInlineSize);
    };
    // "stretch(<length-percentage>)" sizes the margin box to its argument, whatever the box-sizing, auto margins as zero (css-sizing-4 §3.2).
    auto stretchFunctionBorderBoxInlineSize = [&](const auto& argument) {
        return std::max(Style::evaluate<LayoutUnit>(argument, containingBlockInlineSize, style->usedZoomForLength()) - marginStart - marginEnd, borderAndPaddingInlineSize);
    };
    auto resolve = [&](const auto& size) -> std::optional<LayoutUnit> {
        using SizeType = std::remove_cvref_t<decltype(size)>;
        return size.switchOnUsingNumeric(
            [&](const typename SizeType::Numeric& numeric) -> std::optional<LayoutUnit> {
                return borderBoxSizeFor(numeric, style.get(), borderAndPaddingInlineSize, containingBlockInlineSize);
            },
            [&](const Style::UnevaluatedCalcSize& calcSize) -> std::optional<LayoutUnit> {
                if (!calcSize.behavesAsKeyword())
                    return borderBoxSizeForLength(LayoutUnit::fromFloatRound(calcSize.evaluate(containingBlockInlineSize, style->usedZoomForLength())), style.get(), borderAndPaddingInlineSize);
                auto basisBorderBoxInlineSize = [&] {
                    if constexpr (!std::same_as<SizeType, Style::MaximumSize>) {
                        // An auto basis is the auto inline size, zero for the min inline size.
                        if (size.isAuto())
                            return std::same_as<SizeType, Style::MinimumSize> ? borderAndPaddingInlineSize : stretchFitInlineSize;
                    }
                    return *sizingKeywordBorderBoxInlineSize(size);
                }();
                return calcSizeBorderBoxSize(calcSize, style.get(), basisBorderBoxInlineSize, borderAndPaddingInlineSize, containingBlockInlineSize);
            },
            [&](const typename SizeType::StretchFunction& stretch) -> std::optional<LayoutUnit> {
                return stretchFunctionBorderBoxInlineSize(stretch.parameters);
            },
            [&](const typename SizeType::FitContentFunction& fitContent) -> std::optional<LayoutUnit> {
                return fitContentBorderBoxInlineSize(stretchFunctionBorderBoxInlineSize(fitContent.parameters));
            },
            [&](const auto&) -> std::optional<LayoutUnit> {
                return sizingKeywordBorderBoxInlineSize(size);
            });
    };
    auto& inlineSize = style->logicalWidth(writingMode);
    auto borderBoxInlineSize = resolve(inlineSize).value_or(stretchFitInlineSize);
    auto maximumInlineSize = resolve(style->logicalMaxWidth(writingMode));
    auto minimumInlineSize = resolve(style->logicalMinWidth(writingMode));
    // "Sizing constraints in either axis (the origin axis) are transferred through the preferred aspect ratio and applied to any indefinite minimum, maximum, or preferred size in the other axis" (css-sizing-4 §4.4), which an auto inline size and its auto min and max inline sizes are.
    if (style->aspectRatio().hasRatio() && inlineSize.isAuto()) {
        auto borderAndPaddingBlockSize = geometry.verticalBorderAndPadding();
        auto inlineAxisIsRatioDependent = isInlineAxisRatioDependent(box, constraints, writingMode);
        // Its automatic sizes "are calculated the same as for a replaced element with a natural aspect ratio" (css-sizing-4 §4.2): "the used value of 'width' is: (used height) * (intrinsic ratio)" (CSS 2.2 §10.3.2).
        if (inlineAxisIsRatioDependent)
            borderBoxInlineSize = inlineSizeFromAspectRatio(style.get(), borderBoxBlockSize(box, geometry, { }, constraints, writingMode), borderAndPaddingInlineSize, borderAndPaddingBlockSize);
        auto transferredMinimumInlineSize = std::optional<LayoutUnit> { };
        // "First, any definite minimum size is converted and transferred from the origin to destination axis. This transferred minimum is capped by any definite preferred or maximum size in the destination axis."
        if (auto minimumBlockSize = borderBoxBlockSizeFor(style->logicalMinHeight(writingMode), style.get(), borderAndPaddingBlockSize, constraints.contentBoxBlockSizeForPercentages()))
            transferredMinimumInlineSize = std::min(inlineSizeFromAspectRatio(style.get(), *minimumBlockSize, borderAndPaddingInlineSize, borderAndPaddingBlockSize), maximumInlineSize.value_or(LayoutUnit::max()));
        auto automaticMinimumInlineSize = std::optional<LayoutUnit> { };
        // "the automatic minimum size in the ratio-dependent axis of a box with a preferred aspect ratio that is neither a replaced element, nor a scroll container in that axis, is its min-content size capped by its maximum size" (css-sizing-4 §4.3), which the transferred minimum raises, and which the transferred maximum does not go under: "nor will a transferred maximum cause an element to violate its preferred/minimum size" (§4.4).
        if (inlineAxisIsRatioDependent && style->logicalMinWidth(writingMode).isAuto()) {
            ASSERT(intrinsicInlineSizes);
            automaticMinimumInlineSize = std::min(intrinsicInlineSizes->minimum + borderAndPaddingInlineSize, maximumInlineSize.value_or(LayoutUnit::max()));
        }
        auto transferredMaximumInlineSize = std::optional<LayoutUnit> { };
        // "Then, any definite maximum size is converted and transferred from the origin to destination. This transferred maximum is floored by any definite preferred or minimum size in the destination axis as well as by the transferred minimum, if any."
        if (auto maximumBlockSize = borderBoxBlockSizeFor(style->logicalMaxHeight(writingMode), style.get(), borderAndPaddingBlockSize, constraints.contentBoxBlockSizeForPercentages()))
            transferredMaximumInlineSize = std::max({ inlineSizeFromAspectRatio(style.get(), *maximumBlockSize, borderAndPaddingInlineSize, borderAndPaddingBlockSize), minimumInlineSize.value_or(0_lu), transferredMinimumInlineSize.value_or(0_lu), automaticMinimumInlineSize.value_or(0_lu) });
        if (!minimumInlineSize && (transferredMinimumInlineSize || automaticMinimumInlineSize))
            minimumInlineSize = std::max(transferredMinimumInlineSize.value_or(0_lu), automaticMinimumInlineSize.value_or(0_lu));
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

bool BlockFormattingUtils::inlineSizeUsesIntrinsicSizing(const RenderBox& box, WritingMode writingMode)
{
    CheckedRef style = box.style();
    return style->logicalWidth(writingMode).isIntrinsic() || style->logicalMinWidth(writingMode).isIntrinsic() || style->logicalMaxWidth(writingMode).isIntrinsic();
}

IntrinsicWidthConstraints BlockFormattingUtils::intrinsicInlineSizeContributions(const RenderBox& box, IntrinsicWidthConstraints intrinsicInlineSizes, const BoxGeometry& geometry, WritingMode writingMode)
{
    CheckedRef style = box.style();
    auto zoom = style->usedZoomForLength();
    auto borderAndPaddingInlineSize = geometry.horizontalBorderAndPadding();
    // The content box sizes a size gives under a min-content and under a max-content constraint. The fit-content size is "When sizing under a min-content constraint, equal to the min-content size. Otherwise, equal to the max-content size" (css-sizing-3 §2.1).
    auto intrinsicKeywordContentBoxSizes = [&](const auto& size) -> std::optional<IntrinsicWidthConstraints> {
        if (size.isMinContent())
            return IntrinsicWidthConstraints { intrinsicInlineSizes.minimum, intrinsicInlineSizes.minimum };
        if (size.isMaxContent())
            return IntrinsicWidthConstraints { intrinsicInlineSizes.maximum, intrinsicInlineSizes.maximum };
        if (size.isFitContent())
            return intrinsicInlineSizes;
        return { };
    };
    auto lengthContentBoxSizes = [&](LayoutUnit value) {
        auto contentBoxSize = style->boxSizing() == BoxSizing::BorderBox ? std::max(0_lu, value - borderAndPaddingInlineSize) : value;
        return IntrinsicWidthConstraints { contentBoxSize, contentBoxSize };
    };
    auto usedStyle = UsedStyle { box };
    auto marginsInlineSize = usedStyle.marginStart(writingMode, 0_lu).valueOrZero() + usedStyle.marginEnd(writingMode, 0_lu).valueOrZero();
    // A stretch() sizes the margin box, whatever the box-sizing (css-sizing-4 §3.2).
    auto stretchFunctionContentBoxSize = [&](LayoutUnit marginBoxSize) {
        return std::max(0_lu, marginBoxSize - marginsInlineSize - borderAndPaddingInlineSize);
    };
    // "the entire value of any max size property or preferred size property [...] specified as an expression containing a percentage [...] that is cyclic is treated [...] as that property's initial value", and "For the min size properties, [...] a cyclic percentage is resolved against zero for determining intrinsic size contributions." (css-sizing-3 §5.2.1)
    auto contentBoxSizes = [&](const auto& size) -> std::optional<IntrinsicWidthConstraints> {
        using SizeType = std::remove_cvref_t<decltype(size)>;
        constexpr bool isMinimumSize = std::same_as<SizeType, Style::MinimumSize>;
        return size.switchOnUsingNumeric(
            [&](const typename SizeType::Numeric& numeric) -> std::optional<IntrinsicWidthConstraints> {
                if (!isMinimumSize && numeric.isPercentOrCalculated())
                    return { };
                return lengthContentBoxSizes(Style::evaluate<LayoutUnit>(numeric, 0_lu, zoom));
            },
            [&](const Style::UnevaluatedCalcSize& calcSize) -> std::optional<IntrinsicWidthConstraints> {
                if (!calcSize.behavesAsKeyword()) {
                    if (!isMinimumSize && calcSize.basisHasPercentage())
                        return { };
                    return lengthContentBoxSizes(LayoutUnit::fromFloatRound(calcSize.evaluate(0, zoom)));
                }
                // The calculation applies to the sizes of the basis, those of the content for an auto or stretch one, which stretch behaves as here, zero for the min inline size and none for the max inline size.
                if constexpr (std::same_as<SizeType, Style::MaximumSize>) {
                    if (size.isStretch())
                        return { };
                }
                auto basisSizes = intrinsicKeywordContentBoxSizes(size).value_or(isMinimumSize ? IntrinsicWidthConstraints { } : intrinsicInlineSizes);
                auto resolve = [&](LayoutUnit basisContentBoxSize) {
                    return calcSizeBorderBoxSize(calcSize, style.get(), basisContentBoxSize + borderAndPaddingInlineSize, borderAndPaddingInlineSize, 0_lu) - borderAndPaddingInlineSize;
                };
                // A calculation that shrinks as the basis grows does not make the min-content contribution the larger one.
                auto minimum = resolve(basisSizes.minimum);
                return IntrinsicWidthConstraints { minimum, std::max(minimum, resolve(basisSizes.maximum)) };
            },
            [&](const typename SizeType::StretchFunction& stretch) -> std::optional<IntrinsicWidthConstraints> {
                if (!isMinimumSize && stretch.parameters.isPercentOrCalculated())
                    return { };
                auto contentBoxSize = stretchFunctionContentBoxSize(Style::evaluate<LayoutUnit>(stretch.parameters, 0_lu, zoom));
                return IntrinsicWidthConstraints { contentBoxSize, contentBoxSize };
            },
            [&](const typename SizeType::FitContentFunction& fitContent) -> std::optional<IntrinsicWidthConstraints> {
                // The stretch() of the argument between the min-content and max-content sizes (css-sizing-4 §3.2). Where a cyclic percentage makes it the initial value, "For a maximum size property, treat it as max-content. For a minimum size property, treat it as min-content. For a preferred size property, treat it as fit-content." (css-sizing-4 §5.5.1)
                if (fitContent.parameters.isPercentOrCalculated()) {
                    if constexpr (std::same_as<SizeType, Style::MaximumSize>)
                        return IntrinsicWidthConstraints { intrinsicInlineSizes.maximum, intrinsicInlineSizes.maximum };
                    if constexpr (isMinimumSize)
                        return IntrinsicWidthConstraints { intrinsicInlineSizes.minimum, intrinsicInlineSizes.minimum };
                    return intrinsicInlineSizes;
                }
                auto contentBoxSize = std::max(intrinsicInlineSizes.minimum, std::min(intrinsicInlineSizes.maximum, stretchFunctionContentBoxSize(Style::evaluate<LayoutUnit>(fitContent.parameters, 0_lu, zoom))));
                return IntrinsicWidthConstraints { contentBoxSize, contentBoxSize };
            },
            [&](const auto&) -> std::optional<IntrinsicWidthConstraints> {
                return intrinsicKeywordContentBoxSizes(size);
            });
    };
    // A preferred aspect ratio gives an auto inline size from a fixed block size under either constraint (the coverage check leaves other block sizes that may be definite to render tree layout).
    auto& inlineSize = style->logicalWidth(writingMode);
    auto aspectRatioContentBoxInlineSize = [&] -> std::optional<LayoutUnit> {
        auto fixedBlockSize = style->logicalHeight(writingMode).tryFixed();
        if (!style->aspectRatio().hasRatio() || !inlineSize.isAuto() || !fixedBlockSize)
            return { };
        auto borderAndPaddingBlockSize = geometry.verticalBorderAndPadding();
        auto borderBoxBlockSize = borderBoxSizeForLength(LayoutUnit { fixedBlockSize->resolveZoom(zoom) }, style.get(), borderAndPaddingBlockSize);
        return std::max(0_lu, inlineSizeFromAspectRatio(style.get(), borderBoxBlockSize, borderAndPaddingInlineSize, borderAndPaddingBlockSize) - borderAndPaddingInlineSize);
    }();
    auto sizes = aspectRatioContentBoxInlineSize ? IntrinsicWidthConstraints { *aspectRatioContentBoxInlineSize, *aspectRatioContentBoxInlineSize } : contentBoxSizes(inlineSize).value_or(intrinsicInlineSizes);
    auto maximumSizes = contentBoxSizes(style->logicalMaxWidth(writingMode));
    if (maximumSizes)
        sizes = { std::min(sizes.minimum, maximumSizes->minimum), std::min(sizes.maximum, maximumSizes->maximum) };
    auto minimumSizes = contentBoxSizes(style->logicalMinWidth(writingMode));
    // The automatic minimum inline size, the min-content size capped by the maximum size (css-sizing-4 §4.3).
    if (aspectRatioContentBoxInlineSize && style->logicalMinWidth(writingMode).isAuto()) {
        auto automaticMinimum = maximumSizes ? std::min(intrinsicInlineSizes.minimum, maximumSizes->minimum) : intrinsicInlineSizes.minimum;
        minimumSizes = IntrinsicWidthConstraints { automaticMinimum, automaticMinimum };
    }
    if (minimumSizes)
        sizes = { std::max(sizes.minimum, minimumSizes->minimum), std::max(sizes.maximum, minimumSizes->maximum) };
    auto marginBorderAndPaddingInlineSize = borderAndPaddingInlineSize + marginsInlineSize;
    return { sizes.minimum + marginBorderAndPaddingInlineSize, sizes.maximum + marginBorderAndPaddingInlineSize };
}

LayoutUnit BlockFormattingUtils::borderBoxBlockSize(const RenderBox& box, const BoxGeometry& geometry, std::optional<LayoutUnit> maxContentBlockSize, const ConstraintsForBlockContent& constraints, WritingMode writingMode, ApplyMinimumAndMaximumBlockSizes applyMinimumAndMaximumBlockSizes)
{
    CheckedRef style = box.style();
    auto borderAndPaddingBlockSize = geometry.verticalBorderAndPadding();
    auto maxContentBorderBoxBlockSize = maxContentBlockSize.transform([&](auto blockSize) {
        return blockSize + borderAndPaddingBlockSize;
    });
    auto percentageBasis = constraints.contentBoxBlockSizeForPercentages();
    auto zoom = style->usedZoomForLength();
    // The size of a sizing keyword, also as the basis of a calc-size(), none for auto and none. For a block container, the min-content block size "is equivalent to the max-content block size", and the fit-content block size is clamped between the two (css-sizing-3 §2.1), so all three keywords resolve to the block size of the content.
    auto sizingKeywordBorderBoxBlockSize = [&](const auto& size) -> std::optional<LayoutUnit> {
        // Without a stretch-fit block size, stretch "In a preferred size property, behaves as auto. In a min size property, behaves as 0. In a max size property, behaves as none." (css-sizing-3 §4.2)
        if (size.isStretch()) {
            return stretchFitBorderBoxBlockSize(geometry, constraints).transform([&](auto stretchFitBlockSize) {
                return std::max(stretchFitBlockSize, borderAndPaddingBlockSize);
            });
        }
        if (size.isIntrinsic())
            return maxContentBorderBoxBlockSize;
        return { };
    };
    auto resolve = [&](const auto& size) -> std::optional<LayoutUnit> {
        using SizeType = std::remove_cvref_t<decltype(size)>;
        return size.switchOnUsingNumeric(
            [&](const typename SizeType::Numeric&) -> std::optional<LayoutUnit> {
                return borderBoxBlockSizeFor(size, style.get(), borderAndPaddingBlockSize, percentageBasis);
            },
            [&](const Style::UnevaluatedCalcSize& calcSize) -> std::optional<LayoutUnit> {
                if (!calcSize.behavesAsKeyword()) {
                    if (isPercentageOfContainingBlock(size) && !percentageBasis)
                        return { };
                    return borderBoxSizeForLength(LayoutUnit::fromFloatRound(calcSize.evaluate(percentageBasis.value_or(0_lu), zoom)), style.get(), borderAndPaddingBlockSize);
                }
                auto basisBorderBoxBlockSize = [&] -> std::optional<LayoutUnit> {
                    if constexpr (!std::same_as<SizeType, Style::MaximumSize>) {
                        // An auto basis is the block size of the content, zero for the min block size.
                        if (size.isAuto())
                            return std::same_as<SizeType, Style::MinimumSize> ? std::optional { borderAndPaddingBlockSize } : maxContentBorderBoxBlockSize;
                    }
                    return sizingKeywordBorderBoxBlockSize(size);
                }();
                return basisBorderBoxBlockSize.transform([&](auto basisBlockSize) {
                    return calcSizeBorderBoxSize(calcSize, style.get(), basisBlockSize, borderAndPaddingBlockSize, percentageBasis.value_or(0_lu));
                });
            },
            [&](const typename SizeType::StretchFunction& stretch) -> std::optional<LayoutUnit> {
                // "stretch(<length-percentage>)" sizes the margin box to its argument, whatever the box-sizing (css-sizing-4 §3.2).
                if (stretch.parameters.isPercentOrCalculated() && !percentageBasis)
                    return { };
                auto marginBoxBlockSize = Style::evaluate<LayoutUnit>(stretch.parameters, percentageBasis.value_or(0_lu), zoom);
                return std::max(marginBoxBlockSize - geometry.marginBefore() - geometry.marginAfter(), borderAndPaddingBlockSize);
            },
            [&](const typename SizeType::FitContentFunction&) -> std::optional<LayoutUnit> {
                // Clamped between the min-content and max-content block sizes, the block size of the content.
                return maxContentBorderBoxBlockSize;
            },
            [&](const auto&) -> std::optional<LayoutUnit> {
                return sizingKeywordBorderBoxBlockSize(size);
            });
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
    if (applyMinimumAndMaximumBlockSizes == ApplyMinimumAndMaximumBlockSizes::No)
        return blockSize;
    if (maximumBlockSize)
        blockSize = std::min(blockSize, *maximumBlockSize);
    if (minimumBlockSize)
        blockSize = std::max(blockSize, *minimumBlockSize);
    return blockSize;
}

bool BlockFormattingUtils::blockSizeBehavesAsAuto(const Style::PreferredSize& blockSize, const ConstraintsForBlockContent& constraints)
{
    // min-content and max-content: "for a box's block size, unless otherwise specified, this is equivalent to its automatic size" (css-sizing-3 §3.2), and so is fit-content for a block container, and stretch without a stretch-fit block size (§4.2).
    return blockSize.isAuto() || blockSize.isIntrinsic() || (isPercentageOfContainingBlock(blockSize) && !constraints.contentBoxBlockSizeForPercentages()) || (blockSize.isStretch() && !constraints.contentBoxBlockSize());
}

// "Sizes the margin box to fill the containing block exactly", in "an axis where percentage sizes can resolve to a definite value" (css-sizing-3 §4.2), which a quirks mode percentage looking past an auto block size does not count as.
std::optional<LayoutUnit> BlockFormattingUtils::stretchFitBorderBoxBlockSize(const BoxGeometry& geometry, const ConstraintsForBlockContent& constraints)
{
    auto zeroMargins = constraints.stretchFitZeroMargins();
    return constraints.contentBoxBlockSize().transform([&](auto contentBoxBlockSize) {
        auto blockStartMargin = zeroMargins.blockStart ? 0_lu : geometry.marginBefore();
        auto blockEndMargin = zeroMargins.blockEnd ? 0_lu : geometry.marginAfter();
        return std::max(0_lu, contentBoxBlockSize - blockStartMargin - blockEndMargin);
    });
}

// "The axis in which the preferred size calculation depends on this aspect ratio is called the ratio-dependent axis" (https://www.w3.org/TR/css-sizing-4/#ratio-dependent-axis): the block axis, with a block size that behaves as auto.
bool BlockFormattingUtils::isBlockAxisRatioDependent(const RenderBox& box, const ConstraintsForBlockContent& constraints, WritingMode writingMode)
{
    CheckedRef style = box.style();
    return style->aspectRatio().hasRatio() && blockSizeBehavesAsAuto(style->logicalHeight(writingMode), constraints);
}

// The inline axis is the ratio-dependent axis (css-sizing-4 §4.2): an auto inline size, and a block size that does not behave as auto.
bool BlockFormattingUtils::isInlineAxisRatioDependent(const RenderBox& box, const ConstraintsForBlockContent& constraints, WritingMode writingMode)
{
    CheckedRef style = box.style();
    return style->aspectRatio().hasRatio() && style->logicalWidth(writingMode).isAuto() && !blockSizeBehavesAsAuto(style->logicalHeight(writingMode), constraints);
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
