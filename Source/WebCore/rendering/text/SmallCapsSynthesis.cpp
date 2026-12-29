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

#include "config.h"
#include "SmallCapsSynthesis.h"

#include "Font.h"
#include "FontCascade.h"
#include "FontCascadeInlines.h"
#include <unicode/uchar.h>
#include <wtf/ASCIICType.h>

namespace WebCore {

SmallCapsSynthesis::SmallCapsSynthesis(const FontCascade& fontCascade)
    : m_fontCascade(fontCascade)
    , m_variantCaps(fontCascade.fontDescription().variantCaps())
    , m_isAllowed(m_variantCaps != Style::FontVariantCaps::Normal && fontCascade.fontDescription().hasAutoFontSynthesisSmallCaps())
    , m_appliesToAllCharacters(m_variantCaps == Style::FontVariantCaps::AllSmall || m_variantCaps == Style::FontVariantCaps::AllPetite)
{
}

SmallCapsSynthesis::~SmallCapsSynthesis() = default;

// FIXME: This should use full case mapping which can depend on language and context and can change the length (e.g. ß becomes SS).
std::optional<char32_t> SmallCapsSynthesis::capitalIgnoringLanguageAndContext(char32_t character)
{
    if (U_GET_GC_MASK(character) & U_GC_M_MASK)
        return std::nullopt;

    char32_t capital = u_toupper(character);
    ASSERT(capital == character || (U_IS_BMP(character) == U_IS_BMP(capital)));
    if (capital == character)
        return std::nullopt;
    return capital;
}

static bool needsSynthesisForCaps(const Font& font, Style::FontVariantCaps variantCaps)
{
    switch (variantCaps) {
    case Style::FontVariantCaps::Small:
        return !font.supportsSmallCaps();
    case Style::FontVariantCaps::AllSmall:
        return !font.supportsAllSmallCaps();
    case Style::FontVariantCaps::Petite:
        return !font.supportsPetiteCaps();
    case Style::FontVariantCaps::AllPetite:
        return !font.supportsAllPetiteCaps();
    case Style::FontVariantCaps::Normal:
    case Style::FontVariantCaps::Unicase:
    case Style::FontVariantCaps::Titling:
        // These are never synthesized.
        return false;
    }
    ASSERT_NOT_REACHED();
    return false;
}

bool SmallCapsSynthesis::needsSynthesis(const Font* font, char32_t character) const
{
    if (!font || font->isSystemFontFallbackPlaceholder())
        return false;
    if (m_variantCaps == Style::FontVariantCaps::Small && font->isSmallCapsFace())
        return false;
    if (m_appliesToAllCharacters ? isUnicodeCompatibleASCIIWhitespace(character) : !capitalIgnoringLanguageAndContext(character))
        return false;
    return needsSynthesisForCaps(*font, m_variantCaps);
}

void SmallCapsSynthesis::setCurrentCharacter(const Font* font, char32_t character)
{
    if (!m_isAllowed)
        return;

    if (font != m_selectedFont) {
        m_selectedFont = font;
        m_fullSizeFont = nullptr;
        m_smallFont = nullptr;
    }
    if (!isSynthesizing() && needsSynthesis(font, character)) {
        m_fullSizeFont = font->noSynthesizableFeaturesFont();
        m_smallFont = protect(m_fullSizeFont)->smallCapsFont(m_fontCascade.platformFontDescription());
    }
    m_isSmall = isSynthesizing() && (m_appliesToAllCharacters || capitalIgnoringLanguageAndContext(character));
}

} // namespace WebCore
