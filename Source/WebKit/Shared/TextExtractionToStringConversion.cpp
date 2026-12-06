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

static RefPtr<StringImpl> removeZeroWidthCharacters(StringImpl* string)
{
    if (is8Bit(string))
        return string;

    return removeCharacters(string, [](char16_t character) {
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

static RefPtr<StringImpl> trimAndSimplifyWhitespace(StringImpl* string)
{
    return simplifyWhiteSpace(trim(string, isASCIIWhitespace), isASCIIWhitespace);
}

static constexpr uint64_t linkContextWords = 5;

static Vector<CharacterRange> characterRangesFromLinks(const Vector<std::pair<URL, CharacterRange>>& links)
{
    return links.map([](auto& pair) {
        return pair.second;
    });
}

static RefPtr<StringImpl> truncateByWordCount(StringView text, uint64_t wordLimit, const Vector<CharacterRange>& linkCharacterRanges = { })
{
    auto truncateComponent = [wordLimit](auto&& component, const Vector<CharacterRange>& localLinkRanges) -> RefPtr<StringImpl> {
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

    Vector<RefPtr<StringImpl>> result;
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

    return makeStringByJoining(borrow(result)->span(), "\n"_si);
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

static RefPtr<StringImpl> commaSeparatedString(const Vector<RefPtr<StringImpl>>& parts)
{
    return makeStringByJoining(borrow(parts)->span(), ","_si);
}

static RefPtr<StringImpl> escapeString(StringImpl* string)
{
    auto result = RefPtr { string };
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

static RefPtr<StringImpl> escapeStringForHTML(StringImpl* string)
{
    auto result = RefPtr { string };
    result = makeStringByReplacingAll(result, '&', "&amp;"_s);
    result = makeStringByReplacingAll(result, '\\', "\\\\"_s);
    result = makeStringByReplacingAll(result, '<', "&lt;"_s);
    result = makeStringByReplacingAll(result, '>', "&gt;"_s);
    // FIXME: Consider representing hard line breaks using <br>.
    result = makeStringByReplacingAll(result, '\n', " "_s);
    result = makeStringByReplacingAll(result, '\'', "&#39;"_s);
    result = makeStringByReplacingAll(result, '"', "&quot;"_s);
    result = makeStringByReplacingAll(result, '\0', "\\0"_s);
    result = makeStringByReplacingAll(result, '\b', "\\b"_s);
    result = makeStringByReplacingAll(result, '\f', "\\f"_s);
    result = makeStringByReplacingAll(result, '\v', "\\v"_s);
    return result;
}

static RefPtr<StringImpl> escapeStringForMarkdown(StringImpl* string)
{
    auto result = RefPtr { string };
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
    std::optional<RefPtr<StringImpl>> nodeIdentifier { };
    bool cachedChildTextIsRedundant { false };
};

struct TextExtractionAggregatedLine {
    RefPtr<StringImpl> textForClient;
    TextExtractionLine metadata;
    RefPtr<StringImpl> textForCache;
};

static bool shouldEmitFullStopBetweenLines(const TextExtractionLine& previous, StringImpl* previousText, const TextExtractionLine& line, StringImpl* text)
{
    if (previous.enclosingBlockNumber != line.enclosingBlockNumber)
        return false;

    if (previous.superscriptLevel + 1 != line.superscriptLevel)
        return false;

    return parseInteger<unsigned>(previousText) && parseInteger<unsigned>(text);
}

static bool shouldJoinWithPreviousLine(const TextExtractionLine& previous, StringImpl* previousText, const TextExtractionLine& line, StringImpl* text)
{
    if (previous.enclosingBlockNumber != line.enclosingBlockNumber)
        return false;

    ASSERT(!isEmpty(previousText));
    bool textIsNumericValue = false;
    toDouble(text, &textIsNumericValue);
    return isCurrencySymbol(codeUnitAt(previousText, length(previousText) - 1)) && textIsNumericValue;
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

static RefPtr<StringImpl> lineWithoutNodeIdentifier(StringImpl*, const std::optional<RefPtr<StringImpl>>&);

struct FoldedTextResult {
    RefPtr<StringImpl> text;
    Vector<unsigned> sourceOffsetByFoldedIndex;
};

static FoldedTextResult foldForReplacement(StringImpl* source)
{
    auto quoteFolded = foldQuoteMarks(source);

    UErrorCode status = U_ZERO_ERROR;
    auto* normalizer = unorm2_getNFDInstance(&status);
    ASSERT(U_SUCCESS(status));

    StringBuilder builder;
    builder.reserveCapacity(length(quoteFolded));
    Vector<unsigned> sourceOffsetByFoldedIndex;
    sourceOffsetByFoldedIndex.reserveCapacity(length(quoteFolded) + 1);

    auto appendCodePoint = [&](StringView chunk, unsigned originalStart) {
        auto folded = foldCase(chunk.toString());
        if (containsOnlyASCII(folded)) {
            for (unsigned i = 0; i < length(folded); ++i) {
                builder.append(codeUnitAt(folded, i));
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
    sourceOffsetByFoldedIndex.append(length(quoteFolded));
    ASSERT(sourceOffsetByFoldedIndex.size() == builder.length() + 1);

    return { builder.toString(), WTF::move(sourceOffsetByFoldedIndex) };
}

RefPtr<StringImpl> foldTextForReplacement(StringImpl* source)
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

RefPtr<StringImpl> applyReplacements(StringImpl* text, const Vector<std::pair<RefPtr<StringImpl>, RefPtr<StringImpl>>>& replacementStrings)
{
    if (replacementStrings.isEmpty())
        return text;

    auto folded = foldForReplacement(text);
    auto foldedView = StringView { folded.text };
    StringBuilder result;
    result.reserveCapacity(length(text));
    unsigned cursor = 0;
    while (cursor < foldedView.length()) {
        bool matched = false;
        for (auto& [foldedKey, replacement] : borrow(replacementStrings)) {
            if (isEmpty(foldedKey)) {
                ASSERT_NOT_REACHED();
                break;
            }

            if (length(foldedKey) > foldedView.length() - cursor)
                continue;

            if (foldedView.substring(cursor, length(foldedKey)) != foldedKey)
                continue;

            if (!matchIsWordBounded(foldedView, foldedKey, cursor))
                continue;

            result.append(replacement);
            cursor += length(foldedKey);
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

    RefPtr<StringImpl> takeResults()
    {
        if (useJSONOutput()) {
            auto rootObject = WTF::move(m_rootJSONObject);
            if (!rootObject) {
                ASSERT_NOT_REACHED();
                return "{}"_si;
            }

            return rootObject->toJSONString();
        }

        m_lines.removeAllMatching([](auto& line) {
            return isEmpty(line.textForClient);
        });

        if (useMarkdownOutput()) {
            m_lines.removeAllMatching([](auto& line) {
                return isEmptyMarkdownListItem(line.textForClient);
            });
        }

        if (m_lines.size() > 1) {
            Vector<TextExtractionAggregatedLine> unduplicatedLines(ReserveCapacityTag { }, m_lines.size());
            for (auto& line : borrow(m_lines)) {
                if (unduplicatedLines.isEmpty() || !equal(unduplicatedLines.last().textForClient, line.textForClient))
                    unduplicatedLines.append(WTF::move(line));
            }
            m_lines = WTF::move(unduplicatedLines);
        }

        if (useTextTreeOutput() || useHTMLOutput()) {
            if (useTextTreeOutput()) {
                m_lineContents = m_lines.map([](auto& line) {
                    return TextExtractionLineContent {
                        lineWithoutNodeIdentifier(line.textForClient, line.metadata.nodeIdentifier),
                        line.textForCache,
                        line.metadata.nodeIdentifier
                    };
                });
            }
            return makeStringByJoining(m_lines.map([](auto& line) {
                return line.textForClient;
            }), "\n"_si);
        }

        std::optional<TextExtractionLine> previousLine;
        RefPtr<StringImpl> previousText;
        StringBuilder buffer;
        for (auto&& [text, line, cachedText] : borrow(m_lines)) {
            auto separator = [&] -> std::optional<RefPtr<StringImpl>> {
                if (!previousLine)
                    return std::nullopt;

                if (useMarkdownOutput() && previousLine->visualBlockContainerNumber != line.visualBlockContainerNumber)
                    return "\n\n"_s;

                if (shouldJoinWithPreviousLine(*previousLine, previousText, line, text))
                    return std::nullopt;

                if (shouldEmitFullStopBetweenLines(*previousLine, previousText, line, text))
                    return "."_s;

                if (previousLine->enclosingBlockNumber == line.enclosingBlockNumber) {
                    if (shouldEmitExtraSpace(codeUnitAt(previousText, length(previousText) - 1), codeUnitAt(text, 0)))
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

    void addResult(const TextExtractionLine& line, Vector<RefPtr<StringImpl>>&& components, Vector<RefPtr<StringImpl>>&& cachedComponents = { })
    {
        if (components.isEmpty())
            return;

        auto [lineIndex, indentLevel, enclosingBlockNumber, superscriptLevel, visualBlockContainerNumber, nodeIdentifier, cachedChildTextIsRedundant] = line;
        if (lineIndex >= m_lines.size()) {
            ASSERT_NOT_REACHED();
            return;
        }

        static constexpr auto separator = " "_s;
        auto text = makeStringByJoining(borrow(components)->span(), StringImpl::create(separator).ptr());
        auto cachedText = makeStringByJoining(borrow(cachedComponents)->span(), StringImpl::create(separator).ptr());

        if (!isEmpty(m_lines[lineIndex].textForClient)) {
            m_lines[lineIndex].textForClient = makeString(m_lines[lineIndex].textForClient, separator, WTF::move(text));
            if (!isEmpty(cachedText)) {
                m_lines[lineIndex].textForCache = isEmpty(m_lines[lineIndex].textForCache)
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
        return index;
    }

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

    RefPtr<TextExtractionFilterPromise> filter(StringImpl* text, const std::optional<FrameIdentifier>& frameIdentifier, const std::optional<NodeIdentifier>& identifier, TextExtraction::TextVisibility visibility)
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

    RefPtr<StringImpl> redactedText(StringImpl* text) const
    {
        return WebKit::applyReplacements(text, m_options.replacementStrings);
    }

    void applyReplacements(RefPtr<StringImpl>& text) const
    {
        text = redactedText(text);
    }

    void truncateTextByWordLimitIfNeeded(RefPtr<StringImpl>& text, const Vector<CharacterRange>& linkCharacterRanges = { }, HasAdjacentLinkAfter hasAdjacentLinkAfter = HasAdjacentLinkAfter::No)
    {
        if (!m_options.maxWordsPerParagraph)
            return;

        Vector<CharacterRange> ranges = linkCharacterRanges;
        if (hasAdjacentLinkAfter == HasAdjacentLinkAfter::Yes)
            ranges.append({ length(text), 0 });

        auto truncated = truncateByWordCount(text, *m_options.maxWordsPerParagraph, ranges);
        if (!equal(truncated, text)) {
            m_filteredOutAnyText = true;
            text = WTF::move(truncated);
        }
    }

    void appendToLine(unsigned lineIndex, StringImpl* text)
    {
        if (lineIndex >= m_lines.size()) {
            ASSERT_NOT_REACHED();
            return;
        }
        m_lines[lineIndex].textForClient = makeString(m_lines[lineIndex].textForClient, text);
    }

    void pushURLString(RefPtr<StringImpl>&& urlString)
    {
        m_urlStringStack.append(WTF::move(urlString));
    }

    NODELETE std::optional<RefPtr<StringImpl>> currentURLString() const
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

    RefPtr<StringImpl> stringForURL(const TextExtraction::LinkItemData& data)
    {
        return stringForURL(data.shortenedURLString, data.completedURL, ExtractedURLType::Link);
    }

    RefPtr<StringImpl> stringForURL(const TextExtraction::ImageItemData& data)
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

    RefPtr<StringImpl> stringForIdentifiers(const std::optional<FrameIdentifier>& frameIdentifier, const NodeIdentifier& nodeIdentifier) const
    {
        if (!frameIdentifier || m_options.mainFrameIdentifier == frameIdentifier)
            return makeString(nodeIdentifier.toUInt64());

        auto frameIdentifierValue = frameIdentifier->toUInt64();
        return makeString(frameIdentifierValue >> 32, '_', (frameIdentifierValue & 0xFFFFFFFF), '_', nodeIdentifier.toUInt64());
    }

    void collectTextMapping(StringImpl* text, const std::optional<FrameIdentifier>& frameIdentifier, const std::optional<NodeIdentifier>& nodeIdentifier, ExtractedNodeInfo::IsInteractive interactivity = ExtractedNodeInfo::IsInteractive::No)
    {
        auto trimmedText = trim(text, isASCIIWhitespace);
        if (isEmpty(trimmedText) || !nodeIdentifier)
            return;

        auto& containers = m_textToContainerMap.ensure(trimmedText, [&] {
            return Vector<ExtractedNodeInfo> { };
        }).iterator->value;

        if (auto identifiers = ExtractedNodeInfo { frameIdentifier, *nodeIdentifier, interactivity }; containers.isEmpty() || containers.last() != identifiers)
            containers.append(WTF::move(identifiers));
    }

    RefPtr<StringImpl> shortenedURLStringForLink(const TextExtraction::LinkItemData& data)
    {
        if (shortenURLs() && data.linksToCurrentURL)
            return data.shortenedSelfLinkURLString;
        return stringForURL(data);
    }

private:
    void filterRecursive(StringImpl* originalText, const std::optional<FrameIdentifier>& frameIdentifier, const std::optional<NodeIdentifier>& identifier, TextExtraction::TextVisibility visibility, size_t index, CompletionHandler<void(RefPtr<StringImpl>&&)>&& completion)
    {
        if (index >= m_options.filterCallbacks.size())
            return completion(RefPtr<StringImpl> { originalText });

        Ref promise = borrow(m_options.filterCallbacks)[index](originalText, std::optional { frameIdentifier }, std::optional { identifier }, visibility);
        promise->whenSettled(RunLoop::mainSingleton(), [originalText = RefPtr { originalText }, completion = WTF::move(completion), protectedThis = Ref { *this }, frameIdentifier, identifier, visibility, index](auto&& result) mutable {
            if (!result || !equal(originalText, *result))
                protectedThis->m_filteredOutAnyText = true;

            if (!result)
                return completion({ });

            auto filteredText = WTF::move(*result);
            protectedThis->filterRecursive(filteredText, frameIdentifier, identifier, visibility, index + 1, WTF::move(completion));
        });
    }

    RefPtr<StringImpl> stringForURL(StringImpl* shortenedString, const URL& url, ExtractedURLType type)
    {
        auto string = [&] -> RefPtr<StringImpl> {
            if (!url.isValid())
                return { };

            if (!shortenURLs())
                return url.string();

            auto stringToShorten = RefPtr { shortenedString };
            if (!isEmpty(m_options.topHostName) && startsWithIgnoringASCIICase(stringToShorten, m_options.topHostName)) {
                auto rest = substring(stringToShorten, length(m_options.topHostName));
                stringToShorten = isEmpty(rest) ? "/"_si : rest;
            }

            RefPtr cache = m_options.urlCache;
            if (!cache)
                return stringToShorten;

            auto result = cache->add(stringToShorten, url, type);
            if (!isEmpty(result))
                m_shortenedURLStrings.append(result);

            return result;
        }();

        static constexpr auto maxURLStringLength = 150;
        static constexpr auto halfTruncatedLength = maxURLStringLength / 2 - 1;

        auto stringLength = length(string);
        if (stringLength < maxURLStringLength)
            return string;

        return makeString(left(string, halfTruncatedLength), u"…"_str, right(string, halfTruncatedLength));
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
                itemsArray->pushString(redactedText(itemTitle));

            Ref menuObject = JSON::Object::create();
            menuObject->setString("type"_si, "nativePopupMenu"_si);
            menuObject->setArray("items"_si, WTF::move(itemsArray));

            if (RefPtr children = protect(rootJSONObject())->getArray("children"_si))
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

        protect(rootJSONObject())->setInteger("version"_si, version());
    }

    NODELETE uint32_t version() const
    {
        return m_options.version.value_or(currentTextExtractionOutputVersion);
    }

    const TextExtractionOptions m_options;
    Vector<TextExtractionAggregatedLine> m_lines;
    Vector<TextExtractionLineContent> m_lineContents;
    Vector<RefPtr<StringImpl>, 1> m_urlStringStack;
    unsigned m_superscriptLevel { 0 };
    unsigned m_strikethroughLevel { 0 };
    unsigned m_nextLineIndex { 0 };
    CompletionHandler<void(TextExtractionResult&&)> m_completion;
    TextExtractionVersionBehaviors m_versionBehaviors;
    bool m_filteredOutAnyText { false };
    Vector<RefPtr<StringImpl>> m_shortenedURLStrings;
    HashMap<RefPtr<StringImpl>, Vector<ExtractedNodeInfo>> m_textToContainerMap;
    RefPtr<JSON::Object> m_rootJSONObject;
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(TextExtractionAggregator);

static RefPtr<StringImpl> redactedAndEscaped(const TextExtractionAggregator& aggregator, StringImpl* value)
{
    return escapeString(aggregator.redactedText(value));
}

static RefPtr<StringImpl> redactedAndEscapedForHTML(const TextExtractionAggregator& aggregator, StringImpl* value)
{
    return escapeStringForHTML(aggregator.redactedText(value));
}

static RefPtr<StringImpl> redactedAndEscapedForMarkdown(const TextExtractionAggregator& aggregator, StringImpl* value)
{
    return escapeStringForMarkdown(aggregator.redactedText(value));
}

static Vector<RefPtr<StringImpl>> eventListenerTypesToStringArray(OptionSet<TextExtraction::EventListenerCategory> eventListeners)
{
    Vector<RefPtr<StringImpl>> result;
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

static RefPtr<StringImpl> containerTypeString(TextExtraction::ContainerType containerType)
{
    switch (containerType) {
    case TextExtraction::ContainerType::ViewportConstrained:
        return "overlay"_si;
    case TextExtraction::ContainerType::List:
        return "list"_si;
    case TextExtraction::ContainerType::ListItem:
        return "list-item"_si;
    case TextExtraction::ContainerType::BlockQuote:
        return "block-quote"_si;
    case TextExtraction::ContainerType::Article:
        return "article"_si;
    case TextExtraction::ContainerType::Section:
        return "section"_si;
    case TextExtraction::ContainerType::Nav:
        return "navigation"_si;
    case TextExtraction::ContainerType::Button:
        return "button"_si;
    case TextExtraction::ContainerType::Canvas:
        return "canvas"_si;
    case TextExtraction::ContainerType::Subscript:
        return "subscript"_si;
    case TextExtraction::ContainerType::Superscript:
        return "superscript"_si;
    case TextExtraction::ContainerType::Strikethrough:
        return "strikethrough"_si;
    case TextExtraction::ContainerType::Generic:
        return { };
    }
    ASSERT_NOT_REACHED();
    return { };
}

static RefPtr<StringImpl> jsonTypeStringForItem(const TextExtraction::Item& item, const TextExtractionAggregator& aggregator)
{
    return WTF::switchOn(item.data,
        [](TextExtraction::ContainerType containerType) -> RefPtr<StringImpl> {
            auto result = containerTypeString(containerType);
            return isEmpty(result) ? "container"_str : result;
        },
        [](const TextExtraction::TextItemData&) -> RefPtr<StringImpl> { return "text"_si; },
        [](const TextExtraction::ScrollableItemData& scrollableData) -> RefPtr<StringImpl> { return scrollableData.isRoot ? "root"_s : "scrollable"_s; },
        [](const TextExtraction::ImageItemData&) -> RefPtr<StringImpl> { return "image"_si; },
        [](const TextExtraction::SelectData&) -> RefPtr<StringImpl> { return "select"_si; },
        [](const TextExtraction::ContentEditableData&) -> RefPtr<StringImpl> { return "contentEditable"_si; },
        [&](const TextExtraction::TextFormControlData&) -> RefPtr<StringImpl> {
            if (aggregator.useTagNameForTextFormControls())
                return convertToASCIILowercase(item.nodeName);

            return "textFormControl"_si;
        },
        [](const TextExtraction::FormData&) -> RefPtr<StringImpl> { return "form"_si; },
        [](const TextExtraction::LinkItemData&) -> RefPtr<StringImpl> { return "link"_si; },
        [](const TextExtraction::IFrameData&) -> RefPtr<StringImpl> { return "iframe"_si; },
        [](const TextExtraction::MediaItemData& mediaData) -> RefPtr<StringImpl> { return mediaData.type == TextExtraction::MediaType::Video ? "video"_s : "audio"_s; }
    );
}

static bool shouldIncludeFormControlValue(const TextExtraction::TextFormControlData& controlData, const TextExtraction::Item& item)
{
    if (isEmpty(controlData.value))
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
        return text && !containsOnly<isASCIIWhitespace>(text->content);
    });
}

template<typename T> static Vector<RefPtr<StringImpl>> sortedKeys(const HashMap<RefPtr<StringImpl>, T>& dictionary)
{
    auto keys = copyToVector(dictionary.keys());
    std::ranges::sort(keys, codePointCompareLessThan);
    return keys;
}

static Ref<JSON::Array> eventListenerTypesToJSONArray(OptionSet<TextExtraction::EventListenerCategory> eventListeners)
{
    Ref result = JSON::Array::create();
    if (eventListeners.contains(TextExtraction::EventListenerCategory::Click))
        result->pushString("click"_si);
    if (eventListeners.contains(TextExtraction::EventListenerCategory::Hover))
        result->pushString("hover"_si);
    if (eventListeners.contains(TextExtraction::EventListenerCategory::Touch))
        result->pushString("touch"_si);
    if (eventListeners.contains(TextExtraction::EventListenerCategory::Wheel))
        result->pushString("wheel"_si);
    if (eventListeners.contains(TextExtraction::EventListenerCategory::Keyboard))
        result->pushString("keyboard"_si);
    return result;
}

static bool itemLacksLabelingAttributes(const TextExtraction::Item& item)
{
    if (!isEmpty(item.title))
        return false;

    if (!item.ariaAttributes.isEmpty() || !item.clientAttributes.isEmpty())
        return false;

    bool hasLabelingData = WTF::switchOn(item.data,
        [](const TextExtraction::TextFormControlData& data) {
            return !isEmpty(data.editable.label)
                || !isEmpty(data.editable.placeholder)
                || !isEmpty(data.name)
                || !isEmpty(data.pattern);
        },
        [](const TextExtraction::ImageItemData& data) {
            return !isEmpty(data.altText);
        },
        [](const TextExtraction::FormData& data) {
            return !isEmpty(data.name)
                || !isEmpty(data.autocomplete);
        },
        [](const TextExtraction::TextItemData& data) {
            if (!data.editable)
                return false;
            return !isEmpty(data.editable->label)
                || !isEmpty(data.editable->placeholder);
        },
        [](const TextExtraction::LinkItemData& data) {
            return !data.completedURL.isEmpty();
        },
        [](const TextExtraction::IFrameData& data) {
            return !isEmpty(data.origin);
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
            if (length(trim(textData->content, isASCIIWhitespace)) > 2)
                return false;
        }
    }

    return true;
}

static std::pair<Vector<RefPtr<StringImpl>>, RefPtr<StringImpl>> recognizedClassesAndIdForItem(const TextExtraction::Item& item)
{
    if (item.classNames.isEmpty() && isEmpty(item.idAttribute))
        return { };

    if (!itemLacksLabelingAttributes(item))
        return { };

#if PLATFORM(COCOA)
    auto& tokenizer = TextExtractionTokenizer::singleton();

    RefPtr<StringImpl> idValue;
    if (!isEmpty(item.idAttribute) && tokenizer.isMostlyRecognized(item.idAttribute))
        idValue = item.idAttribute;

    Vector<RefPtr<StringImpl>> classes;
    if (isEmpty(idValue)) {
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

static std::optional<std::pair<RefPtr<StringImpl>, RefPtr<StringImpl>>> recognizedDataAttributeForItem(const TextExtraction::Item& item, const TextExtractionAggregator& aggregator)
{
    if (item.dataAttributeCandidates.isEmpty())
        return std::nullopt;

    if (item.dataAs<TextExtraction::ContainerType>() != TextExtraction::ContainerType::Button || !isEmpty(item.accessibilityRole))
        return std::nullopt;

    if (!itemLacksLabelingAttributes(item))
        return std::nullopt;

    if (item.children.size() != 1 || !isUninformativeImage(borrow(item.children)[0], item, nullptr, aggregator))
        return std::nullopt;

#if PLATFORM(COCOA)
    auto& tokenizer = TextExtractionTokenizer::singleton();

    std::optional<std::pair<RefPtr<StringImpl>, RefPtr<StringImpl>>> bestCandidate;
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
    if (!isEmpty(item.nodeName) && !item.hasData<TextExtraction::TextItemData>())
        jsonObject.setString("nodeName"_si, convertToASCIILowercase(item.nodeName));

    if (item.nodeIdentifier)
        jsonObject.setString("uid"_si, aggregator.stringForIdentifiers(item.frameIdentifier, *item.nodeIdentifier));

    if (aggregator.includeRects()) {
        Ref rect = JSON::Object::create();
        rect->setInteger("x"_si, static_cast<int>(item.rectInRootView.x()));
        rect->setInteger("y"_si, static_cast<int>(item.rectInRootView.y()));
        rect->setInteger("width"_si, static_cast<int>(item.rectInRootView.width()));
        rect->setInteger("height"_si, static_cast<int>(item.rectInRootView.height()));
        jsonObject.setObject("rect"_si, WTF::move(rect));
    }

    if (!isEmpty(item.accessibilityRole))
        jsonObject.setString("role"_si, item.accessibilityRole);

    if (!isEmpty(item.title))
        jsonObject.setString("title"_si, aggregator.redactedText(item.title));

    if (item.isDisabled)
        jsonObject.setBoolean("disabled"_si, true);

    if (!item.eventListeners.isEmpty())
        jsonObject.setArray("events"_si, eventListenerTypesToJSONArray(item.eventListeners));

    if (!item.ariaAttributes.isEmpty()) {
        for (auto& [key, value] : item.ariaAttributes)
            jsonObject.setString(key, aggregator.redactedText(value));
    }

    if (!item.clientAttributes.isEmpty()) {
        for (auto& [key, value] : item.clientAttributes)
            jsonObject.setString(key, value);
    }

    auto [classes, idValue] = recognizedClassesAndIdForItem(item);
    if (!classes.isEmpty())
        jsonObject.setString("class"_si, makeStringByJoining(borrow(classes)->span(), " "_si));
    if (!isEmpty(idValue))
        jsonObject.setString("id"_si, idValue);
}

static void addJSONTextContent(Ref<JSON::Object>&& jsonObject, const TextExtraction::TextItemData& textData, const std::optional<FrameIdentifier>& frameIdentifier, const std::optional<NodeIdentifier>& identifier, TextExtractionAggregator& aggregator)
{
    CompletionHandler<void(RefPtr<StringImpl>&&)> completion = [jsonObject = WTF::move(jsonObject), aggregator = Ref { aggregator }, selectedRange = textData.selectedRange, linkRanges = characterRangesFromLinks(textData.links)](RefPtr<StringImpl>&& filteredText) mutable {
        if (isEmpty(filteredText))
            return;

        auto content = removeZeroWidthCharacters(trimAndSimplifyWhitespace(filteredText));
        aggregator->applyReplacements(content);
        aggregator->truncateTextByWordLimitIfNeeded(content, linkRanges);

        if (isEmpty(content))
            return;

        jsonObject->setString("content"_si, content);

        if (selectedRange && selectedRange->length > 0) {
            Ref selected = JSON::Object::create();
            selected->setInteger("start"_si, selectedRange->location);
            selected->setInteger("end"_si, selectedRange->location + selectedRange->length);
            jsonObject->setObject("selected"_si, WTF::move(selected));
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

static Vector<RefPtr<StringImpl>> selectedOptionDisplayValues(const TextExtraction::SelectData& selectData)
{
    Vector<RefPtr<StringImpl>> displays;
    for (auto& option : borrow(selectData.options)) {
        if (!option.isSelected)
            continue;
        auto& display = !isEmpty(option.value) ? option.value : option.label;
        if (isEmpty(display))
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
    jsonObject.setString("type"_si, jsonTypeStringForItem(item, aggregator));

    setCommonJSONProperties(jsonObject, item, aggregator);

    auto identifier = item.nodeIdentifier ? item.nodeIdentifier : enclosingNode;

    WTF::switchOn(item.data,
        [&](const TextExtraction::TextItemData& textData) {
            aggregator.collectTextMapping(textData.content, item.frameIdentifier, identifier, item.nodeIdentifier ? ExtractedNodeInfo::IsInteractive::Yes : ExtractedNodeInfo::IsInteractive::No);
            addJSONTextContent(Ref { jsonObject }, textData, item.frameIdentifier, identifier, aggregator);
        },
        [&](const TextExtraction::ScrollableItemData& scrollableData) {
            Ref contentSize = JSON::Object::create();
            contentSize->setInteger("width"_si, static_cast<int>(scrollableData.contentSize.width()));
            contentSize->setInteger("height"_si, static_cast<int>(scrollableData.contentSize.height()));
            if (scrollableData.hasOverflowItems) {
                jsonObject.setObject("contentSize"_si, WTF::move(contentSize));
                Ref scrollPosition = JSON::Object::create();
                scrollPosition->setInteger("x"_si, scrollableData.scrollPosition.x());
                scrollPosition->setInteger("y"_si, scrollableData.scrollPosition.y());
                jsonObject.setObject("scrollPosition"_si, WTF::move(scrollPosition));
            }
        },
        [&](const TextExtraction::ImageItemData& imageData) {
            if (!imageData.completedSource.isEmpty() && aggregator.includeURLs())
                jsonObject.setString("src"_si, aggregator.stringForURL(imageData));
            if (!isEmpty(imageData.altText))
                jsonObject.setString("alt"_si, aggregator.redactedText(imageData.altText));
        },
        [&](const TextExtraction::SelectData& selectData) {
            Ref optionsArray = JSON::Array::create();
            if (aggregator.includeSelectOptions()) {
                for (auto& option : borrow(selectData.options)) {
                    Ref object = JSON::Object::create();
                    object->setString("value"_si, aggregator.redactedText(option.value));
                    object->setString("label"_si, aggregator.redactedText(option.label));
                    object->setBoolean("selected"_si, option.isSelected);
                    optionsArray->pushObject(WTF::move(object));
                }
            }
            if (optionsArray->length())
                jsonObject.setArray("options"_si, WTF::move(optionsArray));
            else {
                const auto displays = selectedOptionDisplayValues(selectData);
                if (!displays.isEmpty()) {
                    Ref selectedArray = JSON::Array::create();
                    for (auto& display : displays)
                        selectedArray->pushString(aggregator.redactedText(display));
                    jsonObject.setArray("selected"_si, WTF::move(selectedArray));
                }
            }
            if (selectData.isMultiple)
                jsonObject.setBoolean("multiple"_si, true);
        },
        [&](const TextExtraction::ContentEditableData& editableData) {
            if (editableData.isPlainTextOnly)
                jsonObject.setBoolean("plaintextOnly"_si, true);
            if (editableData.isFocused)
                jsonObject.setBoolean("focused"_si, true);
        },
        [&](const TextExtraction::TextFormControlData& controlData) {
            if (!isEmpty(controlData.controlType))
                jsonObject.setString("controlType"_si, controlData.controlType);
            if (!isEmpty(controlData.autocomplete))
                jsonObject.setString("autocomplete"_si, controlData.autocomplete);
            if (!isEmpty(controlData.editable.label))
                jsonObject.setString("label"_si, aggregator.redactedText(controlData.editable.label));
            if (!isEmpty(controlData.editable.placeholder))
                jsonObject.setString("placeholder"_si, aggregator.redactedText(controlData.editable.placeholder));
            if (!isEmpty(controlData.pattern))
                jsonObject.setString("pattern"_si, controlData.pattern);
            if (!isEmpty(controlData.name))
                jsonObject.setString("name"_si, controlData.name);
            if (shouldIncludeFormControlValue(controlData, item))
                jsonObject.setString("value"_si, aggregator.redactedText(controlData.value));
            if (controlData.minLength)
                jsonObject.setInteger("minLength"_si, *controlData.minLength);
            if (controlData.maxLength)
                jsonObject.setInteger("maxLength"_si, *controlData.maxLength);
            if (controlData.isRequired)
                jsonObject.setBoolean("required"_si, true);
            if (controlData.isReadonly)
                jsonObject.setBoolean("readonly"_si, true);
            if (controlData.isChecked)
                jsonObject.setBoolean("checked"_si, true);
            if (controlData.editable.isSecure)
                jsonObject.setBoolean("secure"_si, true);
            if (controlData.editable.isFocused)
                jsonObject.setBoolean("focused"_si, true);
            if (controlData.isAutofilled)
                jsonObject.setBoolean("autofilled"_si, true);
        },
        [&](const TextExtraction::FormData& formData) {
            if (!isEmpty(formData.autocomplete))
                jsonObject.setString("autocomplete"_si, formData.autocomplete);
            if (!isEmpty(formData.name))
                jsonObject.setString("name"_si, formData.name);
        },
        [&](const TextExtraction::LinkItemData& linkData) {
            if (!linkData.completedURL.isEmpty() && aggregator.includeURLs())
                jsonObject.setString("url"_si, aggregator.stringForURL(linkData));
            if (!isEmpty(linkData.target))
                jsonObject.setString("target"_si, linkData.target);
        },
        [&](const TextExtraction::IFrameData& iframeData) {
            if (iframeData.isSameOriginAsParent)
                return;
            if (!isEmpty(iframeData.shortenedOrigin))
                jsonObject.setString("origin"_si, iframeData.shortenedOrigin);
        },
        [&](const TextExtraction::MediaItemData& mediaData) {
            if (mediaData.hasControls)
                jsonObject.setBoolean("controls"_si, true);
        },
        [](auto) { }
    );

    if (!item.children.isEmpty()) {
        Ref children = JSON::Array::create();
        for (auto& child : borrow(item.children))
            children->pushObject(createJSONForChildItem(child, std::optional { identifier }, aggregator));
        jsonObject.setArray("children"_si, WTF::move(children));
    }
}

static RefPtr<StringImpl> quoteValue(StringImpl* value, bool conditionalQuoting)
{
    if (!conditionalQuoting || contains(value, ' '))
        return makeString('\'', value, '\'');
    return value;
}

static bool shouldEmitClickableToken(const TextExtraction::Item& item)
{
    return item.isVisuallyClickable && !equal(item.accessibilityRole, "button"_s) && !equal(item.accessibilityRole, "link"_s);
}

static bool shouldInlineSingleTextLabel(const TextExtraction::Item& item)
{
    return item.hasData<TextExtraction::LinkItemData>()
        || item.dataAs<TextExtraction::ContainerType>() == TextExtraction::ContainerType::Button
        || equalLettersIgnoringASCIICase(item.accessibilityRole, "button"_s);
}

enum class IncludeRectForParentItem : bool { No, Yes };

static RefPtr<StringImpl> lineWithoutNodeIdentifier(StringImpl* line, const std::optional<RefPtr<StringImpl>>& identifier)
{
    if (!identifier)
        return line;

    auto token = makeString("uid="_s, *identifier);
    size_t location = find(line, token);
    if (location == notFound)
        return line;

    unsigned start = static_cast<unsigned>(location);
    unsigned end = start + length(token);
    return makeString(StringView { line }.left(start), StringView { line }.substring(end));
}

struct TextExtractionParts {
    Vector<RefPtr<StringImpl>> textForClient;
    Vector<RefPtr<StringImpl>> textForCache;
};

static bool isTransientAriaAttribute(StringView outputKey)
{
    return outputKey == "selected"_s || outputKey == "expanded"_s;
}

static TextExtractionParts partsForItem(const TextExtraction::Item& item, const TextExtractionAggregator& aggregator, IncludeRectForParentItem includeRectForParentItem)
{
    Vector<RefPtr<StringImpl>> parts;
    Vector<RefPtr<StringImpl>> cachedParts;
    bool streamlined = aggregator.useTextTreeOutput();

    if (item.nodeIdentifier)
        parts.append(makeString("uid="_s, aggregator.stringForIdentifiers(item.frameIdentifier, *item.nodeIdentifier)));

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

    if (!isEmpty(item.accessibilityRole)) {
        auto role = makeString("role="_s, quoteValue(escapeString(item.accessibilityRole), streamlined));
        parts.append(role);
        cachedParts.append(WTF::move(role));
    }

    if (!isEmpty(item.title)) {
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

    StringView firstChildText;
    if (streamlined && !item.children.isEmpty()) {
        if (auto* textData = std::get_if<TextExtraction::TextItemData>(&item.children[0].data))
            firstChildText = textData->content;
    }

    for (auto& key : sortedKeys(item.ariaAttributes)) {
        auto value = item.ariaAttributes.get(key);
        auto outputKey = streamlined && startsWith(key, "aria-"_s) ? substring(key, 5) : key;

        if (streamlined && equal(value, "false"_s))
            continue;

        if (equal(outputKey, "disabled"_s) && equal(value, "true"_s)) {
            parts.append("disabled"_s);
            cachedParts.append("disabled"_s);
            continue;
        }

        if (streamlined && equal(outputKey, "label"_s)) {
            auto trimmed = firstChildText.trim(isASCIIWhitespace);
            if (!trimmed.isEmpty() && trimmed.contains(value))
                continue;
        }

        auto token = makeString(outputKey, '=', quoteValue(redactedAndEscaped(aggregator, value), streamlined));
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
            auto token = makeString("class="_s, quoteValue(makeStringByJoining(borrow(classes)->span(), " "_si), streamlined));
            parts.append(token);
            cachedParts.append(WTF::move(token));
        }
        if (!isEmpty(idValue)) {
            auto token = makeString("id="_s, quoteValue(idValue, streamlined));
            parts.append(token);
            cachedParts.append(WTF::move(token));
        }
        if (classes.isEmpty() && isEmpty(idValue)) {
            if (auto dataAttribute = recognizedDataAttributeForItem(item, aggregator)) {
                auto token = makeString(dataAttribute->first, '=', quoteValue(redactedAndEscaped(aggregator, dataAttribute->second), streamlined));
                parts.append(token);
                cachedParts.append(WTF::move(token));
            }
        }
    }

    return { WTF::move(parts), WTF::move(cachedParts) };
}

enum class HasLineThroughStyle : bool { No, Yes };

static void addPartsForText(const TextExtraction::TextItemData& textItem, TextExtractionParts&& itemParts, const std::optional<FrameIdentifier>& frameIdentifier, const std::optional<NodeIdentifier>& enclosingNode, const TextExtractionLine& line, Ref<TextExtractionAggregator>&& aggregator, HasLineThroughStyle hasLineThrough = HasLineThroughStyle::No, StringImpl* closingTag = nullptr, HasAdjacentLinkAfter hasAdjacentLinkAfter = HasAdjacentLinkAfter::No)
{
    auto completion = [
        itemParts = WTF::move(itemParts),
        selectedRange = textItem.selectedRange,
        aggregator,
        line,
        closingTag = RefPtr { closingTag },
        urlString = aggregator->currentURLString(),
        isStrikethrough = aggregator->isInsideStrikethrough() || hasLineThrough == HasLineThroughStyle::Yes,
        linkRanges = characterRangesFromLinks(textItem.links),
        hasAdjacentLinkAfter
    ](RefPtr<StringImpl>&& filteredText) mutable {
        Vector<RefPtr<StringImpl>> textParts;
        Vector<RefPtr<StringImpl>> cachedTextParts;
        auto currentLine = line;
        bool includeSelectionAsAttribute = !aggregator->useHTMLOutput() && !aggregator->useMarkdownOutput();
        if (!isEmpty(filteredText)) {
            // Apply replacements only after filtering, so any filtering steps that rely on comparing DOM text against
            // visual data (e.g. recognized text) won't result in false positives.
            aggregator->applyReplacements(filteredText);
            aggregator->truncateTextByWordLimitIfNeeded(filteredText, linkRanges, hasAdjacentLinkAfter);

            if (aggregator->usePlainTextOutput()) {
                aggregator->addResult(currentLine, { escapeString(removeZeroWidthCharacters(trimAndSimplifyWhitespace(filteredText))) });
                return;
            }

            auto startIndex = find(filteredText, [&](auto character) {
                return !isASCIIWhitespace(character);
            });

            if (startIndex == notFound) {
                if (includeSelectionAsAttribute) {
                    textParts.append("''"_s);
                    textParts.append("selected=[0,0]"_s);
                }
            } else {
                size_t endIndex = length(filteredText) - 1;
                for (size_t i = length(filteredText); i > 0; --i) {
                    if (!isASCIIWhitespace(codeUnitAt(filteredText, i - 1))) {
                        endIndex = i - 1;
                        break;
                    }
                }

                auto trimmedContent = removeZeroWidthCharacters(substring(filteredText, startIndex, endIndex - startIndex + 1));
                if (aggregator->useHTMLOutput()) {
                    if (!isEmpty(closingTag)) {
                        aggregator->appendToLine(currentLine.lineIndex, makeString(escapeStringForHTML(trimmedContent), closingTag));
                        return;
                    }
                    textParts.append(escapeStringForHTML(trimmedContent));
                } else if (aggregator->useMarkdownOutput()) {
                    auto escapedText = escapeStringForMarkdown(trimmedContent);
                    if (containsIgnoringASCIICase(valueOrDefault(urlString), escapedText))
                        escapedText = nullptr;
                    if (urlString && !isEmpty(*urlString))
                        escapedText = makeString('[', WTF::move(escapedText), "]("_s, WTF::move(*urlString), ')');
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
                    if (!isEmpty(trimmedContent)) {
                        int newLocation = std::max(0, static_cast<int>(selectedRange->location) - static_cast<int>(startIndex));
                        int maxLength = static_cast<int>(length(trimmedContent)) - newLocation;
                        int newLength = std::min(static_cast<int>(selectedRange->length), std::max(0, maxLength));
                        if (newLocation < static_cast<int>(length(trimmedContent)) && newLength > 0)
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
        completion(RefPtr<StringImpl> { textItem.content });
        return;
    }

    filterPromise->whenSettled(RunLoop::mainSingleton(), [originalContent = textItem.content, completion = WTF::move(completion)](auto&& result) mutable {
        if (result)
            completion(WTF::move(*result));
        else
            completion(WTF::move(originalContent));
    });
}

static void addPartsForItem(const TextExtraction::Item& item, std::optional<NodeIdentifier>&& enclosingNode, TextExtractionLine line, TextExtractionAggregator& aggregator, IncludeRectForParentItem includeRectForParentItem, HasAdjacentLinkAfter hasAdjacentLinkAfter = HasAdjacentLinkAfter::No)
{
    Vector<RefPtr<StringImpl>> parts;
    Vector<RefPtr<StringImpl>> cachedParts;
    bool streamlined = aggregator.useTextTreeOutput();
    if (item.nodeIdentifier)
        line.nodeIdentifier = aggregator.stringForIdentifiers(item.frameIdentifier, *item.nodeIdentifier);

    auto appendBoth = [&](RefPtr<StringImpl>&& token) {
        cachedParts.append(token);
        parts.append(WTF::move(token));
    };
    auto appendClientOnly = [&](RefPtr<StringImpl>&& token) {
        parts.append(WTF::move(token));
    };
    auto appendItemParts = [&] {
        auto itemParts = partsForItem(item, aggregator, includeRectForParentItem);
        parts.appendVector(WTF::move(itemParts.textForClient));
        cachedParts.appendVector(WTF::move(itemParts.textForCache));
    };

    WTF::switchOn(item.data,
        [&](const TextExtraction::ContainerType& containerType) {
            auto containerString = containerTypeString(containerType);

            if (aggregator.useHTMLOutput()) {
                RefPtr<StringImpl> tagName;
                if (!isEmpty(item.nodeName))
                    tagName = convertToASCIILowercase(item.nodeName);

                if (!isEmpty(tagName)) {
                    auto attributes = partsForItem(item, aggregator, includeRectForParentItem).textForClient;
                    if (attributes.isEmpty())
                        parts.append(makeString('<', tagName, '>'));
                    else
                        parts.append(makeString('<', tagName, ' ', makeStringByJoining(borrow(attributes)->span(), " "_si), '>'));
                }
            } else if (aggregator.useMarkdownOutput()) {
                if (containerType == TextExtraction::ContainerType::BlockQuote)
                    parts.append(">"_s);
                else if (containerType == TextExtraction::ContainerType::ListItem) {
                    // FIXME: Convert ordered lists into 1., 2., 3. etc.
                    parts.append("-"_s);
                }
            } else {
                bool isGenericContainer = isEmpty(containerString);
                if (!isEmpty(containerString))
                    appendBoth(WTF::move(containerString));
                else if (aggregator.includeTagName() && !isEmpty(item.nodeName))
                    appendBoth(convertToASCIILowercase(item.nodeName));

                appendItemParts();

                if (isGenericContainer && shouldEmitClickableToken(item))
                    appendBoth("clickable"_si);
            }
            aggregator.addResult(line, WTF::move(parts), WTF::move(cachedParts));
        },
        [&](const TextExtraction::TextItemData& textData) {
            auto hasLineThrough = item.hasLineThrough ? HasLineThroughStyle::Yes : HasLineThroughStyle::No;
            addPartsForText(textData, partsForItem(item, aggregator, includeRectForParentItem), item.frameIdentifier, enclosingNode, line, aggregator, hasLineThrough, nullptr, hasAdjacentLinkAfter);
        },
        [&](const TextExtraction::ContentEditableData& editableData) {
            if (aggregator.useHTMLOutput()) {
                auto attributes = partsForItem(item, aggregator, includeRectForParentItem).textForClient;
                if (editableData.isPlainTextOnly)
                    attributes.append("contenteditable='plaintext-only'"_s);
                else
                    attributes.append("contenteditable"_s);
                if (attributes.isEmpty())
                    parts.append(makeString('<', convertToASCIILowercase(item.nodeName), '>'));
                else
                    parts.append(makeString('<', convertToASCIILowercase(item.nodeName), ' ', makeStringByJoining(borrow(attributes)->span(), " "_si), '>'));
            } else if (!aggregator.useMarkdownOutput()) {
                appendBoth("contentEditable"_si);
                appendItemParts();

                if (editableData.isFocused)
                    appendClientOnly("focused"_si);

                if (editableData.isPlainTextOnly)
                    appendBoth("plaintext"_si);
            }

            aggregator.addResult(line, WTF::move(parts), WTF::move(cachedParts));
        },
        [&](const TextExtraction::FormData& formData) {
            if (aggregator.useHTMLOutput()) {
                auto attributes = partsForItem(item, aggregator, includeRectForParentItem).textForClient;
                if (!isEmpty(formData.autocomplete))
                    attributes.append(makeString("autocomplete='"_s, formData.autocomplete, '\''));

                if (!isEmpty(formData.name))
                    attributes.append(makeString("name='"_s, escapeString(formData.name), '\''));

                if (attributes.isEmpty())
                    parts.append(makeString('<', convertToASCIILowercase(item.nodeName), '>'));
                else
                    parts.append(makeString('<', convertToASCIILowercase(item.nodeName), ' ', makeStringByJoining(borrow(attributes)->span(), " "_si), '>'));
            } else if (!aggregator.useMarkdownOutput()) {
                appendBoth("form"_si);
                appendItemParts();
                if (!isEmpty(formData.autocomplete))
                    appendBoth(makeString("autocomplete="_s, quoteValue(formData.autocomplete, streamlined)));

                if (!isEmpty(formData.name))
                    appendBoth(makeString("name="_s, quoteValue(escapeString(formData.name), streamlined)));
            }
            aggregator.addResult(line, WTF::move(parts), WTF::move(cachedParts));
        },
        [&](const TextExtraction::TextFormControlData& controlData) {
            auto tagName = aggregator.useTagNameForTextFormControls() ? convertToASCIILowercase(item.nodeName) : "textFormControl"_si;

            if (aggregator.useHTMLOutput()) {
                auto attributes = partsForItem(item, aggregator, includeRectForParentItem).textForClient;

                if (!isEmpty(controlData.controlType) && !equalIgnoringASCIICase(controlData.controlType, item.nodeName))
                    attributes.insert(0, makeString("type='"_s, controlData.controlType, '\''));

                if (!isEmpty(controlData.autocomplete))
                    attributes.append(makeString("autocomplete='"_s, controlData.autocomplete, '\''));

                if (!isEmpty(controlData.editable.label))
                    attributes.append(makeString("label='"_s, redactedAndEscaped(aggregator, controlData.editable.label), '\''));

                if (!isEmpty(controlData.editable.placeholder))
                    attributes.append(makeString("placeholder='"_s, redactedAndEscaped(aggregator, controlData.editable.placeholder), '\''));

                if (!isEmpty(controlData.pattern))
                    attributes.append(makeString("pattern='"_s, escapeString(controlData.pattern), '\''));

                if (!isEmpty(controlData.name))
                    attributes.append(makeString("name='"_s, escapeString(controlData.name), '\''));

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
                    parts.append(makeString('<', tagName, ' ', makeStringByJoining(borrow(attributes)->span(), " "_si), '>'));
            } else if (!aggregator.useMarkdownOutput()) {
                appendBoth(WTF::move(tagName));
                appendItemParts();

                bool shouldIncludeType = [&] {
                    if (isEmpty(controlData.controlType))
                        return false;

                    if (equalIgnoringASCIICase(controlData.controlType, item.nodeName))
                        return false;

                    if (equal(controlData.controlType, "text"_s))
                        return false;

                    if (containsIgnoringASCIICase(controlData.editable.label, controlData.controlType))
                        return false;

                    if (containsIgnoringASCIICase(controlData.editable.placeholder, controlData.controlType))
                        return false;

                    if (containsIgnoringASCIICase(controlData.name, controlData.controlType))
                        return false;

                    return true;
                }();

                if (shouldIncludeType) {
                    parts.insert(1, controlData.controlType);
                    cachedParts.insert(1, controlData.controlType);
                }

                if (!isEmpty(controlData.autocomplete))
                    appendBoth(makeString("autocomplete="_s, quoteValue(controlData.autocomplete, streamlined)));

                if (controlData.isReadonly)
                    appendBoth("readonly"_si);

                if (controlData.isChecked)
                    appendBoth("checked"_si);

                if (!isEmpty(controlData.editable.label)) {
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

                if (!isEmpty(controlData.editable.placeholder))
                    appendBoth(makeString("placeholder="_s, quoteValue(redactedAndEscaped(aggregator, controlData.editable.placeholder), streamlined)));

                if (!isEmpty(controlData.pattern))
                    appendBoth(makeString("pattern="_s, quoteValue(escapeString(controlData.pattern), streamlined)));

                if (!isEmpty(controlData.name))
                    appendBoth(makeString("name="_s, quoteValue(escapeString(controlData.name), streamlined)));

                if (shouldIncludeFormControlValue(controlData, item))
                    appendBoth(makeString("value="_s, quoteValue(redactedAndEscaped(aggregator, trimAndSimplifyWhitespace(controlData.value)), streamlined)));

                if (auto minLength = controlData.minLength)
                    appendBoth(makeString("minlength="_s, *minLength));

                if (auto maxLength = controlData.maxLength)
                    appendBoth(makeString("maxlength="_s, *maxLength));

                if (controlData.isRequired)
                    appendBoth("required"_si);

                if (controlData.editable.isSecure)
                    appendBoth("secure"_si);

                if (controlData.editable.isFocused)
                    appendClientOnly("focused"_si);

                if (controlData.isAutofilled)
                    appendBoth("autofilled"_si);
            }

            aggregator.addResult(line, WTF::move(parts), WTF::move(cachedParts));
        },
        [&](const TextExtraction::LinkItemData& linkData) {
            if (aggregator.useHTMLOutput()) {
                auto attributes = partsForItem(item, aggregator, includeRectForParentItem).textForClient;

                if (!linkData.completedURL.isEmpty() && aggregator.includeURLs()) {
                    auto urlString = aggregator.shortenedURLStringForLink(linkData);
                    if (!isEmpty(urlString))
                        attributes.append(makeString("href='"_s, urlString, '\''));
                }

                if (attributes.isEmpty())
                    parts.append(makeString('<', convertToASCIILowercase(item.nodeName), '>'));
                else
                    parts.append(makeString('<', convertToASCIILowercase(item.nodeName), ' ', makeStringByJoining(borrow(attributes)->span(), " "_si), '>'));
            } else if (!aggregator.useMarkdownOutput()) {
                appendBoth("link"_si);
                appendItemParts();

                if (!linkData.completedURL.isEmpty() && aggregator.includeURLs()) {
                    auto urlString = aggregator.shortenedURLStringForLink(linkData);
                    if (!isEmpty(urlString))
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
                    parts.append(makeString('<', convertToASCIILowercase(item.nodeName), '>'));
                else
                    parts.append(makeString('<', convertToASCIILowercase(item.nodeName), ' ', makeStringByJoining(borrow(attributes)->span(), " "_si), '>'));
            } else if (!aggregator.useMarkdownOutput()) {
                appendBoth(mediaData.type == TextExtraction::MediaType::Video ? "video"_s : "audio"_s);
                appendItemParts();

                if (mediaData.hasControls)
                    appendBoth("controls"_si);
            }
            aggregator.addResult(line, WTF::move(parts), WTF::move(cachedParts));
        },
        [&](const TextExtraction::IFrameData& iframeData) {
            bool shouldEmitOrigin = !iframeData.isSameOriginAsParent && !isEmpty(iframeData.shortenedOrigin);
            if (aggregator.useHTMLOutput()) {
                auto attributes = partsForItem(item, aggregator, includeRectForParentItem).textForClient;

                if (shouldEmitOrigin)
                    attributes.append(makeString("src='"_s, iframeData.shortenedOrigin, '\''));

                if (attributes.isEmpty())
                    parts.append(makeString('<', convertToASCIILowercase(item.nodeName), '>'));
                else
                    parts.append(makeString('<', convertToASCIILowercase(item.nodeName), ' ', makeStringByJoining(borrow(attributes)->span(), " "_si), '>'));
            } else if (!aggregator.useMarkdownOutput()) {
                appendBoth("iframe"_si);
                appendItemParts();

                if (shouldEmitOrigin)
                    appendBoth(makeString("origin="_s, quoteValue(iframeData.shortenedOrigin, streamlined)));
            }

            aggregator.addResult(line, WTF::move(parts), WTF::move(cachedParts));
        },
        [&](const TextExtraction::ScrollableItemData& scrollableData) {
            if (aggregator.useHTMLOutput()) {
                auto tagName = scrollableData.isRoot ? "body"_si : convertToASCIILowercase(item.nodeName);
                auto attributes = partsForItem(item, aggregator, includeRectForParentItem).textForClient;
                if (attributes.isEmpty())
                    parts.append(makeString('<', tagName, '>'));
                else
                    parts.append(makeString('<', tagName, ' ', makeStringByJoining(borrow(attributes)->span(), " "_si), '>'));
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
                        attributes.append(makeString("selected='"_s, redactedAndEscapedForHTML(aggregator, makeStringByJoining(displays, ","_si)), '\''));
                }
                if (attributes.isEmpty())
                    parts.append(makeString('<', convertToASCIILowercase(item.nodeName), '>'));
                else
                    parts.append(makeString('<', convertToASCIILowercase(item.nodeName), ' ', makeStringByJoining(borrow(attributes)->span(), " "_si), '>'));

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
                appendBoth("select"_si);
                appendItemParts();

                if (aggregator.includeSelectOptions()) {
                    for (auto& option : borrow(selectData.options)) {
                        auto optionLine = TextExtractionLine { aggregator.advanceToNextLine(), line.indentLevel + 1, line.enclosingBlockNumber, line.superscriptLevel, line.visualBlockContainerNumber };
                        Vector<RefPtr<StringImpl>> optionParts { "option"_s };
                        if (option.isSelected)
                            optionParts.append("selected"_s);
                        if (!isEmpty(option.value))
                            optionParts.append(makeString("value="_s, quoteValue(redactedAndEscaped(aggregator, option.value), streamlined)));
                        if (!isEmpty(option.label) && !equalIgnoringASCIICase(option.label, option.value))
                            optionParts.append(makeString('\'', redactedAndEscaped(aggregator, option.label), '\''));
                        // Per-option selection is transient UI state, so these lines are excluded from the cache.
                        aggregator.addResult(optionLine, WTF::move(optionParts), { });
                    }
                } else {
                    const auto displays = selectedOptionDisplayValues(selectData);
                    if (!displays.isEmpty())
                        appendClientOnly(makeString("selected="_s, quoteValue(redactedAndEscaped(aggregator, makeStringByJoining(displays, ","_si)), streamlined)));
                }

                if (selectData.isMultiple)
                    appendBoth("multiple"_si);

                aggregator.addResult(line, WTF::move(parts), WTF::move(cachedParts));
            }
        },
        [&](const TextExtraction::ImageItemData& imageData) {
            if (aggregator.useHTMLOutput()) {
                auto attributes = partsForItem(item, aggregator, includeRectForParentItem).textForClient;

                if (!imageData.completedSource.isEmpty() && aggregator.includeURLs())
                    attributes.append(makeString("src='"_s, aggregator.stringForURL(imageData), '\''));

                if (!isEmpty(imageData.altText))
                    attributes.append(makeString("alt='"_s, redactedAndEscaped(aggregator, imageData.altText), '\''));

                if (attributes.isEmpty())
                    parts.append(makeString('<', convertToASCIILowercase(item.nodeName), '>'));
                else
                    parts.append(makeString('<', convertToASCIILowercase(item.nodeName), ' ', makeStringByJoining(borrow(attributes)->span(), " "_si), '>'));
            } else if (aggregator.useMarkdownOutput()) {
                RefPtr<StringImpl> imageSource;
                if (auto attributeFromClient = item.clientAttributes.get("src"_si); !isEmpty(attributeFromClient))
                    imageSource = WTF::move(attributeFromClient);
                else if (aggregator.includeURLs())
                    imageSource = aggregator.stringForURL(imageData);
                auto imageMarkdown = makeString("!["_s, redactedAndEscapedForMarkdown(aggregator, imageData.altText), "]("_s, WTF::move(imageSource), ')');
                if (auto urlString = aggregator.currentURLString(); urlString && !isEmpty(*urlString))
                    parts.append(makeString(WTF::move(imageMarkdown), " []("_s, WTF::move(*urlString), ')'));
                else
                    parts.append(WTF::move(imageMarkdown));
            } else {
                appendBoth("image"_si);
                appendItemParts();

                if (!imageData.completedSource.isEmpty() && aggregator.includeURLs())
                    appendBoth(makeString("src="_s, quoteValue(aggregator.stringForURL(imageData), streamlined)));

                if (!isEmpty(imageData.altText))
                    appendBoth(makeString("alt="_s, quoteValue(redactedAndEscaped(aggregator, imageData.altText), streamlined)));

                if (shouldEmitClickableToken(item))
                    appendBoth("clickable"_si);
            }

            aggregator.addResult(line, WTF::move(parts), WTF::move(cachedParts));
        }
    );
}

static bool childTextNodeIsRedundant(const TextExtractionAggregator& aggregator, const TextExtraction::Item& parent, StringImpl* childText)
{
    if (parent.hasData<TextExtraction::LinkItemData>()) {
        if (containsIgnoringASCIICase(valueOrDefault(aggregator.currentURLString()), childText))
            return true;
    }

    if (auto formControl = parent.dataAs<TextExtraction::TextFormControlData>()) {
        auto& editable = formControl->editable;
        if (containsIgnoringASCIICase(editable.placeholder, childText))
            return true;

        if (containsIgnoringASCIICase(editable.label, childText))
            return true;

        return std::ranges::any_of(parent.ariaAttributes, [childText = RefPtr { childText }](auto& entry) {
            return containsIgnoringASCIICase(entry.value, childText);
        });
    }

    return false;
}

static bool isTransparentLabelContainer(const TextExtraction::Item& item)
{
    if (item.dataAs<TextExtraction::ContainerType>() != TextExtraction::ContainerType::Generic)
        return false;

    if (!isEmpty(item.accessibilityRole) || !isEmpty(item.title))
        return false;

    bool hasEmittedAriaAttribute = std::ranges::any_of(item.ariaAttributes, [](auto& entry) {
        return entry.value != "false"_s;
    });
    if (hasEmittedAriaAttribute || !item.clientAttributes.isEmpty())
        return false;

    auto [classes, idValue] = recognizedClassesAndIdForItem(item);
    return classes.isEmpty() && isEmpty(idValue);
}

static bool isUninformativeImage(const TextExtraction::Item& item, const TextExtraction::Item& parent, const TextExtraction::Item* previousSibling, const TextExtractionAggregator& aggregator)
{
    if (!aggregator.useTextTreeOutput())
        return false;

    auto* imageData = std::get_if<TextExtraction::ImageItemData>(&item.data);
    if (!imageData)
        return false;

    if (!isEmpty(imageData->altText))
        return false;

    if (!imageData->completedSource.isEmpty() && aggregator.includeURLs())
        return false;

    if (!item.children.isEmpty() || !isEmpty(item.accessibilityRole) || !isEmpty(item.title))
        return false;

    bool hasEmittedAriaAttribute = std::ranges::any_of(item.ariaAttributes, [](auto& entry) {
        return entry.value != "false"_s;
    });
    if (hasEmittedAriaAttribute || !item.clientAttributes.isEmpty())
        return false;

    if (!item.classNames.isEmpty() || !isEmpty(item.idAttribute))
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

static TextExtraction::Item mergeTextItems(std::span<const TextExtraction::Item> textItems)
{
    auto mergedItem = textItems.front();
    if (textItems.size() == 1)
        return mergedItem;

    TextExtraction::TextItemData mergedData;
    StringBuilder mergedContent;
    for (auto& textItem : textItems) {
        auto& textData = std::get<TextExtraction::TextItemData>(textItem.data);
        auto leadingWhitespaceLength = find(textData.content, [](auto character) {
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

        mergedContent.append(trim(textData.content, isASCIIWhitespace));
        mergedItem.rectInRootView.unite(textItem.rectInRootView);
    }

    mergedData.content = mergedContent.toString();
    mergedItem.data = WTF::move(mergedData);
    return mergedItem;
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
        return false;
    }

    if (item.nodeIdentifier || !isEmpty(item.accessibilityRole) || !isEmpty(item.title))
        return false;

    bool hasEmittedAriaAttribute = std::ranges::any_of(item.ariaAttributes, [](auto& entry) {
        return entry.key != "aria-disabled"_s && entry.value != "false"_s;
    });
    if (hasEmittedAriaAttribute || !item.clientAttributes.isEmpty())
        return false;

    if (!item.classNames.isEmpty() || !isEmpty(item.idAttribute))
        return false;

    return !shouldEmitClickableToken(item);
}

static void addTextRepresentationRecursive(const TextExtraction::Item& item, std::optional<NodeIdentifier>&& enclosingNode, unsigned depth, TextExtractionAggregator& aggregator, HasAdjacentLinkAfter hasAdjacentLinkAfter = HasAdjacentLinkAfter::No)
{
    auto identifier = item.nodeIdentifier;
    if (!identifier)
        identifier = enclosingNode;

    if (std::holds_alternative<TextExtraction::TextItemData>(item.data))
        aggregator.collectTextMapping(std::get<TextExtraction::TextItemData>(item.data).content, item.frameIdentifier, identifier, item.nodeIdentifier ? ExtractedNodeInfo::IsInteractive::Yes : ExtractedNodeInfo::IsInteractive::No);

    Borrow borrowedChildren = item.children;
    if (aggregator.usePlainTextOutput()) {
        if (std::holds_alternative<TextExtraction::TextItemData>(item.data))
            addPartsForText(std::get<TextExtraction::TextItemData>(item.data), { }, item.frameIdentifier, identifier, { aggregator.advanceToNextLine(), depth }, aggregator, HasLineThroughStyle::No, nullptr, hasAdjacentLinkAfter);
        for (size_t i = 0; i < item.children.size(); ++i) {
            auto& child = borrowedChildren[i];
            bool childHasLinkAfter = i + 1 < item.children.size() && item.children[i + 1].hasData<TextExtraction::LinkItemData>();
            addTextRepresentationRecursive(child, std::optional { identifier }, depth + 1, aggregator, childHasLinkAfter ? HasAdjacentLinkAfter::Yes : HasAdjacentLinkAfter::No);
        }
        return;
    }

    bool isLink = false;
    if (auto link = item.dataAs<TextExtraction::LinkItemData>()) {
        RefPtr<StringImpl> linkURLString;
        if (auto attributeFromClient = item.clientAttributes.get("href"_si); !isEmpty(attributeFromClient))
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
        for (size_t i = 0; i < item.children.size(); ++i) {
            auto& child = borrowedChildren[i];
            if (isUninformativeImage(child, item, i ? &borrowedChildren[i - 1] : nullptr, aggregator))
                continue;

            auto childHasLinkAfter = i + 1 < item.children.size()
                ? (item.children[i + 1].hasData<TextExtraction::LinkItemData>() ? HasAdjacentLinkAfter::Yes : HasAdjacentLinkAfter::No)
                : hasAdjacentLinkAfter;

            addTextRepresentationRecursive(child, std::optional { identifier }, depth, aggregator, childHasLinkAfter);
        }
        return;
    }

    auto singleChildText = [&]() -> std::optional<RefPtr<StringImpl>> {
        if (item.children.size() != 1)
            return std::nullopt;

        auto text = borrowedChildren[0].dataAs<TextExtraction::TextItemData>();
        if (!text)
            return std::nullopt;

        return trim(text->content, isASCIIWhitespace);
    }();

    bool omitChildTextNode = !aggregator.useMarkdownOutput() && singleChildText && childTextNodeIsRedundant(aggregator, item, *singleChildText);

    auto includeRectForParentItem = omitChildTextNode ? IncludeRectForParentItem::Yes : IncludeRectForParentItem::No;

    TextExtractionLine line { aggregator.advanceToNextLine(), depth, item.enclosingBlockNumber, aggregator.superscriptLevel(), item.visualBlockContainerNumber };

    // Unlike `omitChildTextNode` above, this uses the canonical (non-self-link-redacted) URL, so self- and
    // non-self-referencing instances of the same link agree on whether the text is redundant.
    if (aggregator.useTextTreeOutput() && singleChildText && !isEmpty(*singleChildText)) {
        if (auto link = item.dataAs<TextExtraction::LinkItemData>()) {
            if (containsIgnoringASCIICase(aggregator.stringForURL(*link), *singleChildText))
                line.cachedChildTextIsRedundant = true;
        }
    }

    addPartsForItem(item, std::optional { identifier }, line, aggregator, includeRectForParentItem, hasAdjacentLinkAfter);

    auto closingTagName = [&] -> RefPtr<StringImpl> {
        if (!aggregator.useHTMLOutput())
            return { };

        if (auto scrollableData = item.dataAs<TextExtraction::ScrollableItemData>(); scrollableData && scrollableData->isRoot)
            return "body"_si;

        return convertToASCIILowercase(item.nodeName);
    }();

    if (item.children.size() == 1) {
        if (auto text = borrowedChildren[0].dataAs<TextExtraction::TextItemData>()) {
            aggregator.collectTextMapping(trim(text->content, isASCIIWhitespace), item.frameIdentifier, identifier, item.nodeIdentifier ? ExtractedNodeInfo::IsInteractive::Yes : ExtractedNodeInfo::IsInteractive::No);

            if (omitChildTextNode)
                return;

            if (aggregator.useHTMLOutput()) {
                auto hasLineThrough = borrowedChildren[0].hasLineThrough ? HasLineThroughStyle::Yes : HasLineThroughStyle::No;
                addPartsForText(*text, partsForItem(borrowedChildren[0], aggregator, includeRectForParentItem), item.frameIdentifier, identifier, line, aggregator, hasLineThrough, makeString("</"_s, closingTagName, '>'));
                return;
            }

            // In the case of a single text child, we append that text to the same line.
            addPartsForItem(borrowedChildren[0], WTF::move(identifier), line, aggregator, includeRectForParentItem);
            return;
        }

        if (aggregator.useTextTreeOutput() && shouldInlineSingleTextLabel(item)) {
            // FIXME: This is not lifetime safe. Nothing prevents our tree of vectors from mutating while `descendant` is in use.
            SUPPRESS_UNBORROWED_LOCAL const TextExtraction::Item* descendant = &borrowedChildren[0];
            while (!descendant->hasData<TextExtraction::TextItemData>()) {
                if (descendant->children.size() != 1 || !isTransparentLabelContainer(*descendant))
                    break;
                descendant = &descendant->children[0];
            }

            if (auto text = descendant->dataAs<TextExtraction::TextItemData>(); text && !StringView { text->content }.trim(isASCIIWhitespace).isEmpty()) {
                aggregator.collectTextMapping(trim(text->content, isASCIIWhitespace), item.frameIdentifier, identifier, item.nodeIdentifier ? ExtractedNodeInfo::IsInteractive::Yes : ExtractedNodeInfo::IsInteractive::No);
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
            auto trimmed = trim(std::get<TextExtraction::TextItemData>(textChild.data).content, isASCIIWhitespace);
            if (!isEmpty(trimmed)) {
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

    for (size_t i = 0; i < item.children.size(); ++i) {
        if (skippedTextChildRange && i >= skippedTextChildRange->first && i < skippedTextChildRange->second)
            continue;

        auto& child = borrowedChildren[i];
        if (isUninformativeImage(child, item, i ? &borrowedChildren[i - 1] : nullptr, aggregator))
            continue;

        bool childHasLinkAfter = i + 1 < item.children.size() && item.children[i + 1].hasData<TextExtraction::LinkItemData>();
        addTextRepresentationRecursive(child, std::optional { identifier }, depth + 1, aggregator, childHasLinkAfter ? HasAdjacentLinkAfter::Yes : HasAdjacentLinkAfter::No);
    }

    if (aggregator.useHTMLOutput() && !item.children.isEmpty())
        aggregator.addResult({ aggregator.advanceToNextLine(), depth }, { makeString("</"_s, closingTagName, '>') });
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
