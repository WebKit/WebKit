/*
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "StyleGridTrackBreadth.h"

#include "CSSGridTrackBreadth.h"
#include "StylePrimitiveNumericTypes+Conversions.h"

namespace WebCore::Style {

// MARK: - Conversion

auto ToCSS<GridTrackBreadth>::operator()(const GridTrackBreadth& value, const Style::ComputedStyle& style) -> CSS::GridTrackBreadth
{
    return value.switchOnUsingNumeric(
        [&](const GridTrackBreadth::LengthPercentage& lengthPercentage) -> CSS::GridTrackBreadth {
            return toCSS(lengthPercentage, style);
        },
        [&](const GridTrackBreadth::Flex& flex) -> CSS::GridTrackBreadth {
            return toCSS(flex, style);
        },
        [&](const CSS::Keyword::MinContent& keyword) -> CSS::GridTrackBreadth {
            return keyword;
        },
        [&](const CSS::Keyword::MaxContent& keyword) -> CSS::GridTrackBreadth {
            return keyword;
        },
        [&](const CSS::Keyword::Auto& keyword) -> CSS::GridTrackBreadth {
            return keyword;
        }
    );
}

auto ToStyle<CSS::GridTrackBreadth>::operator()(const CSS::GridTrackBreadth& value, const BuilderState& state) -> GridTrackBreadth
{
    return WTF::switchOn(value,
        [&](const CSS::LengthPercentage<CSS::Nonnegative>& lengthPercentage) -> GridTrackBreadth {
            return toStyle(lengthPercentage, state);
        },
        [&](const CSS::Flex<CSS::Nonnegative>& flex) -> GridTrackBreadth {
            return toStyle(flex, state);
        },
        [&](const CSS::Keyword::MinContent& keyword) -> GridTrackBreadth {
            return keyword;
        },
        [&](const CSS::Keyword::MaxContent& keyword) -> GridTrackBreadth {
            return keyword;
        },
        [&](const CSS::Keyword::Auto& keyword) -> GridTrackBreadth {
            return keyword;
        }
    );
}

} // namespace WebCore::Style
