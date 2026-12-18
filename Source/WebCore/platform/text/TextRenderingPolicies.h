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
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <unicode/uchar.h>
#include <wtf/Forward.h>
#include <wtf/text/CharacterProperties.h>
#include <wtf/unicode/CharacterNames.h>

#if PLATFORM(COCOA)
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#endif

namespace WebCore::TextRenderingPolicies {

inline bool isInvisibleReplacementObjectCharacter(char32_t character)
{
    if (character != objectReplacementCharacter)
        return false;
#if PLATFORM(COCOA)
    // We make an exception for Books because some already available books when converted to EPUBS might contain object replacement character that should not be visible to the user.
    return WTF::CocoaApplication::isAppleBooks();
#else
    return false;
#endif
}

constexpr bool skipsDefaultIgnorableCharacters()
{
#if USE(FREETYPE)
    return true;
#else
    return false;
#endif
}

inline bool isExpansionOpportunityIdeograph(char32_t character)
{
#if ENABLE(TEXT_JUSTIFICATION_AROUND_IDEOGRAPHS)
    return isCJKIdeographOrSymbol(character);
#else
    UNUSED_PARAM(character);
    return false;
#endif
}

inline bool treatAsSpace(char32_t c)
{
    return c == space || c == tabCharacter || c == newlineCharacter || c == noBreakSpace;
}

inline bool isCharacterWhoseGlyphsShouldBeDeletedForTextRendering(char32_t character)
{
    // https://www.w3.org/TR/css-text-3/#white-space-processing
    // "Control characters (Unicode category Cc)—other than tabs (U+0009), line feeds (U+000A), carriage returns (U+000D) and sequences that form a segment break—must be rendered as a visible glyph"
    if (character == tabCharacter || character == newlineCharacter || character == carriageReturn)
        return true;
    // Also, we're omitting Null (U+0000) from this set because Chrome and Firefox do so and it's needed for compat. See https://github.com/w3c/csswg-drafts/pull/6983.
    if (character == nullCharacter)
        return true;
    if (isControlCharacter(character))
        return false;
    // "Unsupported Default_ignorable characters must be ignored for text rendering."
    return isDefaultIgnorableCodePoint(character) || isInvisibleReplacementObjectCharacter(character);
}

// FIXME: Callers of treatAsZeroWidthSpace() and treatAsZeroWidthSpaceInComplexScript() should probably be calling isCharacterWhoseGlyphsShouldBeDeletedForTextRendering() instead.
inline bool treatAsZeroWidthSpaceInComplexScript(char32_t c)
{
    return c < space
        || (c >= deleteCharacter && c < noBreakSpace)
        || c == softHyphen
        || c == zeroWidthSpace
        || (c >= leftToRightMark && c <= rightToLeftMark)
        || (c >= leftToRightEmbed && c <= rightToLeftOverride)
        || c == zeroWidthNoBreakSpace
        || isInvisibleReplacementObjectCharacter(c);
}

inline bool treatAsZeroWidthSpace(char32_t c)
{
    return treatAsZeroWidthSpaceInComplexScript(c) || c == zeroWidthNonJoiner || c == zeroWidthJoiner;
}

inline char16_t normalizeSpaces(char16_t character)
{
    if (treatAsSpace(character))
        return space;

    if (treatAsZeroWidthSpace(character))
        return zeroWidthSpace;

    return character;
}

inline char32_t mirrorCharacterIfNeeded(char32_t character)
{
#if HAVE(CORE_TEXT_BIDI_MIRRORING)
    // CTFontShapeGlyphs applies Bidi_Mirroring_Glyph automatically when shaping with kCTFontShapeRightToLeft.
    return character;
#else
    return u_charMirror(character);
#endif
}

String normalizeSpaces(std::span<const Latin1Character>);
String normalizeSpaces(std::span<const char16_t>);
String normalizeSpaces(StringView);

} // namespace WebCore::TextRenderingPolicies
