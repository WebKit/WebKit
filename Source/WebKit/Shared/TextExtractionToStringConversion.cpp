/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "TextExtractionToStringConversion.h"

#include <WebCore/HTMLNames.h>
#include <WebCore/ICUSearcher.h>
#include <WebCore/TextExtractionTypes.h>
#include <wtf/Borrow.h>
#include <wtf/EnumSet.h>
#include <wtf/JSONValues.h>
#include <wtf/RunLoop.h>
#include <wtf/Scope.h>
#include <wtf/TZoneMallocInlines.h>
#include <unicode/ubrk.h>
#include <unicode/uchar.h>
#include <unicode/unorm2.h>
#include <unicode/utf16.h>
#include <wtf/text/CharacterProperties.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/StringToIntegerConversion.h>
#include <wtf/text/TextBreakIterator.h>
#include <wtf/unicode/CharacterNames.h>

#if PLATFORM(COCOA)
#include "TextExtractionTokenizer.h"
#endif

namespace WebKit {

using namespace WebCore;

static String removeZeroWidthCharacters(const String& string)
{
    if (string.is8Bit())
        return string;

    return string.removeCharacters([](char16_t character) {
        switch (character) {
        case zeroWidthSpace:
        case zeroWidthNonJoiner:
        case zeroWidthJoiner:
        case zeroWidthNoBreakSpace:
        case wordJoiner:
        case functionApplication:
        case invisibleTimes:
        case invisibleSeparator:
            return true;
        default:
            return false;
        }
    });
}

static String trimAndSimplifyWhitespace(const String& string)
{
    return string.trim(isASCIIWhitespace).simplifyWhiteSpace(isASCIIWhitespace);
}

static constexpr uint64_t linkContextWords = 5;

static Vector<CharacterRange> characterRangesFromLinks(const Vector<std::pair<URL, CharacterRange>>& links)
{
    return links.map([](auto& pair) {
        return pair.second;
    });
}

static String truncateByWordCount(StringView text, uint64_t wordLimit, const Vector<CharacterRange>& linkCharacterRanges = { })
{
    auto truncateComponent = [wordLimit](auto&& component, const Vector<CharacterRange>& localLinkRanges) -> String {
        if (component.isEmpty())
            return emptyString();

        if (!wordLimit)
            return makeString(u"…"_str);

        auto* iterator = WTF::wordBreakIterator(component);
        if (!iterator)
            return component.toString();

        Vector<std::pair<int, int>> wordPositions;
        int position = 0;
        int stringLength = component.length();
        int wordStart = 0;

        while (position < stringLength) {
            wordStart = position;
            position = ubrk_following(iterator, position);
            if (position == UBRK_DONE)
                break;

            if (!position || !u_isalnum(component[position - 1]))
                continue;

            wordPositions.append({ wordStart, position });
        }

        uint64_t totalWords = wordPositions.size();
        if (totalWords <= wordLimit)
            return component.toString();

        int simpleCutPosition = wordPositions[wordLimit - 1].second;

        const auto linksBeyondCut = [&] {
            Vector<CharacterRange> linksBeyondCut;
            for (auto& range : borrow(localLinkRanges)) {
                if (range.location + range.length > static_cast<uint64_t>(simpleCutPosition))
                    linksBeyondCut.append(range);
            }
            return linksBeyondCut;
        }();

        if (linksBeyondCut.isEmpty())
            return makeString(component.left(simpleCutPosition), u"…"_str);

        const auto protectedRanges = [&] {
            Vector<std::pair<uint64_t, uint64_t>> protectedRanges;
            for (auto& linkRange : borrow(linksBeyondCut)) {
                uint64_t linkStart = linkRange.location;
                uint64_t linkEnd = linkRange.location + linkRange.length;

                std::optional<uint64_t> firstWordIndex;
                std::optional<uint64_t> lastWordIndex;
                if (!linkRange.length) {
                    for (uint64_t i = 0; i < totalWords; ++i) {
                        if (static_cast<uint64_t>(wordPositions[i].first) >= linkStart || static_cast<uint64_t>(wordPositions[i].second) >= linkStart) {
                            firstWordIndex = i;
                            lastWordIndex = i;
                            break;
                        }
                    }
                    if (!firstWordIndex && totalWords > 0) {
                        firstWordIndex = totalWords - 1;
                        lastWordIndex = totalWords - 1;
                    }
                } else {
                    for (uint64_t i = 0; i < totalWords; ++i) {
                        auto [wordStart, wordEnd] = wordPositions[i];
                        if (static_cast<uint64_t>(wordEnd) > linkStart && static_cast<uint64_t>(wordStart) < linkEnd) {
                            if (!firstWordIndex)
                                firstWordIndex = i;
                            lastWordIndex = i;
                        }
                    }
                }

                if (!firstWordIndex)
                    continue;

                uint64_t rangeStart;
                uint64_t rangeEnd;
                if (!linkRange.length) {
                    // Zero-length ranges are virtual boundary markers. Protect linkContextWords
                    // words ending at the anchor (the link is adjacent, not overlapping).
                    rangeStart = *firstWordIndex >= linkContextWords ? *firstWordIndex - linkContextWords + 1 : 0;
                    rangeEnd = *lastWordIndex;
                } else {
                    rangeStart = *firstWordIndex > linkContextWords ? *firstWordIndex - linkContextWords : 0;
                    rangeEnd = std::min(*lastWordIndex + linkContextWords, totalWords - 1);
                }
                protectedRanges.append({ rangeStart, rangeEnd });
            }
            std::ranges::sort(borrow(protectedRanges));
            return protectedRanges;
        }();

        if (protectedRanges.isEmpty())
            return makeString(component.left(simpleCutPosition), u"…"_str);

        Vector<std::pair<uint64_t, uint64_t>> mergedRanges;
        mergedRanges.append(protectedRanges[0]);
        for (size_t i = 1; i < protectedRanges.size(); ++i) {
            if (protectedRanges[i].first <= mergedRanges.last().second + 1)
                mergedRanges.last().second = std::max(mergedRanges.last().second, protectedRanges[i].second);
            else
                mergedRanges.append(protectedRanges[i]);
        }

        uint64_t totalProtectedWords = 0;
        for (auto& [rangeStart, rangeEnd] : mergedRanges)
            totalProtectedWords += rangeEnd - rangeStart + 1;

        while (totalProtectedWords > wordLimit && !mergedRanges.isEmpty()) {
            uint64_t excess = totalProtectedWords - wordLimit;
            uint64_t rangeSize = mergedRanges.first().second - mergedRanges.first().first + 1;
            if (excess >= rangeSize) {
                totalProtectedWords -= rangeSize;
                mergedRanges.removeAt(0);
            } else {
                mergedRanges.first().first += excess;
                totalProtectedWords -= excess;
            }
        }

        if (mergedRanges.isEmpty())
            return makeString(component.left(simpleCutPosition), u"…"_str);

        uint64_t headWords = wordLimit > totalProtectedWords ? wordLimit - totalProtectedWords : 0;

        StringBuilder builder;
        if (headWords > 0) {
            int headEndPosition = wordPositions[headWords - 1].second;
            builder.append(component.left(headEndPosition));
        }

        std::optional<uint64_t> lastEmittedWordIndex;
        if (headWords > 0)
            lastEmittedWordIndex = headWords - 1;

        for (auto& [rangeStart, rangeEnd] : borrow(mergedRanges)) {
            if (rangeEnd < headWords)
                continue;

            uint64_t effectiveStart = std::max(rangeStart, headWords);

            if (!lastEmittedWordIndex || effectiveStart > *lastEmittedWordIndex + 1)
                builder.append(u"…"_str);

            int charStart = wordPositions[effectiveStart].first;
            int charEnd = wordPositions[rangeEnd].second;
            builder.append(component.substring(charStart, charEnd - charStart));
            lastEmittedWordIndex = rangeEnd;
        }

        if (!lastEmittedWordIndex || *lastEmittedWordIndex < totalWords - 1)
            builder.append(u"…"_str);

        return builder.toString();
    };

    Vector<String> result;
    uint64_t cumulativeOffset = 0;
    for (auto component : text.splitAllowingEmptyEntries('\n')) {
        uint64_t componentStart = cumulativeOffset;
        uint64_t componentLength = component.length();

        Vector<CharacterRange> localRanges;
        for (auto& range : borrow(linkCharacterRanges)) {
            uint64_t rangeStart = range.location;
            uint64_t rangeEnd = range.location + range.length;
            bool overlapsComponent = rangeEnd > componentStart && rangeStart < componentStart + componentLength;
            bool isZeroLengthAtEnd = !range.length && rangeStart == componentStart + componentLength;
            if (overlapsComponent || isZeroLengthAtEnd) {
                uint64_t localStart = rangeStart > componentStart ? rangeStart - componentStart : 0;
                uint64_t localEnd = std::min(rangeEnd - componentStart, componentLength);
                localRanges.append({ localStart, localEnd - localStart });
            }
        }

        result.append(truncateComponent(component, localRanges));
        cumulativeOffset += componentLength + 1;
    }

    return makeStringByJoining(borrow(result)->span(), "\n"_s);
}

static bool isEmptyMarkdownListItem(StringView line)
{
    return line == "-"_s || line == "- "_s;
}

std::optional<ExtractedNodeInfo> parseExtractedNodeInfo(StringView identifierString)
{
    Vector<uint64_t, 3> values;
    for (auto component : identifierString.split('_')) {
        auto rawValue = parseInteger<uint64_t>(component);
        if (!rawValue)
            return { };

        values.append(*rawValue);
    }

    auto validate = []<typename T>(uint64_t rawValue) -> std::optional<T> {
        if (!T::isValidIdentifier(rawValue))
            return { };
        return T { rawValue };
    };

    if (values.size() == 1) {
        if (auto node = validate.operator()<NodeIdentifier>(values.first()))
            return { { { }, WTF::move(*node) } };
    } else if (values.size() == 3) {
        auto frame = validate.operator()<FrameIdentifier>((values[0] << 32) | values[1]);
        auto node = validate.operator()<NodeIdentifier>(values[2]);
        if (frame && node)
            return { { WTF::move(frame), WTF::move(*node) } };
    }

    return { };
}

enum class TextExtractionVersionBehavior : uint8_t {
    TagNameForTextFormControls,
};
using TextExtractionVersionBehaviors = EnumSet<TextExtractionVersionBehavior>;
static constexpr auto currentTextExtractionOutputVersion = 2;

static String commaSeparatedString(const Vector<String>& parts)
{
    return makeStringByJoining(borrow(parts)->span(), ","_s);
}

static String escapeString(const String& string)
{
    auto result = string;
    result = makeStringByReplacingAll(result, '\\', "\\\\"_s);
    result = makeStringByReplacingAll(result, '\n', "\\n"_s);
    result = makeStringByReplacingAll(result, '\r', "\\r"_s);
    result = makeStringByReplacingAll(result, '\t', "\\t"_s);
    result = makeStringByReplacingAll(result, '\'', "\\'"_s);
    result = makeStringByReplacingAll(result, '"', "\\\""_s);
    result = makeStringByReplacingAll(result, '\0', "\\0"_s);
    result = makeStringByReplacingAll(result, '\b', "\\b"_s);
    result = makeStringByReplacingAll(result, '\f', "\\f"_s);
    result = makeStringByReplacingAll(result, '\v', "\\v"_s);
    return result;
}

static String escapeAttributeValue(const String& value)
{
    return escapeString(trimAndSimplifyWhitespace(value));
}

static String escapeStringForHTML(const String& string)
{
    auto result = string;
    result = makeStringByReplacingAll(result, '&', "&amp;"_s);
    result = makeStringByReplacingAll(result, '\\', "\\\\"_s);
    result = makeStringByReplacingAll(result, '<', "&lt;"_s);
    result = makeStringByReplacingAll(result, '>', "&gt;"_s);
    // FIXME: Consider representing hard line breaks using <br>.
    result = makeStringByReplacingAll(result, '\n', " "_s);
    result = makeStringByReplacingAll(result, '\r', " "_s);
    result = makeStringByReplacingAll(result, '\'', "&#39;"_s);
    result = makeStringByReplacingAll(result, '"', "&quot;"_s);
    result = makeStringByReplacingAll(result, '\0', "\\0"_s);
    result = makeStringByReplacingAll(result, '\b', "\\b"_s);
    result = makeStringByReplacingAll(result, '\f', "\\f"_s);
    result = makeStringByReplacingAll(result, '\v', "\\v"_s);
    return result;
}

static String escapeStringForMarkdown(const String& string)
{
    auto result = string;
    result = makeStringByReplacingAll(result, '\\', "\\\\"_s);
    result = makeStringByReplacingAll(result, '[', "\\["_s);
    result = makeStringByReplacingAll(result, ']', "\\]"_s);
    result = makeStringByReplacingAll(result, '(', "\\("_s);
    result = makeStringByReplacingAll(result, ')', "\\)"_s);
    result = makeStringByReplacingAll(result, "~~"_s, "\\~\\~"_s);
    return result;
}

struct TextExtractionLine {
    unsigned lineIndex { 0 };
    unsigned indentLevel { 0 };
    unsigned enclosingBlockNumber { 0 };
    unsigned superscriptLevel { 0 };
    unsigned visualBlockContainerNumber { 0 };
    std::optional<String> nodeIdentifier { };
    bool cachedChildTextIsRedundant { false };
};

struct TableLinePosition {
    unsigned tableIndex { 0 };
    std::optional<unsigned> rowIndex;
    unsigned columnIndex { 0 };
    unsigned columnSpan { 1 };
    bool isHeader { false };
};

struct TextExtractionAggregatedLine {
    String textForClient;
    TextExtractionLine metadata;
    String textForCache;
};

static bool shouldEmitFullStopBetweenLines(const TextExtractionLine& previous, const String& previousText, const TextExtractionLine& line, const String& text)
{
    if (previous.enclosingBlockNumber != line.enclosingBlockNumber)
        return false;

    if (previous.superscriptLevel + 1 != line.superscriptLevel)
        return false;

    return parseInteger<unsigned>(previousText) && parseInteger<unsigned>(text);
}

static bool shouldJoinWithPreviousLine(const TextExtractionLine& previous, const String& previousText, const TextExtractionLine& line, const String& text)
{
    if (previous.enclosingBlockNumber != line.enclosingBlockNumber)
        return false;

    ASSERT(!previousText.isEmpty());
    bool textIsNumericValue = false;
    text.toDouble(&textIsNumericValue);
    return isCurrencySymbol(previousText[previousText.length() - 1]) && textIsNumericValue;
}

static bool shouldEmitExtraSpace(char16_t previousCharacter, char16_t nextCharacter)
{
    if (isUnicodeWhitespace(previousCharacter) || isUnicodeWhitespace(nextCharacter))
        return false;

    auto previousCharacterMask = U_GET_GC_MASK(previousCharacter);
    if (isOpeningPunctuation(previousCharacterMask) || (previousCharacterMask & U_GC_PI_MASK))
        return false;

    auto nextCharacterMask = U_GET_GC_MASK(nextCharacter);
    if (isOpeningPunctuation(nextCharacterMask) || (nextCharacterMask & U_GC_PI_MASK))
        return true;

    return !(nextCharacterMask & U_GC_PO_MASK);
}

enum class HasAdjacentLinkAfter : bool { No, Yes };

static String lineWithoutNodeIdentifier(const String&, const std::optional<String>&);

struct FoldedTextResult {
    String text;
    Vector<unsigned> sourceOffsetByFoldedIndex;
};

static FoldedTextResult foldForReplacement(const String& source)
{
    auto quoteFolded = foldQuoteMarks(source);

    UErrorCode status = U_ZERO_ERROR;
    auto* normalizer = unorm2_getNFDInstance(&status);
    ASSERT(U_SUCCESS(status));

    StringBuilder builder;
    builder.reserveCapacity(quoteFolded.length());
    Vector<unsigned> sourceOffsetByFoldedIndex;
    sourceOffsetByFoldedIndex.reserveCapacity(quoteFolded.length() + 1);

    auto appendCodePoint = [&](StringView chunk, unsigned originalStart) {
        auto folded = chunk.toString().foldCase();
        if (folded.containsOnlyASCII()) {
            for (unsigned i = 0; i < folded.length(); ++i) {
                builder.append(folded[i]);
                sourceOffsetByFoldedIndex.append(originalStart);
            }
            return;
        }

        auto upconverted = StringView { folded }.upconvertedCharacters();
        auto foldedSpan = upconverted.span();

        std::array<char16_t, 16> stackBuffer;
        Vector<char16_t> heapBuffer;
        std::span<const char16_t> decomposed;
        status = U_ZERO_ERROR;
        int32_t needed = unorm2_normalize(normalizer, foldedSpan.data(), foldedSpan.size(), stackBuffer.data(), stackBuffer.size(), &status);
        if (U_SUCCESS(status))
            decomposed = std::span { stackBuffer }.first(static_cast<size_t>(needed));
        else {
            ASSERT(status == U_BUFFER_OVERFLOW_ERROR);
            heapBuffer.grow(needed);
            status = U_ZERO_ERROR;
            unorm2_normalize(normalizer, foldedSpan.data(), foldedSpan.size(), borrow(heapBuffer)->mutableSpan().data(), heapBuffer.size(), &status);
            ASSERT(U_SUCCESS(status));
            decomposed = heapBuffer.span();
        }

        for (size_t i = 0; i < decomposed.size();) {
            char32_t codePoint = 0;
            U16_NEXT(decomposed, i, decomposed.size(), codePoint);
            if (u_charType(codePoint) == U_NON_SPACING_MARK)
                continue;

            if (U_IS_BMP(codePoint)) {
                builder.append(static_cast<char16_t>(codePoint));
                sourceOffsetByFoldedIndex.append(originalStart);
            } else {
                builder.append(U16_LEAD(codePoint));
                sourceOffsetByFoldedIndex.append(originalStart);
                builder.append(U16_TRAIL(codePoint));
                sourceOffsetByFoldedIndex.append(originalStart);
            }
        }
    };

    auto quoteFoldedView = StringView { quoteFolded };
    for (unsigned i = 0; i < quoteFoldedView.length();) {
        unsigned start = i;
        char32_t codePoint;
        U16_NEXT(quoteFoldedView, i, quoteFoldedView.length(), codePoint);
        appendCodePoint(quoteFoldedView.substring(start, i - start), start);
    }
    sourceOffsetByFoldedIndex.append(quoteFolded.length());
    ASSERT(sourceOffsetByFoldedIndex.size() == builder.length() + 1);

    return { builder.toString(), WTF::move(sourceOffsetByFoldedIndex) };
}

String foldTextForReplacement(const String& source)
{
    return foldForReplacement(source).text;
}

static bool isWordCharacter(char32_t codePoint)
{
    return !!u_isalnum(codePoint);
}

static bool anchorsToWordBoundary(char32_t codePoint)
{
    if (!isWordCharacter(codePoint))
        return false;

    switch (u_getIntPropertyValue(codePoint, UCHAR_LINE_BREAK)) {
    case U_LB_IDEOGRAPHIC:
    case U_LB_COMPLEX_CONTEXT:
    case U_LB_CONDITIONAL_JAPANESE_STARTER:
    case U_LB_NONSTARTER:
    case U_LB_H2:
    case U_LB_H3:
    case U_LB_JL:
    case U_LB_JV:
    case U_LB_JT:
        return false;
    default:
        return true;
    }
}

static bool matchIsWordBounded(StringView text, StringView key, unsigned start)
{
    bool keyMayComprisePartOfAnEmailAddress = key.contains("@"_s);
    if (keyMayComprisePartOfAnEmailAddress)
        return true;

    if (start && anchorsToWordBoundary(key.codePointAt(0)) && isWordCharacter(text.codePointBefore(start)))
        return false;

    auto end = start + key.length();
    return end >= text.length() || !anchorsToWordBoundary(key.codePointBefore(key.length())) || !isWordCharacter(text.codePointAt(end));
}

String applyReplacements(const String& text, const Vector<std::pair<String, String>>& replacementStrings)
{
    if (replacementStrings.isEmpty())
        return text;

    auto folded = foldForReplacement(text);
    auto foldedView = StringView { folded.text };
    StringBuilder result;
    result.reserveCapacity(text.length());
    unsigned cursor = 0;
    while (cursor < foldedView.length()) {
        bool matched = false;
        for (auto& [foldedKey, replacement] : borrow(replacementStrings)) {
            if (foldedKey.isEmpty()) {
                ASSERT_NOT_REACHED();
                break;
            }

            if (foldedKey.length() > foldedView.length() - cursor)
                continue;

            if (foldedView.substring(cursor, foldedKey.length()) != foldedKey)
                continue;

            if (!matchIsWordBounded(foldedView, foldedKey, cursor))
                continue;

            result.append(replacement);
            cursor += foldedKey.length();
            matched = true;
            break;
        }

        if (matched)
            continue;

        unsigned originalStart = folded.sourceOffsetByFoldedIndex[cursor];
        unsigned originalEnd = folded.sourceOffsetByFoldedIndex[cursor + 1];
        result.append(StringView { text }.substring(originalStart, originalEnd - originalStart));
        ++cursor;
    }
    return result.toString();
}

class TextExtractionAggregator : public RefCounted<TextExtractionAggregator> {
    WTF_MAKE_NONCOPYABLE(TextExtractionAggregator);
    WTF_MAKE_TZONE_ALLOCATED(TextExtractionAggregator);
public:
    TextExtractionAggregator(TextExtractionOptions&& options, CompletionHandler<void(TextExtractionResult&&)>&& completion)
        : m_options(WTF::move(options))
        , m_completion(WTF::move(completion))
    {
        if (version() >= 2)
            m_versionBehaviors.add(TextExtractionVersionBehavior::TagNameForTextFormControls);
    }

    ~TextExtractionAggregator()
    {
        addNativeMenuItemsIfNeeded();
        addVersionNumberIfNeeded();
        m_completion({ takeResults(), m_filteredOutAnyText, std::exchange(m_shortenedURLStrings, { }), std::exchange(m_textToContainerMap, { }), std::exchange(m_lineContents, { }) });
    }

    void replaceTableLinesWithTables()
    {
        struct CellText {
            unsigned columnIndex { 0 };
            unsigned columnSpan { 1 };
            bool isHeader { false };
            Vector<String> parts;
        };

        struct TableText {
            size_t firstLineIndex { 0 };
            Vector<size_t> lineIndices;
            Vector<String> captionParts;
            Vector<Vector<CellText>> rows;
        };

        Vector<std::optional<TableText>> tables(m_nextTableIndex);
        Borrow borrowedTables = tables;
        Borrow borrowedLines = m_lines;
        Borrow borrowedTableLinePositions = m_tableLinePositions;
        for (size_t lineIndex = 0; lineIndex < m_lines.size() && lineIndex < m_tableLinePositions.size(); ++lineIndex) {
            auto& position = borrowedTableLinePositions[lineIndex];
            if (!position)
                continue;

            auto& table = borrowedTables[position->tableIndex];
            if (!table)
                table = TableText { .firstLineIndex = lineIndex, .lineIndices = { }, .captionParts = { }, .rows = { } };

            table->lineIndices.append(lineIndex);
            auto text = borrowedLines[lineIndex].textForClient.trim(isASCIIWhitespace);
            if (!position->rowIndex) {
                if (!text.isEmpty())
                    table->captionParts.append(WTF::move(text));
                continue;
            }

            auto rowIndex = *position->rowIndex;
            if (table->rows.size() <= rowIndex)
                table->rows.grow(rowIndex + 1);

            Borrow rows = table->rows;
            auto& row = rows[rowIndex];
            if (row.isEmpty() || row.last().columnIndex != position->columnIndex)
                row.append({ .columnIndex = position->columnIndex, .columnSpan = position->columnSpan, .isHeader = position->isHeader, .parts = { } });
            if (!text.isEmpty())
                row.last().parts.append(WTF::move(text));
        }

        for (size_t tableIndex = 0; tableIndex < tables.size(); ++tableIndex) {
            auto& table = borrowedTables[tableIndex];
            if (!table)
                continue;

            Borrow rows = table->rows;
            unsigned columnCount = 0;
            for (auto& row : rows) {
                for (auto& cell : borrow(row))
                    columnCount = std::max(columnCount, cell.columnIndex + cell.columnSpan);
            }

            static constexpr size_t maximumCellCountForTableLayout = 100000;
            if (rows->size() * columnCount > maximumCellCountForTableLayout)
                continue;

            for (auto lineIndex : borrow(table->lineIndices))
                borrowedLines[lineIndex].textForClient = { };

            auto repeatedStrings = [&](const String& string) {
                Vector<String> strings;
                strings.fill(string, columnCount);
                return strings;
            };

            auto cellStrings = [&](const Vector<CellText>& row) {
                auto strings = repeatedStrings(emptyString());
                for (auto& cell : borrow(row)) {
                    if (cell.columnIndex >= columnCount)
                        continue;
                    auto text = makeStringByJoining(borrow(cell.parts)->span(), " "_s);
                    if (useMarkdownOutput())
                        text = makeStringByReplacingAll(text, '|', "\\|"_s);
                    borrow(strings)[cell.columnIndex] = makeStringByReplacingAll(text, '\n', " "_s);
                }
                return strings;
            };

            Vector<String> tableLines;
            if (!table->captionParts.isEmpty()) {
                tableLines.append(makeStringByJoining(borrow(table->captionParts)->span(), " "_s));
                if (useMarkdownOutput())
                    tableLines.append(emptyString());
            }

            if (columnCount) {
                if (useMarkdownOutput()) {
                    auto markdownRow = [](const Vector<String>& cells) {
                        return makeString("| "_s, makeStringByJoining(borrow(cells)->span(), " | "_s), " |"_s);
                    };
                    auto& firstRow = rows->first();
                    bool firstRowIsHeader = !firstRow.isEmpty() && std::ranges::all_of(firstRow, [](auto& cell) {
                        return cell.isHeader;
                    });
                    tableLines.append(markdownRow(firstRowIsHeader ? cellStrings(firstRow) : repeatedStrings(emptyString())));
                    tableLines.append(markdownRow(repeatedStrings("---"_s)));
                    for (size_t rowIndex = firstRowIsHeader ? 1 : 0; rowIndex < rows->size(); ++rowIndex)
                        tableLines.append(markdownRow(cellStrings(rows[rowIndex])));
                } else {
                    for (auto& row : rows)
                        tableLines.append(makeStringByJoining(cellStrings(row).span(), "\t"_s));
                }
            }

            auto& line = borrowedLines[table->firstLineIndex];
            auto blockNumber = std::numeric_limits<unsigned>::max() - static_cast<unsigned>(tableIndex);
            line.textForClient = makeStringByJoining(borrow(tableLines)->span(), "\n"_s);
            line.textForCache = { };
            line.metadata.enclosingBlockNumber = blockNumber;
            line.metadata.visualBlockContainerNumber = blockNumber;
            line.metadata.superscriptLevel = 0;
        }
    }

    String takeResults()
    {
        if (useJSONOutput()) {
            auto rootObject = WTF::move(m_rootJSONObject);
            if (!rootObject) {
                ASSERT_NOT_REACHED();
                return "{}"_s;
            }

            return rootObject->toJSONString();
        }

        if (useMarkdownOutput() || usePlainTextOutput())
            replaceTableLinesWithTables();

        m_lines.removeAllMatching([](auto& line) {
            return line.textForClient.isEmpty();
        });

        if (useMarkdownOutput()) {
            m_lines.removeAllMatching([](auto& line) {
                return isEmptyMarkdownListItem(line.textForClient);
            });
        }

        if (m_lines.size() > 1) {
            Vector<TextExtractionAggregatedLine> unduplicatedLines(ReserveCapacityTag { }, m_lines.size());
            for (auto& line : borrow(m_lines)) {
                if (unduplicatedLines.isEmpty() || unduplicatedLines.last().textForClient != line.textForClient)
                    unduplicatedLines.append(WTF::move(line));
            }
            m_lines = WTF::move(unduplicatedLines);
        }

        if (useTextTreeOutput() || useHTMLOutput()) {
            if (useTextTreeOutput()) {
                m_lineContents = m_lines.map([this](auto& line) {
                    std::optional<String> nodeIdentifierInText;
                    if (line.metadata.nodeIdentifier)
                        nodeIdentifierInText = nodeIdentifierForClient(*line.metadata.nodeIdentifier);
                    return TextExtractionLineContent {
                        lineWithoutNodeIdentifier(line.textForClient, nodeIdentifierInText),
                        line.textForCache,
                        line.metadata.nodeIdentifier
                    };
                });
            }
            return makeStringByJoining(m_lines.map([](auto& line) {
                return line.textForClient;
            }), "\n"_s);
        }

        std::optional<TextExtractionLine> previousLine;
        String previousText;
        StringBuilder buffer;
        for (auto&& [text, line, cachedText] : borrow(m_lines)) {
            auto separator = [&] -> std::optional<String> {
                if (!previousLine)
                    return std::nullopt;

                if (useMarkdownOutput() && previousLine->visualBlockContainerNumber != line.visualBlockContainerNumber)
                    return "\n\n"_s;

                if (shouldJoinWithPreviousLine(*previousLine, previousText, line, text))
                    return std::nullopt;

                if (shouldEmitFullStopBetweenLines(*previousLine, previousText, line, text))
                    return "."_s;

                if (previousLine->enclosingBlockNumber == line.enclosingBlockNumber) {
                    if (shouldEmitExtraSpace(previousText[previousText.length() - 1], text[0]))
                        return " "_s;

                    return std::nullopt;
                }

                return "\n"_s;
            }();

            if (separator)
                buffer.append(WTF::move(*separator));

            previousLine = { WTF::move(line) };
            previousText = { text };
            buffer.append(WTF::move(text));
        }

        return buffer.toString();
    }

    static Ref<TextExtractionAggregator> create(TextExtractionOptions&& options, CompletionHandler<void(TextExtractionResult&&)>&& completion)
    {
        return adoptRef(*new TextExtractionAggregator(WTF::move(options), WTF::move(completion)));
    }

    void addResult(const TextExtractionLine& line, Vector<String>&& components, Vector<String>&& cachedComponents = { })
    {
        if (components.isEmpty())
            return;

        auto [lineIndex, indentLevel, enclosingBlockNumber, superscriptLevel, visualBlockContainerNumber, nodeIdentifier, cachedChildTextIsRedundant] = line;
        if (lineIndex >= m_lines.size()) {
            ASSERT_NOT_REACHED();
            return;
        }

        static constexpr auto separator = " "_s;
        auto text = makeStringByJoining(borrow(components)->span(), separator);
        auto cachedText = makeStringByJoining(borrow(cachedComponents)->span(), separator);

        if (!m_lines[lineIndex].textForClient.isEmpty()) {
            m_lines[lineIndex].textForClient = makeString(m_lines[lineIndex].textForClient, separator, WTF::move(text));
            if (!cachedText.isEmpty()) {
                m_lines[lineIndex].textForCache = m_lines[lineIndex].textForCache.isEmpty()
                    ? WTF::move(cachedText)
                    : makeString(m_lines[lineIndex].textForCache, separator, WTF::move(cachedText));
            }
            return;
        }

        Borrow borrowedLines = m_lines;
        if (usePlainTextOutput()) {
            borrowedLines[lineIndex] = { WTF::move(text), line, WTF::move(cachedText) };
            return;
        }

        StringBuilder indentation;

        if (!useMarkdownOutput()) {
            indentation.reserveCapacity(indentLevel);
            for (unsigned i = 0; i < indentLevel; ++i)
                indentation.append('\t');
        }

        borrowedLines[lineIndex] = { makeString(indentation.toString(), WTF::move(text)), line, WTF::move(cachedText) };
    }

    unsigned advanceToNextLine()
    {
        auto index = m_nextLineIndex++;
        m_lines.resize(m_nextLineIndex);
        m_tableLinePositions.resize(m_nextLineIndex);
        if (!m_tableLinePositionStack.isEmpty())
            m_tableLinePositions[index] = m_tableLinePositionStack.last();
        return index;
    }

    unsigned beginTable() { return m_nextTableIndex++; }
    void pushTableLinePosition(TableLinePosition&& position) { m_tableLinePositionStack.append(WTF::move(position)); }
    void popTableLinePosition() { m_tableLinePositionStack.removeLast(); }
    bool isInsideTable() const { return !m_tableLinePositionStack.isEmpty(); }

    NODELETE bool useTagNameForTextFormControls() const
    {
        return m_versionBehaviors.contains(TextExtractionVersionBehavior::TagNameForTextFormControls);
    }

    NODELETE bool includeRects() const
    {
        return !usePlainTextOutput() && m_options.flags.contains(TextExtractionOptionFlag::IncludeRects);
    }

    NODELETE bool includeSelectOptions() const
    {
        return !usePlainTextOutput() && m_options.flags.contains(TextExtractionOptionFlag::IncludeSelectOptions);
    }

    NODELETE bool includeTagName() const
    {
        return useTextTreeOutput() && m_options.flags.contains(TextExtractionOptionFlag::IncludeTagName);
    }

    NODELETE bool canOmitContainerIdentifiers() const
    {
        return useTextTreeOutput() && !includeTagName() && !m_options.flags.contains(TextExtractionOptionFlag::PreserveContainerIdentifiers);
    }

    NODELETE bool includeURLs() const
    {
        return !usePlainTextOutput() && m_options.flags.contains(TextExtractionOptionFlag::IncludeURLs);
    }

    NODELETE bool shortenURLs() const
    {
        return m_options.flags.contains(TextExtractionOptionFlag::ShortenURLs);
    }

    NODELETE bool usePlainTextOutput() const
    {
        return m_options.outputFormat == TextExtractionOutputFormat::PlainText;
    }

    NODELETE bool useHTMLOutput() const
    {
        return m_options.outputFormat == TextExtractionOutputFormat::HTMLMarkup;
    }

    NODELETE bool useMarkdownOutput() const
    {
        return m_options.outputFormat == TextExtractionOutputFormat::Markdown;
    }

    NODELETE bool useTextTreeOutput() const
    {
        return m_options.outputFormat == TextExtractionOutputFormat::TextTree;
    }

    NODELETE bool useJSONOutput() const
    {
        return m_options.outputFormat == TextExtractionOutputFormat::MinifiedJSON;
    }

    RefPtr<TextExtractionFilterPromise> filter(const String& text, const std::optional<FrameIdentifier>& frameIdentifier, const std::optional<NodeIdentifier>& identifier, TextExtraction::TextVisibility visibility)
    {
        if (m_options.filterCallbacks.isEmpty())
            return nullptr;

        TextExtractionFilterPromise::Producer producer;
        Ref promise = producer.promise();

        filterRecursive(text, frameIdentifier, identifier, visibility, 0, [producer = WTF::move(producer)](auto&& result) mutable {
            producer.settle(WTF::move(result));
        });

        return promise;
    }

    String redactedText(const String& text) const
    {
        return WebKit::applyReplacements(text, m_options.replacementStrings);
    }

    void applyReplacements(String& text) const
    {
        text = redactedText(text);
    }

    void truncateTextByWordLimitIfNeeded(String& text, const Vector<CharacterRange>& linkCharacterRanges = { }, HasAdjacentLinkAfter hasAdjacentLinkAfter = HasAdjacentLinkAfter::No)
    {
        if (!m_options.maxWordsPerParagraph)
            return;

        Vector<CharacterRange> ranges = linkCharacterRanges;
        if (hasAdjacentLinkAfter == HasAdjacentLinkAfter::Yes)
            ranges.append({ text.length(), 0 });

        auto truncated = truncateByWordCount(text, *m_options.maxWordsPerParagraph, ranges);
        if (truncated != text) {
            m_filteredOutAnyText = true;
            text = WTF::move(truncated);
        }
    }

    void appendToLine(unsigned lineIndex, const String& text)
    {
        if (lineIndex >= m_lines.size()) {
            ASSERT_NOT_REACHED();
            return;
        }
        m_lines[lineIndex].textForClient = makeString(m_lines[lineIndex].textForClient, text);
    }

    void pushURLString(String&& urlString)
    {
        m_urlStringStack.append(WTF::move(urlString));
    }

    NODELETE std::optional<String> currentURLString() const
    {
        if (m_urlStringStack.isEmpty())
            return std::nullopt;

        return { m_urlStringStack.last() };
    }

    void popURLString()
    {
        if (m_urlStringStack.isEmpty()) {
            ASSERT_NOT_REACHED();
            return;
        }

        m_urlStringStack.removeLast();
    }

    NODELETE void pushSuperscript() { m_superscriptLevel++; }
    NODELETE bool superscriptLevel() const { return m_superscriptLevel; }
    NODELETE void popSuperscript()
    {
        if (!m_superscriptLevel) {
            ASSERT_NOT_REACHED();
            return;
        }
        m_superscriptLevel--;
    }

    NODELETE void pushStrikethrough() { m_strikethroughLevel++; }
    NODELETE bool isInsideStrikethrough() const { return m_strikethroughLevel > 0; }
    NODELETE void popStrikethrough()
    {
        if (!m_strikethroughLevel) {
            ASSERT_NOT_REACHED();
            return;
        }
        m_strikethroughLevel--;
    }

    String stringForURL(const TextExtraction::LinkItemData& data)
    {
        return stringForURL(data.shortenedURLString, data.completedURL, ExtractedURLType::Link);
    }

    String stringForURL(const TextExtraction::ImageItemData& data)
    {
        return stringForURL(data.shortenedName, data.completedSource, ExtractedURLType::Image);
    }

    JSON::Object& rootJSONObject()
    {
        ASSERT(useJSONOutput());
        if (!m_rootJSONObject)
            m_rootJSONObject = JSON::Object::create();
        return *m_rootJSONObject;
    }

    String stringForIdentifiers(const std::optional<FrameIdentifier>& frameIdentifier, const NodeIdentifier& nodeIdentifier) const
    {
        if (!frameIdentifier || m_options.mainFrameIdentifier == frameIdentifier)
            return makeString(nodeIdentifier.toUInt64());

        auto frameIdentifierValue = frameIdentifier->toUInt64();
        return makeString(frameIdentifierValue >> 32, '_', (frameIdentifierValue & 0xFFFFFFFF), '_', nodeIdentifier.toUInt64());
    }

    String nodeIdentifierForClient(const String& nodeIdentifier) const
    {
        if (!m_options.nodeIdentifierFormatter)
            return nodeIdentifier;

        return m_nodeIdentifiersForClient.ensure(nodeIdentifier, [&] {
            return m_options.nodeIdentifierFormatter(nodeIdentifier);
        }).iterator->value;
    }

    void collectTextMapping(const String& text, const std::optional<FrameIdentifier>& frameIdentifier, const std::optional<NodeIdentifier>& nodeIdentifier, ExtractedNodeInfo::IsInteractive interactivity = ExtractedNodeInfo::IsInteractive::No)
    {
        auto trimmedText = text.trim(isASCIIWhitespace);
        if (trimmedText.isEmpty() || !nodeIdentifier)
            return;

        auto& containers = m_textToContainerMap.ensure(trimmedText, [&] {
            return Vector<ExtractedNodeInfo> { };
        }).iterator->value;

        if (auto identifiers = ExtractedNodeInfo { frameIdentifier, *nodeIdentifier, interactivity }; containers.isEmpty() || containers.last() != identifiers)
            containers.append(WTF::move(identifiers));
    }

    String shortenedURLStringForLink(const TextExtraction::LinkItemData& data)
    {
        if (shortenURLs() && data.linksToCurrentURL)
            return data.shortenedSelfLinkURLString;
        return stringForURL(data);
    }

private:
    void filterRecursive(const String& originalText, const std::optional<FrameIdentifier>& frameIdentifier, const std::optional<NodeIdentifier>& identifier, TextExtraction::TextVisibility visibility, size_t index, CompletionHandler<void(String&&)>&& completion)
    {
        if (index >= m_options.filterCallbacks.size())
            return completion(String { originalText });

        Ref promise = borrow(m_options.filterCallbacks)[index](originalText, std::optional { frameIdentifier }, std::optional { identifier }, visibility);
        promise->whenSettled(RunLoop::mainSingleton(), [originalText, completion = WTF::move(completion), protectedThis = Ref { *this }, frameIdentifier, identifier, visibility, index](auto&& result) mutable {
            if (originalText != result)
                protectedThis->m_filteredOutAnyText = true;

            if (!result)
                return completion({ });

            protectedThis->filterRecursive(WTF::move(*result), frameIdentifier, identifier, visibility, index + 1, WTF::move(completion));
        });
    }

    String stringForURL(const String& shortenedString, const URL& url, ExtractedURLType type)
    {
        auto string = [&] -> String {
            if (!url.isValid())
                return { };

            if (!shortenURLs())
                return url.string();

            auto stringToShorten = shortenedString;
            if (!m_options.topHostName.isEmpty() && stringToShorten.startsWithIgnoringASCIICase(m_options.topHostName)) {
                auto rest = stringToShorten.substring(m_options.topHostName.length());
                stringToShorten = rest.isEmpty() ? "/"_s : rest;
            }

            RefPtr cache = m_options.urlCache;
            if (!cache)
                return stringToShorten;

            auto result = cache->add(stringToShorten, url, type);
            if (!result.isEmpty())
                m_shortenedURLStrings.append(result);

            return result;
        }();

        static constexpr auto maxURLStringLength = 150;
        static constexpr auto halfTruncatedLength = maxURLStringLength / 2 - 1;

        auto stringLength = string.length();
        if (stringLength < maxURLStringLength)
            return string;

        return makeString(string.left(halfTruncatedLength), u"…"_str, string.right(halfTruncatedLength));
    }

    void addNativeMenuItemsIfNeeded()
    {
        if (usePlainTextOutput())
            return;

        if (m_options.nativeMenuItems.isEmpty())
            return;

        if (useJSONOutput()) {
            Ref itemsArray = JSON::Array::create();
            for (auto& itemTitle : borrow(m_options.nativeMenuItems))
                itemsArray->pushString(redactedText(itemTitle).impl());

            Ref menuObject = JSON::Object::create();
            menuObject->setString("type"_s, "nativePopupMenu"_s);
            menuObject->setArray("items"_s, WTF::move(itemsArray));

            if (RefPtr children = protect(rootJSONObject())->getArray("children"_s))
                children->pushObject(WTF::move(menuObject));
            return;
        }

        auto escapedQuotedItemTitles = m_options.nativeMenuItems.map([&](auto& itemTitle) {
            return makeString('\'', escapeString(redactedText(itemTitle)), '\'');
        });
        auto itemsDescription = makeString("items=["_s, commaSeparatedString(escapedQuotedItemTitles), ']');
        addResult({ advanceToNextLine(), 0 }, { "nativePopupMenu"_s, WTF::move(itemsDescription) });
    }

    void addVersionNumberIfNeeded()
    {
        if (!useJSONOutput())
            return;

        protect(rootJSONObject())->setInteger("version"_s, version());
    }

    NODELETE uint32_t version() const
    {
        return m_options.version.value_or(currentTextExtractionOutputVersion);
    }

    const TextExtractionOptions m_options;
    Vector<TextExtractionAggregatedLine> m_lines;
    Vector<TextExtractionLineContent> m_lineContents;
    mutable HashMap<String, String> m_nodeIdentifiersForClient;
    Vector<String, 1> m_urlStringStack;
    unsigned m_superscriptLevel { 0 };
    unsigned m_strikethroughLevel { 0 };
    unsigned m_nextLineIndex { 0 };
    unsigned m_nextTableIndex { 0 };
    Vector<std::optional<TableLinePosition>> m_tableLinePositions;
    Vector<TableLinePosition> m_tableLinePositionStack;
    CompletionHandler<void(TextExtractionResult&&)> m_completion;
    TextExtractionVersionBehaviors m_versionBehaviors;
    bool m_filteredOutAnyText { false };
    Vector<String> m_shortenedURLStrings;
    HashMap<String, Vector<ExtractedNodeInfo>> m_textToContainerMap;
    RefPtr<JSON::Object> m_rootJSONObject;
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(TextExtractionAggregator);

static String redactedAndEscaped(const TextExtractionAggregator& aggregator, const String& value)
{
    return escapeAttributeValue(aggregator.redactedText(value));
}

static String redactedAndEscapedForHTML(const TextExtractionAggregator& aggregator, const String& value)
{
    return escapeStringForHTML(trimAndSimplifyWhitespace(aggregator.redactedText(value)));
}

static String redactedAndEscapedForMarkdown(const TextExtractionAggregator& aggregator, const String& value)
{
    return escapeStringForMarkdown(trimAndSimplifyWhitespace(aggregator.redactedText(value)));
}

static Vector<String> eventListenerTypesToStringArray(OptionSet<TextExtraction::EventListenerCategory> eventListeners)
{
    Vector<String> result;
    if (eventListeners.contains(TextExtraction::EventListenerCategory::Click))
        result.append("click"_s);
    if (eventListeners.contains(TextExtraction::EventListenerCategory::Hover))
        result.append("hover"_s);
    if (eventListeners.contains(TextExtraction::EventListenerCategory::Touch))
        result.append("touch"_s);
    if (eventListeners.contains(TextExtraction::EventListenerCategory::Wheel))
        result.append("wheel"_s);
    if (eventListeners.contains(TextExtraction::EventListenerCategory::Keyboard))
        result.append("keyboard"_s);
    return result;
}

static String containerTypeString(TextExtraction::ContainerType containerType)
{
    switch (containerType) {
    case TextExtraction::ContainerType::ViewportConstrained:
        return "overlay"_s;
    case TextExtraction::ContainerType::List:
        return "list"_s;
    case TextExtraction::ContainerType::ListItem:
        return "list-item"_s;
    case TextExtraction::ContainerType::BlockQuote:
        return "block-quote"_s;
    case TextExtraction::ContainerType::Article:
        return "article"_s;
    case TextExtraction::ContainerType::Section:
        return "section"_s;
    case TextExtraction::ContainerType::Nav:
        return "navigation"_s;
    case TextExtraction::ContainerType::Button:
        return "button"_s;
    case TextExtraction::ContainerType::Canvas:
        return "canvas"_s;
    case TextExtraction::ContainerType::Subscript:
        return "subscript"_s;
    case TextExtraction::ContainerType::Superscript:
        return "superscript"_s;
    case TextExtraction::ContainerType::Strikethrough:
        return "strikethrough"_s;
    case TextExtraction::ContainerType::Table:
        return "table"_s;
    case TextExtraction::ContainerType::TableCaption:
        return "caption"_s;
    case TextExtraction::ContainerType::TableRow:
        return "row"_s;
    case TextExtraction::ContainerType::Generic:
        return { };
    }
    ASSERT_NOT_REACHED();
    return { };
}

static String jsonTypeStringForItem(const TextExtraction::Item& item, const TextExtractionAggregator& aggregator)
{
    return WTF::switchOn(item.data,
        [](TextExtraction::ContainerType containerType) -> String {
            auto result = containerTypeString(containerType);
            return result.isEmpty() ? "container"_str : result;
        },
        [](const TextExtraction::TextItemData&) -> String { return "text"_s; },
        [](const TextExtraction::ScrollableItemData& scrollableData) -> String { return scrollableData.isRoot ? "root"_s : "scrollable"_s; },
        [](const TextExtraction::ImageItemData&) -> String { return "image"_s; },
        [](const TextExtraction::SelectData&) -> String { return "select"_s; },
        [](const TextExtraction::ContentEditableData&) -> String { return "contentEditable"_s; },
        [&](const TextExtraction::TextFormControlData&) -> String {
            if (aggregator.useTagNameForTextFormControls())
                return item.nodeName.convertToASCIILowercase();

            return "textFormControl"_s;
        },
        [](const TextExtraction::FormData&) -> String { return "form"_s; },
        [](const TextExtraction::LinkItemData&) -> String { return "link"_s; },
        [](const TextExtraction::IFrameData&) -> String { return "iframe"_s; },
        [](const TextExtraction::MediaItemData& mediaData) -> String { return mediaData.type == TextExtraction::MediaType::Video ? "video"_s : "audio"_s; },
        [](const TextExtraction::TableCellData&) -> String { return "cell"_s; }
    );
}

static bool shouldIncludeFormControlValue(const TextExtraction::TextFormControlData& controlData, const TextExtraction::Item& item)
{
    if (controlData.value.isEmpty())
        return false;

    if (equalLettersIgnoringASCIICase(controlData.value, "on"_s))
        return false;

    bool shouldIncludeControlType = [&] {
        return std::ranges::any_of(std::array { "radio"_s, "checkbox"_s, "submit"_s, "button"_s, "range"_s, "reset"_s }, [&](const auto& typeToInclude) {
            return equalLettersIgnoringASCIICase(controlData.controlType, typeToInclude);
        });
    }();

    if (!shouldIncludeControlType)
        return false;

    return !item.children.containsIf([](auto& child) {
        auto text = child.template dataAs<TextExtraction::TextItemData>();
        return text && !text->content.template containsOnly<isASCIIWhitespace>();
    });
}

template<typename T> static Vector<String> sortedKeys(const HashMap<String, T>& dictionary)
{
    auto keys = copyToVector(dictionary.keys());
    std::ranges::sort(keys, codePointCompareLessThan);
    return keys;
}

static Ref<JSON::Array> eventListenerTypesToJSONArray(OptionSet<TextExtraction::EventListenerCategory> eventListeners)
{
    Ref result = JSON::Array::create();
    if (eventListeners.contains(TextExtraction::EventListenerCategory::Click))
        result->pushString("click"_s);
    if (eventListeners.contains(TextExtraction::EventListenerCategory::Hover))
        result->pushString("hover"_s);
    if (eventListeners.contains(TextExtraction::EventListenerCategory::Touch))
        result->pushString("touch"_s);
    if (eventListeners.contains(TextExtraction::EventListenerCategory::Wheel))
        result->pushString("wheel"_s);
    if (eventListeners.contains(TextExtraction::EventListenerCategory::Keyboard))
        result->pushString("keyboard"_s);
    return result;
}

static bool itemLacksLabelingAttributes(const TextExtraction::Item& item)
{
    if (!item.title.isEmpty())
        return false;

    if (!item.ariaAttributes.isEmpty() || !item.clientAttributes.isEmpty())
        return false;

    bool hasLabelingData = WTF::switchOn(item.data,
        [](const TextExtraction::TextFormControlData& data) {
            return !data.editable.label.isEmpty()
                || !data.editable.placeholder.isEmpty()
                || !data.name.isEmpty()
                || !data.pattern.isEmpty();
        },
        [](const TextExtraction::ImageItemData& data) {
            return !data.altText.isEmpty();
        },
        [](const TextExtraction::FormData& data) {
            return !data.name.isEmpty()
                || !data.autocomplete.isEmpty();
        },
        [](const TextExtraction::TextItemData& data) {
            if (!data.editable)
                return false;
            return !data.editable->label.isEmpty()
                || !data.editable->placeholder.isEmpty();
        },
        [](const TextExtraction::LinkItemData& data) {
            return !data.completedURL.isEmpty();
        },
        [](const TextExtraction::IFrameData& data) {
            return !data.origin.isEmpty();
        },
        [](const auto&) {
            return false;
        });
    if (hasLabelingData)
        return false;

    if (item.children.size() > 1)
        return false;

    if (item.children.size() == 1) {
        if (auto* textData = std::get_if<TextExtraction::TextItemData>(&item.children[0].data)) {
            if (textData->content.trim(isASCIIWhitespace).length() > 2)
                return false;
        }
    }

    return true;
}

static std::pair<Vector<String>, String> recognizedClassesAndIdForItem(const TextExtraction::Item& item)
{
    if (item.classNames.isEmpty() && item.idAttribute.isEmpty())
        return { };

    if (!itemLacksLabelingAttributes(item))
        return { };

#if PLATFORM(COCOA)
    auto& tokenizer = TextExtractionTokenizer::singleton();

    String idValue;
    if (!item.idAttribute.isEmpty() && tokenizer.isMostlyRecognized(item.idAttribute))
        idValue = item.idAttribute;

    Vector<String> classes;
    if (idValue.isEmpty()) {
        classes.reserveInitialCapacity(item.classNames.size());
        for (auto& className : borrow(item.classNames)) {
            if (tokenizer.isMostlyRecognized(className))
                classes.append(className);
        }
    }

    return { WTF::move(classes), WTF::move(idValue) };
#else
    return { };
#endif
}

static bool isUninformativeImage(const TextExtraction::Item&, const TextExtraction::Item& parent, const TextExtraction::Item* previousSibling, const TextExtractionAggregator&);
static const TextExtraction::Item* firstChildToEmit(const TextExtraction::Item&, const TextExtractionAggregator&);

static std::optional<std::pair<String, String>> recognizedDataAttributeForItem(const TextExtraction::Item& item, const TextExtractionAggregator& aggregator)
{
    if (item.dataAttributeCandidates.isEmpty())
        return std::nullopt;

    if (item.dataAs<TextExtraction::ContainerType>() != TextExtraction::ContainerType::Button || !item.accessibilityRole.isEmpty())
        return std::nullopt;

    if (!itemLacksLabelingAttributes(item))
        return std::nullopt;

    if (item.children.size() > 1 || (item.children.size() == 1 && !isUninformativeImage(borrow(item.children)[0], item, nullptr, aggregator)))
        return std::nullopt;

#if PLATFORM(COCOA)
    auto& tokenizer = TextExtractionTokenizer::singleton();

    std::optional<std::pair<String, String>> bestCandidate;
    double bestFraction = 0.5;
    for (auto& candidate : borrow(item.dataAttributeCandidates)) {
        auto fraction = tokenizer.recognizedFraction(candidate.second);
        if (!fraction || *fraction <= bestFraction)
            continue;

        bestFraction = *fraction;
        bestCandidate = candidate;
    }

    return bestCandidate;
#else
    return std::nullopt;
#endif
}

static void setCommonJSONProperties(JSON::Object& jsonObject, const TextExtraction::Item& item, const TextExtractionAggregator& aggregator)
{
    if (!item.nodeName.isEmpty() && !item.hasData<TextExtraction::TextItemData>())
        jsonObject.setString("nodeName"_s, item.nodeName.convertToASCIILowercase().releaseImpl());

    if (item.nodeIdentifier)
        jsonObject.setString("uid"_s, aggregator.nodeIdentifierForClient(aggregator.stringForIdentifiers(item.frameIdentifier, *item.nodeIdentifier)).impl());

    if (aggregator.includeRects()) {
        Ref rect = JSON::Object::create();
        rect->setInteger("x"_s, static_cast<int>(item.rectInRootView.x()));
        rect->setInteger("y"_s, static_cast<int>(item.rectInRootView.y()));
        rect->setInteger("width"_s, static_cast<int>(item.rectInRootView.width()));
        rect->setInteger("height"_s, static_cast<int>(item.rectInRootView.height()));
        jsonObject.setObject("rect"_s, WTF::move(rect));
    }

    if (!item.accessibilityRole.isEmpty())
        jsonObject.setString("role"_s, item.accessibilityRole.impl());

    if (!item.title.isEmpty())
        jsonObject.setString("title"_s, aggregator.redactedText(item.title).impl());

    if (item.isDisabled)
        jsonObject.setBoolean("disabled"_s, true);

    if (!item.eventListeners.isEmpty())
        jsonObject.setArray("events"_s, eventListenerTypesToJSONArray(item.eventListeners));

    if (!item.ariaAttributes.isEmpty()) {
        for (auto& [key, value] : borrow(item.ariaAttributes))
            jsonObject.setString(key.impl(), aggregator.redactedText(value).impl());
    }

    if (!item.clientAttributes.isEmpty()) {
        for (auto& [key, value] : borrow(item.clientAttributes))
            jsonObject.setString(key.impl(), value.impl());
    }

    auto [classes, idValue] = recognizedClassesAndIdForItem(item);
    if (!classes.isEmpty())
        jsonObject.setString("class"_s, makeStringByJoining(borrow(classes)->span(), " "_s).impl());
    if (!idValue.isEmpty())
        jsonObject.setString("id"_s, idValue.impl());
}

static void addJSONTextContent(Ref<JSON::Object>&& jsonObject, const TextExtraction::TextItemData& textData, const std::optional<FrameIdentifier>& frameIdentifier, const std::optional<NodeIdentifier>& identifier, TextExtractionAggregator& aggregator)
{
    CompletionHandler<void(String&&)> completion = [jsonObject = WTF::move(jsonObject), aggregator = Ref { aggregator }, selectedRange = textData.selectedRange, linkRanges = characterRangesFromLinks(textData.links)](String&& filteredText) mutable {
        if (filteredText.isEmpty())
            return;

        auto content = removeZeroWidthCharacters(trimAndSimplifyWhitespace(filteredText));
        aggregator->applyReplacements(content);
        aggregator->truncateTextByWordLimitIfNeeded(content, linkRanges);

        if (content.isEmpty())
            return;

        jsonObject->setString("content"_s, content.impl());

        if (selectedRange && selectedRange->length > 0) {
            Ref selected = JSON::Object::create();
            selected->setInteger("start"_s, selectedRange->location);
            selected->setInteger("end"_s, selectedRange->location + selectedRange->length);
            jsonObject->setObject("selected"_s, WTF::move(selected));
        }
    };

    auto originalContent = textData.content;
    RefPtr filterPromise = aggregator.filter(originalContent, frameIdentifier, identifier, textData.visibility);
    if (!filterPromise)
        return completion(WTF::move(originalContent));

    filterPromise->whenSettled(RunLoop::mainSingleton(), [completion = WTF::move(completion), originalContent](auto&& result) mutable {
        if (result)
            completion(WTF::move(*result));
        else
            completion(WTF::move(originalContent));
    });
}

static void populateJSONForItem(JSON::Object&, const TextExtraction::Item&, std::optional<NodeIdentifier>&&, TextExtractionAggregator&);

static Vector<String> selectedOptionDisplayValues(const TextExtraction::SelectData& selectData)
{
    Vector<String> displays;
    for (auto& option : borrow(selectData.options)) {
        if (!option.isSelected)
            continue;
        auto& display = !option.value.isEmpty() ? option.value : option.label;
        if (display.isEmpty())
            continue;
        displays.append(display);
    }
    return displays;
}

static Ref<JSON::Object> createJSONForChildItem(const TextExtraction::Item& item, std::optional<NodeIdentifier>&& enclosingNode, TextExtractionAggregator& aggregator)
{
    Ref jsonObject = JSON::Object::create();
    populateJSONForItem(jsonObject.get(), item, WTF::move(enclosingNode), aggregator);
    return jsonObject;
}

static void populateJSONForItem(JSON::Object& jsonObject, const TextExtraction::Item& item, std::optional<NodeIdentifier>&& enclosingNode, TextExtractionAggregator& aggregator)
{
    jsonObject.setString("type"_s, jsonTypeStringForItem(item, aggregator).impl());

    setCommonJSONProperties(jsonObject, item, aggregator);

    auto identifier = item.nodeIdentifier ? item.nodeIdentifier : enclosingNode;

    WTF::switchOn(item.data,
        [&](const TextExtraction::TextItemData& textData) {
            aggregator.collectTextMapping(textData.content, item.frameIdentifier, identifier, item.nodeIdentifier ? ExtractedNodeInfo::IsInteractive::Yes : ExtractedNodeInfo::IsInteractive::No);
            addJSONTextContent(Ref { jsonObject }, textData, item.frameIdentifier, identifier, aggregator);
        },
        [&](const TextExtraction::ScrollableItemData& scrollableData) {
            Ref contentSize = JSON::Object::create();
            contentSize->setInteger("width"_s, static_cast<int>(scrollableData.contentSize.width()));
            contentSize->setInteger("height"_s, static_cast<int>(scrollableData.contentSize.height()));
            if (scrollableData.hasOverflowItems) {
                jsonObject.setObject("contentSize"_s, WTF::move(contentSize));
                Ref scrollPosition = JSON::Object::create();
                scrollPosition->setInteger("x"_s, scrollableData.scrollPosition.x());
                scrollPosition->setInteger("y"_s, scrollableData.scrollPosition.y());
                jsonObject.setObject("scrollPosition"_s, WTF::move(scrollPosition));
            }
        },
        [&](const TextExtraction::ImageItemData& imageData) {
            if (!imageData.completedSource.isEmpty() && aggregator.includeURLs())
                jsonObject.setString("src"_s, aggregator.stringForURL(imageData).impl());
            if (!imageData.altText.isEmpty())
                jsonObject.setString("alt"_s, aggregator.redactedText(imageData.altText).impl());
        },
        [&](const TextExtraction::SelectData& selectData) {
            Ref optionsArray = JSON::Array::create();
            if (aggregator.includeSelectOptions()) {
                for (auto& option : borrow(selectData.options)) {
                    Ref object = JSON::Object::create();
                    object->setString("value"_s, aggregator.redactedText(option.value).impl());
                    object->setString("label"_s, aggregator.redactedText(option.label).impl());
                    object->setBoolean("selected"_s, option.isSelected);
                    optionsArray->pushObject(WTF::move(object));
                }
            }
            if (optionsArray->length())
                jsonObject.setArray("options"_s, WTF::move(optionsArray));
            else {
                const auto displays = selectedOptionDisplayValues(selectData);
                if (!displays.isEmpty()) {
                    Ref selectedArray = JSON::Array::create();
                    for (auto& display : displays)
                        selectedArray->pushString(aggregator.redactedText(display).impl());
                    jsonObject.setArray("selected"_s, WTF::move(selectedArray));
                }
            }
            if (selectData.isMultiple)
                jsonObject.setBoolean("multiple"_s, true);
        },
        [&](const TextExtraction::ContentEditableData& editableData) {
            if (editableData.isPlainTextOnly)
                jsonObject.setBoolean("plaintextOnly"_s, true);
            if (editableData.isFocused)
                jsonObject.setBoolean("focused"_s, true);
        },
        [&](const TextExtraction::TextFormControlData& controlData) {
            if (!controlData.controlType.isEmpty())
                jsonObject.setString("controlType"_s, controlData.controlType.impl());
            if (!controlData.autocomplete.isEmpty())
                jsonObject.setString("autocomplete"_s, controlData.autocomplete.impl());
            if (!controlData.editable.label.isEmpty())
                jsonObject.setString("label"_s, aggregator.redactedText(controlData.editable.label).impl());
            if (!controlData.editable.placeholder.isEmpty())
                jsonObject.setString("placeholder"_s, aggregator.redactedText(controlData.editable.placeholder).impl());
            if (!controlData.pattern.isEmpty())
                jsonObject.setString("pattern"_s, controlData.pattern.impl());
            if (!controlData.name.isEmpty())
                jsonObject.setString("name"_s, controlData.name.impl());
            if (shouldIncludeFormControlValue(controlData, item))
                jsonObject.setString("value"_s, aggregator.redactedText(controlData.value).impl());
            if (controlData.minLength)
                jsonObject.setInteger("minLength"_s, *controlData.minLength);
            if (controlData.maxLength)
                jsonObject.setInteger("maxLength"_s, *controlData.maxLength);
            if (controlData.isRequired)
                jsonObject.setBoolean("required"_s, true);
            if (controlData.isReadonly)
                jsonObject.setBoolean("readonly"_s, true);
            if (controlData.isChecked)
                jsonObject.setBoolean("checked"_s, true);
            if (controlData.editable.isSecure)
                jsonObject.setBoolean("secure"_s, true);
            if (controlData.editable.isFocused)
                jsonObject.setBoolean("focused"_s, true);
            if (controlData.isAutofilled)
                jsonObject.setBoolean("autofilled"_s, true);
        },
        [&](const TextExtraction::FormData& formData) {
            if (!formData.autocomplete.isEmpty())
                jsonObject.setString("autocomplete"_s, formData.autocomplete.impl());
            if (!formData.name.isEmpty())
                jsonObject.setString("name"_s, formData.name.impl());
        },
        [&](const TextExtraction::LinkItemData& linkData) {
            if (!linkData.completedURL.isEmpty() && aggregator.includeURLs())
                jsonObject.setString("url"_s, aggregator.stringForURL(linkData).impl());
            if (!linkData.target.isEmpty())
                jsonObject.setString("target"_s, linkData.target.impl());
        },
        [&](const TextExtraction::IFrameData& iframeData) {
            if (iframeData.isSameOriginAsParent)
                return;
            if (!iframeData.shortenedOrigin.isEmpty())
                jsonObject.setString("origin"_s, iframeData.shortenedOrigin.impl());
        },
        [&](const TextExtraction::MediaItemData& mediaData) {
            if (mediaData.hasControls)
                jsonObject.setBoolean("controls"_s, true);
        },
        [&](const TextExtraction::TableCellData& cellData) {
            if (cellData.isHeader)
                jsonObject.setBoolean("header"_s, true);
            if (cellData.columnSpan > 1)
                jsonObject.setInteger("colspan"_s, cellData.columnSpan);
            if (cellData.rowSpan > 1)
                jsonObject.setInteger("rowspan"_s, cellData.rowSpan);
        },
        [](auto) { }
    );

    if (!item.children.isEmpty()) {
        Ref children = JSON::Array::create();
        for (auto& child : borrow(item.children))
            children->pushObject(createJSONForChildItem(child, std::optional { identifier }, aggregator));
        jsonObject.setArray("children"_s, WTF::move(children));
    }
}

static String quoteValue(const String& value, bool conditionalQuoting)
{
    if (!conditionalQuoting || value.contains(' '))
        return makeString('\'', value, '\'');
    return value;
}

static bool hasInteractiveRole(const TextExtraction::Item& item)
{
    static constexpr auto interactiveRoles = WTF::toArray({
        "button"_s,
        "link"_s,
        "checkbox"_s,
        "radio"_s,
        "switch"_s,
        "tab"_s,
        "menuitem"_s,
        "menuitemcheckbox"_s,
        "menuitemradio"_s,
        "option"_s,
        "combobox"_s,
        "slider"_s,
        "spinbutton"_s,
        "textbox"_s,
        "searchbox"_s,
    });

    return std::ranges::any_of(interactiveRoles, [&](const auto& role) {
        return equalLettersIgnoringASCIICase(item.accessibilityRole, role);
    });
}

static bool roleIsImpliedByItemType(const TextExtraction::Item& item)
{
    auto& role = item.accessibilityRole;
    return WTF::switchOn(item.data,
        [&](TextExtraction::ContainerType type) {
            switch (type) {
            case TextExtraction::ContainerType::List:
                return equalLettersIgnoringASCIICase(role, "list"_s);
            case TextExtraction::ContainerType::ListItem:
                return equalLettersIgnoringASCIICase(role, "listitem"_s);
            case TextExtraction::ContainerType::Article:
                return equalLettersIgnoringASCIICase(role, "article"_s);
            case TextExtraction::ContainerType::Nav:
                return equalLettersIgnoringASCIICase(role, "navigation"_s);
            case TextExtraction::ContainerType::Button:
                return equalLettersIgnoringASCIICase(role, "button"_s);
            default:
                return false;
            }
        },
        [&](const TextExtraction::ImageItemData&) {
            return equalLettersIgnoringASCIICase(role, "img"_s) || equalLettersIgnoringASCIICase(role, "image"_s);
        },
        [&](const TextExtraction::LinkItemData&) {
            return equalLettersIgnoringASCIICase(role, "link"_s);
        },
        [&](const TextExtraction::FormData&) {
            return equalLettersIgnoringASCIICase(role, "form"_s);
        },
        [&](const TextExtraction::TextFormControlData&) {
            return equalLettersIgnoringASCIICase(role, "textbox"_s);
        },
        [](const auto&) {
            return false;
        });
}

static bool roleIsEmittedAsItemName(const TextExtraction::Item& item, const TextExtractionAggregator& aggregator)
{
    if (!aggregator.useTextTreeOutput() || aggregator.includeTagName())
        return false;

    if (item.dataAs<TextExtraction::ContainerType>() != TextExtraction::ContainerType::Generic)
        return false;

    return !item.accessibilityRole.isEmpty() && item.accessibilityRole.containsOnly<isASCIIAlpha>();
}

static String itemNameForRole(const String& role)
{
    if (equalLettersIgnoringASCIICase(role, "img"_s))
        return "image"_s;

    if (equalLettersIgnoringASCIICase(role, "listitem"_s))
        return containerTypeString(TextExtraction::ContainerType::ListItem);

    return role.convertToASCIILowercase();
}

static bool shouldEmitClickableToken(const TextExtraction::Item& item)
{
    return item.isVisuallyClickable && !hasInteractiveRole(item);
}

static bool shouldInlineSingleTextLabel(const TextExtraction::Item& item)
{
    return item.hasData<TextExtraction::LinkItemData>()
        || item.dataAs<TextExtraction::ContainerType>() == TextExtraction::ContainerType::Button
        || equalLettersIgnoringASCIICase(item.accessibilityRole, "button"_s);
}

enum class IncludeRectForParentItem : bool { No, Yes };

static String lineWithoutNodeIdentifier(const String& line, const std::optional<String>& identifier)
{
    if (!identifier)
        return line;

    auto token = makeString("uid="_s, *identifier);
    size_t location = line.find(token);
    if (location == notFound)
        return line;

    unsigned start = static_cast<unsigned>(location);
    unsigned end = start + token.length();
    return makeString(StringView { line }.left(start), StringView { line }.substring(end));
}

struct TextExtractionParts {
    Vector<String> textForClient;
    Vector<String> textForCache;
};

static bool isTransientAriaAttribute(StringView outputKey)
{
    return outputKey == "selected"_s || outputKey == "expanded"_s;
}

static TextExtractionParts partsForItem(const TextExtraction::Item& item, const TextExtractionAggregator& aggregator, IncludeRectForParentItem includeRectForParentItem, std::optional<NodeIdentifier> nodeIdentifierAdoptedFromOnlyChild = std::nullopt)
{
    Vector<String> parts;
    Vector<String> cachedParts;
    bool streamlined = aggregator.useTextTreeOutput();

    if (auto nodeIdentifier = item.nodeIdentifier ?: nodeIdentifierAdoptedFromOnlyChild)
        parts.append(makeString("uid="_s, aggregator.nodeIdentifierForClient(aggregator.stringForIdentifiers(item.frameIdentifier, *nodeIdentifier))));

    if (item.isDisabled) {
        parts.append("disabled"_s);
        cachedParts.append("disabled"_s);
    }

    if ((item.children.isEmpty() || includeRectForParentItem == IncludeRectForParentItem::Yes) && aggregator.includeRects() && !aggregator.useHTMLOutput()) {
        auto rect = makeString("["_s,
            static_cast<int>(item.rectInRootView.location().x()), ',', static_cast<int>(item.rectInRootView.location().y()), ";"_s,
            static_cast<int>(item.rectInRootView.size().width()), u'×', static_cast<int>(item.rectInRootView.size().height()), ']');
        parts.append(rect);
        cachedParts.append(WTF::move(rect));
    }

    if (!item.accessibilityRole.isEmpty() && !(streamlined && roleIsImpliedByItemType(item)) && !roleIsEmittedAsItemName(item, aggregator)) {
        auto role = makeString("role="_s, quoteValue(escapeAttributeValue(item.accessibilityRole), streamlined));
        parts.append(role);
        cachedParts.append(WTF::move(role));
    }

    StringView firstChildText;
    if (streamlined) {
        if (auto* firstChild = firstChildToEmit(item, aggregator)) {
            if (auto* textData = std::get_if<TextExtraction::TextItemData>(&firstChild->data))
                firstChildText = StringView { textData->content }.trim(isASCIIWhitespace);
        }
    }

    auto isRedundantWithFirstChildText = [&](const String& value) {
        return !firstChildText.isEmpty() && firstChildText.contains(value);
    };

    bool titleIsRedundant = streamlined && (equalIgnoringASCIICase(item.title, item.ariaAttributes.get("aria-label"_s)) || isRedundantWithFirstChildText(item.title));
    if (!item.title.isEmpty() && !titleIsRedundant) {
        auto title = makeString("title="_s, quoteValue(redactedAndEscaped(aggregator, item.title), streamlined));
        parts.append(title);
        cachedParts.append(WTF::move(title));
    }

    if (!streamlined) {
        auto listeners = eventListenerTypesToStringArray(item.eventListeners);
        if (!listeners.isEmpty() && !aggregator.useHTMLOutput()) {
            if (listeners.size() == 1)
                parts.append(makeString("events="_s, listeners.first()));
            else
                parts.append(makeString("events=["_s, commaSeparatedString(listeners), ']'));
        }
    }

    for (auto& key : sortedKeys(item.ariaAttributes)) {
        auto value = item.ariaAttributes.get(key);
        auto outputKey = streamlined && key.startsWith("aria-"_s) ? key.substring(5) : key;

        if (streamlined && value == "false"_s)
            continue;

        if (outputKey == "disabled"_s && value == "true"_s) {
            parts.append("disabled"_s);
            cachedParts.append("disabled"_s);
            continue;
        }

        if (streamlined && outputKey == "label"_s && isRedundantWithFirstChildText(value))
            continue;

        auto token = streamlined && value == "true"_s ? outputKey : makeString(outputKey, '=', quoteValue(redactedAndEscaped(aggregator, value), streamlined));
        parts.append(token);
        if (!streamlined || !isTransientAriaAttribute(outputKey))
            cachedParts.append(WTF::move(token));
    }

    for (auto& key : sortedKeys(item.clientAttributes)) {
        auto token = makeString(key, '=', quoteValue(item.clientAttributes.get(key), streamlined));
        parts.append(token);
        cachedParts.append(WTF::move(token));
    }

    if (aggregator.useTextTreeOutput() || aggregator.useHTMLOutput()) {
        auto [classes, idValue] = recognizedClassesAndIdForItem(item);
        if (!classes.isEmpty()) {
            auto escapedClasses = classes.map(escapeString);
            auto token = makeString("class="_s, quoteValue(makeStringByJoining(borrow(escapedClasses)->span(), " "_s), streamlined));
            parts.append(token);
            cachedParts.append(WTF::move(token));
        }
        if (!idValue.isEmpty()) {
            auto token = makeString("id="_s, quoteValue(escapeAttributeValue(idValue), streamlined));
            parts.append(token);
            cachedParts.append(WTF::move(token));
        }
        if (auto dataAttribute = recognizedDataAttributeForItem(item, aggregator)) {
            auto token = makeString(dataAttribute->first, '=', quoteValue(redactedAndEscaped(aggregator, dataAttribute->second), streamlined));
            parts.append(token);
            cachedParts.append(WTF::move(token));
        }
    }

    return { WTF::move(parts), WTF::move(cachedParts) };
}

enum class HasLineThroughStyle : bool { No, Yes };

static void addPartsForText(const TextExtraction::TextItemData& textItem, TextExtractionParts&& itemParts, const std::optional<FrameIdentifier>& frameIdentifier, const std::optional<NodeIdentifier>& enclosingNode, const TextExtractionLine& line, Ref<TextExtractionAggregator>&& aggregatorMoveIn, HasLineThroughStyle hasLineThrough = HasLineThroughStyle::No, const String& closingTag = { }, HasAdjacentLinkAfter hasAdjacentLinkAfter = HasAdjacentLinkAfter::No)
{
    Ref aggregator = WTF::move(aggregatorMoveIn);
    auto completion = [
        itemParts = WTF::move(itemParts),
        selectedRange = textItem.selectedRange,
        aggregator,
        line,
        closingTag,
        urlString = aggregator->currentURLString(),
        isStrikethrough = aggregator->isInsideStrikethrough() || hasLineThrough == HasLineThroughStyle::Yes,
        linkRanges = characterRangesFromLinks(textItem.links),
        hasAdjacentLinkAfter
    ](String&& filteredText) mutable {
        Vector<String> textParts;
        Vector<String> cachedTextParts;
        auto currentLine = line;
        bool includeSelectionAsAttribute = !aggregator->useHTMLOutput() && !aggregator->useMarkdownOutput();
        if (!filteredText.isEmpty()) {
            // Apply replacements only after filtering, so any filtering steps that rely on comparing DOM text against
            // visual data (e.g. recognized text) won't result in false positives.
            aggregator->applyReplacements(filteredText);
            aggregator->truncateTextByWordLimitIfNeeded(filteredText, linkRanges, hasAdjacentLinkAfter);

            if (aggregator->usePlainTextOutput()) {
                aggregator->addResult(currentLine, { escapeString(removeZeroWidthCharacters(trimAndSimplifyWhitespace(filteredText))) });
                return;
            }

            auto startIndex = filteredText.find([&](auto character) {
                return !isASCIIWhitespace(character);
            });

            if (startIndex == notFound) {
                if (includeSelectionAsAttribute) {
                    textParts.append("''"_s);
                    textParts.append("selected=[0,0]"_s);
                }
            } else {
                size_t endIndex = filteredText.length() - 1;
                for (size_t i = filteredText.length(); i > 0; --i) {
                    if (!isASCIIWhitespace(filteredText.codeUnitAt(i - 1))) {
                        endIndex = i - 1;
                        break;
                    }
                }

                auto trimmedContent = removeZeroWidthCharacters(filteredText.substring(startIndex, endIndex - startIndex + 1));
                if (aggregator->useHTMLOutput()) {
                    if (!closingTag.isEmpty()) {
                        aggregator->appendToLine(currentLine.lineIndex, makeString(escapeStringForHTML(trimmedContent), closingTag));
                        return;
                    }
                    textParts.append(escapeStringForHTML(trimmedContent));
                } else if (aggregator->useMarkdownOutput()) {
                    auto escapedText = escapeStringForMarkdown(trimmedContent);
                    if (valueOrDefault(urlString).containsIgnoringASCIICase(escapedText))
                        escapedText = { };
                    escapedText = (urlString && !urlString->isEmpty()) ? makeString('[', WTF::move(escapedText), "]("_s, WTF::move(*urlString), ')') : escapedText;
                    if (isStrikethrough)
                        escapedText = makeString("~~"_s, WTF::move(escapedText), "~~"_s);
                    textParts.append(WTF::move(escapedText));
                } else {
                    auto quoted = makeString('\'', escapeString(trimmedContent), '\'');
                    if (!currentLine.cachedChildTextIsRedundant)
                        cachedTextParts.append(quoted);
                    textParts.append(WTF::move(quoted));
                }

                if (includeSelectionAsAttribute && selectedRange && selectedRange->length > 0) {
                    if (!trimmedContent.isEmpty()) {
                        int newLocation = std::max(0, static_cast<int>(selectedRange->location) - static_cast<int>(startIndex));
                        int maxLength = static_cast<int>(trimmedContent.length()) - newLocation;
                        int newLength = std::min(static_cast<int>(selectedRange->length), std::max(0, maxLength));
                        if (newLocation < static_cast<int>(trimmedContent.length()) && newLength > 0)
                            textParts.append(makeString("selected=["_s, newLocation, ',', newLocation + newLength, ']'));
                        else
                            textParts.append("selected=[0,0]"_s);
                    } else
                        textParts.append("selected=[0,0]"_s);
                }
            }
        } else if (includeSelectionAsAttribute && selectedRange)
            textParts.append("selected=[0,0]"_s);

        textParts.appendVector(WTF::move(itemParts.textForClient));
        cachedTextParts.appendVector(WTF::move(itemParts.textForCache));
        aggregator->addResult(currentLine, WTF::move(textParts), WTF::move(cachedTextParts));
    };

    RefPtr filterPromise = aggregator->filter(textItem.content, frameIdentifier, enclosingNode, textItem.visibility);
    if (!filterPromise) {
        completion(String { textItem.content });
        return;
    }

    filterPromise->whenSettled(RunLoop::mainSingleton(), [originalContent = textItem.content, completion = WTF::move(completion)](auto&& result) mutable {
        if (result)
            completion(WTF::move(*result));
        else
            completion(WTF::move(originalContent));
    });
}

static void addPartsForItem(const TextExtraction::Item& item, std::optional<NodeIdentifier>&& enclosingNode, TextExtractionLine line, TextExtractionAggregator& aggregator, IncludeRectForParentItem includeRectForParentItem, HasAdjacentLinkAfter hasAdjacentLinkAfter = HasAdjacentLinkAfter::No, std::optional<NodeIdentifier> nodeIdentifierAdoptedFromOnlyChild = std::nullopt)
{
    Vector<String> parts;
    Vector<String> cachedParts;
    bool streamlined = aggregator.useTextTreeOutput();
    if (auto nodeIdentifier = item.nodeIdentifier ?: nodeIdentifierAdoptedFromOnlyChild)
        line.nodeIdentifier = aggregator.stringForIdentifiers(item.frameIdentifier, *nodeIdentifier);

    auto appendBoth = [&](String&& token) {
        cachedParts.append(token);
        parts.append(WTF::move(token));
    };
    auto appendClientOnly = [&](String&& token) {
        parts.append(WTF::move(token));
    };
    auto appendItemParts = [&] {
        auto itemParts = partsForItem(item, aggregator, includeRectForParentItem, nodeIdentifierAdoptedFromOnlyChild);
        parts.appendVector(WTF::move(itemParts.textForClient));
        cachedParts.appendVector(WTF::move(itemParts.textForCache));
    };

    WTF::switchOn(item.data,
        [&](const TextExtraction::ContainerType& containerType) {
            auto containerString = containerTypeString(containerType);

            if (aggregator.useHTMLOutput()) {
                String tagName;
                if (!item.nodeName.isEmpty())
                    tagName = item.nodeName.convertToASCIILowercase();

                if (!tagName.isEmpty()) {
                    auto attributes = partsForItem(item, aggregator, includeRectForParentItem).textForClient;
                    if (attributes.isEmpty())
                        parts.append(makeString('<', tagName, '>'));
                    else
                        parts.append(makeString('<', tagName, ' ', makeStringByJoining(borrow(attributes)->span(), " "_s), '>'));
                }
            } else if (aggregator.useMarkdownOutput()) {
                if (containerType == TextExtraction::ContainerType::BlockQuote)
                    parts.append(">"_s);
                else if (containerType == TextExtraction::ContainerType::ListItem) {
                    // FIXME: Convert ordered lists into 1., 2., 3. etc.
                    parts.append("-"_s);
                }
            } else {
                bool isGenericContainer = containerString.isEmpty();
                if (!containerString.isEmpty())
                    appendBoth(WTF::move(containerString));
                else if (aggregator.includeTagName() && !item.nodeName.isEmpty())
                    appendBoth(item.nodeName.convertToASCIILowercase());
                else if (roleIsEmittedAsItemName(item, aggregator))
                    appendBoth(itemNameForRole(item.accessibilityRole));

                appendItemParts();

                if (isGenericContainer && shouldEmitClickableToken(item))
                    appendBoth("clickable"_s);
            }
            aggregator.addResult(line, WTF::move(parts), WTF::move(cachedParts));
        },
        [&](const TextExtraction::TableCellData& cellData) {
            if (aggregator.useHTMLOutput()) {
                auto attributes = partsForItem(item, aggregator, includeRectForParentItem).textForClient;
                if (cellData.columnSpan > 1)
                    attributes.append(makeString("colspan='"_s, cellData.columnSpan, '\''));
                if (cellData.rowSpan > 1)
                    attributes.append(makeString("rowspan='"_s, cellData.rowSpan, '\''));
                auto tagName = item.nodeName.convertToASCIILowercase();
                auto closingTagForEmptyCell = item.children.isEmpty() ? makeString("</"_s, tagName, '>') : emptyString();
                if (attributes.isEmpty())
                    parts.append(makeString('<', tagName, '>', closingTagForEmptyCell));
                else
                    parts.append(makeString('<', tagName, ' ', makeStringByJoining(borrow(attributes)->span(), " "_s), '>', closingTagForEmptyCell));
            } else if (!aggregator.useMarkdownOutput()) {
                appendBoth(cellData.isHeader ? "header"_s : "cell"_s);
                if (cellData.columnSpan > 1)
                    appendBoth(makeString("colspan="_s, cellData.columnSpan));
                if (cellData.rowSpan > 1)
                    appendBoth(makeString("rowspan="_s, cellData.rowSpan));
                appendItemParts();
            }
            aggregator.addResult(line, WTF::move(parts), WTF::move(cachedParts));
        },
        [&](const TextExtraction::TextItemData& textData) {
            auto hasLineThrough = item.hasLineThrough ? HasLineThroughStyle::Yes : HasLineThroughStyle::No;
            addPartsForText(textData, partsForItem(item, aggregator, includeRectForParentItem), item.frameIdentifier, enclosingNode, line, aggregator, hasLineThrough, { }, hasAdjacentLinkAfter);
        },
        [&](const TextExtraction::ContentEditableData& editableData) {
            if (aggregator.useHTMLOutput()) {
                auto attributes = partsForItem(item, aggregator, includeRectForParentItem).textForClient;
                if (editableData.isPlainTextOnly)
                    attributes.append("contenteditable='plaintext-only'"_s);
                else
                    attributes.append("contenteditable"_s);
                if (attributes.isEmpty())
                    parts.append(makeString('<', item.nodeName.convertToASCIILowercase(), '>'));
                else
                    parts.append(makeString('<', item.nodeName.convertToASCIILowercase(), ' ', makeStringByJoining(borrow(attributes)->span(), " "_s), '>'));
            } else if (!aggregator.useMarkdownOutput()) {
                appendBoth("contentEditable"_s);
                appendItemParts();

                if (editableData.isFocused)
                    appendClientOnly("focused"_s);

                if (editableData.isPlainTextOnly)
                    appendBoth("plaintext"_s);
            }

            aggregator.addResult(line, WTF::move(parts), WTF::move(cachedParts));
        },
        [&](const TextExtraction::FormData& formData) {
            if (aggregator.useHTMLOutput()) {
                auto attributes = partsForItem(item, aggregator, includeRectForParentItem).textForClient;
                if (!formData.autocomplete.isEmpty())
                    attributes.append(makeString("autocomplete='"_s, formData.autocomplete, '\''));

                if (!formData.name.isEmpty())
                    attributes.append(makeString("name='"_s, escapeAttributeValue(formData.name), '\''));

                if (attributes.isEmpty())
                    parts.append(makeString('<', item.nodeName.convertToASCIILowercase(), '>'));
                else
                    parts.append(makeString('<', item.nodeName.convertToASCIILowercase(), ' ', makeStringByJoining(borrow(attributes)->span(), " "_s), '>'));
            } else if (!aggregator.useMarkdownOutput()) {
                appendBoth("form"_s);
                appendItemParts();
                if (!formData.autocomplete.isEmpty())
                    appendBoth(makeString("autocomplete="_s, quoteValue(formData.autocomplete, streamlined)));

                if (!formData.name.isEmpty())
                    appendBoth(makeString("name="_s, quoteValue(escapeAttributeValue(formData.name), streamlined)));
            }
            aggregator.addResult(line, WTF::move(parts), WTF::move(cachedParts));
        },
        [&](const TextExtraction::TextFormControlData& controlData) {
            auto tagName = aggregator.useTagNameForTextFormControls() ? item.nodeName.convertToASCIILowercase() : String { "textFormControl"_s };

            if (aggregator.useHTMLOutput()) {
                auto attributes = partsForItem(item, aggregator, includeRectForParentItem).textForClient;

                if (!controlData.controlType.isEmpty() && !equalIgnoringASCIICase(controlData.controlType, item.nodeName))
                    attributes.insert(0, makeString("type='"_s, controlData.controlType, '\''));

                if (!controlData.autocomplete.isEmpty())
                    attributes.append(makeString("autocomplete='"_s, controlData.autocomplete, '\''));

                if (!controlData.editable.label.isEmpty())
                    attributes.append(makeString("label='"_s, redactedAndEscaped(aggregator, controlData.editable.label), '\''));

                if (!controlData.editable.placeholder.isEmpty())
                    attributes.append(makeString("placeholder='"_s, redactedAndEscaped(aggregator, controlData.editable.placeholder), '\''));

                if (!controlData.pattern.isEmpty())
                    attributes.append(makeString("pattern='"_s, escapeString(controlData.pattern), '\''));

                if (!controlData.name.isEmpty())
                    attributes.append(makeString("name='"_s, escapeAttributeValue(controlData.name), '\''));

                if (shouldIncludeFormControlValue(controlData, item))
                    attributes.append(makeString("value='"_s, redactedAndEscaped(aggregator, controlData.value), '\''));

                if (auto minLength = controlData.minLength)
                    attributes.append(makeString("minlength="_s, *minLength));

                if (auto maxLength = controlData.maxLength)
                    attributes.append(makeString("maxlength="_s, *maxLength));

                if (controlData.isRequired)
                    attributes.append("required"_s);

                if (attributes.isEmpty())
                    parts.append(makeString('<', tagName, '>'));
                else
                    parts.append(makeString('<', tagName, ' ', makeStringByJoining(borrow(attributes)->span(), " "_s), '>'));
            } else if (!aggregator.useMarkdownOutput()) {
                appendBoth(WTF::move(tagName));
                appendItemParts();

                bool shouldIncludeType = [&] {
                    if (controlData.controlType.isEmpty())
                        return false;

                    if (equalIgnoringASCIICase(controlData.controlType, item.nodeName))
                        return false;

                    if (controlData.controlType == "text"_s)
                        return false;

                    if (controlData.editable.label.containsIgnoringASCIICase(controlData.controlType))
                        return false;

                    if (controlData.editable.placeholder.containsIgnoringASCIICase(controlData.controlType))
                        return false;

                    if (controlData.name.containsIgnoringASCIICase(controlData.controlType))
                        return false;

                    return true;
                }();

                if (shouldIncludeType) {
                    parts.insert(1, controlData.controlType);
                    cachedParts.insert(1, controlData.controlType);
                }

                if (!controlData.autocomplete.isEmpty())
                    appendBoth(makeString("autocomplete="_s, quoteValue(controlData.autocomplete, streamlined)));

                if (controlData.isReadonly)
                    appendBoth("readonly"_s);

                if (controlData.isChecked)
                    appendBoth("checked"_s);

                if (!controlData.editable.label.isEmpty()) {
                    bool skipLabel = false;
                    if (streamlined && !item.children.isEmpty()) {
                        if (auto* textData = std::get_if<TextExtraction::TextItemData>(&item.children[0].data)) {
                            auto trimmed = StringView(textData->content).trim(isASCIIWhitespace);
                            if (!trimmed.isEmpty() && trimmed.contains(controlData.editable.label))
                                skipLabel = true;
                        }
                    }
                    if (!skipLabel)
                        appendBoth(makeString("label="_s, quoteValue(redactedAndEscaped(aggregator, controlData.editable.label), streamlined)));
                }

                if (!controlData.editable.placeholder.isEmpty())
                    appendBoth(makeString("placeholder="_s, quoteValue(redactedAndEscaped(aggregator, controlData.editable.placeholder), streamlined)));

                if (!controlData.pattern.isEmpty())
                    appendBoth(makeString("pattern="_s, quoteValue(escapeString(controlData.pattern), streamlined)));

                if (!controlData.name.isEmpty())
                    appendBoth(makeString("name="_s, quoteValue(escapeAttributeValue(controlData.name), streamlined)));

                if (shouldIncludeFormControlValue(controlData, item))
                    appendBoth(makeString("value="_s, quoteValue(redactedAndEscaped(aggregator, controlData.value), streamlined)));

                if (auto minLength = controlData.minLength)
                    appendBoth(makeString("minlength="_s, *minLength));

                if (auto maxLength = controlData.maxLength)
                    appendBoth(makeString("maxlength="_s, *maxLength));

                if (controlData.isRequired)
                    appendBoth("required"_s);

                if (controlData.editable.isSecure)
                    appendBoth("secure"_s);

                if (controlData.editable.isFocused)
                    appendClientOnly("focused"_s);

                if (controlData.isAutofilled)
                    appendBoth("autofilled"_s);
            }

            aggregator.addResult(line, WTF::move(parts), WTF::move(cachedParts));
        },
        [&](const TextExtraction::LinkItemData& linkData) {
            if (aggregator.useHTMLOutput()) {
                auto attributes = partsForItem(item, aggregator, includeRectForParentItem).textForClient;

                if (!linkData.completedURL.isEmpty() && aggregator.includeURLs()) {
                    auto urlString = aggregator.shortenedURLStringForLink(linkData);
                    if (!urlString.isEmpty())
                        attributes.append(makeString("href='"_s, urlString, '\''));
                }

                if (attributes.isEmpty())
                    parts.append(makeString('<', item.nodeName.convertToASCIILowercase(), '>'));
                else
                    parts.append(makeString('<', item.nodeName.convertToASCIILowercase(), ' ', makeStringByJoining(borrow(attributes)->span(), " "_s), '>'));
            } else if (!aggregator.useMarkdownOutput()) {
                appendBoth("link"_s);
                appendItemParts();

                if (!linkData.completedURL.isEmpty() && aggregator.includeURLs()) {
                    auto urlString = aggregator.shortenedURLStringForLink(linkData);
                    if (!urlString.isEmpty())
                        appendClientOnly(makeString("url="_s, quoteValue(urlString, streamlined)));

                    // Use the canonical (non-elided) URL so self- and non-self-referencing instances of the same link agree in the cache.
                    if (streamlined)
                        cachedParts.append(makeString("url="_s, quoteValue(aggregator.stringForURL(linkData), true)));
                }
            }

            aggregator.addResult(line, WTF::move(parts), WTF::move(cachedParts));
        },
        [&](const TextExtraction::MediaItemData& mediaData) {
            if (aggregator.useHTMLOutput()) {
                auto attributes = partsForItem(item, aggregator, includeRectForParentItem).textForClient;
                if (mediaData.hasControls)
                    attributes.append("controls"_s);

                if (attributes.isEmpty())
                    parts.append(makeString('<', item.nodeName.convertToASCIILowercase(), '>'));
                else
                    parts.append(makeString('<', item.nodeName.convertToASCIILowercase(), ' ', makeStringByJoining(borrow(attributes)->span(), " "_s), '>'));
            } else if (!aggregator.useMarkdownOutput()) {
                appendBoth(mediaData.type == TextExtraction::MediaType::Video ? "video"_s : "audio"_s);
                appendItemParts();

                if (mediaData.hasControls)
                    appendBoth("controls"_s);
            }
            aggregator.addResult(line, WTF::move(parts), WTF::move(cachedParts));
        },
        [&](const TextExtraction::IFrameData& iframeData) {
            bool shouldEmitOrigin = !iframeData.isSameOriginAsParent && !iframeData.shortenedOrigin.isEmpty();
            if (aggregator.useHTMLOutput()) {
                auto attributes = partsForItem(item, aggregator, includeRectForParentItem).textForClient;

                if (shouldEmitOrigin)
                    attributes.append(makeString("src='"_s, iframeData.shortenedOrigin, '\''));

                if (attributes.isEmpty())
                    parts.append(makeString('<', item.nodeName.convertToASCIILowercase(), '>'));
                else
                    parts.append(makeString('<', item.nodeName.convertToASCIILowercase(), ' ', makeStringByJoining(borrow(attributes)->span(), " "_s), '>'));
            } else if (!aggregator.useMarkdownOutput()) {
                appendBoth("iframe"_s);
                appendItemParts();

                if (shouldEmitOrigin)
                    appendBoth(makeString("origin="_s, quoteValue(iframeData.shortenedOrigin, streamlined)));
            }

            aggregator.addResult(line, WTF::move(parts), WTF::move(cachedParts));
        },
        [&](const TextExtraction::ScrollableItemData& scrollableData) {
            if (aggregator.useHTMLOutput()) {
                auto tagName = scrollableData.isRoot ? "body"_s : item.nodeName.convertToASCIILowercase();
                auto attributes = partsForItem(item, aggregator, includeRectForParentItem).textForClient;
                if (attributes.isEmpty())
                    parts.append(makeString('<', tagName, '>'));
                else
                    parts.append(makeString('<', tagName, ' ', makeStringByJoining(borrow(attributes)->span(), " "_s), '>'));
            } else if (!aggregator.useMarkdownOutput()) {
                appendBoth(scrollableData.isRoot ? "root"_s : "scrollable"_s);
                appendItemParts();
                if (scrollableData.hasOverflowItems) {
                    appendBoth(makeString("scrollPosition=("_s, scrollableData.scrollPosition.x(), ',', scrollableData.scrollPosition.y(), ')'));
                    appendBoth(makeString("contentSize=["_s, scrollableData.contentSize.width(), u'×', scrollableData.contentSize.height(), ']'));
                }
            }
            aggregator.addResult(line, WTF::move(parts), WTF::move(cachedParts));
        },
        [&](const TextExtraction::SelectData& selectData) {
            if (aggregator.useHTMLOutput()) {
                auto attributes = partsForItem(item, aggregator, includeRectForParentItem).textForClient;
                if (!aggregator.includeSelectOptions()) {
                    const auto displays = selectedOptionDisplayValues(selectData);
                    if (!displays.isEmpty())
                        attributes.append(makeString("selected='"_s, redactedAndEscapedForHTML(aggregator, makeStringByJoining(displays, ","_s)), '\''));
                }
                if (attributes.isEmpty())
                    parts.append(makeString('<', item.nodeName.convertToASCIILowercase(), '>'));
                else
                    parts.append(makeString('<', item.nodeName.convertToASCIILowercase(), ' ', makeStringByJoining(borrow(attributes)->span(), " "_s), '>'));

                aggregator.addResult(line, WTF::move(parts), { });

                if (aggregator.includeSelectOptions()) {
                    for (auto& option : borrow(selectData.options)) {
                        auto optionLine = TextExtractionLine { aggregator.advanceToNextLine(), line.indentLevel + 1, line.enclosingBlockNumber, line.superscriptLevel, line.visualBlockContainerNumber };
                        if (option.isSelected)
                            aggregator.addResult(optionLine, { makeString("<option value='"_s, redactedAndEscapedForHTML(aggregator, option.value), "' selected>"_s, redactedAndEscapedForHTML(aggregator, option.label), "</option>"_s) }, { });
                        else
                            aggregator.addResult(optionLine, { makeString("<option value='"_s, redactedAndEscapedForHTML(aggregator, option.value), "'>"_s, redactedAndEscapedForHTML(aggregator, option.label), "</option>"_s) }, { });
                    }
                }

                aggregator.addResult({ aggregator.advanceToNextLine(), line.indentLevel, line.enclosingBlockNumber, line.superscriptLevel, line.visualBlockContainerNumber }, { makeString("</select>"_s) }, { });
            } else if (!aggregator.useMarkdownOutput()) {
                appendBoth("select"_s);
                appendItemParts();

                if (aggregator.includeSelectOptions()) {
                    for (auto& option : borrow(selectData.options)) {
                        auto optionLine = TextExtractionLine { aggregator.advanceToNextLine(), line.indentLevel + 1, line.enclosingBlockNumber, line.superscriptLevel, line.visualBlockContainerNumber };
                        Vector<String> optionParts { "option"_s };
                        if (option.isSelected)
                            optionParts.append("selected"_s);
                        if (!option.value.isEmpty())
                            optionParts.append(makeString("value="_s, quoteValue(redactedAndEscaped(aggregator, option.value), streamlined)));
                        if (!option.label.isEmpty() && !equalIgnoringASCIICase(option.label, option.value))
                            optionParts.append(makeString('\'', redactedAndEscaped(aggregator, option.label), '\''));
                        // Per-option selection is transient UI state, so these lines are excluded from the cache.
                        aggregator.addResult(optionLine, WTF::move(optionParts), { });
                    }
                } else {
                    const auto displays = selectedOptionDisplayValues(selectData);
                    if (!displays.isEmpty())
                        appendClientOnly(makeString("selected="_s, quoteValue(redactedAndEscaped(aggregator, makeStringByJoining(displays, ","_s)), streamlined)));
                }

                if (selectData.isMultiple)
                    appendBoth("multiple"_s);

                aggregator.addResult(line, WTF::move(parts), WTF::move(cachedParts));
            }
        },
        [&](const TextExtraction::ImageItemData& imageData) {
            if (aggregator.useHTMLOutput()) {
                auto attributes = partsForItem(item, aggregator, includeRectForParentItem).textForClient;

                if (!imageData.completedSource.isEmpty() && aggregator.includeURLs())
                    attributes.append(makeString("src='"_s, aggregator.stringForURL(imageData), '\''));

                if (!imageData.altText.isEmpty())
                    attributes.append(makeString("alt='"_s, redactedAndEscaped(aggregator, imageData.altText), '\''));

                if (attributes.isEmpty())
                    parts.append(makeString('<', item.nodeName.convertToASCIILowercase(), '>'));
                else
                    parts.append(makeString('<', item.nodeName.convertToASCIILowercase(), ' ', makeStringByJoining(borrow(attributes)->span(), " "_s), '>'));
            } else if (aggregator.useMarkdownOutput()) {
                String imageSource;
                if (auto attributeFromClient = item.clientAttributes.get("src"_s); !attributeFromClient.isEmpty())
                    imageSource = WTF::move(attributeFromClient);
                else if (aggregator.includeURLs())
                    imageSource = aggregator.stringForURL(imageData);
                auto imageMarkdown = makeString("!["_s, redactedAndEscapedForMarkdown(aggregator, imageData.altText), "]("_s, WTF::move(imageSource), ')');
                if (auto urlString = aggregator.currentURLString(); urlString && !urlString->isEmpty())
                    parts.append(makeString(WTF::move(imageMarkdown), " []("_s, WTF::move(*urlString), ')'));
                else
                    parts.append(WTF::move(imageMarkdown));
            } else {
                appendBoth("image"_s);
                appendItemParts();

                if (!imageData.completedSource.isEmpty() && aggregator.includeURLs())
                    appendBoth(makeString("src="_s, quoteValue(aggregator.stringForURL(imageData), streamlined)));

                auto& altText = imageData.altText;
                bool altTextIsRedundant = streamlined && (equalIgnoringASCIICase(altText, item.ariaAttributes.get("aria-label"_s)) || equalIgnoringASCIICase(altText, item.title));
                if (!altText.isEmpty() && !altTextIsRedundant)
                    appendBoth(makeString("alt="_s, quoteValue(redactedAndEscaped(aggregator, altText), streamlined)));

                if (shouldEmitClickableToken(item))
                    appendBoth("clickable"_s);
            }

            aggregator.addResult(line, WTF::move(parts), WTF::move(cachedParts));
        }
    );
}

static bool childTextNodeIsRedundant(const TextExtractionAggregator& aggregator, const TextExtraction::Item& parent, const String& childText)
{
    if (parent.hasData<TextExtraction::LinkItemData>()) {
        if (valueOrDefault(aggregator.currentURLString()).containsIgnoringASCIICase(childText))
            return true;
    }

    if (auto formControl = parent.dataAs<TextExtraction::TextFormControlData>()) {
        auto& editable = formControl->editable;
        if (editable.placeholder.containsIgnoringASCIICase(childText))
            return true;

        if (editable.label.containsIgnoringASCIICase(childText))
            return true;

        return std::ranges::any_of(parent.ariaAttributes, [&](auto& entry) {
            return entry.value.containsIgnoringASCIICase(childText);
        });
    }

    return false;
}

static bool isTransparentLabelContainer(const TextExtraction::Item& item)
{
    if (item.dataAs<TextExtraction::ContainerType>() != TextExtraction::ContainerType::Generic)
        return false;

    if (!item.accessibilityRole.isEmpty() || !item.title.isEmpty())
        return false;

    bool hasEmittedAriaAttribute = std::ranges::any_of(item.ariaAttributes, [](auto& entry) {
        return entry.value != "false"_s;
    });
    if (hasEmittedAriaAttribute || !item.clientAttributes.isEmpty())
        return false;

    auto [classes, idValue] = recognizedClassesAndIdForItem(item);
    return classes.isEmpty() && idValue.isEmpty();
}

static bool isUninformativeImage(const TextExtraction::Item& item, const TextExtraction::Item& parent, const TextExtraction::Item* previousSibling, const TextExtractionAggregator& aggregator)
{
    if (!aggregator.useTextTreeOutput())
        return false;

    auto* imageData = std::get_if<TextExtraction::ImageItemData>(&item.data);
    if (!imageData)
        return false;

    if (!imageData->altText.isEmpty())
        return false;

    if (!imageData->completedSource.isEmpty() && aggregator.includeURLs())
        return false;

    if (!item.children.isEmpty() || !item.accessibilityRole.isEmpty() || !item.title.isEmpty())
        return false;

    bool hasEmittedAriaAttribute = std::ranges::any_of(item.ariaAttributes, [](auto& entry) {
        return entry.value != "false"_s;
    });
    if (hasEmittedAriaAttribute || !item.clientAttributes.isEmpty())
        return false;

    auto [classes, idValue] = recognizedClassesAndIdForItem(item);
    if (!classes.isEmpty() || !idValue.isEmpty())
        return false;

    if (shouldEmitClickableToken(item))
        return false;

    static constexpr auto actionableRoles = WTF::toArray({
        "button"_s,
        "link"_s,
        "checkbox"_s,
        "radio"_s,
        "switch"_s,
        "menuitemcheckbox"_s,
        "menuitemradio"_s,
        "option"_s,
    });

    bool parentHasActionableRole = std::ranges::any_of(actionableRoles, [&](const auto& role) {
        return equalLettersIgnoringASCIICase(parent.accessibilityRole, role);
    });

    bool parentIsActionable = parent.hasData<TextExtraction::LinkItemData>()
        || parent.dataAs<TextExtraction::ContainerType>() == TextExtraction::ContainerType::Button
        || parent.isVisuallyClickable
        || parent.eventListeners.contains(TextExtraction::EventListenerCategory::Click)
        || parentHasActionableRole;

    return parentIsActionable || !previousSibling || !previousSibling->hasData<TextExtraction::TextItemData>();
}

static bool imageRepeatsParentLabel(const TextExtraction::Item& item, const TextExtraction::Item& parent, const TextExtractionAggregator& aggregator)
{
    if (!aggregator.useTextTreeOutput())
        return false;

    auto* imageData = std::get_if<TextExtraction::ImageItemData>(&item.data);
    if (!imageData || !item.children.isEmpty())
        return false;

    if (!imageData->completedSource.isEmpty() && aggregator.includeURLs())
        return false;

    if (!item.clientAttributes.isEmpty() || shouldEmitClickableToken(item))
        return false;

    if (!item.accessibilityRole.isEmpty() && !roleIsImpliedByItemType(item))
        return false;

    auto parentLabel = parent.ariaAttributes.get("aria-label"_s);
    if (parentLabel.isEmpty())
        parentLabel = parent.title;

    if (parentLabel.isEmpty())
        return false;

    bool hasName = false;
    auto isEmptyOrMatchesParentLabel = [&](const String& name) {
        if (name.isEmpty())
            return true;

        hasName = true;
        return equalIgnoringASCIICase(name, parentLabel);
    };

    if (!isEmptyOrMatchesParentLabel(imageData->altText) || !isEmptyOrMatchesParentLabel(item.title))
        return false;

    for (auto& [key, value] : item.ariaAttributes) {
        if (value == "false"_s)
            continue;

        if (key != "aria-label"_s || !isEmptyOrMatchesParentLabel(value))
            return false;
    }

    return hasName;
}

static bool shouldOmitChild(const TextExtraction::Item& child, const TextExtraction::Item& parent, const TextExtraction::Item* previousSibling, const TextExtractionAggregator& aggregator)
{
    return isUninformativeImage(child, parent, previousSibling, aggregator) || imageRepeatsParentLabel(child, parent, aggregator);
}

static Vector<size_t> indicesOfChildrenToEmit(const TextExtraction::Item& item, const TextExtractionAggregator& aggregator)
{
    Borrow borrowedChildren = item.children;
    Vector<size_t> indices;
    for (size_t i = 0; i < item.children.size(); ++i) {
        if (!shouldOmitChild(borrowedChildren[i], item, i ? &borrowedChildren[i - 1] : nullptr, aggregator))
            indices.append(i);
    }
    return indices;
}

static const TextExtraction::Item* firstChildToEmit(const TextExtraction::Item& item, const TextExtractionAggregator& aggregator)
{
    Borrow borrowedChildren = item.children;
    for (size_t i = 0; i < item.children.size(); ++i) {
        if (!shouldOmitChild(borrowedChildren[i], item, i ? &borrowedChildren[i - 1] : nullptr, aggregator))
            return &item.children[i];
    }
    return nullptr;
}

static TextExtraction::Item mergeTextItems(std::span<const TextExtraction::Item> textItems)
{
    auto mergedItem = textItems.front();
    if (textItems.size() == 1)
        return mergedItem;

    TextExtraction::TextItemData mergedData;
    StringBuilder mergedContent;
    for (auto& textItem : textItems) {
        auto& textData = std::get<TextExtraction::TextItemData>(textItem.data);
        auto leadingWhitespaceLength = textData.content.find([](auto character) {
            return !isASCIIWhitespace(character);
        });
        if (leadingWhitespaceLength == notFound)
            continue;

        if (!mergedContent.isEmpty())
            mergedContent.append(' ');

        auto shiftedRange = [&](CharacterRange range) {
            auto location = std::max<uint64_t>(range.location, leadingWhitespaceLength) - leadingWhitespaceLength;
            return CharacterRange { location + mergedContent.length(), range.length };
        };

        for (auto& [url, range] : borrow(textData.links))
            mergedData.links.append({ url, shiftedRange(range) });

        if (!mergedData.selectedRange && textData.selectedRange)
            mergedData.selectedRange = shiftedRange(*textData.selectedRange);

        mergedContent.append(textData.content.trim(isASCIIWhitespace));
        mergedItem.rectInRootView.unite(textItem.rectInRootView);
    }

    mergedData.content = mergedContent.toString();
    mergedItem.data = WTF::move(mergedData);
    return mergedItem;
}

static bool emitsNoAttributesBesidesRole(const TextExtraction::Item& item)
{
    if (!item.title.isEmpty())
        return false;

    bool hasEmittedAriaAttribute = std::ranges::any_of(item.ariaAttributes, [](auto& entry) {
        return entry.key != "aria-disabled"_s && entry.value != "false"_s;
    });
    if (hasEmittedAriaAttribute || !item.clientAttributes.isEmpty())
        return false;

    auto [classes, idValue] = recognizedClassesAndIdForItem(item);
    if (!classes.isEmpty() || !idValue.isEmpty())
        return false;

    return !shouldEmitClickableToken(item);
}

static bool emitsNoAttributes(const TextExtraction::Item& item)
{
    if (!item.accessibilityRole.isEmpty() && !roleIsImpliedByItemType(item))
        return false;

    return emitsNoAttributesBesidesRole(item);
}

static bool isIdentityFreeContainer(const TextExtraction::Item& item, const std::optional<TextExtraction::ContainerType>& containerType, const TextExtractionAggregator& aggregator)
{
    if (!aggregator.useTextTreeOutput() || !containerType || aggregator.includeTagName())
        return false;

    switch (*containerType) {
    case TextExtraction::ContainerType::List:
    case TextExtraction::ContainerType::ListItem:
    case TextExtraction::ContainerType::Section:
    case TextExtraction::ContainerType::Generic:
        break;
    case TextExtraction::ContainerType::ViewportConstrained:
    case TextExtraction::ContainerType::BlockQuote:
    case TextExtraction::ContainerType::Article:
    case TextExtraction::ContainerType::Nav:
    case TextExtraction::ContainerType::Button:
    case TextExtraction::ContainerType::Canvas:
    case TextExtraction::ContainerType::Subscript:
    case TextExtraction::ContainerType::Superscript:
    case TextExtraction::ContainerType::Strikethrough:
    case TextExtraction::ContainerType::Table:
    case TextExtraction::ContainerType::TableCaption:
    case TextExtraction::ContainerType::TableRow:
        return false;
    }

    if (item.nodeIdentifier)
        return false;

    return emitsNoAttributes(item);
}

static bool onlyChildToEmitIsEmittedWithNodeIdentifier(const TextExtraction::Item&, const TextExtractionAggregator&);

static bool isEmittedWithNodeIdentifier(const TextExtraction::Item& item, const TextExtractionAggregator& aggregator)
{
    if (item.nodeIdentifier)
        return true;

    return isIdentityFreeContainer(item, item.dataAs<TextExtraction::ContainerType>(), aggregator) && onlyChildToEmitIsEmittedWithNodeIdentifier(item, aggregator);
}

static bool onlyChildToEmitIsEmittedWithNodeIdentifier(const TextExtraction::Item& item, const TextExtractionAggregator& aggregator)
{
    auto childIndices = indicesOfChildrenToEmit(item, aggregator);
    return childIndices.size() == 1 && isEmittedWithNodeIdentifier(borrow(item.children)[childIndices.first()], aggregator);
}

static bool isRedundantWrapperAroundIdentifiedItem(const TextExtraction::Item& item, const TextExtraction::Item& onlyChildToEmit, const TextExtractionAggregator& aggregator)
{
    if (!aggregator.canOmitContainerIdentifiers())
        return false;

    if (item.dataAs<TextExtraction::ContainerType>() != TextExtraction::ContainerType::Generic)
        return false;

    if (!isEmittedWithNodeIdentifier(onlyChildToEmit, aggregator))
        return false;

    return emitsNoAttributes(item);
}

static const TextExtraction::Item* bareIdentifiedContainerEndingWrapperChain(const TextExtraction::Item& item, const TextExtractionAggregator& aggregator)
{
    if (item.dataAs<TextExtraction::ContainerType>() != TextExtraction::ContainerType::Generic || !emitsNoAttributes(item))
        return nullptr;

    auto childIndices = indicesOfChildrenToEmit(item, aggregator);
    if (childIndices.size() == 1) {
        Borrow borrowedChildren = item.children;
        auto& onlyChild = borrowedChildren[childIndices.first()];
        if (isEmittedWithNodeIdentifier(onlyChild, aggregator))
            return bareIdentifiedContainerEndingWrapperChain(onlyChild, aggregator);
    }

    return item.nodeIdentifier ? &item : nullptr;
}

static const TextExtraction::Item* containerToAdoptNodeIdentifierFrom(const TextExtraction::Item& item, const TextExtraction::Item& onlyChildToEmit, const TextExtractionAggregator& aggregator)
{
    if (!aggregator.canOmitContainerIdentifiers() || item.nodeIdentifier)
        return nullptr;

    auto containerType = item.dataAs<TextExtraction::ContainerType>();
    if (!containerType)
        return nullptr;

    switch (*containerType) {
    case TextExtraction::ContainerType::Generic:
    case TextExtraction::ContainerType::ViewportConstrained:
    case TextExtraction::ContainerType::List:
    case TextExtraction::ContainerType::ListItem:
    case TextExtraction::ContainerType::BlockQuote:
    case TextExtraction::ContainerType::Article:
    case TextExtraction::ContainerType::Section:
    case TextExtraction::ContainerType::Nav:
        break;
    case TextExtraction::ContainerType::Button:
    case TextExtraction::ContainerType::Canvas:
    case TextExtraction::ContainerType::Subscript:
    case TextExtraction::ContainerType::Superscript:
    case TextExtraction::ContainerType::Strikethrough:
    case TextExtraction::ContainerType::Table:
    case TextExtraction::ContainerType::TableCaption:
    case TextExtraction::ContainerType::TableRow:
        return nullptr;
    }

    return bareIdentifiedContainerEndingWrapperChain(onlyChildToEmit, aggregator);
}

static bool isListItemWithoutOtherRole(const TextExtraction::Item& item)
{
    auto containerType = item.dataAs<TextExtraction::ContainerType>();
    if (containerType == TextExtraction::ContainerType::ListItem)
        return item.accessibilityRole.isEmpty() || roleIsImpliedByItemType(item);

    return containerType == TextExtraction::ContainerType::Generic && equalLettersIgnoringASCIICase(item.accessibilityRole, "listitem"_s);
}

static bool isListWithoutOtherRole(const TextExtraction::Item& item)
{
    auto containerType = item.dataAs<TextExtraction::ContainerType>();
    if (containerType == TextExtraction::ContainerType::List)
        return item.accessibilityRole.isEmpty() || roleIsImpliedByItemType(item);

    return containerType == TextExtraction::ContainerType::Generic && equalLettersIgnoringASCIICase(item.accessibilityRole, "list"_s);
}

static bool isListContainingOnlyListItems(const TextExtraction::Item& item, const TextExtractionAggregator& aggregator)
{
    if (!aggregator.useTextTreeOutput() || aggregator.includeTagName() || !isListWithoutOtherRole(item))
        return false;

    auto childIndices = indicesOfChildrenToEmit(item, aggregator);
    Borrow borrowedChildren = item.children;
    return !childIndices.isEmpty() && std::ranges::all_of(childIndices, [&](auto index) {
        return isListItemWithoutOtherRole(borrowedChildren[index]);
    });
}

static bool isElidableListItem(const TextExtraction::Item& item, const TextExtractionAggregator& aggregator)
{
    if (!isListItemWithoutOtherRole(item) || !emitsNoAttributesBesidesRole(item))
        return false;

    if (!item.nodeIdentifier)
        return true;

    return aggregator.canOmitContainerIdentifiers() && onlyChildToEmitIsEmittedWithNodeIdentifier(item, aggregator);
}

static void addTableRepresentation(const TextExtraction::Item& table, std::optional<NodeIdentifier>&& enclosingNode, unsigned depth, TextExtractionAggregator&);
static void addChildrenOfElidedItem(const TextExtraction::Item&, std::optional<NodeIdentifier>&& enclosingNode, unsigned depth, TextExtractionAggregator&, HasAdjacentLinkAfter);
static void addChildRepresentation(const TextExtraction::Item& child, bool parentIsListContainingOnlyListItems, std::optional<NodeIdentifier>&& enclosingNode, unsigned depth, TextExtractionAggregator&, HasAdjacentLinkAfter);

static void addTextRepresentationRecursive(const TextExtraction::Item& item, std::optional<NodeIdentifier>&& enclosingNode, unsigned depth, TextExtractionAggregator& aggregator, HasAdjacentLinkAfter hasAdjacentLinkAfter = HasAdjacentLinkAfter::No)
{
    auto identifier = item.nodeIdentifier;
    if (!identifier)
        identifier = enclosingNode;

    if (std::holds_alternative<TextExtraction::TextItemData>(item.data))
        aggregator.collectTextMapping(std::get<TextExtraction::TextItemData>(item.data).content, item.frameIdentifier, identifier, item.nodeIdentifier ? ExtractedNodeInfo::IsInteractive::Yes : ExtractedNodeInfo::IsInteractive::No);

    if (item.dataAs<TextExtraction::ContainerType>() == TextExtraction::ContainerType::Table && (aggregator.useMarkdownOutput() || aggregator.usePlainTextOutput()) && !aggregator.isInsideTable()) {
        addTableRepresentation(item, WTF::move(identifier), depth, aggregator);
        return;
    }

    Borrow borrowedChildren = item.children;
    if (aggregator.usePlainTextOutput()) {
        if (std::holds_alternative<TextExtraction::TextItemData>(item.data))
            addPartsForText(std::get<TextExtraction::TextItemData>(item.data), { }, item.frameIdentifier, identifier, { aggregator.advanceToNextLine(), depth }, aggregator, HasLineThroughStyle::No, { }, hasAdjacentLinkAfter);
        for (size_t i = 0; i < item.children.size(); ++i) {
            auto& child = borrowedChildren[i];
            bool childHasLinkAfter = i + 1 < item.children.size() && item.children[i + 1].hasData<TextExtraction::LinkItemData>();
            addTextRepresentationRecursive(child, std::optional { identifier }, depth + 1, aggregator, childHasLinkAfter ? HasAdjacentLinkAfter::Yes : HasAdjacentLinkAfter::No);
        }
        return;
    }

    bool isLink = false;
    if (auto link = item.dataAs<TextExtraction::LinkItemData>()) {
        String linkURLString;
        if (auto attributeFromClient = item.clientAttributes.get("href"_s); !attributeFromClient.isEmpty())
            linkURLString = WTF::move(attributeFromClient);
        else if (aggregator.includeURLs())
            linkURLString = aggregator.shortenedURLStringForLink(*link);
        aggregator.pushURLString(WTF::move(linkURLString));
        isLink = true;
    }

    auto containerType = item.dataAs<TextExtraction::ContainerType>();
    bool isSuperscript = containerType == TextExtraction::ContainerType::Superscript;
    if (isSuperscript)
        aggregator.pushSuperscript();

    bool isStrikethrough = containerType == TextExtraction::ContainerType::Strikethrough;
    if (isStrikethrough)
        aggregator.pushStrikethrough();

    auto popStateScope = makeScopeExit([isLink, isSuperscript, isStrikethrough, &aggregator] {
        if (isLink)
            aggregator.popURLString();

        if (isSuperscript)
            aggregator.popSuperscript();

        if (isStrikethrough)
            aggregator.popStrikethrough();
    });

    if (aggregator.useTextTreeOutput() && containerType == TextExtraction::ContainerType::ListItem && item.children.size() == 1 && !item.nodeIdentifier) {
        addTextRepresentationRecursive(borrowedChildren[0], std::optional { identifier }, depth, aggregator, hasAdjacentLinkAfter);
        return;
    }

    if (isIdentityFreeContainer(item, containerType, aggregator)) {
        addChildrenOfElidedItem(item, std::optional { identifier }, depth, aggregator, hasAdjacentLinkAfter);
        return;
    }

    auto childIndicesToEmit = indicesOfChildrenToEmit(item, aggregator);
    auto onlyChildIndexToEmit = childIndicesToEmit.size() == 1 ? std::optional { childIndicesToEmit.first() } : std::nullopt;

    if (onlyChildIndexToEmit && isRedundantWrapperAroundIdentifiedItem(item, borrowedChildren[*onlyChildIndexToEmit], aggregator)) {
        addTextRepresentationRecursive(borrowedChildren[*onlyChildIndexToEmit], std::optional { identifier }, depth, aggregator, hasAdjacentLinkAfter);
        return;
    }

    const TextExtraction::Item* containerWithAdoptedNodeIdentifier = onlyChildIndexToEmit ? containerToAdoptNodeIdentifierFrom(item, borrowedChildren[*onlyChildIndexToEmit], aggregator) : nullptr;
    std::optional<NodeIdentifier> nodeIdentifierAdoptedFromOnlyChild;
    if (containerWithAdoptedNodeIdentifier) {
        nodeIdentifierAdoptedFromOnlyChild = containerWithAdoptedNodeIdentifier->nodeIdentifier;
        identifier = nodeIdentifierAdoptedFromOnlyChild;
    }

    auto singleChildText = [&]() -> std::optional<String> {
        if (!onlyChildIndexToEmit)
            return std::nullopt;

        auto text = borrowedChildren[*onlyChildIndexToEmit].dataAs<TextExtraction::TextItemData>();
        if (!text)
            return std::nullopt;

        return text->content.trim(isASCIIWhitespace);
    }();

    bool omitChildTextNode = !aggregator.useMarkdownOutput() && singleChildText && childTextNodeIsRedundant(aggregator, item, *singleChildText);

    auto includeRectForParentItem = omitChildTextNode ? IncludeRectForParentItem::Yes : IncludeRectForParentItem::No;

    TextExtractionLine line { aggregator.advanceToNextLine(), depth, item.enclosingBlockNumber, aggregator.superscriptLevel(), item.visualBlockContainerNumber };

    // Unlike `omitChildTextNode` above, this uses the canonical (non-self-link-redacted) URL, so self- and
    // non-self-referencing instances of the same link agree on whether the text is redundant.
    if (aggregator.useTextTreeOutput() && singleChildText && !singleChildText->isEmpty()) {
        if (auto link = item.dataAs<TextExtraction::LinkItemData>()) {
            if (aggregator.stringForURL(*link).containsIgnoringASCIICase(*singleChildText))
                line.cachedChildTextIsRedundant = true;
        }
    }

    addPartsForItem(item, std::optional { identifier }, line, aggregator, includeRectForParentItem, hasAdjacentLinkAfter, nodeIdentifierAdoptedFromOnlyChild);

    if (containerWithAdoptedNodeIdentifier) {
        addChildrenOfElidedItem(*containerWithAdoptedNodeIdentifier, std::optional { identifier }, depth + 1, aggregator, HasAdjacentLinkAfter::No);
        return;
    }

    auto closingTagName = [&] -> String {
        if (!aggregator.useHTMLOutput())
            return { };

        if (auto scrollableData = item.dataAs<TextExtraction::ScrollableItemData>(); scrollableData && scrollableData->isRoot)
            return "body"_s;

        return item.nodeName.convertToASCIILowercase();
    }();

    if (onlyChildIndexToEmit) {
        auto& onlyChild = borrowedChildren[*onlyChildIndexToEmit];
        if (auto text = onlyChild.dataAs<TextExtraction::TextItemData>()) {
            aggregator.collectTextMapping(text->content.trim(isASCIIWhitespace), item.frameIdentifier, identifier, item.nodeIdentifier ? ExtractedNodeInfo::IsInteractive::Yes : ExtractedNodeInfo::IsInteractive::No);

            if (omitChildTextNode)
                return;

            if (aggregator.useHTMLOutput()) {
                auto hasLineThrough = onlyChild.hasLineThrough ? HasLineThroughStyle::Yes : HasLineThroughStyle::No;
                addPartsForText(*text, partsForItem(onlyChild, aggregator, includeRectForParentItem), item.frameIdentifier, identifier, line, aggregator, hasLineThrough, makeString("</"_s, closingTagName, '>'));
                return;
            }

            // In the case of a single text child, we append that text to the same line.
            addPartsForItem(onlyChild, WTF::move(identifier), line, aggregator, includeRectForParentItem);
            return;
        }

        if (aggregator.useTextTreeOutput() && shouldInlineSingleTextLabel(item)) {
            // FIXME: This is not lifetime safe. Nothing prevents our tree of vectors from mutating while `descendant` is in use.
            SUPPRESS_UNBORROWED_LOCAL const TextExtraction::Item* descendant = &onlyChild;
            while (!descendant->hasData<TextExtraction::TextItemData>()) {
                if (descendant->children.size() != 1 || !isTransparentLabelContainer(*descendant))
                    break;
                descendant = &descendant->children[0];
            }

            if (auto text = descendant->dataAs<TextExtraction::TextItemData>(); text && !StringView { text->content }.trim(isASCIIWhitespace).isEmpty()) {
                aggregator.collectTextMapping(text->content.trim(isASCIIWhitespace), item.frameIdentifier, identifier, item.nodeIdentifier ? ExtractedNodeInfo::IsInteractive::Yes : ExtractedNodeInfo::IsInteractive::No);
                addPartsForItem(*descendant, WTF::move(identifier), line, aggregator, includeRectForParentItem);
                return;
            }
        }
    }

    std::optional<std::pair<size_t, size_t>> skippedTextChildRange;
    if (aggregator.useTextTreeOutput() && item.children.size() > 1 && shouldInlineSingleTextLabel(item)) {
        size_t textChildCount = 0;
        size_t firstTextChildIndex = 0;
        for (size_t i = 0; i < item.children.size(); ++i) {
            if (item.children[i].hasData<TextExtraction::TextItemData>()) {
                if (!textChildCount)
                    firstTextChildIndex = i;
                ++textChildCount;
            }
        }

        size_t trailingTextChildCount = 0;
        for (size_t i = item.children.size(); i > 0 && item.children[i - 1].hasData<TextExtraction::TextItemData>(); --i)
            ++trailingTextChildCount;

        std::optional<std::pair<size_t, size_t>> candidateRange;
        if (trailingTextChildCount > 1 && trailingTextChildCount == textChildCount)
            candidateRange = { item.children.size() - trailingTextChildCount, item.children.size() };
        else if (item.children[0].hasData<TextExtraction::TextItemData>())
            candidateRange = { 0, 1 };
        else if (textChildCount == 1)
            candidateRange = { firstTextChildIndex, firstTextChildIndex + 1 };

        if (candidateRange) {
            auto [start, end] = *candidateRange;
            auto textChildren = borrowedChildren->span().subspan(start, end - start);
            auto textChild = mergeTextItems(textChildren);
            auto trimmed = std::get<TextExtraction::TextItemData>(textChild.data).content.trim(isASCIIWhitespace);
            if (!trimmed.isEmpty()) {
                auto interactivity = item.nodeIdentifier ? ExtractedNodeInfo::IsInteractive::Yes : ExtractedNodeInfo::IsInteractive::No;
                for (auto& child : textChildren)
                    aggregator.collectTextMapping(std::get<TextExtraction::TextItemData>(child.data).content, item.frameIdentifier, identifier, interactivity);
                aggregator.collectTextMapping(trimmed, item.frameIdentifier, identifier, interactivity);
                skippedTextChildRange = candidateRange;
                if (!childTextNodeIsRedundant(aggregator, item, trimmed))
                    addPartsForItem(textChild, std::optional { identifier }, line, aggregator, includeRectForParentItem);
            }
        }
    }

    bool itemIsListContainingOnlyListItems = isListContainingOnlyListItems(item, aggregator);
    for (auto i : childIndicesToEmit) {
        if (skippedTextChildRange && i >= skippedTextChildRange->first && i < skippedTextChildRange->second)
            continue;

        auto& child = borrowedChildren[i];
        bool childHasLinkAfter = i + 1 < item.children.size() && item.children[i + 1].hasData<TextExtraction::LinkItemData>();
        addChildRepresentation(child, itemIsListContainingOnlyListItems, std::optional { identifier }, depth + 1, aggregator, childHasLinkAfter ? HasAdjacentLinkAfter::Yes : HasAdjacentLinkAfter::No);
    }

    if (aggregator.useHTMLOutput() && !item.children.isEmpty())
        aggregator.addResult({ aggregator.advanceToNextLine(), depth }, { makeString("</"_s, closingTagName, '>') });
}

static void addChildrenOfElidedItem(const TextExtraction::Item& item, std::optional<NodeIdentifier>&& enclosingNode, unsigned depth, TextExtractionAggregator& aggregator, HasAdjacentLinkAfter hasAdjacentLinkAfter)
{
    auto identifier = item.nodeIdentifier ?: enclosingNode;
    bool itemIsListContainingOnlyListItems = isListContainingOnlyListItems(item, aggregator);
    Borrow borrowedChildren = item.children;
    for (size_t i = 0; i < item.children.size(); ++i) {
        auto& child = borrowedChildren[i];
        if (shouldOmitChild(child, item, i ? &borrowedChildren[i - 1] : nullptr, aggregator))
            continue;

        auto childHasLinkAfter = i + 1 < item.children.size()
            ? (item.children[i + 1].hasData<TextExtraction::LinkItemData>() ? HasAdjacentLinkAfter::Yes : HasAdjacentLinkAfter::No)
            : hasAdjacentLinkAfter;

        addChildRepresentation(child, itemIsListContainingOnlyListItems, std::optional { identifier }, depth, aggregator, childHasLinkAfter);
    }
}

static void addChildRepresentation(const TextExtraction::Item& child, bool parentIsListContainingOnlyListItems, std::optional<NodeIdentifier>&& enclosingNode, unsigned depth, TextExtractionAggregator& aggregator, HasAdjacentLinkAfter hasAdjacentLinkAfter)
{
    if (parentIsListContainingOnlyListItems && isElidableListItem(child, aggregator)) {
        addChildrenOfElidedItem(child, WTF::move(enclosingNode), depth, aggregator, hasAdjacentLinkAfter);
        return;
    }

    addTextRepresentationRecursive(child, WTF::move(enclosingNode), depth, aggregator, hasAdjacentLinkAfter);
}

static void addTableRepresentation(const TextExtraction::Item& table, std::optional<NodeIdentifier>&& enclosingNode, unsigned depth, TextExtractionAggregator& aggregator)
{
    auto tableIndex = aggregator.beginTable();
    unsigned rowIndex = 0;
    for (auto& child : borrow(table.children)) {
        if (child.dataAs<TextExtraction::ContainerType>() != TextExtraction::ContainerType::TableRow) {
            aggregator.pushTableLinePosition({ .tableIndex = tableIndex, .rowIndex = std::nullopt });
            addTextRepresentationRecursive(child, std::optional { enclosingNode }, depth + 1, aggregator);
            aggregator.popTableLinePosition();
            continue;
        }

        unsigned columnIndex = 0;
        for (auto& cell : borrow(child.children)) {
            auto cellData = cell.dataAs<TextExtraction::TableCellData>();
            unsigned columnSpan = cellData ? std::max(cellData->columnSpan, 1u) : 1;
            aggregator.pushTableLinePosition({ .tableIndex = tableIndex, .rowIndex = rowIndex, .columnIndex = columnIndex, .columnSpan = columnSpan, .isHeader = cellData && cellData->isHeader });
            aggregator.advanceToNextLine();
            if (cellData) {
                for (auto& cellChild : borrow(cell.children))
                    addTextRepresentationRecursive(cellChild, std::optional { enclosingNode }, depth + 2, aggregator);
            } else
                addTextRepresentationRecursive(cell, std::optional { enclosingNode }, depth + 2, aggregator);
            aggregator.popTableLinePosition();
            columnIndex += columnSpan;
        }
        ++rowIndex;
    }
}

void convertToText(TextExtraction::Item&& item, TextExtractionOptions&& options, CompletionHandler<void(TextExtractionResult&&)>&& completion)
{
    Ref aggregator = TextExtractionAggregator::create(WTF::move(options), WTF::move(completion));

    if (aggregator->useJSONOutput()) {
        populateJSONForItem(protect(aggregator->rootJSONObject()), item, { }, aggregator);
        return;
    }

    addTextRepresentationRecursive(item, { }, 0, aggregator);
}

} // namespace WebKit
