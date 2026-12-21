/*
 * Copyright (C) 2022-2024 Apple Inc. All rights reserved.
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
#include "CSSRegisteredCounterStyle.h"

#include "CSSCounterStyleDescriptors.h"
#include "CSSCounterStyleRegistry.h"
#include <cmath>
#include <wtf/Assertions.h>
#include <wtf/CheckedArithmetic.h>
#include <wtf/MathExtras.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/TextBreakIterator.h>
#include <wtf/unicode/CharacterNames.h>

namespace WebCore {

// CSS Counter Styles Level 3 requires supporting representations of at least 60 code points before
// using the fallback representation. We allow up to 150 UTF-16 code units to match Firefox.
static constexpr unsigned maxCounterRepresentationLength = 150;

// https://www.w3.org/TR/css-counter-styles-3/#cyclic-system
RefPtr<StringImpl> CSSRegisteredCounterStyle::counterForSystemCyclic(int value) const
{
    auto amountOfSymbols = symbols().size();
    ASSERT(amountOfSymbols > 0);

    // Signed modulo in 64 bits: value - 1 can't overflow, and negative values wrap to the right symbol for any amountOfSymbols.
    int64_t symbolCount = amountOfSymbols;
    size_t symbolIndex = static_cast<size_t>(((static_cast<int64_t>(value) - 1) % symbolCount + symbolCount) % symbolCount);
    ASSERT(symbolIndex < amountOfSymbols);

    return symbols().at(symbolIndex).text.impl();
}

// https://www.w3.org/TR/css-counter-styles-3/#fixed-system
RefPtr<StringImpl> CSSRegisteredCounterStyle::counterForSystemFixed(int value) const
{
    if (value < firstSymbolValueForFixedSystem())
        return { };
    unsigned valueOffset = value - firstSymbolValueForFixedSystem();
    if (valueOffset >= symbols().size())
        return { };
    return symbols().at(valueOffset).text.impl();
}

// https://www.w3.org/TR/css-counter-styles-3/#symbolic-system
RefPtr<StringImpl> CSSRegisteredCounterStyle::counterForSystemSymbolic(unsigned value) const
{
    auto amountOfSymbols = symbols().size();
    ASSERT(amountOfSymbols > 0);

    if (value < 1)
        return { };

    unsigned symbolIndex = ((value - 1) % amountOfSymbols);
    unsigned frequency = (value - 1) / amountOfSymbols + 1;
    auto& symbol = symbols().at(symbolIndex).text;

    auto totalLength = checkedProduct<unsigned>(frequency, symbol.length());
    if (totalLength.hasOverflowed() || totalLength.value() > maxCounterRepresentationLength)
        return { };

    StringBuilder result;
    result.reserveCapacity(totalLength.value());
    for (unsigned i = 0; i < frequency; ++i)
        result.append(symbol);
    return result.releaseStringImpl();
}

// https://www.w3.org/TR/css-counter-styles-3/#alphabetic-system
RefPtr<StringImpl> CSSRegisteredCounterStyle::counterForSystemAlphabetic(unsigned value) const
{
    auto amountOfSymbols = symbols().size();
    ASSERT(amountOfSymbols >= 2);

    if (value < 1)
        return { };

    Vector<RefPtr<StringImpl>> reversed;
    while (value) {
        value -= 1;
        reversed.append(symbols().at(value % amountOfSymbols).text.impl());
        value = std::floor(value / amountOfSymbols);
    }
    StringBuilder result;
    for (auto iter = reversed.rbegin(); iter != reversed.rend(); ++iter)
        result.append(*iter);
    return result.releaseStringImpl();
}

// https://www.w3.org/TR/css-counter-styles-3/#numeric-system
RefPtr<StringImpl> CSSRegisteredCounterStyle::counterForSystemNumeric(unsigned value) const
{
    auto amountOfSymbols = symbols().size();
    ASSERT(amountOfSymbols >= 2);

    if (!value)
        return symbols().at(0).text.impl();

    Vector<RefPtr<StringImpl>> reversed;
    while (value) {
        reversed.append(symbols().at(value % amountOfSymbols).text.impl());
        value = static_cast<unsigned>(std::floor(value / amountOfSymbols));
    }
    StringBuilder result;
    for (auto iter = reversed.rbegin(); iter != reversed.rend(); ++iter)
        result.append(*iter);
    return result.releaseStringImpl();
}

// https://www.w3.org/TR/css-counter-styles-3/#additive-system
RefPtr<StringImpl> CSSRegisteredCounterStyle::counterForSystemAdditive(unsigned value) const
{
    auto& additiveSymbols = this->additiveSymbols();
    if (!value) {
        for (auto& [symbol, weight] : additiveSymbols) {
            if (!weight)
                return symbol.text.impl();
        }
        return { };
    }

    StringBuilder result;
    auto appendToResult = [&](StringImpl* symbol, unsigned frequency) {
        for (unsigned i = 0; i < frequency; ++i)
            result.append(symbol);
    };

    Checked<unsigned, RecordOverflow> totalLength = 0;
    for (auto& [symbol, weight] : additiveSymbols) {
        if (!weight || weight > value)
            continue;
        auto repetitions = value / weight;
        totalLength += checkedProduct<unsigned>(repetitions, symbol.text.length());
        if (totalLength.hasOverflowed() || totalLength.value() > maxCounterRepresentationLength)
            return { };
        appendToResult(symbol.text.impl(), repetitions);
        value -= weight * repetitions;
        if (!value)
            return result.releaseStringImpl();
    }
    return { };
}

enum class Formality : bool { Informal, Formal };
enum class CJKLanguage : uint8_t { Chinese, Japanese, Korean };

struct CJKCharacters {
    std::array<char16_t, 10> digits;
    std::array<char16_t, 3> digitMarkers;
    // A group marker is one or two characters, padded with a null, because the simplified Chinese
    // fourth group marker is spelled with two.
    std::array<std::array<char16_t, 2>, 3> groupMarkers;
};

// https://drafts.csswg.org/css-counter-styles/#extended-range-optional
static RefPtr<StringImpl> counterForSystemCJK(unsigned number, const CJKCharacters& characters, CJKLanguage language, Formality formality)
{
    enum AbstractCJKCharacter : uint8_t {
        NoCharacter,
        Digit0, Digit1, Digit2, Digit3, Digit4, Digit5, Digit6, Digit7, Digit8, Digit9,
        SecondDigitMarker, ThirdDigitMarker, FourthDigitMarker,
        SecondGroupMarker, ThirdGroupMarker, FourthGroupMarker,
        GroupSeparator
    };

    if (!number)
        return StringImpl::create(span(characters.digits[0]));

    // Slots hold, in output order, the thousands, hundreds and tens digits each followed by its
    // marker, then the ones digit, the group marker, and the separator the Korean styles need.
    constexpr unsigned groupLength = 9;
    constexpr unsigned groupCount = 4;
    constexpr unsigned bufferLength = groupCount * groupLength;
    std::array<AbstractCJKCharacter, bufferLength> buffer;
    buffer.fill(NoCharacter);

    bool hasLessSignificantGroup = false;
    for (unsigned groupIndex = 0; groupIndex < groupCount; ++groupIndex) {
        unsigned groupValue = number % 10000;
        number /= 10000;

        // Process the least-significant group first, but put it in the buffer last.
        auto group = std::span { buffer }.subspan((groupCount - 1 - groupIndex) * groupLength, groupLength);

        if (groupValue) {
            if (groupIndex)
                group[7] = static_cast<AbstractCJKCharacter>(SecondGroupMarker - 1 + groupIndex);
            if (language == CJKLanguage::Korean && hasLessSignificantGroup)
                group[8] = GroupSeparator;
            hasLessSignificantGroup = true;
        }

        // Put in the four digits and digit markers for any non-zero digits.
        group[6] = static_cast<AbstractCJKCharacter>(Digit0 + groupValue % 10);
        if (number || groupValue > 9) {
            unsigned digitValue = (groupValue / 10) % 10;
            group[4] = static_cast<AbstractCJKCharacter>(Digit0 + digitValue);
            if (digitValue)
                group[5] = SecondDigitMarker;
        }
        if (number || groupValue > 99) {
            unsigned digitValue = (groupValue / 100) % 10;
            group[2] = static_cast<AbstractCJKCharacter>(Digit0 + digitValue);
            if (digitValue)
                group[3] = ThirdDigitMarker;
        }
        if (number || groupValue > 999) {
            unsigned digitValue = groupValue / 1000;
            group[0] = static_cast<AbstractCJKCharacter>(Digit0 + digitValue);
            if (digitValue)
                group[1] = FourthDigitMarker;
        }

        if (formality == Formality::Informal) {
            if (language == CJKLanguage::Chinese) {
                // Remove the tens digit, but leave the marker.
                if (groupValue >= 10 && groupValue <= 19)
                    group[4] = NoCharacter;
            } else {
                for (unsigned digitSlot : { 0u, 2u, 4u }) {
                    if (group[digitSlot] == Digit1 && group[digitSlot + 1] != NoCharacter)
                        group[digitSlot] = NoCharacter;
                }
                if (language == CJKLanguage::Korean && groupIndex == 1 && groupValue == 1)
                    group[6] = NoCharacter;
            }
        }

        if (language == CJKLanguage::Chinese) {
            if (groupValue) {
                for (unsigned slot = 7; slot-- > 0;) {
                    if (group[slot] == NoCharacter)
                        continue;
                    if (group[slot] != Digit0)
                        break;
                    group[slot] = NoCharacter;
                }
            }
        } else {
            for (unsigned digitSlot : { 0u, 2u, 4u, 6u }) {
                if (group[digitSlot] == Digit0)
                    group[digitSlot] = NoCharacter;
            }
        }

        if (!number)
            break;
    }

    // Compact the buffer, omitting consecutive runs of digit0 and trailing digit0.
    std::array<AbstractCJKCharacter, bufferLength> abstractCharacters;
    unsigned abstractCharacterCount = 0;
    auto lastKept = NoCharacter;
    for (auto abstractCharacter : buffer) {
        if (abstractCharacter == NoCharacter)
            continue;
        if (language == CJKLanguage::Chinese && abstractCharacter == Digit0 && lastKept == Digit0)
            continue;
        abstractCharacters[abstractCharacterCount++] = abstractCharacter;
        lastKept = abstractCharacter;
    }
    if (language == CJKLanguage::Chinese && abstractCharacterCount && abstractCharacters[abstractCharacterCount - 1] == Digit0)
        --abstractCharacterCount;

    // Two characters per abstract character is enough.
    // A group marker can be one or two and others are always one.
    std::array<char16_t, 2 * bufferLength> result;
    unsigned length = 0;
    for (auto abstractCharacter : std::span { abstractCharacters }.first(abstractCharacterCount)) {
        if (abstractCharacter == GroupSeparator)
            result[length++] = space;
        else if (abstractCharacter >= SecondGroupMarker) {
            auto marker = characters.groupMarkers[abstractCharacter - SecondGroupMarker];
            result[length++] = marker[0];
            if (marker[1])
                result[length++] = marker[1];
        } else if (abstractCharacter >= SecondDigitMarker)
            result[length++] = characters.digitMarkers[abstractCharacter - SecondDigitMarker];
        else
            result[length++] = characters.digits[abstractCharacter - Digit0];
    }
    return StringImpl::create(std::span<const char16_t> { result }.first(length));
}

RefPtr<StringImpl> CSSRegisteredCounterStyle::counterForSystemDisclosureClosed(WritingMode writingMode)
{
    if (writingMode.isVerticalTypographic())
        return StringImpl::create(span(writingMode.isInlineTopToBottom() ? blackDownPointingTriangle : blackUpPointingTriangle));
    return StringImpl::create(span(writingMode.isBidiLTR() ? blackRightPointingTriangle : blackLeftPointingTriangle));
}

RefPtr<StringImpl> CSSRegisteredCounterStyle::counterForSystemDisclosureOpen(WritingMode writingMode)
{
    switch (writingMode.blockDirection()) {
    case FlowDirection::TopToBottom:
        return StringImpl::create(span(blackDownPointingTriangle));
    case FlowDirection::BottomToTop:
        return StringImpl::create(span(blackUpPointingTriangle));
    case FlowDirection::LeftToRight:
        return StringImpl::create(span(blackRightPointingTriangle));
    case FlowDirection::RightToLeft:
        return StringImpl::create(span(blackLeftPointingTriangle));
    }
    ASSERT_NOT_REACHED();
    return { };
}

RefPtr<StringImpl> CSSRegisteredCounterStyle::counterForSystemSimplifiedChineseInformal(unsigned value)
{
    static constexpr CJKCharacters simplifiedChineseInformalTable {
        { 0x96F6, 0x4E00, 0x4E8C, 0x4E09, 0x56DB, 0x4E94, 0x516D, 0x4E03, 0x516B, 0x4E5D },
        { 0x5341, 0x767E, 0x5343 },
        { { { 0x4E07 }, { 0x4EBF }, { 0x4E07, 0x4EBF } } }
    };
    return counterForSystemCJK(value, simplifiedChineseInformalTable, CJKLanguage::Chinese, Formality::Informal);
}

RefPtr<StringImpl> CSSRegisteredCounterStyle::counterForSystemSimplifiedChineseFormal(unsigned value)
{
    static constexpr CJKCharacters simplifiedChineseFormalTable {
        { 0x96F6, 0x58F9, 0x8D30, 0x53C1, 0x8086, 0x4F0D, 0x9646, 0x67D2, 0x634C, 0x7396 },
        { 0x62FE, 0x4F70, 0x4EDF },
        { { { 0x4E07 }, { 0x4EBF }, { 0x4E07, 0x4EBF } } }
    };
    return counterForSystemCJK(value, simplifiedChineseFormalTable, CJKLanguage::Chinese, Formality::Formal);
}

RefPtr<StringImpl> CSSRegisteredCounterStyle::counterForSystemTraditionalChineseInformal(unsigned value)
{
    static constexpr CJKCharacters traditionalChineseInformalTable {
        { 0x96F6, 0x4E00, 0x4E8C, 0x4E09, 0x56DB, 0x4E94, 0x516D, 0x4E03, 0x516B, 0x4E5D },
        { 0x5341, 0x767E, 0x5343 },
        { { { 0x842C }, { 0x5104 }, { 0x5146 } } }
    };
    return counterForSystemCJK(value, traditionalChineseInformalTable, CJKLanguage::Chinese, Formality::Informal);
}

RefPtr<StringImpl> CSSRegisteredCounterStyle::counterForSystemTraditionalChineseFormal(unsigned value)
{
    static constexpr CJKCharacters traditionalChineseFormalTable {
        { 0x96F6, 0x58F9, 0x8CB3, 0x53C3, 0x8086, 0x4F0D, 0x9678, 0x67D2, 0x634C, 0x7396 },
        { 0x62FE, 0x4F70, 0x4EDF },
        { { { 0x842C }, { 0x5104 }, { 0x5146 } } }
    };
    return counterForSystemCJK(value, traditionalChineseFormalTable, CJKLanguage::Chinese, Formality::Formal);
}

RefPtr<StringImpl> CSSRegisteredCounterStyle::counterForSystemJapaneseInformal(unsigned value)
{
    static constexpr CJKCharacters japaneseInformalTable {
        { 0x3007, 0x4E00, 0x4E8C, 0x4E09, 0x56DB, 0x4E94, 0x516D, 0x4E03, 0x516B, 0x4E5D },
        { 0x5341, 0x767E, 0x5343 },
        { { { 0x4E07 }, { 0x5104 }, { 0x5146 } } }
    };
    return counterForSystemCJK(value, japaneseInformalTable, CJKLanguage::Japanese, Formality::Informal);
}

RefPtr<StringImpl> CSSRegisteredCounterStyle::counterForSystemJapaneseFormal(unsigned value)
{
    static constexpr CJKCharacters japaneseFormalTable {
        { 0x96F6, 0x58F1, 0x5F10, 0x53C2, 0x56DB, 0x4F0D, 0x516D, 0x4E03, 0x516B, 0x4E5D },
        { 0x62FE, 0x767E, 0x9621 },
        { { { 0x842C }, { 0x5104 }, { 0x5146 } } }
    };
    return counterForSystemCJK(value, japaneseFormalTable, CJKLanguage::Japanese, Formality::Formal);
}

RefPtr<StringImpl> CSSRegisteredCounterStyle::counterForSystemKoreanHangulFormal(unsigned value)
{
    static constexpr CJKCharacters koreanHangulFormalTable {
        { 0xC601, 0xC77C, 0xC774, 0xC0BC, 0xC0AC, 0xC624, 0xC721, 0xCE60, 0xD314, 0xAD6C },
        { 0xC2ED, 0xBC31, 0xCC9C },
        { { { 0xB9CC }, { 0xC5B5 }, { 0xC870 } } }
    };
    return counterForSystemCJK(value, koreanHangulFormalTable, CJKLanguage::Korean, Formality::Formal);
}

RefPtr<StringImpl> CSSRegisteredCounterStyle::counterForSystemKoreanHanjaInformal(unsigned value)
{
    static constexpr CJKCharacters koreanHanjaInformalTable {
        { 0x96F6, 0x4E00, 0x4E8C, 0x4E09, 0x56DB, 0x4E94, 0x516D, 0x4E03, 0x516B, 0x4E5D },
        { 0x5341, 0x767E, 0x5343 },
        { { { 0x842C }, { 0x5104 }, { 0x5146 } } }
    };
    return counterForSystemCJK(value, koreanHanjaInformalTable, CJKLanguage::Korean, Formality::Informal);
}

RefPtr<StringImpl> CSSRegisteredCounterStyle::counterForSystemKoreanHanjaFormal(unsigned value)
{
    static constexpr CJKCharacters koreanHanjaFormalTable {
        { 0x96F6, 0x58F9, 0x8CB3, 0x53C3, 0x56DB, 0x4E94, 0x516D, 0x4E03, 0x516B, 0x4E5D },
        { 0x62FE, 0x767E, 0x4EDF },
        { { { 0x842C }, { 0x5104 }, { 0x5146 } } }
    };
    return counterForSystemCJK(value, koreanHanjaFormalTable, CJKLanguage::Korean, Formality::Formal);
}

RefPtr<StringImpl> CSSRegisteredCounterStyle::counterForSystemEthiopicNumeric(unsigned value)
{
    if (!value)
        return { };

    if (value == 1) {
        char16_t ethiopicDigitOne = 0x1369;
        return StringImpl::create(span(ethiopicDigitOne));
    }

    // Split the number into groups of two digits, starting with the least significant decimal digit.
    std::array<uint8_t, 5> groups;
    for (auto& group : groups) {
        group = value % 100;
        value /= 100;
    }

    std::array<char16_t, groups.size() * 3> buffer;
    unsigned length = 0;
    bool isMostSignificantGroup = true;
    for (int i = groups.size() - 1; i >= 0; --i) {
        auto value = groups[i];
        bool isOddIndex = i & 1;
        // If the group has the value zero, or if the group is the most significant one and has the value 1,
        // or if the group has an odd index (as given in the previous step) and has the value 1,
        // then remove the digits (but leave the group, so it still has a separator appended below).
        if (!(value == 1 && (isMostSignificantGroup || isOddIndex))) {
            if (auto tens = value / 10)
                buffer[length++] = 0x1371 + tens;
            if (auto ones = value % 10)
                buffer[length++] = 0x1368 + ones;
        }
        if (value && isOddIndex)
            buffer[length++] = 0x137B;
        if ((value || !isMostSignificantGroup) && !isOddIndex && i)
            buffer[length++] = 0x137C;
        if (value)
            isMostSignificantGroup = false;
    }

    return StringImpl::create(std::span<const char16_t> { buffer }.first(length));
}

RefPtr<StringImpl> CSSRegisteredCounterStyle::initialRepresentation(int value, WritingMode writingMode) const
{
    unsigned absoluteValue = absoluteValueAsUnsigned(value);
    switch (system()) {
    case CSSCounterStyleDescriptors::System::Cyclic:
        return counterForSystemCyclic(value);
    case CSSCounterStyleDescriptors::System::Numeric:
        return counterForSystemNumeric(absoluteValue);
    case CSSCounterStyleDescriptors::System::Alphabetic:
        return counterForSystemAlphabetic(absoluteValue);
    case CSSCounterStyleDescriptors::System::Symbolic:
        return counterForSystemSymbolic(absoluteValue);
    case CSSCounterStyleDescriptors::System::Additive:
        return counterForSystemAdditive(absoluteValue);
    case CSSCounterStyleDescriptors::System::Fixed:
        return counterForSystemFixed(value);
    case CSSCounterStyleDescriptors::System::DisclosureClosed:
        return counterForSystemDisclosureClosed(writingMode);
    case CSSCounterStyleDescriptors::System::DisclosureOpen:
        return counterForSystemDisclosureOpen(writingMode);
    case CSSCounterStyleDescriptors::System::SimplifiedChineseInformal:
        return counterForSystemSimplifiedChineseInformal(absoluteValue);
    case CSSCounterStyleDescriptors::System::SimplifiedChineseFormal:
        return counterForSystemSimplifiedChineseFormal(absoluteValue);
    case CSSCounterStyleDescriptors::System::TraditionalChineseInformal:
        return counterForSystemTraditionalChineseInformal(absoluteValue);
    case CSSCounterStyleDescriptors::System::TraditionalChineseFormal:
        return counterForSystemTraditionalChineseFormal(absoluteValue);
    case CSSCounterStyleDescriptors::System::JapaneseInformal:
        return counterForSystemJapaneseInformal(absoluteValue);
    case CSSCounterStyleDescriptors::System::JapaneseFormal:
        return counterForSystemJapaneseFormal(absoluteValue);
    case CSSCounterStyleDescriptors::System::KoreanHangulFormal:
        return counterForSystemKoreanHangulFormal(absoluteValue);
    case CSSCounterStyleDescriptors::System::KoreanHanjaInformal:
        return counterForSystemKoreanHanjaInformal(absoluteValue);
    case CSSCounterStyleDescriptors::System::KoreanHanjaFormal:
        return counterForSystemKoreanHanjaFormal(absoluteValue);
    case CSSCounterStyleDescriptors::System::EthiopicNumeric:
        return counterForSystemEthiopicNumeric(absoluteValue);
    case CSSCounterStyleDescriptors::System::Extends:
        // CounterStyle with extends system should have been promoted to another system at this point
        ASSERT_NOT_REACHED();
        break;
    }
    return { };
}

RefPtr<StringImpl> CSSRegisteredCounterStyle::fallbackText(int value, WritingMode writingMode)
{
    if (m_isFallingBack || !fallback().get()) {
        m_isFallingBack = false;
        return CSSCounterStyleRegistry::decimalCounter()->text(value, writingMode);
    }
    m_isFallingBack = true;
    auto fallbackText = protect(fallback())->text(value, writingMode);
    m_isFallingBack = false;
    return fallbackText;
}

RefPtr<StringImpl> CSSRegisteredCounterStyle::text(int value, WritingMode writingMode)
{
    if (!isInRange(value))
        return fallbackText(value, writingMode);

    auto result = initialRepresentation(value, writingMode);
    if (!result)
        return fallbackText(value, writingMode);
    if (!applyPadSymbols(result, value))
        return fallbackText(value, writingMode);
    if (shouldApplyNegativeSymbols(value))
        applyNegativeSymbols(result);

    return result;
}

bool CSSRegisteredCounterStyle::shouldApplyNegativeSymbols(int value) const
{
    if (value >= 0)
        return false;
    switch (system()) {
    case CSSCounterStyleDescriptors::System::Symbolic:
    case CSSCounterStyleDescriptors::System::Numeric:
    case CSSCounterStyleDescriptors::System::Alphabetic:
    case CSSCounterStyleDescriptors::System::Additive:
    case CSSCounterStyleDescriptors::System::SimplifiedChineseInformal:
    case CSSCounterStyleDescriptors::System::SimplifiedChineseFormal:
    case CSSCounterStyleDescriptors::System::TraditionalChineseInformal:
    case CSSCounterStyleDescriptors::System::TraditionalChineseFormal:
    case CSSCounterStyleDescriptors::System::JapaneseInformal:
    case CSSCounterStyleDescriptors::System::JapaneseFormal:
    case CSSCounterStyleDescriptors::System::KoreanHangulFormal:
    case CSSCounterStyleDescriptors::System::KoreanHanjaInformal:
    case CSSCounterStyleDescriptors::System::KoreanHanjaFormal:
    case CSSCounterStyleDescriptors::System::EthiopicNumeric:
        return true;
    case CSSCounterStyleDescriptors::System::Cyclic:
    case CSSCounterStyleDescriptors::System::Fixed:
    case CSSCounterStyleDescriptors::System::DisclosureClosed:
    case CSSCounterStyleDescriptors::System::DisclosureOpen:
    case CSSCounterStyleDescriptors::System::Extends:
        return false;
    }
    return false;
}

void CSSRegisteredCounterStyle::applyNegativeSymbols(RefPtr<StringImpl>& text) const
{
    text = (negative().m_suffix.text.isEmpty() ? makeString(negative().m_prefix.text, text) : makeString(negative().m_prefix.text, text, negative().m_suffix.text)).releaseImpl();
}

bool CSSRegisteredCounterStyle::applyPadSymbols(RefPtr<StringImpl>& text, int value) const
{
    if (pad().m_padMinimumLength <= 0)
        return true;

    int numberOfSymbolsToAdd = static_cast<int>(pad().m_padMinimumLength - WTF::numGraphemeClusters(text.get()));
    if (shouldApplyNegativeSymbols(value))
        numberOfSymbolsToAdd -= static_cast<int>(WTF::numGraphemeClusters(negative().m_prefix.text) + WTF::numGraphemeClusters(negative().m_suffix.text));

    if (numberOfSymbolsToAdd <= 0)
        return true;

    auto totalPadLength = checkedProduct<unsigned>(numberOfSymbolsToAdd, pad().m_padSymbol.text.length());
    if (totalPadLength.hasOverflowed() || totalPadLength.value() > maxCounterRepresentationLength)
        return false;

    StringBuilder result;
    result.reserveCapacity(totalPadLength + length(text));
    for (int i = 0; i < numberOfSymbolsToAdd; ++i)
        result.append(pad().m_padSymbol.text);
    result.append(text);
    text = result.releaseStringImpl();
    return true;
}

bool CSSRegisteredCounterStyle::isInRange(int value) const
{
    if (isAutoRange()) {
        switch (system()) {
        case CSSCounterStyleDescriptors::System::Cyclic:
        case CSSCounterStyleDescriptors::System::Numeric:
        case CSSCounterStyleDescriptors::System::Fixed:
        case CSSCounterStyleDescriptors::System::DisclosureClosed:
        case CSSCounterStyleDescriptors::System::DisclosureOpen:
        case CSSCounterStyleDescriptors::System::SimplifiedChineseInformal:
        case CSSCounterStyleDescriptors::System::SimplifiedChineseFormal:
        case CSSCounterStyleDescriptors::System::TraditionalChineseInformal:
        case CSSCounterStyleDescriptors::System::TraditionalChineseFormal:
        case CSSCounterStyleDescriptors::System::JapaneseInformal:
        case CSSCounterStyleDescriptors::System::JapaneseFormal:
        case CSSCounterStyleDescriptors::System::KoreanHangulFormal:
        case CSSCounterStyleDescriptors::System::KoreanHanjaInformal:
        case CSSCounterStyleDescriptors::System::KoreanHanjaFormal:
            return true;
        case CSSCounterStyleDescriptors::System::Alphabetic:
        case CSSCounterStyleDescriptors::System::Symbolic:
        case CSSCounterStyleDescriptors::System::EthiopicNumeric:
            return value >= 1;
        case CSSCounterStyleDescriptors::System::Additive:
            return value >= 0;
        case CSSCounterStyleDescriptors::System::Extends:
            ASSERT_NOT_REACHED();
            return true;
        }
    }

    for (const auto& [lowerBound, higherBound] : ranges()) {
        if (value >= lowerBound && value <= higherBound)
            return true;
    }
    return false;
}

CSSRegisteredCounterStyle::CSSRegisteredCounterStyle(const CSSCounterStyleDescriptors& descriptors, bool isPredefinedCounterStyle)
    : m_descriptors { descriptors }
    , m_predefinedCounterStyle { isPredefinedCounterStyle }
{
}

Ref<CSSRegisteredCounterStyle> CSSRegisteredCounterStyle::create(const CSSCounterStyleDescriptors& descriptors, bool isPredefinedCounterStyle)
{
    return adoptRef(*new CSSRegisteredCounterStyle(descriptors, isPredefinedCounterStyle));
}

Ref<CSSRegisteredCounterStyle> CSSRegisteredCounterStyle::create(const Style::SymbolsFunction& symbolsFunction)
{
    auto symbols = symbolsFunction->symbols.value.map([](auto& symbol) {
        return CSSCounterStyleDescriptors::Symbol { false, symbol.value };
    });
    return create(CSSCounterStyleDescriptors::createForSymbolsFunction(Style::symbolsSystemFromKeyword(symbolsFunction->system), WTF::move(symbols)), false);
}

void CSSRegisteredCounterStyle::setFallbackReference(Ref<CSSRegisteredCounterStyle>&& fallback)
{
    m_fallbackReference = WeakPtr { fallback };
}

// The counter's system value is promoted to the value of the counter we are extending.
void CSSRegisteredCounterStyle::extendAndResolve(const CSSRegisteredCounterStyle& extendedCounterStyle)
{
    m_descriptors.m_isExtendedResolved = true;

    setSystem(extendedCounterStyle.system());
    setFirstSymbolValueForFixedSystem(extendedCounterStyle.firstSymbolValueForFixedSystem());

    if (!explicitlySetDescriptors().contains(CSSCounterStyleDescriptors::ExplicitlySetDescriptors::Negative))
        setNegative(extendedCounterStyle.negative());
    if (!explicitlySetDescriptors().contains(CSSCounterStyleDescriptors::ExplicitlySetDescriptors::Prefix))
        setPrefix(extendedCounterStyle.prefix());
    if (!explicitlySetDescriptors().contains(CSSCounterStyleDescriptors::ExplicitlySetDescriptors::Suffix))
        setSuffix(extendedCounterStyle.suffix());
    if (!explicitlySetDescriptors().contains(CSSCounterStyleDescriptors::ExplicitlySetDescriptors::Range))
        setRanges(extendedCounterStyle.ranges());
    if (!explicitlySetDescriptors().contains(CSSCounterStyleDescriptors::ExplicitlySetDescriptors::Pad))
        setPad(extendedCounterStyle.pad());
    if (!explicitlySetDescriptors().contains(CSSCounterStyleDescriptors::ExplicitlySetDescriptors::Fallback)) {
        setFallbackName(extendedCounterStyle.fallbackName());
        m_fallbackReference = extendedCounterStyle.m_fallbackReference;
    }
    if (!explicitlySetDescriptors().contains(CSSCounterStyleDescriptors::ExplicitlySetDescriptors::Symbols))
        setSymbols(extendedCounterStyle.symbols());
    if (!explicitlySetDescriptors().contains(CSSCounterStyleDescriptors::ExplicitlySetDescriptors::AdditiveSymbols))
        setAdditiveSymbols(extendedCounterStyle.additiveSymbols());
    if (!explicitlySetDescriptors().contains(CSSCounterStyleDescriptors::ExplicitlySetDescriptors::SpeakAs))
        setSpeakAs(extendedCounterStyle.speakAs());
}
} // namespace WebCore
