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
#include "ClusterFontRuns.h"

#include "FontCascade.h"
#include "FontInlines.h"
#include "SmallCapsSynthesis.h"
#include "TextRun.h"
#include "TextSpacing.h"
#include <unicode/utf16.h>
#include <wtf/StdLibExtras.h>
#include <wtf/text/TextBreakIterator.h>

namespace WebCore {

ClusterFontRuns::~ClusterFontRuns() = default;

static unsigned endOfCluster(const CachedTextBreakIterator& graphemeClusterIterator, std::span<const char16_t> characters, unsigned start, char32_t& baseCharacter)
{
    unsigned end = start;
    U16_NEXT(characters, end, characters.size(), baseCharacter);
    if (U_IS_SURROGATE(baseCharacter))
        return end;
    return graphemeClusterIterator.following(start).value_or(characters.size());
}

ClusterFontRuns::ClusterFontRuns(const FontCascade& fontCascade, const TextRun& run)
{
    if (run.is8Bit()) {
        m_convertedTo16Bit = run.textAsString();
        m_convertedTo16Bit.convertTo16Bit();
        m_characters = m_convertedTo16Bit.span16();
    } else
        m_characters = run.span16();

    auto& fontDescription = fontCascade.fontDescription();
    SmallCapsSynthesis smallCapsSynthesis(fontDescription);
    if (smallCapsSynthesis.isAllowed())
        m_smallCapsCharacters.resize(m_characters.size());
    auto textSpacingTrim = fontDescription.textSpacingTrim();

    CachedTextBreakIterator graphemeClusterIterator(run.text(), { }, TextBreakIterator::CharacterMode { }, fontDescription.usedLocale().impl());
    for (unsigned clusterStart = 0, clusterEnd = 0; clusterStart < m_characters.size(); clusterStart = clusterEnd) {
        char32_t baseCharacter;
        clusterEnd = endOfCluster(graphemeClusterIterator, m_characters, clusterStart, baseCharacter);
        auto cluster = m_characters.subspan(clusterStart, clusterEnd - clusterStart);

        // Whether to synthesize small caps depends on the font, so it has to be chosen using the original characters.
        std::optional<char32_t> precomposedCharacter;
        RefPtr font = fontCascade.fontForCombiningCharacterSequence(cluster, precomposedCharacter);

        if (!textSpacingTrim.isSpaceAll() && font && !font->isSystemFontFallbackPlaceholder()) {
            TextSpacing::CharactersData charactersData = { .currentCharacter = baseCharacter, .currentCharacterClass = TextSpacing::characterClass(baseCharacter) };
            if (RefPtr halfWidthFont = TextSpacing::getHalfWidthFontIfNeeded(*font, textSpacingTrim, charactersData))
                font = WTF::move(halfWidthFont);
        }

        smallCapsSynthesis.setCurrentCharacter(font, baseCharacter);
        if (smallCapsSynthesis.isCurrentCharacterSmall()) {
            Borrow smallCapsCharacters { m_smallCapsCharacters };
            auto smallCapsCluster = smallCapsCharacters->mutableSpan().subspan(clusterStart, cluster.size());
            memcpySpan(smallCapsCluster, cluster);
            if (auto capital = SmallCapsSynthesis::capitalIgnoringLanguageAndContext(baseCharacter)) {
                unsigned index = 0;
                U16_APPEND_UNSAFE(smallCapsCluster, index, *capital);
            }

            // The font was only chosen because it has the precomposed character, so without a precomposed capital it may not be able to draw the cluster capitalized.
            if (precomposedCharacter) {
                auto capitalizedCharacter = StringView { smallCapsCluster }.precomposedCharacter();
                if (capitalizedCharacter && protect(smallCapsSynthesis.fontForCurrentCharacter())->supportsCodePoint(*capitalizedCharacter))
                    precomposedCharacter = capitalizedCharacter;
                else
                    smallCapsSynthesis.makeCurrentCharacterFullSize();
            }
        }
        if (smallCapsSynthesis.isSynthesizing())
            font = &smallCapsSynthesis.fontForCurrentCharacter();

        bool isSmallCaps = smallCapsSynthesis.isCurrentCharacterSmall();
        if (m_runs.isEmpty() || font != m_runs.last().font || isSmallCaps != m_runs.last().isSmallCaps)
            m_runs.append({ WTF::move(font), isSmallCaps, clusterStart, clusterEnd, { } });

        Borrow runs { m_runs };
        auto& fontRun = runs->last();
        fontRun.end = clusterEnd;
        if (precomposedCharacter)
            fontRun.precomposedClusters.append({ clusterStart - fontRun.start, clusterEnd - fontRun.start, *precomposedCharacter });
    }
}

std::span<const char16_t> ClusterFontRuns::characters(const FontRun& fontRun) const
{
    auto characters = fontRun.isSmallCaps ? m_smallCapsCharacters.span() : m_characters;
    return characters.subspan(fontRun.start, fontRun.end - fontRun.start);
}

} // namespace WebCore
