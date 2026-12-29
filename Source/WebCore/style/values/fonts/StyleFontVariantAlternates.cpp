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
#include "StyleFontVariantAlternates.h"

#include "CSSFunctionValue.h"
#include "CSSKeywordValue.h"
#include "CSSPropertyParserConsumer+Font.h"
#include "CSSValueList.h"
#include "StyleBuilderChecking.h"
#include "StyleValueTypes+CSSValueConversion.h"

namespace WebCore::Style {

// MARK: - Conversion

auto CSSValueConversion<FontVariantAlternates>::operator()(BuilderState& state, const CSSValue& value) -> FontVariantAlternates
{
    auto processSingleItemFunction = [&]<CSSValueID C>(const CSSFunctionValue& function, Markable<FunctionNotation<C, CustomIdent>>& functionToSet) -> bool {
        if (function.size() != 1) {
            state.setCurrentPropertyInvalidAtComputedValueTime();
            return false;
        }
        auto customIdent = toStyleFromCSSValue<CustomIdent>(state, protect(function[0]));
        if (customIdent.value.isNull())
            return false;
        functionToSet = FunctionNotation<C, CustomIdent> { WTF::move(customIdent) };
        return true;
    };

    auto processListFunction = [&]<CSSValueID C>(const CSSFunctionValue& function, Markable<FunctionNotation<C, CommaSeparatedFixedVector<CustomIdent>>>& functionToSet) -> bool {
        if (!function.size()) {
            state.setCurrentPropertyInvalidAtComputedValueTime();
            return false;
        }
        auto customIdents = function.size() == 1
            ? toStyleFromCSSValue<CommaSeparatedFixedVector<CustomIdent>>(state, protect(function[0]))
            : CommaSeparatedFixedVector<CustomIdent>::map(function, [&](const CSSValue& argument) {
                return toStyleFromCSSValue<CustomIdent>(state, argument);
            });
        if (customIdents.containsIf([](const auto& customIdent) { return customIdent.value.isNull(); }))
            return false;
        functionToSet = FunctionNotation<C, CommaSeparatedFixedVector<CustomIdent>> { WTF::move(customIdents) };
        return true;
    };

    if (RefPtr keywordValue = dynamicDowncast<CSSKeywordValue>(value)) {
        switch (keywordValue->valueID()) {
        case CSSValueID::Normal:
            return CSS::Keyword::Normal { };
        case CSSValueID::HistoricalForms:
            return CSS::Keyword::HistoricalForms { };
        default:
            state.setCurrentPropertyInvalidAtComputedValueTime();
            return CSS::Keyword::Normal { };
        }
    }

    RefPtr list = requiredDowncast<CSSValueList>(state, value);
    if (!list)
        return CSS::Keyword::Normal { };

    FontVariantAlternatesValues result;

    for (Ref item : *list) {
        if (RefPtr keywordValue = dynamicDowncast<CSSKeywordValue>(item)) {
            switch (keywordValue->valueID()) {
            case CSSValueID::HistoricalForms:
                result.historicalForms = CSS::Keyword::HistoricalForms { };
                break;
            default:
                state.setCurrentPropertyInvalidAtComputedValueTime();
                return CSS::Keyword::Normal { };
            }
        } else if (RefPtr function = dynamicDowncast<CSSFunctionValue>(item)) {
            switch (function->name()) {
            case CSSValueID::Swash:
                if (!processSingleItemFunction(*function, result.swash))
                    return CSS::Keyword::Normal { };
                break;
            case CSSValueID::Stylistic:
                if (!processSingleItemFunction(*function, result.stylistic))
                    return CSS::Keyword::Normal { };
                break;
            case CSSValueID::Styleset:
                if (!processListFunction(*function, result.styleset))
                    return CSS::Keyword::Normal { };
                break;
            case CSSValueID::CharacterVariant:
                if (!processListFunction(*function, result.characterVariant))
                    return CSS::Keyword::Normal { };
                break;
            case CSSValueID::Ornaments:
                if (!processSingleItemFunction(*function, result.ornaments))
                    return CSS::Keyword::Normal { };
                break;
            case CSSValueID::Annotation:
                if (!processSingleItemFunction(*function, result.annotation))
                    return CSS::Keyword::Normal { };
                break;
            default:
                state.setCurrentPropertyInvalidAtComputedValueTime();
                return CSS::Keyword::Normal { };
            }
        } else {
            state.setCurrentPropertyInvalidAtComputedValueTime();
            return CSS::Keyword::Normal { };
        }
    }

    return FontVariantAlternates { WTF::move(result) };
}

// MARK: - Hashing

void add(Hasher& hasher, const FontVariantAlternates& alternates)
{
    add(hasher, !alternates.isNormal());
    if (!alternates.isNormal())
        add(hasher, alternates.values());
}

} // namespace WebCore::Style
