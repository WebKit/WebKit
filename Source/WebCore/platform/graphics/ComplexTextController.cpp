/*
 * Copyright (C) 2007-2026 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "ComplexTextController.h"

#include "FloatSize.h"
#include "FontCache.h"
#include "FontCascade.h"
#include "FontCascadeInlines.h"
#include "FontInlines.h"
#include "GlyphBuffer.h"
#include "TextRun.h"
#include "TextShaper.h"
#include <algorithm>
#include <unicode/ubrk.h>
#include <unicode/utf16.h>
#include <wtf/StdLibExtras.h>
#include <wtf/text/CharacterProperties.h>
#include <wtf/text/TextBreakIterator.h>
#include <wtf/unicode/CharacterNames.h>

#if PLATFORM(IOS_FAMILY)
#include <CoreText/CoreText.h>
#endif

namespace WebCore {

void ComplexTextController::computeExpansionOpportunity()
{
    if (!m_expansion)
        m_expansionPerOpportunity = 0;
    else {
        unsigned expansionOpportunityCount = FontCascade::expansionOpportunityCount(m_run.text(), m_run.ltr() ? TextDirection::LTR : TextDirection::RTL, m_run.expansionBehavior()).first;

        if (!expansionOpportunityCount)
            m_expansionPerOpportunity = 0;
        else
            m_expansionPerOpportunity = m_expansion / expansionOpportunityCount;
    }
}

ComplexTextController::ComplexTextController(const FontCascade& fontCascade, const TextRun& run, bool mayUseNaturalWritingDirection, SingleThreadWeakHashSet<const Font>* fallbackFonts, bool forTextEmphasis)
    : m_fallbackFonts(fallbackFonts)
    , m_fontCascade(fontCascade)
    , m_run(run)
    , m_end(run.length())
    , m_expansion(run.expansion())
    , m_mayUseNaturalWritingDirection(mayUseNaturalWritingDirection)
    , m_forTextEmphasis(forTextEmphasis)
    , m_textSpacingState(run.textSpacingState())
{
    computeExpansionOpportunity();

    collectComplexTextRuns();

    finishConstruction();
}

ComplexTextController::ComplexTextController(const FontCascade& fontCascade, const TextRun& run, Vector<Ref<ComplexTextRun>>& runs)
    : m_fontCascade(fontCascade)
    , m_run(run)
    , m_end(run.length())
    , m_expansion(run.expansion())
{
    computeExpansionOpportunity();

    for (auto& run : runs)
        m_complexTextRuns.append(run.ptr());

    finishConstruction();
}

ComplexTextController::ComplexTextController(const TextRun& run, const FontCascade& fontCascade)
    : m_fontCascade(fontCascade)
    , m_run(run)
    , m_end(run.length())
{
}

std::pair<float, float> ComplexTextController::enclosingGlyphBoundsForTextRun(const FontCascade& fontCascade, const TextRun& textRun)
{
    auto textController = ComplexTextController { textRun, fontCascade };
    textController.collectComplexTextRuns();

    auto enclosingAscent = std::optional<float> { };
    auto enclosingDescent = std::optional<float> { };

    for (size_t runIndex = 0; runIndex < textController.m_complexTextRuns.size(); ++runIndex) {
        Ref complexTextRun = *textController.m_complexTextRuns[runIndex];
        Ref font = complexTextRun->font();
        auto glyphs = complexTextRun->glyphs();
        ASSERT(glyphs.size() == complexTextRun->glyphCount());
        auto origins = complexTextRun->glyphOrigins();

        auto glyphBounds = font->boundsForGlyphs(glyphs);
        for (size_t glyphIndex = 0; glyphIndex < glyphs.size(); ++glyphIndex) {
            auto bounds = glyphBounds[glyphIndex];
            // Same as in adjustGlyphsAndAdvances(): glyph origins have y pointing up.
            if (!origins.empty())
                bounds.move(0, -origins[glyphIndex].y());
            enclosingAscent = std::min(enclosingAscent.value_or(bounds.y()), bounds.y());
            enclosingDescent = std::max(enclosingDescent.value_or(bounds.maxY()), bounds.maxY());
        }
    }
    return { enclosingAscent.value_or(0.f), enclosingDescent.value_or(0.f) };
}

Vector<float> ComplexTextController::glyphAdvancesForTextRun(const FontCascade& fontCascade, const TextRun& textRun)
{
    ASSERT(textRun.rtl());

    auto textController = ComplexTextController { fontCascade, textRun };
    size_t numberOfCharacters = 0;
    for (size_t runIndex = 0; runIndex < textController.m_complexTextRuns.size(); ++runIndex)
        numberOfCharacters += textController.m_complexTextRuns[runIndex]->stringLength();

    Vector<float> resolvedAdvances(FillWith { }, numberOfCharacters, 0);
    size_t offset = 0;
    for (auto runIndex = textController.m_complexTextRuns.size(); runIndex--;) {
        auto complexRun = textController.m_complexTextRuns[runIndex];
        auto advances = complexRun->baseAdvances();
        for (size_t index = 0; index < advances.size(); ++index)
            resolvedAdvances[offset + complexRun->indexAt(index)] += advances[index].width();
        offset += complexRun->stringLength();
    }
    return resolvedAdvances;
}

void ComplexTextController::finishConstruction()
{
    adjustGlyphsAndAdvances();

    if (!m_isLTROnly) {
        unsigned length = m_complexTextRuns.size();
        m_runIndices = Vector<unsigned, 16>(length, [&](size_t i) {
            return length - i - 1;
        });
        std::ranges::sort(m_runIndices.mutableSpan(),
            [this](auto a, auto b) {
                return stringBegin(*m_complexTextRuns[a]) < stringBegin(*m_complexTextRuns[b]);
            });

        unsigned glyphCountSoFar = 0;
        m_glyphCountFromStartToIndex = Vector<unsigned, 16>(length, [&](size_t i) {
            auto glyphCountThisTime = glyphCountSoFar;
            glyphCountSoFar += m_complexTextRuns[i]->glyphCount();
            return glyphCountThisTime;
        });
    }
}

unsigned ComplexTextController::offsetForPosition(float h, bool includePartialGlyphs)
{
    if (h >= m_totalAdvance.width())
        return m_run.ltr() ? m_end : 0;

    if (h < 0)
        return m_run.ltr() ? 0 : m_end;

    float x = h;

    size_t runCount = m_complexTextRuns.size();
    unsigned offsetIntoAdjustedGlyphs = 0;

    for (size_t r = 0; r < runCount; ++r) {
        Ref complexTextRun = *m_complexTextRuns[r];
        for (unsigned j = 0; j < complexTextRun->glyphCount(); ++j) {
            unsigned index = offsetIntoAdjustedGlyphs + j;
            float adjustedAdvance = m_adjustedBaseAdvances[index].width();
            bool hit = m_run.ltr() ? x < adjustedAdvance : (x <= adjustedAdvance && adjustedAdvance);
            if (hit) {
                unsigned hitGlyphStart = complexTextRun->indexAt(j);
                unsigned hitGlyphEnd;
                if (m_run.ltr())
                    hitGlyphEnd = std::max(hitGlyphStart, j + 1 < complexTextRun->glyphCount() ? complexTextRun->indexAt(j + 1) : complexTextRun->indexEnd());
                else
                    hitGlyphEnd = std::max(hitGlyphStart, j > 0 ? complexTextRun->indexAt(j - 1) : complexTextRun->indexEnd());

                // FIXME: Instead of dividing the glyph's advance equally between the characters, this
                // could use the glyph's "ligature carets". This is available in CoreText via CTFontGetLigatureCaretPositions().
                unsigned hitIndex;
                if (m_run.ltr())
                    hitIndex = hitGlyphStart + (hitGlyphEnd - hitGlyphStart) * (x / adjustedAdvance);
                else {
                    if (hitGlyphStart == hitGlyphEnd)
                        hitIndex = hitGlyphStart;
                    else if (x)
                        hitIndex = hitGlyphEnd - (hitGlyphEnd - hitGlyphStart) * (x / adjustedAdvance);
                    else
                        hitIndex = hitGlyphEnd - 1;
                }

                unsigned stringLength = complexTextRun->stringLength();
                CachedTextBreakIterator cursorPositionIterator(complexTextRun->characters(), { }, TextBreakIterator::CaretMode { }, nullptr);
                unsigned clusterStart;
                if (cursorPositionIterator.isBoundary(hitIndex))
                    clusterStart = hitIndex;
                else
                    clusterStart = cursorPositionIterator.preceding(hitIndex).value_or(0);

                if (!includePartialGlyphs)
                    return complexTextRun->stringLocation() + clusterStart;

                unsigned clusterEnd = cursorPositionIterator.following(hitIndex).value_or(stringLength);

                float clusterWidth;
                // FIXME: The search stops at the boundaries of complexTextRun. In theory, it should go on into neighboring ComplexTextRuns
                // derived from the same CTLine. In practice, we do not expect there to be more than one CTRun in a CTLine, as no
                // reordering and no font fallback should occur within a CTLine.
                if (clusterEnd - clusterStart > 1) {
                    clusterWidth = adjustedAdvance;
                    if (j) {
                        unsigned firstGlyphBeforeCluster = j - 1;
                        while (complexTextRun->indexAt(firstGlyphBeforeCluster) >= clusterStart && complexTextRun->indexAt(firstGlyphBeforeCluster) < clusterEnd) {
                            float width = m_adjustedBaseAdvances[offsetIntoAdjustedGlyphs + firstGlyphBeforeCluster].width();
                            clusterWidth += width;
                            x += width;
                            if (!firstGlyphBeforeCluster)
                                break;
                            firstGlyphBeforeCluster--;
                        }
                    }
                    unsigned firstGlyphAfterCluster = j + 1;
                    while (firstGlyphAfterCluster < complexTextRun->glyphCount() && complexTextRun->indexAt(firstGlyphAfterCluster) >= clusterStart && complexTextRun->indexAt(firstGlyphAfterCluster) < clusterEnd) {
                        clusterWidth += m_adjustedBaseAdvances[offsetIntoAdjustedGlyphs + firstGlyphAfterCluster].width();
                        firstGlyphAfterCluster++;
                    }
                } else {
                    clusterWidth = adjustedAdvance / (hitGlyphEnd - hitGlyphStart);
                    x -=  clusterWidth * (m_run.ltr() ? hitIndex - hitGlyphStart : hitGlyphEnd - hitIndex - 1);
                }
                if (x <= clusterWidth / 2)
                    return complexTextRun->stringLocation() + (m_run.ltr() ? clusterStart : clusterEnd);
                return complexTextRun->stringLocation() + (m_run.ltr() ? clusterEnd : clusterStart);
            }
            x -= adjustedAdvance;
        }
        offsetIntoAdjustedGlyphs += complexTextRun->glyphCount();
    }

    ASSERT_NOT_REACHED();
    return 0;
}

void ComplexTextController::advanceByCombiningCharacterSequence(const CachedTextBreakIterator& graphemeClusterIterator, unsigned& currentIndex, char32_t& baseCharacter)
{
    unsigned remainingCharacters = m_end - currentIndex;
    ASSERT(remainingCharacters);

    std::array<char16_t, 2> buffer;
    unsigned bufferLength = 1;
    buffer[0] = m_run[currentIndex];
    buffer[1] = 0;
    if (remainingCharacters >= 2) {
        buffer[1] = m_run[currentIndex + 1];
        bufferLength = 2;
    }

    unsigned i = 0;
    U16_NEXT(buffer, i, bufferLength, baseCharacter);
    if (U_IS_SURROGATE(baseCharacter)) {
        currentIndex += i;
        return;
    }

    int delta = remainingCharacters;
    if (auto following = graphemeClusterIterator.following(currentIndex))
        delta = *following - currentIndex;

    currentIndex += delta;
}

void ComplexTextController::collectComplexTextRuns()
{
    if (!m_end || !m_fontCascade.size())
        return;

    TextShaper shaper { m_fontCascade.fontDescription(), {
        .direction = m_run.direction(),
        .directionalOverride = m_run.directionalOverride(),
        .mayUseNaturalWritingDirection = m_mayUseNaturalWritingDirection,
        .enableKerning = m_fontCascade.enableKerning(),
    } };

    // We break up glyph run generation for the string by Font.

    std::span<const char16_t> baseOfString = [&] {
        // We need a 16-bit string to pass to Core Text.
        if (!m_run.is8Bit())
            return m_run.span16();
        String stringConvertedTo16Bit = m_run.textAsString();
        stringConvertedTo16Bit.convertTo16Bit();
        auto characters = stringConvertedTo16Bit.span16();
        m_stringsFor8BitRuns.append(WTF::move(stringConvertedTo16Bit));
        return characters;
    }();

    auto fontVariantCaps = m_fontCascade.fontDescription().variantCaps();
    bool dontSynthesizeSmallCaps = !m_fontCascade.fontDescription().hasAutoFontSynthesisSmallCaps();
    bool engageAllSmallCapsProcessing = fontVariantCaps == FontVariantCaps::AllSmall || fontVariantCaps == FontVariantCaps::AllPetite;
    bool engageSmallCapsProcessing = engageAllSmallCapsProcessing || fontVariantCaps == FontVariantCaps::Small || fontVariantCaps == FontVariantCaps::Petite;
    auto shouldProcessTextSpacingTrim = !m_fontCascade.textSpacingTrim().isSpaceAll();

    if (engageAllSmallCapsProcessing || engageSmallCapsProcessing)
        m_smallCapsBuffer.resize(m_end);

    unsigned currentIndex = 0;
    unsigned indexOfFontTransition = 0;

    RefPtr<const Font> font;
    RefPtr<const Font> nextFont;
    RefPtr<const Font> synthesizedFont;
    RefPtr<const Font> smallSynthesizedFont;
    RefPtr<const Font> halfWidthFont;

    CachedTextBreakIterator graphemeClusterIterator(m_run.text(), { }, TextBreakIterator::CharacterMode { }, m_fontCascade.fontDescription().usedLocale().impl());

    char32_t baseCharacter;
    advanceByCombiningCharacterSequence(graphemeClusterIterator, currentIndex, baseCharacter);

    // The clusters of the current font run that font selection matched by their precomposed character.
    Vector<PrecomposedCluster> precomposedClusters;
    std::optional<char32_t> clusterPrecomposedCharacter;

    // We don't perform font fallback on the capitalized characters when small caps is synthesized.
    // We may want to change this code to do so in the future; if we do, then the logic in initiateFontLoadingByAccessingGlyphDataIfApplicable()
    // would need to be updated accordingly too.
    nextFont = m_fontCascade.fontForCombiningCharacterSequence(baseOfString.first(currentIndex), clusterPrecomposedCharacter);

    if (shouldProcessTextSpacingTrim && nextFont && !nextFont->isSystemFontFallbackPlaceholder()) {
        TextSpacing::CharactersData charactersData = { .currentCharacter = baseCharacter, .currentCharacterClass = TextSpacing::characterClass(baseCharacter) };
        halfWidthFont = TextSpacing::getHalfWidthFontIfNeeded(*nextFont, m_fontCascade.textSpacingTrim(), charactersData);
        nextFont = halfWidthFont ? halfWidthFont : nextFont;
    }

    bool isSmallCaps = false;
    bool nextIsSmallCaps = false;

    // A small caps cluster is shaped capitalized, so it needs the capitalized cluster's precomposed character.
    // When the font lacks one, the cluster is not shaped as small caps, and keeps the character font selection matched.
    auto adjustPrecomposedCharacterForSmallCaps = [&](unsigned clusterStart, unsigned clusterEnd) {
        if (!clusterPrecomposedCharacter || !nextIsSmallCaps)
            return;
        auto capitalizedCharacter = StringView { m_smallCapsBuffer.subspan(clusterStart, clusterEnd - clusterStart) }.precomposedCharacter();
        if (capitalizedCharacter && smallSynthesizedFont->supportsCodePoint(*capitalizedCharacter))
            clusterPrecomposedCharacter = capitalizedCharacter;
        else
            nextIsSmallCaps = false;
    };

    auto capitalizedBase = capitalized(baseCharacter);
    if (shouldSynthesizeSmallCaps(dontSynthesizeSmallCaps, nextFont.get(), baseCharacter, capitalizedBase, fontVariantCaps, engageAllSmallCapsProcessing)) {
        synthesizedFont = nextFont->noSynthesizableFeaturesFont();
        smallSynthesizedFont = synthesizedFont->smallCapsFont(m_fontCascade.fontDescription());
        char32_t characterToWrite = capitalizedBase ? capitalizedBase.value() : baseOfString[0];
        unsigned characterIndex = 0;
        U16_APPEND_UNSAFE(m_smallCapsBuffer, characterIndex, characterToWrite);
        for (unsigned i = characterIndex; i < currentIndex; ++i)
            m_smallCapsBuffer[i] = baseOfString[i];
        nextIsSmallCaps = true;
    }

    adjustPrecomposedCharacterForSmallCaps(0, currentIndex);
    if (clusterPrecomposedCharacter)
        precomposedClusters.append({ 0, currentIndex, *clusterPrecomposedCharacter });

    while (currentIndex < m_end) {
        font = nextFont.get();
        isSmallCaps = nextIsSmallCaps;
        auto previousIndex = currentIndex;
        halfWidthFont = nullptr;

        advanceByCombiningCharacterSequence(graphemeClusterIterator, currentIndex, baseCharacter);

        if (synthesizedFont) {
            if (auto capitalizedBase = capitalized(baseCharacter)) {
                unsigned characterIndex = previousIndex;
                U16_APPEND_UNSAFE(m_smallCapsBuffer, characterIndex, capitalizedBase.value());
                for (unsigned i = characterIndex; i < currentIndex; ++i)
                    m_smallCapsBuffer[i] = baseOfString[i];
                nextIsSmallCaps = true;
            } else {
                if (engageAllSmallCapsProcessing) {
                    for (unsigned i = previousIndex; i < currentIndex; ++i)
                        m_smallCapsBuffer[i] = baseOfString[i];
                }
                nextIsSmallCaps = engageAllSmallCapsProcessing;
            }
        }

        nextFont = m_fontCascade.fontForCombiningCharacterSequence(baseOfString.subspan(previousIndex, currentIndex - previousIndex), clusterPrecomposedCharacter);

        if (shouldProcessTextSpacingTrim && nextFont && !nextFont->isSystemFontFallbackPlaceholder()) {
            TextSpacing::CharactersData charactersData = { .currentCharacter = baseCharacter, .currentCharacterClass = TextSpacing::characterClass(baseCharacter) };
            halfWidthFont = TextSpacing::getHalfWidthFontIfNeeded(*nextFont, m_fontCascade.textSpacingTrim(), charactersData);
            nextFont = halfWidthFont ? halfWidthFont : nextFont;
        }

        capitalizedBase = capitalized(baseCharacter);
        if (!synthesizedFont && shouldSynthesizeSmallCaps(dontSynthesizeSmallCaps, nextFont.get(), baseCharacter, capitalizedBase, fontVariantCaps, engageAllSmallCapsProcessing)) {
            // Rather than synthesize each character individually, we should synthesize the entire "run" if any character requires synthesis.
            synthesizedFont = nextFont->noSynthesizableFeaturesFont();
            smallSynthesizedFont = synthesizedFont->smallCapsFont(m_fontCascade.fontDescription());
            nextIsSmallCaps = true;
            currentIndex = indexOfFontTransition;
            precomposedClusters.clear();
            continue;
        }

        adjustPrecomposedCharacterForSmallCaps(previousIndex, currentIndex);

        if (nextFont != font || nextIsSmallCaps != isSmallCaps) {
            unsigned itemLength = previousIndex - indexOfFontTransition;
            if (itemLength) {
                unsigned itemStart = indexOfFontTransition;
                if (synthesizedFont) {
                    if (isSmallCaps)
                        collectComplexTextRunsForCharacters(shaper, m_smallCapsBuffer.subspan(itemStart, itemLength), itemStart, smallSynthesizedFont.get(), precomposedClusters);
                    else
                        collectComplexTextRunsForCharacters(shaper, baseOfString.subspan(itemStart, itemLength), itemStart, synthesizedFont.get(), precomposedClusters);
                } else
                    collectComplexTextRunsForCharacters(shaper, baseOfString.subspan(itemStart, itemLength), itemStart, font.get(), precomposedClusters);
                if (nextFont != font) {
                    synthesizedFont = nullptr;
                    smallSynthesizedFont = nullptr;
                    nextIsSmallCaps = false;
                }
            }
            indexOfFontTransition = previousIndex;
        }

        if (clusterPrecomposedCharacter)
            precomposedClusters.append({ previousIndex, currentIndex, *clusterPrecomposedCharacter });
    }

    ASSERT(m_end >= indexOfFontTransition);
    unsigned itemLength = m_end - indexOfFontTransition;
    if (itemLength) {
        unsigned itemStart = indexOfFontTransition;
        if (synthesizedFont) {
            if (nextIsSmallCaps)
                collectComplexTextRunsForCharacters(shaper, m_smallCapsBuffer.subspan(itemStart, itemLength), itemStart, smallSynthesizedFont.get(), precomposedClusters);
            else
                collectComplexTextRunsForCharacters(shaper, baseOfString.subspan(itemStart, itemLength), itemStart, synthesizedFont.get(), precomposedClusters);
        } else
            collectComplexTextRunsForCharacters(shaper, baseOfString.subspan(itemStart, itemLength), itemStart, nextFont.get(), precomposedClusters);
    }

    if (!m_run.ltr())
        m_complexTextRuns.reverse();
}

void ComplexTextController::collectComplexTextRunsForCharacters(const TextShaper& shaper, std::span<const char16_t> characters, unsigned stringLocation, const Font* font, Vector<PrecomposedCluster>& precomposedClusters)
{
    if (precomposedClusters.isEmpty()) {
        collectComplexTextRunsForCharacters(shaper, characters, stringLocation, font);
        return;
    }

    ASSERT(font);
    for (auto& cluster : precomposedClusters) {
        cluster.start -= stringLocation;
        cluster.end -= stringLocation;
    }
    collectComplexTextRunsForCharacters(shaper, characters, stringLocation, font, precomposedClusters.span());
    precomposedClusters.clear();
}

unsigned ComplexTextController::ComplexTextRun::indexAt(unsigned i) const
{
    ASSERT(i < m_glyphCount);

    return m_shapedRun.stringIndices[i];
}

void ComplexTextController::ComplexTextRun::setIsNonMonotonic()
{
    ASSERT(m_isMonotonic);
    m_isMonotonic = false;

    Vector<bool, 64> mappedIndices(FillWith { }, stringLength(), false);
    for (unsigned i = 0; i < m_glyphCount; ++i)
        mappedIndices[indexAt(i)] = true;

    m_glyphEndOffsets.grow(m_glyphCount);
    for (unsigned i = 0; i < m_glyphCount; ++i) {
        unsigned nextMappedIndex = m_shapedRun.stringEnd;
        for (unsigned j = indexAt(i) + 1; j < stringLength(); ++j) {
            if (mappedIndices[j]) {
                nextMappedIndex = j;
                break;
            }
        }
        m_glyphEndOffsets[i] = nextMappedIndex;
    }
}

unsigned ComplexTextController::indexOfCurrentRun(unsigned& leftmostGlyph)
{
    leftmostGlyph = 0;
    
    size_t runCount = m_complexTextRuns.size();
    if (m_currentRun >= runCount)
        return runCount;

    if (m_isLTROnly) {
        for (unsigned i = 0; i < m_currentRun; ++i)
            leftmostGlyph += m_complexTextRuns[i]->glyphCount();
        return m_currentRun;
    }

    unsigned currentRunIndex = m_runIndices[m_currentRun];
    leftmostGlyph = m_glyphCountFromStartToIndex[currentRunIndex];
    return currentRunIndex;
}

unsigned ComplexTextController::incrementCurrentRun(unsigned& leftmostGlyph)
{
    if (m_isLTROnly) {
        leftmostGlyph += m_complexTextRuns[m_currentRun++]->glyphCount();
        return m_currentRun;
    }

    m_currentRun++;
    leftmostGlyph = 0;
    return indexOfCurrentRun(leftmostGlyph);
}

float ComplexTextController::runWidthSoFarFraction(unsigned glyphStartOffset, unsigned glyphEndOffset, unsigned oldCharacterInCurrentGlyph, GlyphIterationStyle iterationStyle) const
{
    // FIXME: Instead of dividing the glyph's advance equally between the characters, this
    // could use the glyph's "ligature carets". This is available in CoreText via CTFontGetLigatureCaretPositions().
    if (glyphStartOffset == glyphEndOffset) {
        // When there are multiple glyphs per character we need to advance by the full width of the glyph.
        ASSERT(m_characterInCurrentGlyph == oldCharacterInCurrentGlyph);
        return 1;
    }

    if (iterationStyle == GlyphIterationStyle::ByWholeGlyphs) {
        if (!oldCharacterInCurrentGlyph)
            return 1;
        return 0;
    }

    return static_cast<float>(m_characterInCurrentGlyph - oldCharacterInCurrentGlyph) / (glyphEndOffset - glyphStartOffset);
}

void ComplexTextController::advance(unsigned offset, GlyphBuffer* glyphBuffer, GlyphIterationStyle iterationStyle, SingleThreadWeakHashSet<const Font>* fallbackFonts)
{
    if (offset > m_end)
        offset = m_end;

    if (offset < m_currentCharacter) {
        m_runWidthSoFar = 0;
        m_currentRun = 0;
        m_glyphInCurrentRun = 0;
        m_characterInCurrentGlyph = 0;
    }

    m_currentCharacter = offset;

    size_t runCount = m_complexTextRuns.size();

    unsigned indexOfLeftmostGlyphInCurrentRun = 0; // Relative to the beginning of ComplexTextController.
    unsigned currentRunIndex = indexOfCurrentRun(indexOfLeftmostGlyphInCurrentRun);
    while (m_currentRun < runCount) {
        Ref complexTextRun = *m_complexTextRuns[currentRunIndex];
        bool ltr = complexTextRun->isLTR();
        unsigned glyphCount = complexTextRun->glyphCount();
        unsigned glyphIndexIntoCurrentRun = ltr ? m_glyphInCurrentRun : glyphCount - 1 - m_glyphInCurrentRun;
        unsigned glyphIndexIntoComplexTextController = indexOfLeftmostGlyphInCurrentRun + glyphIndexIntoCurrentRun;
        if (fallbackFonts && &complexTextRun->font() != &m_fontCascade.primaryFont())
            fallbackFonts->add(protect(complexTextRun->font()));

        // We must store the initial advance for the first glyph we are going to draw.
        // When leftmostGlyph is 0, it represents the first glyph to draw, taking into
        // account the text direction.
        if (!indexOfLeftmostGlyphInCurrentRun && glyphBuffer)
            glyphBuffer->setInitialAdvance(makeGlyphBufferAdvance(complexTextRun->initialAdvance()));

        while (m_glyphInCurrentRun < glyphCount) {
            unsigned glyphStartOffset = complexTextRun->indexAt(glyphIndexIntoCurrentRun);
            unsigned glyphEndOffset;
            if (complexTextRun->isMonotonic()) {
                if (ltr)
                    glyphEndOffset = std::max(glyphStartOffset, glyphIndexIntoCurrentRun + 1 < glyphCount ? complexTextRun->indexAt(glyphIndexIntoCurrentRun + 1) : complexTextRun->indexEnd());
                else
                    glyphEndOffset = std::max(glyphStartOffset, glyphIndexIntoCurrentRun > 0 ? complexTextRun->indexAt(glyphIndexIntoCurrentRun - 1) : complexTextRun->indexEnd());
            } else
                glyphEndOffset = complexTextRun->endOffsetAt(glyphIndexIntoCurrentRun);

            FloatSize adjustedBaseAdvance = m_adjustedBaseAdvances[glyphIndexIntoComplexTextController];

            if (glyphStartOffset + complexTextRun->stringLocation() >= m_currentCharacter)
                return;

            if (glyphBuffer && !m_characterInCurrentGlyph) {
                ASSERT(m_textAutoSpaceSpacings.isEmpty() || m_textAutoSpaceSpacings.size() == m_adjustedBaseAdvances.size());
                auto textAutoSpaceSpacing = m_textAutoSpaceSpacings.isEmpty() ? 0.0 : m_textAutoSpaceSpacings[glyphIndexIntoComplexTextController];
                auto currentGlyphOrigin = glyphOrigin(glyphIndexIntoComplexTextController);
                currentGlyphOrigin.move(textAutoSpaceSpacing, 0);
                GlyphBufferAdvance paintAdvance = makeGlyphBufferAdvance(adjustedBaseAdvance);
                if (!glyphIndexIntoCurrentRun) {
                    // The first layout advance of every run includes the "initial layout advance." However, here, we need
                    // paint advances, so subtract it out before transforming the layout advance into a paint advance.
                    setWidth(paintAdvance, width(paintAdvance) - (complexTextRun->initialAdvance().width() - currentGlyphOrigin.x()));
                    setHeight(paintAdvance, height(paintAdvance) - (complexTextRun->initialAdvance().height() - currentGlyphOrigin.y()));
                }
                setWidth(paintAdvance, width(paintAdvance) + glyphOrigin(glyphIndexIntoComplexTextController + 1).x() - currentGlyphOrigin.x());
                setHeight(paintAdvance, height(paintAdvance) + glyphOrigin(glyphIndexIntoComplexTextController + 1).y() - currentGlyphOrigin.y());
                if (glyphIndexIntoCurrentRun == glyphCount - 1 && currentRunIndex + 1 < runCount) {
                    // Our paint advance points to the end of the run. However, the next run may have an
                    // initial advance, and our paint advance needs to point to the location of the next
                    // glyph. So, we need to add in the next run's initial advance.
                    setWidth(paintAdvance, width(paintAdvance) - glyphOrigin(glyphIndexIntoComplexTextController + 1).x() + m_complexTextRuns[currentRunIndex + 1]->initialAdvance().width());
                    setHeight(paintAdvance, height(paintAdvance) - glyphOrigin(glyphIndexIntoComplexTextController + 1).y() + m_complexTextRuns[currentRunIndex + 1]->initialAdvance().height());
                }
                setHeight(paintAdvance, -height(paintAdvance)); // Increasing y points down
                glyphBuffer->add(m_adjustedGlyphs[glyphIndexIntoComplexTextController], protect(complexTextRun->font()), paintAdvance, glyphStartOffset + complexTextRun->stringLocation(), FloatPoint(textAutoSpaceSpacing, 0));
            }

            unsigned oldCharacterInCurrentGlyph = m_characterInCurrentGlyph;
            m_characterInCurrentGlyph = std::min(m_currentCharacter - complexTextRun->stringLocation(), glyphEndOffset) - glyphStartOffset;
            m_runWidthSoFar += adjustedBaseAdvance.width() * runWidthSoFarFraction(glyphStartOffset, glyphEndOffset, oldCharacterInCurrentGlyph, iterationStyle);

            if (glyphEndOffset + complexTextRun->stringLocation() > m_currentCharacter)
                return;

            m_glyphInCurrentRun++;
            m_characterInCurrentGlyph = 0;
            if (ltr) {
                glyphIndexIntoCurrentRun++;
                glyphIndexIntoComplexTextController++;
            } else {
                glyphIndexIntoCurrentRun--;
                glyphIndexIntoComplexTextController--;
            }
        }
        currentRunIndex = incrementCurrentRun(indexOfLeftmostGlyphInCurrentRun);
        m_glyphInCurrentRun = 0;
    }
}

NODELETE static inline std::pair<bool, bool> expansionLocation(bool ideograph, bool treatAsSpace, bool ltr, bool isAfterExpansion, bool forbidLeftExpansion, bool forbidRightExpansion, bool forceLeftExpansion, bool forceRightExpansion)
{
    bool expandLeft = ideograph;
    bool expandRight = ideograph;
    if (treatAsSpace) {
        if (ltr)
            expandRight = true;
        else
            expandLeft = true;
    }
    if (isAfterExpansion)
        expandLeft = false;
    ASSERT(!forbidLeftExpansion || !forceLeftExpansion);
    ASSERT(!forbidRightExpansion || !forceRightExpansion);
    if (forbidLeftExpansion)
        expandLeft = false;
    if (forbidRightExpansion)
        expandRight = false;
    if (forceLeftExpansion)
        expandLeft = true;
    if (forceRightExpansion)
        expandRight = true;
    return std::make_pair(expandLeft, expandRight);
}

void ComplexTextController::adjustGlyphsAndAdvances()
{
    bool afterExpansion = m_run.expansionBehavior().left == ExpansionBehavior::Behavior::Forbid;
    size_t runCount = m_complexTextRuns.size();
    bool hasExtraSpacing = (m_fontCascade.letterSpacing() || m_fontCascade.wordSpacing() || m_expansion) && !m_run.spacingDisabled();
    bool runForcesLeftExpansion = m_run.expansionBehavior().left == ExpansionBehavior::Behavior::Force;
    bool runForcesRightExpansion = m_run.expansionBehavior().right == ExpansionBehavior::Behavior::Force;
    bool runForbidsLeftExpansion = m_run.expansionBehavior().left == ExpansionBehavior::Behavior::Forbid;
    bool runForbidsRightExpansion = m_run.expansionBehavior().right == ExpansionBehavior::Behavior::Forbid;

    TextSpacing::CharacterClass previousCharacterClass = m_textSpacingState.lastCharacterClassFromPreviousRun;
    // We are iterating in glyph order, not string order. Compare this to WidthIterator::advanceInternal()
    for (size_t runIndex = 0; runIndex < runCount; ++runIndex) {
        Ref complexTextRun = *m_complexTextRuns[runIndex];
        unsigned glyphCount = complexTextRun->glyphCount();
        Ref font = complexTextRun->font();

        bool runIsLTR = complexTextRun->isLTR();
        if (!runIsLTR)
            m_isLTROnly = false;
        // Adjusting a cluster base's advance moves the pen its marks are positioned against. CoreText emits glyphs
        // in visual order, so only an LTR cluster's marks follow their base and are affected by that.
        bool shouldCompensateMarkOrigins = runIsLTR;

        auto glyphs = complexTextRun->glyphs();
        auto advances = complexTextRun->baseAdvances();
        auto origins = complexTextRun->glyphOrigins();

        float spaceWidth = font->spaceWidth();
        auto charactersSpan = complexTextRun->characters();
        FloatPoint glyphOrigin;
        unsigned previousCharacterIndex = m_run.ltr() ? std::numeric_limits<unsigned>::min() : std::numeric_limits<unsigned>::max();
        bool isMonotonic = true;
        // The compensation a cluster's base records for the origins of the marks that follow it; zero until a
        // base is emitted.
        // FIXME: Handle a cluster CoreText split across two runs, whose base is the previous run's last glyph.
        float pendingMarkOriginCompensation = 0;

        auto boundsForGlyphs = font->boundsForGlyphs(glyphs);

        for (unsigned glyphIndex = 0; glyphIndex < glyphCount; glyphIndex++) {
            unsigned characterIndex = complexTextRun->indexAt(glyphIndex);
            if (m_run.ltr()) {
                if (characterIndex < previousCharacterIndex)
                    isMonotonic = false;
            } else {
                if (characterIndex > previousCharacterIndex)
                    isMonotonic = false;
            }
            char16_t character = charactersSpan[characterIndex];

            bool treatAsSpace = TextRenderingPolicies::treatAsSpace(character);
            bool isTabWithTabStops = character == tabCharacter && m_run.allowTabs();
            CGGlyph glyph = glyphs[glyphIndex];
            FloatSize advance = treatAsSpace ? FloatSize(spaceWidth, advances[glyphIndex].height()) : advances[glyphIndex];

            // Adjusting a cluster base's advance also moves the pen used to position its combining marks. We
            // need to compensate for that pen movement when positioning the marks. Most adjustments need this
            // compensation, but three do not and are tracked here so they can be subtracted out when computing
            // the final adjustment:
            //   - the run's initial advance, minus the first glyph's origin. advance() subtracts that same
            //     combination again when it converts layout advances into paint advances, so no further
            //     adjustment is needed.
            //   - left expansion on the run's first glyph, for the same reason: it adjusts the run's initial advance.
            //   - text-autospace, which is also added to this glyph's own origin, so the base and its marks
            //     shift together and keep their relative positions.
            float advanceAdjustmentExcludedFromMarkCompensation = 0;

            if (isTabWithTabStops) {
                advance.setWidth(m_fontCascade.tabWidth(font.get(), m_run.tabSize(), m_run.xPos() + m_totalAdvance.width()));
                // Like simple text path in WidthIterator::applyCSSVisibilityRules,
                // make tabCharacter glyph invisible after advancing.
                glyph = deletedGlyph;
                boundsForGlyphs[glyphIndex] = font->boundsForGlyph(glyph);
            } else if (character == zeroWidthNonJoiner) {
                // zeroWidthNonJoiner is rendered as deletedGlyph for compatibility with other engines: https://bugs.webkit.org/show_bug.cgi?id=285959
                advance.setWidth(0);
                glyph = deletedGlyph;
                boundsForGlyphs[glyphIndex] = font->boundsForGlyph(glyph);
            } else if (!treatAsSpace && TextRenderingPolicies::treatAsZeroWidthSpace(character)) {
                advance.setWidth(0);
                glyph = font->spaceGlyph();
                boundsForGlyphs[glyphIndex] = font->boundsForGlyph(glyph);
            }

            // https://www.w3.org/TR/css-text-3/#white-space-processing
            // "Control characters (Unicode category Cc)—other than tabs (U+0009), line feeds (U+000A), carriage returns (U+000D) and sequences that form a segment break—must be rendered as a visible glyph"
            // Also, we're omitting Null (U+0000) from this set because Chrome and Firefox do so and it's needed for compat. See https://github.com/w3c/csswg-drafts/pull/6983.
            // treatAsSpace() already covers the tab and line feed called out above; space and no-break space are
            // not control characters, so excluding them here costs nothing.
            if (!treatAsSpace && character != carriageReturn && character != nullCharacter && isControlCharacter(character)) {
                // Let's assume that .notdef is visible.
                glyph = 0;
                boundsForGlyphs[glyphIndex] = font->boundsForGlyph(glyph);
                advance.setWidth(font->widthForGlyph(glyph));
            }

            // Like WidthIterator::applyHorizontalGlyphStretch(), stretch the shaped advance before any spacing is added.
            if (m_run.horizontalGlyphStretch() != 1 && character != tabCharacter)
                advance.setWidth(advance.width() * m_run.horizontalGlyphStretch());

            if (!glyphIndex) {
                advance.expand(complexTextRun->initialAdvance().width(), complexTextRun->initialAdvance().height());
                advanceAdjustmentExcludedFromMarkCompensation = complexTextRun->initialAdvance().width();
                if (!origins.empty()) {
                    advance.expand(-origins[0].x(), -origins[0].y());
                    advanceAdjustmentExcludedFromMarkCompensation -= origins[0].x();
                }
            }

            if (hasExtraSpacing) {
                // If we're a glyph with an advance, add in letter-spacing.
                // That way we weed out zero width lurkers. This behavior matches the fast text code path.
                if (advance.width())
                    advance.expand(m_fontCascade.letterSpacing(), 0);

                unsigned characterIndexInRun = characterIndex + complexTextRun->stringLocation();
                bool isFirstCharacter = !(characterIndex + complexTextRun->stringLocation());
                bool isLastCharacter = characterIndexInRun + 1 == m_run.length()
                    || (U16_IS_LEAD(character) && characterIndexInRun + 2 == m_run.length() && characterIndex + 2 == charactersSpan.size() && U16_IS_TRAIL(charactersSpan[characterIndex + 1]));

                bool forceLeftExpansion = false; // On the left, regardless of m_run.ltr()
                bool forceRightExpansion = false; // On the right, regardless of m_run.ltr()
                bool forbidLeftExpansion = false;
                bool forbidRightExpansion = false;
                if (runForcesLeftExpansion)
                    forceLeftExpansion = m_run.ltr() ? isFirstCharacter : isLastCharacter;
                if (runForcesRightExpansion)
                    forceRightExpansion = m_run.ltr() ? isLastCharacter : isFirstCharacter;
                if (runForbidsLeftExpansion)
                    forbidLeftExpansion = m_run.ltr() ? isFirstCharacter : isLastCharacter;
                if (runForbidsRightExpansion)
                    forbidRightExpansion = m_run.ltr() ? isLastCharacter : isFirstCharacter;
                // Handle justification and word-spacing.
                bool ideograph = FontCascade::canExpandAroundIdeographsInComplexText() && isCJKIdeographOrSymbol(character);
                if (treatAsSpace || ideograph || forceLeftExpansion || forceRightExpansion) {
                    // Distribute the run's total expansion evenly over all expansion opportunities in the run.
                    if (m_expansion) {
                        auto [expandLeft, expandRight] = expansionLocation(ideograph, treatAsSpace, m_run.ltr(), afterExpansion, forbidLeftExpansion, forbidRightExpansion, forceLeftExpansion, forceRightExpansion);
                        if (expandLeft) {
                            m_expansion -= m_expansionPerOpportunity;
                            // Increase previous width
                            if (m_adjustedBaseAdvances.isEmpty()) {
                                advance.expand(m_expansionPerOpportunity, 0);
                                complexTextRun->growInitialAdvanceHorizontally(m_expansionPerOpportunity);
                                // This went into the run's initial advance, so like the rest of it, it leaves the
                                // origins of this glyph's marks alone.
                                advanceAdjustmentExcludedFromMarkCompensation += m_expansionPerOpportunity;
                            } else {
                                // This widens a glyph already emitted, moving this glyph and everything after it.
                                // If this glyph is one of that glyph's marks, it needs the compensation.
                                m_adjustedBaseAdvances.last().expand(m_expansionPerOpportunity, 0);
                                m_totalAdvance.expand(m_expansionPerOpportunity, 0);
                                if (shouldCompensateMarkOrigins)
                                    pendingMarkOriginCompensation -= m_expansionPerOpportunity;
                            }
                        }
                        if (expandRight) {
                            m_expansion -= m_expansionPerOpportunity;
                            advance.expand(m_expansionPerOpportunity, 0);
                            afterExpansion = true;
                        }
                    } else
                        afterExpansion = false;

                    // Account for word-spacing. Test for it first: it is rare, and the rest of these checks are not free.
                    if (m_fontCascade.wordSpacing() && treatAsSpace && (character != '\t' || !m_run.allowTabs()) && (characterIndex > 0 || runIndex > 0 || character == noBreakSpace))
                        advance.expand(m_fontCascade.wordSpacing(), 0);
                } else
                    afterExpansion = false;
            }

            const auto& textAutoSpace =  m_fontCascade.textAutospace();
            float textAutoSpaceSpacing = 0;
            if (!textAutoSpace.isNoAutospace()) {
                // Since we are iterating through glyphs here we skip combining marks, since we just care about the grapheme cluster base for text-autospace.
                if (!isCombiningMark(character)) {
                    auto characterClass = TextSpacing::characterClass(character);
                    if (textAutoSpace.shouldApplySpacing(previousCharacterClass, characterClass)) {
                        textAutoSpaceSpacing = complexTextRun->textAutospaceSize();
                        advance.expand(textAutoSpaceSpacing, 0);
                        // This is added to this glyph's own origin below too, so it moves the whole cluster.
                        advanceAdjustmentExcludedFromMarkCompensation += textAutoSpaceSpacing;
                    }

                    previousCharacterClass = characterClass;
                }

                m_textAutoSpaceSpacings.append(textAutoSpaceSpacing);
            }

            m_totalAdvance += advance;

            if (m_forTextEmphasis) {
                char32_t ch32 = character;
                if (U16_IS_SURROGATE(character))
                    U16_GET(charactersSpan, 0, characterIndex, complexTextRun->stringLength(), ch32);
                // FIXME: Combining marks should receive a text emphasis mark if they are combine with a space.
                if (!FontCascade::canReceiveTextEmphasis(ch32) || (U_GET_GC_MASK(character) & U_GC_M_MASK)) {
                    glyph = deletedGlyph;
                    boundsForGlyphs[glyphIndex] = font->boundsForGlyph(glyph);
                }
            }

            m_adjustedBaseAdvances.append(advance);
            // A glyph that advances the pen is a cluster base and keeps its own origin; the zero-advance glyphs
            // after it are its marks, and take the compensation their base recorded.
            float originCompensation = pendingMarkOriginCompensation;
            if (advances[glyphIndex].width()) {
                originCompensation = 0;
                // CoreText guarantees only the sum of a cluster's base advances and glyph origins, so the marks
                // can be moved back by adjusting their origins. The compensation is everything that changed this
                // base's advance, less the excluded part above -- negated, to undo it.
                float advanceAdjustment = (advance.width() - advances[glyphIndex].width()) - advanceAdjustmentExcludedFromMarkCompensation;
                pendingMarkOriginCompensation = shouldCompensateMarkOrigins ? -advanceAdjustment : 0;
            }
            if (!origins.empty()) {
                ASSERT(m_glyphOrigins.size() < m_adjustedBaseAdvances.size());
                m_glyphOrigins.grow(m_adjustedBaseAdvances.size());
                m_glyphOrigins[m_glyphOrigins.size() - 1] = origins[glyphIndex] + FloatSize(textAutoSpaceSpacing + originCompensation, 0);
                ASSERT(m_glyphOrigins.size() == m_adjustedBaseAdvances.size());
            }
            m_adjustedGlyphs.append(glyph);

            auto& glyphBounds = boundsForGlyphs[glyphIndex];
            // Shaping places combining marks through their glyph origins, which advance() applies when painting.
            // Glyph origins have y pointing up and glyph bounds have y pointing down.
            // FIXME: Apply the origin's x as well, so marks moved sideways get the right horizontal bounds.
            if (!origins.empty())
                glyphBounds.move(0, -origins[glyphIndex].y());
            glyphBounds.move(glyphOrigin.x(), glyphOrigin.y());
            m_minGlyphBoundingBoxX = std::min(m_minGlyphBoundingBoxX, glyphBounds.x());
            m_maxGlyphBoundingBoxX = std::max(m_maxGlyphBoundingBoxX, glyphBounds.maxX());
            m_minGlyphBoundingBoxY = std::min(m_minGlyphBoundingBoxY, glyphBounds.y());
            m_maxGlyphBoundingBoxY = std::max(m_maxGlyphBoundingBoxY, glyphBounds.maxY());
            glyphOrigin.move(advance);

            previousCharacterIndex = characterIndex;
        }
        if (!isMonotonic)
            complexTextRun->setIsNonMonotonic();
    }
}

// Missing glyphs run constructor. Core Text will not generate a run of missing glyphs, instead falling back on
// glyphs from LastResort. We want to use the primary font's missing glyph in order to match the fast text code path.
ComplexTextController::ComplexTextRun::ComplexTextRun(const Font& font, std::span<const char16_t> characters, unsigned stringLocation, unsigned indexBegin, unsigned indexEnd, bool ltr)
    : m_font(font)
    , m_characters(characters)
    , m_stringLocation(stringLocation)
    , m_textAutospaceSize(TextAutospace::textAutospaceSize(font))
{
    m_shapedRun.stringBegin = indexBegin;
    m_shapedRun.stringEnd = indexEnd;
    m_shapedRun.isLTR = ltr;

    auto& stringIndices = m_shapedRun.stringIndices;
    stringIndices.reserveInitialCapacity(indexEnd - indexBegin);
    unsigned r = indexBegin;
    while (r < indexEnd) {
        auto currentIndex = r;
        char32_t character;
        U16_NEXT(m_characters, r, stringLength(), character);
        // https://drafts.csswg.org/css-text-3/#white-space-processing
        // "Unsupported Default_ignorable characters must be ignored for text rendering."
        if (!TextRenderingPolicies::isCharacterWhoseGlyphsShouldBeDeletedForTextRendering(character))
            stringIndices.append(currentIndex);
    }
    m_glyphCount = stringIndices.size();
    if (!ltr) {
        for (unsigned r = 0, end = m_glyphCount - 1; r < m_glyphCount / 2; ++r, --end)
            std::swap(stringIndices[r], stringIndices[end]);
    }

    // Synthesize a run of missing glyphs.
    m_shapedRun.glyphs.fill(0, m_glyphCount);
    m_shapedRun.advances.fill(FloatSize(protect(font)->widthForGlyph(0), 0), m_glyphCount);
}

void ComplexTextController::collectComplexTextRunsForCharacters(const TextShaper& shaper, std::span<const char16_t> characters, unsigned stringLocation, const Font* font, std::span<const PrecomposedCluster> precomposedClusters)
{
    if (!font) {
        // Create a run of missing glyphs from the primary font.
        m_complexTextRuns.append(ComplexTextRun::create(protect(m_fontCascade.primaryFont()), characters, stringLocation, 0, characters.size(), m_run.ltr()));
        return;
    }

    RefPtr effectiveFont = font;
    bool isSystemFallback = false;

    Ref fonts = *m_fontCascade.fonts();
    char32_t baseCharacter = 0;
    if (effectiveFont->isSystemFontFallbackPlaceholder()) {
        // Font selection only matches a precomposed character in a real font.
        ASSERT(precomposedClusters.empty());
        // FIXME: This code path does not support small caps.
        isSystemFallback = true;

        U16_GET(characters, 0, 0, characters.size(), baseCharacter);
        effectiveFont = m_fontCascade.fallbackRangesAt(fonts, 0).fontForCharacter(baseCharacter);
        if (!effectiveFont)
            effectiveFont = &m_fontCascade.fallbackRangesAt(fonts, 0).fontForFirstRange();
    }

    class ShapingClient final : public TextShaper::Client {
    public:
        ShapingClient(ComplexTextController& controller, FontCascadeFonts& fonts, const Font& effectiveFont, std::span<const char16_t> characters, unsigned stringLocation, char32_t baseCharacter)
            : m_controller(controller)
            , m_fonts(fonts)
            , m_effectiveFont(effectiveFont)
            , m_characters(characters)
            , m_stringLocation(stringLocation)
            , m_baseCharacter(baseCharacter)
        {
        }

        ShapedGlyphRun& createRun() final
        {
            m_controller.m_complexTextRuns.append(ComplexTextRun::createForShaping(m_effectiveFont, m_characters, m_stringLocation));
            return m_controller.m_complexTextRuns.last()->shapedRun();
        }

        void didShapeRun(ShapedGlyphRun& shapedRun, const TextShaper::SubstitutedFont* substitutedFont) final
        {
            ASSERT(&shapedRun == &m_controller.m_complexTextRuns.last()->shapedRun());
            auto& fontCascade = m_controller.m_fontCascade;
            auto* fallbackFonts = m_controller.m_fallbackFonts;
            RefPtr<const Font> runFont = m_effectiveFont.ptr();
            if (substitutedFont) {
                // Begin trying to see if runFont matches any of the fonts in the fallback list.
                runFont = nullptr;
                for (unsigned fallbackIndex = 0; ; ++fallbackIndex) {
                    auto& fontRanges = fontCascade.fallbackRangesAt(m_fonts, fallbackIndex);
                    if (fontRanges.isNull())
                        break;
                    runFont = fontRanges.fontForCharacter(m_baseCharacter);
                    if (!runFont)
                        continue;
                    if (substitutedFont->isSameFont(runFont->platformData()))
                        break;
                    runFont = nullptr;
                }
                if (!runFont) {
                    if (substitutedFont->isLastResort()) {
                        m_controller.m_complexTextRuns.last() = ComplexTextRun::create(protect(fontCascade.primaryFont()), m_characters, m_stringLocation, shapedRun.stringBegin, shapedRun.stringEnd, m_controller.m_run.ltr());
                        return;
                    }
                    Ref systemFallbackFont = protect(FontCache::forCurrentThread())->fontForPlatformData(substitutedFont->platformData());
                    // Keep this system fallback alive. The cached shaped buffer references it only weakly (mirrors glyphDataForSystemFallback()).
                    m_fonts->addSystemFallbackFont(systemFallbackFont.copyRef());
                    runFont = systemFallbackFont.ptr();
                }
                if (fallbackFonts && runFont != &fontCascade.primaryFont())
                    fallbackFonts->add(*runFont);
            }
#if USE(CORE_TEXT)
            if (fallbackFonts && runFont != &fontCascade.primaryFont())
                fallbackFonts->add(m_effectiveFont);
#elif PLATFORM(WIN) && USE(CAIRO)
            if (fallbackFonts)
                fallbackFonts->add(m_effectiveFont);
#endif

            protect(m_controller.m_complexTextRuns.last())->finishShaping(*runFont);
        }

    private:
        ComplexTextController& m_controller;
        const Ref<FontCascadeFonts> m_fonts;
        const Ref<const Font> m_effectiveFont;
        std::span<const char16_t> m_characters;
        unsigned m_stringLocation;
        char32_t m_baseCharacter;
    };

    ShapingClient client { *this, fonts, *effectiveFont, characters, stringLocation, baseCharacter };
    shaper.shape(*effectiveFont, characters, isSystemFallback, precomposedClusters, client);
}

ComplexTextController::ComplexTextRun::ComplexTextRun(const Font& font, std::span<const char16_t> characters, unsigned stringLocation)
    : m_font(font)
    , m_characters(characters)
    , m_stringLocation(stringLocation)
{
}

void ComplexTextController::ComplexTextRun::finishShaping(const Font& font)
{
    m_font = font;
    m_glyphCount = m_shapedRun.glyphs.size();
    m_textAutospaceSize = TextAutospace::textAutospaceSize(font);
}

ComplexTextController::ComplexTextRun::ComplexTextRun(const Vector<FloatSize>& advances, const Vector<FloatPoint>& origins, const Vector<Glyph>& glyphs, const Vector<unsigned>& stringIndices, FloatSize initialAdvance, const Font& font, std::span<const char16_t> characters, unsigned stringLocation, unsigned indexBegin, unsigned indexEnd, bool ltr)
    : m_font(font)
    , m_characters(characters)
    , m_glyphCount(glyphs.size())
    , m_stringLocation(stringLocation)
    , m_textAutospaceSize(TextAutospace::textAutospaceSize(font))
{
    m_shapedRun.initialAdvance = initialAdvance;
    m_shapedRun.stringBegin = indexBegin;
    m_shapedRun.stringEnd = indexEnd;
    m_shapedRun.isLTR = ltr;
    m_shapedRun.glyphs = glyphs.span();
    m_shapedRun.advances = advances.span();
    m_shapedRun.origins = origins.span();
    m_shapedRun.stringIndices = stringIndices.span();
}

} // namespace WebCore
