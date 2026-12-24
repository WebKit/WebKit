/*
 * Copyright (C) 2025 Samuel Weinig <sam@webkit.org>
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/StylePrimitiveNumeric.h>

namespace WebCore::Style {

// <'baseline-shift'> = <length-percentage> | sub | super | top | center | bottom
// https://drafts.csswg.org/css-inline-3/#baseline-shift-property
// NOTE: The legacy SVG keyword `baseline` is still accepted by the property, but computes to `0`, which is also the initial value.
struct BaselineShift {
    using LengthPercentage = Style::LengthPercentage<>;

    BaselineShift(CSS::Keyword::Sub keyword)
        : m_value { keyword }
    {
    }

    BaselineShift(CSS::Keyword::Super keyword)
        : m_value { keyword }
    {
    }

    BaselineShift(CSS::Keyword::Top keyword)
        : m_value { keyword }
    {
    }

    BaselineShift(CSS::Keyword::Center keyword)
        : m_value { keyword }
    {
    }

    BaselineShift(CSS::Keyword::Bottom keyword)
        : m_value { keyword }
    {
    }

    BaselineShift(CSS::ValueLiteral<CSS::LengthUnit::Px> literal)
        : m_value { LengthPercentage { literal } }
    {
    }

    BaselineShift(LengthPercentage&& value)
        : m_value { WTF::move(value) }
    {
    }

    // Whether the shift is known to be zero. calc() isn't, even if it ends up being zero.
    bool isZero() const { return isLengthPercentage() && std::get<LengthPercentage>(m_value).isKnownZero(); }
    bool isSub() const { return WTF::holdsAlternative<CSS::Keyword::Sub>(m_value); }
    bool isSuper() const { return WTF::holdsAlternative<CSS::Keyword::Super>(m_value); }
    bool isTop() const { return WTF::holdsAlternative<CSS::Keyword::Top>(m_value); }
    bool isCenter() const { return WTF::holdsAlternative<CSS::Keyword::Center>(m_value); }
    bool isBottom() const { return WTF::holdsAlternative<CSS::Keyword::Bottom>(m_value); }
    bool isLengthPercentage() const { return WTF::holdsAlternative<LengthPercentage>(m_value); }
    std::optional<LengthPercentage> tryLengthPercentage() const { return isLengthPercentage() ? std::make_optional(std::get<LengthPercentage>(m_value)) : std::nullopt; }

    template<typename... F> decltype(auto) switchOn(NOESCAPE F&&... f) const
    {
        return WTF::switchOn(m_value, std::forward<F>(f)...);
    }

    bool operator==(const BaselineShift&) const = default;

private:
    friend struct Blending<BaselineShift>;

    Variant<CSS::Keyword::Sub, CSS::Keyword::Super, CSS::Keyword::Top, CSS::Keyword::Center, CSS::Keyword::Bottom, LengthPercentage> m_value;
};

// MARK: - Conversion

template<> struct CSSValueConversion<BaselineShift> {
    auto operator()(BuilderState&, const CSSValue&) -> BaselineShift;
};

// MARK: - Blending

template<> struct Blending<BaselineShift> {
    NODELETE bool canBlend(const BaselineShift&, const BaselineShift&);
    auto requiresInterpolationForAccumulativeIteration(const BaselineShift&, const BaselineShift&) -> bool;
    auto blend(const BaselineShift&, const BaselineShift&, const BlendingContext&) -> BaselineShift;
};

} // namespace WebCore::Style

DEFINE_VARIANT_LIKE_CONFORMANCE(WebCore::Style::BaselineShift)
