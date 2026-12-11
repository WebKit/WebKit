/*
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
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

#pragma once

#include "CSSFreeformGradient.h"
#include "StyleColor.h"
#include "StyleGradient.h"
#include "StylePosition.h"

namespace WebCore {

class FreeformGradient;

namespace Style {

// https://github.com/w3c/csswg-drafts/pull/14655

// <freeform-color-stop> = <color> <position> [ / <number> ]?
struct FreeformGradientColorStop {
    Color color;
    Position position;
    std::optional<Number<>> weight;

    bool operator==(const FreeformGradientColorStop&) const = default;
};

template<size_t I> const auto& get(const FreeformGradientColorStop& value LIFETIME_BOUND)
{
    if constexpr (!I)
        return value.color;
    else if constexpr (I == 1)
        return value.position;
    else if constexpr (I == 2)
        return value.weight;
}

DEFINE_TYPE_MAPPING(CSS::FreeformGradientColorStop, FreeformGradientColorStop)

using FreeformGradientColorStops = CommaSeparatedVector<FreeformGradientColorStop>;

// freeform-gradient( <color-interpolation-method>? , <freeform-color-stop># )
struct FreeformGradient {
    GradientColorInterpolationMethod colorInterpolationMethod;
    FreeformGradientColorStops stops;

    bool operator==(const FreeformGradient&) const = default;
};

template<size_t I> const auto& get(const FreeformGradient& value LIFETIME_BOUND)
{
    if constexpr (!I)
        return value.colorInterpolationMethod;
    else if constexpr (I == 1)
        return value.stops;
}

DEFINE_TYPE_MAPPING(CSS::FreeformGradient, FreeformGradient)

bool containsCurrentColor(const FreeformGradient&);

Ref<WebCore::FreeformGradient> createPlatformFreeformGradient(const FreeformGradient&, FloatSize, const ComputedStyle&);

} // namespace Style
} // namespace WebCore

DEFINE_TUPLE_LIKE_CONFORMANCE(WebCore::Style::FreeformGradientColorStop, 3)
DEFINE_TUPLE_LIKE_CONFORMANCE(WebCore::Style::FreeformGradient, 2)
