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

#include <WebCore/CSSValueAggregates.h>
#include <WebCore/CSSValueKeywords.h>
#include <WebCore/LayoutUnit.h>

namespace WebCore {

// The used value of a margin property: a length or auto.
// LayoutUnit::min() is the Markable empty value, and a margin can saturate to it, so use std::optional storage.
struct UsedMarginEdge : ValueOrKeyword<LayoutUnit, CSS::Keyword::Auto, ValueOrKeywordForcesStdOptional> {
    constexpr UsedMarginEdge(CSS::Keyword::Auto keyword)
        : Base(keyword)
    {
    }

    constexpr UsedMarginEdge(LayoutUnit value)
        : Base(WTF::move(value))
    {
    }

    constexpr bool isAuto() const { return isKeyword(); }

    LayoutUnit value() const
    {
        ASSERT(!isAuto());
        return *m_value;
    }

    LayoutUnit valueOrZero() const { return m_value.value_or(0_lu); }
};

} // namespace WebCore
