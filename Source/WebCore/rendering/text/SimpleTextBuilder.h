/*
 * Copyright (C) 2003-2023 Apple Inc. All rights reserved.
 * Copyright (C) 2008 Holger Hans Peter Freyther
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 *
 */

#pragma once

#include "FontCascade.h"
#include "GlyphBoundsAccumulator.h"
#include "TextExpansion.h"
#include "TextSpacing.h"
#include <wtf/ForbidHeapAllocation.h>
#include <wtf/Vector.h>

namespace WebCore {

// Builds the ShapedText for text that doesn't need the platform's shaper, like most English. It picks the fonts and
// glyphs, has each font apply its kerning and ligatures, and then adds things like letter-spacing and tabs.
class SimpleTextBuilder {
    WTF_FORBID_HEAP_ALLOCATION;
public:
    static ShapedText build(const FontCascade&, const TextRun&, ForTextEmphasis, GlyphOverflow* = nullptr);

private:
    SimpleTextBuilder(const FontCascade&, const TextRun&, ForTextEmphasis, bool computesGlyphBounds, ShapedText&);

    // In order. Spacing comes after shaping, which requires unperturbed input (see https://bugs.webkit.org/show_bug.cgi?id=215052).
    template<typename TextIterator> void shape(TextIterator&&);
    void applySpacing();
    void applyVisibilityRules();
    void removeLigaturePlaceholders();
    void finishRightToLeft();

    void addGlyph(Glyph, const Font&, float width, unsigned characterIndex, char32_t);
    void transformFontRange(unsigned nextCharacterIndex);
    void applyInitialAdvance(GlyphBufferAdvance);

    struct GlyphRange {
        unsigned first;
        unsigned last;
    };
    void applyHorizontalGlyphStretch();
    float applySpacing(unsigned characterIndex, GlyphRange, float position);
    TextSpacing::CharacterClass applyTextAutospace(unsigned characterIndex, GlyphRange, TextSpacing::CharacterClass previousCharacterClass);

    void includeInGlyphBounds(Glyph, const Font&, unsigned characterIndex, float glyphWidth);
    void expandGlyphOverflow(GlyphOverflow&) const;

    const FontCascade& m_fontCascade;
    const TextRun& m_run;
    ShapedText& m_result;
    GlyphBuffer& m_glyphBuffer;

    RefPtr<const Font> m_rangeFont; // The font the range is drawn with, after any small caps synthesis.
    unsigned m_rangeFirstGlyph { 0 };
    unsigned m_rangeFirstCharacter { 0 };
    struct CharacterTreatedAsSpace {
        GlyphBufferStringOffset index;
        float advance;
    };
    Vector<CharacterTreatedAsSpace, 64> m_rangeCharactersTreatedAsSpace;

    // For right-to-left text, the widths to the left of the last glyph.
    GlyphBufferAdvance m_leftInitialAdvance { makeGlyphBufferAdvance() };
    float m_leftExpansion { 0 };

    TextExpansion m_expansion;
    unsigned m_lastCharacterIndex { 0 };
    bool m_containsTabs { false };
    const bool m_forTextEmphasis;

    struct MeasuredGlyphBounds {
        GlyphBoundsAccumulator bounds;
        float firstGlyphLeftOverflow { 0 };
        float lastGlyphRightOverflow { 0 };
    };
    std::optional<MeasuredGlyphBounds> m_glyphBounds;
};

} // namespace WebCore
