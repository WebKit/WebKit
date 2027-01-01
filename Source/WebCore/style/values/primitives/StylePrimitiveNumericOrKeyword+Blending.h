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
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include "StylePrimitiveNumericOrKeyword.h"
#include "StylePrimitiveNumericTypes+Blending.h"

namespace WebCore::Style {

// MARK: - Blending

// Base class shared with the SizeOrKeywordDerived types, which also accept calc-size().
template<PrimitiveNumericOrKeywordDerived StyleType> struct NumericOrKeywordBlending {
    auto canBlend(const StyleType& a, const StyleType& b) -> bool
    {
        if constexpr (StyleType::hasDimensionPercentage) {
            if (a.isDimensionPercentage() && b.isDimensionPercentage())
                return true;
        }
        return a.hasSameType(b);
    }
    auto requiresInterpolationForAccumulativeIteration(const StyleType& a, const StyleType& b) -> bool
    {
        if constexpr (StyleType::hasDimensionPercentage) {
            using Calc = typename StyleType::Calc;
            if (WTF::holdsAlternative<Calc>(a) || WTF::holdsAlternative<Calc>(b))
                return true;
        }
        return !a.hasSameType(b);
    }
    auto blend(const StyleType& a, const StyleType& b, const BlendingContext& context) -> StyleType
    {
        if constexpr (StyleType::tracksQuirkyEm) {
            if (a.isDimension() && b.isDimension() && context.isReplace()) {
                if (!context.progress)
                    return a;
                if (context.progress == 1)
                    return b;
            }
        }

        return a.switchOnUsingNumeric(
            [&]<Numeric T>(const T& from) -> StyleType {
                if (auto to = b.template tryGet<T>())
                    return Style::blend(from, *to, context);
                return context.progress < 0.5 ? a : b;
            },
            [&](const auto&) -> StyleType {
                return context.progress < 0.5 ? a : b;
            }
        );
    }
};

template<PrimitiveNumericOrKeywordDerived StyleType> struct Blending<StyleType> : NumericOrKeywordBlending<StyleType> { };

} // namespace WebCore::Style
