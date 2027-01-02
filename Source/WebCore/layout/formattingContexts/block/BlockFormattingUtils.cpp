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
#include "RenderBlock.h"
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
    auto borderAndPaddingBlockSize = geometry.verticalBorderAndPadding();
    // A min or max block size "converted and transferred" through a preferred aspect ratio (css-sizing-4 §4.4). Min-content, max-content and fit-content ones are the block size the ratio gives, which converts back to nothing.
    auto convertedInlineSize = [&](const auto& blockSize) -> std::optional<LayoutUnit> {
        if (!style->aspectRatio().hasRatio() || blockSize.isIntrinsic())
            return { };
        auto definiteBorderBoxBlockSize = [&] -> std::optional<LayoutUnit> {
            // A stretch min or max block size is definite with a stretch-fit block size (css-sizing-3 §4.2).
            if (blockSize.isStretch()) {
                return stretchFitBorderBoxBlockSize(geometry, constraints).transform([&](auto stretchFitBlockSize) {
                    return std::max(stretchFitBlockSize, borderAndPaddingBlockSize);
                });
            }
            return borderBoxBlockSizeFor(blockSize, style.get(), borderAndPaddingBlockSize, constraints.contentBoxBlockSizeForPercentages());
        }();
        return definiteBorderBoxBlockSize.transform([&](auto borderBoxBlockSize) {
            return inlineSizeFromAspectRatio(style.get(), borderBoxBlockSize, borderAndPaddingInlineSize, borderAndPaddingBlockSize);
        });
    };
    auto convertedMinimumInlineSize = convertedInlineSize(style->logicalMinHeight(writingMode));
    auto convertedMaximumInlineSize = convertedInlineSize(style->logicalMaxHeight(writingMode));
    // With a preferred aspect ratio and a definite block size, its automatic inline size "(used height) * (intrinsic ratio)" (CSS 2.2 §10.3.2, through css-sizing-4 §4.2) also serves as the min-content and max-content inline size of the box.
    auto aspectRatioBorderBoxInlineSize = [&] -> std::optional<LayoutUnit> {
        if (!style->aspectRatio().hasRatio() || blockSizeBehavesAsAuto(style->logicalHeight(writingMode), constraints))
            return { };
        return inlineSizeFromAspectRatio(style.get(), borderBoxBlockSize(box, geometry, { }, constraints, writingMode), borderAndPaddingInlineSize, borderAndPaddingBlockSize);
    }();
    // The min-content or max-content inline size of the box from that of its content, within the converted min and max block sizes where the ratio gives the block size.
    auto intrinsicBorderBoxInlineSize = [&](LayoutUnit contentBoxInlineSize) {
        if (aspectRatioBorderBoxInlineSize)
            return *aspectRatioBorderBoxInlineSize;
        auto borderBoxInlineSize = contentBoxInlineSize + borderAndPaddingInlineSize;
        if (convertedMaximumInlineSize)
            borderBoxInlineSize = std::min(borderBoxInlineSize, std::max(*convertedMaximumInlineSize, convertedMinimumInlineSize.value_or(0_lu)));
        if (convertedMinimumInlineSize)
            borderBoxInlineSize = std::max(borderBoxInlineSize, *convertedMinimumInlineSize);
        return borderBoxInlineSize;
    };
    // "fit-content: Use the fit-content size" (css-sizing-3 §3.2), "max(min-content size, min(max-content size, stretch-fit size))" (§2.1), or for fit-content() "with the available space replaced by stretch() into the specified argument" (css-sizing-4 §3.2).
    auto fitContentBorderBoxInlineSize = [&](LayoutUnit availableBorderBoxInlineSize) {
        ASSERT(intrinsicInlineSizes);
        return std::max(intrinsicBorderBoxInlineSize(intrinsicInlineSizes->minimum), std::min(intrinsicBorderBoxInlineSize(intrinsicInlineSizes->maximum), availableBorderBoxInlineSize));
    };
    // The size of a sizing keyword, also as the basis of a calc-size(), none for auto and none. "min-content: Use the min-content size", "max-content: Use the max-content size" (css-sizing-3 §3.2).
    auto sizingKeywordBorderBoxInlineSize = [&](const auto& size) -> std::optional<LayoutUnit> {
        if (size.isStretch())
            return stretchFitInlineSize;
        if (!size.isIntrinsic())
            return { };
        ASSERT(intrinsicInlineSizes);
        if (size.isMinContent())
            return intrinsicBorderBoxInlineSize(intrinsicInlineSizes->minimum);
        if (size.isMaxContent())
            return intrinsicBorderBoxInlineSize(intrinsicInlineSizes->maximum);
        return fitContentBorderBoxInlineSize(stretchFitInlineSize);
    };
    // "stretch(<length-percentage>)" sizes the margin box to its argument, whatever the box-sizing, auto margins as zero (css-sizing-4 §3.2).
    auto stretchFunctionBorderBoxInlineSize = [&](const auto& argument) {
        return std::max(Style::evaluate<LayoutUnit>(argument, containingBlockInlineSize, style->usedZoomForLength()) - marginStart - marginEnd, borderAndPaddingInlineSize);
    };
    auto isAlignedByJustifySelf = BlockFormattingUtils::isAlignedByJustifySelf(box, containingBlockStyle);
    // "The automatic size of a block-level box whose justify-self is not normal is equivalent to fit-content" (css-align-3 §6.1.1).
    auto autoBorderBoxInlineSize = [&] {
        return isAlignedByJustifySelf ? fitContentBorderBoxInlineSize(stretchFitInlineSize) : aspectRatioBorderBoxInlineSize.value_or(stretchFitInlineSize);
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
                        // An auto basis is the auto inline size, the one a preferred aspect ratio gives too, zero for the min inline size.
                        if (size.isAuto())
                            return std::same_as<SizeType, Style::MinimumSize> ? borderAndPaddingInlineSize : autoBorderBoxInlineSize();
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
            [&](const CSS::Keyword::Intrinsic&) -> std::optional<LayoutUnit> {
                // The legacy intrinsic keyword is the fit-content inline size, but the stretch-fit inline size as the min or max inline size.
                if constexpr (std::same_as<SizeType, Style::PreferredSize>)
                    return fitContentBorderBoxInlineSize(stretchFitInlineSize);
                return stretchFitInlineSize;
            },
            [&](const CSS::Keyword::MinIntrinsic&) -> std::optional<LayoutUnit> {
                // The legacy min-intrinsic keyword is the min-content inline size.
                ASSERT(intrinsicInlineSizes);
                return intrinsicBorderBoxInlineSize(intrinsicInlineSizes->minimum);
            },
            [&](const auto&) -> std::optional<LayoutUnit> {
                return sizingKeywordBorderBoxInlineSize(size);
            });
    };
    auto& inlineSize = style->logicalWidth(writingMode);
    auto borderBoxInlineSize = [&] {
        if (auto resolvedInlineSize = resolve(inlineSize))
            return *resolvedInlineSize;
        return autoBorderBoxInlineSize();
    }();
    auto maximumInlineSize = resolve(style->logicalMaxWidth(writingMode));
    auto minimumInlineSize = resolve(style->logicalMinWidth(writingMode));
    if (style->aspectRatio().hasRatio()) {
        // "Sizing constraints in either axis (the origin axis) are transferred through the preferred aspect ratio and applied to any indefinite minimum, maximum, or preferred size in the other axis" (css-sizing-4 §4.4), which an auto inline size and its auto min and max inline sizes are, but not an inline size that uses intrinsic sizing.
        auto transfersSizingConstraints = inlineSize.isAuto();
        auto transferredMinimumInlineSize = std::optional<LayoutUnit> { };
        // "First, any definite minimum size is converted and transferred from the origin to destination axis. This transferred minimum is capped by any definite preferred or maximum size in the destination axis."
        if (transfersSizingConstraints && convertedMinimumInlineSize)
            transferredMinimumInlineSize = std::min(*convertedMinimumInlineSize, maximumInlineSize.value_or(LayoutUnit::max()));
        auto automaticMinimumInlineSize = std::optional<LayoutUnit> { };
        // "the automatic minimum size in the ratio-dependent axis of a box with a preferred aspect ratio that is neither a replaced element, nor a scroll container in that axis, is its min-content size capped by its maximum size" (css-sizing-4 §4.3), which the transferred minimum raises, and which the transferred maximum does not go under: "nor will a transferred maximum cause an element to violate its preferred/minimum size" (§4.4).
        if (isInlineAxisRatioDependent(box, constraints, writingMode) && style->logicalMinWidth(writingMode).isAuto()) {
            ASSERT(intrinsicInlineSizes);
            automaticMinimumInlineSize = std::min(intrinsicInlineSizes->minimum + borderAndPaddingInlineSize, maximumInlineSize.value_or(LayoutUnit::max()));
        }
        auto transferredMaximumInlineSize = std::optional<LayoutUnit> { };
        // "Then, any definite maximum size is converted and transferred from the origin to destination. This transferred maximum is floored by any definite preferred or minimum size in the destination axis as well as by the transferred minimum, if any."
        if (transfersSizingConstraints && convertedMaximumInlineSize)
            transferredMaximumInlineSize = std::max({ *convertedMaximumInlineSize, minimumInlineSize.value_or(0_lu), transferredMinimumInlineSize.value_or(0_lu), automaticMinimumInlineSize.value_or(0_lu) });
        if (!minimumInlineSize && (transferredMinimumInlineSize || automaticMinimumInlineSize))
            minimumInlineSize = std::max(transferredMinimumInlineSize.value_or(0_lu), automaticMinimumInlineSize.value_or(0_lu));
        if (!maximumInlineSize)
            maximumInlineSize = transferredMaximumInlineSize;
    }
    if (maximumInlineSize)
        borderBoxInlineSize = std::min(borderBoxInlineSize, *maximumInlineSize);
    if (minimumInlineSize)
        borderBoxInlineSize = std::max(borderBoxInlineSize, *minimumInlineSize);

    // The legacy -webkit-center, -webkit-left and -webkit-right values of text-align align a box without auto margins the way auto margins would, and -webkit-center centers the margin box without moving it past the start of the containing block.
    auto textAlign = isAlignedByJustifySelf ? Style::TextAlign::Start : containingBlockStyle.textAlign();
    if (!usedMarginStart.isAuto() && !usedMarginEnd.isAuto() && textAlign == Style::TextAlign::WebKitCenter) {
        auto centeredMarginBoxStart = std::max(0_lu, (containingBlockInlineSize - borderBoxInlineSize - marginStart - marginEnd) / 2);
        marginEnd = containingBlockInlineSize - borderBoxInlineSize - centeredMarginBoxStart - marginStart + marginEnd;
        marginStart += centeredMarginBoxStart;
    } else if (borderBoxInlineSize < containingBlockInlineSize) {
        auto pushesToEnd = textAlign == (writingMode.isBidiLTR() ? Style::TextAlign::WebKitRight : Style::TextAlign::WebKitLeft);
        if (usedMarginStart.isAuto() && usedMarginEnd.isAuto()) {
            marginStart = std::max(0_lu, (containingBlockInlineSize - borderBoxInlineSize) / 2);
            marginEnd = containingBlockInlineSize - borderBoxInlineSize - marginStart;
        } else if (usedMarginEnd.isAuto())
            marginEnd = containingBlockInlineSize - borderBoxInlineSize - marginStart;
        else if (usedMarginStart.isAuto() || pushesToEnd)
            marginStart = containingBlockInlineSize - borderBoxInlineSize - marginEnd;
    }
    // With justify-self, "the rules for “over-constrained” computations in section 10.3.3 are ignored in favor of alignment" (css-align-3 §6.1.1).
    if (containingBlockInlineSize && !isAlignedByJustifySelf && ignoresInlineEndMarginWhenOverConstrained(containingBlockStyle))
        marginEnd = containingBlockInlineSize - borderBoxInlineSize - marginStart;
    return { borderBoxInlineSize, marginStart, marginEnd };
}

bool BlockFormattingUtils::inlineSizeUsesIntrinsicSizing(const RenderBox& box, const Style::ComputedStyle& containingBlockStyle)
{
    auto writingMode = containingBlockStyle.writingMode();
    CheckedRef style = box.style();
    auto& inlineSize = style->logicalWidth(writingMode);
    auto& minimumInlineSize = style->logicalMinWidth(writingMode);
    auto& maximumInlineSize = style->logicalMaxWidth(writingMode);
    return inlineSize.isIntrinsic() || inlineSize.isIntrinsicKeyword() || inlineSize.isMinIntrinsic() || minimumInlineSize.isIntrinsic() || minimumInlineSize.isMinIntrinsic() || maximumInlineSize.isIntrinsic() || maximumInlineSize.isMinIntrinsic() || (inlineSize.isAuto() && isAlignedByJustifySelf(box, containingBlockStyle));
}

// "Anonymous block boxes always behave as normal" (css-align-3 §6.1.1), and so do the stretch and legacy values in block layout.
bool BlockFormattingUtils::isAlignedByJustifySelf(const RenderBox& box, const Style::ComputedStyle& containingBlockStyle)
{
    return !box.isAnonymous() && !box.style().justifySelf().resolve(&containingBlockStyle).isNormalStretchOrLegacy();
}

// The alignment subject is "The block's margin box" (css-align-3 §6.1.1), which auto margins already place.
LayoutUnit BlockFormattingUtils::justifySelfOffset(const RenderBox& box, const BoxGeometry& geometry, LayoutUnit containingBlockInlineSize, const Style::ComputedStyle& containingBlockStyle)
{
    auto writingMode = containingBlockStyle.writingMode();
    auto usedStyle = UsedStyle { box };
    if (!isAlignedByJustifySelf(box, containingBlockStyle) || usedStyle.marginStart(writingMode, containingBlockInlineSize).isAuto() || usedStyle.marginEnd(writingMode, containingBlockInlineSize).isAuto())
        return { };
    CheckedRef style = box.style();
    auto justifySelf = style->justifySelf().resolve(&containingBlockStyle);
    auto freeSpace = containingBlockInlineSize - geometry.borderBoxWidth() - geometry.marginStart() - geometry.marginEnd();
    if (justifySelf.overflow() == OverflowAlignment::Safe)
        freeSpace = std::max(0_lu, freeSpace);
    return StyleSelfAlignmentData::adjustmentFromStartEdge(freeSpace, justifySelf.position(), LogicalBoxAxis::Inline, writingMode, box.writingMode());
}

// An empty editing host has a line for the caret, as tall as its first line would be.
std::optional<LayoutUnit> BlockFormattingUtils::emptyContentBlockSize(const RenderBox& box)
{
    CheckedPtr blockContainer = dynamicDowncast<RenderBlock>(box);
    if (!blockContainer || blockContainer->firstChild() || !blockContainer->hasLineIfEmpty())
        return { };
    CheckedRef firstLineStyle = box.firstLineStyle();
    return LayoutUnit::fromFloatCeil(firstLineStyle->usedLineHeight());
}

IntrinsicWidthConstraints BlockFormattingUtils::intrinsicInlineSizeContributions(const RenderBox& box, IntrinsicWidthConstraints intrinsicInlineSizes, const BoxGeometry& geometry, WritingMode writingMode)
{
    CheckedRef style = box.style();
    auto zoom = style->usedZoomForLength();
    auto borderAndPaddingInlineSize = geometry.horizontalBorderAndPadding();
    auto borderAndPaddingBlockSize = geometry.verticalBorderAndPadding();
    // A preferred aspect ratio takes part here only through fixed block sizes (the coverage check leaves other block sizes that may be definite to render tree layout).
    auto fixedBorderBoxBlockSize = [&](const auto& blockSize) -> std::optional<LayoutUnit> {
        auto fixedBlockSize = blockSize.tryFixed();
        if (!style->aspectRatio().hasRatio() || !fixedBlockSize)
            return { };
        return borderBoxSizeForLength(LayoutUnit { fixedBlockSize->resolveZoom(zoom) }, style.get(), borderAndPaddingBlockSize);
    };
    auto contentBoxInlineSizeFromAspectRatio = [&](LayoutUnit borderBoxBlockSize) {
        return std::max(0_lu, inlineSizeFromAspectRatio(style.get(), borderBoxBlockSize, borderAndPaddingInlineSize, borderAndPaddingBlockSize) - borderAndPaddingInlineSize);
    };
    auto minimumBorderBoxBlockSize = fixedBorderBoxBlockSize(style->logicalMinHeight(writingMode));
    auto maximumBorderBoxBlockSize = fixedBorderBoxBlockSize(style->logicalMaxHeight(writingMode));
    auto convertedMinimum = minimumBorderBoxBlockSize.transform(contentBoxInlineSizeFromAspectRatio);
    auto convertedMaximum = maximumBorderBoxBlockSize.transform(contentBoxInlineSizeFromAspectRatio);
    // Like in layout, the inline size the ratio gives the used block size also serves as the min-content and max-content inline size of the box, and otherwise those of the content apply within the converted min and max block sizes.
    auto aspectRatioContentBoxInlineSize = fixedBorderBoxBlockSize(style->logicalHeight(writingMode)).transform([&](auto borderBoxBlockSize) {
        if (maximumBorderBoxBlockSize)
            borderBoxBlockSize = std::min(borderBoxBlockSize, *maximumBorderBoxBlockSize);
        if (minimumBorderBoxBlockSize)
            borderBoxBlockSize = std::max(borderBoxBlockSize, *minimumBorderBoxBlockSize);
        return contentBoxInlineSizeFromAspectRatio(borderBoxBlockSize);
    });
    auto boxIntrinsicInlineSizes = [&] {
        if (aspectRatioContentBoxInlineSize)
            return IntrinsicWidthConstraints { *aspectRatioContentBoxInlineSize, *aspectRatioContentBoxInlineSize };
        auto clamp = [&](LayoutUnit contentBoxInlineSize) {
            if (convertedMaximum)
                contentBoxInlineSize = std::min(contentBoxInlineSize, std::max(*convertedMaximum, convertedMinimum.value_or(0_lu)));
            if (convertedMinimum)
                contentBoxInlineSize = std::max(contentBoxInlineSize, *convertedMinimum);
            return contentBoxInlineSize;
        };
        return IntrinsicWidthConstraints { clamp(intrinsicInlineSizes.minimum), clamp(intrinsicInlineSizes.maximum) };
    }();
    // The content box sizes a size gives under a min-content and under a max-content constraint. The fit-content size is "When sizing under a min-content constraint, equal to the min-content size. Otherwise, equal to the max-content size" (css-sizing-3 §2.1).
    auto intrinsicKeywordContentBoxSizes = [&](const auto& size) -> std::optional<IntrinsicWidthConstraints> {
        if (size.isMinContent())
            return IntrinsicWidthConstraints { boxIntrinsicInlineSizes.minimum, boxIntrinsicInlineSizes.minimum };
        if (size.isMaxContent())
            return IntrinsicWidthConstraints { boxIntrinsicInlineSizes.maximum, boxIntrinsicInlineSizes.maximum };
        if (size.isFitContent())
            return boxIntrinsicInlineSizes;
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
                auto basisSizes = intrinsicKeywordContentBoxSizes(size).value_or(isMinimumSize ? IntrinsicWidthConstraints { } : boxIntrinsicInlineSizes);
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
                        return IntrinsicWidthConstraints { boxIntrinsicInlineSizes.maximum, boxIntrinsicInlineSizes.maximum };
                    if constexpr (isMinimumSize)
                        return IntrinsicWidthConstraints { boxIntrinsicInlineSizes.minimum, boxIntrinsicInlineSizes.minimum };
                    return boxIntrinsicInlineSizes;
                }
                auto contentBoxSize = std::max(boxIntrinsicInlineSizes.minimum, std::min(boxIntrinsicInlineSizes.maximum, stretchFunctionContentBoxSize(Style::evaluate<LayoutUnit>(fitContent.parameters, 0_lu, zoom))));
                return IntrinsicWidthConstraints { contentBoxSize, contentBoxSize };
            },
            [&](const auto&) -> std::optional<IntrinsicWidthConstraints> {
                return intrinsicKeywordContentBoxSizes(size);
            });
    };
    auto& inlineSize = style->logicalWidth(writingMode);
    // A preferred size that gives no sizes here behaves as auto: auto itself, stretch (css-sizing-3 §4.2) and a cyclic percentage (§5.2.1).
    auto preferredSizes = contentBoxSizes(inlineSize);
    auto sizes = preferredSizes.value_or(boxIntrinsicInlineSizes);
    auto maximumSizes = contentBoxSizes(style->logicalMaxWidth(writingMode));
    auto minimumSizes = contentBoxSizes(style->logicalMinWidth(writingMode));
    // Like in layout, the automatic minimum inline size applies where the ratio gives the inline size (css-sizing-4 §4.3), with a preferred size that behaves as auto here, acts like auto or uses intrinsic sizing. The converted min and max block sizes already clamp the sizes of the box, as their transfer would (§4.4).
    if (aspectRatioContentBoxInlineSize && (!preferredSizes || inlineSize.isAuto() || inlineSize.isIntrinsic()) && style->logicalMinWidth(writingMode).isAuto()) {
        auto automaticMinimum = maximumSizes ? std::min(intrinsicInlineSizes.minimum, maximumSizes->minimum) : intrinsicInlineSizes.minimum;
        minimumSizes = IntrinsicWidthConstraints { automaticMinimum, automaticMinimum };
    }
    if (maximumSizes)
        sizes = { std::min(sizes.minimum, maximumSizes->minimum), std::min(sizes.maximum, maximumSizes->maximum) };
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
            [&](const CSS::Keyword::WebkitFillAvailable&) -> std::optional<LayoutUnit> {
                // The legacy -webkit-fill-available keyword makes the border box as large as the block size available to it, whatever the box-sizing and without taking off the margins, where a border-box box-sizing keeps the content box from going below zero.
                if (style->boxSizing() == BoxSizing::BorderBox)
                    return std::max(constraints.fillAvailableBlockSize(), borderAndPaddingBlockSize);
                return constraints.fillAvailableBlockSize();
            },
            [&](WTF::IsAnyOf<CSS::Keyword::Intrinsic, CSS::Keyword::MinIntrinsic> auto const&) -> std::optional<LayoutUnit> {
                // The legacy intrinsic and min-intrinsic keywords are the fit-content and min-content block sizes, the block size of the content.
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
        // min-content and max-content: "for a box's block size, unless otherwise specified, this is equivalent to its automatic size" (css-sizing-3 §3.2), the size the ratio gives, and so is fit-content between the two.
        if (style->logicalMaxHeight(writingMode).isIntrinsic())
            maximumBlockSize = blockSize;
        if (style->logicalMinHeight(writingMode).isIntrinsic())
            minimumBlockSize = blockSize;
        // The automatic size the ratio gives is the basis of a calc-size() with a keyword basis: "The calc-size calculation will use the corresponding size as the value of its size keyword" (css-sizing-4 §7).
        if (auto& preferredBlockSize = style->logicalHeight(writingMode); preferredBlockSize.isCalcSize())
            blockSize = calcSizeBorderBoxSize(preferredBlockSize.calcSize(), style.get(), blockSize, borderAndPaddingBlockSize, percentageBasis.value_or(0_lu));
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
    // An auto min block size "resolves to a used value of 0" (css-sizing-3 §3.2), which keeps a block size that the available block size gives from going below the border and padding.
    if (auto& minimumSize = style->logicalMinHeight(writingMode); minimumSize.isAuto() && !minimumSize.isCalcSize())
        blockSize = std::max(blockSize, borderAndPaddingBlockSize);
    return blockSize;
}

bool BlockFormattingUtils::blockSizeBehavesAsAuto(const Style::PreferredSize& blockSize, const ConstraintsForBlockContent& constraints)
{
    // min-content and max-content: "for a box's block size, unless otherwise specified, this is equivalent to its automatic size" (css-sizing-3 §3.2), and so are fit-content for a block container and the legacy intrinsic and min-intrinsic keywords, and stretch without a stretch-fit block size (§4.2), unlike the legacy -webkit-fill-available keyword, which always resolves.
    return blockSize.isAuto() || blockSize.isIntrinsic() || blockSize.isIntrinsicKeyword() || blockSize.isMinIntrinsic() || (isPercentageOfContainingBlock(blockSize) && !constraints.contentBoxBlockSizeForPercentages()) || (blockSize.isStretch() && !blockSize.isFillAvailable() && !constraints.contentBoxBlockSize());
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

// The inline axis is the ratio-dependent axis (css-sizing-4 §4.2): an auto inline size, or one that uses the min-content and max-content inline sizes the ratio gives, and a block size that does not behave as auto.
bool BlockFormattingUtils::isInlineAxisRatioDependent(const RenderBox& box, const ConstraintsForBlockContent& constraints, WritingMode writingMode)
{
    CheckedRef style = box.style();
    auto& inlineSize = style->logicalWidth(writingMode);
    return style->aspectRatio().hasRatio() && (inlineSize.isAuto() || inlineSize.isIntrinsic()) && !blockSizeBehavesAsAuto(style->logicalHeight(writingMode), constraints);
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

// A definite content box block size of its own, or else the block size available to the box, less its margins, border and padding, within its min and max block sizes, which goes up to the viewport where no box has a definite block size.
LayoutUnit BlockFormattingUtils::fillAvailableBlockSizeForContent(const RenderBox& box, const BoxGeometry& geometry, std::optional<LayoutUnit> contentBoxBlockSize, const ConstraintsForBlockContent& constraints, WritingMode writingMode)
{
    // An anonymous block box, and one with an auto block size that does not come from a preferred aspect ratio, pass on the available block size.
    if (contentBoxBlockSize && !box.isAnonymous() && (!box.style().logicalHeight(writingMode).isAuto() || isBlockAxisRatioDependent(box, constraints, writingMode)))
        return *contentBoxBlockSize;
    auto borderAndPaddingBlockSize = geometry.verticalBorderAndPadding();
    auto availableContentBoxBlockSize = constraints.fillAvailableBlockSize() - geometry.marginBefore() - geometry.marginAfter() - borderAndPaddingBlockSize;
    return borderBoxBlockSize(box, geometry, availableContentBoxBlockSize, constraints, writingMode) - borderAndPaddingBlockSize;
}

}
}
