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

#include <WebCore/LayoutUnit.h>
#include <algorithm>

namespace WebCore {
namespace Layout {

// Block-axis margins that no content, border or padding separates. "When two or more margins collapse, the resulting margin width is the
// maximum of the collapsing margins' widths. In the case of negative margins, the maximum of the absolute values of the negative adjoining
// margins is deducted from the maximum of the positive adjoining margins." (CSS 2.2 §8.3.1)
struct AdjoiningMargins {
    void add(LayoutUnit margin)
    {
        if (margin > 0)
            positive = std::max(positive, margin);
        else
            negative = std::max(negative, -margin);
    }
    void add(const AdjoiningMargins& margins)
    {
        positive = std::max(positive, margins.positive);
        negative = std::max(negative, margins.negative);
    }
    LayoutUnit collapsedValue() const { return positive - negative; }

    LayoutUnit positive;
    LayoutUnit negative;
};

}
}
