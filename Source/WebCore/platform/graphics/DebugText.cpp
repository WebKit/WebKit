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
#include "DebugText.h"

#include "Font.h"
#include "FontCache.h"
#include "FontDescription.h"
#include "FontInlines.h"
#include "GraphicsContext.h"
#include <wtf/Borrow.h>
#include <wtf/text/StringView.h>

namespace WebCore {

DebugText::DebugText(Ref<const Font>&& font, StringView text)
    : m_font(WTF::move(font))
{
    for (char32_t character : text.codePoints()) {
        auto glyph = m_font->glyphForCharacter(character);
        auto advance = m_font->widthForGlyph(glyph);
        m_glyphs.append(glyph);
        m_advances.append(makeGlyphBufferAdvance(advance));
        m_width += advance;
    }
}

Ref<Font> DebugText::font(const FontDescription& description, const String& family)
{
    CheckedRef fontCache = FontCache::forCurrentThread();
    if (RefPtr font = fontCache->fontForFamily(description, family))
        return font.releaseNonNull();
    return fontCache->lastResortFallbackFont(description);
}

std::pair<float, float> DebugText::glyphVerticalBounds() const
{
    std::optional<float> top;
    std::optional<float> bottom;
    for (auto glyph : m_glyphs) {
        auto bounds = m_font->boundsForGlyph(glyph);
        top = std::min(top.value_or(bounds.y()), bounds.y());
        bottom = std::max(bottom.value_or(bounds.maxY()), bounds.maxY());
    }
    return { top.value_or(0), bottom.value_or(0) };
}

void DebugText::draw(GraphicsContext& context, const FloatPoint& baselineOrigin) const
{
    if (m_glyphs.isEmpty())
        return;

    auto smoothingMode = Font::shouldDisableFontSubpixelAntialiasingForTesting() ? FontSmoothingMode::Antialiased : FontSmoothingMode::Auto;
    context.drawGlyphs(m_font.get(), borrow(m_glyphs)->span(), borrow(m_advances)->span(), baselineOrigin, smoothingMode);
}

} // namespace WebCore
