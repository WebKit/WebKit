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

#include <WebCore/TextRenderingPolicies.h>

namespace WebCore {

// https://www.w3.org/TR/css-text-3/#white-space-processing
// "Control characters (Unicode category Cc)—other than tabs (U+0009), line feeds (U+000A), carriage returns (U+000D) and sequences that form a segment break—must be rendered as a visible glyph"
// Also, we're omitting Null (U+0000) from this set because Chrome and Firefox do so and it's needed for compat. See https://github.com/w3c/csswg-drafts/pull/6983.
inline bool isVisibleControlCharacter(char32_t character)
{
    return isControlCharacter(character) && character != tabCharacter && character != newlineCharacter && character != carriageReturn && character != nullCharacter;
}

enum class ControlCharacterDisplay : uint8_t {
    Normal,
    SpaceGlyph,
    Invisible, // Keeps its advance.
    Deleted,
    MissingGlyph, // Assumed to be visible.
};

inline ControlCharacterDisplay controlCharacterDisplay(char32_t character)
{
    if (character == newlineCharacter || character == carriageReturn)
        return ControlCharacterDisplay::SpaceGlyph;
    if (character == tabCharacter)
        return ControlCharacterDisplay::Invisible;
    if (character == nullCharacter)
        return ControlCharacterDisplay::Deleted;
    if (isVisibleControlCharacter(character))
        return ControlCharacterDisplay::MissingGlyph;
    // "Unsupported Default_ignorable characters must be ignored for text rendering."
    if (isDefaultIgnorableCodePoint(character) || TextRenderingPolicies::isInvisibleReplacementObjectCharacter(character))
        return ControlCharacterDisplay::Deleted;
    return ControlCharacterDisplay::Normal;
}

inline bool isCharacterWhoseGlyphsShouldBeDeletedForTextRendering(char32_t character)
{
    auto display = controlCharacterDisplay(character);
    return display != ControlCharacterDisplay::Normal && display != ControlCharacterDisplay::MissingGlyph;
}

} // namespace WebCore
