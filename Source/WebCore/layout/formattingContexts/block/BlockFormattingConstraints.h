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

#include "FormattingConstraints.h"
#include <optional>

namespace WebCore {
namespace Layout {

struct ConstraintsForBlockContent : public ConstraintsForInFlowContent {
    // "If the ancestor element percentages resolve against does not have a block-start border or padding and is not an independent formatting context, treat the element's block-start margin as zero" for a stretch block size, "the same for the block-end margin" (css-sizing-3 §4.2).
    struct StretchFitZeroMargins {
        bool blockStart { false };
        bool blockEnd { false };
    };

    ConstraintsForBlockContent(const ConstraintsForInFlowContent&, std::optional<LayoutUnit> contentBoxBlockSize, std::optional<LayoutUnit> contentBoxBlockSizeForPercentages, LayoutUnit fillAvailableBlockSize, StretchFitZeroMargins);

private:
    // Read only through BlockFormattingUtils and BlockQuirks, so that each computation gets the block size it needs.
    friend class BlockFormattingUtils;
    friend class BlockQuirks;

    // The content box block size, when it is definite.
    std::optional<LayoutUnit> contentBoxBlockSize() const { return m_contentBoxBlockSize; }
    // What the percentage block sizes in the content resolve against. In quirks mode it can be known when contentBoxBlockSize() is not.
    std::optional<LayoutUnit> contentBoxBlockSizeForPercentages() const { return m_contentBoxBlockSizeForPercentages; }
    // What the legacy -webkit-fill-available block sizes in the content resolve against, also where the content box block size is not definite.
    LayoutUnit fillAvailableBlockSize() const { return m_fillAvailableBlockSize; }
    StretchFitZeroMargins stretchFitZeroMargins() const { return m_stretchFitZeroMargins; }

    std::optional<LayoutUnit> m_contentBoxBlockSize;
    std::optional<LayoutUnit> m_contentBoxBlockSizeForPercentages;
    LayoutUnit m_fillAvailableBlockSize;
    StretchFitZeroMargins m_stretchFitZeroMargins;
};

inline ConstraintsForBlockContent::ConstraintsForBlockContent(const ConstraintsForInFlowContent& genericConstraints, std::optional<LayoutUnit> contentBoxBlockSize, std::optional<LayoutUnit> contentBoxBlockSizeForPercentages, LayoutUnit fillAvailableBlockSize, StretchFitZeroMargins stretchFitZeroMargins)
    : ConstraintsForInFlowContent(genericConstraints)
    , m_contentBoxBlockSize(contentBoxBlockSize)
    , m_contentBoxBlockSizeForPercentages(contentBoxBlockSizeForPercentages)
    , m_fillAvailableBlockSize(fillAvailableBlockSize)
    , m_stretchFitZeroMargins(stretchFitZeroMargins)
{
}

}
}
