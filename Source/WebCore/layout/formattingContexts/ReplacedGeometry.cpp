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
#include "ReplacedGeometry.h"

#include "BlockFormattingUtils.h"
#include "RenderAttachment.h"
#include "RenderBoxInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderImage.h"
#include "RenderObjectInlines.h"
#include "RenderReplaced.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleComputedStyle+InitialInlines.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "StylePrimitiveNumericTypes+EvaluationMinimum.h"

#if PLATFORM(COCOA)
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#endif

namespace WebCore {
namespace Layout {

ReplacedGeometry::ReplacedGeometry(const RenderReplaced& box, const ContainingBlock& containingBlock, LayoutUnit inlineBorderAndPadding, LayoutUnit blockBorderAndPadding)
    : ReplacedGeometry(box, containingBlock, inlineBorderAndPadding, blockBorderAndPadding, Mode::Layout)
{
}

ReplacedGeometry::ReplacedGeometry(const RenderReplaced& box, const ContainingBlock& containingBlock, LayoutUnit inlineBorderAndPadding, LayoutUnit blockBorderAndPadding, Mode mode)
    : m_box(box)
    , m_containingBlock(containingBlock)
    , m_inlineBorderAndPadding(inlineBorderAndPadding)
    , m_blockBorderAndPadding(blockBorderAndPadding)
    , m_mode(mode)
{
#if ENABLE(ATTACHMENT_ELEMENT)
    // An attachment measures its natural size when it lays itself out (RenderAttachment::layout), after it got its size from here.
    if (CheckedPtr attachment = dynamicDowncast<RenderAttachment>(box); attachment && attachment->selfNeedsLayout())
        SUPPRESS_MEMORY_UNSAFE_CAST const_cast<RenderAttachment&>(*attachment).updateIntrinsicSize();
#endif
}

// The margins of a stretch() resolve against zero in the intrinsic size contributions (RenderReplaced::computeReplacedLogicalWidthUsing).
LayoutUnit ReplacedGeometry::stretchFunctionMarginsPercentageBasis() const
{
    return m_mode == Mode::IntrinsicContributions ? 0_lu : m_containingBlock.inlineSize;
}

const Style::ComputedStyle& ReplacedGeometry::style() const
{
    return m_box->style();
}

// A calc-size() with an auto basis resolves like auto when the other axis has none (css-values-5 §11.1, css-sizing-4 §5.1).
static bool behavesAsAutoSize(const Style::PreferredSize& size, const Style::PreferredSize& otherAxisSize)
{
    return size.isAuto() && (!size.isCalcSize() || otherAxisSize.isCalcSize());
}

LayoutUnit ReplacedGeometry::marginStart() const
{
    auto& margin = style().marginStart();
    return margin.isAuto() ? 0_lu : Style::evaluateMinimum<LayoutUnit>(margin, m_containingBlock.inlineSize, style().usedZoomForLength());
}

LayoutUnit ReplacedGeometry::marginEnd() const
{
    auto& margin = style().marginEnd();
    return margin.isAuto() ? 0_lu : Style::evaluateMinimum<LayoutUnit>(margin, m_containingBlock.inlineSize, style().usedZoomForLength());
}

// The inline size of a block-level box in normal flow that fills its containing block, auto margins as zero (CSS 2.2 §10.3.3), which an
// automatic size with a preferred aspect ratio and no natural size takes (§10.3.2).
LayoutUnit ReplacedGeometry::stretchFitContentBoxInlineSize() const
{
    // The margins of an out-of-flow box resolve against the inset-modified containing block here.
    auto inlineSize = m_containingBlock.outOfFlowInsetModifiedInlineSize.value_or(m_containingBlock.inlineSize);
    auto zoom = style().usedZoomForLength();
    auto margin = [&](auto& length) {
        return length.isAuto() ? 0_lu : Style::evaluateMinimum<LayoutUnit>(length, inlineSize, zoom);
    };
    return std::max(0_lu, inlineSize - (margin(style().marginStart()) + margin(style().marginEnd()) + m_inlineBorderAndPadding));
}

static LayoutUnit inlineSizeFromRatio(LayoutUnit borderBoxBlockSize, LayoutUnit inlineBorderAndPadding, LayoutUnit blockBorderAndPadding, double ratio)
{
    return LayoutUnit((borderBoxBlockSize - blockBorderAndPadding) * ratio) + inlineBorderAndPadding;
}

static LayoutUnit blockSizeFromRatio(LayoutUnit borderBoxInlineSize, LayoutUnit inlineBorderAndPadding, LayoutUnit blockBorderAndPadding, double ratio)
{
    return LayoutUnit((borderBoxInlineSize - inlineBorderAndPadding) / ratio) + blockBorderAndPadding;
}

// The border box size of a min or max block size that is a length, a percentage or stretch, which a preferred aspect ratio transfers to the
// inline axis (css-sizing-4 §5.1), none when it does not resolve.
std::optional<LayoutUnit> ReplacedGeometry::borderBoxBlockSizeForLimit(bool isMinimum) const
{
    auto borderBoxSizeFor = [&](auto& size) -> std::optional<LayoutUnit> {
        if (!size.isSpecified() && !size.isStretch())
            return { };
        if (size.isStretch()) {
            auto stretchSize = size.isFillAvailable() ? m_containingBlock.fillAvailableBorderBoxBlockSize : m_containingBlock.stretchBorderBoxBlockSize;
            return stretchSize.transform([&](auto stretchSize) { return std::max(stretchSize, m_blockBorderAndPadding); });
        }
        auto value = [&] -> std::optional<LayoutUnit> {
            if (size.isPercentOrCalculated()) {
                if (!m_containingBlock.percentageBasis)
                    return { };
                return Style::evaluate<LayoutUnit>(size, *m_containingBlock.percentageBasis, style().usedZoomForLength());
            }
            return Style::evaluate<LayoutUnit>(size, 0_lu, style().usedZoomForLength());
        }();
        if (!value)
            return { };
        if (size.isStretchFunction()) {
            auto zoom = style().usedZoomForLength();
            auto margins = Style::evaluateMinimum<LayoutUnit>(style().marginBefore(), m_containingBlock.inlineSize, zoom) + Style::evaluateMinimum<LayoutUnit>(style().marginAfter(), m_containingBlock.inlineSize, zoom);
            return std::max(*value - margins, m_blockBorderAndPadding);
        }
        if (style().boxSizing() == BoxSizing::ContentBox)
            return *value + m_blockBorderAndPadding;
        return std::max(*value, m_blockBorderAndPadding);
    };
    if (isMinimum)
        return borderBoxSizeFor(style().logicalMinHeight());
    return borderBoxSizeFor(style().logicalMaxHeight());
}

// Like borderBoxBlockSizeForLimit, of a min or max inline size.
std::optional<LayoutUnit> ReplacedGeometry::borderBoxInlineSizeForLimit(bool isMinimum) const
{
    auto borderBoxSizeFor = [&](auto& size) -> std::optional<LayoutUnit> {
        if (!size.isSpecified() && !size.isStretch())
            return { };
        if (size.isStretch())
            return std::max(m_inlineBorderAndPadding, size.isFillAvailable() ? m_containingBlock.inlineSize - marginStart() - marginEnd() : m_containingBlock.stretchFitBorderBoxInlineSize);
        auto value = Style::evaluate<LayoutUnit>(size, m_containingBlock.inlineSize, style().usedZoomForLength());
        if (size.isStretchFunction())
            return std::max(value - marginStart() - marginEnd(), m_inlineBorderAndPadding);
        if (style().boxSizing() == BoxSizing::ContentBox)
            return value + m_inlineBorderAndPadding;
        return std::max(value, m_inlineBorderAndPadding);
    };
    if (isMinimum)
        return borderBoxSizeFor(style().logicalMinWidth());
    return borderBoxSizeFor(style().logicalMaxWidth());
}

// The border box inline sizes the min and max block sizes give through the preferred aspect ratio, the minimum flooring the maximum
// (css-sizing-4 §5.1, RenderBox::computeMinMaxLogicalWidthFromAspectRatio).
std::pair<LayoutUnit, LayoutUnit> ReplacedGeometry::transferredInlineSizeLimits() const
{
    auto minimum = 0_lu;
    auto maximum = LayoutUnit::max();
    auto ratio = m_box->preferredAspectRatio();
    if (!ratio)
        return { minimum, maximum };
    auto blockMinimum = borderBoxBlockSizeForLimit(true).value_or(0_lu);
    if (blockMinimum)
        minimum = inlineSizeFromRatio(blockMinimum, m_inlineBorderAndPadding, m_blockBorderAndPadding, *ratio);
    if (auto blockMaximum = borderBoxBlockSizeForLimit(false))
        maximum = inlineSizeFromRatio(std::max(*blockMaximum, blockMinimum), m_inlineBorderAndPadding, m_blockBorderAndPadding, *ratio);
    return { minimum, std::max(minimum, maximum) };
}

// The border box block sizes the min and max inline sizes give through the preferred aspect ratio (RenderBox::computeMinMaxLogicalHeightFromAspectRatio).
std::pair<LayoutUnit, LayoutUnit> ReplacedGeometry::transferredBlockSizeLimits() const
{
    auto minimum = 0_lu;
    auto maximum = LayoutUnit::max();
    auto ratio = m_box->preferredAspectRatio();
    if (!ratio)
        return { minimum, maximum };
    if (auto inlineMinimum = borderBoxInlineSizeForLimit(true); inlineMinimum && *inlineMinimum > 0)
        minimum = blockSizeFromRatio(*inlineMinimum, m_inlineBorderAndPadding, m_blockBorderAndPadding, *ratio);
    if (auto inlineMaximum = borderBoxInlineSizeForLimit(false); inlineMaximum && *inlineMaximum != LayoutUnit::max())
        maximum = blockSizeFromRatio(*inlineMaximum, m_inlineBorderAndPadding, m_blockBorderAndPadding, *ratio);
    return { minimum, std::max(minimum, maximum) };
}

// The natural size and the preferred aspect ratio of the content, the natural block size coming from the natural inline size through an
// aspect-ratio property, and with both sizes automatic, the natural sizes within the min and max sizes the ratio transfers from the other
// axis, which may not keep the ratio (RenderReplaced::computeIntrinsicSizesConstrainedByTransferredMinMaxSizes).
auto ReplacedGeometry::naturalSize() const -> NaturalSize
{
    CheckedRef style = this->style();
    auto [size, ratio] = m_box->naturalSizeAndPreferredAspectRatio(m_containingBlock.defaultObjectSize);
    if (style->aspectRatio().isRatio() && !ratio.isEmpty() && size.width() > 0) {
        auto blockSize = resolveHeightForRatio(m_inlineBorderAndPadding, m_blockBorderAndPadding, LayoutUnit { size.width() }, ratio.transposedSize().aspectRatioDouble(), style->boxSizingForAspectRatio());
        size.setHeight(std::max(0_lu, blockSize));
    }
    auto& blockSize = style->logicalHeight();
    auto blockSizeBehavesAsAuto = blockSize.isAuto() || (blockSize.isPercentOrCalculated() && !m_containingBlock.percentageBasis)
        || (blockSize.isStretch() && !blockSize.isFillAvailable() && !m_containingBlock.stretchBorderBoxBlockSize);
    if (!ratio.isZero() && style->logicalWidth().isAuto() && blockSizeBehavesAsAuto) {
        auto [minimumInlineSize, maximumInlineSize] = transferredInlineSizeLimits();
        minimumInlineSize = std::max(0_lu, minimumInlineSize - m_inlineBorderAndPadding);
        maximumInlineSize = std::max(0_lu, maximumInlineSize - m_inlineBorderAndPadding);
        auto [minimumBlockSize, maximumBlockSize] = transferredBlockSizeLimits();
        minimumBlockSize = std::max(0_lu, minimumBlockSize - m_blockBorderAndPadding);
        maximumBlockSize = std::max(0_lu, maximumBlockSize - m_blockBorderAndPadding);
        // The minimum only grows a natural size there is.
        auto inlineSize = LayoutUnit::fromFloatRound(size.width());
        if (inlineSize > 0)
            inlineSize = std::max(inlineSize, minimumInlineSize);
        size.setWidth(std::min(inlineSize, maximumInlineSize));
        auto naturalBlockSize = LayoutUnit::fromFloatRound(size.height());
        if (naturalBlockSize > 0)
            naturalBlockSize = std::max(naturalBlockSize, minimumBlockSize);
        size.setHeight(std::min(naturalBlockSize, maximumBlockSize));
    }
    auto hasInlineSize = size.width() > 0 || (!size.width() && m_box->shouldRespectZeroIntrinsicWidth()) || m_box->shouldApplySizeOrInlineSizeContainment();
    auto hasBlockSize = size.height() > 0 || (!size.height() && m_box->shouldRespectZeroIntrinsicHeight()) || m_box->shouldApplySizeContainment();
    return { size, ratio, hasInlineSize, hasBlockSize };
}

// The min-content and max-content inline sizes the sizing keywords take, content box: what the block size gives through the preferred
// aspect ratio, or the natural inline size (RenderBox::computeIntrinsicKeywordLogicalWidths, RenderReplaced::computeIntrinsicKeywordLogicalWidths).
std::pair<LayoutUnit, LayoutUnit> ReplacedGeometry::keywordContentInlineSizes() const
{
    CheckedRef style = this->style();
    auto& blockSize = style->logicalHeight();
    if (style->aspectRatio().hasRatio() && (blockSize.isFixed() || (blockSize.isPercentOrCalculated() && m_containingBlock.percentageBasis) || (blockSize.isStretch() && (blockSize.isFillAvailable() || m_containingBlock.stretchBorderBoxBlockSize)))) {
        auto borderBoxBlockSize = contentBoxBlockSize(0_lu) + m_blockBorderAndPadding;
        auto inlineSize = [&] {
            auto ratio = m_box->preferredAspectRatio().value_or(0);
            if (style->boxSizingForAspectRatio() == BoxSizing::BorderBox && style->aspectRatio().isRatio())
                return std::max(m_inlineBorderAndPadding, LayoutUnit(borderBoxBlockSize * ratio)) - m_inlineBorderAndPadding;
            return LayoutUnit((borderBoxBlockSize - m_blockBorderAndPadding) * ratio);
        }();
        return { inlineSize, inlineSize };
    }
    if (auto ratio = m_box->preferredAspectRatio(); ratio && blockSize.isSpecified()) {
        auto inlineSize = LayoutUnit { contentBoxBlockSize(m_box->intrinsicLogicalWidth()) * *ratio };
        return { inlineSize, inlineSize };
    }
    if (m_box->hasIntrinsicAspectRatio() && !blockSize.isAuto()) {
        if (auto fixedBlockSize = blockSize.tryFixed()) {
            auto inlineSize = LayoutUnit { fixedBlockSize->resolveZoom(style->usedZoomForLength()) * m_box->preferredAspectRatioAsSize().aspectRatioDouble() };
            return { inlineSize, inlineSize };
        }
    }
    // Within the min and max block sizes the preferred aspect ratio transfers (css-sizing-4 §4.4), also for the intrinsic size keywords, unlike
    // the render tree, which takes their content sizes from the natural size (RenderReplaced::computeIntrinsicKeywordLogicalWidths).
    auto naturalInlineSize = m_box->intrinsicLogicalWidth();
    if (m_box->preferredAspectRatio()) {
        auto [transferredMinimum, transferredMaximum] = transferredInlineSizeLimits();
        naturalInlineSize = std::clamp(naturalInlineSize, std::max(transferredMinimum - m_inlineBorderAndPadding, 0_lu), std::max(transferredMaximum - m_inlineBorderAndPadding, 0_lu));
    }
    return { naturalInlineSize, naturalInlineSize };
}

// An inline size, min inline size or max inline size, content box (RenderReplaced::computeReplacedLogicalWidthUsing).
template<typename SizeType>
LayoutUnit ReplacedGeometry::contentBoxInlineSizeFor(const SizeType& size) const
{
    CheckedRef style = this->style();
    auto zoom = style->usedZoomForLength();
    auto containingBlockInlineSize = m_containingBlock.inlineSize;
    auto contentBoxSizeFor = [&](LayoutUnit value) {
        // A stretch() fits the margin box to its argument (css-sizing-4 §3.1).
        if (size.isStretchFunction()) {
            auto basis = stretchFunctionMarginsPercentageBasis();
            auto margins = Style::evaluateMinimum<LayoutUnit>(style->marginStart(), basis, zoom) + Style::evaluateMinimum<LayoutUnit>(style->marginEnd(), basis, zoom);
            return std::max(value - margins, m_inlineBorderAndPadding) - m_inlineBorderAndPadding;
        }
        if (style->boxSizing() == BoxSizing::ContentBox)
            return std::max(0_lu, value);
        return std::max(0_lu, value - m_inlineBorderAndPadding);
    };
    auto percentageOrCalculated = [&](auto& value) {
        // Of a containing block that is zero wide, only when that is its own inline size.
        if (!containingBlockInlineSize && !m_containingBlock.renderer->style().logicalWidth().isSpecified())
            return 0_lu;
        if constexpr (Style::IsPercentage<std::decay_t<decltype(value)>>)
            return contentBoxSizeFor(Style::evaluate<LayoutUnit>(value, containingBlockInlineSize));
        else
            return contentBoxSizeFor(Style::evaluate<LayoutUnit>(value, containingBlockInlineSize, zoom));
    };
    auto keywordContentBoxSize = [&](LayoutUnit keywordBorderBoxSize) {
        if (size.isCalcSize())
            return BlockFormattingUtils::calcSizeBorderBoxSize(size.calcSize(), style.get(), keywordBorderBoxSize, m_inlineBorderAndPadding, containingBlockInlineSize) - m_inlineBorderAndPadding;
        return keywordBorderBoxSize - m_inlineBorderAndPadding;
    };
    auto [minimumContentSize, maximumContentSize] = std::pair<LayoutUnit, LayoutUnit> { };
    auto contentSizes = [&] {
        std::tie(minimumContentSize, maximumContentSize) = keywordContentInlineSizes();
    };
    auto fillAvailableBorderBoxSize = [&] {
        return containingBlockInlineSize - marginStart() - marginEnd();
    };
    // Percentages of the inline size do not resolve in the contributions, so stretch behaves as auto, as 0 in a minimum and as none in a maximum
    // (css-sizing-3 §4.2).
    auto intrinsicContributionForStretch = [&] -> LayoutUnit {
        if constexpr (std::same_as<SizeType, Style::MinimumSize>)
            return 0_lu;
        else if constexpr (std::same_as<SizeType, Style::MaximumSize>)
            return LayoutUnit::max();
        else
            return autoContentBoxInlineSize();
    };
    return WTF::switchOn(size,
        [&](const typename SizeType::Fixed& fixedSize) -> LayoutUnit {
            return contentBoxSizeFor(LayoutUnit { fixedSize.resolveZoom(zoom) });
        },
        [&](const typename SizeType::Percentage& percentage) -> LayoutUnit {
            return percentageOrCalculated(percentage);
        },
        [&](const typename SizeType::Calc& calculated) -> LayoutUnit {
            return percentageOrCalculated(calculated);
        },
        [&](const typename SizeType::CalcSize& calcSize) -> LayoutUnit {
            return percentageOrCalculated(calcSize);
        },
        [&](const CSS::Keyword::FitContent&) -> LayoutUnit {
            contentSizes();
            // fit-content(): with stretch() into its argument for the available space (css-sizing-4 §3.1).
            auto availableBorderBoxSize = size.isFitContentFunction() ? std::max(Style::evaluate<LayoutUnit>(size.fitContentArgument(), containingBlockInlineSize, zoom) - marginStart() - marginEnd(), m_inlineBorderAndPadding) : fillAvailableBorderBoxSize();
            return keywordContentBoxSize(std::max(minimumContentSize + m_inlineBorderAndPadding, std::min(maximumContentSize + m_inlineBorderAndPadding, availableBorderBoxSize)));
        },
        [&](const CSS::Keyword::Stretch&) -> LayoutUnit {
            if (m_mode == Mode::IntrinsicContributions)
                return intrinsicContributionForStretch();
            return std::max(m_inlineBorderAndPadding, m_containingBlock.stretchFitBorderBoxInlineSize) - m_inlineBorderAndPadding;
        },
        [&](const CSS::Keyword::WebkitFillAvailable&) -> LayoutUnit {
            if (m_mode == Mode::IntrinsicContributions)
                return intrinsicContributionForStretch();
            return std::max(m_inlineBorderAndPadding, fillAvailableBorderBoxSize()) - m_inlineBorderAndPadding;
        },
        [&](const CSS::Keyword::MinContent&) -> LayoutUnit {
            contentSizes();
            return keywordContentBoxSize(minimumContentSize + m_inlineBorderAndPadding);
        },
        [&](const CSS::Keyword::MaxContent&) -> LayoutUnit {
            contentSizes();
            return keywordContentBoxSize(maximumContentSize + m_inlineBorderAndPadding);
        },
        [&](const CSS::Keyword::Intrinsic&) -> LayoutUnit {
            return m_box->intrinsicLogicalWidth();
        },
        [&](const CSS::Keyword::MinIntrinsic&) -> LayoutUnit {
            return m_box->intrinsicLogicalWidth();
        },
        [&](const CSS::Keyword::Auto&) -> LayoutUnit {
            if constexpr (std::same_as<SizeType, Style::MinimumSize>)
                return 0_lu;
            else
                return m_box->intrinsicLogicalWidth();
        },
        [&](const CSS::Keyword::None&) -> LayoutUnit {
            return m_box->intrinsicLogicalWidth();
        }
    );
}

// Within the min and max inline sizes, the min one winning (CSS 2.2 §10.4).
LayoutUnit ReplacedGeometry::inlineSizeWithinLimits(LayoutUnit inlineSize) const
{
    // The contributions apply them once, at the end (intrinsicInlineSizeContributions).
    if (m_mode == Mode::IntrinsicContributions)
        return inlineSize;
    CheckedRef style = this->style();
    auto minimum = contentBoxInlineSizeFor(style->logicalMinWidth());
    auto maximum = style->logicalMaxWidth().isNone() ? inlineSize : contentBoxInlineSizeFor(style->logicalMaxWidth());
    return std::max(minimum, std::min(inlineSize, maximum));
}

// An automatic inline size (CSS 2.2 §10.3.2): the natural inline size, or what the block size gives through the preferred aspect ratio, or
// with a ratio and no natural size the stretch-fit inline size within the limits the ratio transfers, or the natural inline size the box
// falls back to, which is not 300px (RenderReplaced::computeReplacedLogicalWidth keeps that).
LayoutUnit ReplacedGeometry::autoContentBoxInlineSize() const
{
    CheckedRef style = this->style();
    auto& inlineSize = style->logicalWidth();
    auto& blockSize = style->logicalHeight();
    if (inlineSize.isAuto()) {
        auto natural = naturalSize();
        auto blockSizeIsAuto = behavesAsAutoSize(blockSize, inlineSize);
        if (blockSizeIsAuto && natural.hasInlineSize)
            return inlineSizeWithinLimits(LayoutUnit { natural.size.width() });
        if (!natural.ratio.isEmpty()) {
            if (!blockSizeIsAuto || (!natural.hasInlineSize && natural.hasBlockSize)) {
                auto estimatedInlineSize = [&] {
                    if (natural.hasInlineSize)
                        return LayoutUnit { natural.size.width() };
                    if (m_mode == Mode::IntrinsicContributions)
                        return 0_lu;
                    return inlineSizeWithinLimits(stretchFitContentBoxInlineSize());
                }();
                auto usedBlockSize = contentBoxBlockSize(estimatedInlineSize);
                auto boxSizing = style->aspectRatio().hasRatio() ? style->boxSizingForAspectRatio() : BoxSizing::ContentBox;
                auto ratio = natural.ratio.aspectRatioDouble();
                if (boxSizing == BoxSizing::BorderBox)
                    return inlineSizeWithinLimits(LayoutUnit((usedBlockSize + m_blockBorderAndPadding) * ratio) - m_inlineBorderAndPadding);
                return inlineSizeWithinLimits(LayoutUnit(usedBlockSize * ratio));
            }
            if (blockSizeIsAuto && !natural.hasInlineSize && !natural.hasBlockSize) {
                auto [transferredMinimum, transferredMaximum] = transferredInlineSizeLimits();
                ASSERT(transferredMinimum <= transferredMaximum);
                // The contributions have no space to stretch into.
                if (m_mode == Mode::IntrinsicContributions)
                    return std::clamp(0_lu, transferredMinimum, transferredMaximum);
                auto stretchFitInlineSize = std::clamp(stretchFitContentBoxInlineSize(), transferredMinimum, transferredMaximum);
                // Between two insets, keyword min and max inline sizes do not apply.
                if (m_containingBlock.outOfFlowHasBothInlineInsets) {
                    auto& minimumInlineSize = style->logicalMinWidth();
                    auto& maximumInlineSize = style->logicalMaxWidth();
                    auto minimum = minimumInlineSize.isIntrinsic() ? 0_lu : contentBoxInlineSizeFor(minimumInlineSize);
                    auto maximum = maximumInlineSize.isIntrinsic() || maximumInlineSize.isNone() ? stretchFitInlineSize : contentBoxInlineSizeFor(maximumInlineSize);
                    return std::max(minimum, std::min(stretchFitInlineSize, maximum));
                }
                return inlineSizeWithinLimits(stretchFitInlineSize);
            }
        }
        if (natural.hasInlineSize)
            return inlineSizeWithinLimits(LayoutUnit { natural.size.width() });
    }
    return inlineSizeWithinLimits(m_box->intrinsicLogicalWidth());
}

LayoutUnit ReplacedGeometry::contentBoxInlineSize() const
{
    CheckedRef style = this->style();
    auto& inlineSize = style->logicalWidth();
    if (inlineSize.isSpecified() || inlineSize.isIntrinsicOrStretch())
        return inlineSizeWithinLimits(contentBoxInlineSizeFor(inlineSize));
    if (inlineSize.isCalcSize()) {
        auto basis = autoContentBoxInlineSize();
        auto calcSizeInlineSize = BlockFormattingUtils::calcSizeBorderBoxSize(inlineSize.calcSize(), style.get(), basis + m_inlineBorderAndPadding, m_inlineBorderAndPadding, m_containingBlock.inlineSize) - m_inlineBorderAndPadding;
        return inlineSizeWithinLimits(calcSizeInlineSize);
    }
    return autoContentBoxInlineSize();
}

// A block size that does not depend on the inline size: a length, a percentage of a definite block size, a sizing keyword without a
// preferred aspect ratio, stretch into a definite block size, or a calc-size() (RenderReplaced::hasReplacedLogicalHeight).
bool ReplacedGeometry::blockSizeIsDefinite() const
{
    CheckedRef style = this->style();
    auto& blockSize = style->logicalHeight();
    if (blockSize.isAuto())
        return blockSize.isCalcSize();
    if (blockSize.isFixed())
        return true;
    if (blockSize.isPercentOrCalculated())
        return !!m_containingBlock.percentageBasis;
    if (blockSize.isIntrinsic())
        return !style->aspectRatio().hasRatio();
    return blockSize.isStretch() && (blockSize.isFillAvailable() || m_containingBlock.stretchBorderBoxBlockSize);
}

// Whether a min or max block size is its initial value, as one that does not resolve is (CSS 2.2 §10.7, RenderReplaced::replacedMinMaxLogicalHeightComputesAsNone).
bool ReplacedGeometry::minimumOrMaximumBlockSizeComputesAsNone(bool isMinimum) const
{
    CheckedRef style = this->style();
    auto computesAsNone = [&](const auto& size, const auto& initialSize) {
        if (size == initialSize)
            return true;
        if (size.isStretch() && !size.isFillAvailable() && !m_containingBlock.stretchBorderBoxBlockSize)
            return true;
#if PLATFORM(COCOA)
        // A render tree quirk for Apple Books, until it moves to viewport units.
        if (WTF::CocoaApplication::isAppleBooks())
            return false;
#endif
        return size.isPercentOrCalculated() && !m_containingBlock.percentageBasis;
    };
    if (isMinimum)
        return computesAsNone(style->logicalMinHeight(), Style::ComputedStyle::initialMinHeight());
    return computesAsNone(style->logicalMaxHeight(), Style::ComputedStyle::initialMaxHeight());
}

// A block size, min block size or max block size, content box (RenderReplaced::computeReplacedLogicalHeightUsingGeneric).
template<typename SizeType>
LayoutUnit ReplacedGeometry::contentBoxBlockSizeFor(const SizeType& size) const
{
    CheckedRef style = this->style();
    auto zoom = style->usedZoomForLength();
    auto contentBoxSizeFor = [&](LayoutUnit value) {
        if (size.isStretchFunction()) {
            auto basis = stretchFunctionMarginsPercentageBasis();
            auto margins = Style::evaluateMinimum<LayoutUnit>(style->marginBefore(), basis, zoom) + Style::evaluateMinimum<LayoutUnit>(style->marginAfter(), basis, zoom);
            return std::max(value - margins, m_blockBorderAndPadding) - m_blockBorderAndPadding;
        }
        if (style->boxSizing() == BoxSizing::BorderBox)
            value -= m_blockBorderAndPadding;
        return std::max(0_lu, value);
    };
    auto percentageOrCalculated = [&](auto& value) {
        // A table cell that a percentage reaches through auto block sizes does not make the box smaller than its natural block size, and
        // the percentage is of the cell's content box (a render tree quirk).
        auto evaluate = [&](LayoutUnit basis) {
            if constexpr (Style::IsPercentage<std::decay_t<decltype(value)>>)
                return Style::evaluate<LayoutUnit>(value, basis);
            else
                return Style::evaluate<LayoutUnit>(value, basis, zoom);
        };
        if (auto tableCellAvailableBlockSize = m_containingBlock.tableCellAvailableBlockSize)
            return evaluate(std::max(*tableCellAvailableBlockSize, m_box->intrinsicLogicalHeight()) - m_blockBorderAndPadding);
        return contentBoxSizeFor(evaluate(m_containingBlock.percentageBasis.value_or(0_lu)));
    };
    // The natural block size, or for an image with a fixed inline size and a natural aspect ratio, what the inline size gives through it
    // (RenderBox::computeSizingKeywordLogicalContentHeightUsing).
    auto contentBlockSize = [&] {
        if (is<RenderImage>(m_box) && !style->aspectRatio().hasRatio()) {
            auto ratio = m_box->preferredAspectRatioAsSize();
            if (auto fixedInlineSize = style->logicalWidth().tryFixed(); fixedInlineSize && !ratio.isEmpty())
                return LayoutUnit(fixedInlineSize->resolveZoom(zoom) * ratio.transposedSize().aspectRatio());
        }
        return m_box->intrinsicLogicalHeight();
    };
    auto keywordContentBoxSize = [&](LayoutUnit keywordContentSize) {
        if (!size.isCalcSize())
            return keywordContentSize;
        auto percentageBasis = m_containingBlock.percentageBasis.value_or(0_lu);
        return BlockFormattingUtils::calcSizeBorderBoxSize(size.calcSize(), style.get(), keywordContentSize + m_blockBorderAndPadding, m_blockBorderAndPadding, percentageBasis) - m_blockBorderAndPadding;
    };
    return WTF::switchOn(size,
        [&](const typename SizeType::Fixed& fixedSize) -> LayoutUnit {
            return contentBoxSizeFor(LayoutUnit { fixedSize.resolveZoom(zoom) });
        },
        [&](const typename SizeType::Percentage& percentage) -> LayoutUnit {
            return percentageOrCalculated(percentage);
        },
        [&](const typename SizeType::Calc& calculated) -> LayoutUnit {
            return percentageOrCalculated(calculated);
        },
        [&](const typename SizeType::CalcSize& calcSize) -> LayoutUnit {
            return percentageOrCalculated(calcSize);
        },
        [&](const CSS::Keyword::FitContent&) -> LayoutUnit {
            return keywordContentBoxSize(contentBlockSize());
        },
        [&](const CSS::Keyword::Stretch&) -> LayoutUnit {
            // Into an indefinite block size, the natural block size.
            if (auto stretchSize = m_containingBlock.stretchBorderBoxBlockSize)
                return std::max(0_lu, *stretchSize - m_blockBorderAndPadding);
            return m_box->intrinsicLogicalHeight();
        },
        [&](const CSS::Keyword::WebkitFillAvailable&) -> LayoutUnit {
            // The available block size, which the render tree takes off the border and padding twice with border-box sizing.
            auto availableBlockSize = m_containingBlock.fillAvailableBorderBoxBlockSize.value_or(0_lu) - m_blockBorderAndPadding;
            if (style->boxSizing() == BoxSizing::BorderBox)
                availableBlockSize -= m_blockBorderAndPadding;
            return std::max(0_lu, availableBlockSize);
        },
        [&](const CSS::Keyword::MinContent&) -> LayoutUnit {
            return keywordContentBoxSize(contentBlockSize());
        },
        [&](const CSS::Keyword::MaxContent&) -> LayoutUnit {
            return keywordContentBoxSize(contentBlockSize());
        },
        [&](const CSS::Keyword::Intrinsic&) -> LayoutUnit {
            return m_box->intrinsicLogicalHeight();
        },
        [&](const CSS::Keyword::MinIntrinsic&) -> LayoutUnit {
            return m_box->intrinsicLogicalHeight();
        },
        [&](const CSS::Keyword::Auto&) -> LayoutUnit {
            if constexpr (std::same_as<SizeType, Style::MinimumSize>)
                return 0_lu;
            else if (size.isCalcSize())
                return keywordContentBoxSize(m_box->intrinsicLogicalHeight());
            else
                return m_box->intrinsicLogicalHeight();
        },
        [&](const CSS::Keyword::None&) -> LayoutUnit {
            return m_box->intrinsicLogicalHeight();
        }
    );
}

// Like RenderReplaced::computeIntrinsicLogicalWidthContributions and constrainIntrinsicLogicalWidthContributionsByMinMax.
std::pair<LayoutUnit, LayoutUnit> ReplacedGeometry::intrinsicInlineSizeContributions() const
{
    auto intrinsic = ReplacedGeometry { m_box, m_containingBlock, m_inlineBorderAndPadding, m_blockBorderAndPadding, Mode::IntrinsicContributions };
    CheckedRef style = this->style();
    auto zoom = style->usedZoomForLength();
    auto& inlineSize = style->logicalWidth();
    auto& minimumInlineSize = style->logicalMinWidth();
    auto& maximumInlineSize = style->logicalMaxWidth();
    auto [minimum, maximum] = [&] -> std::pair<LayoutUnit, LayoutUnit> {
        // A percentage inline size does not resolve here: the natural inline size, or what the block size gives through the natural
        // aspect ratio, within the fixed min and max block sizes.
        if (inlineSize.isPercentOrCalculated()) {
            auto contribution = m_box->intrinsicLogicalWidth();
            if (!m_box->hasIntrinsicAspectRatio())
                return { contribution, contribution };
            auto ratio = m_box->preferredAspectRatioAsSize().aspectRatioDouble();
            if (intrinsic.blockSizeIsDefinite())
                contribution = LayoutUnit { intrinsic.contentBoxBlockSizeFor(style->logicalHeight()) * ratio };
            auto contentBoxBlockSize = [&](auto& size, LayoutUnit value) {
                if (size.isStretchFunction())
                    return std::max(value - Style::evaluateMinimum<LayoutUnit>(style->marginBefore(), 0_lu, zoom) - Style::evaluateMinimum<LayoutUnit>(style->marginAfter(), 0_lu, zoom), m_blockBorderAndPadding) - m_blockBorderAndPadding;
                if (style->boxSizing() == BoxSizing::BorderBox)
                    value -= m_blockBorderAndPadding;
                return std::max(0_lu, value);
            };
            if (auto fixedMaximum = style->logicalMaxHeight().tryFixed())
                contribution = std::min(contribution, LayoutUnit { contentBoxBlockSize(style->logicalMaxHeight(), LayoutUnit { fixedMaximum->resolveZoom(zoom) }) * ratio });
            if (auto fixedMinimum = style->logicalMinHeight().tryFixed())
                contribution = std::max(contribution, LayoutUnit { contentBoxBlockSize(style->logicalMinHeight(), LayoutUnit { fixedMinimum->resolveZoom(zoom) }) * ratio });
            return { contribution, contribution };
        }
        auto contribution = intrinsic.contentBoxInlineSize();
        auto minimum = contribution;
        auto maximum = contribution;
        if (m_box->preferredAspectRatio() && !inlineSize.isFixed()) {
            auto [transferredMinimum, transferredMaximum] = transferredInlineSizeLimits();
            transferredMinimum = std::max(transferredMinimum - m_inlineBorderAndPadding, 0_lu);
            transferredMaximum = std::max(transferredMaximum - m_inlineBorderAndPadding, 0_lu);
            minimum = std::clamp(minimum, transferredMinimum, transferredMaximum);
            maximum = std::clamp(maximum, transferredMinimum, transferredMaximum);
        }
        return { minimum, maximum };
    }();
    // A percentage inline size or max inline size resolves against zero, which makes the min-content contribution zero (css-sizing-3 §5.2.1).
    if (inlineSize.isPercentOrCalculated() || maximumInlineSize.isPercentOrCalculated())
        minimum = 0_lu;
    minimum = std::max(minimum, 0_lu);
    maximum = std::max(maximum, 0_lu);
    if (minimumInlineSize.isAuto() && maximumInlineSize.isNone())
        return { minimum + m_inlineBorderAndPadding, maximum + m_inlineBorderAndPadding };

    // Within the min and max inline sizes, content box, which a percentage does not resolve to here (css-sizing-3 §5.2.1). A keyword maximum
    // does not cap a percentage inline size, and with an auto inline size takes the contributions, which have the limits the ratio transfers
    // (css-sizing-4 §5.3). A keyword minimum floors them by the box's own sizes. The minimum wins (CSS 2.2 §10.4).
    auto usedMaximum = [&] -> LayoutUnit {
        if (maximumInlineSize.isNone() || maximumInlineSize.isPercentOrCalculated())
            return LayoutUnit::max();
        if (maximumInlineSize.isMinContent() || maximumInlineSize.isMaxContent()) {
            if (inlineSize.isPercentOrCalculated())
                return LayoutUnit::max();
            if (inlineSize.isAuto())
                return maximumInlineSize.isMaxContent() ? maximum : minimum;
        }
        return intrinsic.contentBoxInlineSizeFor(maximumInlineSize);
    }();
    auto usedMinimum = [&] -> LayoutUnit {
        if (minimumInlineSize.isMaxContent())
            return maximum;
        if (minimumInlineSize.isMinContent())
            return minimum;
        if (minimumInlineSize.isAuto() || minimumInlineSize.isPercentOrCalculated())
            return { };
        return intrinsic.contentBoxInlineSizeFor(minimumInlineSize);
    }();
    maximum = std::max(std::min(maximum, usedMaximum), usedMinimum);
    minimum = std::max(std::min(minimum, usedMaximum), usedMinimum);
    return { minimum + m_inlineBorderAndPadding, maximum + m_inlineBorderAndPadding };
}

LayoutUnit ReplacedGeometry::blockSizeWithinLimits(LayoutUnit blockSize) const
{
    CheckedRef style = this->style();
    auto minimum = minimumOrMaximumBlockSizeComputesAsNone(true) ? 0_lu : contentBoxBlockSizeFor(style->logicalMinHeight());
    auto maximum = minimumOrMaximumBlockSizeComputesAsNone(false) ? blockSize : contentBoxBlockSizeFor(style->logicalMaxHeight());
    return std::max(minimum, std::min(blockSize, maximum));
}

// An automatic block size (CSS 2.2 §10.6.2): the natural block size, or what the used inline size gives through the preferred aspect ratio,
// or the natural block size the box falls back to, which is not 150px.
LayoutUnit ReplacedGeometry::contentBoxBlockSize(LayoutUnit contentBoxInlineSize) const
{
    CheckedRef style = this->style();
    if (blockSizeIsDefinite())
        return blockSizeWithinLimits(contentBoxBlockSizeFor(style->logicalHeight()));
    auto natural = naturalSize();
    auto inlineSizeIsAuto = behavesAsAutoSize(style->logicalWidth(), style->logicalHeight());
    if (inlineSizeIsAuto && natural.hasBlockSize)
        return blockSizeWithinLimits(LayoutUnit { natural.size.height() });
    if (!natural.ratio.isEmpty()) {
        auto boxSizing = style->aspectRatio().hasRatio() ? style->boxSizingForAspectRatio() : BoxSizing::ContentBox;
        return blockSizeWithinLimits(resolveHeightForRatio(m_inlineBorderAndPadding, m_blockBorderAndPadding, contentBoxInlineSize, natural.ratio.transposedSize().aspectRatioDouble(), boxSizing));
    }
    if (natural.hasBlockSize)
        return blockSizeWithinLimits(LayoutUnit { natural.size.height() });
    return blockSizeWithinLimits(m_box->intrinsicLogicalHeight());
}

}
}
