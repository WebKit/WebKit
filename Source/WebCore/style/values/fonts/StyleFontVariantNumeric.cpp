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
#include "StyleFontVariantNumeric.h"

#include "CSSKeywordValue.h"
#include "CSSPropertyParserConsumer+Font.h"
#include "StyleBuilderChecking.h"

namespace WebCore::Style {

// MARK: - Conversion

auto CSSValueConversion<FontVariantNumeric>::operator()(BuilderState& state, const CSSValue& value) -> FontVariantNumeric
{
    if (auto* keywordValue = dynamicDowncast<CSSKeywordValue>(value)) {
        switch (keywordValue->valueID()) {
        case CSSValueID::Normal:
            return CSS::Keyword::Normal { };
        default:
            state.setCurrentPropertyInvalidAtComputedValueTime();
            return CSS::Keyword::Normal { };
        }
    }

    auto list = requiredListDowncast<CSSValueList, CSSKeywordValue>(state, value);
    if (!list)
        return CSS::Keyword::Normal { };

    auto figure = FontVariantNumeric::Figure::Normal;
    auto spacing = FontVariantNumeric::Spacing::Normal;
    auto fraction = FontVariantNumeric::Fraction::Normal;
    auto ordinal = FontVariantNumeric::Ordinal::Normal;
    auto slashedZero = FontVariantNumeric::SlashedZero::Normal;

    for (auto& item : *list) {
        switch (item.valueID()) {
        case CSSValueID::LiningNums:
            figure = FontVariantNumeric::Figure::LiningNumbers;
            break;
        case CSSValueID::OldstyleNums:
            figure = FontVariantNumeric::Figure::OldStyleNumbers;
            break;
        case CSSValueID::ProportionalNums:
            spacing = FontVariantNumeric::Spacing::ProportionalNumbers;
            break;
        case CSSValueID::TabularNums:
            spacing = FontVariantNumeric::Spacing::TabularNumbers;
            break;
        case CSSValueID::DiagonalFractions:
            fraction = FontVariantNumeric::Fraction::DiagonalFractions;
            break;
        case CSSValueID::StackedFractions:
            fraction = FontVariantNumeric::Fraction::StackedFractions;
            break;
        case CSSValueID::Ordinal:
            ordinal = FontVariantNumeric::Ordinal::Yes;
            break;
        case CSSValueID::SlashedZero:
            slashedZero = FontVariantNumeric::SlashedZero::Yes;
            break;
        default:
            state.setCurrentPropertyInvalidAtComputedValueTime();
            return CSS::Keyword::Normal { };
        }
    }

    return FontVariantNumeric { figure, spacing, fraction, ordinal, slashedZero };
}

} // namespace WebCore::Style
