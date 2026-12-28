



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

namespace WebCore::Style {

// <'font-variant-ligatures'> = normal | none | [ <common-lig-values> || <discretionary-lig-values> || <historical-lig-values> || <contextual-alt-values> ]
// https://drafts.csswg.org/css-fonts-4/#font-variant-ligatures-prop
struct FontVariantLigatures {
    enum class Value : uint8_t { Normal, Yes, No };

    constexpr FontVariantLigatures(CSS::Keyword::Normal)
        : FontVariantLigatures(Value::Normal, Value::Normal, Value::Normal, Value::Normal)
    {
    }

    constexpr FontVariantLigatures(CSS::Keyword::None)
        : FontVariantLigatures(Value::No, Value::No, Value::No, Value::No)
    {
    }

    constexpr FontVariantLigatures(Value common, Value discretionary, Value historical, Value contextual)
        : m_common(std::to_underlying(common))
        , m_discretionary(std::to_underlying(discretionary))
        , m_historical(std::to_underlying(historical))
        , m_contextual(std::to_underlying(contextual))
    {
    }

    constexpr Value common() const { return static_cast<Value>(m_common); }
    constexpr Value discretionary() const { return static_cast<Value>(m_discretionary); }
    constexpr Value historical() const { return static_cast<Value>(m_historical); }
    constexpr Value contextual() const { return static_cast<Value>(m_contextual); }

    constexpr bool isNormal() const { return *this == FontVariantLigatures { CSS::Keyword::Normal { } }; }
    constexpr bool isNone() const { return *this == FontVariantLigatures { CSS::Keyword::None { } }; }

    template<typename... F> decltype(auto) switchOn(NOESCAPE F&&... f) const
    {
        auto visitor = WTF::makeVisitor(std::forward<F>(f)...);

        if (isNone())
            return visitor(CSS::Keyword::None { });
        if (isNormal())
            return visitor(CSS::Keyword::Normal { });

        auto tupleValue = []<typename YesType, typename NoType>(auto value) -> std::optional<Variant<YesType, NoType>> {
            using enum Value;
            switch (value) {
            case Normal:    return std::nullopt;
            case No:        return NoType { };
            case Yes:       return YesType { };
            }
            RELEASE_ASSERT_NOT_REACHED();
        };

        return visitor(SpaceSeparatedTuple {
            tupleValue.template operator()<CSS::Keyword::CommonLigatures, CSS::Keyword::NoCommonLigatures>(common()),
            tupleValue.template operator()<CSS::Keyword::DiscretionaryLigatures, CSS::Keyword::NoDiscretionaryLigatures>(discretionary()),
            tupleValue.template operator()<CSS::Keyword::HistoricalLigatures, CSS::Keyword::NoHistoricalLigatures>(historical()),
            tupleValue.template operator()<CSS::Keyword::Contextual, CSS::Keyword::NoContextual>(contextual()),
        });
    }

    constexpr bool operator==(const FontVariantLigatures&) const = default;

private:
    PREFERRED_TYPE(Value) uint8_t m_common : 2;
    PREFERRED_TYPE(Value) uint8_t m_discretionary : 2;
    PREFERRED_TYPE(Value) uint8_t m_historical : 2;
    PREFERRED_TYPE(Value) uint8_t m_contextual : 2;
};

// MARK: - Conversion

template<> struct CSSValueConversion<FontVariantLigatures> { NODELETE FontVariantLigatures operator()(BuilderState&, const CSSValue&); };

} // namespace WebCore::Style

DEFINE_VARIANT_LIKE_CONFORMANCE(WebCore::Style::FontVariantLigatures)
