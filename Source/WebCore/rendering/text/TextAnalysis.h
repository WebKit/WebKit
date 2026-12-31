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
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <wtf/EnumSet.h>
#include <wtf/Forward.h>

namespace WebCore {

class TextAnalysis {
public:
    constexpr TextAnalysis() = default;

    WEBCORE_EXPORT static TextAnalysis analyzeExcludingFontSpecificChecks(StringView);

    constexpr bool mayHaveMultiCodePointClusters() const { return !hasOnlySimpleCharacters(); }
    constexpr bool mayHaveGlyphOverflow() const { return !hasOnlySimpleCharacters(); }
    constexpr bool mayJoinAcrossBoxes() const { return !hasOnlySimpleCharacters(); }
    constexpr bool mayHavePositionDependentWidth() const { return !hasNoTabs(); }
    constexpr bool mayUseFallbackFonts() const { return !canUseSimplifiedMeasuring(); }

    static constexpr unsigned bitCount = 4;
    static constexpr TextAnalysis fromRaw(uint8_t raw) { return TextAnalysis { EnumSet<Fact>::fromRaw(raw) }; }
    constexpr uint8_t toRaw() const { return m_facts.toRaw(); }

private:
    friend class FontCascade;

    enum class Fact : uint8_t {
        HasOnlySimpleCharacters,
        CanMeasureVerticalBoundsByCharacter,
        HasNoTabs,
        CanUseSimplifiedMeasuring,
        HighestEnumValue = CanUseSimplifiedMeasuring,
    };
    static_assert(std::to_underlying(Fact::HighestEnumValue) < bitCount);

    explicit constexpr TextAnalysis(EnumSet<Fact> facts)
        : m_facts(facts)
    {
    }

    constexpr bool hasOnlySimpleCharacters() const { return m_facts.contains(Fact::HasOnlySimpleCharacters); }
    constexpr bool canMeasureVerticalBoundsByCharacter() const { return m_facts.contains(Fact::CanMeasureVerticalBoundsByCharacter); }
    constexpr bool hasNoTabs() const { return m_facts.contains(Fact::HasNoTabs); }
    constexpr bool canUseSimplifiedMeasuring() const { return m_facts.contains(Fact::CanUseSimplifiedMeasuring); }

    EnumSet<Fact> m_facts;
};

} // namespace WebCore
