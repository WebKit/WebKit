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
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "StyleTextAutospace.h"

#include "CSSKeywordValue.h"
#include "Font.h"
#include "StyleBuilderChecking.h"

namespace WebCore::Style {

bool TextAutospace::shouldApplySpacing(TextSpacing::CharacterClass firstCharacterClass, TextSpacing::CharacterClass secondCharacterClass) const
{
    using enum TextSpacing::CharacterClass;
    constexpr uint8_t ideographAlphaMask = std::to_underlying(Ideograph) | std::to_underlying(NonIdeographLetter);
    constexpr uint8_t ideographNumericMask = std::to_underlying(Ideograph) | std::to_underlying(NonIdeographNumeral);

    uint8_t characterClassesMask = std::to_underlying(firstCharacterClass) | std::to_underlying(secondCharacterClass);
    if (hasIdeographAlpha() && characterClassesMask == ideographAlphaMask)
        return true;
    if (hasIdeographNumeric() && characterClassesMask == ideographNumericMask)
        return true;
    return false;
}

bool TextAutospace::shouldApplySpacing(char32_t firstCharacter, char32_t secondCharacter) const
{
    return shouldApplySpacing(TextSpacing::characterClass(firstCharacter), TextSpacing::characterClass(secondCharacter));
}

float TextAutospace::textAutospaceSize(const Font& font)
{
    // https://www.w3.org/TR/css-text-4/#text-autospace-property
    // The amount of space introduced by these keywords is 1/8 of the CJK advance measure, i.e 0.125ic.
    return 0.125 * font.fontMetrics().ideogramWidth().value_or(font.platformData().size());
}

// MARK: - Conversion

auto CSSValueConversion<TextAutospace>::operator()(BuilderState& state, const CSSValue& value) -> TextAutospace
{
    if (auto* keywordValue = dynamicDowncast<CSSKeywordValue>(value)) {
        switch (keywordValue->valueID()) {
        case CSSValueID::Normal:
            return CSS::Keyword::Normal { };
        case CSSValueID::Auto:
            return CSS::Keyword::Auto { };
        case CSSValueID::NoAutospace:
            return CSS::Keyword::NoAutospace { };
        default:
            state.setCurrentPropertyInvalidAtComputedValueTime();
            return CSS::Keyword::NoAutospace { };
        }
    }

    auto list = requiredListDowncast<CSSValueList, CSSKeywordValue>(state, value);
    if (!list)
        return CSS::Keyword::NoAutospace { };

    TextAutospace::Options options;
    for (auto& item : *list) {
        switch (item.valueID()) {
        case CSSValueID::IdeographAlpha:
            options.add(TextAutospace::Type::IdeographAlpha);
            break;
        case CSSValueID::IdeographNumeric:
            options.add(TextAutospace::Type::IdeographNumeric);
            break;
        case CSSValueID::Insert:
            options.add(TextAutospace::Type::Insert);
            break;
        default:
            state.setCurrentPropertyInvalidAtComputedValueTime();
            return CSS::Keyword::NoAutospace { };
        }
    }

    return TextAutospace { options };
}

} // namespace WebCore::Style
