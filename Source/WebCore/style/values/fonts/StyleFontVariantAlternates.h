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

#pragma once

#include <WebCore/StyleCustomIdent.h>
#include <WebCore/StyleValueTypes.h>
#include <wtf/Markable.h>

namespace WebCore::Style {

struct FontVariantAlternatesValues {
    Markable<FunctionNotation<CSSValueID::Stylistic, CustomIdent>> stylistic { };
    std::optional<CSS::Keyword::HistoricalForms> historicalForms { };
    Markable<FunctionNotation<CSSValueID::Styleset, CommaSeparatedFixedVector<CustomIdent>>> styleset { };
    Markable<FunctionNotation<CSSValueID::CharacterVariant, CommaSeparatedFixedVector<CustomIdent>>> characterVariant { };
    Markable<FunctionNotation<CSSValueID::Swash, CustomIdent>> swash { };
    Markable<FunctionNotation<CSSValueID::Ornaments, CustomIdent>> ornaments { };
    Markable<FunctionNotation<CSSValueID::Annotation, CustomIdent>> annotation { };

    bool isEmpty() const
    {
        return !stylistic
            && !historicalForms
            && !styleset
            && !characterVariant
            && !swash
            && !ornaments
            && !annotation;
    }

    bool operator==(const FontVariantAlternatesValues&) const = default;
};

template<size_t I> const auto& get(const FontVariantAlternatesValues& values LIFETIME_BOUND)
{
    if constexpr (!I)
        return values.stylistic;
    else if constexpr (I == 1)
        return values.historicalForms;
    else if constexpr (I == 2)
        return values.styleset;
    else if constexpr (I == 3)
        return values.characterVariant;
    else if constexpr (I == 4)
        return values.swash;
    else if constexpr (I == 5)
        return values.ornaments;
    else if constexpr (I == 6)
        return values.annotation;
}

} // namespace WebCore::Style

namespace WTF {

template<>
struct MarkableTraits<WebCore::Style::FontVariantAlternatesValues> {
    static bool isEmptyValue(const WebCore::Style::FontVariantAlternatesValues& value) { return value.isEmpty(); }
    static WebCore::Style::FontVariantAlternatesValues emptyValue() { return { }; }
};

} // namespace WTF

namespace WebCore::Style {

// <'font-variant-alternates'> = normal | [ stylistic(<feature-value-name>) || historical-forms || styleset(<feature-value-name>#) || character-variant(<feature-value-name>#) || swash(<feature-value-name>) || ornaments(<feature-value-name>) || annotation(<feature-value-name>) ]
// https://drafts.csswg.org/css-fonts-4/#propdef-font-variant-alternates
struct FontVariantAlternates : ValueOrKeyword<FontVariantAlternatesValues, CSS::Keyword::Normal> {
    using Base::Base;

    FontVariantAlternates(CSS::Keyword::HistoricalForms keyword)
        : Base { FontVariantAlternatesValues { .historicalForms = keyword } }
    {
    }

    bool isNormal() const { return isKeyword(); }
    const FontVariantAlternatesValues& values() const LIFETIME_BOUND { return *m_value; }
};

void add(Hasher&, const FontVariantAlternates&);

// MARK: - Conversion

template<> struct CSSValueConversion<FontVariantAlternates> { auto operator()(BuilderState&, const CSSValue&) -> FontVariantAlternates; };

} // namespace WebCore::Style

DEFINE_SPACE_SEPARATED_TUPLE_LIKE_CONFORMANCE(WebCore::Style::FontVariantAlternatesValues, 7)
DEFINE_VARIANT_LIKE_CONFORMANCE(WebCore::Style::FontVariantAlternates)
