/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 */

#pragma once

#include <WebCore/FontCascade.h>
#include <WebCore/FontCascadeFonts.h>
#include <unicode/uchar.h>
#include <wtf/text/CharacterProperties.h>
#include <wtf/unicode/CharacterNames.h>

#if PLATFORM(COCOA)
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#endif

namespace WebCore {

inline const Font* FontCascade::cachedPrimaryFont() const
{
    return m_fonts->cachedPrimaryFont();
}

inline const Font& FontCascade::primaryFont() const
{
    if (m_fonts->cachedPrimaryFont())
        return *m_fonts->cachedPrimaryFont();
    WeakRef font = protect(m_fonts)->primaryFont(m_fontDescription, protect(fontSelector()).get());
    m_fontDescription.resolveFontSizeAdjustFromFontIfNeeded(font);
    return font;
}

inline const FontRanges& FontCascade::fallbackRangesAt(FontCascadeFonts& fonts, unsigned index) const
{
    return fonts.realizeFallbackRangesAt(m_fontDescription, protect(fontSelector()).get(), index);
}

inline bool FontCascade::isFixedPitch() const
{
    return protect(m_fonts)->isFixedPitch(m_fontDescription, protect(fontSelector()).get());
}

inline bool FontCascade::canTakeFixedPitchFastContentMeasuring() const
{
    auto cachedCanTakeFixedPitch = m_fonts->cachedCanTakeFixedPitchFastContentMeasuring();
    if (cachedCanTakeFixedPitch != TriState::Indeterminate)
        return cachedCanTakeFixedPitch == TriState::True;
    return protect(m_fonts)->canTakeFixedPitchFastContentMeasuring(m_fontDescription, protect(fontSelector()).get());
}

inline FontSelector* FontCascade::fontSelector() const
{
    return m_fontSelector.get();
}

inline float FontCascade::tabWidth(const Font& font, const TabSize& tabSize, float position) const
{
    float baseTabWidth = tabSize.widthInPixels(font.spaceWidth());
    float result = 0;
    if (!baseTabWidth)
        result = letterSpacing();
    else {
        auto remainder = fmodf(position, baseTabWidth);
        if (remainder < 0)
            remainder += baseTabWidth;
        result = baseTabWidth - remainder;
        // A tab shorter than half the advance of the '0' glyph (0.5ch) is not recognizable as a tab, so it advances to the subsequent tab stop.
        // https://drafts.csswg.org/css-text-4/#white-space-phase-2
        // FIXME: Tab sizing logic should move out of platform into layout and the `ch` computation de-duplicated.
        bool isUpright = m_fontDescription.orientation() == FontOrientation::Vertical && m_fontDescription.nonCJKGlyphOrientation() == NonCJKGlyphOrientation::Upright;
        auto zeroWidth = this->zeroWidth().value_or(isUpright ? m_fontDescription.usedSize() : m_fontDescription.usedSize() / 2);
        if (result < zeroWidth / 2)
            result += baseTabWidth;
    }
    return result;
}

inline float FontCascade::widthForTextUsingSimplifiedMeasuring(StringView text, TextDirection textDirection, DirectionalOverride directionalOverride) const
{
    if (text.isEmpty())
        return 0;
    ASSERT(codePath(TextRun(text)) != CodePath::Complex);
    auto* cacheEntry = fonts()->glyphGeometryCache().add(text, { }, textDirection, directionalOverride);
    if (cacheEntry && cacheEntry->width)
        return *cacheEntry->width;

    return widthForSimpleTextSlow(text, textDirection, directionalOverride, cacheEntry);
}

inline bool FontCascade::isPlatformFont() const
{
    return m_fonts->isForPlatformFont();
}

inline const FontMetrics& FontCascade::metricsOfPrimaryFont() const
{
    return primaryFont().fontMetrics();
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

inline float FontCascade::widthOfSpaceString() const
{
    return width(StringView(WTF::span(space)));
}

}

#if PLATFORM(COCOA)

#include <WebCore/FontCascadeCocoaInlines.h>

#elif USE(CAIRO)

#include <WebCore/FontCascadeCairoInlines.h>

#elif USE(SKIA)

#include <WebCore/FontCascadeSkiaInlines.h>

#elif PLATFORM(WIN)

#include <WebCore/FontCascadeWinInlines.h>

#endif

