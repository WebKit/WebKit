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

#include <WebCore/GlyphBuffer.h>
#include <WebCore/WritingMode.h>
#include <wtf/Forward.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>

namespace WebCore {

struct ShapedText {
    WTF_MAKE_TZONE_ALLOCATED(ShapedText);
public:
    float width { 0.f };
    GlyphBuffer glyphBuffer { };

    unsigned textLength { 0 };
    TextDirection direction { TextDirection::LTR };
    float spaceToLeftOfGlyphsInRTL { 0 };
    Vector<float> layoutAdvancesIfDifferent { };

    void flatten();

    WEBCORE_EXPORT ShapedText subrange(unsigned startOffset, unsigned length) const;

    float totalWidth() const { return width + spaceToLeftOfGlyphsInRTL; }

    WEBCORE_EXPORT float widthOfCharactersBefore(unsigned offset) const;
    WEBCORE_EXPORT Vector<float> cumulativeCharacterWidths() const;
    WEBCORE_EXPORT unsigned offsetForPosition(StringView text, float x, bool includePartialGlyphs) const;
    WEBCORE_EXPORT std::pair<float, float> verticalGlyphBounds() const;
    WEBCORE_EXPORT Vector<float> glyphAdvancesByCharacter() const;

private:
    float layoutAdvanceAt(unsigned index) const;

    struct CharacterRange {
        unsigned start { 0 };
        unsigned end { 0 };
    };
    Vector<CharacterRange, 64> characterRangesForGlyphs() const;
};

} // namespace WebCore
