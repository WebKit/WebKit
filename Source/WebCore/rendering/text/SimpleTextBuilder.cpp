/*
 * Copyright (C) 2003-2026 Apple Inc. All rights reserved.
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

#include "config.h"
#include "SimpleTextBuilder.h"

#include "ControlCharacterDisplay.h"
#include "FontCascadeInlines.h"
#include "FontInlines.h"
#include "Latin1TextIterator.h"
#include "SmallCapsSynthesis.h"
#include "SurrogatePairAwareTextIterator.h"
#include <algorithm>
#include <wtf/text/CharacterProperties.h>

namespace WebCore {

ShapedText SimpleTextBuilder::build(const FontCascade& fontCascade, const TextRun& run, ForTextEmphasis forTextEmphasis, GlyphOverflow* glyphOverflow)
{
    ShapedText result {
        .textLength = run.length(),
        .direction = run.direction(),
    };

    SimpleTextBuilder builder(fontCascade, run, forTextEmphasis, !!glyphOverflow, result);
    if (run.is8Bit())
        builder.shape(Latin1TextIterator(run.span8(), 0, run.length()));
    else
        builder.shape(SurrogatePairAwareTextIterator(run.span16(), 0, run.length()));

    if (glyphOverflow)
        builder.expandGlyphOverflow(*glyphOverflow);

    if (result.glyphBuffer.isEmpty())
        return result;

    builder.applySpacing();
    builder.applyVisibilityRules();
    builder.removeLigaturePlaceholders();
    if (result.glyphBuffer.isEmpty())
        return result;

    if (run.rtl())
        builder.finishRightToLeft();
    return result;
}

SimpleTextBuilder::SimpleTextBuilder(const FontCascade& fontCascade, const TextRun& run, ForTextEmphasis forTextEmphasis, bool computesGlyphBounds, ShapedText& result)
    : m_fontCascade(fontCascade)
    , m_run(run)
    , m_result(result)
    , m_glyphBuffer(result.glyphBuffer)
    , m_expansion(run, TextExpansion::Order::Logical)
    , m_forTextEmphasis(forTextEmphasis == ForTextEmphasis::Yes)
    , m_glyphBounds(computesGlyphBounds ? std::make_optional(MeasuredGlyphBounds { }) : std::nullopt)
{
}

void SimpleTextBuilder::addGlyph(Glyph glyph, const Font& font, float width, unsigned characterIndex, char32_t character)
{
    m_glyphBuffer.add(glyph, font, width, characterIndex);

    // These 0 glyphs are needed by shapers if the source text has surrogate pairs.
    // However, CTFontTransformGlyphs() can't delete these 0 glyphs from the shaped text,
    // so we shouldn't add them in the first place if we're using that shaping routine.
    // Any other shaping routine should delete these glyphs from the shaped text.
    if (!U_IS_BMP(character))
        m_glyphBuffer.add(0, font, 0, characterIndex + 1);
}

void SimpleTextBuilder::transformFontRange(unsigned nextCharacterIndex)
{
    if (m_rangeFirstGlyph == m_glyphBuffer.size())
        return;

#if ASSERT_ENABLED
    for (unsigned i = m_rangeFirstGlyph; i < m_glyphBuffer.size(); ++i)
        ASSERT(&m_glyphBuffer.fontAt(i) == m_rangeFont);
#endif

    auto rangeWidth = [&] {
        float result = 0;
        for (auto advance : m_glyphBuffer.advances(m_rangeFirstGlyph))
            result += width(advance);
        return result;
    };

    auto widthBefore = rangeWidth();
    auto initialAdvance = Ref { *m_rangeFont }->applyTransforms(m_glyphBuffer, m_rangeFirstGlyph, m_rangeFirstCharacter, m_fontCascade.enableKerning(), m_fontCascade.requiresShaping(), m_fontCascade.fontDescription().usedLocale(), m_run.text(), m_run.direction());

    auto advances = m_glyphBuffer.advances();
    auto origins = m_glyphBuffer.origins();
    for (unsigned i = m_rangeFirstGlyph; i < m_glyphBuffer.size(); ++i) {
        setHeight(advances[i], -height(advances[i]));
        setY(origins[i], -y(origins[i]));

        auto characterIndex = m_glyphBuffer.uncheckedStringOffsetAt(i);
        auto iterator = std::ranges::lower_bound(m_rangeCharactersTreatedAsSpace, characterIndex, { }, &CharacterTreatedAsSpace::index);
        if (iterator != m_rangeCharactersTreatedAsSpace.end() && iterator->index == characterIndex)
            setWidth(advances[i], iterator->advance);
    }
    m_rangeCharactersTreatedAsSpace.clear();

    m_result.width += rangeWidth() - widthBefore;
    applyInitialAdvance(initialAdvance);

    m_rangeFirstCharacter = nextCharacterIndex;
    m_rangeFirstGlyph = m_glyphBuffer.size();
}

void SimpleTextBuilder::applyInitialAdvance(GlyphBufferAdvance initialAdvance)
{
    if (m_glyphBuffer.size() <= m_rangeFirstGlyph)
        return;

    if (m_run.rtl()) {
        if (m_rangeFirstGlyph) {
            m_glyphBuffer.expandAdvance(m_rangeFirstGlyph, m_leftInitialAdvance);
            m_result.width += width(m_leftInitialAdvance);
        }
        m_leftInitialAdvance = initialAdvance;
        return;
    }

    if (m_rangeFirstGlyph) {
        m_glyphBuffer.expandAdvance(m_rangeFirstGlyph - 1, initialAdvance);
        m_result.width += width(initialAdvance);
    } else
        m_glyphBuffer.expandInitialAdvance(initialAdvance);
}

static RefPtr<Font> applyTextSpacingTrimIfNeeded(GlyphData& glyphData, char32_t character, TextSpacingTrim textSpacingTrim)
{
    if (textSpacingTrim.isSpaceAll() || !glyphData.font)
        return nullptr;
    TextSpacing::CharactersData charactersData = { .currentCharacter = character, .currentCharacterClass = TextSpacing::characterClass(character) };
    if (RefPtr halfWidthFont = TextSpacing::getHalfWidthFontIfNeeded(*protect(glyphData.font), textSpacingTrim, charactersData)) {
        glyphData.font = halfWidthFont.get();
        return halfWidthFont;
    }
    return nullptr;
}

void SimpleTextBuilder::includeInGlyphBounds(Glyph glyph, const Font& font, unsigned characterIndex, float glyphWidth)
{
    if (!m_glyphBounds)
        return;
    auto bounds = font.boundsForGlyph(glyph);
    if (!characterIndex)
        m_glyphBounds->firstGlyphLeftOverflow = -bounds.x();
    m_glyphBounds->lastGlyphRightOverflow = bounds.maxX() - glyphWidth;
    m_glyphBounds->bounds.includeVertically(bounds);
}

void SimpleTextBuilder::expandGlyphOverflow(GlyphOverflow& overflow) const
{
    m_glyphBounds->bounds.expandOverflow(overflow, m_fontCascade.metricsOfPrimaryFont(), m_glyphBounds->firstGlyphLeftOverflow, m_glyphBounds->lastGlyphRightOverflow);
}

template<typename TextIterator>
inline void SimpleTextBuilder::shape(TextIterator&& textIterator)
{
    // The core logic here needs to match FontCascade::widthForTextUsingSimplifiedMeasuring()
    auto& fontDescription = m_fontCascade.fontDescription();
    Ref primaryFont = m_fontCascade.primaryFont();
    m_rangeFont = primaryFont.ptr();
    SmallCapsSynthesis smallCapsSynthesis(fontDescription);

    char32_t character = 0;
    unsigned clusterLength = 0;
    for (; textIterator.consume(character, clusterLength); textIterator.advance(clusterLength)) {
        // FIXME: Should we replace unpaired surrogates with the object replacement character?
        // Should we do this before or after shaping? What does a shaper do with an unpaired surrogate?
        unsigned characterIndex = textIterator.currentIndex();
        m_lastCharacterIndex = characterIndex;
        m_containsTabs |= character == tabCharacter;

        auto addDeletedGlyph = [&] {
            transformFontRange(characterIndex);
            m_rangeFont = primaryFont.ptr();
            addGlyph(deletedGlyph, primaryFont, 0, characterIndex, character);
        };

        bool isDefaultIgnorable = isDefaultIgnorableCodePoint(character);
        if (isDefaultIgnorable && TextRenderingPolicies::skipsDefaultIgnorableCharacters()) {
            addDeletedGlyph();
            continue;
        }

        auto glyphData = m_fontCascade.glyphDataForCharacter(character, false, FontVariant::Normal);
        RefPtr halfWidthFont = applyTextSpacingTrimIfNeeded(glyphData, character, fontDescription.textSpacingTrim());

        RefPtr font = glyphData.font ? glyphData.font.get() : primaryFont.ptr();
        auto characterToWrite = character;
        smallCapsSynthesis.setCurrentCharacter(font, character);
        if (smallCapsSynthesis.isSynthesizing())
            font = &smallCapsSynthesis.fontForCurrentCharacter();
        if (smallCapsSynthesis.isCurrentCharacterSmall())
            characterToWrite = SmallCapsSynthesis::capitalIgnoringLanguageAndContext(character).value_or(character);
        if (m_run.rtl())
            characterToWrite = TextRenderingPolicies::mirrorCharacterIfNeeded(characterToWrite);

        if (font != m_rangeFont) {
            transformFontRange(characterIndex);
            m_rangeFont = font;
        }

        Glyph glyph = glyphData.glyph;
        if (glyphData.font.get() != font || character != characterToWrite)
            glyph = font->glyphForCharacter(characterToWrite);

        if (!glyph && isDefaultIgnorable) {
            addDeletedGlyph();
            continue;
        }

        auto width = font->widthForGlyph(glyph);
        if (TextRenderingPolicies::treatAsSpace(characterToWrite))
            m_rangeCharactersTreatedAsSpace.append({ static_cast<GlyphBufferStringOffset>(characterIndex), characterToWrite == tabCharacter ? width : font->spaceWidth() });

        includeInGlyphBounds(glyph, *font, characterIndex, width);

        if (m_forTextEmphasis && !FontCascade::canReceiveTextEmphasis(characterToWrite))
            glyph = deletedGlyph;

        addGlyph(glyph, *font, width, characterIndex, characterToWrite);
        m_result.width += width;
    }
    transformFontRange(textIterator.currentIndex());
}

void SimpleTextBuilder::applyHorizontalGlyphStretch()
{
    if (m_run.spacing().horizontalGlyphStretch == 1)
        return;

    for (unsigned i = 0; i < m_glyphBuffer.size(); ++i) {
        // All characters' advances get stretched, except apparently tab characters...
        // This doesn't make much sense, because even tab characters get letter-spacing...
        auto characterIndex = m_glyphBuffer.checkedStringOffsetAt(i, m_run.length());
        if (characterIndex && m_run[*characterIndex] == tabCharacter)
            continue;

        auto currentAdvance = width(m_glyphBuffer.advanceAt(i));
        auto addedWidth = currentAdvance * m_run.spacing().horizontalGlyphStretch - currentAdvance;
        m_glyphBuffer.expandAdvance(i, addedWidth);
        m_result.width += addedWidth;
    }
}

void SimpleTextBuilder::applySpacing()
{
    auto textAutospace = m_fontCascade.fontDescription().textAutospace();
    if (!m_fontCascade.hasExtraSpacing(m_run, m_expansion.remaining()) && !m_containsTabs && m_run.spacing().horizontalGlyphStretch == 1 && textAutospace.isNoAutospace())
        return;

    Vector<std::optional<GlyphRange>> glyphRanges(FillWith { }, m_run.length(), std::nullopt);
    Vector<float> characterWidths(FillWith { }, m_run.length(), 0);
    for (unsigned i = 0; i < m_glyphBuffer.size(); ++i) {
        auto characterIndex = m_glyphBuffer.checkedStringOffsetAt(i, m_run.length());
        if (!characterIndex)
            continue;
        characterWidths[*characterIndex] += width(m_glyphBuffer.advanceAt(i));
        auto& glyphRange = glyphRanges[*characterIndex];
        glyphRange = { glyphRange ? glyphRange->first : i, i };
    }

    applyHorizontalGlyphStretch();

    auto previousCharacterClass = m_run.spacing().textSpacingState.lastCharacterClassFromPreviousRun;
    float position = m_run.spacing().xPos;
    for (unsigned characterIndex = 0; characterIndex < m_run.length(); ++characterIndex) {
        auto glyphRange = glyphRanges[characterIndex];
        if (!glyphRange)
            continue;

        auto addedWidth = applySpacing(characterIndex, *glyphRange, position);
        if (!textAutospace.isNoAutospace())
            previousCharacterClass = applyTextAutospace(characterIndex, *glyphRange, previousCharacterClass);

        // This isn't quite perfect, because we may come across a tab character in between two glyphs which both report to correspond to a previous character.
        // But the fundamental concept of tabs isn't really compatible with complex text shaping. Getting the position right would take O(n^2),
        // since this iterates across the string rather than the glyphs, and strings with tabs are often long.
        position += characterWidths[characterIndex] + addedWidth;
    }
}

float SimpleTextBuilder::applySpacing(unsigned characterIndex, GlyphRange glyphRange, float position)
{
    auto character = m_run[characterIndex];
    bool isTabWithTabStops = character == tabCharacter && m_run.spacing().tabSize;

    float spacing = 0;
    if (isTabWithTabStops)
        spacing = m_fontCascade.tabWidth(protect(m_glyphBuffer.fontAt(glyphRange.last)), *m_run.spacing().tabSize, position) - width(m_glyphBuffer.advanceAt(glyphRange.last));

    TextExpansion::Amounts expansion;
    if (m_fontCascade.hasExtraSpacing(m_run, m_expansion.remaining())) {
        // This is a heuristic to determine if the character is non-visible. Non-visible characters don't get letter-spacing.
        float baseWidth = 0;
        for (unsigned i = glyphRange.first; i <= glyphRange.last; ++i)
            baseWidth += width(m_glyphBuffer.advanceAt(i));
        if (baseWidth)
            spacing += m_fontCascade.letterSpacing();

        if (TextRenderingPolicies::treatAsSpace(character) && !isTabWithTabStops && (characterIndex || character == noBreakSpace))
            spacing += m_fontCascade.wordSpacing();

        bool isFirstCharacter = !characterIndex;
        bool isLastCharacter = characterIndex == m_lastCharacterIndex;
        expansion = m_expansion.expand(character, m_run.ltr() ? isFirstCharacter : isLastCharacter, m_run.ltr() ? isLastCharacter : isFirstCharacter);
        spacing += expansion.right;
    }

    m_result.width += spacing;
    m_glyphBuffer.expandAdvance(glyphRange.last, spacing);

    if (expansion.left) {
        // This widens the glyph to the left, if there is one.
        if (m_run.ltr()) {
            m_result.width += expansion.left;
            if (glyphRange.first)
                m_glyphBuffer.expandAdvance(glyphRange.first - 1, expansion.left);
            else
                m_glyphBuffer.expandAdvanceToLogicalRight(0, expansion.left);
        } else if (glyphRange.last + 1 < m_glyphBuffer.size()) {
            m_result.width += expansion.left;
            m_glyphBuffer.expandAdvance(glyphRange.last + 1, expansion.left);
        } else
            m_leftExpansion = expansion.left;
    }

    return spacing + expansion.left;
}

TextSpacing::CharacterClass SimpleTextBuilder::applyTextAutospace(unsigned characterIndex, GlyphRange glyphRange, TextSpacing::CharacterClass previousCharacterClass)
{
    auto& fontDescription = m_fontCascade.fontDescription();
    auto characterClass = TextSpacing::characterClass(m_run.text().codePointAt(characterIndex));
    if (fontDescription.textAutospace().shouldApplySpacing(characterClass, previousCharacterClass)) {
        auto spacing = TextAutospace::textAutospaceSize(m_glyphBuffer.fontAt(glyphRange.first));
        m_glyphBuffer.expandAdvanceToLogicalRight(glyphRange.first, spacing);
        m_result.width += spacing;
    }
    return characterClass;
}

void SimpleTextBuilder::applyVisibilityRules()
{
    float yPosition = height(m_glyphBuffer.initialAdvance());
    for (unsigned i = 0; i < m_glyphBuffer.size(); yPosition += height(m_glyphBuffer.advanceAt(i)), ++i) {
        auto characterIndex = m_glyphBuffer.checkedStringOffsetAt(i, m_run.length());
        if (!characterIndex)
            continue;

        // FIXME: It's technically wrong to change an advance here, because this is after initial advances have been
        // applied. If the last glyph in a font range needs a new advance, but the next range has an initial advance, the
        // initial advance should be applied to the new advance rather than lost.
        switch (controlCharacterDisplay(m_run[*characterIndex])) {
        case ControlCharacterDisplay::Normal:
            break;
        case ControlCharacterDisplay::SpaceGlyph:
            // FIXME: It isn't quite right to use the space glyph here, because the space character may be supposed to render with a totally unrelated font (because of fallback).
            if (auto spaceGlyph = m_glyphBuffer.fontAt(i).spaceGlyph())
                m_glyphBuffer.glyphs(i)[0] = spaceGlyph;
            break;
        case ControlCharacterDisplay::Invisible:
            m_glyphBuffer.makeGlyphInvisible(i);
            break;
        case ControlCharacterDisplay::Deleted:
            m_result.width -= width(m_glyphBuffer.advanceAt(i));
            m_glyphBuffer.deleteGlyphWithoutAffectingSize(i);
            break;
        case ControlCharacterDisplay::MissingGlyph: {
            constexpr GlyphBufferGlyph missingGlyph = 0;
            m_glyphBuffer.glyphs(i)[0] = missingGlyph;
            auto& advance = m_glyphBuffer.advanceAt(i);
            auto newWidth = protect(m_glyphBuffer.fontAt(i))->widthForGlyph(missingGlyph);
            m_result.width += newWidth - width(advance);
            setWidth(advance, newWidth);
            m_glyphBuffer.origins(i)[0] = makeGlyphBufferOrigin(0, -yPosition);
            break;
        }
        }
    }
}

void SimpleTextBuilder::removeLigaturePlaceholders()
{
    if (m_forTextEmphasis)
        return;

    for (unsigned i = m_glyphBuffer.size(); i--;) {
        if (m_glyphBuffer.glyphAt(i) != deletedGlyph || width(m_glyphBuffer.advanceAt(i)))
            continue;
        auto characterIndex = m_glyphBuffer.checkedStringOffsetAt(i, m_run.length());
        if (characterIndex && controlCharacterDisplay(m_run[*characterIndex]) == ControlCharacterDisplay::Normal)
            m_glyphBuffer.remove(i, 1);
    }
}

void SimpleTextBuilder::finishRightToLeft()
{
    m_glyphBuffer.expandInitialAdvance(m_leftInitialAdvance);
    m_glyphBuffer.expandInitialAdvance(m_leftExpansion);
    m_result.spaceToLeftOfGlyphsInRTL = width(m_leftInitialAdvance) + m_leftExpansion;

    // From logical to visual order.
    m_glyphBuffer.reverse(0, m_glyphBuffer.size());
}

} // namespace WebCore
