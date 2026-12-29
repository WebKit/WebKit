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

#include "StyleFontVariantCaps.h"
#include <optional>
#include <wtf/ForbidHeapAllocation.h>
#include <wtf/RefPtr.h>

namespace WebCore {

class Font;
class FontCascade;

class SmallCapsSynthesis {
    WTF_FORBID_HEAP_ALLOCATION;
public:
    explicit SmallCapsSynthesis(const FontCascade& fontCascade LIFETIME_BOUND);
    ~SmallCapsSynthesis();

    bool isAllowed() const { return m_isAllowed; }

    static std::optional<char32_t> capitalIgnoringLanguageAndContext(char32_t);

    // Call for each character in order. Once one is synthesized, so are the rest in the same font.
    void setCurrentCharacter(const Font*, char32_t);

    bool isSynthesizing() const { return !!m_fullSizeFont; }
    bool isCurrentCharacterSmall() const { return m_isSmall; }
    void makeCurrentCharacterFullSize() { m_isSmall = false; }
    const Font& fontForCurrentCharacter() const { return m_isSmall ? *m_smallFont : *m_fullSizeFont; }

private:
    bool needsSynthesis(const Font*, char32_t) const;

    const FontCascade& m_fontCascade;
    const Style::FontVariantCaps m_variantCaps;
    RefPtr<const Font> m_selectedFont;
    RefPtr<const Font> m_fullSizeFont;
    RefPtr<const Font> m_smallFont;
    const bool m_isAllowed;
    const bool m_appliesToAllCharacters;
    bool m_isSmall { false };
};

} // namespace WebCore
