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
#include "StyleFontWeight.h"

#include "CSSKeywordValue.h"
#include "CSSPropertyParserConsumer+Font.h"
#include "FontCascadeDescription.h"
#include "StyleBuilderChecking.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StylePrimitiveNumericTypes+Blending.h"
#include "StylePrimitiveNumericTypes+CSSValueConversion.h"
#include "SystemFontDatabase.h"

namespace WebCore::Style {

FontWeight FontWeight::bolder() const
{
    if (m_platform < FontSelectionValue(350))
        return FontSelectionValue(400);
    if (m_platform < FontSelectionValue(550))
        return FontSelectionValue(700);
    if (m_platform < FontSelectionValue(900))
        return FontSelectionValue(900);
    return *this;
}

FontWeight FontWeight::lighter() const
{
    if (m_platform < FontSelectionValue(100))
        return *this;
    if (m_platform < FontSelectionValue(550))
        return FontSelectionValue(100);
    if (m_platform < FontSelectionValue(750))
        return FontSelectionValue(400);
    return FontSelectionValue(700);
}

// MARK: - Conversion

auto CSSValueConversion<FontWeight>::operator()(BuilderState& state, const CSSValue& value) -> FontWeight
{
    if (auto* keywordValue = dynamicDowncast<CSSKeywordValue>(value)) {
        switch (auto valueID = keywordValue->valueID(); valueID) {
        case CSSValueID::Invalid:
        case CSSValueID::Normal:
            return CSS::Keyword::Normal { };
        case CSSValueID::Bold:
            return CSS::Keyword::Bold { };
        case CSSValueID::Bolder:
            return state.parentStyle().fontDescription().weight().bolder();
        case CSSValueID::Lighter:
            return state.parentStyle().fontDescription().weight().lighter();
        default:
            if (CSSPropertyParserHelpers::isSystemFontShorthand(valueID))
                return SystemFontDatabase::singleton().systemFontShorthandWeight(CSSPropertyParserHelpers::lowerFontShorthand(valueID));

            state.setCurrentPropertyInvalidAtComputedValueTime();
            return CSS::Keyword::Normal { };
        }
    }

    return toStyleFromCSSValue<FontWeight::Number>(state, value);
}

// MARK: Blending

auto Blending<FontWeight>::blend(const FontWeight& a, const FontWeight& b, const BlendingContext& context) -> FontWeight
{
    return Style::blend(a.number(), b.number(), context);
}

} // namespace WebCore::Style
