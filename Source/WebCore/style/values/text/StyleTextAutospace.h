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

#pragma once

#include <WebCore/StyleValueTypes.h>
#include <WebCore/TextSpacing.h>
#include <wtf/OptionSet.h>

namespace WebCore {
class Font;
}

namespace WebCore::Style {

// <'text-autospace'> = normal | auto | no-autospace | [ ideograph-alpha || ideograph-numeric || insert ]
// FIXME: Current spec is `normal | auto | no-autospace | [ [ ideograph-alpha || ideograph-numeric || punctuation ] || [ insert | replace ] ]`
// https://drafts.csswg.org/css-text-4/#propdef-text-autospace
struct TextAutospace {
    enum class Type : uint8_t {
        Auto = 1 << 0,
        IdeographAlpha = 1 << 1,
        IdeographNumeric = 1 << 2,
        Normal = 1 << 3,
        Insert = 1 << 4,
    };
    using Options = OptionSet<Type>;

    constexpr TextAutospace(CSS::Keyword::Normal) : m_options { Type::Normal } { }
    constexpr TextAutospace(CSS::Keyword::Auto) : m_options { Type::Auto } { }
    constexpr TextAutospace(CSS::Keyword::NoAutospace) : m_options { } { }
    constexpr TextAutospace(CSS::Keyword::IdeographAlpha) : m_options { Type::IdeographAlpha } { }
    constexpr TextAutospace(CSS::Keyword::IdeographNumeric) : m_options { Type::IdeographNumeric } { }
    constexpr TextAutospace(CSS::Keyword::IdeographAlpha, CSS::Keyword::IdeographNumeric) : m_options { Type::IdeographAlpha, Type::IdeographNumeric } { }

    constexpr TextAutospace(Options options) : m_options { options } { }

    constexpr bool isNormal() const { return m_options.contains(Type::Normal); }
    constexpr bool isAuto() const { return m_options.contains(Type::Auto); }
    constexpr bool isNoAutospace() const { return m_options.isEmpty(); }
    constexpr bool hasIdeographAlpha() const { return m_options.containsAny({ Type::IdeographAlpha, Type::Normal }); }
    constexpr bool hasIdeographNumeric() const { return m_options.containsAny({ Type::IdeographNumeric, Type::Normal }); }
    constexpr bool hasInsert() const { return m_options.contains(Type::Insert); }

    template<typename... F> constexpr decltype(auto) switchOn(NOESCAPE F&&... f) const
    {
        auto visitor = WTF::makeVisitor(std::forward<F>(f)...);

        if (isNormal())
            return visitor(CSS::Keyword::Normal { });
        if (isAuto())
            return visitor(CSS::Keyword::Auto { });
        if (isNoAutospace())
            return visitor(CSS::Keyword::NoAutospace { });

        auto ideographAlphaValue = [&]() -> std::optional<CSS::Keyword::IdeographAlpha> {
            if (hasIdeographAlpha())
                return CSS::Keyword::IdeographAlpha { };
            return std::nullopt;
        };
        auto ideographNumericValue = [&]() -> std::optional<CSS::Keyword::IdeographNumeric> {
            if (hasIdeographNumeric())
                return CSS::Keyword::IdeographNumeric { };
            return std::nullopt;
        };
        auto insertValue = [&]() -> std::optional<CSS::Keyword::Insert> {
            if (hasInsert())
                return CSS::Keyword::Insert { };
            return std::nullopt;
        };

        return visitor(SpaceSeparatedTuple {
            ideographAlphaValue(),
            ideographNumericValue(),
            insertValue(),
        });
    }

    NODELETE bool shouldApplySpacing(TextSpacing::CharacterClass, TextSpacing::CharacterClass) const;
    bool shouldApplySpacing(char32_t firstCharacter, char32_t secondCharacter) const;
    NODELETE static float textAutospaceSize(const Font&);

    constexpr bool operator==(const TextAutospace&) const = default;

private:
    Options m_options;
};

// MARK: - Conversion

template<> struct CSSValueConversion<TextAutospace> { NODELETE TextAutospace operator()(BuilderState&, const CSSValue&); };

} // namespace WebCore::Style

DEFINE_VARIANT_LIKE_CONFORMANCE(WebCore::Style::TextAutospace);
