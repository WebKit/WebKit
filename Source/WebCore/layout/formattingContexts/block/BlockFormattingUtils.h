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

#include <WebCore/FormattingConstraints.h>
#include <WebCore/LayoutUnit.h>
#include <WebCore/WritingMode.h>
#include <optional>

namespace WebCore {

class RenderBox;

namespace Style {
class ComputedStyle;
struct PreferredSize;
}

namespace Layout {

class BoxGeometry;
struct ConstraintsForBlockContent;

class BlockFormattingUtils {
public:
    struct InlineSizeAndMargins {
        LayoutUnit borderBoxInlineSize;
        LayoutUnit marginStart;
        LayoutUnit marginEnd;
    };
    // CSS 2.2 §10.3.3 (block-level, non-replaced elements in normal flow) with min/max-width (§10.4) and the ones a preferred aspect ratio transfers from min/max-height, or the inline size the ratio gives a definite block size. Needs the intrinsic inline sizes when inlineSizeUsesIntrinsicSizing(), and for the automatic minimum inline size when isInlineAxisRatioDependent().
    static InlineSizeAndMargins inlineSizeAndMargins(const RenderBox&, const BoxGeometry&, const ConstraintsForBlockContent&, const Style::ComputedStyle& containingBlockStyle, std::optional<IntrinsicWidthConstraints> intrinsicInlineSizes);
    static bool inlineSizeUsesIntrinsicSizing(const RenderBox&, const Style::ComputedStyle& containingBlockStyle);
    static bool isAlignedByJustifySelf(const RenderBox&, const Style::ComputedStyle& containingBlockStyle);
    static LayoutUnit justifySelfOffset(const RenderBox&, const BoxGeometry&, LayoutUnit containingBlockInlineSize, const Style::ComputedStyle& containingBlockStyle);
    static std::optional<LayoutUnit> emptyContentBlockSize(const RenderBox&);
    // The outer min-content and max-content contributions of a box (css-sizing-3 §5.2) from its intrinsic inline sizes and the border and padding of the geometry, where percentages are cyclic (§5.2.1).
    static IntrinsicWidthConstraints intrinsicInlineSizeContributions(const RenderBox&, IntrinsicWidthConstraints intrinsicInlineSizes, const BoxGeometry&, WritingMode);
    // CSS 2.2 §10.6.3 (block-level, non-replaced elements in normal flow) with min/max-height (§10.7), or the block size a preferred aspect ratio gives the inline size. The geometry has the border, padding and inline size. Without the max-content block size, before the content is laid out, min-content, max-content, fit-content, intrinsic and min-intrinsic minimum and maximum block sizes and the automatic minimum of an aspect ratio do not apply.
    enum class ApplyMinimumAndMaximumBlockSizes : bool { No, Yes };
    static LayoutUnit borderBoxBlockSize(const RenderBox&, const BoxGeometry&, std::optional<LayoutUnit> maxContentBlockSize, const ConstraintsForBlockContent&, WritingMode, ApplyMinimumAndMaximumBlockSizes = ApplyMinimumAndMaximumBlockSizes::Yes);
    static bool blockSizeBehavesAsAuto(const Style::PreferredSize& blockSize, const ConstraintsForBlockContent&);
    static bool isBlockAxisRatioDependent(const RenderBox&, const ConstraintsForBlockContent&, WritingMode);
    static bool isInlineAxisRatioDependent(const RenderBox&, const ConstraintsForBlockContent&, WritingMode);
    static std::optional<LayoutUnit> definiteContentBoxBlockSize(const RenderBox&, const BoxGeometry&, const ConstraintsForBlockContent&, WritingMode);
    static LayoutUnit fillAvailableBlockSizeForContent(const RenderBox&, const BoxGeometry&, std::optional<LayoutUnit> contentBoxBlockSize, const ConstraintsForBlockContent&, WritingMode);

private:
    static std::optional<LayoutUnit> stretchFitBorderBoxBlockSize(const BoxGeometry&, const ConstraintsForBlockContent&);
};

}
}
