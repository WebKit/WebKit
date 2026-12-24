/*
 * Copyright (C) 2007-2026 Apple Inc. All rights reserved.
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
#include "ComplexTextBuilder.h"

#include "ClusterFontRuns.h"
#include "ControlCharacterDisplay.h"
#include "FontCache.h"
#include "FontCascadeInlines.h"
#include "FontInlines.h"
#include "GlyphBoundsAccumulator.h"
#include "TextExpansion.h"
#include "TextSpacing.h"
#include <algorithm>
#include <unicode/utf16.h>
#include <wtf/Borrow.h>
#include <wtf/text/CharacterProperties.h>
#include <wtf/unicode/CharacterNames.h>

namespace WebCore {

ShapedText ComplexTextBuilder::build(const FontCascade& fontCascade, const TextRun& run, WritingDirection writingDirection, ForTextEmphasis forTextEmphasis, GlyphOverflow* glyphOverflow)
{
    return buildFromGlyphRuns(fontCascade, run, shape(fontCascade, run, writingDirection).span(), forTextEmphasis, glyphOverflow);
}

// Uses the primary font's missing glyph, like the simple path, for runs with no font or a last-resort font.
static void fillWithMissingGlyphs(ShapedGlyphRun& glyphRun, const Font& primaryFont, std::span<const char16_t> characters, unsigned begin, unsigned end, bool isLTR)
{
    glyphRun = { };
    glyphRun.font = &primaryFont;
    glyphRun.stringBegin = begin;
    glyphRun.stringEnd = end;
    glyphRun.isLTR = isLTR;

    auto& glyphs = glyphRun.glyphs;
    auto& advances = glyphRun.advances;
    auto& stringIndices = glyphRun.stringIndices;
    glyphs.reserveInitialCapacity(end - begin);
    advances.reserveInitialCapacity(end - begin);
    stringIndices.reserveInitialCapacity(end - begin);
    FloatSize missingGlyphAdvance { primaryFont.widthForGlyph(0), 0 };
    for (unsigned index = begin; index < end;) {
        auto characterStart = index;
        char32_t character;
        U16_NEXT(characters, index, characters.size(), character);
        // https://drafts.csswg.org/css-text-3/#white-space-processing
        // "Unsupported Default_ignorable characters must be ignored for text rendering."
        // They still need a glyph, so that they aren't treated as part of the previous character's glyph.
        bool isIgnored = isCharacterWhoseGlyphsShouldBeDeletedForTextRendering(character);
        glyphs.append(isIgnored ? deletedGlyph : 0);
        advances.append(isIgnored ? FloatSize { } : missingGlyphAdvance);
        stringIndices.append(characterStart);
    }
    if (!isLTR) {
        glyphs.reverse();
        advances.reverse();
        stringIndices.reverse();
    }
}

class ComplexTextBuilder::ShapingClient final : public TextShaper::Client {
public:
    ShapingClient(ShapedGlyphRuns& glyphRuns, const FontCascade& fontCascade, const Font& font, std::span<const char16_t> characters, char32_t firstCharacter, bool isLTR)
        : m_glyphRuns(glyphRuns)
        , m_fontCascade(fontCascade)
        , m_font(font)
        , m_characters(characters)
        , m_firstCharacter(firstCharacter)
        , m_isLTR(isLTR)
    {
    }

    ShapedGlyphRun& createRun() final
    {
        m_glyphRuns.constructAndAppend();
        return m_glyphRuns.last();
    }

    void didShapeRun(ShapedGlyphRun& glyphRun, const TextShaper::SubstitutedFont* substitutedFont) final
    {
        if (!substitutedFont) {
            glyphRun.font = m_font.ptr();
            return;
        }

        glyphRun.font = fontInFallbackList(*substitutedFont);
        if (glyphRun.font)
            return;

        if (substitutedFont->isLastResort()) {
            fillWithMissingGlyphs(glyphRun, protect(m_fontCascade.primaryFont()), m_characters, glyphRun.stringBegin, glyphRun.stringEnd, m_isLTR);
            return;
        }

        Ref systemFallbackFont = protect(FontCache::forCurrentThread())->fontForPlatformData(substitutedFont->platformData());
        // Keep this system fallback alive. The cached glyph buffer references it only weakly.
        protect(m_fontCascade.fonts())->addSystemFallbackFont(systemFallbackFont.copyRef());
        glyphRun.font = WTF::move(systemFallbackFont);
    }

private:
    RefPtr<const Font> fontInFallbackList(const TextShaper::SubstitutedFont& substitutedFont) const
    {
        Ref fonts = *m_fontCascade.fonts();
        for (unsigned fallbackIndex = 0; ; ++fallbackIndex) {
            auto& fontRanges = m_fontCascade.fallbackRangesAt(fonts, fallbackIndex);
            if (fontRanges.isNull())
                return nullptr;
            RefPtr font = fontRanges.fontForCharacter(m_firstCharacter);
            if (font && substitutedFont.isSameFont(font->platformData()))
                return font;
        }
    }

    ShapedGlyphRuns& m_glyphRuns;
    const FontCascade& m_fontCascade;
    const Ref<const Font> m_font;
    std::span<const char16_t> m_characters;
    char32_t m_firstCharacter;
    bool m_isLTR;
};

auto ComplexTextBuilder::shape(const FontCascade& fontCascade, const TextRun& run, WritingDirection writingDirection) -> ShapedGlyphRuns
{
    if (!run.length() || !fontCascade.size())
        return { };

    TextShaper shaper { fontCascade.fontDescription(), {
        .direction = run.direction(),
        .directionalOverride = run.directionalOverride(),
        .mayUseNaturalWritingDirection = writingDirection == WritingDirection::Natural,
        .enableKerning = fontCascade.enableKerning(),
    } };

    ShapedGlyphRuns glyphRuns;
    ClusterFontRuns fontRuns(fontCascade, run);
    for (auto& fontRun : fontRuns.runs()) {
        auto characters = fontRuns.characters(fontRun);
        auto firstGlyphRunIndex = glyphRuns.size();

        if (RefPtr font = fontRun.font) {
            char32_t firstCharacter = 0;
            bool allowsPlatformFontFallback = font->isSystemFontFallbackPlaceholder();
            if (allowsPlatformFontFallback) {
                // Font selection only matches a precomposed character in a real font.
                ASSERT(fontRun.precomposedClusters.isEmpty());
                // FIXME: This code path does not support small caps.
                U16_GET(characters, 0, 0, characters.size(), firstCharacter);
                Ref fonts = *fontCascade.fonts();
                font = fontCascade.fallbackRangesAt(fonts, 0).fontForCharacter(firstCharacter);
                if (!font)
                    font = &fontCascade.fallbackRangesAt(fonts, 0).fontForFirstRange();
            }
            ShapingClient client(glyphRuns, fontCascade, *font, characters, firstCharacter, run.ltr());
            shaper.shape(*font, characters, allowsPlatformFontFallback, borrow(fontRun.precomposedClusters)->span(), client);
        } else {
            glyphRuns.constructAndAppend();
            fillWithMissingGlyphs(borrow(glyphRuns)->last(), protect(fontCascade.primaryFont()), characters, 0, characters.size(), run.ltr());
        }

        // The shaper's indices are relative to the font run.
        for (auto& glyphRun : glyphRuns.mutableSpan().subspan(firstGlyphRunIndex)) {
            for (auto& stringIndex : glyphRun.stringIndices)
                stringIndex += fontRun.start;
        }
    }

    if (run.rtl())
        glyphRuns.reverse();
    return glyphRuns;
}

ShapedText ComplexTextBuilder::buildFromGlyphRuns(const FontCascade& fontCascade, const TextRun& run, std::span<const ShapedGlyphRun> glyphRuns, ForTextEmphasis forTextEmphasis, GlyphOverflow* glyphOverflow)
{
    ShapedText result {
        .textLength = run.length(),
        .direction = run.direction(),
    };
    auto& glyphBuffer = result.glyphBuffer;

    TextExpansion textExpansion(run, TextExpansion::Order::Visual);
    bool hasExtraSpacing = fontCascade.hasExtraSpacing(run, textExpansion.remaining());
    auto textAutospace = fontCascade.fontDescription().textAutospace();
    auto previousCharacterClass = run.spacing().textSpacingState.lastCharacterClassFromPreviousRun;
    GlyphBoundsAccumulator glyphBounds;

    FloatSize totalAdvance;
    FloatPoint boundsOrigin;
    // Kept because the last glyph's paint advance depends on the next glyph's offset.
    FloatSize lastAdvance;
    FloatSize lastOffset;
    auto setLastPaintAdvance = [&](FloatSize nextOffset) {
        auto paintAdvance = lastAdvance + nextOffset - lastOffset;
        // Shaped positions are y-up, and the glyph buffer's are y-down.
        glyphBuffer.advanceAt(glyphBuffer.size() - 1) = makeGlyphBufferAdvance(paintAdvance.width(), -paintAdvance.height());
    };

    size_t totalGlyphCount = 0;
    for (auto& glyphRun : glyphRuns)
        totalGlyphCount += glyphRun.glyphs.size();
    result.layoutAdvancesIfDifferent.reserveInitialCapacity(totalGlyphCount);

    for (auto& glyphRun : glyphRuns) {
        Ref font = *glyphRun.font;
        unsigned glyphCount = glyphRun.glyphs.size();
        bool hasOrigins = glyphRun.origins.size() == glyphCount;
        auto initialAdvance = glyphRun.initialAdvance;
        float spaceWidth = font->spaceWidth();
        float textAutospaceSize = textAutospace.isNoAutospace() ? 0 : TextAutospace::textAutospaceSize(font);

        // The shaper positions marks relative to their base's advance. When that advance changes, this moves them back.
        // Only left-to-right marks need this, because glyphs are in visual order and the others come before their base.
        // FIXME: Handle a cluster that was split across two runs, whose base is the previous run's last glyph.
        float markCompensation = 0;

        Vector<FloatRect, 64> boundsForGlyphs;
        if (glyphOverflow)
            boundsForGlyphs = font->boundsForGlyphs(borrow(glyphRun.glyphs)->span());

        for (unsigned i = 0; i < glyphCount; ++i) {
            unsigned characterIndex = glyphRun.stringIndices[i];
            auto character = run[characterIndex];
            auto glyph = glyphRun.glyphs[i];
            auto shapedAdvance = glyphRun.advances[i];
            auto shapedOrigin = hasOrigins ? toFloatSize(glyphRun.origins[i]) : FloatSize { };
            auto advance = shapedAdvance;
            // The changes to the advance that move the marks too.
            float uncompensatedAdvance = 0;

            auto replaceGlyph = [&](Glyph newGlyph) {
                glyph = newGlyph;
                if (glyphOverflow)
                    boundsForGlyphs[i] = font->boundsForGlyph(newGlyph);
            };

            bool treatAsSpace = TextRenderingPolicies::treatAsSpace(character);
            if (treatAsSpace)
                advance.setWidth(spaceWidth);

            if (character == tabCharacter && run.spacing().tabSize) {
                advance.setWidth(fontCascade.tabWidth(font, *run.spacing().tabSize, run.spacing().xPos + totalAdvance.width()));
                replaceGlyph(deletedGlyph);
            } else if (isVisibleControlCharacter(character)) {
                // Let's assume that .notdef is visible.
                replaceGlyph(0);
                advance.setWidth(font->widthForGlyph(glyph));
            } else if (character == zeroWidthNonJoiner) {
                // zeroWidthNonJoiner is rendered as deletedGlyph for compatibility with other engines: https://bugs.webkit.org/show_bug.cgi?id=285959
                replaceGlyph(deletedGlyph);
                advance.setWidth(0);
            } else if (!treatAsSpace && TextRenderingPolicies::treatAsZeroWidthSpace(character)) {
                replaceGlyph(font->spaceGlyph());
                advance.setWidth(0);
            }

            // Like the simple path, stretch before adding spacing.
            if (run.spacing().horizontalGlyphStretch != 1 && character != tabCharacter)
                advance.setWidth(advance.width() * run.spacing().horizontalGlyphStretch);

            if (!i) {
                advance += initialAdvance - shapedOrigin;
                uncompensatedAdvance = initialAdvance.width() - shapedOrigin.width();
            }

            if (hasExtraSpacing) {
                // Like the simple path, skip glyphs without an advance.
                if (advance.width())
                    advance.expand(fontCascade.letterSpacing(), 0);

                bool isFirstCharacter = !characterIndex;
                bool isLastCharacter = characterIndex + (U16_IS_LEAD(character) && characterIndex + 1 < run.length() && U16_IS_TRAIL(run[characterIndex + 1]) ? 2 : 1) == run.length();
                auto expansion = textExpansion.expand(character, run.ltr() ? isFirstCharacter : isLastCharacter, run.ltr() ? isLastCharacter : isFirstCharacter);
                if (expansion.left) {
                    if (glyphBuffer.isEmpty()) {
                        advance.expand(expansion.left, 0);
                        initialAdvance.expand(expansion.left, 0);
                        uncompensatedAdvance += expansion.left;
                    } else {
                        // This widens the previous glyph, which may be this glyph's base.
                        lastAdvance.expand(expansion.left, 0);
                        result.layoutAdvancesIfDifferent.last() += expansion.left;
                        totalAdvance.expand(expansion.left, 0);
                        if (glyphRun.isLTR)
                            markCompensation -= expansion.left;
                    }
                }
                advance.expand(expansion.right, 0);

                if (treatAsSpace && (character != tabCharacter || !run.spacing().tabSize) && (characterIndex || character == noBreakSpace))
                    advance.expand(fontCascade.wordSpacing(), 0);
            }

            float autospace = 0;
            if (!textAutospace.isNoAutospace() && !isCombiningMark(character)) {
                auto characterClass = TextSpacing::characterClass(character);
                if (textAutospace.shouldApplySpacing(previousCharacterClass, characterClass)) {
                    autospace = textAutospaceSize;
                    advance.expand(autospace, 0);
                    uncompensatedAdvance += autospace;
                }
                previousCharacterClass = characterClass;
            }

            // FIXME: Combining marks should receive a text emphasis mark if they are combined with a space.
            if (forTextEmphasis == ForTextEmphasis::Yes && (!FontCascade::canReceiveTextEmphasis(run.text().codePointAt(characterIndex)) || (U_GET_GC_MASK(character) & U_GC_M_MASK)))
                replaceGlyph(deletedGlyph);

            // A cluster's base has an advance, and its marks don't.
            if (hasOrigins && !shapedAdvance.width())
                shapedOrigin.expand(markCompensation, 0);
            if (shapedAdvance.width())
                markCompensation = glyphRun.isLTR ? uncompensatedAdvance - (advance.width() - shapedAdvance.width()) : 0;

            auto offset = i ? shapedOrigin : initialAdvance;
            if (glyphBuffer.isEmpty())
                glyphBuffer.setInitialAdvance(makeGlyphBufferAdvance(offset.width(), -offset.height()));
            else
                setLastPaintAdvance(offset);
            glyphBuffer.add(glyph, font, makeGlyphBufferAdvance(), characterIndex, FloatPoint(autospace, 0));
            result.layoutAdvancesIfDifferent.append(advance.width());
            totalAdvance += advance;
            lastAdvance = advance;
            lastOffset = offset;

            if (glyphOverflow) {
                // FIXME: Apply the origin's x as well, so marks moved sideways get the right horizontal bounds.
                auto bounds = boundsForGlyphs[i];
                bounds.move(boundsOrigin.x(), boundsOrigin.y() - shapedOrigin.height());
                glyphBounds.include(bounds);
                boundsOrigin.move(advance);
            }
        }
    }

    if (glyphOverflow)
        glyphBounds.expandOverflow(*glyphOverflow, fontCascade.metricsOfPrimaryFont(), -glyphBounds.minX(), glyphBounds.maxX() - totalAdvance.width());

    if (glyphBuffer.isEmpty())
        return result;

    setLastPaintAdvance({ });
    result.width = totalAdvance.width();
    if (std::ranges::equal(result.layoutAdvancesIfDifferent, glyphBuffer.advances(), { }, { }, [](auto advance) { return WebCore::width(advance); }))
        result.layoutAdvancesIfDifferent.clear();
    return result;
}

} // namespace WebCore
