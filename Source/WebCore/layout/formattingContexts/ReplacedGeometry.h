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

#pragma once

#include <WebCore/FloatSize.h>
#include <WebCore/LayoutSize.h>
#include <WebCore/LayoutUnit.h>
#include <optional>
#include <wtf/CheckedRef.h>

namespace WebCore {

class RenderBox;
class RenderReplaced;

namespace Style {
class ComputedStyle;
}

namespace Layout {

// The size of a replaced element in normal flow or floating, from its natural size and preferred aspect ratio: the content box inline size
// (CSS 2.2 §10.3.2, §10.3.4, §10.3.6) and block size (§10.6.2), within the min and max sizes (§10.4, §10.7) and the ones the ratio transfers
// from the other axis when both sizes are automatic (css-sizing-4 §5.1), with percentages of the containing block (§10.2, §10.5), box-sizing,
// the sizing keywords (css-sizing-3 §3.2, css-sizing-4 §6) and calc-size() (css-values-5 §11), in the logical axes of the box, which is not
// orthogonal to its containing block. The box's own formatting context sizes an SVG root.
class ReplacedGeometry {
public:
    struct ContainingBlock {
        CheckedRef<const RenderBox> renderer;
        // The content box inline size, which percentages of the inline sizes and of the margins resolve against.
        LayoutUnit inlineSize;
        // What percentage block sizes resolve against, through auto block sizes in quirks mode with their margins, borders and padding;
        // none when they behave as auto (CSS 2.2 §10.5).
        std::optional<LayoutUnit> percentageBasis;
        // The border box inline size stretch resolves to: the containing block's less the margins, beside the floats for a block-level box.
        LayoutUnit stretchFitBorderBoxInlineSize;
        // The border box block sizes stretch and -webkit-fill-available resolve to, none when indefinite.
        std::optional<LayoutUnit> stretchBorderBoxBlockSize;
        std::optional<LayoutUnit> fillAvailableBorderBoxBlockSize;
        // The size an image whose content has no natural width or height takes (RenderReplaced::naturalSizeAndPreferredAspectRatio).
        LayoutSize defaultObjectSize;
        // The available block size of a table cell that a percentage block size reaches through auto block sizes, which it does not go
        // below the natural block size of (a render tree quirk, RenderReplaced::computeReplacedLogicalHeightUsingGeneric).
        std::optional<LayoutUnit> tableCellAvailableBlockSize;
        // An out-of-flow box: the padding box inline size of the containing block less the insets when neither is auto, which an
        // automatic inline size without a natural one stretches into (css-position-3 §4.3, RenderReplaced::computeConstrainedLogicalWidth).
        std::optional<LayoutUnit> outOfFlowInsetModifiedInlineSize;
        bool outOfFlowHasBothInlineInsets { false };
    };

    ReplacedGeometry(const RenderReplaced&, const ContainingBlock&, LayoutUnit inlineBorderAndPadding, LayoutUnit blockBorderAndPadding);

    LayoutUnit contentBoxInlineSize() const;
    LayoutUnit contentBoxBlockSize(LayoutUnit contentBoxInlineSize) const;
    // The border box min-content and max-content contributions (css-sizing-3 §5.2), where percentage inline sizes resolve against zero for the
    // min-content one (§5.2.1) and the margins of a stretch() against zero, within the min and max inline sizes.
    std::pair<LayoutUnit, LayoutUnit> intrinsicInlineSizeContributions() const;

private:
    enum class Mode : bool { Layout, IntrinsicContributions };
    ReplacedGeometry(const RenderReplaced&, const ContainingBlock&, LayoutUnit inlineBorderAndPadding, LayoutUnit blockBorderAndPadding, Mode);
    LayoutUnit stretchFunctionMarginsPercentageBasis() const;

    struct NaturalSize {
        // The natural size with the min and max sizes the ratio transfers, and the preferred aspect ratio, empty without one.
        FloatSize size;
        FloatSize ratio;
        bool hasInlineSize { false };
        bool hasBlockSize { false };
    };
    NaturalSize naturalSize() const;
    std::pair<LayoutUnit, LayoutUnit> transferredInlineSizeLimits() const;
    std::pair<LayoutUnit, LayoutUnit> transferredBlockSizeLimits() const;
    std::optional<LayoutUnit> borderBoxBlockSizeForLimit(bool isMinimum) const;
    std::optional<LayoutUnit> borderBoxInlineSizeForLimit(bool isMinimum) const;

    LayoutUnit stretchFitContentBoxInlineSize() const;
    LayoutUnit marginStart() const;
    LayoutUnit marginEnd() const;
    std::pair<LayoutUnit, LayoutUnit> keywordContentInlineSizes() const;
    bool blockSizeIsDefinite() const;
    bool minimumOrMaximumBlockSizeComputesAsNone(bool isMinimum) const;

    template<typename SizeType> LayoutUnit contentBoxInlineSizeFor(const SizeType&) const;
    template<typename SizeType> LayoutUnit contentBoxBlockSizeFor(const SizeType&) const;
    LayoutUnit inlineSizeWithinLimits(LayoutUnit) const;
    LayoutUnit blockSizeWithinLimits(LayoutUnit) const;
    LayoutUnit autoContentBoxInlineSize() const;

    const Style::ComputedStyle& style() const;

    const CheckedRef<const RenderReplaced> m_box;
    const ContainingBlock m_containingBlock;
    const LayoutUnit m_inlineBorderAndPadding;
    const LayoutUnit m_blockBorderAndPadding;
    const Mode m_mode { Mode::Layout };
};

}
}
