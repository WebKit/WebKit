/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
 * Copyright (C) 2025 Samuel Weinig <sam@webkit.org>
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

#include "InlineFormattingContext.h"
#include "InlineFormattingUtils.h"

namespace WebCore::Layout {

class LineBoxVerticalAligner {
public:
    NODELETE LineBoxVerticalAligner(const InlineFormattingContext&);
    InlineLayoutUnit computeLogicalHeightAndAlign(LineBox&, bool hasContentfulInlineContent) const;

private:
    InlineLayoutUnit simplifiedVerticalAlignment(LineBox&, bool hasContentfulInlineContent) const;

    struct LineBoxAlignmentContent {
        InlineLayoutUnit height() const { return std::max({ nonLineBoxRelativeAlignedMaximumHeight, lineBoxRelativeAlignedMaximumHeight.top.value_or(0.f), lineBoxRelativeAlignedMaximumHeight.center.value_or(0.f), lineBoxRelativeAlignedMaximumHeight.bottom.value_or(0.f) }); }

        InlineLayoutUnit nonLineBoxRelativeAlignedMaximumHeight { 0 };
        struct LineBoxRelativeAlignedMaximumHeight {
            std::optional<InlineLayoutUnit> top { };
            std::optional<InlineLayoutUnit> center { };
            std::optional<InlineLayoutUnit> bottom { };
        };
        LineBoxRelativeAlignedMaximumHeight lineBoxRelativeAlignedMaximumHeight { };
        bool hasTextEmphasis { false };
    };
    LineBoxAlignmentContent computeLineBoxLogicalHeight(LineBox&) const;
    void computeRootInlineBoxVerticalPosition(LineBox&, const LineBoxAlignmentContent&) const;
    void alignInlineLevelBoxes(LineBox&, InlineLayoutUnit lineBoxLogicalHeight) const;
    InlineLayoutUnit adjustForAnnotationIfNeeded(LineBox&, InlineLayoutUnit lineBoxHeight) const;
    std::optional<InlineLevelBox::AscentAndDescent> layoutBoundsForInlineBoxSubtree(const LineBox&, size_t inlineBoxIndex) const;
    enum class IsInlineLevelBoxAlignment : bool { No, Yes };
    InlineLayoutUnit topOffsetFromParentBaseline(const LineBox&, const InlineLevelBox&, const InlineLevelBox& parentInlineBox, IsInlineLevelBoxAlignment = IsInlineLevelBoxAlignment::No) const;
    AlignmentBaseline usedAlignmentBaseline(const InlineLevelBox&) const;
    bool isAlignedToParentBaseline(const InlineLevelBox&) const;
    InlineLayoutUnit parentAlignmentOffset(const LineBox&, AlignmentBaseline, const InlineLevelBox& parentInlineBox) const;
    InlineLayoutUnit childAlignmentOffset(const LineBox&, AlignmentBaseline, const InlineLevelBox&, IsInlineLevelBoxAlignment) const;

    const InlineFormattingUtils& formattingUtils() const LIFETIME_BOUND { return formattingContext().formattingUtils(); }
    const InlineFormattingContext& formattingContext() const LIFETIME_BOUND { return m_inlineFormattingContext; }
    const ElementBox& rootBox() const { return formattingContext().root(); }
    const InlineLayoutState& layoutState() const LIFETIME_BOUND { return formattingContext().layoutState(); }

private:
    const InlineFormattingContext& m_inlineFormattingContext;
};

}
