/*
 * Copyright (C) 2009-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2010 Peter Varga (pvarga@inf.u-szeged.hu), University of Szeged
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
#include "YarrInterpreter.h"

#include "ConcurrentJSLock.h"
#include "Options.h"
#include "SuperSampler.h"
#include "Yarr.h"
#include "YarrCanonicalize.h"
#include <array>
#include <numeric>
#include <wtf/BitVector.h>
#include <wtf/BumpPointerAllocator.h>
#include <wtf/CheckedArithmetic.h>
#include <wtf/DataLog.h>
#include <wtf/SetForScope.h>
#include <wtf/StackCheck.h>
#include <wtf/TZoneMallocInlines.h>

#if HAVE(MUST_TAIL_CALL)
#define YARR_INTERPRETER_PRESERVE_NONE PRESERVE_NONE
#else
#define YARR_INTERPRETER_PRESERVE_NONE
#endif

WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN

namespace JSC::Yarr {

WTF_MAKE_TZONE_ALLOCATED_IMPL(BytecodePattern);
WTF_MAKE_TZONE_ALLOCATED_IMPL(ByteDisjunction);

class ByteTermDumper {
public:
    ByteTermDumper(YarrPattern* pattern = nullptr)
        : m_pattern(pattern)
    {
        if (pattern)
            m_compileMode = pattern->compileMode();
    }

    ByteTermDumper(CompileMode compileMode)
        : m_compileMode(compileMode)
    {
    }

    void dumpTerm(size_t idx, ByteTerm);
    void dumpDisjunction(ByteDisjunction*, unsigned nesting = 0);
    bool unicode() const { return m_compileMode == CompileMode::Unicode; }
    bool unicodeSets() const { return m_compileMode == CompileMode::UnicodeSets; }
    bool eitherUnicode() const { return unicode() || unicodeSets(); }

private:
    YarrPattern* m_pattern { nullptr };
    unsigned m_nesting { 0 };
    unsigned m_lineIndent { 0 };
    CompileMode m_compileMode { CompileMode::Legacy };
    bool m_recursiveDump { false };
};

template<typename CharType>
class Interpreter {
public:
    static constexpr bool verbose = false;
    static constexpr char32_t errorCodePoint = 0xFFFFFFFFu;

    struct ParenthesesDisjunctionContext;

    struct BackTrackInfoParentheses {
        uintptr_t begin;
        uintptr_t matchAmount;
        ParenthesesDisjunctionContext* lastContext;
    };

    NODELETE static inline void appendParenthesesDisjunctionContext(BackTrackInfoParentheses* backTrack, ParenthesesDisjunctionContext* context)
    {
        context->next = backTrack->lastContext;
        backTrack->lastContext = context;
        ++backTrack->matchAmount;
    }

    NODELETE static inline void popParenthesesDisjunctionContext(BackTrackInfoParentheses* backTrack)
    {
        RELEASE_ASSERT(backTrack->matchAmount);
        RELEASE_ASSERT(backTrack->lastContext);
        backTrack->lastContext = backTrack->lastContext->next;
        --backTrack->matchAmount;
    }

    struct DisjunctionContext
    {
        DisjunctionContext() = default;

        NODELETE void* operator new(size_t, void* where)
        {
            return where;
        }

        static size_t allocationSize(unsigned numberOfFrames)
        {
            constexpr size_t alignment = std::max(alignof(DisjunctionContext), sizeof(uintptr_t));
            size_t rawSize = sizeof(DisjunctionContext) - sizeof(uintptr_t) + Checked<size_t>(numberOfFrames) * sizeof(uintptr_t);
            size_t roundedSize = roundUpToMultipleOf<alignment>(rawSize);
            RELEASE_ASSERT(roundedSize >= rawSize);
            return roundedSize;
        }

        int term { 0 };
        unsigned matchBegin;
        unsigned matchEnd;
#if ASSERT_ENABLED
        constexpr static uint64_t magicNumber = 0x01aabbccddeeff01;
        uint64_t m_magicNumber { magicNumber };
#endif
        uintptr_t frame[1];
    };

    DisjunctionContext* allocDisjunctionContext(ByteDisjunction* disjunction)
    {
        size_t size = DisjunctionContext::allocationSize(disjunction->m_frameSize);
        auto* newAllocatorPool = allocatorPool->ensureCapacity(size);
        if (!newAllocatorPool) [[unlikely]]
            return nullptr;
        allocatorPool = newAllocatorPool;
        return new (allocatorPool->alloc(size)) DisjunctionContext();
    }

    NODELETE void freeDisjunctionContext(DisjunctionContext* context)
    {
#if ASSERT_ENABLED
        ASSERT(context->m_magicNumber == DisjunctionContext::magicNumber);
        context->m_magicNumber = 0;
#endif
        static_assert(std::is_trivially_destructible_v<DisjunctionContext>);
        allocatorPool = allocatorPool->dealloc(context);
    }

    struct ParenthesesDisjunctionContext
    {
        ParenthesesDisjunctionContext(BytecodePattern* pattern, unsigned* output, ByteTerm& term, unsigned numDuplicateNamedGroups, BitVector& duplicateNamedGroups)
            : m_pattern(pattern)
            , m_numNestedSubpatterns(term.atom.parenthesesDisjunction->m_numSubpatterns)
            , m_duplicateNamedGroups(duplicateNamedGroups)

        {
            m_numBackupIds = m_numNestedSubpatterns * 2 + numDuplicateNamedGroups;
            unsigned firstSubpatternId = term.subpatternId();

            for (unsigned i = 0; i < (m_numNestedSubpatterns << 1); ++i) {
                subpatternAndGroupIdBackup[i] = output[(firstSubpatternId << 1) + i];
                output[(firstSubpatternId << 1) + i] = offsetNoMatch;
            }

            unsigned nameGroupIdx = 0;
            for (unsigned duplicateNamedGroupId : m_duplicateNamedGroups) {
                subpatternAndGroupIdBackup[backupOffsetForDuplicateNamedGroup(nameGroupIdx)] = output[m_pattern->offsetForDuplicateNamedGroupId(duplicateNamedGroupId)];
                output[pattern->offsetForDuplicateNamedGroupId(duplicateNamedGroupId)] = 0;
                ++nameGroupIdx;
            }

            new (getDisjunctionContext()) DisjunctionContext();
        }

        NODELETE void* operator new(size_t, void* where)
        {
            return where;
        }

        void restoreOutput(unsigned* output, unsigned firstSubpatternId)
        {
            for (unsigned i = 0; i < (m_numNestedSubpatterns << 1); ++i)
                output[(firstSubpatternId << 1) + i] = subpatternAndGroupIdBackup[i];

            unsigned nameGroupIdx = 0;
            for (unsigned duplicateNamedGroupId : m_duplicateNamedGroups) {
                output[m_pattern->offsetForDuplicateNamedGroupId(duplicateNamedGroupId)] = subpatternAndGroupIdBackup[backupOffsetForDuplicateNamedGroup(nameGroupIdx)];
                ++nameGroupIdx;
            }
        }

        DisjunctionContext* getDisjunctionContext()
        {
            return std::bit_cast<DisjunctionContext*>(std::bit_cast<uintptr_t>(this) + allocationSize(m_numBackupIds));
        }

        NODELETE unsigned backupOffsetForDuplicateNamedGroup(unsigned duplicateNamedGroup)
        {
            unsigned offset = (m_numNestedSubpatterns << 1) + duplicateNamedGroup;
            ASSERT(offset < m_numBackupIds);
            return offset;
        }

        static size_t allocationSize(unsigned numberOfSubpatterns, unsigned numDuplicateNamedGroups)
        {
            Checked<size_t> numBackupIds = (Checked<size_t>(numberOfSubpatterns) * 2U) + Checked<size_t>(numDuplicateNamedGroups);
            return allocationSize(numBackupIds.value());
        }

        static size_t allocationSize(unsigned numBackupIds)
        {
            constexpr size_t alignment = std::max(alignof(ParenthesesDisjunctionContext), sizeof(unsigned));
            size_t rawSize = sizeof(ParenthesesDisjunctionContext) + Checked<size_t>(numBackupIds) * sizeof(unsigned);
            size_t roundedSize = roundUpToMultipleOf<alignment>(rawSize);
            RELEASE_ASSERT(roundedSize >= rawSize);
            return roundedSize;
        }

        ParenthesesDisjunctionContext* next { nullptr };
        BytecodePattern* m_pattern;
        unsigned m_numNestedSubpatterns;
        size_t m_numBackupIds;
        BitVector m_duplicateNamedGroups;
#if ASSERT_ENABLED
        constexpr static uint64_t magicNumber = 0x02aabbccddeeff02;
        uint64_t m_magicNumber { magicNumber };
#endif
        unsigned subpatternAndGroupIdBackup[1];
    };

    ParenthesesDisjunctionContext* allocParenthesesDisjunctionContext(ByteDisjunction* disjunction, unsigned* output, ByteTerm& term)
    {
        BitVector duplicateNamedCaptureGroups;
        unsigned firstSubpatternId = term.subpatternId();
        unsigned numNestedSubpatterns = term.atom.parenthesesDisjunction->m_numSubpatterns;
        unsigned numDuplicateNamedGroups = 0;

        if (pattern->hasDuplicateNamedCaptureGroups()) {
            for (unsigned i = 0; i < numNestedSubpatterns; ++i) {
                unsigned subpatternId = firstSubpatternId + i;
                unsigned duplicateNamedGroup = pattern->m_duplicateNamedGroupForSubpatternId[subpatternId];
                if (duplicateNamedGroup)
                    duplicateNamedCaptureGroups.set(duplicateNamedGroup);
            }

            numDuplicateNamedGroups = duplicateNamedCaptureGroups.bitCount();
        }

        size_t size = Checked<size_t>(ParenthesesDisjunctionContext::allocationSize(numNestedSubpatterns, numDuplicateNamedGroups)) + DisjunctionContext::allocationSize(disjunction->m_frameSize);
        auto* newAllocatorPool = allocatorPool->ensureCapacity(size);
        if (!newAllocatorPool) [[unlikely]]
            return nullptr;
        allocatorPool = newAllocatorPool;
        return new (allocatorPool->alloc(size)) ParenthesesDisjunctionContext(pattern, output, term, numDuplicateNamedGroups, duplicateNamedCaptureGroups);
    }

    void freeParenthesesDisjunctionContext(ParenthesesDisjunctionContext* context)
    {
#if ASSERT_ENABLED
        ASSERT(context->m_magicNumber == ParenthesesDisjunctionContext::magicNumber);
        context->m_magicNumber = 0;
#endif
        context->~ParenthesesDisjunctionContext();
        allocatorPool = allocatorPool->dealloc(context);
    }

    class InputStream {
    public:
        InputStream(std::span<const CharType> input, unsigned start, bool decodeSurrogatePairs)
            : input(input.data())
            , pos(start)
            , length(input.size())
            , decodeSurrogatePairs(decodeSurrogatePairs)
        {
        }

        NODELETE void next()
        {
            ++pos;
        }

        NODELETE unsigned characterIndex(MatchDirection direction, unsigned negativePositionOffset)
        {
            unsigned position = positionAt(direction, negativePositionOffset);
            if (direction == Forward)
                return position;
            ASSERT(position);
            return position - 1;
        }

        NODELETE char32_t readChecked(MatchDirection direction, unsigned negativePositionOffset)
        {
            auto result = readCheckedDontAdvance(direction, negativePositionOffset);
            if (result == errorCodePoint || U_IS_BMP(result))
                return result;
            if (!checkInput(direction, 1))
                return errorCodePoint;
            return result;
        }

        NODELETE char32_t readCheckedDontAdvance(MatchDirection direction, unsigned negativePositionOffset)
        {
            return readCodePoint(direction, characterIndex(direction, negativePositionOffset));
        }

        NODELETE char32_t readSurrogatePairChecked(MatchDirection direction, unsigned negativePositionOffset)
        {
            ASSERT(decodeSurrogatePairs);
            auto result = readCheckedDontAdvance(direction, negativePositionOffset);
            return U_IS_BMP(result) ? errorCodePoint : result;
        }

        NODELETE char32_t readCodePoint(MatchDirection direction, unsigned index)
        {
            ASSERT(index < length);
            auto result = input[index];
            if (!decodeSurrogatePairs)
                return result;
            bool leadsPair = U16_IS_LEAD(result) && index + 1 < length && U16_IS_TRAIL(input[index + 1]);
            bool trailsPair = U16_IS_TRAIL(result) && index > 0 && U16_IS_LEAD(input[index - 1]);
            if (direction == Forward) {
                if (leadsPair)
                    return U16_GET_SUPPLEMENTARY(result, input[index + 1]);
                if (trailsPair)
                    return errorCodePoint;
                return result;
            }
            if (trailsPair)
                return U16_GET_SUPPLEMENTARY(input[index - 1], result);
            if (leadsPair)
                return errorCodePoint;
            return result;
        }

        NODELETE char32_t reread(unsigned from)
        {
            return readCodePoint(Forward, from);
        }

        NODELETE unsigned getPos()
        {
            return pos;
        }

        NODELETE void setPos(unsigned p)
        {
            pos = p;
        }

        NODELETE bool atEnd()
        {
            return pos == length;
        }

        NODELETE unsigned end()
        {
            return length;
        }

        NODELETE static unsigned positionAt(MatchDirection direction, unsigned position, unsigned negativePositionOffset)
        {
            return direction == Forward ? position - negativePositionOffset : position + negativePositionOffset;
        }

        NODELETE unsigned positionAt(MatchDirection direction, unsigned negativePositionOffset)
        {
            if (direction == Forward)
                RELEASE_ASSERT(pos >= negativePositionOffset);
            else
                RELEASE_ASSERT(negativePositionOffset <= length - pos);
            return positionAt(direction, pos, negativePositionOffset);
        }

        NODELETE bool checkInput(MatchDirection direction, unsigned count)
        {
            if (direction == Forward) {
                if (((pos + count) <= length) && ((pos + count) >= pos)) {
                    pos += count;
                    return true;
                }
                return false;
            }
            if (pos >= count) {
                pos -= count;
                return true;
            }
            return false;
        }

        NODELETE void uncheckInput(MatchDirection direction, unsigned count)
        {
            if (direction == Forward) {
                RELEASE_ASSERT(pos >= count);
                pos -= count;
                return;
            }
            RELEASE_ASSERT(count <= length - pos);
            pos += count;
        }

        template<MatchDirection direction>
        NODELETE ALWAYS_INLINE void uncheckCodePoint(unsigned negativePositionOffset)
        {
            uncheckInput(direction, 1);
            if (!decodeSurrogatePairs)
                return;
            if (!U_IS_BMP(readCodePoint(direction == Forward ? Backward : Forward, characterIndex(direction, negativePositionOffset))))
                uncheckInput(direction, 1);
        }

        NODELETE bool isAvailableInput(unsigned offset)
        {
            return (((pos + offset) <= length) && ((pos + offset) >= pos));
        }

        NODELETE bool isValidNegativeInputOffset(MatchDirection direction, unsigned offset)
        {
            if (direction == Forward)
                return (pos >= offset) && ((pos - offset) < length);
            return offset <= length - pos && pos + offset;
        }

        void dump(PrintStream& out) const
        {
            const unsigned maxPrintLen = 50;

            out.print(sizeof(CharType) == 1 ? "8bit" : "16bit", " len: ", length, " \"");
            unsigned printLen = std::min(length, maxPrintLen);
            for (unsigned i = 0; i < printLen; ++i)
                out.print(CharacterDump(input[i]));
            if (length > maxPrintLen)
                out.print("...");
            out.print("\"");
        }

    private:
        const CharType* input;
        unsigned pos;
        unsigned length;
        bool decodeSurrogatePairs;
    };

    bool testCharacterClass(const CharacterClass* characterClass, char32_t ch)
    {
        auto linearSearchMatches = [ch](const Vector<char32_t>& matches) {
            for (unsigned i = 0; i < matches.size(); ++i) {
                if (ch == matches[i])
                    return true;
            }

            return false;
        };

        auto binarySearchMatches = [ch](const Vector<char32_t>& matches) {
            size_t low = 0;
            size_t high = matches.size() - 1;

            while (low <= high) {
                size_t mid = std::midpoint(low, high);
                int diff = ch - matches[mid];
                if (!diff)
                    return true;

                if (diff < 0) {
                    if (mid == low)
                        return false;
                    high = mid - 1;
                } else
                    low = mid + 1;
            }
            return false;
        };

        auto linearSearchRanges = [ch](const Vector<CharacterRange>& ranges) {
            for (unsigned i = 0; i < ranges.size(); ++i) {
                if ((ch >= ranges[i].begin) && (ch <= ranges[i].end))
                    return true;
            }

            return false;
        };

        auto binarySearchRanges = [ch](const Vector<CharacterRange>& ranges) {
            size_t low = 0;
            size_t high = ranges.size() - 1;

            while (low <= high) {
                size_t mid = std::midpoint(low, high);
                int rangeBeginDiff = ch - ranges[mid].begin;
                if (rangeBeginDiff >= 0 && ch <= ranges[mid].end)
                    return true;

                if (rangeBeginDiff < 0) {
                    if (mid == low)
                        return false;
                    high = mid - 1;
                } else
                    low = mid + 1;
            }
            return false;
        };

        if (characterClass->m_anyCharacter)
            return true;

        if (characterClass->m_table && ch < CharacterClass::tableSize)
            return static_cast<bool>(characterClass->m_table[ch]);

        if (characterClass->m_latin1Table && isLatin1(ch))
            return static_cast<bool>(characterClass->m_latin1Table->data[ch]);

        const size_t thresholdForBinarySearch = 6;

        if (!isLatin1(ch)) {
            if (characterClass->m_matches32.size()) {
                if (characterClass->m_matches32.size() > thresholdForBinarySearch) {
                    if (binarySearchMatches(characterClass->m_matches32))
                        return true;
                } else if (linearSearchMatches(characterClass->m_matches32))
                    return true;
            }

            if (characterClass->m_ranges32.size()) {
                if (characterClass->m_ranges32.size() > thresholdForBinarySearch) {
                    if (binarySearchRanges(characterClass->m_ranges32))
                        return true;
                } else if (linearSearchRanges(characterClass->m_ranges32))
                    return true;
            }
        } else {
            if (characterClass->m_matches8.size()) {
                if (characterClass->m_matches8.size() > thresholdForBinarySearch) {
                    if (binarySearchMatches(characterClass->m_matches8))
                        return true;
                } else if (linearSearchMatches(characterClass->m_matches8))
                    return true;
            }

            if (characterClass->m_ranges8.size()) {
                if (characterClass->m_ranges8.size() > thresholdForBinarySearch) {
                    if (binarySearchRanges(characterClass->m_ranges8))
                        return true;
                } else if (linearSearchRanges(characterClass->m_ranges8))
                    return true;
            }
        }

        return false;
    }

    template<MatchDirection direction>
    NODELETE ALWAYS_INLINE bool checkCharacter(ByteTerm& term, unsigned negativeInputOffset)
    {
        ASSERT(term.isCharacterType());
        return term.atom.patternCharacter == input.readChecked(direction, negativeInputOffset);
    }

    template<MatchDirection direction>
    NODELETE ALWAYS_INLINE bool checkSurrogatePair(ByteTerm& term, unsigned negativeInputOffset)
    {
        ASSERT(term.isCharacterType());
        return term.atom.patternCharacter == input.readSurrogatePairChecked(direction, negativeInputOffset);
    }

    template<MatchDirection direction>
    NODELETE ALWAYS_INLINE bool checkCasedCharacter(ByteTerm& term, unsigned negativeInputOffset)
    {
        ASSERT(term.isCasedCharacterType());
        char32_t ch = input.readChecked(direction, negativeInputOffset);
        return (term.atom.casedCharacter.lo == ch) || (term.atom.casedCharacter.hi == ch);
    }

    template<MatchDirection direction>
    bool checkCharacterClass(ByteTerm& term, unsigned negativeInputOffset)
    {
        ASSERT(term.isCharacterClass());

        auto inputChar = input.readChecked(direction, negativeInputOffset);
        if (inputChar == errorCodePoint)
            return false;

        bool match = testCharacterClass(term.atom.characterClass, inputChar);
        return term.invert() ? !match : match;
    }
    
    template<MatchDirection direction>
    bool checkCharacterClassDontAdvanceInputForNonBMP(ByteTerm& term, unsigned negativeInputOffset)
    {
        ASSERT(term.isCharacterClass());
        const CharacterClass* characterClass = term.atom.characterClass;

        auto readCharacter = characterClass->hasOnlyNonBMPCharacters() ? input.readSurrogatePairChecked(direction, negativeInputOffset) : input.readChecked(direction, negativeInputOffset);

        if (readCharacter == errorCodePoint)
            return false;

        return testCharacterClass(characterClass, readCharacter);
    }

    template<MatchDirection direction>
    NODELETE bool tryConsumeBackReference(int matchBegin, int matchEnd, ByteTerm& term)
    {
        unsigned matchSize = (unsigned)(matchEnd - matchBegin);

        if (!input.checkInput(direction, matchSize))
            return false;

        for (unsigned i = 0; i < matchSize; ++i) {
            unsigned negativeInputOffset = term.inputPosition + matchSize - i;
            char32_t oldCh = input.readCodePoint(direction, direction == Forward ? matchBegin + i : matchEnd - 1 - i);
            char32_t ch;
            if (!U_IS_BMP(oldCh)) {
                ch = input.readSurrogatePairChecked(direction, negativeInputOffset);
                ++i;
            } else
                ch = input.readCheckedDontAdvance(direction, negativeInputOffset);

            if (oldCh != errorCodePoint && ch != errorCodePoint) {
                if (oldCh == ch)
                    continue;

                if (term.ignoreCase()) {
                    // See ES 6.0, 21.2.2.8.2 for the definition of Canonicalize(). For non-Unicode
                    // patterns, Unicode values are never allowed to match against ASCII ones.
                    // For Unicode, we need to check all canonical equivalents of a character.
                    if (isEitherUnicodeCompilation()) {
                        if (areUnicodeCanonicallyEquivalent(oldCh, ch))
                            continue;
                    } else if (isASCII(oldCh) || isASCII(ch)) {
                        if (toASCIIUpper(oldCh) == toASCIIUpper(ch))
                            continue;
                    } else {
                        ASSERT(U_IS_BMP(oldCh) && U_IS_BMP(ch));
                        if (areUCS2CanonicallyEquivalent(static_cast<char16_t>(oldCh), static_cast<char16_t>(ch)))
                            continue;
                    }
                }
            }

            input.uncheckInput(direction, matchSize);
            return false;
        }

        return true;
    }

    bool matchAssertionBOL(ByteTerm& term)
    {
        unsigned position = input.positionAt(term.matchDirection(), term.inputPosition);
        return !position || (term.multiline() && testCharacterClass(pattern->newlineCharacterClass, input.readCodePoint(Backward, position - 1)));
    }

    bool matchAssertionEOL(ByteTerm& term)
    {
        unsigned position = input.positionAt(term.matchDirection(), term.inputPosition);
        return position == input.end() || (term.multiline() && testCharacterClass(pattern->newlineCharacterClass, input.readCodePoint(Forward, position)));
    }

    bool matchAssertionBOI(ByteTerm& term)
    {
        return !input.positionAt(term.matchDirection(), term.inputPosition);
    }

    bool matchAssertionEOI(ByteTerm& term)
    {
        unsigned assertionPos = input.positionAt(term.matchDirection(), term.inputPosition);
        unsigned inputLength = input.end();

        // \z: succeed at EOI
        if (!term.m_withOptionalLineTerminator)
            return assertionPos == inputLength;

        // \Z: succeed at EOI, or at a line terminator immediately before EOI.
        if (assertionPos == inputLength)
            return true;

        char32_t ch = input.readCodePoint(Forward, assertionPos);

        if (!testCharacterClass(pattern->newlineCharacterClass, ch))
            return false;

        if (ch != '\r')
            return assertionPos + 1 == inputLength;

        if (assertionPos + 1 == inputLength)
            return true; // \r alone at EOI

        if (assertionPos + 2 != inputLength)
            return false;

        // Check for \r\n: read the char at assertionPos + 1.
        return input.reread(assertionPos + 1) == '\n';
    }

    bool matchAssertionWordBoundary(ByteTerm& term)
    {
        unsigned position = input.positionAt(term.matchDirection(), term.inputPosition);
        auto boundaryCharacterClass = term.ignoreCase() ? pattern->ignoreCaseWordcharCharacterClass : pattern->wordcharCharacterClass;

        bool prevIsWordchar = position && testCharacterClass(boundaryCharacterClass, input.readCodePoint(Backward, position - 1));
        bool readIsWordchar = position != input.end() && testCharacterClass(boundaryCharacterClass, input.readCodePoint(Forward, position));

        bool wordBoundary = prevIsWordchar != readIsWordchar;
        return term.invert() ? !wordBoundary : wordBoundary;
    }

    template<typename Check>
    ALWAYS_INLINE bool matchFixedCount(ByteTerm& term, Check check)
    {
        unsigned position = input.getPos(); // May need to back out reading a surrogate pair.
        for (unsigned matchAmount = 0; matchAmount < term.atom.quantityMaxCount; ++matchAmount) {
            if (!check(matchAmount)) {
                input.setPos(position);
                return false;
            }
        }
        return true;
    }

    template<MatchDirection direction, typename BackTrackInfo, typename Check>
    ALWAYS_INLINE void matchGreedy(ByteTerm& term, BackTrackInfo* backTrack, Check check)
    {
        unsigned position = input.getPos(); // May need to back out reading a surrogate pair.
        unsigned matchAmount = 0;
        while ((matchAmount < term.atom.quantityMaxCount) && input.checkInput(direction, 1)) {
            if (!check(term.inputPosition + 1)) {
                input.setPos(position);
                break;
            }
            ++matchAmount;
            position = input.getPos();
        }
        backTrack->matchAmount = matchAmount;
    }

    template<MatchDirection direction, typename BackTrackInfo, typename Check>
    ALWAYS_INLINE bool backtrackNonGreedy(ByteTerm& term, BackTrackInfo* backTrack, Check check)
    {
        if ((backTrack->matchAmount < term.atom.quantityMaxCount) && input.checkInput(direction, 1)) {
            ++backTrack->matchAmount;
            if (check(term.inputPosition + 1))
                return true;
        }
        input.setPos(backTrack->begin);
        return false;
    }

    template<MatchDirection direction>
    ALWAYS_INLINE bool backtrackPatternCharacter(ByteTerm& term, DisjunctionContext* context)
    {
        ASSERT(term.matchDirection() == direction);
        BackTrackInfoPatternCharacter* backTrack = reinterpret_cast<BackTrackInfoPatternCharacter*>(context->frame + term.frameLocation);

        switch (term.atom.quantityType) {
        case QuantifierType::FixedCount:
            break;

        case QuantifierType::Greedy:
            if (backTrack->matchAmount) {
                --backTrack->matchAmount;
                input.uncheckInput(direction, U16_LENGTH(term.atom.patternCharacter));
                return true;
            }
            break;

        case QuantifierType::NonGreedy:
            return backtrackNonGreedy<direction>(term, backTrack, [&](unsigned offset) {
                return checkCharacter<direction>(term, offset);
            });
        }

        return false;
    }

    template<MatchDirection direction>
    ALWAYS_INLINE bool backtrackPatternCasedCharacter(ByteTerm& term, DisjunctionContext* context)
    {
        ASSERT(term.matchDirection() == direction);
        BackTrackInfoPatternCharacter* backTrack = reinterpret_cast<BackTrackInfoPatternCharacter*>(context->frame + term.frameLocation);

        switch (term.atom.quantityType) {
        case QuantifierType::FixedCount:
            break;

        case QuantifierType::Greedy:
            if (backTrack->matchAmount) {
                --backTrack->matchAmount;
                input.uncheckInput(direction, 1);
                return true;
            }
            break;

        case QuantifierType::NonGreedy:
            return backtrackNonGreedy<direction>(term, backTrack, [&](unsigned offset) {
                return checkCasedCharacter<direction>(term, offset);
            });
        }

        return false;
    }

    template<MatchDirection direction>
    ALWAYS_INLINE bool matchCharacterClass(ByteTerm& term, DisjunctionContext* context)
    {
        ASSERT(term.isCharacterClass());
        ASSERT(term.matchDirection() == direction);
        BackTrackInfoCharacterClass* backTrack = reinterpret_cast<BackTrackInfoCharacterClass*>(context->frame + term.frameLocation);

        switch (term.atom.quantityType) {
        case QuantifierType::FixedCount: {
            if (!isEitherUnicodeCompilation()) {
                for (unsigned matchAmount = 0; matchAmount < term.atom.quantityMaxCount; ++matchAmount) {
                    if (!checkCharacterClass<direction>(term, term.inputPosition - matchAmount))
                        return false;
                }
                return true;
            }

            backTrack->begin = input.getPos();
            if (term.invert()) {
                return matchFixedCount(term, [&](unsigned matchAmount) {
                    return checkCharacterClass<direction>(term, term.inputPosition - matchAmount);
                });
            }
            unsigned matchWidth = term.atom.characterClass->hasOnlyNonBMPCharacters() ? 2 : 1;
            return matchFixedCount(term, [&](unsigned matchAmount) {
                return checkCharacterClassDontAdvanceInputForNonBMP<direction>(term, term.inputPosition - matchAmount * matchWidth);
            });
        }

        case QuantifierType::Greedy:
            matchGreedy<direction>(term, backTrack, [&](unsigned offset) {
                return checkCharacterClass<direction>(term, offset);
            });
            return true;

        case QuantifierType::NonGreedy:
            backTrack->begin = input.getPos();
            backTrack->matchAmount = 0;
            return true;
        }

        RELEASE_ASSERT_NOT_REACHED();
        return false;
    }

    template<MatchDirection direction>
    ALWAYS_INLINE bool backtrackCharacterClass(ByteTerm& term, DisjunctionContext* context)
    {
        ASSERT(term.isCharacterClass());
        ASSERT(term.matchDirection() == direction);
        BackTrackInfoCharacterClass* backTrack = reinterpret_cast<BackTrackInfoCharacterClass*>(context->frame + term.frameLocation);

        switch (term.atom.quantityType) {
        case QuantifierType::FixedCount:
            if (isEitherUnicodeCompilation())
                input.setPos(backTrack->begin);
            break;

        case QuantifierType::Greedy:
            if (backTrack->matchAmount) {
                --backTrack->matchAmount;
                input.template uncheckCodePoint<direction>(term.inputPosition);
                return true;
            }
            break;

        case QuantifierType::NonGreedy:
            return backtrackNonGreedy<direction>(term, backTrack, [&](unsigned offset) {
                return checkCharacterClass<direction>(term, offset);
            });
        }

        return false;
    }

    template<MatchDirection direction>
    bool matchBackReference(ByteTerm& term, DisjunctionContext* context)
    {
        ASSERT(term.isBackReference());
        ASSERT(term.matchDirection() == direction);
        BackTrackInfoBackReference* backTrack = reinterpret_cast<BackTrackInfoBackReference*>(context->frame + term.frameLocation);

        // Initialize backtracking info first before we check for possible null matches.
        switch (term.atom.quantityType) {
        case QuantifierType::NonGreedy:
            backTrack->matchAmount = 0;
            [[fallthrough]];

        case QuantifierType::FixedCount:
            backTrack->begin = input.getPos();
            break;

        case QuantifierType::Greedy:
            backTrack->matchAmount = 0;
            break;
        }

        unsigned subpatternId;

        if (auto duplicateNamedGroupId = term.duplicateNamedGroupId()) {
            subpatternId = output[pattern->offsetForDuplicateNamedGroupId(duplicateNamedGroupId)];
            if (subpatternId < 1) {
                // If we don't have a subpattern that matched, then the string to match is empty.
                return true;
            }
        } else
            subpatternId = term.subpatternId();

        unsigned matchBegin = output[(subpatternId << 1)];
        unsigned matchEnd = output[(subpatternId << 1) + 1];

        // If the end position of the referenced match hasn't set yet then the backreference in the same parentheses where it references to that.
        // In this case the result of match is empty string like when it references to a parentheses with zero-width match.
        // Eg.: /(a\1)/
        if (matchEnd == offsetNoMatch)
            return true;

        if (matchBegin == offsetNoMatch)
            return true;

        ASSERT(matchBegin <= matchEnd);

        if (matchBegin == matchEnd)
            return true;

        switch (term.atom.quantityType) {
        case QuantifierType::FixedCount: {
            for (unsigned matchAmount = 0; matchAmount < term.atom.quantityMaxCount; ++matchAmount) {
                if (!tryConsumeBackReference<direction>(matchBegin, matchEnd, term)) {
                    input.setPos(backTrack->begin);
                    return false;
                }
            }
            return true;
        }

        case QuantifierType::Greedy: {
            unsigned matchAmount = 0;
            while ((matchAmount < term.atom.quantityMaxCount) && tryConsumeBackReference<direction>(matchBegin, matchEnd, term))
                ++matchAmount;
            backTrack->matchAmount = matchAmount;
            return true;
        }

        case QuantifierType::NonGreedy:
            return true;
        }

        RELEASE_ASSERT_NOT_REACHED();
        return false;
    }

    template<MatchDirection direction>
    NODELETE bool backtrackBackReference(ByteTerm& term, DisjunctionContext* context)
    {
        ASSERT(term.isBackReference());
        ASSERT(term.matchDirection() == direction);
        BackTrackInfoBackReference* backTrack = reinterpret_cast<BackTrackInfoBackReference*>(context->frame + term.frameLocation);

        unsigned subpatternId;

        if (auto duplicateNamedGroupId = term.duplicateNamedGroupId()) {
            subpatternId = output[pattern->offsetForDuplicateNamedGroupId(duplicateNamedGroupId)];
            if (subpatternId < 1) {
                // If we don't have a subpattern that matched, then the string to match is empty.
                return false;
            }
        } else
            subpatternId = term.subpatternId();

        unsigned matchBegin = output[(subpatternId << 1)];
        unsigned matchEnd = output[(subpatternId << 1) + 1];

        if (matchBegin == offsetNoMatch || matchEnd == offsetNoMatch)
            return false;

        ASSERT(matchBegin <= matchEnd);

        if (matchBegin == matchEnd)
            return false;

        switch (term.atom.quantityType) {
        case QuantifierType::FixedCount:
            // for quantityMaxCount == 1, could rewind.
            input.setPos(backTrack->begin);
            break;

        case QuantifierType::Greedy:
            if (backTrack->matchAmount) {
                --backTrack->matchAmount;
                input.uncheckInput(direction, matchEnd - matchBegin);
                return true;
            }
            break;

        case QuantifierType::NonGreedy:
            if ((backTrack->matchAmount < term.atom.quantityMaxCount) && tryConsumeBackReference<direction>(matchBegin, matchEnd, term)) {
                ++backTrack->matchAmount;
                return true;
            }
            input.setPos(backTrack->begin);
            break;
        }

        return false;
    }

    template<MatchDirection direction>
    ALWAYS_INLINE bool matchPatternCharacterFixed(ByteTerm& term)
    {
        ASSERT(term.matchDirection() == direction);
        if (isEitherUnicodeCompilation() && !U_IS_BMP(term.atom.patternCharacter)) {
            return matchFixedCount(term, [&](unsigned matchAmount) {
                return checkSurrogatePair<direction>(term, term.inputPosition - 2 * matchAmount);
            });
        }
        return matchFixedCount(term, [&](unsigned matchAmount) {
            return checkCharacter<direction>(term, term.inputPosition - matchAmount);
        });
    }

    template<MatchDirection direction>
    ALWAYS_INLINE void matchPatternCharacterGreedy(ByteTerm& term, DisjunctionContext* context)
    {
        ASSERT(term.matchDirection() == direction);
        BackTrackInfoPatternCharacter* backTrack = reinterpret_cast<BackTrackInfoPatternCharacter*>(context->frame + term.frameLocation);
        matchGreedy<direction>(term, backTrack, [&](unsigned offset) {
            return checkCharacter<direction>(term, offset);
        });
    }

    template<MatchDirection direction>
    ALWAYS_INLINE bool matchPatternCasedCharacterFixed(ByteTerm& term)
    {
        ASSERT(term.matchDirection() == direction);
        // Case insensitive matching of unicode characters is handled as Type::CharacterClass.
        ASSERT(!isEitherUnicodeCompilation() || U_IS_BMP(term.atom.patternCharacter));
        return matchFixedCount(term, [&](unsigned matchAmount) {
            return checkCasedCharacter<direction>(term, term.inputPosition - matchAmount);
        });
    }

    template<MatchDirection direction>
    ALWAYS_INLINE void matchPatternCasedCharacterGreedy(ByteTerm& term, DisjunctionContext* context)
    {
        ASSERT(term.matchDirection() == direction);
        // Case insensitive matching of unicode characters is handled as Type::CharacterClass.
        ASSERT(!isEitherUnicodeCompilation() || U_IS_BMP(term.atom.patternCharacter));
        BackTrackInfoPatternCharacter* backTrack = reinterpret_cast<BackTrackInfoPatternCharacter*>(context->frame + term.frameLocation);
        matchGreedy<direction>(term, backTrack, [&](unsigned offset) {
            return checkCasedCharacter<direction>(term, offset);
        });
    }

    void recordParenthesesMatch(ByteTerm& term, ParenthesesDisjunctionContext* context)
    {
        if (term.capture()) {
            unsigned subpatternId = term.subpatternId();
            // For Backward matches, the captured indexes are recorded end then start.
            output[(subpatternId << 1) + term.matchDirection()] = InputStream::positionAt(term.matchDirection(), context->getDisjunctionContext()->matchBegin, term.inputPosition);
            output[(subpatternId << 1) + 1 - term.matchDirection()] = InputStream::positionAt(term.matchDirection(), context->getDisjunctionContext()->matchEnd, term.inputPosition);

            if (term.duplicateNamedGroupId()) {
                // Record which of the duplicate named subpatterns matched.
                output[pattern->offsetForDuplicateNamedGroupId(term.duplicateNamedGroupId())] = subpatternId;
            }
        }
    }
    void resetMatches(ByteTerm& term, ParenthesesDisjunctionContext* context)
    {
        unsigned firstSubpatternId = term.subpatternId();
        context->restoreOutput(output, firstSubpatternId);
    }

    JSRegExpResult parenthesesDoBacktrack(ByteTerm& term, BackTrackInfoParentheses* backTrack)
    {
        while (backTrack->matchAmount) {
            ParenthesesDisjunctionContext* context = backTrack->lastContext;

            JSRegExpResult result = matchDisjunction(term.atom.parenthesesDisjunction, context->getDisjunctionContext(), /* btrack= */ true);
            if (result == JSRegExpResult::Match)
                return JSRegExpResult::Match;

            resetMatches(term, context);
            popParenthesesDisjunctionContext(backTrack);
            freeParenthesesDisjunctionContext(context);

            if (result != JSRegExpResult::NoMatch)
                return result;
        }

        return JSRegExpResult::NoMatch;
    }

    NODELETE bool matchParenthesesOnceBegin(ByteTerm& term, DisjunctionContext* context)
    {
        ASSERT(term.type == ByteTerm::Type::ParenthesesSubpatternOnceBegin);
        ASSERT(term.atom.quantityMaxCount == 1);

        BackTrackInfoParenthesesOnce* backTrack = reinterpret_cast<BackTrackInfoParenthesesOnce*>(context->frame + term.frameLocation);

        switch (term.atom.quantityType) {
        case QuantifierType::Greedy: {
            // set this speculatively; if we get to the parens end this will be true.
            backTrack->begin = input.getPos();
            break;
        }
        case QuantifierType::NonGreedy: {
            backTrack->begin = notFound;
            context->term += term.atom.parenthesesWidth;
            return true;
        }
        case QuantifierType::FixedCount:
            break;
        }

        if (term.capture()) {
            unsigned subpatternId = term.subpatternId();
            // For Backward matches, the captured indexes are recorded end then start.
            output[(subpatternId << 1) + term.matchDirection()] = input.positionAt(term.matchDirection(), term.inputPosition);
        }

        return true;
    }

    NODELETE bool matchParenthesesOnceEnd(ByteTerm& term, DisjunctionContext* context)
    {
        ASSERT(term.type == ByteTerm::Type::ParenthesesSubpatternOnceEnd);
        ASSERT(term.atom.quantityMaxCount == 1);

        if (term.capture()) {
            unsigned subpatternId = term.subpatternId();
            // For Backward matches, the captured indexes are recorded end then start.
            output[(subpatternId << 1) + 1 - term.matchDirection()] = input.positionAt(term.matchDirection(), term.inputPosition);

            if (term.duplicateNamedGroupId()) {
                // Record which of the duplicate named subpatterns matched.
                output[pattern->offsetForDuplicateNamedGroupId(term.duplicateNamedGroupId())] = subpatternId;
            }
        }

        if (term.atom.quantityType == QuantifierType::FixedCount)
            return true;

        BackTrackInfoParenthesesOnce* backTrack = reinterpret_cast<BackTrackInfoParenthesesOnce*>(context->frame + term.frameLocation);
        return backTrack->begin != input.getPos();
    }

    bool backtrackParenthesesOnceBegin(ByteTerm& term, DisjunctionContext* context)
    {
        ASSERT(term.type == ByteTerm::Type::ParenthesesSubpatternOnceBegin);
        ASSERT(term.atom.quantityMaxCount == 1);

        BackTrackInfoParenthesesOnce* backTrack = reinterpret_cast<BackTrackInfoParenthesesOnce*>(context->frame + term.frameLocation);

        if (term.capture()) {
            unsigned subpatternId = term.subpatternId();
            output[(subpatternId << 1)] = offsetNoMatch;
            output[(subpatternId << 1) + 1] = offsetNoMatch;

            if (term.duplicateNamedGroupId()) {
                // Clear matching subpatternId.
                output[pattern->offsetForDuplicateNamedGroupId(term.duplicateNamedGroupId())] = 0;
            }
        }

        switch (term.atom.quantityType) {
        case QuantifierType::Greedy:
            // if we backtrack to this point, there is another chance - try matching nothing.
            ASSERT(backTrack->begin != notFound);
            backTrack->begin = notFound;
            context->term += term.atom.parenthesesWidth;
            return true;
        case QuantifierType::NonGreedy:
            ASSERT(backTrack->begin != notFound);
            [[fallthrough]];
        case QuantifierType::FixedCount:
            break;
        }

        return false;
    }

    bool backtrackParenthesesOnceEnd(ByteTerm& term, DisjunctionContext* context)
    {
        ASSERT(term.type == ByteTerm::Type::ParenthesesSubpatternOnceEnd);
        ASSERT(term.atom.quantityMaxCount == 1);

        BackTrackInfoParenthesesOnce* backTrack = reinterpret_cast<BackTrackInfoParenthesesOnce*>(context->frame + term.frameLocation);

        switch (term.atom.quantityType) {
        case QuantifierType::Greedy:
            if (backTrack->begin == notFound) {
                context->term -= term.atom.parenthesesWidth;
                return false;
            }
            [[fallthrough]];
        case QuantifierType::NonGreedy:
            if (backTrack->begin == notFound) {
                backTrack->begin = input.getPos();
                if (term.capture()) {
                    // Technically this access to inputPosition should be accessing the begin term's
                    // inputPosition, but for repeats other than fixed these values should be
                    // the same anyway! (We don't pre-check for greedy or non-greedy matches.)
                    ASSERT((&term - term.atom.parenthesesWidth)->type == ByteTerm::Type::ParenthesesSubpatternOnceBegin);
                    ASSERT((&term - term.atom.parenthesesWidth)->inputPosition == term.inputPosition);
                    unsigned subpatternId = term.subpatternId();
                    // For Backward matches, the captured indexes are recorded end then start.
                    output[(subpatternId << 1) + term.matchDirection()] = input.positionAt(term.matchDirection(), term.inputPosition);
                }
                context->term -= term.atom.parenthesesWidth;
                return true;
            }
            [[fallthrough]];
        case QuantifierType::FixedCount:
            break;
        }

        return false;
    }

    NODELETE bool matchParenthesesTerminalBegin(ByteTerm& term, DisjunctionContext* context)
    {
        ASSERT(term.type == ByteTerm::Type::ParenthesesSubpatternTerminalBegin);
        ASSERT(term.atom.quantityType == QuantifierType::Greedy);
        ASSERT(!term.atom.quantityMinCount || term.atom.quantityMinCount == 1);
        ASSERT(term.atom.quantityMaxCount == quantifyInfinite);
        ASSERT(!term.capture());

        BackTrackInfoParenthesesTerminal* backTrack = reinterpret_cast<BackTrackInfoParenthesesTerminal*>(context->frame + term.frameLocation);
        backTrack->begin = input.getPos();
        backTrack->entryPosition = input.getPos();
        return true;
    }

    NODELETE bool matchParenthesesTerminalEnd(ByteTerm& term, DisjunctionContext* context)
    {
        ASSERT(term.type == ByteTerm::Type::ParenthesesSubpatternTerminalEnd);
        ASSERT(!term.atom.quantityMinCount || term.atom.quantityMinCount == 1);

        BackTrackInfoParenthesesTerminal* backTrack = reinterpret_cast<BackTrackInfoParenthesesTerminal*>(context->frame + term.frameLocation);
        if (backTrack->begin == input.getPos()) {
            // An empty iteration cannot be repeated, so it is only ever acceptable as the single
            // iteration a minimum of one demands, and only before anything has been consumed.
            // Clearing entryPosition both records that the minimum is now met and rejects any
            // further empty iteration.
            if (!term.atom.quantityMinCount || backTrack->entryPosition != input.getPos())
                return false;
            backTrack->entryPosition = notFound;
        }

        backTrack->begin = input.getPos();

        // Successful match! Okay, what's next? - loop around and try to match more!
        // Loop back to the body's first term rather than to ParenthesesSubpatternTerminalBegin,
        // whose stores initialize the whole group and must not run again per iteration.
        context->term -= term.atom.parenthesesWidth;
        return true;
    }

    NODELETE bool backtrackParenthesesTerminalBegin(ByteTerm& term, DisjunctionContext* context)
    {
        ASSERT(term.type == ByteTerm::Type::ParenthesesSubpatternTerminalBegin);
        ASSERT(term.atom.quantityType == QuantifierType::Greedy);
        ASSERT(!term.atom.quantityMinCount || term.atom.quantityMinCount == 1);
        ASSERT(term.atom.quantityMaxCount == quantifyInfinite);
        ASSERT(!term.capture());

        // If we backtrack to this point, we have failed to match this iteration of the parens.
        // Nothing follows a terminal group, so an already satisfied minimum makes that failure an
        // acceptable end of the match; an unsatisfied one fails the match.
        if (term.atom.quantityMinCount) {
            BackTrackInfoParenthesesTerminal* backTrack = reinterpret_cast<BackTrackInfoParenthesesTerminal*>(context->frame + term.frameLocation);
            if (backTrack->entryPosition == input.getPos())
                return false;
        }

        context->term += term.atom.parenthesesWidth;
        return true;
    }

    NODELETE bool backtrackParenthesesTerminalEnd(ByteTerm&, DisjunctionContext*)
    {
        // 'Terminal' parentheses are at the end of the regex, and as such a match past end
        // should always be returned as a successful match - we should never backtrack to here.
        RELEASE_ASSERT_NOT_REACHED();
        return false;
    }

    NODELETE bool matchParentheticalAssertionBegin(ByteTerm& term, DisjunctionContext* context)
    {
        ASSERT(term.type == ByteTerm::Type::ParentheticalAssertionBegin);
        ASSERT(term.atom.quantityMaxCount == 1);

        BackTrackInfoParentheticalAssertion* backTrack = reinterpret_cast<BackTrackInfoParentheticalAssertion*>(context->frame + term.frameLocation);

        backTrack->begin = input.getPos();
        input.setPos(input.positionAt(term.parentMatchDirection(), term.inputPosition));

        return true;
    }

    NODELETE bool matchParentheticalAssertionEnd(ByteTerm& term, DisjunctionContext* context)
    {
        ASSERT(term.type == ByteTerm::Type::ParentheticalAssertionEnd);
        ASSERT(term.atom.quantityMaxCount == 1);

        BackTrackInfoParentheticalAssertion* backTrack = reinterpret_cast<BackTrackInfoParentheticalAssertion*>(context->frame + term.frameLocation);

        input.setPos(backTrack->begin);

        // We've reached the end of the parens; if they are inverted, this is failure.
        if (term.invert()) {
            if (term.containsAnyCaptures()) {
                for (unsigned subpattern = term.subpatternId(); subpattern <= term.lastSubpatternId(); subpattern++) {
                    output[subpattern << 1] = offsetNoMatch;
                    output[(subpattern << 1) + 1] = offsetNoMatch;
                }
            }
            context->term -= term.atom.parenthesesWidth;
            return false;
        }

        return true;
    }

    NODELETE bool backtrackParentheticalAssertionBegin(ByteTerm& term, DisjunctionContext* context)
    {
        ASSERT(term.type == ByteTerm::Type::ParentheticalAssertionBegin);
        ASSERT(term.atom.quantityMaxCount == 1);

        BackTrackInfoParentheticalAssertion* backTrack = reinterpret_cast<BackTrackInfoParentheticalAssertion*>(context->frame + term.frameLocation);
        input.setPos(backTrack->begin);

        // We've failed to match parens; if they are inverted, this is win!
        if (term.invert()) {
            context->term += term.atom.parenthesesWidth;
            return true;
        }

        return false;
    }

    NODELETE bool backtrackParentheticalAssertionEnd(ByteTerm& term, DisjunctionContext* context)
    {
        ASSERT(term.type == ByteTerm::Type::ParentheticalAssertionEnd);
        ASSERT(term.atom.quantityMaxCount == 1);

        BackTrackInfoParentheticalAssertion* backTrack = reinterpret_cast<BackTrackInfoParentheticalAssertion*>(context->frame + term.frameLocation);

        input.setPos(backTrack->begin);

        if (term.containsAnyCaptures()) {
            for (unsigned subpattern = term.subpatternId(); subpattern <= term.lastSubpatternId(); subpattern++) {
                output[subpattern << 1] = offsetNoMatch;
                output[(subpattern << 1) + 1] = offsetNoMatch;
            }
        }

        context->term -= term.atom.parenthesesWidth;
        return false;
    }

    JSRegExpResult matchParentheses(ByteTerm& term, DisjunctionContext* context)
    {
        ASSERT(term.type == ByteTerm::Type::ParenthesesSubpattern);

        BackTrackInfoParentheses* backTrack = reinterpret_cast<BackTrackInfoParentheses*>(context->frame + term.frameLocation);
        ByteDisjunction* disjunctionBody = term.atom.parenthesesDisjunction;

        backTrack->begin = input.getPos();
        backTrack->matchAmount = 0;
        backTrack->lastContext = nullptr;

        ASSERT(term.atom.quantityType != QuantifierType::FixedCount || term.atom.quantityMinCount == term.atom.quantityMaxCount);

        unsigned minimumMatchCount = term.atom.quantityMinCount;

        // Handle fixed matches and the minimum part of a variable length match.
        if (minimumMatchCount) {
            // Match the mandatory iterations, backtracking earlier ones as needed.
            JSRegExpResult result = refillParenthesesContextsToMinCount(term, backTrack, disjunctionBody);
            if (result != JSRegExpResult::Match)
                return result;

            ParenthesesDisjunctionContext* context = backTrack->lastContext;
            recordParenthesesMatch(term, context);
        }

        switch (term.atom.quantityType) {
        case QuantifierType::FixedCount: {
            ASSERT(backTrack->matchAmount == term.atom.quantityMaxCount);
            return JSRegExpResult::Match;
        }

        case QuantifierType::Greedy: {
            JSRegExpResult result = extendParenthesesContextsToMaxCount(term, backTrack, disjunctionBody);
            if (result != JSRegExpResult::Match)
                return result;

            if (backTrack->matchAmount) {
                ParenthesesDisjunctionContext* context = backTrack->lastContext;
                recordParenthesesMatch(term, context);
            }
            return JSRegExpResult::Match;
        }

        case QuantifierType::NonGreedy:
            return JSRegExpResult::Match;
        }

        RELEASE_ASSERT_NOT_REACHED();
        return JSRegExpResult::ErrorNoMatch;
    }

    // Rules for backtracking differ depending on whether this is greedy or non-greedy.
    //
    // Greedy matches never should try just adding more - you should already have done
    // the 'more' cases.  Always backtrack, at least a leetle bit.  However cases where
    // you backtrack an item off the list needs checking, since we'll never have matched
    // the one less case.  Tracking forwards, still add as much as possible.
    //
    // Non-greedy, we've already done the one less case, so don't match on popping.
    // We haven't done the one more case, so always try to add that.
    //
    JSRegExpResult backtrackParentheses(ByteTerm& term, DisjunctionContext* context)
    {
        ASSERT(term.type == ByteTerm::Type::ParenthesesSubpattern);

        BackTrackInfoParentheses* backTrack = reinterpret_cast<BackTrackInfoParentheses*>(context->frame + term.frameLocation);
        ByteDisjunction* disjunctionBody = term.atom.parenthesesDisjunction;

        switch (term.atom.quantityType) {
        case QuantifierType::FixedCount: {
            ASSERT(backTrack->matchAmount == term.atom.quantityMaxCount);
            ASSERT(term.atom.quantityMinCount == term.atom.quantityMaxCount);

            JSRegExpResult result = parenthesesDoBacktrack(term, backTrack);
            if (result != JSRegExpResult::Match)
                return result;

            // For FixedCount min == max, so refilling to min refills to max; the
            // helper handles the inner content-backtrack-on-failure loop too.
            result = refillParenthesesContextsToMinCount(term, backTrack, disjunctionBody);
            if (result != JSRegExpResult::Match)
                return result;

            ASSERT(backTrack->matchAmount == term.atom.quantityMaxCount);
            ParenthesesDisjunctionContext* context = backTrack->lastContext;
            recordParenthesesMatch(term, context);
            return JSRegExpResult::Match;
        }

        case QuantifierType::Greedy: {
            if (!backTrack->matchAmount)
                return JSRegExpResult::NoMatch;

            ParenthesesDisjunctionContext* context = backTrack->lastContext;
            // Per RepeatMatcher, only iterations beyond the mandatory minimum must be
            // non-empty; a mandatory iteration (count <= min) may match zero-length, so
            // retry its content allowing an empty match in that case.
            JSRegExpResult result = (backTrack->matchAmount <= term.atom.quantityMinCount)
                ? matchDisjunction(disjunctionBody, context->getDisjunctionContext(), /* btrack= */ true)
                : matchNonZeroDisjunction(disjunctionBody, context->getDisjunctionContext(), /* btrack= */ true);
            if (result == JSRegExpResult::Match) {
                result = extendParenthesesContextsToMaxCount(term, backTrack, disjunctionBody);
                if (result != JSRegExpResult::Match)
                    return result;
            } else {
                resetMatches(term, context);
                popParenthesesDisjunctionContext(backTrack);
                freeParenthesesDisjunctionContext(context);

                if (result != JSRegExpResult::NoMatch)
                    return result;

                // When matchAmount falls below the minimum, do not give up immediately:
                // try parenthesesDoBacktrack on the remaining contexts to find an
                // alternative match distribution that allows us to reach min, then
                // refill back up to min.
                //
                // For example, /((a+){2,3}){2,3}$/  matched against  "aaaaaa",
                // `a+` will drain all input and this makes {2,3}'s `2` count failed.
                // But instead of immediately saying "this is failed", we should backtrack `a+`,
                // reducing drained count of `a`, and then the parentheses succeeds.
                if (backTrack->matchAmount < term.atom.quantityMinCount) {
                    result = parenthesesDoBacktrack(term, backTrack);
                    if (result != JSRegExpResult::Match)
                        return result;

                    // Now content-backtracking succeeded. Refill back up to min-count.
                    result = refillParenthesesContextsToMinCount(term, backTrack, disjunctionBody);
                    if (result != JSRegExpResult::Match)
                        return result;

                    // And now we should expand the matching up to max count, then we can say Greedy is fully backtracked.
                    result = extendParenthesesContextsToMaxCount(term, backTrack, disjunctionBody);
                    if (result != JSRegExpResult::Match)
                        return result;
                }
            }

            if (backTrack->matchAmount) {
                ParenthesesDisjunctionContext* context = backTrack->lastContext;
                recordParenthesesMatch(term, context);
            }
            return JSRegExpResult::Match;
        }

        case QuantifierType::NonGreedy: {
            // If we've not reached the limit, try to add one more match.
            if (backTrack->matchAmount < term.atom.quantityMaxCount) {
                ParenthesesDisjunctionContext* context = allocParenthesesDisjunctionContext(disjunctionBody, output, term);
                if (!context) [[unlikely]]
                    return JSRegExpResult::ErrorNoMemory;
                JSRegExpResult result = matchNonZeroDisjunction(disjunctionBody, context->getDisjunctionContext(), /* btrack= */ false);
                if (result == JSRegExpResult::Match) {
                    appendParenthesesDisjunctionContext(backTrack, context);
                    recordParenthesesMatch(term, context);
                    return JSRegExpResult::Match;
                }

                resetMatches(term, context);
                freeParenthesesDisjunctionContext(context);

                if (result != JSRegExpResult::NoMatch)
                    return result;
            }

            // Nope - okay backtrack looking for an alternative.
            while (backTrack->matchAmount) {
                ParenthesesDisjunctionContext* context = backTrack->lastContext;
                // Mandatory iterations (count <= min) may match zero-length; only extra
                // iterations must be non-empty (RepeatMatcher).
                JSRegExpResult result = (backTrack->matchAmount <= term.atom.quantityMinCount)
                    ? matchDisjunction(disjunctionBody, context->getDisjunctionContext(), /* btrack= */ true)
                    : matchNonZeroDisjunction(disjunctionBody, context->getDisjunctionContext(), /* btrack= */ true);
                if (result == JSRegExpResult::Match) {
                    // A successful content backtrack may have left us below the mandatory
                    // minimum (we popped iterations above while searching for an alternative).
                    // NonGreedy still requires at least min iterations, so refill back up to
                    // min before accepting — mirroring the Greedy case. Without this the
                    // interpreter would return a match with fewer than quantityMinCount
                    // iterations (e.g. /(?:xy|x){2,3}?yxw/ wrongly matching "xyxw").
                    result = refillParenthesesContextsToMinCount(term, backTrack, disjunctionBody);
                    if (result != JSRegExpResult::Match)
                        return result;

                    // successful backtrack! we're back in the game!
                    if (backTrack->matchAmount) {
                        context = backTrack->lastContext;
                        recordParenthesesMatch(term, context);
                    }
                    return JSRegExpResult::Match;
                }

                // pop a match off the stack
                resetMatches(term, context);
                popParenthesesDisjunctionContext(backTrack);
                freeParenthesesDisjunctionContext(context);

                if (result != JSRegExpResult::NoMatch)
                    return result;
            }

            return JSRegExpResult::NoMatch;
        }
        }

        RELEASE_ASSERT_NOT_REACHED();
        return JSRegExpResult::ErrorNoMatch;
    }

    JSRegExpResult refillParenthesesContextsToMinCount(ByteTerm& term, BackTrackInfoParentheses* backTrack, ByteDisjunction* disjunctionBody)
    {
        while (backTrack->matchAmount < term.atom.quantityMinCount) {
            ParenthesesDisjunctionContext* context = allocParenthesesDisjunctionContext(disjunctionBody, output, term);
            if (!context) [[unlikely]]
                return JSRegExpResult::ErrorNoMemory;
            JSRegExpResult result = matchDisjunction(disjunctionBody, context->getDisjunctionContext(), /* btrack= */ false);
            if (result == JSRegExpResult::Match) {
                appendParenthesesDisjunctionContext(backTrack, context);
                continue;
            }
            resetMatches(term, context);
            freeParenthesesDisjunctionContext(context);
            if (result != JSRegExpResult::NoMatch)
                return result;
            result = parenthesesDoBacktrack(term, backTrack);
            if (result != JSRegExpResult::Match)
                return result;
        }
        return JSRegExpResult::Match;
    }

    // Greedy extension appends as many additional iterations as possible up
    // to quantityMaxCount, each required to match at least one character.
    JSRegExpResult extendParenthesesContextsToMaxCount(ByteTerm& term, BackTrackInfoParentheses* backTrack, ByteDisjunction* disjunctionBody)
    {
        while (backTrack->matchAmount < term.atom.quantityMaxCount) {
            ParenthesesDisjunctionContext* context = allocParenthesesDisjunctionContext(disjunctionBody, output, term);
            if (!context) [[unlikely]]
                return JSRegExpResult::ErrorNoMemory;
            JSRegExpResult result = matchNonZeroDisjunction(disjunctionBody, context->getDisjunctionContext(), /* btrack= */ false);
            if (result == JSRegExpResult::Match) {
                appendParenthesesDisjunctionContext(backTrack, context);
                continue;
            }
            resetMatches(term, context);
            freeParenthesesDisjunctionContext(context);
            if (result != JSRegExpResult::NoMatch)
                return result;
            break;
        }
        return JSRegExpResult::Match;
    }

    bool matchDotStarEnclosure(ByteTerm& term, DisjunctionContext* context)
    {
        UNUSED_PARAM(term);

        if (term.dotAll()) {
            // In dotAll mode, .* can match line terminators. A non-multiline ^ matches only if the
            // search begins at the start of the input (offset 0). A multiline ^ needs to check
            // every line and is never optimized to a DotStarEnclosure.
            ASSERT(!(term.anchors.m_bol && term.multiline()));
            if (startOffset && term.anchors.m_bol && !term.multiline())
                return false;

            context->matchBegin = startOffset;
            context->matchEnd = input.end();
            return true;
        }

        unsigned matchBegin = context->matchBegin;

        if (matchBegin > startOffset) {
            for (matchBegin--; true; matchBegin--) {
                if (testCharacterClass(pattern->newlineCharacterClass, input.reread(matchBegin))) {
                    ++matchBegin;
                    break;
                }

                if (matchBegin == startOffset)
                    break;
            }
        }

        unsigned matchEnd = input.getPos();

        for (; (matchEnd != input.end())
             && (!testCharacterClass(pattern->newlineCharacterClass, input.reread(matchEnd))); matchEnd++) { }

        if (((matchBegin && term.anchors.m_bol)
             || ((matchEnd != input.end()) && term.anchors.m_eol))
            && !term.multiline())
            return false;

        context->matchBegin = matchBegin;
        context->matchEnd = matchEnd;
        return true;
    }

#define DUMP_EXTRA(...) \
{ \
    dataLogIf(verbose, " ", __VA_ARGS__); \
}

#define DUMP_EXTRA_IF(predicate, ...) \
{ \
    dataLogIf(verbose && predicate, " ", __VA_ARGS__); \
}

    // Every term type has one handler for matching and one for backtracking. A handler moves the
    // term cursor and then tail-calls the handler of the next term, so there is no single large
    // dispatch function whose frame and register pressure every term has to pay for. The cursor is
    // passed in a register; context->term is only written where a helper or a caller reads it.
    // Without guaranteed tail calls, the handlers are instead inlined into one dispatch loop.
#if HAVE(MUST_TAIL_CALL)
    using HandlerResult = JSRegExpResult;
#else
    enum class Continuation : uint8_t {
        Match,
        Backtrack,
        Return,
    };
    struct HandlerResult {
        ByteTerm* term;
        Continuation continuation;
        JSRegExpResult result;
    };
#endif
    using TermHandler = HandlerResult (YARR_INTERPRETER_PRESERVE_NONE *)(Interpreter*, ByteDisjunction*, DisjunctionContext*, ByteTerm*);
    static constexpr size_t numberOfTermTypes = static_cast<size_t>(ByteTerm::Type::DotStarEnclosure) + 1;

#if HAVE(MUST_TAIL_CALL)
    // A power of two so that dispatch masks the type instead of bounds-checking it. The bounds check
    // would add a call to a trap, which forces every small handler to build a frame.
    static constexpr size_t termDispatchTableSize = roundUpToPowerOfTwo(numberOfTermTypes);
    using TermDispatchTable = std::array<TermHandler, termDispatchTableSize>;

#define YARR_CONTINUE_MATCHING() MUST_TAIL_CALL return nextHandler(s_matchHandlers, self, disjunction, term)(self, disjunction, context, term)
#define YARR_CONTINUE_BACKTRACKING() MUST_TAIL_CALL return nextHandler(s_backtrackHandlers, self, disjunction, term)(self, disjunction, context, term)
#define YARR_RETURN(result) do { \
        context->term = termIndex(disjunction, term); \
        return (result); \
    } while (false)
#define YARR_TERM_HANDLER(name) static YARR_INTERPRETER_PRESERVE_NONE HandlerResult name(Interpreter* self, ByteDisjunction* disjunction, DisjunctionContext* context, ByteTerm* term)
#else
#define YARR_CONTINUE_MATCHING() do { \
        UNUSED_PARAM(self); \
        UNUSED_PARAM(disjunction); \
        UNUSED_PARAM(context); \
        return HandlerResult { term, Continuation::Match, JSRegExpResult::NoMatch }; \
    } while (false)
#define YARR_CONTINUE_BACKTRACKING() do { \
        UNUSED_PARAM(self); \
        UNUSED_PARAM(disjunction); \
        UNUSED_PARAM(context); \
        return HandlerResult { term, Continuation::Backtrack, JSRegExpResult::NoMatch }; \
    } while (false)
#define YARR_RETURN(result) do { \
        context->term = termIndex(disjunction, term); \
        return HandlerResult { term, Continuation::Return, (result) }; \
    } while (false)
#define YARR_TERM_HANDLER(name) ALWAYS_INLINE static HandlerResult name(Interpreter* self, ByteDisjunction* disjunction, DisjunctionContext* context, ByteTerm* term)
#endif

#define YARR_MATCH_NEXT() do { \
        self->traceMatch(); \
        ++term; \
        YARR_CONTINUE_MATCHING(); \
    } while (false)

#define YARR_BACKTRACK() do { \
        self->traceBacktrack(); \
        --term; \
        YARR_CONTINUE_BACKTRACKING(); \
    } while (false)

    ALWAYS_INLINE static ByteTerm* termAt(ByteDisjunction* disjunction, int index)
    {
        ASSERT(static_cast<unsigned>(index) < disjunction->terms.size());
        return disjunction->terms.mutableSpan().data() + index;
    }

    ALWAYS_INLINE static int termIndex(ByteDisjunction* disjunction, const ByteTerm* term)
    {
        return static_cast<int>(term - disjunction->terms.span().data());
    }

#if HAVE(MUST_TAIL_CALL)
    ALWAYS_INLINE static TermHandler nextHandler(const TermDispatchTable& table, Interpreter* self, ByteDisjunction* disjunction, ByteTerm* term)
    {
        ASSERT(static_cast<unsigned>(termIndex(disjunction, term)) < disjunction->terms.size());
        if constexpr (verbose)
            self->dumpTerm(termIndex(disjunction, term), *term);
        return table.data()[static_cast<size_t>(term->type) & (termDispatchTableSize - 1)];
    }
#endif

    void dumpTerm(int index, const ByteTerm& term)
    {
        ByteTermDumper termDumper(compileMode);
        termDumper.dumpTerm(index, term);
        dataLog(" pos:", input.getPos());
    }

    void dumpCurrentCharacter(ByteTerm& term)
    {
        dataLog(" off:", term.inputPosition, " got:'");
        char32_t ch = errorCodePoint;
        if (input.isValidNegativeInputOffset(term.matchDirection(), term.inputPosition))
            ch = input.readCheckedDontAdvance(term.matchDirection(), term.inputPosition);
        if (ch == errorCodePoint)
            dataLog("<illegal>");
        else if (ch < 0x10000 && (ch < 0xd800 || ch > 0xdfff))
            dataLog(static_cast<char16_t>(ch));
        else
            SAFE_DATALOGF("\\u{%x}", ch);
        dataLog("'");
    }

    ALWAYS_INLINE void traceMatch()
    {
        if constexpr (verbose) {
            dataLog(" - Match\n");
            if (m_traceBacktracking) {
                dataLog("  Matching\n");
                m_traceBacktracking = false;
            }
        }
    }

    ALWAYS_INLINE void traceBacktrack()
    {
        if constexpr (verbose) {
            dataLog(" - Backtrack\n");
            if (!m_traceBacktracking) {
                dataLog("  Backtracking\n");
                m_traceBacktracking = true;
            }
        }
    }

    YARR_TERM_HANDLER(matchNext)
    {
        YARR_MATCH_NEXT();
    }

    YARR_TERM_HANDLER(backtrackPrevious)
    {
        YARR_BACKTRACK();
    }

    YARR_TERM_HANDLER(unreachableTerm)
    {
        UNUSED_PARAM(self);
        UNUSED_PARAM(disjunction);
        UNUSED_PARAM(context);
        UNUSED_PARAM(term);
        RELEASE_ASSERT_NOT_REACHED();
    }

    template<bool (Interpreter::*matcher)(ByteTerm&), bool dumpsCharacter = false>
    YARR_TERM_HANDLER(matchNextOrBacktrack)
    {
        if constexpr (verbose && dumpsCharacter)
            self->dumpCurrentCharacter(*term);
        if ((self->*matcher)(*term))
            YARR_MATCH_NEXT();
        YARR_BACKTRACK();
    }

    template<bool (Interpreter::*matcher)(ByteTerm&, DisjunctionContext*), bool dumpsCharacter = false>
    YARR_TERM_HANDLER(matchNextOrBacktrackWithContext)
    {
        if constexpr (verbose && dumpsCharacter)
            self->dumpCurrentCharacter(*term);
        if ((self->*matcher)(*term, context))
            YARR_MATCH_NEXT();
        YARR_BACKTRACK();
    }

    // For the parentheses and assertion helpers, which skip over a whole group by moving context->term.
    template<bool (Interpreter::*matcher)(ByteTerm&, DisjunctionContext*)>
    YARR_TERM_HANDLER(matchNextOrBacktrackSyncingTerm)
    {
        context->term = termIndex(disjunction, term);
        bool matched = (self->*matcher)(*term, context);
        term = termAt(disjunction, context->term);
        if (matched)
            YARR_MATCH_NEXT();
        YARR_BACKTRACK();
    }

    template<void (Interpreter::*matcher)(ByteTerm&, DisjunctionContext*)>
    YARR_TERM_HANDLER(matchGreedyCharacter)
    {
        if constexpr (verbose)
            self->dumpCurrentCharacter(*term);
        (self->*matcher)(*term, context);
        YARR_MATCH_NEXT();
    }

    template<bool isCased>
    YARR_TERM_HANDLER(matchNonGreedyCharacter)
    {
        // Case insensitive matching of unicode characters is handled as Type::CharacterClass.
        if constexpr (isCased)
            ASSERT(!self->isEitherUnicodeCompilation() || U_IS_BMP(term->atom.patternCharacter));
        if constexpr (verbose)
            self->dumpCurrentCharacter(*term);
        BackTrackInfoPatternCharacter* backTrack = reinterpret_cast<BackTrackInfoPatternCharacter*>(context->frame + term->frameLocation);
        backTrack->begin = self->input.getPos();
        backTrack->matchAmount = 0;
        YARR_MATCH_NEXT();
    }

    YARR_TERM_HANDLER(matchSubpatternBegin)
    {
        DUMP_EXTRA_IF(term->capture(), "id:", term->subpatternId());
        YARR_MATCH_NEXT();
    }

    YARR_TERM_HANDLER(matchSubpatternEnd)
    {
        DUMP_EXTRA_IF(term->capture(), "id:", term->subpatternId(), " - Return Match\n");
        context->matchEnd = self->input.getPos();
        YARR_RETURN(JSRegExpResult::Match);
    }

    YARR_TERM_HANDLER(matchBodyAlternativeEnd)
    {
        context->matchEnd = self->input.getPos();
        DUMP_EXTRA("- Return Match\n");
        YARR_RETURN(JSRegExpResult::Match);
    }

    YARR_TERM_HANDLER(matchAlternativeEnd)
    {
        int offset = term->alternative.end;
        BackTrackInfoAlternative* backTrack = reinterpret_cast<BackTrackInfoAlternative*>(context->frame + term->frameLocation);
        backTrack->offset = offset;
        term += offset;
        YARR_MATCH_NEXT();
    }

    YARR_TERM_HANDLER(matchParenthesesSubpattern)
    {
        DUMP_EXTRA("\n");
        JSRegExpResult result = self->matchParentheses(*term, context);
        if (result == JSRegExpResult::Match) {
            DUMP_EXTRA("     ParenthesesSubpattern");
            YARR_MATCH_NEXT();
        }
        if (result != JSRegExpResult::NoMatch)
            YARR_RETURN(result);
        DUMP_EXTRA("     ParenthesesSubpattern");
        YARR_BACKTRACK();
    }

    YARR_TERM_HANDLER(matchCheckInput)
    {
        DUMP_EXTRA("count:", term->checkInputCount);
        if (self->input.checkInput(term->matchDirection(), term->checkInputCount))
            YARR_MATCH_NEXT();
        YARR_BACKTRACK();
    }

    YARR_TERM_HANDLER(matchDotStarEnclosureTerm)
    {
        if (self->matchDotStarEnclosure(*term, context)) {
            DUMP_EXTRA("- Return Match\n");
            YARR_RETURN(JSRegExpResult::Match);
        }
        YARR_BACKTRACK();
    }

    YARR_TERM_HANDLER(backtrackSubpatternBegin)
    {
        DUMP_EXTRA("id:", term->subpatternId(), " - Return NoMatch\n");
        UNUSED_PARAM(self);
        YARR_RETURN(JSRegExpResult::NoMatch);
    }

    YARR_TERM_HANDLER(backtrackBodyAlternative)
    {
        int offset = term->alternative.next;
        term += offset;
        if (offset > 0)
            YARR_MATCH_NEXT();

        if (self->input.atEnd() || self->pattern->sticky()) {
            DUMP_EXTRA("- Return NoMatch\n");
            YARR_RETURN(JSRegExpResult::NoMatch);
        }

        self->input.next();

        context->matchBegin = self->input.getPos();

        while (term->alternative.onceThrough) {
            int next = term->alternative.next;
            if (next <= 0) {
                DUMP_EXTRA("- Return NoMatch\n");
                YARR_RETURN(JSRegExpResult::NoMatch);
            }
            term += next;
        }

        YARR_MATCH_NEXT();
    }

    YARR_TERM_HANDLER(backtrackAlternative)
    {
        int offset = term->alternative.next;
        term += offset;
        if (offset > 0)
            YARR_MATCH_NEXT();
        YARR_BACKTRACK();
    }

    YARR_TERM_HANDLER(backtrackAlternativeEnd)
    {
        BackTrackInfoAlternative* backTrack = reinterpret_cast<BackTrackInfoAlternative*>(context->frame + term->frameLocation);
        unsigned offset = backTrack->offset;
        term -= offset;
        YARR_BACKTRACK();
    }

    YARR_TERM_HANDLER(backtrackParenthesesSubpattern)
    {
        JSRegExpResult result = self->backtrackParentheses(*term, context);
        if (result == JSRegExpResult::Match)
            YARR_MATCH_NEXT();
        if (result != JSRegExpResult::NoMatch)
            YARR_RETURN(result);
        YARR_BACKTRACK();
    }

    YARR_TERM_HANDLER(backtrackCheckInput)
    {
        DUMP_EXTRA("count:", term->checkInputCount);
        self->input.uncheckInput(term->matchDirection(), term->checkInputCount);
        YARR_BACKTRACK();
    }

    static constexpr TermHandler matchHandlerFor(ByteTerm::Type type)
    {
        switch (type) {
        case ByteTerm::Type::SubpatternBegin:
            return &matchSubpatternBegin;
        case ByteTerm::Type::SubpatternEnd:
            return &matchSubpatternEnd;
        case ByteTerm::Type::BodyAlternativeBegin:
        case ByteTerm::Type::AlternativeBegin:
            return &matchNext;
        case ByteTerm::Type::BodyAlternativeDisjunction:
        case ByteTerm::Type::BodyAlternativeEnd:
            return &matchBodyAlternativeEnd;
        case ByteTerm::Type::AlternativeDisjunction:
        case ByteTerm::Type::AlternativeEnd:
            return &matchAlternativeEnd;
        case ByteTerm::Type::AssertionBOL:
            return &matchNextOrBacktrack<&Interpreter::matchAssertionBOL>;
        case ByteTerm::Type::AssertionEOL:
            return &matchNextOrBacktrack<&Interpreter::matchAssertionEOL>;
        case ByteTerm::Type::AssertionBOI:
            return &matchNextOrBacktrack<&Interpreter::matchAssertionBOI>;
        case ByteTerm::Type::AssertionEOI:
            return &matchNextOrBacktrack<&Interpreter::matchAssertionEOI>;
        case ByteTerm::Type::AssertionWordBoundary:
            return &matchNextOrBacktrack<&Interpreter::matchAssertionWordBoundary>;
        case ByteTerm::Type::PatternCharacterOnce:
        case ByteTerm::Type::PatternCharacterFixed:
            return &matchNextOrBacktrack<&Interpreter::matchPatternCharacterFixed<Forward>, true>;
        case ByteTerm::Type::PatternCharacterOnceBackward:
        case ByteTerm::Type::PatternCharacterFixedBackward:
            return &matchNextOrBacktrack<&Interpreter::matchPatternCharacterFixed<Backward>, true>;
        case ByteTerm::Type::PatternCharacterGreedy:
            return &matchGreedyCharacter<&Interpreter::matchPatternCharacterGreedy<Forward>>;
        case ByteTerm::Type::PatternCharacterGreedyBackward:
            return &matchGreedyCharacter<&Interpreter::matchPatternCharacterGreedy<Backward>>;
        case ByteTerm::Type::PatternCharacterNonGreedy:
        case ByteTerm::Type::PatternCharacterNonGreedyBackward:
            return &matchNonGreedyCharacter<false>;
        case ByteTerm::Type::PatternCasedCharacterOnce:
        case ByteTerm::Type::PatternCasedCharacterFixed:
            return &matchNextOrBacktrack<&Interpreter::matchPatternCasedCharacterFixed<Forward>, true>;
        case ByteTerm::Type::PatternCasedCharacterOnceBackward:
        case ByteTerm::Type::PatternCasedCharacterFixedBackward:
            return &matchNextOrBacktrack<&Interpreter::matchPatternCasedCharacterFixed<Backward>, true>;
        case ByteTerm::Type::PatternCasedCharacterGreedy:
            return &matchGreedyCharacter<&Interpreter::matchPatternCasedCharacterGreedy<Forward>>;
        case ByteTerm::Type::PatternCasedCharacterGreedyBackward:
            return &matchGreedyCharacter<&Interpreter::matchPatternCasedCharacterGreedy<Backward>>;
        case ByteTerm::Type::PatternCasedCharacterNonGreedy:
        case ByteTerm::Type::PatternCasedCharacterNonGreedyBackward:
            return &matchNonGreedyCharacter<true>;
        case ByteTerm::Type::CharacterClass:
            return &matchNextOrBacktrackWithContext<&Interpreter::matchCharacterClass<Forward>, true>;
        case ByteTerm::Type::CharacterClassBackward:
            return &matchNextOrBacktrackWithContext<&Interpreter::matchCharacterClass<Backward>, true>;
        case ByteTerm::Type::BackReference:
            return &matchNextOrBacktrackWithContext<&Interpreter::matchBackReference<Forward>>;
        case ByteTerm::Type::BackReferenceBackward:
            return &matchNextOrBacktrackWithContext<&Interpreter::matchBackReference<Backward>>;
        case ByteTerm::Type::ParenthesesSubpattern:
            return &matchParenthesesSubpattern;
        case ByteTerm::Type::ParenthesesSubpatternOnceBegin:
            return &matchNextOrBacktrackSyncingTerm<&Interpreter::matchParenthesesOnceBegin>;
        case ByteTerm::Type::ParenthesesSubpatternOnceEnd:
            return &matchNextOrBacktrackSyncingTerm<&Interpreter::matchParenthesesOnceEnd>;
        case ByteTerm::Type::ParenthesesSubpatternTerminalBegin:
            return &matchNextOrBacktrackSyncingTerm<&Interpreter::matchParenthesesTerminalBegin>;
        case ByteTerm::Type::ParenthesesSubpatternTerminalEnd:
            return &matchNextOrBacktrackSyncingTerm<&Interpreter::matchParenthesesTerminalEnd>;
        case ByteTerm::Type::ParentheticalAssertionBegin:
            return &matchNextOrBacktrackSyncingTerm<&Interpreter::matchParentheticalAssertionBegin>;
        case ByteTerm::Type::ParentheticalAssertionEnd:
            return &matchNextOrBacktrackSyncingTerm<&Interpreter::matchParentheticalAssertionEnd>;
        case ByteTerm::Type::CheckInput:
            return &matchCheckInput;
        case ByteTerm::Type::DotStarEnclosure:
            return &matchDotStarEnclosureTerm;
        }
        return nullptr;
    }

    static constexpr TermHandler backtrackHandlerFor(ByteTerm::Type type)
    {
        switch (type) {
        case ByteTerm::Type::SubpatternBegin:
            return &backtrackSubpatternBegin;
        case ByteTerm::Type::SubpatternEnd:
        case ByteTerm::Type::BodyAlternativeEnd:
        case ByteTerm::Type::DotStarEnclosure:
            return &unreachableTerm;
        case ByteTerm::Type::BodyAlternativeBegin:
        case ByteTerm::Type::BodyAlternativeDisjunction:
            return &backtrackBodyAlternative;
        case ByteTerm::Type::AlternativeBegin:
        case ByteTerm::Type::AlternativeDisjunction:
            return &backtrackAlternative;
        case ByteTerm::Type::AlternativeEnd:
            return &backtrackAlternativeEnd;
        case ByteTerm::Type::AssertionBOL:
        case ByteTerm::Type::AssertionEOL:
        case ByteTerm::Type::AssertionBOI:
        case ByteTerm::Type::AssertionEOI:
        case ByteTerm::Type::AssertionWordBoundary:
            return &backtrackPrevious;
        case ByteTerm::Type::PatternCharacterOnce:
        case ByteTerm::Type::PatternCharacterFixed:
        case ByteTerm::Type::PatternCharacterGreedy:
        case ByteTerm::Type::PatternCharacterNonGreedy:
            return &matchNextOrBacktrackWithContext<&Interpreter::backtrackPatternCharacter<Forward>>;
        case ByteTerm::Type::PatternCharacterOnceBackward:
        case ByteTerm::Type::PatternCharacterFixedBackward:
        case ByteTerm::Type::PatternCharacterGreedyBackward:
        case ByteTerm::Type::PatternCharacterNonGreedyBackward:
            return &matchNextOrBacktrackWithContext<&Interpreter::backtrackPatternCharacter<Backward>>;
        case ByteTerm::Type::PatternCasedCharacterOnce:
        case ByteTerm::Type::PatternCasedCharacterFixed:
        case ByteTerm::Type::PatternCasedCharacterGreedy:
        case ByteTerm::Type::PatternCasedCharacterNonGreedy:
            return &matchNextOrBacktrackWithContext<&Interpreter::backtrackPatternCasedCharacter<Forward>>;
        case ByteTerm::Type::PatternCasedCharacterOnceBackward:
        case ByteTerm::Type::PatternCasedCharacterFixedBackward:
        case ByteTerm::Type::PatternCasedCharacterGreedyBackward:
        case ByteTerm::Type::PatternCasedCharacterNonGreedyBackward:
            return &matchNextOrBacktrackWithContext<&Interpreter::backtrackPatternCasedCharacter<Backward>>;
        case ByteTerm::Type::CharacterClass:
            return &matchNextOrBacktrackWithContext<&Interpreter::backtrackCharacterClass<Forward>>;
        case ByteTerm::Type::CharacterClassBackward:
            return &matchNextOrBacktrackWithContext<&Interpreter::backtrackCharacterClass<Backward>>;
        case ByteTerm::Type::BackReference:
            return &matchNextOrBacktrackWithContext<&Interpreter::backtrackBackReference<Forward>>;
        case ByteTerm::Type::BackReferenceBackward:
            return &matchNextOrBacktrackWithContext<&Interpreter::backtrackBackReference<Backward>>;
        case ByteTerm::Type::ParenthesesSubpattern:
            return &backtrackParenthesesSubpattern;
        case ByteTerm::Type::ParenthesesSubpatternOnceBegin:
            return &matchNextOrBacktrackSyncingTerm<&Interpreter::backtrackParenthesesOnceBegin>;
        case ByteTerm::Type::ParenthesesSubpatternOnceEnd:
            return &matchNextOrBacktrackSyncingTerm<&Interpreter::backtrackParenthesesOnceEnd>;
        case ByteTerm::Type::ParenthesesSubpatternTerminalBegin:
            return &matchNextOrBacktrackSyncingTerm<&Interpreter::backtrackParenthesesTerminalBegin>;
        case ByteTerm::Type::ParenthesesSubpatternTerminalEnd:
            return &matchNextOrBacktrackSyncingTerm<&Interpreter::backtrackParenthesesTerminalEnd>;
        case ByteTerm::Type::ParentheticalAssertionBegin:
            return &matchNextOrBacktrackSyncingTerm<&Interpreter::backtrackParentheticalAssertionBegin>;
        case ByteTerm::Type::ParentheticalAssertionEnd:
            return &matchNextOrBacktrackSyncingTerm<&Interpreter::backtrackParentheticalAssertionEnd>;
        case ByteTerm::Type::CheckInput:
            return &backtrackCheckInput;
        }
        return nullptr;
    }

#if HAVE(MUST_TAIL_CALL)
    static consteval TermDispatchTable makeTermDispatchTable(bool backtracking)
    {
        TermDispatchTable table { };
        for (size_t i = 0; i < termDispatchTableSize; ++i) {
            if (i >= numberOfTermTypes) {
                table[i] = &unreachableTerm;
                continue;
            }
            auto type = static_cast<ByteTerm::Type>(i);
            table[i] = backtracking ? backtrackHandlerFor(type) : matchHandlerFor(type);
            if (!table[i])
                return { };
        }
        return table;
    }

    static constexpr TermDispatchTable s_matchHandlers = makeTermDispatchTable(false);
    static constexpr TermDispatchTable s_backtrackHandlers = makeTermDispatchTable(true);
#endif

#undef YARR_TERM_HANDLER
#undef YARR_BACKTRACK
#undef YARR_MATCH_NEXT
#undef YARR_RETURN
#undef YARR_CONTINUE_BACKTRACKING
#undef YARR_CONTINUE_MATCHING
#undef DUMP_EXTRA_IF
#undef DUMP_EXTRA

#if !HAVE(MUST_TAIL_CALL)
    template<TermHandler handler>
    ALWAYS_INLINE HandlerResult invokeHandler(ByteDisjunction* disjunction, DisjunctionContext* context, ByteTerm* term)
    {
        return handler(this, disjunction, context, term);
    }

    template<bool backtracking, size_t type>
    ALWAYS_INLINE HandlerResult callHandler(ByteDisjunction* disjunction, DisjunctionContext* context, ByteTerm* term)
    {
        constexpr TermHandler handler = backtracking ? backtrackHandlerFor(static_cast<ByteTerm::Type>(type)) : matchHandlerFor(static_cast<ByteTerm::Type>(type));
        return invokeHandler<handler>(disjunction, context, term);
    }

    // Expands to a switch over the term types with every handler inlined at its case.
    template<bool backtracking, size_t... types>
    ALWAYS_INLINE HandlerResult dispatchInlined(std::index_sequence<types...>, ByteDisjunction* disjunction, DisjunctionContext* context, ByteTerm* term)
    {
        ASSERT(static_cast<unsigned>(termIndex(disjunction, term)) < disjunction->terms.size());
        if constexpr (verbose)
            dumpTerm(termIndex(disjunction, term), *term);
        HandlerResult result { };
        size_t type = static_cast<size_t>(term->type);
        bool dispatched = ((type == types && (result = callHandler<backtracking, types>(disjunction, context, term), true)) || ...);
        RELEASE_ASSERT(dispatched);
        return result;
    }
#endif

    JSRegExpResult runTerms(ByteDisjunction* disjunction, DisjunctionContext* context, bool btrack)
    {
        ByteTerm* term;
        if (btrack) {
            traceBacktrack();
            term = termAt(disjunction, context->term - 1);
        } else {
            context->matchBegin = input.getPos();
            term = termAt(disjunction, 0);
        }

#if HAVE(MUST_TAIL_CALL)
        const TermDispatchTable& table = btrack ? s_backtrackHandlers : s_matchHandlers;
        return nextHandler(table, this, disjunction, term)(this, disjunction, context, term);
#else
        bool backtracking = btrack;
        while (true) {
            HandlerResult step = backtracking
                ? dispatchInlined<true>(std::make_index_sequence<numberOfTermTypes>(), disjunction, context, term)
                : dispatchInlined<false>(std::make_index_sequence<numberOfTermTypes>(), disjunction, context, term);
            if (step.continuation == Continuation::Return)
                return step.result;
            backtracking = step.continuation == Continuation::Backtrack;
            term = step.term;
        }
#endif
    }

    JSRegExpResult matchDisjunction(ByteDisjunction* disjunction, DisjunctionContext* context, bool btrack)
    {
        if (!isSafeToRecurse()) [[unlikely]]
            return JSRegExpResult::ErrorNoMemory;

        if (!--remainingMatchCount) {
            dataLogLnIf(verbose, "      Reached match limit - Returning ErrorHitLimit");
            return JSRegExpResult::ErrorHitLimit;
        }

        if constexpr (verbose) {
            SetForScope traceScope(m_traceBacktracking, btrack);
            return runTerms(disjunction, context, btrack);
        }
        return runTerms(disjunction, context, btrack);
    }

    JSRegExpResult matchNonZeroDisjunction(ByteDisjunction* disjunction, DisjunctionContext* context, bool btrack)
    {
        JSRegExpResult result = matchDisjunction(disjunction, context, btrack);

        if (result == JSRegExpResult::Match) {
            while (context->matchBegin == context->matchEnd) {
                result = matchDisjunction(disjunction, context, /* btrack= */ true);
                if (result != JSRegExpResult::Match)
                    return result;
            }
            return JSRegExpResult::Match;
        }

        return result;
    }

    // WTF_IGNORES_THREAD_SAFETY_ANALYSIS because this function does conditional locking.
    unsigned interpret() WTF_IGNORES_THREAD_SAFETY_ANALYSIS
    {
        // FIXME: https://bugs.webkit.org/show_bug.cgi?id=195970
        // [Yarr Interpreter] The interpreter doesn't have checks for stack overflow due to deep recursion
        if (!input.isAvailableInput(0))
            return offsetNoMatch;

        if (pattern->hasEndAnchoredMaximumSize() && input.end() >= pattern->m_endAnchoredMaximumSize)
            input.setPos(std::max(input.getPos(), input.end() - pattern->m_endAnchoredMaximumSize));

        ConcurrentJSLocker locker(pattern->m_lock);

        for (unsigned i = 0; i < pattern->m_body->m_numSubpatterns + 1; ++i)
            output[i << 1] = offsetNoMatch;

        for (unsigned i = pattern->m_offsetVectorBaseForNamedCaptures; i < pattern->m_offsetsSize; ++i)
            output[i] = 0;

        allocatorPool = pattern->m_allocator->startAllocator(Options::maxRegExpStackSize());
        RELEASE_ASSERT(allocatorPool);

        DisjunctionContext* context = allocDisjunctionContext(pattern->m_body.get());
        if (!context) [[unlikely]]
            return offsetNoMatch;

        dataLogLnIf(verbose, "  Interpret input: ", input, "\n  Matching");

        JSRegExpResult result = matchDisjunction(pattern->m_body.get(), context, /* btrack= */ false);
        if (result == JSRegExpResult::Match) {
            output[0] = context->matchBegin;
            output[1] = context->matchEnd;
        }

        freeDisjunctionContext(context);

        pattern->m_allocator->stopAllocator();

        ASSERT((result == JSRegExpResult::Match) == (output[0] != offsetNoMatch));

        return output[0];
    }

    Interpreter(BytecodePattern* pattern, unsigned* output, std::span<const CharType> input, unsigned start)
        : pattern(pattern)
        , compileMode(pattern->compileMode())
        , output(output)
        , input(input, start, pattern->eitherUnicode())
        , startOffset(start)
        , remainingMatchCount(matchLimit)
    {
    }

private:
    NODELETE inline bool isLegacyCompilation() const { return compileMode == CompileMode::Legacy; }
    NODELETE inline bool isUnicodeCompilation() const { return compileMode == CompileMode::Unicode; }
    NODELETE inline bool isUnicodeSetsCompilation() const { return compileMode == CompileMode::UnicodeSets; }
    NODELETE inline bool isEitherUnicodeCompilation() const { return isUnicodeCompilation() || isUnicodeSetsCompilation(); }

    inline bool isSafeToRecurse() { return m_stackCheck.isSafeToRecurse(); }

    BytecodePattern* pattern;
    CompileMode compileMode;
    unsigned* output;
    InputStream input;
    StackCheck m_stackCheck;
    WTF::BumpPointerPool* allocatorPool { nullptr };
    unsigned startOffset;
    unsigned remainingMatchCount;
    bool m_traceBacktracking { false };
};

class ByteCompiler {
    struct ParenthesesStackEntry {
        unsigned beginTerm;
        unsigned savedAlternativeIndex;
        ParenthesesStackEntry(unsigned beginTerm, unsigned savedAlternativeIndex/*, unsigned subpatternId, bool capture = false*/)
            : beginTerm(beginTerm)
            , savedAlternativeIndex(savedAlternativeIndex)
        {
        }
    };

public:
    ByteCompiler(YarrPattern& pattern)
        : m_pattern(pattern)
        , m_currentFlags(pattern.m_flags)
    {
    }

    std::unique_ptr<BytecodePattern> compile(BumpPointerAllocator* allocator, ConcurrentJSLock* lock, ErrorCode& errorCode)
    {
        if (!isSafeToRecurse()) [[unlikely]] {
            errorCode = ErrorCode::TooManyDisjunctions;
            return nullptr;
        }

        regexBegin(m_pattern.m_numSubpatterns, m_pattern.m_body->m_callFrameSize, m_pattern.m_body->m_alternatives[0]->onceThrough());
        if (auto error = emitDisjunction(m_pattern.m_body, 0, 0)) {
            errorCode = error.value();
            return nullptr;
        }
        regexEnd();

#ifdef ASSERT_ENABLED
        if (Options::dumpCompiledRegExpPatterns())
            ByteTermDumper(&m_pattern).dumpDisjunction(m_bodyDisjunction.get());
#endif

        return makeUnique<BytecodePattern>(WTF::move(m_bodyDisjunction), m_allParenthesesInfo, m_pattern, allocator, lock, m_pattern.offsetVectorBaseForNamedCaptures(), m_pattern.offsetsSize());
    }

    void checkInput(MatchDirection matchDirection, unsigned count)
    {
        m_bodyDisjunction->terms.append(ByteTerm::CheckInput(matchDirection, count, { }));
    }

    void assertionBOL(MatchDirection matchDirection, unsigned inputPosition, OptionSet<Flags> flags)
    {
        m_bodyDisjunction->terms.append(ByteTerm::BOL(matchDirection, inputPosition, flags));
    }

    void assertionEOL(MatchDirection matchDirection, unsigned inputPosition, OptionSet<Flags> flags)
    {
        m_bodyDisjunction->terms.append(ByteTerm::EOL(matchDirection, inputPosition, flags));
    }

    void assertionBOI(MatchDirection matchDirection, unsigned inputPosition, OptionSet<Flags> flags)
    {
        m_bodyDisjunction->terms.append(ByteTerm::BOI(matchDirection, inputPosition, flags));
    }

    void assertionEOI(bool withOptionalLineTerminator, MatchDirection matchDirection, unsigned inputPosition, OptionSet<Flags> flags)
    {
        m_bodyDisjunction->terms.append(ByteTerm::EOI(matchDirection, inputPosition, flags, withOptionalLineTerminator));
    }

    void assertionWordBoundary(bool invert, MatchDirection matchDirection, unsigned inputPosition, OptionSet<Flags> flags)
    {
        m_bodyDisjunction->terms.append(ByteTerm::WordBoundary(invert, matchDirection, inputPosition, flags));
    }

    void atomPatternCharacter(char32_t ch, MatchDirection matchDirection, unsigned inputPosition, unsigned frameLocation, Checked<unsigned> quantityMaxCount, QuantifierType quantityType, OptionSet<Flags> flags)
    {
        // For case-insesitive compares, non-ascii characters that have different
        // upper & lower case representations are converted to a character class.
        ASSERT(!flags.contains(Flags::IgnoreCase) || isASCIIAlpha(ch) || (m_pattern.eitherUnicode() ? isUnicodeCanonicallyUnique(ch) : (U_IS_BMP(ch) && isUCS2CanonicallyUnique(static_cast<char16_t>(ch)))));
        if (flags.contains(Flags::IgnoreCase) && isASCIIAlpha(ch)) {
            auto lo = toASCIILower(static_cast<Latin1Character>(ch));
            auto hi = toASCIIUpper(static_cast<Latin1Character>(ch));
            if (lo != hi) {
                m_bodyDisjunction->terms.append(ByteTerm(lo, hi, matchDirection, inputPosition, frameLocation, quantityMaxCount, quantityType, flags));
                return;
            }
        }

        m_bodyDisjunction->terms.append(ByteTerm(ch, matchDirection, inputPosition, frameLocation, quantityMaxCount, quantityType, flags));
    }

    void atomCharacterClass(const CharacterClass* characterClass, bool invert, MatchDirection matchDirection, unsigned inputPosition, unsigned frameLocation, Checked<unsigned> quantityMaxCount, QuantifierType quantityType, OptionSet<Flags> flags)
    {
        m_bodyDisjunction->terms.append(ByteTerm(characterClass, invert, matchDirection, inputPosition, flags));

        if (quantityType != QuantifierType::FixedCount)
            m_bodyDisjunction->terms.last().atom.quantityMinCount = 0;
        m_bodyDisjunction->terms.last().atom.quantityMaxCount = quantityMaxCount;
        m_bodyDisjunction->terms.last().atom.quantityType = quantityType;
        m_bodyDisjunction->terms.last().frameLocation = frameLocation;
    }

    void atomBackReference(bool isNamed, unsigned subpatternId, MatchDirection matchDirection, unsigned inputPosition, unsigned frameLocation, Checked<unsigned> quantityMaxCount, QuantifierType quantityType, OptionSet<Flags> flags)
    {
        ASSERT(subpatternId);

        m_bodyDisjunction->terms.append(ByteTerm::BackReference(subpatternId, matchDirection, inputPosition, flags));

        if (isNamed && m_pattern.hasDuplicateNamedCaptureGroups()) {
            auto duplicateNamedGroupId = m_pattern.m_duplicateNamedGroupForSubpatternId[subpatternId];
            if (duplicateNamedGroupId)
                m_bodyDisjunction->terms.last().atom.parenIds.duplicateNamedGroupId = duplicateNamedGroupId;
        }

        m_bodyDisjunction->terms.last().atom.quantityMaxCount = quantityMaxCount;
        m_bodyDisjunction->terms.last().atom.quantityType = quantityType;
        m_bodyDisjunction->terms.last().frameLocation = frameLocation;
    }

    void atomParenthesesOnceBegin(unsigned subpatternId, MatchDirection matchDirection, bool capture, unsigned inputPosition, unsigned frameLocation, unsigned alternativeFrameLocation)
    {
        unsigned beginTerm = m_bodyDisjunction->terms.size();

        m_bodyDisjunction->terms.append(ByteTerm(ByteTerm::Type::ParenthesesSubpatternOnceBegin, subpatternId, capture, false, matchDirection, inputPosition, m_currentFlags));
        m_bodyDisjunction->terms.last().frameLocation = frameLocation;
        m_bodyDisjunction->terms.append(ByteTerm::AlternativeBegin(m_currentFlags));
        m_bodyDisjunction->terms.last().frameLocation = alternativeFrameLocation;

        m_parenthesesStack.append(ParenthesesStackEntry(beginTerm, m_currentAlternativeIndex));
        m_currentAlternativeIndex = beginTerm + 1;
    }

    void atomParenthesesTerminalBegin(unsigned subpatternId, MatchDirection matchDirection, bool capture, unsigned inputPosition, unsigned frameLocation, unsigned alternativeFrameLocation)
    {
        unsigned beginTerm = m_bodyDisjunction->terms.size();

        m_bodyDisjunction->terms.append(ByteTerm(ByteTerm::Type::ParenthesesSubpatternTerminalBegin, subpatternId, capture, false, matchDirection, inputPosition, m_currentFlags));
        m_bodyDisjunction->terms.last().frameLocation = frameLocation;
        m_bodyDisjunction->terms.append(ByteTerm::AlternativeBegin(m_currentFlags));
        m_bodyDisjunction->terms.last().frameLocation = alternativeFrameLocation;

        m_parenthesesStack.append(ParenthesesStackEntry(beginTerm, m_currentAlternativeIndex));
        m_currentAlternativeIndex = beginTerm + 1;
    }

    void atomParenthesesSubpatternBegin(unsigned subpatternId, MatchDirection matchDirection, bool capture, unsigned inputPosition, unsigned frameLocation, unsigned alternativeFrameLocation)
    {
        // Errrk! - this is a little crazy, we initially generate as a Type::ParenthesesSubpatternOnceBegin,
        // then fix this up at the end! - simplifying this should make it much clearer.
        // https://bugs.webkit.org/show_bug.cgi?id=50136

        unsigned beginTerm = m_bodyDisjunction->terms.size();

        m_bodyDisjunction->terms.append(ByteTerm(ByteTerm::Type::ParenthesesSubpatternOnceBegin, subpatternId, capture, false, matchDirection, inputPosition, m_currentFlags));
        m_bodyDisjunction->terms.last().frameLocation = frameLocation;
        m_bodyDisjunction->terms.append(ByteTerm::AlternativeBegin(m_currentFlags));
        m_bodyDisjunction->terms.last().frameLocation = alternativeFrameLocation;

        m_parenthesesStack.append(ParenthesesStackEntry(beginTerm, m_currentAlternativeIndex));
        m_currentAlternativeIndex = beginTerm + 1;
    }

    void atomParentheticalAssertionBegin(unsigned subpatternId, bool invert, MatchDirection matchDirection, MatchDirection parentMatchDirection, unsigned uncheckAmount, unsigned frameLocation, unsigned alternativeFrameLocation)
    {
        unsigned beginTerm = m_bodyDisjunction->terms.size();

        m_bodyDisjunction->terms.append(ByteTerm::ParentheticalAssertionBegin(subpatternId, invert, matchDirection, parentMatchDirection, uncheckAmount, m_currentFlags));
        m_bodyDisjunction->terms.last().frameLocation = frameLocation;
        m_bodyDisjunction->terms.append(ByteTerm::AlternativeBegin(m_currentFlags));
        m_bodyDisjunction->terms.last().frameLocation = alternativeFrameLocation;

        m_parenthesesStack.append(ParenthesesStackEntry(beginTerm, m_currentAlternativeIndex));
        m_currentAlternativeIndex = beginTerm + 1;
    }

    void atomParentheticalAssertionEnd(unsigned lastSubpatternId, unsigned frameLocation, Checked<unsigned> quantityMaxCount, QuantifierType quantityType)
    {
        unsigned beginTerm = popParenthesesStack();
        closeAlternative(beginTerm + 1);
        unsigned endTerm = m_bodyDisjunction->terms.size();

        ASSERT(m_bodyDisjunction->terms[beginTerm].type == ByteTerm::Type::ParentheticalAssertionBegin);

        bool invert = m_bodyDisjunction->terms[beginTerm].invert();
        MatchDirection matchDirection = m_bodyDisjunction->terms[beginTerm].matchDirection();
        unsigned subpatternId = m_bodyDisjunction->terms[beginTerm].subpatternId();

        m_bodyDisjunction->terms.append(ByteTerm::ParentheticalAssertionEnd(subpatternId, lastSubpatternId, invert, matchDirection, m_currentFlags));
        m_bodyDisjunction->terms[beginTerm].atom.parenthesesWidth = endTerm - beginTerm;
        m_bodyDisjunction->terms[endTerm].atom.parenthesesWidth = endTerm - beginTerm;
        m_bodyDisjunction->terms[endTerm].frameLocation = frameLocation;

        m_bodyDisjunction->terms[beginTerm].atom.quantityMaxCount = quantityMaxCount;
        m_bodyDisjunction->terms[beginTerm].atom.quantityType = quantityType;
        m_bodyDisjunction->terms[endTerm].atom.quantityMaxCount = quantityMaxCount;
        m_bodyDisjunction->terms[endTerm].atom.quantityType = quantityType;
    }

    void assertionDotStarEnclosure(bool bolAnchored, bool eolAnchored)
    {
        m_bodyDisjunction->terms.append(ByteTerm::DotStarEnclosure(bolAnchored, eolAnchored, m_currentFlags));
    }

    NODELETE unsigned popParenthesesStack()
    {
        ASSERT(m_parenthesesStack.size());
        unsigned beginTerm = m_parenthesesStack.last().beginTerm;
        m_currentAlternativeIndex = m_parenthesesStack.last().savedAlternativeIndex;
        m_parenthesesStack.removeLast();

        ASSERT(beginTerm < m_bodyDisjunction->terms.size());
        ASSERT(m_currentAlternativeIndex < m_bodyDisjunction->terms.size());

        return beginTerm;
    }

    void closeAlternative(unsigned beginTerm)
    {
        unsigned origBeginTerm = beginTerm;
        ASSERT(m_bodyDisjunction->terms[beginTerm].type == ByteTerm::Type::AlternativeBegin);
        unsigned endIndex = m_bodyDisjunction->terms.size();

        unsigned frameLocation = m_bodyDisjunction->terms[beginTerm].frameLocation;

        if (!m_bodyDisjunction->terms[beginTerm].alternative.next)
            m_bodyDisjunction->terms.removeAt(beginTerm);
        else {
            while (m_bodyDisjunction->terms[beginTerm].alternative.next) {
                beginTerm += m_bodyDisjunction->terms[beginTerm].alternative.next;
                ASSERT(m_bodyDisjunction->terms[beginTerm].type == ByteTerm::Type::AlternativeDisjunction);
                m_bodyDisjunction->terms[beginTerm].alternative.end = endIndex - beginTerm;
                m_bodyDisjunction->terms[beginTerm].frameLocation = frameLocation;
            }

            m_bodyDisjunction->terms[beginTerm].alternative.next = origBeginTerm - beginTerm;

            m_bodyDisjunction->terms.append(ByteTerm::AlternativeEnd(m_currentFlags));
            m_bodyDisjunction->terms[endIndex].frameLocation = frameLocation;
        }
    }

    void closeBodyAlternative()
    {
        unsigned beginTerm = 0;
        unsigned origBeginTerm = 0;
        ASSERT(m_bodyDisjunction->terms[beginTerm].type == ByteTerm::Type::BodyAlternativeBegin);
        unsigned endIndex = m_bodyDisjunction->terms.size();

        unsigned frameLocation = m_bodyDisjunction->terms[beginTerm].frameLocation;

        while (m_bodyDisjunction->terms[beginTerm].alternative.next) {
            beginTerm += m_bodyDisjunction->terms[beginTerm].alternative.next;
            ASSERT(m_bodyDisjunction->terms[beginTerm].type == ByteTerm::Type::BodyAlternativeDisjunction);
            m_bodyDisjunction->terms[beginTerm].alternative.end = endIndex - beginTerm;
            m_bodyDisjunction->terms[beginTerm].frameLocation = frameLocation;
        }

        m_bodyDisjunction->terms[beginTerm].alternative.next = origBeginTerm - beginTerm;

        m_bodyDisjunction->terms.append(ByteTerm::BodyAlternativeEnd(m_currentFlags));
        m_bodyDisjunction->terms[endIndex].frameLocation = frameLocation;
    }

    void atomParenthesesSubpatternEnd(unsigned lastSubpatternId, unsigned inputPosition, unsigned frameLocation, Checked<unsigned> quantityMinCount, Checked<unsigned> quantityMaxCount, QuantifierType quantityType, unsigned callFrameSize = 0)
    {
        unsigned beginTerm = popParenthesesStack();
        closeAlternative(beginTerm + 1);
        unsigned endTerm = m_bodyDisjunction->terms.size();

        ASSERT(m_bodyDisjunction->terms[beginTerm].type == ByteTerm::Type::ParenthesesSubpatternOnceBegin);

        ByteTerm& parenthesesBegin = m_bodyDisjunction->terms[beginTerm];

        auto parenthesesMatchDirection = parenthesesBegin.matchDirection();
        bool capture = parenthesesBegin.capture();
        unsigned subpatternId = parenthesesBegin.subpatternId();

        unsigned numSubpatterns = lastSubpatternId - subpatternId + 1;
        auto parenthesesDisjunction = makeUnique<ByteDisjunction>(numSubpatterns, callFrameSize);

        unsigned firstTermInParentheses = beginTerm + 1;
        parenthesesDisjunction->terms.reserveInitialCapacity(endTerm - firstTermInParentheses + 2);

        parenthesesDisjunction->terms.append(ByteTerm::SubpatternBegin(m_currentFlags));
        for (unsigned termInParentheses = firstTermInParentheses; termInParentheses < endTerm; ++termInParentheses)
            parenthesesDisjunction->terms.append(m_bodyDisjunction->terms[termInParentheses]);
        parenthesesDisjunction->terms.append(ByteTerm::SubpatternEnd(m_currentFlags));

        m_bodyDisjunction->terms.shrink(beginTerm);

        m_bodyDisjunction->terms.append(ByteTerm(ByteTerm::Type::ParenthesesSubpattern, subpatternId, parenthesesDisjunction.get(), capture, inputPosition, m_currentFlags));
        m_bodyDisjunction->terms.last().m_matchDirection = parenthesesMatchDirection;
        m_allParenthesesInfo.append(WTF::move(parenthesesDisjunction));

        if (m_pattern.hasDuplicateNamedCaptureGroups() && capture) {
            auto duplicateNamedGroupId = m_pattern.m_duplicateNamedGroupForSubpatternId[subpatternId];
            if (duplicateNamedGroupId)
                m_bodyDisjunction->terms[beginTerm].atom.parenIds.duplicateNamedGroupId = duplicateNamedGroupId;
        }

        m_bodyDisjunction->terms[beginTerm].atom.quantityMinCount = quantityMinCount;
        m_bodyDisjunction->terms[beginTerm].atom.quantityMaxCount = quantityMaxCount;
        m_bodyDisjunction->terms[beginTerm].atom.quantityType = quantityType;
        m_bodyDisjunction->terms[beginTerm].frameLocation = frameLocation;
    }

    void atomParenthesesOnceEnd(unsigned inputPosition, unsigned frameLocation, Checked<unsigned> quantityMinCount, Checked<unsigned> quantityMaxCount, QuantifierType quantityType)
    {
        unsigned beginTerm = popParenthesesStack();
        closeAlternative(beginTerm + 1);
        unsigned endTerm = m_bodyDisjunction->terms.size();

        ASSERT(m_bodyDisjunction->terms[beginTerm].type == ByteTerm::Type::ParenthesesSubpatternOnceBegin);

        bool capture = m_bodyDisjunction->terms[beginTerm].capture();
        unsigned subpatternId = m_bodyDisjunction->terms[beginTerm].subpatternId();

        m_bodyDisjunction->terms.append(ByteTerm(ByteTerm::Type::ParenthesesSubpatternOnceEnd, subpatternId, capture, false, inputPosition, m_currentFlags));

        if (m_pattern.hasDuplicateNamedCaptureGroups() && m_bodyDisjunction->terms[beginTerm].capture()) {
            auto duplicateNamedGroupId = m_pattern.m_duplicateNamedGroupForSubpatternId[subpatternId];
            if (duplicateNamedGroupId) {
                m_bodyDisjunction->terms[endTerm].atom.parenIds.duplicateNamedGroupId = duplicateNamedGroupId;
                m_bodyDisjunction->terms[beginTerm].atom.parenIds.duplicateNamedGroupId = duplicateNamedGroupId;
            }
        }

        m_bodyDisjunction->terms[beginTerm].atom.parenthesesWidth = endTerm - beginTerm;
        m_bodyDisjunction->terms[endTerm].atom.parenthesesWidth = endTerm - beginTerm;
        m_bodyDisjunction->terms[endTerm].frameLocation = frameLocation;
        m_bodyDisjunction->terms[endTerm].m_matchDirection = m_bodyDisjunction->terms[beginTerm].matchDirection();

        m_bodyDisjunction->terms[beginTerm].atom.quantityMinCount = quantityMinCount;
        m_bodyDisjunction->terms[beginTerm].atom.quantityMaxCount = quantityMaxCount;
        m_bodyDisjunction->terms[beginTerm].atom.quantityType = quantityType;
        m_bodyDisjunction->terms[endTerm].atom.quantityMinCount = quantityMinCount;
        m_bodyDisjunction->terms[endTerm].atom.quantityMaxCount = quantityMaxCount;
        m_bodyDisjunction->terms[endTerm].atom.quantityType = quantityType;
    }

    void atomParenthesesTerminalEnd(unsigned inputPosition, unsigned frameLocation, Checked<unsigned> quantityMinCount, Checked<unsigned> quantityMaxCount, QuantifierType quantityType)
    {
        unsigned beginTerm = popParenthesesStack();
        closeAlternative(beginTerm + 1);
        unsigned endTerm = m_bodyDisjunction->terms.size();

        ASSERT(m_bodyDisjunction->terms[beginTerm].type == ByteTerm::Type::ParenthesesSubpatternTerminalBegin);

        bool capture = m_bodyDisjunction->terms[beginTerm].capture();
        unsigned subpatternId = m_bodyDisjunction->terms[beginTerm].subpatternId();

        m_bodyDisjunction->terms.append(ByteTerm(ByteTerm::Type::ParenthesesSubpatternTerminalEnd, subpatternId, capture, false, inputPosition, m_currentFlags));
        m_bodyDisjunction->terms[beginTerm].atom.parenthesesWidth = endTerm - beginTerm;
        m_bodyDisjunction->terms[endTerm].atom.parenthesesWidth = endTerm - beginTerm;
        m_bodyDisjunction->terms[endTerm].frameLocation = frameLocation;

        if (m_pattern.hasDuplicateNamedCaptureGroups() && m_bodyDisjunction->terms[beginTerm].capture()) {
            auto duplicateNamedGroupId = m_pattern.m_duplicateNamedGroupForSubpatternId[subpatternId];
            if (duplicateNamedGroupId) {
                m_bodyDisjunction->terms[endTerm].atom.parenIds.duplicateNamedGroupId = duplicateNamedGroupId;
                m_bodyDisjunction->terms[beginTerm].atom.parenIds.duplicateNamedGroupId = duplicateNamedGroupId;
            }
        }

        m_bodyDisjunction->terms[beginTerm].atom.quantityMinCount = quantityMinCount;
        m_bodyDisjunction->terms[beginTerm].atom.quantityMaxCount = quantityMaxCount;
        m_bodyDisjunction->terms[beginTerm].atom.quantityType = quantityType;
        m_bodyDisjunction->terms[endTerm].atom.quantityMinCount = quantityMinCount;
        m_bodyDisjunction->terms[endTerm].atom.quantityMaxCount = quantityMaxCount;
        m_bodyDisjunction->terms[endTerm].atom.quantityType = quantityType;
    }

    void regexBegin(unsigned numSubpatterns, unsigned callFrameSize, bool onceThrough)
    {
        m_bodyDisjunction = makeUnique<ByteDisjunction>(numSubpatterns, callFrameSize);
        m_bodyDisjunction->terms.append(ByteTerm::BodyAlternativeBegin(onceThrough, m_currentFlags));
        m_bodyDisjunction->terms[0].frameLocation = 0;
        m_currentAlternativeIndex = 0;
    }

    void regexEnd()
    {
        closeBodyAlternative();
    }

    void alternativeBodyDisjunction(bool onceThrough)
    {
        unsigned newAlternativeIndex = m_bodyDisjunction->terms.size();
        m_bodyDisjunction->terms[m_currentAlternativeIndex].alternative.next = newAlternativeIndex - m_currentAlternativeIndex;
        m_bodyDisjunction->terms.append(ByteTerm::BodyAlternativeDisjunction(onceThrough, m_currentFlags));

        m_currentAlternativeIndex = newAlternativeIndex;
    }

    void alternativeDisjunction()
    {
        unsigned newAlternativeIndex = m_bodyDisjunction->terms.size();
        m_bodyDisjunction->terms[m_currentAlternativeIndex].alternative.next = newAlternativeIndex - m_currentAlternativeIndex;
        m_bodyDisjunction->terms.append(ByteTerm::AlternativeDisjunction(m_currentFlags));

        m_currentAlternativeIndex = newAlternativeIndex;
    }

    [[nodiscard]] std::optional<ErrorCode> emitDisjunction(PatternDisjunction* disjunction, CheckedUint32 inputCountAlreadyChecked, unsigned parenthesesInputCountAlreadyChecked, MatchDirection matchDirection = Forward)
    {
        if (!isSafeToRecurse()) [[unlikely]]
            return ErrorCode::TooManyDisjunctions;

        for (unsigned alt = 0; alt < disjunction->m_alternatives.size(); ++alt) {
            auto currentCountAlreadyChecked = inputCountAlreadyChecked;

            PatternAlternative* alternative = disjunction->m_alternatives[alt].get();

            if (alt) {
                if (disjunction == m_pattern.m_body)
                    alternativeBodyDisjunction(alternative->onceThrough());
                else
                    alternativeDisjunction();
            }

            unsigned minimumSize = alternative->m_minimumSize;
            ASSERT(minimumSize >= parenthesesInputCountAlreadyChecked);
            unsigned countToCheck = minimumSize - parenthesesInputCountAlreadyChecked;

            if (countToCheck) {
                checkInput(matchDirection, countToCheck);
                currentCountAlreadyChecked += countToCheck;
                if (currentCountAlreadyChecked.hasOverflowed())
                    return ErrorCode::OffsetTooLarge;
            }

            for (auto& term : alternative->m_terms) {
                switch (term.type) {
                case PatternTerm::Type::AssertionBOL: {
                    auto currentInputPosition = currentCountAlreadyChecked - term.inputPosition;
                    if (currentInputPosition.hasOverflowed())
                        return ErrorCode::OffsetTooLarge;
                    assertionBOL(matchDirection, currentInputPosition, term.m_currentFlags);
                    break;
                }

                case PatternTerm::Type::AssertionEOL: {
                    auto currentInputPosition = currentCountAlreadyChecked - term.inputPosition;
                    if (currentInputPosition.hasOverflowed())
                        return ErrorCode::OffsetTooLarge;
                    assertionEOL(matchDirection, currentInputPosition, term.m_currentFlags);
                    break;
                }

                case PatternTerm::Type::AssertionBOI: {
                    auto currentInputPosition = currentCountAlreadyChecked - term.inputPosition;
                    if (currentInputPosition.hasOverflowed())
                        return ErrorCode::OffsetTooLarge;
                    assertionBOI(matchDirection, currentInputPosition, term.m_currentFlags);
                    break;
                }

                case PatternTerm::Type::AssertionEOI: {
                    auto currentInputPosition = currentCountAlreadyChecked - term.inputPosition;
                    if (currentInputPosition.hasOverflowed())
                        return ErrorCode::OffsetTooLarge;
                    assertionEOI(term.m_withOptionalLineTerminator, matchDirection, currentInputPosition, term.m_currentFlags);
                    break;
                }

                case PatternTerm::Type::AssertionWordBoundary: {
                    auto currentInputPosition = currentCountAlreadyChecked - term.inputPosition;
                    if (currentInputPosition.hasOverflowed())
                        return ErrorCode::OffsetTooLarge;
                    assertionWordBoundary(term.invert(), matchDirection, currentInputPosition, term.m_currentFlags);
                    break;
                }

                case PatternTerm::Type::PatternCharacter: {
                    auto currentInputPosition = currentCountAlreadyChecked - term.inputPosition;
                    if (currentInputPosition.hasOverflowed())
                        return ErrorCode::OffsetTooLarge;

                    atomPatternCharacter(term.patternCharacter, matchDirection, currentInputPosition, term.frameLocation, term.quantityMaxCount, term.quantityType, term.m_currentFlags);
                    break;
                }

                case PatternTerm::Type::CharacterClass: {
                    auto currentInputPosition = currentCountAlreadyChecked - term.inputPosition;
                    if (currentInputPosition.hasOverflowed())
                        return ErrorCode::OffsetTooLarge;
                    atomCharacterClass(term.characterClass, term.invert(), matchDirection, currentInputPosition, term.frameLocation, term.quantityMaxCount, term.quantityType, term.m_currentFlags);
                    break;
                }

                case PatternTerm::Type::NumberedBackReference:
                case PatternTerm::Type::NamedBackReference: {
                    auto currentInputPosition = currentCountAlreadyChecked - term.inputPosition;
                    if (currentInputPosition.hasOverflowed())
                        return ErrorCode::OffsetTooLarge;
                    atomBackReference(term.type == PatternTerm::Type::NamedBackReference, term.backReferenceSubpatternId, matchDirection, currentInputPosition, term.frameLocation, term.quantityMaxCount, term.quantityType, term.m_currentFlags);
                    break;
                }

                case PatternTerm::Type::NumberedForwardReference:
                case PatternTerm::Type::NamedForwardReference:
                    break;

                case PatternTerm::Type::ParenthesesSubpattern: {
                    unsigned disjunctionAlreadyCheckedCount = 0;
                    if (term.quantityMaxCount == 1 && !term.parentheses.isCopy) {
                        unsigned alternativeFrameLocation = term.frameLocation;
                        // For QuantifierType::FixedCount we pre-check the minimum size; for greedy/non-greedy we reserve a slot in the frame.
                        if (term.quantityType == QuantifierType::FixedCount)
                            disjunctionAlreadyCheckedCount = term.parentheses.disjunction->m_minimumSize;
                        else
                            alternativeFrameLocation += YarrStackSpaceForBackTrackInfoParenthesesOnce;
                        auto delegateEndInputOffset = currentCountAlreadyChecked - term.inputPosition;
                        if (delegateEndInputOffset.hasOverflowed())
                            return ErrorCode::OffsetTooLarge;
                        atomParenthesesOnceBegin(term.parentheses.subpatternId, matchDirection, term.capture(), disjunctionAlreadyCheckedCount + delegateEndInputOffset, term.frameLocation, alternativeFrameLocation);
                        if (auto error = emitDisjunction(term.parentheses.disjunction, currentCountAlreadyChecked, disjunctionAlreadyCheckedCount, matchDirection))
                            return error;
                        atomParenthesesOnceEnd(delegateEndInputOffset, term.frameLocation, term.quantityMinCount, term.quantityMaxCount, term.quantityType);
                    } else if (term.parentheses.isTerminal) {
                        auto delegateEndInputOffset = currentCountAlreadyChecked - term.inputPosition;
                        if (delegateEndInputOffset.hasOverflowed())
                            return ErrorCode::OffsetTooLarge;
                        atomParenthesesTerminalBegin(term.parentheses.subpatternId, matchDirection, term.capture(), disjunctionAlreadyCheckedCount + delegateEndInputOffset, term.frameLocation, term.frameLocation + YarrStackSpaceForBackTrackInfoParenthesesTerminal);
                        if (auto error = emitDisjunction(term.parentheses.disjunction, currentCountAlreadyChecked, disjunctionAlreadyCheckedCount, matchDirection))
                            return error;
                        atomParenthesesTerminalEnd(delegateEndInputOffset, term.frameLocation, term.quantityMinCount, term.quantityMaxCount, term.quantityType);
                    } else {
                        auto delegateEndInputOffset = currentCountAlreadyChecked - term.inputPosition;
                        if (delegateEndInputOffset.hasOverflowed())
                            return ErrorCode::OffsetTooLarge;
                        atomParenthesesSubpatternBegin(term.parentheses.subpatternId, matchDirection, term.capture(), disjunctionAlreadyCheckedCount + delegateEndInputOffset, term.frameLocation, 0);
                        unsigned inputOffset = 0;
                        if (auto error = emitDisjunction(term.parentheses.disjunction, currentCountAlreadyChecked, inputOffset, matchDirection))
                            return error;
                        atomParenthesesSubpatternEnd(term.parentheses.lastSubpatternId, delegateEndInputOffset, term.frameLocation, term.quantityMinCount, term.quantityMaxCount, term.quantityType, term.parentheses.disjunction->m_callFrameSize);
                    }
                    break;
                }

                case PatternTerm::Type::ParentheticalAssertion: {
                    unsigned alternativeFrameLocation = term.frameLocation + YarrStackSpaceForBackTrackInfoParentheticalAssertion;
                    auto positiveInputOffset = currentCountAlreadyChecked - term.inputPosition;
                    if (positiveInputOffset.hasOverflowed())
                        return ErrorCode::OffsetTooLarge;

                    bool sameDirection = term.matchDirection() == matchDirection;
                    PatternDisjunction* disjunction = term.parentheses.disjunction;
                    unsigned origin = (term.matchDirection() == Forward && matchDirection == Forward) ? term.inputPosition : 0;

                    unsigned alreadyChecked = std::min<unsigned>(sameDirection ? positiveInputOffset.value() : term.inputPosition, disjunction->m_minimumSize);
                    unsigned uncheckAmount = sameDirection ? positiveInputOffset.value() - alreadyChecked : positiveInputOffset.value() + alreadyChecked;
                    atomParentheticalAssertionBegin(term.parentheses.subpatternId, term.invert(), term.matchDirection(), matchDirection, uncheckAmount, term.frameLocation, alternativeFrameLocation);
                    if (auto error = emitDisjunction(disjunction, origin + alreadyChecked, alreadyChecked, term.matchDirection()))
                        return error;
                    atomParentheticalAssertionEnd(term.parentheses.lastSubpatternId, term.frameLocation, term.quantityMaxCount, term.quantityType);
                    break;
                }

                case PatternTerm::Type::DotStarEnclosure:
                    assertionDotStarEnclosure(term.anchors.bolAnchor, term.anchors.eolAnchor);
                    break;
                }
            }
        }
        return std::nullopt;
    }

private:
    inline bool isSafeToRecurse() { return m_stackCheck.isSafeToRecurse(); }

    YarrPattern& m_pattern;
    std::unique_ptr<ByteDisjunction> m_bodyDisjunction;
    StackCheck m_stackCheck;
    unsigned m_currentAlternativeIndex { 0 };
    Vector<ParenthesesStackEntry> m_parenthesesStack;
    Vector<std::unique_ptr<ByteDisjunction>> m_allParenthesesInfo;
    OptionSet<Flags> m_currentFlags;
};

void ByteTermDumper::dumpTerm(size_t idx, ByteTerm term)
{
    PrintStream& out = WTF::dataFile();

    auto outputTermIndexAndNest = [&](size_t index, unsigned termNesting) {
        if (!m_recursiveDump)
            termNesting = 1;

        for (unsigned lineIndent = 0; lineIndent < m_lineIndent; lineIndent++)
            out.print(" ");
        out.printf("%4zu", index);
        for (unsigned nestingDepth = 0; nestingDepth < termNesting; nestingDepth++)
            out.print("  ");
    };

    auto dumpQuantity = [&](ByteTerm& term) {
        if (term.atom.quantityType == QuantifierType::FixedCount) {
            if (term.atom.quantityMaxCount > 1)
                out.print(" {", term.atom.quantityMaxCount, "}");
            return;
        }

        out.print(" {", term.atom.quantityMinCount);
        if (term.atom.quantityMaxCount == UINT_MAX)
            out.print(",inf");
        else
            out.print(",", term.atom.quantityMaxCount);
        out.print("}");

        if (term.atom.quantityType == QuantifierType::Greedy)
            out.print(" greedy");
        else if (term.atom.quantityType == QuantifierType::NonGreedy)
            out.print(" non-greedy");
    };

    auto dumpCaptured = [&](ByteTerm& term) {
        if (term.capture())
            out.print(" captured (#", term.subpatternId(), ")");
    };

    auto dumpInverted = [&](ByteTerm& term) {
        if (term.invert())
            out.print(" inverted");
    };

    auto dumpMatchDirection = [&](ByteTerm& term) {
        if (term.matchDirection() == Backward) {
            if (term.type == ByteTerm::Type::ParentheticalAssertionBegin
                || term.type == ByteTerm::Type::ParentheticalAssertionEnd) {
                out.print(" lookbehind");
            } else
                out.print(" backward");
        }
    };

    auto dumpInputPosition = [&](ByteTerm& term) {
        out.printf(" inputPosition %u", term.inputPosition);
    };

    auto dumpFrameLocation = [&](ByteTerm& term) {
        out.printf(" frameLocation %u", term.frameLocation);
    };

    auto dumpCharacter = [&](ByteTerm& term) {
        out.print(" ");
        dumpChar32(out, term.atom.patternCharacter);
    };

    auto dumpCharClass = [&](ByteTerm& term) {
        out.print(" ");
        dumpCharacterClass(out, m_pattern, term.atom.characterClass);
    };

    switch (term.type) {
    case ByteTerm::Type::BodyAlternativeBegin:
        outputTermIndexAndNest(idx, m_nesting++);
        out.print("BodyAlternativeBegin");
        if (term.alternative.onceThrough)
            out.print(" onceThrough");
        break;
    case ByteTerm::Type::BodyAlternativeDisjunction:
        outputTermIndexAndNest(idx, m_nesting - 1);
        out.print("BodyAlternativeDisjunction");
        break;
    case ByteTerm::Type::BodyAlternativeEnd:
        outputTermIndexAndNest(idx, --m_nesting);
        out.print("BodyAlternativeEnd");
        break;
    case ByteTerm::Type::AlternativeBegin:
        outputTermIndexAndNest(idx, m_nesting++);
        out.print("AlternativeBegin");
        dumpFrameLocation(term);
        break;
    case ByteTerm::Type::AlternativeDisjunction:
        outputTermIndexAndNest(idx, m_nesting - 1);
        out.print("AlternativeDisjunction");
        dumpFrameLocation(term);
        break;
    case ByteTerm::Type::AlternativeEnd:
        outputTermIndexAndNest(idx, --m_nesting);
        out.print("AlternativeEnd");
        dumpFrameLocation(term);
        break;
    case ByteTerm::Type::SubpatternBegin:
        outputTermIndexAndNest(idx, m_nesting++);
        out.print("SubpatternBegin");
        dumpMatchDirection(term);
        break;
    case ByteTerm::Type::SubpatternEnd:
        outputTermIndexAndNest(idx, --m_nesting);
        out.print("SubpatternEnd");
        dumpMatchDirection(term);
        break;
    case ByteTerm::Type::AssertionBOL:
        outputTermIndexAndNest(idx, m_nesting);
        out.print("AssertionBOL");
        dumpMatchDirection(term);
        dumpInputPosition(term);
        break;
    case ByteTerm::Type::AssertionEOL:
        outputTermIndexAndNest(idx, m_nesting);
        out.print("AssertionEOL");
        dumpMatchDirection(term);
        dumpInputPosition(term);
        break;
    case ByteTerm::Type::AssertionBOI:
        outputTermIndexAndNest(idx, m_nesting);
        out.print("AssertionBOI");
        dumpMatchDirection(term);
        dumpInputPosition(term);
        break;
    case ByteTerm::Type::AssertionEOI:
        outputTermIndexAndNest(idx, m_nesting);
        out.print("AssertionEOI ", term.m_withOptionalLineTerminator ? "(\\Z)" : "(\\z)");
        dumpMatchDirection(term);
        dumpInputPosition(term);
        break;
    case ByteTerm::Type::AssertionWordBoundary:
        outputTermIndexAndNest(idx, m_nesting);
        out.print("AssertionWordBoundary");
        dumpInverted(term);
        dumpMatchDirection(term);
        dumpInputPosition(term);
        break;
    case ByteTerm::Type::PatternCharacterOnce:
    case ByteTerm::Type::PatternCharacterOnceBackward:
        outputTermIndexAndNest(idx, m_nesting);
        out.print("PatternCharacterOnce");
        dumpInverted(term);
        dumpInputPosition(term);
        dumpCharacter(term);
        dumpQuantity(term);
        dumpMatchDirection(term);
        break;
    case ByteTerm::Type::PatternCharacterFixed:
    case ByteTerm::Type::PatternCharacterFixedBackward:
        outputTermIndexAndNest(idx, m_nesting);
        out.print("PatternCharacterFixed");
        dumpInverted(term);
        dumpInputPosition(term);
        dumpFrameLocation(term);
        dumpCharacter(term);
        out.print(" {", term.atom.quantityMinCount, "}");
        dumpMatchDirection(term);
        break;
    case ByteTerm::Type::PatternCharacterGreedy:
    case ByteTerm::Type::PatternCharacterGreedyBackward:
        outputTermIndexAndNest(idx, m_nesting);
        out.print("PatternCharacterGreedy");
        dumpInverted(term);
        dumpInputPosition(term);
        dumpFrameLocation(term);
        dumpCharacter(term);
        dumpQuantity(term);
        dumpMatchDirection(term);
        break;
    case ByteTerm::Type::PatternCharacterNonGreedy:
    case ByteTerm::Type::PatternCharacterNonGreedyBackward:
        outputTermIndexAndNest(idx, m_nesting);
        out.print("PatternCharacterNonGreedy");
        dumpInverted(term);
        dumpInputPosition(term);
        dumpFrameLocation(term);
        dumpCharacter(term);
        dumpQuantity(term);
        dumpMatchDirection(term);
        break;
    case ByteTerm::Type::PatternCasedCharacterOnce:
    case ByteTerm::Type::PatternCasedCharacterOnceBackward:
        outputTermIndexAndNest(idx, m_nesting);
        out.print("PatternCasedCharacterOnce");
        dumpMatchDirection(term);
        break;
    case ByteTerm::Type::PatternCasedCharacterFixed:
    case ByteTerm::Type::PatternCasedCharacterFixedBackward:
        outputTermIndexAndNest(idx, m_nesting);
        out.print("PatternCasedCharacterFixed");
        dumpMatchDirection(term);
        break;
    case ByteTerm::Type::PatternCasedCharacterGreedy:
    case ByteTerm::Type::PatternCasedCharacterGreedyBackward:
        outputTermIndexAndNest(idx, m_nesting);
        out.print("PatternCasedCharacterGreedy");
        dumpMatchDirection(term);
        break;
    case ByteTerm::Type::PatternCasedCharacterNonGreedy:
    case ByteTerm::Type::PatternCasedCharacterNonGreedyBackward:
        outputTermIndexAndNest(idx, m_nesting);
        out.print("PatternCasedCharacterNonGreedy");
        dumpMatchDirection(term);
        break;
    case ByteTerm::Type::CharacterClass:
    case ByteTerm::Type::CharacterClassBackward:
        outputTermIndexAndNest(idx, m_nesting);
        out.print("CharacterClass");
        dumpInverted(term);
        dumpInputPosition(term);
        if (term.atom.quantityType != QuantifierType::FixedCount || eitherUnicode())
            dumpFrameLocation(term);
        dumpCharClass(term);
        dumpQuantity(term);
        dumpMatchDirection(term);
        break;
    case ByteTerm::Type::BackReference:
    case ByteTerm::Type::BackReferenceBackward:
        //  Need to update this for named capture group back references
        outputTermIndexAndNest(idx, m_nesting);
        out.print("BackReference #", term.subpatternId());
        dumpInputPosition(term);
        dumpQuantity(term);
        break;
    case ByteTerm::Type::ParenthesesSubpattern:
        outputTermIndexAndNest(idx, m_nesting);
        out.print("ParenthesesSubpattern");
        dumpCaptured(term);
        dumpInverted(term);
        dumpMatchDirection(term);
        dumpInputPosition(term);
        dumpFrameLocation(term);
        dumpQuantity(term);
        if (m_recursiveDump) {
            out.print("\n");
            dumpDisjunction(term.atom.parenthesesDisjunction, m_nesting);
        }
        break;
    case ByteTerm::Type::ParenthesesSubpatternOnceBegin:
        outputTermIndexAndNest(idx, m_nesting++);
        out.print("ParenthesesSubpatternOnceBegin");
        dumpCaptured(term);
        dumpInverted(term);
        dumpMatchDirection(term);
        dumpInputPosition(term);
        dumpFrameLocation(term);
        break;
    case ByteTerm::Type::ParenthesesSubpatternOnceEnd:
        outputTermIndexAndNest(idx, --m_nesting);
        out.print("ParenthesesSubpatternOnceEnd");
        dumpCaptured(term);
        dumpInverted(term);
        dumpMatchDirection(term);
        dumpInputPosition(term);
        dumpFrameLocation(term);
        break;
    case ByteTerm::Type::ParenthesesSubpatternTerminalBegin:
        outputTermIndexAndNest(idx, m_nesting++);
        out.print("ParenthesesSubpatternTerminalBegin");
        dumpInverted(term);
        dumpMatchDirection(term);
        dumpInputPosition(term);
        dumpFrameLocation(term);
        break;
    case ByteTerm::Type::ParenthesesSubpatternTerminalEnd:
        outputTermIndexAndNest(idx, --m_nesting);
        out.print("ParenthesesSubpatternTerminalEnd");
        dumpInverted(term);
        dumpMatchDirection(term);
        dumpInputPosition(term);
        dumpFrameLocation(term);
        break;
    case ByteTerm::Type::ParentheticalAssertionBegin:
        outputTermIndexAndNest(idx, m_nesting++);
        out.print("ParentheticalAssertionBegin");
        dumpInverted(term);
        dumpMatchDirection(term);
        out.print(" uncheck ", term.inputPosition, term.parentMatchDirection() == Backward ? " backward" : "");
        dumpFrameLocation(term);
        break;
    case ByteTerm::Type::ParentheticalAssertionEnd:
        outputTermIndexAndNest(idx, --m_nesting);
        out.print("ParentheticalAssertionEnd");
        dumpInverted(term);
        dumpMatchDirection(term);
        dumpInputPosition(term);
        dumpFrameLocation(term);
        break;
    case ByteTerm::Type::CheckInput:
        outputTermIndexAndNest(idx, m_nesting);
        out.print("CheckInput ", term.checkInputCount);
        dumpMatchDirection(term);
        break;
    case ByteTerm::Type::DotStarEnclosure:
        outputTermIndexAndNest(idx, m_nesting);
        out.print("DotStarEnclosure");
        break;
    }
}

void ByteTermDumper::dumpDisjunction(ByteDisjunction* disjunction, unsigned nesting)
{
    PrintStream& out = WTF::dataFile();

    unsigned savedLineIndent = m_lineIndent;
    if (!nesting) {
        out.printf("ByteDisjunction(%p):\n", disjunction);
        m_recursiveDump = true;
        m_nesting = 1;
    } else
        m_lineIndent = nesting - 1;

    for (size_t idx = 0; idx < disjunction->terms.size(); ++idx) {
        ByteTerm term = disjunction->terms[idx];

        dumpTerm(idx, term);

        if (term.type != ByteTerm::Type::ParenthesesSubpattern)
            out.print("\n");
    }

    m_lineIndent = savedLineIndent;
}

std::unique_ptr<BytecodePattern> byteCompile(YarrPattern& pattern, BumpPointerAllocator* allocator, ErrorCode& errorCode, ConcurrentJSLock* lock)
{
    return ByteCompiler(pattern).compile(allocator, lock, errorCode);
}

unsigned interpret(BytecodePattern* bytecode, StringView input, unsigned start, unsigned* output)
{
    SuperSamplerScope superSamplerScope(false);
    if (input.is8Bit())
        return Interpreter<Latin1Character>(bytecode, output, input.span8(), start).interpret();
    return Interpreter<char16_t>(bytecode, output, input.span16(), start).interpret();
}

// These should be the same for both char16_t & Latin1Character.
static_assert(sizeof(BackTrackInfoPatternCharacter) == (YarrStackSpaceForBackTrackInfoPatternCharacter * sizeof(uintptr_t)));
static_assert(sizeof(BackTrackInfoCharacterClass) == (YarrStackSpaceForBackTrackInfoCharacterClass * sizeof(uintptr_t)));
static_assert(sizeof(BackTrackInfoBackReference) == (YarrStackSpaceForBackTrackInfoBackReference * sizeof(uintptr_t)));
static_assert(sizeof(BackTrackInfoAlternative) == (YarrStackSpaceForBackTrackInfoAlternative * sizeof(uintptr_t)));
static_assert(sizeof(BackTrackInfoParentheticalAssertion) == (YarrStackSpaceForBackTrackInfoParentheticalAssertion * sizeof(uintptr_t)));
static_assert(sizeof(BackTrackInfoParenthesesOnce) == (YarrStackSpaceForBackTrackInfoParenthesesOnce * sizeof(uintptr_t)));
static_assert(sizeof(BackTrackInfoParenthesesTerminal) == (YarrStackSpaceForBackTrackInfoParenthesesTerminal * sizeof(uintptr_t)));
static_assert(sizeof(Interpreter<char16_t>::BackTrackInfoParentheses) <= (YarrStackSpaceForBackTrackInfoParentheses * sizeof(uintptr_t)));

}

WTF_ALLOW_UNSAFE_BUFFER_USAGE_END
