/*
 * Copyright (C) 2003-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2008 Holger Hans Peter Freyther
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
#include "WidthIterator.h"

#include "ControlCharacterDisplay.h"
#include "Font.h"
#include "FontCascade.h"
#include "FontCascadeInlines.h"
#include "FontInlines.h"
#include "GlyphBuffer.h"
#include "Latin1TextIterator.h"
#include "SmallCapsSynthesis.h"
#include "SurrogatePairAwareTextIterator.h"
#include "TextSpacing.h"
#include <algorithm>
#include <wtf/MathExtras.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/CharacterProperties.h>

namespace WebCore {

using namespace WTF::Unicode;

WidthIterator::WidthIterator(const FontCascade& fontCascade, const TextRun& run, bool accountForGlyphBounds, bool forTextEmphasis)
    : m_fontCascade(fontCascade)
    , m_run(run)
    , m_expansion(run, TextExpansion::Order::Logical)
    , m_glyphBounds(accountForGlyphBounds ? std::make_optional(MeasuredGlyphBounds { }) : std::nullopt)
    , m_direction(m_run.direction())
    , m_enableKerning(fontCascade.enableKerning())
    , m_requiresShaping(fontCascade.requiresShaping())
    , m_forTextEmphasis(forTextEmphasis)
{
}

struct OriginalAdvancesForCharacterTreatedAsSpace {
    explicit OriginalAdvancesForCharacterTreatedAsSpace(GlyphBufferStringOffset stringOffset, bool isSpace, Glyph glyph, float advance)
        : stringOffset(stringOffset)
        , characterIsSpace(isSpace)
        , glyph(glyph)
        , advance(advance)
    {
    }

    GlyphBufferStringOffset stringOffset { 0 };
    bool characterIsSpace { false };
    Glyph glyph { 0 };
    float advance { 0 };
};

inline auto WidthIterator::applyFontTransforms(GlyphBuffer& glyphBuffer, unsigned lastGlyphCount, const Font& font, CharactersTreatedAsSpace& charactersTreatedAsSpace) -> ApplyFontTransformsResult
{
    auto glyphBufferSize = glyphBuffer.size();
    ASSERT(lastGlyphCount <= glyphBufferSize);
    if (lastGlyphCount >= glyphBufferSize)
        return { 0, makeGlyphBufferAdvance() };

    auto advances = glyphBuffer.advances();
    float beforeWidth = 0;
    for (unsigned i = lastGlyphCount; i < glyphBufferSize; ++i)
        beforeWidth += width(advances[i]);

    auto initialAdvance = font.applyTransforms(glyphBuffer, lastGlyphCount, m_currentCharacterIndex, m_enableKerning, m_requiresShaping, m_fontCascade.fontDescription().usedLocale(), m_run.text(), direction());

    glyphBufferSize = glyphBuffer.size();
    advances = glyphBuffer.advances();

    auto origins = glyphBuffer.origins();
    for (unsigned i = lastGlyphCount; i < glyphBufferSize; ++i) {
        setHeight(advances[i], -height(advances[i]));
        setY(origins[i], -y(origins[i]));
    }

    for (unsigned i = lastGlyphCount; i < glyphBufferSize; ++i) {
        auto characterIndex = glyphBuffer.uncheckedStringOffsetAt(i);
        auto iterator = std::lower_bound(charactersTreatedAsSpace.begin(), charactersTreatedAsSpace.end(), characterIndex, [](const OriginalAdvancesForCharacterTreatedAsSpace& l, GlyphBufferStringOffset r) -> bool {
            return l.stringOffset < r;
        });
        if (iterator == charactersTreatedAsSpace.end() || iterator->stringOffset != characterIndex)
            continue;
        auto& originalAdvances = *iterator;
        // Compare against the glyph that went into shaping, not font.spaceGlyph(): text emphasis has already replaced
        // the space's glyph with deletedGlyph, and that space still needs its width reset.
        // Only keep the shaped advance for fonts that layout also knows to measure spaces in context for, see
        // FontCascade::shapingCanReplaceSpaceGlyph().
        bool shapingReplacedSpaceGlyph = originalAdvances.characterIsSpace && glyphBuffer.glyphAt(i) != originalAdvances.glyph;
        if (shapingReplacedSpaceGlyph && m_fontCascade.shapingCanReplaceSpaceGlyph(font))
            continue;
        setWidth(glyphBuffer.advanceAt(i), originalAdvances.advance);
    }
    charactersTreatedAsSpace.clear();

    float afterWidth = 0;
    for (unsigned i = lastGlyphCount; i < glyphBufferSize; ++i)
        afterWidth += width(advances[i]);

    return { afterWidth - beforeWidth, initialAdvance };
}

void WidthIterator::applyInitialAdvance(GlyphBuffer& glyphBuffer, GlyphBufferAdvance initialAdvance, unsigned lastGlyphCount)
{
    ASSERT(glyphBuffer.size() >= lastGlyphCount);

    if (glyphBuffer.size() <= lastGlyphCount)
        return;

    ASSERT(lastGlyphCount || (!width(m_leftoverInitialAdvance) && !height(m_leftoverInitialAdvance)));

    if (rtl() && lastGlyphCount) {
        glyphBuffer.expandAdvance(lastGlyphCount, m_leftoverInitialAdvance);
        m_runWidthSoFar += width(m_leftoverInitialAdvance);
        m_leftoverInitialAdvance = makeGlyphBufferAdvance();
    }

    if (rtl())
        m_leftoverInitialAdvance = initialAdvance;
    else {
        if (lastGlyphCount) {
            glyphBuffer.expandAdvance(lastGlyphCount - 1, initialAdvance);
            m_runWidthSoFar += width(initialAdvance);
        } else
            glyphBuffer.expandInitialAdvance(initialAdvance);
    }
}

static void addToGlyphBuffer(GlyphBuffer& glyphBuffer, Glyph glyph, const Font& font, float width, GlyphBufferStringOffset currentCharacterIndex, char32_t character)
{
    glyphBuffer.add(glyph, font, width, currentCharacterIndex);

    // These 0 glyphs are needed by shapers if the source text has surrogate pairs.
    // However, CTFontTransformGlyphs() can't delete these 0 glyphs from the shaped text,
    // so we shouldn't add them in the first place if we're using that shaping routine.
    // Any other shaping routine should delete these glyphs from the shaped text.
    if (!U_IS_BMP(character))
        glyphBuffer.add(0, font, 0, currentCharacterIndex + 1);
}

struct AdvanceInternalState {
    RefPtr<const Font> rangeFont; // The font the range is drawn with, after any small caps synthesis.
    GlyphBuffer& glyphBuffer;
    unsigned lastGlyphCount { 0 };
    CharactersTreatedAsSpace charactersTreatedAsSpace;
    unsigned currentCharacterIndex { 0 };

    AdvanceInternalState(GlyphBuffer& glyphBuffer, const Font& primaryFont, unsigned currentCharacterIndex)
        : rangeFont { &primaryFont }
        , glyphBuffer { glyphBuffer }
        , lastGlyphCount { glyphBuffer.size() }
        , currentCharacterIndex { currentCharacterIndex }
    {
    }
};

void WidthIterator::commitCurrentFontRange(AdvanceInternalState& advanceInternalState)
{
    // advanceInternalState.lastGlyphCount is only synced to advanceInternalState.glyphBuffer.size() at the end of this function itself and lastGlyphCount is initialized to glyphBuffer.size(), we just have anything to commit if the glyphBuffer has grown bigger than lastGlyphCount since the last time commitCurrentFontRange was called, otherwise there is notthing to be committed.
    if (advanceInternalState.lastGlyphCount == advanceInternalState.glyphBuffer.size())
        return;

#if ASSERT_ENABLED
    ASSERT(advanceInternalState.rangeFont);
    for (unsigned i = advanceInternalState.lastGlyphCount; i < advanceInternalState.glyphBuffer.size(); ++i)
        ASSERT(&advanceInternalState.glyphBuffer.fontAt(i) == advanceInternalState.rangeFont);
#endif

    auto applyFontTransformsResult = applyFontTransforms(advanceInternalState.glyphBuffer, advanceInternalState.lastGlyphCount, Ref { *advanceInternalState.rangeFont }, advanceInternalState.charactersTreatedAsSpace);
    m_runWidthSoFar += applyFontTransformsResult.additionalAdvance;
    applyInitialAdvance(advanceInternalState.glyphBuffer, applyFontTransformsResult.initialAdvance, advanceInternalState.lastGlyphCount);
    m_currentCharacterIndex = advanceInternalState.currentCharacterIndex;

    advanceInternalState.lastGlyphCount = advanceInternalState.glyphBuffer.size();
}

void WidthIterator::commitIgnorable(char32_t characterToWrite, AdvanceInternalState& advanceInternalState, const Font& primaryFont)
{
    commitCurrentFontRange(advanceInternalState);
    addToGlyphBuffer(advanceInternalState.glyphBuffer, deletedGlyph, primaryFont, 0, advanceInternalState.currentCharacterIndex, characterToWrite);
    advanceInternalState.rangeFont = &primaryFont;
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

void WidthIterator::includeGlyphInBounds(Glyph glyph, const Font& font, unsigned characterIndex, float glyphWidth)
{
    if (!m_glyphBounds)
        return;
    auto bounds = font.boundsForGlyph(glyph);
    if (!characterIndex)
        m_glyphBounds->firstGlyphLeftOverflow = -bounds.x();
    m_glyphBounds->lastGlyphRightOverflow = bounds.maxX() - glyphWidth;
    m_glyphBounds->bounds.includeVertically(bounds);
}

void WidthIterator::expandGlyphOverflow(GlyphOverflow& overflow) const
{
    ASSERT(m_glyphBounds);
    m_glyphBounds->bounds.expandOverflow(overflow, m_fontCascade.metricsOfPrimaryFont(), m_glyphBounds->firstGlyphLeftOverflow, m_glyphBounds->lastGlyphRightOverflow);
}

template <typename TextIterator>
inline void WidthIterator::advanceInternal(TextIterator& textIterator, GlyphBuffer& glyphBuffer)
{
    // The core logic here needs to match FontCascade::widthForTextUsingSimplifiedMeasuring()
    auto& fontDescription = m_fontCascade.fontDescription();
    Ref primaryFont = m_fontCascade.primaryFont();
    AdvanceInternalState advanceInternalState(glyphBuffer, primaryFont, textIterator.currentIndex());
    SmallCapsSynthesis smallCapsSynthesis(fontDescription);

    char32_t character = 0;
    float width = 0;
    unsigned clusterLength = 0;
    // We are iterating in string order, not glyph order. Compare this to ComplexTextController::adjustGlyphsAndAdvances()
    while (textIterator.consume(character, clusterLength)) {
        // FIXME: Should we replace unpaired surrogates with the object replacement character?
        // Should we do this before or after shaping? What does a shaper do with an unpaired surrogate?
        m_containsTabs |= character == tabCharacter;
        advanceInternalState.currentCharacterIndex = textIterator.currentIndex();
        unsigned advanceLength = clusterLength;
        if (advanceInternalState.currentCharacterIndex + advanceLength == m_run.length())
            m_lastCharacterIndex = advanceInternalState.currentCharacterIndex;
        bool isDefaultIgnorable = isDefaultIgnorableCodePoint(character);

        char32_t characterToWrite = character;

        auto advanceToNextCharacter = [&] {
            textIterator.advance(advanceLength);
            advanceInternalState.currentCharacterIndex = textIterator.currentIndex();
        };

        if (isDefaultIgnorable && TextRenderingPolicies::skipsDefaultIgnorableCharacters()) {
            commitIgnorable(character, advanceInternalState, primaryFont);
            advanceToNextCharacter();
            continue;
        }
        auto glyphData = m_fontCascade.glyphDataForCharacter(character, false, FontVariant::Normal);

        RefPtr halfWidthFont = applyTextSpacingTrimIfNeeded(glyphData, character, fontDescription.textSpacingTrim());

        RefPtr font = glyphData.font ? glyphData.font.get() : primaryFont.ptr();
        smallCapsSynthesis.setCurrentCharacter(font, character);
        if (smallCapsSynthesis.isSynthesizing())
            font = &smallCapsSynthesis.fontForCurrentCharacter();
        if (smallCapsSynthesis.isCurrentCharacterSmall())
            characterToWrite = SmallCapsSynthesis::capitalIgnoringLanguageAndContext(character).value_or(character);

        if (font != advanceInternalState.rangeFont) {
            commitCurrentFontRange(advanceInternalState);
            advanceInternalState.rangeFont = WTF::move(font);
        }

        if (rtl())
            characterToWrite = TextRenderingPolicies::mirrorCharacterIfNeeded(characterToWrite);

        Glyph glyph = glyphData.glyph;
        if (glyphData.font.get() != advanceInternalState.rangeFont || character != characterToWrite)
            glyph = Ref { *advanceInternalState.rangeFont }->glyphForCharacter(characterToWrite);

        bool isIgnorable = !glyph && isDefaultIgnorable;
        if (isIgnorable) {
            commitIgnorable(characterToWrite, advanceInternalState, primaryFont);
            advanceToNextCharacter();
            continue;
        }

        Ref currentRangeFont = *advanceInternalState.rangeFont;

        width = currentRangeFont->widthForGlyph(glyph);

        includeGlyphInBounds(glyph, currentRangeFont, advanceInternalState.currentCharacterIndex, width);

        if (m_forTextEmphasis && !FontCascade::canReceiveTextEmphasis(characterToWrite))
            glyph = deletedGlyph;

        if (TextRenderingPolicies::treatAsSpace(characterToWrite))
            advanceInternalState.charactersTreatedAsSpace.constructAndAppend(advanceInternalState.currentCharacterIndex, characterToWrite == space, glyph, characterToWrite == tabCharacter ? width : currentRangeFont->spaceWidth());

        addToGlyphBuffer(glyphBuffer, glyph, currentRangeFont, width, advanceInternalState.currentCharacterIndex, characterToWrite);

        advanceToNextCharacter();

        m_runWidthSoFar += width;
    }
    commitCurrentFontRange(advanceInternalState);
}

auto WidthIterator::calculateAdditionalWidth(GlyphBuffer& glyphBuffer, GlyphBufferStringOffset currentCharacterIndex, unsigned leadingGlyphIndex, unsigned trailingGlyphIndex, float position) -> AdditionalWidth
{
    float leftAdditionalWidth = 0;
    float rightAdditionalWidth = 0;
    TextExpansion::Amounts expansion;

    auto character = m_run[currentCharacterIndex];

    if (character == tabCharacter && m_run.spacing().tabSize) {
        Ref font = glyphBuffer.fontAt(trailingGlyphIndex);
        auto newWidth = m_fontCascade.tabWidth(font, *m_run.spacing().tabSize, position);
        auto currentWidth = width(glyphBuffer.advanceAt(trailingGlyphIndex));
        rightAdditionalWidth += newWidth - currentWidth;
    }

    if (m_fontCascade.hasExtraSpacing(m_run, m_expansion.remaining())) {
        bool treatAsSpace = TextRenderingPolicies::treatAsSpace(character);

        // This is a heuristic to determine if the character is non-visible. Non-visible characters don't get letter-spacing.
        float baseWidth = 0;
        for (unsigned i = leadingGlyphIndex; i <= trailingGlyphIndex; ++i)
            baseWidth += width(glyphBuffer.advanceAt(i));
        if (baseWidth)
            rightAdditionalWidth += m_fontCascade.letterSpacing();

        if (treatAsSpace && (character != tabCharacter || !m_run.spacing().tabSize) && (currentCharacterIndex || character == noBreakSpace) && m_fontCascade.wordSpacing())
            rightAdditionalWidth += m_fontCascade.wordSpacing();

        bool isLeftmostCharacter = !currentCharacterIndex;
        bool isRightmostCharacter = m_lastCharacterIndex && currentCharacterIndex == static_cast<GlyphBufferStringOffset>(*m_lastCharacterIndex);
        if (rtl())
            std::swap(isLeftmostCharacter, isRightmostCharacter);
        expansion = m_expansion.expand(character, isLeftmostCharacter, isRightmostCharacter);
    }

    return { leftAdditionalWidth, rightAdditionalWidth, expansion.left, expansion.right };
}

struct GlyphIndexRange {
    // This means the character got expanded to glyphs inside the GlyphBuffer at indices [leadingGlyphIndex, trailingGlyphIndex].
    unsigned leadingGlyphIndex;
    unsigned trailingGlyphIndex;
};

void WidthIterator::applyAdditionalWidth(GlyphBuffer& glyphBuffer, GlyphIndexRange glyphIndexRange, float leftAdditionalWidth, float rightAdditionalWidth, float leftExpansionAdditionalWidth, float rightExpansionAdditionalWidth)
{
    leftAdditionalWidth += leftExpansionAdditionalWidth;
    rightAdditionalWidth += rightExpansionAdditionalWidth;

    m_runWidthSoFar += leftAdditionalWidth;
    m_runWidthSoFar += rightAdditionalWidth;

    if (leftAdditionalWidth) {
        if (ltr()) {
            // Left additional width in LTR means the previous (leading) glyph's right side gets expanded.
            auto leadingGlyphIndex = glyphIndexRange.leadingGlyphIndex;
            if (leadingGlyphIndex)
                glyphBuffer.expandAdvance(leadingGlyphIndex - 1, leftAdditionalWidth);
            else
                glyphBuffer.expandAdvanceToLogicalRight(0, leftAdditionalWidth);
        } else {
            // Left additional width in RTL means the next (trailing) glyph's right side gets expanded.
            auto trailingGlyphIndex = glyphIndexRange.trailingGlyphIndex;
            if (trailingGlyphIndex + 1 < glyphBuffer.size())
                glyphBuffer.expandAdvance(trailingGlyphIndex + 1, leftAdditionalWidth);
            else {
                m_leftoverJustificationWidth = leftAdditionalWidth;
                // We can't actually add in this width just yet.
                // Add it in when the client calls advance() again or finalize().
                m_runWidthSoFar -= m_leftoverJustificationWidth;
            }
        }
    }

    if (rightAdditionalWidth) {
        // Right additional width means the current glyph's right side gets expanded. This is true for both LTR and RTL.
        glyphBuffer.expandAdvance(glyphIndexRange.trailingGlyphIndex, rightAdditionalWidth);
    }
}

struct CharacterToGlyphMapping {
    Vector<std::optional<GlyphIndexRange>> characterIndexToGlyphIndexRange;
    Vector<float> advanceWidths;

    CharacterToGlyphMapping(unsigned length)
        : characterIndexToGlyphIndexRange(FillWith { }, length, std::nullopt)
        , advanceWidths(FillWith { }, length, 0)
    {
    }
};

static CharacterToGlyphMapping buildCharacterToGlyphMapping(const GlyphBuffer& glyphBuffer, unsigned glyphBufferStartIndex, unsigned runLength)
{
    CharacterToGlyphMapping mapping(runLength);
    for (unsigned glyphIndex = glyphBufferStartIndex; glyphIndex < glyphBuffer.size(); ++glyphIndex) {
        auto stringOffset = glyphBuffer.checkedStringOffsetAt(glyphIndex, runLength);
        if (!stringOffset)
            continue;
        mapping.advanceWidths[stringOffset.value()] += width(glyphBuffer.advanceAt(glyphIndex));
        auto& glyphIndexRange = mapping.characterIndexToGlyphIndexRange[stringOffset.value()];
        if (glyphIndexRange)
            glyphIndexRange->trailingGlyphIndex = glyphIndex;
        else
            glyphIndexRange = { { glyphIndex, glyphIndex } };
    }
    return mapping;
}

void WidthIterator::applyHorizontalGlyphStretch(GlyphBuffer& glyphBuffer, unsigned glyphBufferStartIndex)
{
    if (m_run.spacing().horizontalGlyphStretch == 1)
        return;

    for (unsigned glyphIndex = glyphBufferStartIndex; glyphIndex < glyphBuffer.size(); ++glyphIndex) {
        // All characters' advances get stretched, except apparently tab characters...
        // This doesn't make much sense, because even tab characters get letter-spacing...
        auto stringOffset = glyphBuffer.checkedStringOffsetAt(glyphIndex, m_run.length());
        if (stringOffset && m_run[stringOffset.value()] == tabCharacter)
            continue;

        auto currentAdvance = width(glyphBuffer.advanceAt(glyphIndex));
        auto newAdvance = currentAdvance * m_run.spacing().horizontalGlyphStretch;
        glyphBuffer.expandAdvance(glyphIndex, newAdvance - currentAdvance);
        m_runWidthSoFar += newAdvance - currentAdvance;
    }
}

TextSpacing::CharacterClass WidthIterator::applyTextAutospaceIfNeededAndGetCharacterClass(GlyphBuffer& glyphBuffer, const TextAutospace& textAutospace, unsigned characterIndex, GlyphIndexRange glyphIndexRange, TextSpacing::CharacterClass previousCharacterClass)
{
    if (textAutospace.isNoAutospace())
        return TextSpacing::CharacterClass::Undefined;

    auto currentCharacterClass = TextSpacing::characterClass(m_run.text().codePointAt(characterIndex));
    if (textAutospace.shouldApplySpacing(currentCharacterClass, previousCharacterClass)) {
        auto textAutospaceSpacing = TextAutospace::textAutospaceSize(glyphBuffer.fontAt(glyphIndexRange.leadingGlyphIndex));
        glyphBuffer.expandAdvanceToLogicalRight(glyphIndexRange.leadingGlyphIndex, textAutospaceSpacing);
        m_runWidthSoFar += textAutospaceSpacing;
    }
    return currentCharacterClass;
}

void WidthIterator::applyExtraSpacingAfterShaping(GlyphBuffer& glyphBuffer, unsigned characterStartIndex, unsigned glyphBufferStartIndex, unsigned characterDestinationIndex, float startingRunWidth)
{
    auto [characterIndexToGlyphIndexRange, advanceWidths] = buildCharacterToGlyphMapping(glyphBuffer, glyphBufferStartIndex, m_run.length());
    applyHorizontalGlyphStretch(glyphBuffer, glyphBufferStartIndex);

    auto previousCharacterClass = m_run.spacing().textSpacingState.lastCharacterClassFromPreviousRun;
    float position = m_run.spacing().xPos + startingRunWidth;
    auto textAutospace = m_fontCascade.fontDescription().textAutospace();
    for (auto characterIndex = characterStartIndex; characterIndex < characterDestinationIndex; ++characterIndex) {
        auto& glyphIndexRange = characterIndexToGlyphIndexRange[characterIndex];
        if (!glyphIndexRange)
            continue;

        auto width = calculateAdditionalWidth(glyphBuffer, characterIndex, glyphIndexRange->leadingGlyphIndex, glyphIndexRange->trailingGlyphIndex, position);
        applyAdditionalWidth(glyphBuffer, glyphIndexRange.value(), width.left, width.right, width.leftExpansion, width.rightExpansion);

        previousCharacterClass = applyTextAutospaceIfNeededAndGetCharacterClass(glyphBuffer, textAutospace, characterIndex, *glyphIndexRange, previousCharacterClass);

        // This isn't quite perfect, because we may come across a tab character in between two glyphs which both report to correspond to a previous character.
        // But, the fundamental concept of tabs isn't really compatible with complex text shaping, so this is probably okay.
        // We can probably just do the best we can here.
        // The only alternative, to calculate this position in glyph-space rather than character-space,
        // is O(n^2) because we're iterating across the string here, rather than glyphs, so we can't keep the calculation up-to-date,
        // which means calculateAdditionalWidth() would have to calculate the result from scratch whenever it's needed.
        // And we can't do some sort of prefix-sum thing because applyAdditionalWidth() would modify the values,
        // so updating the data structure each turn of this loop would also end up being O(n^2).
        // Unfortunately, strings with tabs are more likely to be long data-table kind of strings, which means O(n^2) is not acceptable.
        // Also, even if we did the O(n^2) thing, there would still be cases that wouldn't be perfect
        // (because the fundamental concept of tabs isn't really compatible with complex text shaping),
        // so let's choose the fast-wrong approach here instead of the slow-wrong approach.
        position += advanceWidths[characterIndex]
            + width.left
            + width.right
            + width.leftExpansion
            + width.rightExpansion;
    }
}

bool WidthIterator::characterCanUseSimplifiedTextMeasuring(char32_t codePoint)
{
    switch (controlCharacterDisplay(codePoint)) {
    case ControlCharacterDisplay::SpaceGlyph:
        return true;
    case ControlCharacterDisplay::Invisible:
    case ControlCharacterDisplay::Deleted:
    case ControlCharacterDisplay::MissingGlyph:
        return false;
    case ControlCharacterDisplay::Normal:
        break;
    }

    return codePoint != noBreakSpace && codePoint != mediumShade && codePoint < HiraganaLetterSmallA;
}

void WidthIterator::applyCSSVisibilityRules(GlyphBuffer& glyphBuffer, unsigned glyphBufferStartIndex)
{
    float yPosition = height(glyphBuffer.initialAdvance());

    auto clobberGlyph = [&](auto index, auto newGlyph) {
        glyphBuffer.glyphs(index)[0] = newGlyph;
    };

    // FIXME: It's technically wrong to call clobberAdvance or deleteGlyph here, because this is after initialAdvances have been
    // applied. If the last glyph in a run needs to have its advance clobbered, but the next run has an initial advance, we need
    // to apply the initial advance on the new clobbered advance, rather than clobbering the initial advance entirely.

    auto clobberAdvance = [&](auto index, auto newAdvance) {
        auto advanceBeforeClobbering = glyphBuffer.advanceAt(index);
        glyphBuffer.advances(index)[0] = makeGlyphBufferAdvance(newAdvance, height(advanceBeforeClobbering));
        m_runWidthSoFar += width(glyphBuffer.advanceAt(index)) - width(advanceBeforeClobbering);
        glyphBuffer.origins(index)[0] = makeGlyphBufferOrigin(0, -yPosition);
    };

    auto deleteGlyph = [&](auto index) {
        m_runWidthSoFar -= width(glyphBuffer.advanceAt(index));
        glyphBuffer.deleteGlyphWithoutAffectingSize(index);
    };

    auto makeGlyphInvisible = [&](auto index) {
        glyphBuffer.makeGlyphInvisible(index);
    };

    for (unsigned i = glyphBufferStartIndex; i < glyphBuffer.size(); yPosition += height(glyphBuffer.advanceAt(i)), ++i) {
        auto stringOffset = glyphBuffer.checkedStringOffsetAt(i, m_run.length());
        if (!stringOffset)
            continue;
        auto characterResponsibleForThisGlyph = m_run[stringOffset.value()];

        switch (controlCharacterDisplay(characterResponsibleForThisGlyph)) {
        case ControlCharacterDisplay::Normal:
            break;
        case ControlCharacterDisplay::SpaceGlyph:
            ASSERT(glyphBuffer.fonts(i)[0]);
            // FIXME: It isn't quite right to use the space glyph here, because the space character may be supposed to render with a totally unrelated font (because of fallback).
            // Instead, we should probably somehow have the caller pass in a Font/glyph pair to use in this situation.
            if (auto spaceGlyph = glyphBuffer.fontAt(i).spaceGlyph())
                clobberGlyph(i, spaceGlyph);
            break;
        case ControlCharacterDisplay::Invisible:
            makeGlyphInvisible(i);
            break;
        case ControlCharacterDisplay::Deleted:
            deleteGlyph(i);
            break;
        case ControlCharacterDisplay::MissingGlyph: {
            GlyphBufferGlyph missingGlyph = 0;
            clobberGlyph(i, missingGlyph);
            clobberAdvance(i, protect(glyphBuffer.fontAt(i))->widthForGlyph(missingGlyph));
            break;
        }
        }
    }
}

void WidthIterator::removeLigaturePlaceholders(GlyphBuffer& glyphBuffer, unsigned glyphBufferStartIndex) const
{
    if (m_forTextEmphasis)
        return;

    for (unsigned i = glyphBuffer.size(); i > glyphBufferStartIndex; --i) {
        unsigned index = i - 1;
        if (glyphBuffer.glyphAt(index) != deletedGlyph || width(glyphBuffer.advanceAt(index)))
            continue;
        auto stringOffset = glyphBuffer.checkedStringOffsetAt(index, m_run.length());
        if (stringOffset && controlCharacterDisplay(m_run[*stringOffset]) == ControlCharacterDisplay::Normal)
            glyphBuffer.remove(index, 1);
    }
}

void WidthIterator::finalize(GlyphBuffer& buffer)
{
    ASSERT(rtl() || !m_leftoverJustificationWidth);
    // In LTR these do nothing. In RTL, these add left width by moving the whole run to the right.
    buffer.expandInitialAdvance(m_leftoverInitialAdvance);
    m_runWidthSoFar += width(m_leftoverInitialAdvance);
    buffer.expandInitialAdvance(m_leftoverJustificationWidth);
    m_runWidthSoFar += m_leftoverJustificationWidth;
    m_leftoverJustificationWidth = 0;
}

void WidthIterator::advance(unsigned offset, GlyphBuffer& glyphBuffer)
{
    m_containsTabs = false;
    unsigned length = m_run.length();

    if (offset > length)
        offset = length;

    if (m_currentCharacterIndex >= offset)
        return;

    unsigned characterStartIndex = m_currentCharacterIndex;
    unsigned glyphBufferStartIndex = glyphBuffer.size();
    float startingRunWidth = m_runWidthSoFar;

    if (m_run.is8Bit()) {
        Latin1TextIterator textIterator(m_run.subspan8(m_currentCharacterIndex), m_currentCharacterIndex, offset);
        advanceInternal(textIterator, glyphBuffer);
    } else {
        SurrogatePairAwareTextIterator textIterator(m_run.subspan16(m_currentCharacterIndex), m_currentCharacterIndex, offset);
        advanceInternal(textIterator, glyphBuffer);
    }

    // In general, we have to apply spacing after shaping, because shaping requires its input to be unperturbed (see https://bugs.webkit.org/show_bug.cgi?id=215052).
    // So, if there's extra spacing to add, do it here after shaping occurs.
    if (glyphBufferStartIndex < glyphBuffer.size()) {
        glyphBuffer.expandAdvance(glyphBufferStartIndex, m_leftoverJustificationWidth);
        m_runWidthSoFar += m_leftoverJustificationWidth;
        m_leftoverJustificationWidth = 0;
    }

    if (m_fontCascade.hasExtraSpacing(m_run, m_expansion.remaining()) || m_containsTabs || m_run.spacing().horizontalGlyphStretch != 1 || !m_fontCascade.fontDescription().textAutospace().isNoAutospace())
        applyExtraSpacingAfterShaping(glyphBuffer, characterStartIndex, glyphBufferStartIndex, offset, startingRunWidth);

    applyCSSVisibilityRules(glyphBuffer, glyphBufferStartIndex);
    removeLigaturePlaceholders(glyphBuffer, glyphBufferStartIndex);
}

} // namespace WebCore
