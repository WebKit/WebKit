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
#include <wtf/Hasher.h>

namespace WebCore::Style {

// <'text-spacing-trim'> = space-all | normal | space-first | trim-start | trim-both | trim-all | auto
// FIXME: Only `space-all`, `trim-all` and `auto` are currently supported.
// https://drafts.csswg.org/css-text-4/#propdef-text-spacing-trim
struct TextSpacingTrim {
    enum class Type : uint8_t { SpaceAll, TrimAll, Auto };

    constexpr TextSpacingTrim(CSS::Keyword::SpaceAll) : value { Type::SpaceAll } { }
    constexpr TextSpacingTrim(CSS::Keyword::TrimAll) : value { Type::TrimAll } { }
    constexpr TextSpacingTrim(CSS::Keyword::Auto) : value { Type::Auto } { }

    constexpr TextSpacingTrim(Type type) : value { type } { }

    constexpr bool isSpaceAll() const { return value == Type::SpaceAll; }

    constexpr bool shouldTrimSpacing(TextSpacing::CharacterClass characterClass) const
    {
        using enum TextSpacing::CharacterClass;
        return value == Type::TrimAll
            && (characterClass == FullWidthOpeningPunctuation || characterClass == FullWidthClosingPunctuation || characterClass == FullWidthMiddleDotPunctuation);
    }

    constexpr bool operator==(const TextSpacingTrim&) const = default;

    Type value;
};
DEFINE_TYPE_WRAPPER_GET(TextSpacingTrim, value);

inline void add(Hasher& hasher, const TextSpacingTrim& textSpacingTrim)
{
    add(hasher, textSpacingTrim.value);
}

} // namespace WebCore::Style

DEFINE_TUPLE_LIKE_CONFORMANCE_FOR_TYPE_WRAPPER(WebCore::Style::TextSpacingTrim);
