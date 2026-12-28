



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

#include <WebCore/StyleValueTypes.h>
#include <wtf/Markable.h>

namespace WebCore::Style {

struct FontVariantEastAsianValues {
    enum class Variant : uint8_t { Normal, Jis78, Jis83, Jis90, Jis04, Simplified, Traditional };
    enum class Width : uint8_t { Normal, Full, Proportional };
    enum class Ruby : bool { Normal, Yes };

    Variant variant : 3 { Variant::Normal };
    Width width : 2 { Width::Normal };
    Ruby ruby : 1 { Ruby::Normal };

    constexpr bool isEmpty() const
    {
        return variant == Variant::Normal
            && width == Width::Normal
            && ruby == Ruby::Normal;
    }

    constexpr bool operator==(const FontVariantEastAsianValues&) const = default;
};

template<size_t I> constexpr auto get(const FontVariantEastAsianValues& values)
{
    if constexpr (!I) {
        using Result = std::optional<Variant<CSS::Keyword::Jis78, CSS::Keyword::Jis83, CSS::Keyword::Jis90, CSS::Keyword::Jis04, CSS::Keyword::Simplified, CSS::Keyword::Traditional>>;
        switch (values.variant) {
        case FontVariantEastAsianValues::Variant::Normal:       return Result { };
        case FontVariantEastAsianValues::Variant::Jis78:        return Result { CSS::Keyword::Jis78 { } };
        case FontVariantEastAsianValues::Variant::Jis83:        return Result { CSS::Keyword::Jis83 { } };
        case FontVariantEastAsianValues::Variant::Jis90:        return Result { CSS::Keyword::Jis90 { } };
        case FontVariantEastAsianValues::Variant::Jis04:        return Result { CSS::Keyword::Jis04 { } };
        case FontVariantEastAsianValues::Variant::Simplified:   return Result { CSS::Keyword::Simplified { } };
        case FontVariantEastAsianValues::Variant::Traditional:  return Result { CSS::Keyword::Traditional { } };
        }
        RELEASE_ASSERT_NOT_REACHED();
    } else if constexpr (I == 1) {
        using Result = std::optional<Variant<CSS::Keyword::FullWidth, CSS::Keyword::ProportionalWidth>>;
        switch (values.width) {
        case FontVariantEastAsianValues::Width::Normal:         return Result { };
        case FontVariantEastAsianValues::Width::Full:           return Result { CSS::Keyword::FullWidth { } };
        case FontVariantEastAsianValues::Width::Proportional:   return Result { CSS::Keyword::ProportionalWidth { } };
        }
        RELEASE_ASSERT_NOT_REACHED();
    } else if constexpr (I == 2) {
        using Result = std::optional<CSS::Keyword::Ruby>;
        switch (values.ruby) {
        case FontVariantEastAsianValues::Ruby::Normal:          return Result { };
        case FontVariantEastAsianValues::Ruby::Yes:             return Result { CSS::Keyword::Ruby { } };
        }
        RELEASE_ASSERT_NOT_REACHED();
    }
}

} // namespace WebCore::Style

namespace WTF {

template<>
struct MarkableTraits<WebCore::Style::FontVariantEastAsianValues> {
    static constexpr bool isEmptyValue(const WebCore::Style::FontVariantEastAsianValues& value) { return value.isEmpty(); }
    static constexpr WebCore::Style::FontVariantEastAsianValues emptyValue() { return WebCore::Style::FontVariantEastAsianValues { }; }
};

} // namespace WTF

namespace WebCore::Style {

// <'font-variant-east-asian'> = normal | [ <east-asian-variant-values> || <east-asian-width-values> || ruby ]
// https://drafts.csswg.org/css-fonts-4/#propdef-font-variant-east-asian
struct FontVariantEastAsian : ValueOrKeyword<FontVariantEastAsianValues, CSS::Keyword::Normal> {
    using Base::Base;

    constexpr bool isNormal() const { return isKeyword(); }
};

// MARK: - Conversion

template<> struct CSSValueConversion<FontVariantEastAsian> { NODELETE FontVariantEastAsian operator()(BuilderState&, const CSSValue&); };

} // namespace WebCore::Style

DEFINE_SPACE_SEPARATED_TUPLE_LIKE_CONFORMANCE(WebCore::Style::FontVariantEastAsianValues, 3)
DEFINE_VARIANT_LIKE_CONFORMANCE(WebCore::Style::FontVariantEastAsian)
