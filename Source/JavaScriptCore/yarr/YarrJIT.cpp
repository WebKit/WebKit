/*
 * Copyright (C) 2009-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2019-2026 the V8 project authors. All rights reserved.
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
#include "YarrJIT.h"

#include "AllowMacroScratchRegisterUsage.h"
#include "CCallHelpers.h"
#include "LinkBuffer.h"
#include "Options.h"
#include "ProbeContext.h"
#include "JITThunks.h"
#include "VM.h"
#include "Yarr.h"
#include "YarrCanonicalize.h"
#include "YarrDisassembler.h"
#include "YarrJITRegisters.h"
#include "YarrMatchingContextHolder.h"
#include <wtf/ASCIICType.h>
#include <wtf/BitVector.h>
#include <wtf/HexNumber.h>
#include <wtf/ListDump.h>
#include <wtf/MathExtras.h>
#include <wtf/RecursableLambda.h>
#include <wtf/SegmentedVector.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>

WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN

#if ENABLE(YARR_JIT)

namespace JSC::Yarr {
namespace YarrJITInternal {
static constexpr bool verbose = false;
}

static constexpr int32_t errorCodePoint = -1;

static MacroAssemblerCodeRef<JITThunkPtrTag> tryReadUnicodeCharSlowThunkGenerator(VM&);

JSC_DECLARE_NOEXCEPT_JIT_OPERATION(operationAreUCS2CanonicallyEquivalent, bool, (char16_t, char16_t));
JSC_DECLARE_NOEXCEPT_JIT_OPERATION(operationAreUnicodeCanonicallyEquivalent, bool, (char32_t, char32_t));

static MacroAssemblerCodeRef<JITThunkPtrTag> areUCS2CanonicallyEquivalentThunkGenerator(VM&);
static MacroAssemblerCodeRef<JITThunkPtrTag> areUnicodeCanonicallyEquivalentThunkGenerator(VM&);

// Since the canonical equivalence thunk generators need to be static,
// we set the incoming argument registers to the thunks here and ASSERT at runtime
// that they match.
#if CPU(ARM64)
static constexpr GPRReg areCanonicallyEquivalentCharArgReg = ARM64Registers::x6;
static constexpr GPRReg areCanonicallyEquivalentPattCharArgReg = ARM64Registers::x7;
#elif CPU(X86_64)
static constexpr GPRReg areCanonicallyEquivalentCharArgReg = X86Registers::eax;
static constexpr GPRReg areCanonicallyEquivalentPattCharArgReg = X86Registers::r9;

// The thunk code assumes that we return the result to areCanonicallyEquivalentCharArgReg.
static_assert(areCanonicallyEquivalentCharArgReg == GPRInfo::returnValueGPR);
#endif

WTF_MAKE_TZONE_ALLOCATED_IMPL(BoyerMooreBitmap);
WTF_MAKE_TZONE_ALLOCATED_IMPL(BoyerMooreFastCandidates);
WTF_MAKE_TZONE_ALLOCATED_IMPL(YarrBoyerMooreData);
WTF_MAKE_TZONE_ALLOCATED_IMPL(YarrCodeBlock);

#if CPU(ARM64E)
JSC_ANNOTATE_JIT_OPERATION_RETURN(vmEntryToYarrJITAfter);
#endif

// We should pick the less frequently appearing character as a BM search's anchor to make BM search more and more efficient.
// This class takes some samples from the passed subject string to put weight on characters so that we can pick an optimal one adaptively.
class SubjectSampler {
public:
    static constexpr unsigned sampleSize = 128;

    explicit SubjectSampler(CharSize charSize)
        : m_is8Bit(charSize == CharSize::Char8)
    {
    }

    NODELETE int32_t frequency(char16_t character) const
    {
        if (!m_size)
            return 1;
        return static_cast<int32_t>(m_samples[character & BoyerMooreBitmap::mapMask]) * sampleSize / m_size;
    }

    void sample(StringView string)
    {
        unsigned half = string.length() > sampleSize ? (string.length() - sampleSize) / 2 : 0;
        unsigned end = std::min(string.length(), half + sampleSize);
        if (string.is8Bit()) {
            auto characters8 = string.span8();
            for (unsigned i = half; i < end; ++i)
                add(characters8[i]);
        } else {
            auto characters16 = string.span16();
            for (unsigned i = half; i < end; ++i)
                add(characters16[i]);
        }
    }

    void dump() const
    {
        dataLogLn("Sampling Results size:(", m_size, ")");
        for (unsigned i = 0; i < BoyerMooreBitmap::mapSize; ++i)
            dataLogLn("    [", makeStringImpl(pad(' ', 3, i)), "] ", m_samples[i]);
    }

    NODELETE bool is8Bit() const { return m_is8Bit; }

private:
    inline void add(char16_t character)
    {
        ++m_size;
        ++m_samples[character & BoyerMooreBitmap::mapMask];
    }

    std::array<uint8_t, BoyerMooreBitmap::mapSize> m_samples { };
    uint8_t m_size { };
    bool m_is8Bit { true };
};

void BoyerMooreFastCandidates::dump(PrintStream& out) const
{
    if (!isValid()) {
        out.print("isValid:(false)");
        return;
    }
    out.print("isValid:(true),characters:(", listDump(m_characters), ")");
}

class BoyerMooreInfo {
    WTF_MAKE_NONCOPYABLE(BoyerMooreInfo);
    WTF_MAKE_TZONE_ALLOCATED(BoyerMooreInfo);
public:
    static constexpr unsigned maxLength = 32;

    explicit BoyerMooreInfo(CharSize charSize, unsigned length)
        : m_characters(length)
        , m_charSize(charSize)
    {
        ASSERT(this->length() <= maxLength);
    }

    NODELETE unsigned length() const { return m_characters.size(); }
    NODELETE void shortenLength(unsigned length)
    {
        if (length <= this->length())
            m_characters.shrink(length);
    }

    void set(unsigned index, char32_t character)
    {
        m_characters[index].add(m_charSize, character);
    }

    void setAll(unsigned index)
    {
        m_characters[index].setAll();
    }

    void addCharacters(unsigned index, const Vector<char32_t>& characters)
    {
        m_characters[index].addCharacters(m_charSize, characters);
    }

    void addRanges(unsigned index, const Vector<CharacterRange>& range)
    {
        m_characters[index].addRanges(m_charSize, range);
    }

    NODELETE static UniqueRef<BoyerMooreInfo> create(CharSize charSize, unsigned length)
    {
        return makeUniqueRef<BoyerMooreInfo>(charSize, length);
    }

    std::optional<std::tuple<unsigned, unsigned>> findWorthwhileCharacterSequenceForLookahead(const SubjectSampler&) const;
    std::tuple<BoyerMooreBitmap::Map, BoyerMooreFastCandidates> createCandidateBitmap(unsigned begin, unsigned end) const;

    void dump(PrintStream&) const;

private:
    std::tuple<int32_t, unsigned, unsigned> findBestCharacterSequence(const SubjectSampler&, unsigned numberOfCandidatesLimit) const;

    Vector<BoyerMooreBitmap> m_characters;
    CharSize m_charSize;
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(BoyerMooreInfo);

std::tuple<int32_t, unsigned, unsigned> BoyerMooreInfo::findBestCharacterSequence(const SubjectSampler& sampler, unsigned numberOfCandidatesLimit) const
{
    int32_t biggestPoint = INT32_MIN;
    unsigned beginResult = 0;
    unsigned endResult = 0;
    for (unsigned index = 0; index < length();) {
        while (index < length() && m_characters[index].count() > numberOfCandidatesLimit)
            ++index;
        if (index == length())
            break;
        unsigned begin = index;
        BoyerMooreBitmap::Map map { };
        for (; index < length() && m_characters[index].count() <= numberOfCandidatesLimit; ++index)
            map.merge(m_characters[index].map());

        int32_t frequency = 0;
        map.forEachSetBit([&](unsigned index) {
            frequency += sampler.frequency(index);
        });

        // Cutoff at 50%. If we could encounter the character more than 50%, then BM search would be useless probably.
        int32_t matchingProbability = (BoyerMooreBitmap::mapSize / 2) - frequency;
        int32_t point = (index - begin) * matchingProbability;
        if (point > biggestPoint) {
            biggestPoint = point;
            beginResult = begin;
            endResult = index;
        }
    }
    return std::tuple { biggestPoint, beginResult, endResult };
}

std::optional<std::tuple<unsigned, unsigned>> BoyerMooreInfo::findWorthwhileCharacterSequenceForLookahead(const SubjectSampler& sampler) const
{
    // If candiates-per-character becomes larger, then sequence is not profitable since this sequence will match against
    // too many characters. But if we limit candiates-per-character smaller, it is possible that we only find very short
    // character sequence. We start with low limit, then enlarging the limit to find more and more profitable
    // character sequence.
    int32_t biggestPoint = INT32_MIN;
    unsigned begin = 0;
    unsigned end = 0;
    constexpr unsigned maxCandidatesPerCharacter = 32;
    static_assert(maxCandidatesPerCharacter < BoyerMooreBitmap::mapSize);
    for (unsigned limit = 4; limit < maxCandidatesPerCharacter; limit *= 2) {
        auto [newPoint, newBegin, newEnd] = findBestCharacterSequence(sampler, limit);
        if (newPoint > biggestPoint) {
            biggestPoint = newPoint;
            begin = newBegin;
            end = newEnd;
        }
    }
    if (biggestPoint < 0)
        return std::nullopt;
    return std::tuple { begin, end };
}

std::tuple<BoyerMooreBitmap::Map, BoyerMooreFastCandidates> BoyerMooreInfo::createCandidateBitmap(unsigned begin, unsigned end) const
{
    BoyerMooreBitmap::Map map { };
    BoyerMooreFastCandidates charactersFastPath;
    for (unsigned index = begin; index < end; ++index) {
        auto& bmBitmap = m_characters[index];
        map.merge(bmBitmap.map());
        charactersFastPath.merge(bmBitmap.charactersFastPath());
    }
    return std::tuple { WTF::move(map), WTF::move(charactersFastPath) };
}

void BoyerMooreInfo::dump(PrintStream& out) const
{
    out.println("BoyerMooreInfo size:(", m_characters.size(), ")");
    unsigned index = 0;
    for (auto& map : m_characters)
        out.println("    [", makeStringImpl(pad(' ', 3, index++)), "] ", map);
}

void BoyerMooreBitmap::dump(PrintStream& out) const
{
    out.print(m_map);
}

// SIMD multi-pattern search info for alternation patterns.
// For patterns like /agggtaaa|tttaccct/i, extracts the first 4 bytes of each alternative
// and creates masks for parallel SIMD comparison across multiple starting positions.
//
// Load input at 4 offsets (0,1,2,3), apply mask, compare as 4-byte words.
// This checks 4 consecutive starting positions per 16-byte SIMD register.
//
// FIXME: Currently we are only supporting 2 alternative cases at first, aligned to V8's optimization.
// We will extend it to 1 and 3 later.
struct MaskedAlternativeInfo {
private:
    WTF_MAKE_TZONE_ALLOCATED(MaskedAlternativeInfo);
public:

    static constexpr unsigned maxAlternatives = 2; // Support 2 alternatives initially
    static constexpr unsigned patternBytes = 4; // Match first 4 bytes
    static constexpr unsigned thresholdForDistinctCharacters = 16;

    // Per-alternative pattern data
    struct Alternative {
        uint32_t chars { 0 }; // First 4 bytes as little-endian uint32
        uint32_t mask { 0 }; // Mask for case-insensitive matching (0xFF = exact, 0xDF = case-insensitive)
    };

    std::array<Alternative, maxAlternatives> alternatives { };
    unsigned numAlternatives { 0 };
    uint32_t minPatternLength { 0 }; // Minimum length across alternatives

    // Compute mask and char value for a character class that makes all members equivalent
    // Returns false if the class is too complex (e.g., ranges spanning many bits, inverted class)
    static bool computeMaskForCharacterClass(const CharacterClass& charClass, bool ignoreCase, uint8_t& outChar, uint8_t& outMask)
    {
        // Don't handle inverted classes or classes with ranges for now
        // Only handle simple character sets like [acg] or [cgt]
        if (charClass.m_matches8.isEmpty())
            return false;
        if (!charClass.m_ranges8.isEmpty())
            return false;
        if (!charClass.m_matches32.isEmpty() || !charClass.m_ranges32.isEmpty())
            return false;

        // Collect all characters (and their case variants if ignoreCase)
        Vector<uint8_t, 32> chars;
        for (char32_t ch : charClass.m_matches8) {
            if (!isASCII(ch))
                return false; // ASCII only

            if (ignoreCase && isASCIIAlpha(ch)) {
                chars.append(toASCIILower(static_cast<uint8_t>(ch)));
                chars.append(toASCIIUpper(static_cast<uint8_t>(ch)));
            } else
                chars.append(static_cast<uint8_t>(ch));

            if (chars.size() > thresholdForDistinctCharacters)
                return false;
        }

        if (chars.isEmpty() || chars.size() > thresholdForDistinctCharacters)
            return false;

        // Compute XOR of all differing bits
        uint8_t differingBits = 0;
        for (unsigned i = 1; i < chars.size(); ++i)
            differingBits |= (chars[0] ^ chars[i]);

        // Mask clears all differing bits
        outMask = ~differingBits;

        // The character value is any character ANDed with the mask (they all produce the same result)
        outChar = chars[0] & outMask;

        return true;
    }

    // Create from a disjunction with exactly 2 fixed alternatives
    // Returns invalid info if the pattern doesn't qualify for this optimization
    static std::optional<MaskedAlternativeInfo> create(const PatternDisjunction& disjunction, bool ignoreCase, CharSize charSize)
    {
        MaskedAlternativeInfo info;

        // Only support Latin1 (8-bit) for now
        if (charSize != CharSize::Char8)
            return std::nullopt;

        // Need exactly 2 alternatives
        auto& alternatives = disjunction.m_alternatives;
        if (alternatives.size() != maxAlternatives)
            return std::nullopt;

        // Both alternatives must have at least 4 characters and be fixed-size
        info.minPatternLength = UINT32_MAX;
        for (unsigned i = 0; i < maxAlternatives; ++i) {
            const PatternAlternative* alt = alternatives[i].get();
            if (!alt->m_hasFixedSize)
                return std::nullopt;
            if (alt->m_minimumSize < patternBytes)
                return std::nullopt;
            info.minPatternLength = std::min(info.minPatternLength, alt->m_minimumSize);

            // Extract first 4 characters - can be simple characters or character classes
            uint32_t chars = 0;
            uint32_t mask = 0;
            unsigned charIndex = 0;
            for (const PatternTerm& term : alt->m_terms) {
                if (charIndex >= patternBytes)
                    break;
                if (term.quantityType != QuantifierType::FixedCount || term.quantityMinCount != 1)
                    return std::nullopt; // No quantifiers

                uint8_t byteChar = 0;
                uint8_t byteMask = 0xFF;

                if (term.type == PatternTerm::Type::PatternCharacter) {
                    char32_t ch = term.patternCharacter;
                    if (!isASCII(ch))
                        return std::nullopt; // ASCII only for now

                    byteChar = static_cast<uint8_t>(ch);
                    // Mask: 0xDF for case-insensitive letters, 0xFF for exact match
                    if (ignoreCase && isASCIIAlpha(ch))
                        byteMask = 0xDF; // Clear bit 5 to normalize case
                } else if (term.type == PatternTerm::Type::CharacterClass) {
                    // Handle character class by computing a mask that makes all members equivalent
                    if (term.m_invert)
                        return std::nullopt; // Don't handle inverted classes
                    if (!computeMaskForCharacterClass(*term.characterClass, ignoreCase, byteChar, byteMask))
                        return std::nullopt; // Class too complex
                } else
                    return std::nullopt; // Unsupported term type

                // Build the 4-byte pattern (little-endian)
                chars |= static_cast<uint32_t>(byteChar) << (charIndex * 8);
                mask |= static_cast<uint32_t>(byteMask) << (charIndex * 8);

                ++charIndex;
            }

            if (charIndex < patternBytes)
                return std::nullopt; // Not enough characters

            info.alternatives[i].chars = chars;
            info.alternatives[i].mask = mask;
        }

        info.numAlternatives = 2;
        return info;
    }
};
WTF_MAKE_TZONE_ALLOCATED_IMPL(MaskedAlternativeInfo);

static constexpr MacroAssembler::TrustedImm32 surrogateTagMask = MacroAssembler::TrustedImm32(0xfc00fc00);
static constexpr MacroAssembler::TrustedImm32 surrogatePairTags = MacroAssembler::TrustedImm32(0xdc00d800);
static constexpr MacroAssembler::TrustedImm32 surrogateTagShiftedRight11 = MacroAssembler::TrustedImm32(0xd800 >> 11);

static void tryReadUnicodeCharImpl(VM& vm, CCallHelpers& jit, MacroAssembler::RegisterID resultReg)
{
    MacroAssembler::JumpList slowCases;
    MacroAssembler::JumpList done;

    YarrJITDefaultRegisters regs;

    if (resultReg != regs.regT0)
        jit.swap(regs.regT0, resultReg);

    // A code unit that is not a surrogate is a BMP code point on its own.
    jit.load16Unaligned(MacroAssembler::Address(regs.regUnicodeInputAndTrail), resultReg);
    jit.urshift32(resultReg, MacroAssembler::TrustedImm32(11), regs.unicodeAndSubpatternIdTemp);
    done.append(jit.branch32(MacroAssembler::NotEqual, regs.unicodeAndSubpatternIdTemp, surrogateTagShiftedRight11));

    // The first character is a surrogate. Check if we can read the trailing code unit as well.
    jit.add64(MacroAssembler::TrustedImm32(4), regs.regUnicodeInputAndTrail, regs.unicodeAndSubpatternIdTemp);
    slowCases.append(jit.branchPtr(MacroAssembler::Above, regs.unicodeAndSubpatternIdTemp, regs.endOfStringAddress));

    // Load the pair. If it is a proper surrogate pair, compute the non-BMP codepoint.
    jit.load32(MacroAssembler::Address(regs.regUnicodeInputAndTrail), resultReg);
    jit.and32(surrogateTagMask, resultReg, regs.unicodeAndSubpatternIdTemp);
    slowCases.append(jit.branch32(MacroAssembler::NotEqual, regs.unicodeAndSubpatternIdTemp, surrogatePairTags));

    // Create the UTF32 character from the surrogate pair.
#if CPU(ARM64)
    jit.urshift32(resultReg, MacroAssembler::TrustedImm32(16), regs.unicodeAndSubpatternIdTemp);
    jit.insertBitField32(resultReg, MacroAssembler::TrustedImm32(10), MacroAssembler::TrustedImm32(10), regs.unicodeAndSubpatternIdTemp);
    jit.add32(MacroAssembler::TrustedImm32(0x10000), regs.unicodeAndSubpatternIdTemp, resultReg);
#else
    jit.and32(MacroAssembler::TrustedImm32(0xffff), resultReg, regs.unicodeAndSubpatternIdTemp);
    jit.lshift32(MacroAssembler::TrustedImm32(10), regs.unicodeAndSubpatternIdTemp);
    jit.urshift32(resultReg, MacroAssembler::TrustedImm32(16), resultReg);
    jit.getEffectiveAddress(MacroAssembler::BaseIndex(regs.unicodeAndSubpatternIdTemp, resultReg, MacroAssembler::TimesOne, -U16_SURROGATE_OFFSET), resultReg);
#endif

    done.append(jit.jump());

    slowCases.link(&jit);
    jit.nearCallThunk(CodeLocationLabel { vm.getCTIStub(tryReadUnicodeCharSlowThunkGenerator).template retaggedCode<NoPtrTag>() });
    done.link(&jit);

    if (resultReg != regs.regT0)
        jit.swap(regs.regT0, resultReg);
}

static void tryReadUnicodeCharSlowImpl(CCallHelpers& jit)
{
    MacroAssembler::JumpList bmpOnly;
    MacroAssembler::JumpList isBMP;
    MacroAssembler::JumpList notSurrogatePair;
    MacroAssembler::JumpList checkForDanglingSurrogates;
    MacroAssembler::JumpList bmpDone;
    MacroAssembler::JumpList haveResult;

    YarrJITDefaultRegisters regs;

    // Slow path for tryReadUnicodeCharImpl. Handles edge cases like dangling surrogates.
    // Its "calling convention" is unconventional.
    // It assumes the following registers are already populated with these values:
    // regs.regUnicodeInputAndTrail is the string address to start reading from.
    // regs.input contains the pointer of the beginning of the string.
    // regs.endOfStringAddress contains the address one past the end of the string.
    // For architectures that put the surrogate masks and tags in registers,
    // regs.surrogateTagMask contains 0xfc00fc00 and regs.surrogatePairTags contains 0xdc00d800.
    // regs.unicodeAndSubpatternIdTemp is used as a temporary.
    // The result is returned via regs.regT0.

    auto resultReg = regs.regT0;

    // Check if we can read two UTF-16 characters at once.
    jit.add64(MacroAssembler::TrustedImm32(4), regs.regUnicodeInputAndTrail, regs.unicodeAndSubpatternIdTemp);
    bmpOnly.append(jit.branchPtr(MacroAssembler::Above, regs.unicodeAndSubpatternIdTemp, regs.endOfStringAddress));

    // Load and try to process two UTF-16 characters.
    // If they are a proper surrogate pair, compute the non-BMP codepoint.
    jit.load32(MacroAssembler::Address(regs.regUnicodeInputAndTrail), resultReg);
#if CPU(ARM64)
    jit.and32AndSetFlags(surrogateTagMask, resultReg, regs.unicodeAndSubpatternIdTemp);
    isBMP.append(jit.branch(MacroAssembler::Zero));
#else
    jit.and32(surrogateTagMask, resultReg, regs.unicodeAndSubpatternIdTemp);
    isBMP.append(jit.branch32(MacroAssembler::Equal, regs.unicodeAndSubpatternIdTemp, MacroAssembler::TrustedImm32(0)));
#endif

    // if it is surrogate pair, we already handled it in the inlined code.

    // Check if we can return the dangling surrogate or if it is part of a valid pair where the leading surrogate
    // that is offset one character before the load pointer.
    jit.and32(MacroAssembler::TrustedImm32(0xffff), regs.unicodeAndSubpatternIdTemp);
    // If it is a leading surrogate, the check above proved that it wasn't followed by a trailing surrogate.
    // If so fall through, otherwise perform other dangling checks.
    checkForDanglingSurrogates.append(jit.branch32(MacroAssembler::Equal, regs.unicodeAndSubpatternIdTemp, MacroAssembler::TrustedImm32(0xdc00)));

    isBMP.link(jit);
    jit.and32(MacroAssembler::TrustedImm32(0xffff), resultReg);

    jit.ret();

    checkForDanglingSurrogates.link(&jit);
    // Remove the second character that we loaded.
    jit.and32(MacroAssembler::TrustedImm32(0xffff), resultReg);
    MacroAssembler::Label checkForDanglingSurrogatesLabel(&jit);

    // Can ew read the prior character?
    jit.subPtr(MacroAssembler::TrustedImm32(2), regs.regUnicodeInputAndTrail);
    // If not, we branch to return the dangling surrogate.
    bmpDone.append(jit.branchPtr(MacroAssembler::Below, regs.regUnicodeInputAndTrail, regs.input));

    // Load the prior character and check if it is a leading surrogate.
    jit.load16Unaligned(MacroAssembler::Address(regs.regUnicodeInputAndTrail), regs.regUnicodeInputAndTrail);
    jit.and32(surrogateTagMask, regs.regUnicodeInputAndTrail, regs.unicodeAndSubpatternIdTemp);
    // It wasn't a leading surrogate, so return the original dangling surrogate.
    bmpDone.append(jit.branch32(MacroAssembler::NotEqual, regs.unicodeAndSubpatternIdTemp, MacroAssembler::TrustedImm32(0xd800)));

    // The prior characters was a leading surrogate, Ecma262 says that this is an error, so return the error code point.
    jit.move(MacroAssembler::TrustedImm32(errorCodePoint), resultReg);
    bmpDone.append(jit.jump());

    bmpOnly.link(&jit);
    // Can't read two characters, then just read one.
    jit.load16Unaligned(MacroAssembler::Address(regs.regUnicodeInputAndTrail), resultReg);

    // Is the character a trailing surrogate?
    jit.and32(surrogateTagMask, resultReg, regs.unicodeAndSubpatternIdTemp);
    // If so, branch back to handle the possibility that we loaded the second surrogate of a proper pair.
    jit.branch32(MacroAssembler::Equal, regs.unicodeAndSubpatternIdTemp, MacroAssembler::TrustedImm32(0xdc00)).linkTo(checkForDanglingSurrogatesLabel, jit);

    bmpDone.link(&jit);

    haveResult.link(&jit);
}

template<class YarrJITRegs = YarrJITDefaultRegisters>
class YarrGenerator final : public YarrJITInfo {
    class MatchTargets {
    public:
        enum class PreferredTarget : uint8_t {
            NoPreference = 0,
            PreferMatchSucceeded = 1,
            MatchFailFallThrough = PreferMatchSucceeded,
            PreferMatchFailed = 2,
            MatchSuccessFallThrough = PreferMatchFailed
        };

        MatchTargets(PreferredTarget preferredTarget = PreferredTarget::NoPreference)
            : m_preferredTarget(preferredTarget)
        { }

        MatchTargets(MacroAssembler::JumpList& matchDest)
            : m_matchSucceededTargets(&matchDest)
            , m_preferredTarget(PreferredTarget::PreferMatchSucceeded)
        { }

        MatchTargets(MacroAssembler::JumpList& compareDest, PreferredTarget preferredTarget)
            : m_preferredTarget(preferredTarget)
        {
            if (preferredTarget == PreferredTarget::PreferMatchFailed)
                m_matchFailedTargets = &compareDest;
            else
                m_matchSucceededTargets  = &compareDest;
        }

        MatchTargets(MacroAssembler::JumpList& matchDest, MacroAssembler::JumpList& failDest, PreferredTarget preferredTarget = PreferredTarget::NoPreference)
            : m_matchSucceededTargets(&matchDest)
            , m_matchFailedTargets(&failDest)
            , m_preferredTarget(preferredTarget)
        { }

        NODELETE PreferredTarget preferredTarget()
        {
            return m_preferredTarget;
        }

        NODELETE bool hasSucceedTarget()
        {
            return m_matchSucceededTargets != nullptr;
        }

        NODELETE bool hasFailedTarget()
        {
            return m_matchFailedTargets != nullptr;
        }

        NODELETE MacroAssembler::JumpList& matchSucceeded() { return *m_matchSucceededTargets; }
        NODELETE MacroAssembler::JumpList& matchFailed() { return *m_matchFailedTargets; }

        void appendSucceeded(MacroAssembler::Jump jump)
        {
            ASSERT(m_matchSucceededTargets != nullptr);
            m_matchSucceededTargets->append(jump);
        }

        void appendFailed(MacroAssembler::Jump jump)
        {
            ASSERT(m_matchFailedTargets != nullptr);
            m_matchFailedTargets->append(jump);
        }

    private:
        MacroAssembler::JumpList* m_matchSucceededTargets { nullptr };
        MacroAssembler::JumpList* m_matchFailedTargets { nullptr };
        PreferredTarget m_preferredTarget;
    };

    struct ParenContextSizes {
        size_t m_numSubpatterns;
        size_t m_numDuplicateNamedCaptures;
        size_t m_frameSlots;

        ParenContextSizes(size_t numSubpatterns, size_t numDuplicateNamedCaptures, size_t frameSlots)
            : m_numSubpatterns(numSubpatterns)
            , m_numDuplicateNamedCaptures(numDuplicateNamedCaptures)
            , m_frameSlots(frameSlots)
        {
        }

        NODELETE size_t numSubpatterns() { return m_numSubpatterns; }

        NODELETE size_t numDuplicateNamedCaptures() { return m_numDuplicateNamedCaptures; }

        NODELETE size_t frameSlots() { return m_frameSlots; }
    };

    struct ParenContext {
        struct ParenContext* next;
        struct BeginAndMatchAmount {
            uint32_t begin;
            uint32_t matchAmount;
        } beginAndMatchAmount;
        uintptr_t returnAddress;
        struct Subpatterns {
            unsigned start;
            unsigned end;
        } subpatterns[0];
        unsigned duplicateNamedCaptures[0];
        uintptr_t frameSlots[0];

        NODELETE static size_t sizeFor(ParenContextSizes& parenContextSizes)
        {
            return sizeof(ParenContext) + sizeof(Subpatterns) * parenContextSizes.numSubpatterns() + sizeof(unsigned) * (parenContextSizes.numDuplicateNamedCaptures()) + sizeof(uintptr_t) * parenContextSizes.frameSlots();
        }

        NODELETE static constexpr ptrdiff_t nextOffset()
        {
            return offsetof(ParenContext, next);
        }

        NODELETE static constexpr ptrdiff_t beginOffset()
        {
            return offsetof(ParenContext, beginAndMatchAmount) + offsetof(BeginAndMatchAmount, begin);
        }

        NODELETE static constexpr ptrdiff_t matchAmountOffset()
        {
            return offsetof(ParenContext, beginAndMatchAmount) + offsetof(BeginAndMatchAmount, matchAmount);
        }

        NODELETE static constexpr ptrdiff_t returnAddressOffset()
        {
            return offsetof(ParenContext, returnAddress);
        }

        NODELETE static constexpr ptrdiff_t subpatternOffset(size_t subpattern)
        {
            return offsetof(ParenContext, subpatterns) + (subpattern - 1) * sizeof(Subpatterns);
        }

        NODELETE static constexpr ptrdiff_t duplicateNamedCaptureOffset(ParenContextSizes& parenContextSizes, size_t namedCapture)
        {
            return offsetof(ParenContext, subpatterns) + (parenContextSizes.numSubpatterns()) * sizeof(Subpatterns) + (namedCapture - 1) * sizeof(unsigned);
        }

        NODELETE static ptrdiff_t savedFrameOffset(ParenContextSizes& parenContextSizes)
        {
            return offsetof(ParenContext, subpatterns) + (parenContextSizes.numSubpatterns()) * sizeof(Subpatterns) + (parenContextSizes.numDuplicateNamedCaptures()) * sizeof(unsigned);
        }
    };

    void allocateParenContext(MacroAssembler::RegisterID result)
    {
        m_hitMatchLimit.append(m_jit.branchSub32(MacroAssembler::Zero, MacroAssembler::TrustedImm32(1), m_regs.remainingMatchCount));

        // Try to allocate from freelist first.
        MacroAssembler::Jump allocateFromStack;
        if (m_regs.freelistRegister != InvalidGPRReg) {
            allocateFromStack = m_jit.branchTestPtr(MacroAssembler::Zero, m_regs.freelistRegister);
            m_jit.move(m_regs.freelistRegister, result);
            m_jit.loadPtr(MacroAssembler::Address(m_regs.freelistRegister, ParenContext::nextOffset()), m_regs.freelistRegister);
        } else {
            m_jit.loadPtr(MacroAssembler::Address(m_regs.matchingContext, MatchingContextHolder::offsetOfFreeList()), result);
            allocateFromStack = m_jit.branchTestPtr(MacroAssembler::Zero, result);
            m_jit.transferPtr(MacroAssembler::Address(result, ParenContext::nextOffset()), MacroAssembler::Address(m_regs.matchingContext, MatchingContextHolder::offsetOfFreeList()));
        }
        auto done = m_jit.jump();

        // Freelist is null, allocate from stack.
        allocateFromStack.link(&m_jit);
        size_t parenContextSize = WTF::roundUpToMultipleOf<stackAlignmentBytes()>(ParenContext::sizeFor(m_parenContextSizes));
        m_jit.subPtr(MacroAssembler::stackPointerRegister, MacroAssembler::TrustedImm32(static_cast<int32_t>(parenContextSize)), result);

        m_abortExecution.append(m_jit.branchPtr(MacroAssembler::Above, MacroAssembler::Address(m_regs.matchingContext, MatchingContextHolder::offsetOfStackLimit()), result));
        m_jit.move(result, MacroAssembler::stackPointerRegister);

        done.link(&m_jit);
    }

    void freeParenContext(MacroAssembler::RegisterID headPtrRegister)
    {
        if (m_regs.freelistRegister != InvalidGPRReg) {
            m_jit.storePtr(m_regs.freelistRegister, MacroAssembler::Address(headPtrRegister, ParenContext::nextOffset()));
            m_jit.move(headPtrRegister, m_regs.freelistRegister);
        } else {
            m_jit.transferPtr(MacroAssembler::Address(m_regs.matchingContext, MatchingContextHolder::offsetOfFreeList()), MacroAssembler::Address(headPtrRegister, ParenContext::nextOffset()));
            m_jit.storePtr(headPtrRegister, MacroAssembler::Address(m_regs.matchingContext, MatchingContextHolder::offsetOfFreeList()));
        }
    }

    void storeBeginAndMatchAmountToParenContext(MacroAssembler::RegisterID beginGPR, MacroAssembler::RegisterID matchAmountGPR, MacroAssembler::RegisterID parenContextGPR)
    {
        static_assert(ParenContext::beginOffset() + 4 == ParenContext::matchAmountOffset());
        m_jit.storePair32(beginGPR, matchAmountGPR, parenContextGPR, MacroAssembler::TrustedImm32(ParenContext::beginOffset()));
    }

    void loadBeginAndMatchAmountFromParenContext(MacroAssembler::RegisterID parenContextGPR, MacroAssembler::RegisterID beginGPR, MacroAssembler::RegisterID matchAmountGPR)
    {
        static_assert(ParenContext::beginOffset() + 4 == ParenContext::matchAmountOffset());
        m_jit.loadPair32(parenContextGPR, MacroAssembler::TrustedImm32(ParenContext::beginOffset()), beginGPR, matchAmountGPR);
    }

    // Frame slots are copied to/from the ParenContext save area by unrolling (small
    // counts) or by walking a pointer (large counts, to bound generated code size).
#if CPU(ARM64)
    static constexpr unsigned directCopySlotThreshold = 5;

    // Walking copies 16-byte ldp/stp pairs, emitting a runtime loop only once there are
    // enough pairs to amortize its setup; smaller counts are unrolled.
    static constexpr unsigned pairsPerLoopIteration = 4;
    static constexpr unsigned minLoopIterations = 2;
#else
    static constexpr unsigned directCopySlotThreshold = 16;
    static constexpr unsigned slotsPerLoopIteration = 8;
    static_assert(directCopySlotThreshold >= slotsPerLoopIteration);
#endif

    enum class FrameSlotTransfer : bool { Save, Restore };

    // Copy frame slots [firstSlot, lastSlot) between the frame and the ParenContext save area. The
    // save area is indexed relative to firstSlot (i.e. frame slot firstSlot maps to save-area slot
    // 0), so the area only needs to hold m_maxParenContextFrameSize slots. A group's
    // sibling/ancestor slots do not need to be saved.
    //
    // contextGPR is preserved. framePointerGPR and scratchGPR are clobbered in the walking path.
    void emitFrameSlotsTransfer(FrameSlotTransfer direction, MacroAssembler::RegisterID contextGPR, MacroAssembler::RegisterID framePointerGPR, MacroAssembler::RegisterID scratchGPR, unsigned firstSlot, unsigned lastSlot)
    {
        ASSERT(noOverlap(contextGPR, framePointerGPR, scratchGPR, GPRInfo::callFrameRegister));

        if (firstSlot >= lastSlot)
            return;

        bool isSave = direction == FrameSlotTransfer::Save;
        unsigned count = lastSlot - firstSlot;
        const ptrdiff_t contextSaveAreaOffset = ParenContext::savedFrameOffset(m_parenContextSizes);

        auto emitUnrolledCopy = [&](MacroAssembler::Address frame, MacroAssembler::Address context, unsigned slots) {
            for (unsigned index = 0; index < slots; ++index) {
                MacroAssembler::Address frameSlot = frame.withOffset(index * sizeof(uintptr_t));
                MacroAssembler::Address contextSlot = context.withOffset(index * sizeof(uintptr_t));
                if (isSave)
                    m_jit.transferPtr(frameSlot, contextSlot);
                else
                    m_jit.transferPtr(contextSlot, frameSlot);
            }
        };

        // Copy each slot directly if count is less than the threshold.
        if (count < directCopySlotThreshold) {
            emitUnrolledCopy(frameAddress().withOffset(firstSlot * sizeof(uintptr_t)), MacroAssembler::Address(contextGPR, contextSaveAreaOffset), count);
            return;
        }

        const intptr_t framePointerBias = frameAddress().offset + static_cast<intptr_t>(firstSlot) * static_cast<intptr_t>(sizeof(uintptr_t));
        // The save area is base-relative (frame slot firstSlot -> save-area slot 0), so the context
        // pointer starts at the save-area base regardless of firstSlot.
        const intptr_t contextPointerBias = contextSaveAreaOffset;

        m_jit.addPtr(MacroAssembler::TrustedImmPtr(framePointerBias), GPRInfo::callFrameRegister, framePointerGPR);
        m_jit.addPtr(MacroAssembler::TrustedImmPtr(contextPointerBias), contextGPR);
        unsigned walkedSlots = count;

#if CPU(ARM64)
        auto emitCopy = [&](unsigned slots) {
            MacroAssembler::PostIndexAddress frame(framePointerGPR, slots * sizeof(uintptr_t));
            MacroAssembler::PostIndexAddress context(contextGPR, slots * sizeof(uintptr_t));
            auto src = isSave ? frame : context;
            auto dst = isSave ? context : frame;
            if (slots == 2)
                m_jit.transferPair64(src, dst);
            else
                m_jit.transfer64(src, dst);
        };

        unsigned pairCount = count / 2;
        bool hasOddSlot = count & 1;

        unsigned loopIterations = 0;
        unsigned tailPairs = pairCount;
        if (pairCount >= pairsPerLoopIteration * minLoopIterations) {
            loopIterations = pairCount / pairsPerLoopIteration;
            tailPairs = pairCount % pairsPerLoopIteration;
        }

        if (loopIterations) {
            m_jit.move(MacroAssembler::TrustedImm32(loopIterations), scratchGPR);
            MacroAssembler::Label loopHead(&m_jit);
            for (unsigned i = 0; i < pairsPerLoopIteration; ++i)
                emitCopy(2);
            m_jit.branchSub32(MacroAssembler::NonZero, MacroAssembler::TrustedImm32(1), scratchGPR).linkTo(loopHead, &m_jit);
        }
        for (unsigned i = 0; i < tailPairs; ++i)
            emitCopy(2);
        if (hasOddSlot)
            emitCopy(1);
#else
        unsigned tailSlots = count % slotsPerLoopIteration;
        m_jit.move(MacroAssembler::TrustedImm32(count / slotsPerLoopIteration), scratchGPR);
        MacroAssembler::Label loopHead(&m_jit);
        emitUnrolledCopy(MacroAssembler::Address(framePointerGPR), MacroAssembler::Address(contextGPR), slotsPerLoopIteration);
        m_jit.addPtr(MacroAssembler::TrustedImm32(slotsPerLoopIteration * sizeof(uintptr_t)), framePointerGPR);
        m_jit.addPtr(MacroAssembler::TrustedImm32(slotsPerLoopIteration * sizeof(uintptr_t)), contextGPR);
        m_jit.branchSub32(MacroAssembler::NonZero, MacroAssembler::TrustedImm32(1), scratchGPR).linkTo(loopHead, &m_jit);
        emitUnrolledCopy(MacroAssembler::Address(framePointerGPR), MacroAssembler::Address(contextGPR), tailSlots);
        walkedSlots -= tailSlots;
#endif

        // Wind contextGPR back to its incoming value.
        m_jit.subPtr(MacroAssembler::TrustedImmPtr(contextPointerBias + static_cast<intptr_t>(walkedSlots) * static_cast<intptr_t>(sizeof(uintptr_t))), contextGPR);
    }

    // On return matchAmountGPR holds the pre-iteration matchAmount for the caller to increment.
    void saveParenContext(MacroAssembler::RegisterID parenContextReg, MacroAssembler::RegisterID matchAmountGPR, MacroAssembler::RegisterID scratchGPR, unsigned firstSubpattern, unsigned lastSubpattern, unsigned subpatternBaseFrameLocation, bool savesReturnAddress, unsigned lastSlot)
    {
        ASSERT(noOverlap(parenContextReg, matchAmountGPR, scratchGPR, m_regs.index, GPRInfo::callFrameRegister));

        BitVector duplicateNamedCaptureGroups;
        bool hasNamedCaptures = m_pattern.hasDuplicateNamedCaptureGroups();

        // Save only this group's own interior slots [base+4, lastSlot); a group's
        // sibling/ancestor slots are never touched by its iterations, so they do not need to be
        // snapshotted.
        emitFrameSlotsTransfer(FrameSlotTransfer::Save, parenContextReg, matchAmountGPR, scratchGPR, subpatternBaseFrameLocation + YarrStackSpaceForBackTrackInfoParentheses, lastSlot);

        // Save-at-BEGIN: snapshot the pre-iteration index and matchAmount.
        loadFromFrame(subpatternBaseFrameLocation + BackTrackInfoParentheses::matchAmountIndex(), matchAmountGPR);
        storeBeginAndMatchAmountToParenContext(m_regs.index, matchAmountGPR, parenContextReg);
        // returnAddress is only written by multi-alt parens; skip the round-trip otherwise.
        if (savesReturnAddress) {
            m_jit.transferPtr(
                frameAddress().withOffset((subpatternBaseFrameLocation + BackTrackInfoParentheses::returnAddressIndex()) * sizeof(uintptr_t)),
                MacroAssembler::Address(parenContextReg, ParenContext::returnAddressOffset()));
        }
        if (shouldRecordSubpatterns()) {
            for (unsigned subpattern = firstSubpattern; subpattern <= lastSubpattern; subpattern++) {
                m_jit.transfer64(subpatternStartAddress(subpattern), MacroAssembler::Address(parenContextReg, ParenContext::subpatternOffset(subpattern)));
                if (hasNamedCaptures) {
                    unsigned duplicateNamedGroup = m_pattern.m_duplicateNamedGroupForSubpatternId[subpattern];
                    if (duplicateNamedGroup)
                        duplicateNamedCaptureGroups.set(duplicateNamedGroup);
                }
                // Reset nested captures per ECMAScript spec.
                clearSubpattern(subpattern);
            }
            for (unsigned duplicateNamedGroupId : duplicateNamedCaptureGroups) {
                m_jit.transfer32(
                    duplicateNamedGroupAddress(duplicateNamedGroupId),
                    MacroAssembler::Address(parenContextReg, ParenContext::duplicateNamedCaptureOffset(m_parenContextSizes, duplicateNamedGroupId)));
                storeDuplicateNamedGroupSubpatternId(duplicateNamedGroupId, 0);
            }
        }
    }

    // On return matchAmountGPR holds the restored matchAmount, so the caller can use it without reloading from the frame.
    void restoreParenContext(MacroAssembler::RegisterID parenContextReg, MacroAssembler::RegisterID matchAmountGPR, MacroAssembler::RegisterID scratchGPR, unsigned firstSubpattern, unsigned lastSubpattern, unsigned subpatternBaseFrameLocation, bool savesReturnAddress, unsigned lastSlot)
    {
        ASSERT(noOverlap(parenContextReg, matchAmountGPR, scratchGPR, m_regs.index, GPRInfo::callFrameRegister));

        BitVector duplicateNamedCaptureGroups;
        bool hasNamedCaptures = m_pattern.hasDuplicateNamedCaptureGroups();

        // Copy this group's own interior slots back first (this clobbers matchAmountGPR), then load
        // matchAmount into matchAmountGPR so it stays live for the caller.
        emitFrameSlotsTransfer(FrameSlotTransfer::Restore, parenContextReg, matchAmountGPR, scratchGPR, subpatternBaseFrameLocation + YarrStackSpaceForBackTrackInfoParentheses, lastSlot);

        loadBeginAndMatchAmountFromParenContext(parenContextReg, m_regs.index, matchAmountGPR);
        storeToFrame(m_regs.index, subpatternBaseFrameLocation + BackTrackInfoParentheses::beginIndex());
        storeToFrame(matchAmountGPR, subpatternBaseFrameLocation + BackTrackInfoParentheses::matchAmountIndex());
        if (savesReturnAddress) {
            m_jit.transferPtr(
                MacroAssembler::Address(parenContextReg, ParenContext::returnAddressOffset()),
                frameAddress().withOffset((subpatternBaseFrameLocation + BackTrackInfoParentheses::returnAddressIndex()) * sizeof(void*)));
        }
        if (shouldRecordSubpatterns()) {
            for (unsigned subpattern = firstSubpattern; subpattern <= lastSubpattern; subpattern++) {
                m_jit.transfer64(MacroAssembler::Address(parenContextReg, ParenContext::subpatternOffset(subpattern)), subpatternStartAddress(subpattern));
                if (hasNamedCaptures) {
                    unsigned duplicateNamedGroup = m_pattern.m_duplicateNamedGroupForSubpatternId[subpattern];
                    if (duplicateNamedGroup)
                        duplicateNamedCaptureGroups.set(duplicateNamedGroup);
                }
            }
            for (unsigned duplicateNamedGroupId : duplicateNamedCaptureGroups) {
                m_jit.transfer32(
                    MacroAssembler::Address(parenContextReg, ParenContext::duplicateNamedCaptureOffset(m_parenContextSizes, duplicateNamedGroupId)),
                    duplicateNamedGroupAddress(duplicateNamedGroupId));
            }
        }
    }

    NODELETE void optimizeAlternative(PatternAlternative* alternative)
    {
        if (!alternative->m_terms.size())
            return;

        for (unsigned i = 0; i < alternative->m_terms.size() - 1; ++i) {
            PatternTerm& term = alternative->m_terms[i];
            PatternTerm& nextTerm = alternative->m_terms[i + 1];

            // We can move BMP only character classes after fixed character terms.
            // When not decoding surrogate pairs (Char8 mode), only swap if the character class
            // has no non-BMP characters and is not inverted. Otherwise the swapped pattern could
            // be passed to byteCodeCompilePattern (on JIT allocation failure) and then executed
            // against a Char16 string where the changed term order would cause misreads of
            // surrogate pairs. An inverted class like [^a] has BMP-only class data but can match
            // non-BMP characters (variable width in UTF-16), so it must not be swapped either.
            if ((term.type == PatternTerm::Type::CharacterClass)
                && (term.quantityType == QuantifierType::FixedCount)
                && !term.m_invert
                && ((!m_decodeSurrogatePairs && !term.characterClass->hasNonBMPCharacters()) || term.characterClass->hasOneCharacterSize())
                && (nextTerm.type == PatternTerm::Type::PatternCharacter)
                && (nextTerm.quantityType == QuantifierType::FixedCount)) {
                PatternTerm termCopy = term;
                alternative->m_terms[i] = nextTerm;
                alternative->m_terms[i + 1] = termCopy;
            }
        }
    }

    constexpr static unsigned MaximumCharacterClassSizeForBitTest = 8 * sizeof(UCPURegister);
    using CharacterBitSet = WTF::BitSet<MaximumCharacterClassSizeForBitTest>;

    void matchCharacterClassByBitTest(MacroAssembler::RegisterID character, MacroAssembler::RegisterID scratch, MacroAssembler::JumpList& matchDest, char32_t min, char32_t max, CharacterBitSet mask)
    {
        switch (mask.count()) {
        case 0:
            return;
        case 1:
        case 2:
        case 3:
        case 4:
            // If the set is small enough, still defer to a series of branches.
            mask.forEachSetBit([&](size_t value) {
                matchDest.append(m_jit.branch32(MacroAssembler::Equal, character, MacroAssembler::TrustedImm32(min + value)));
                return IterationStatus::Continue;
            });
            break;
        default: {
            // Otherwise, actually perform the bit test.
            m_jit.sub32(character, MacroAssembler::Imm32(static_cast<unsigned>(min)), scratch);
            MacroAssembler::Jump notInVector = m_jit.branch32(MacroAssembler::Above, scratch, MacroAssembler::TrustedImm32(max - min));
            m_jit.lshift64(MacroAssembler::TrustedImm32(1), scratch, scratch);
            matchDest.append(m_jit.branchTest64(MacroAssembler::NonZero, scratch, MacroAssembler::TrustedImm64(mask.storage()[0])));
            notInVector.link(&m_jit);
        }
        }
    }

    void matchCharacterClassSet(MacroAssembler::RegisterID character, MacroAssembler::RegisterID scratch, MacroAssembler::JumpList& matchDest, std::span<const char32_t> matches)
    {
        if (matches.empty())
            return;

        if (matches.size() == 1) {
            matchDest.append(m_jit.branch32(MacroAssembler::Equal, character, MacroAssembler::Imm32(static_cast<unsigned>(matches.front()))));
            return;
        }

        // If we have multiple matches close together (not necessarily contiguous), we
        // can try a biased bitmask - subtract the minimum match from the character,
        // then see if it's present in a precomputed mask. We keep the bitset size quite
        // small in order to keep it easy to materialize - this approach lets us avoid
        // a load or lookup table in favor of just masking against an immediate.

        char32_t min = matches.front();
        char32_t max = matches.back();
        ASSERT(max > min);
        if ((max - min) < MaximumCharacterClassSizeForBitTest) {
            CharacterBitSet mask;
            for (char32_t character : matches)
                mask.set(character - min);
            matchCharacterClassByBitTest(character, scratch, matchDest, min, max, mask);
            return;
        }

        // We have too many matches to handle in a single set, but we may be able to
        // recursively group some of our matches together. Worst case, we just do a
        // character-by-character match. Greedily matching is potentially suboptimal,
        // but I doubt worth spending time doing better.

        size_t lastStart = 0;
        for (size_t index = 1; index < matches.size(); ++index) {
            if ((matches[index] - matches[lastStart]) >= MaximumCharacterClassSizeForBitTest) {
                matchCharacterClassSet(character, scratch, matchDest, matches.subspan(lastStart, index - lastStart));
                lastStart = index;
            }
        }
        if (lastStart < matches.size())
            matchCharacterClassSet(character, scratch, matchDest, matches.subspan(lastStart));
    }

    void matchCharacterClassRange(MacroAssembler::RegisterID character, MacroAssembler::RegisterID scratch, MacroAssembler::JumpList& failures, MacroAssembler::JumpList& matchDest, std::span<const CharacterRange> ranges, std::span<const char32_t> matches, bool& shouldGenerateFailureJump, bool isTopLevel)
    {
        if (ranges.size() == 1 && !matches.size()) {
            matchCharacterClassOnlyOneRange(character, scratch, failures, ranges.front());
            matchDest.append(m_jit.jump());
            shouldGenerateFailureJump = false;
            return;
        }
        ASSERT(ranges.size()); // We could handle this case, but we shouldn't expect to reach here without any ranges.

        // Let's first see if all our ranges and matches neatly fit into a bitvector...
        uint32_t min = ranges.front().begin;
        uint32_t max = ranges.back().end;
        if (matches.size()) {
            min = std::min<uint32_t>(min, matches.front());
            max = std::max<uint32_t>(max, matches.back());
        }
        if ((max - min) < MaximumCharacterClassSizeForBitTest) {
            CharacterBitSet mask;
            for (auto range : ranges) {
                for (char32_t ch = range.begin; ch <= range.end; ++ch)
                    mask.set(ch - min);
            }
            for (auto character : matches)
                mask.set(character - min);
            matchCharacterClassByBitTest(character, scratch, matchDest, min, max, mask);
            return;
        }

        // Otherwise, binary search the ranges and matches. We still want to take advantage of a bitvector test
        // if possible, so we greedily add ranges to the median as long as we fit within the bit test size.
        unsigned whichFirst = ranges.size() >> 1;
        unsigned whichLast = whichFirst;
        char32_t lo = ranges[whichFirst].begin;
        char32_t hi = ranges[whichLast].end;
        while (whichLast < ranges.size() - 1) {
            char32_t nextHi = ranges[whichLast + 1].end;
            if (nextHi - lo < MaximumCharacterClassSizeForBitTest) {
                whichLast++;
                hi = nextHi;
            } else
                break;
        }

        // First, explore any matches below the minimum of the current range.
        unsigned smallerMatchCount = 0;
        while (smallerMatchCount < matches.size() && matches[smallerMatchCount] < lo)
            smallerMatchCount++;

        // Otherwise, explore any matches beyond the maximum of the current range.
        unsigned higherMatchStart = smallerMatchCount;
        while (higherMatchStart < matches.size() && matches[higherMatchStart] <= hi)
            higherMatchStart++;

        if (whichFirst) {
            MacroAssembler::Jump loOrAbove = m_jit.branch32(MacroAssembler::GreaterThanOrEqual, character, MacroAssembler::Imm32(static_cast<unsigned>(lo)));
            bool shouldGenerateFailureJump = true;
            matchCharacterClassRange(character, scratch, failures, matchDest, ranges.first(whichFirst), matches.first(smallerMatchCount), shouldGenerateFailureJump, false);
            if (shouldGenerateFailureJump)
                failures.append(m_jit.jump());
            loOrAbove.link(&m_jit);
        } else if (smallerMatchCount) {
            MacroAssembler::Jump loOrAbove = m_jit.branch32(MacroAssembler::GreaterThanOrEqual, character, MacroAssembler::Imm32(static_cast<unsigned>(lo)));
            matchCharacterClassSet(character, scratch, matchDest, matches.first(smallerMatchCount));
            failures.append(m_jit.jump());
            loOrAbove.link(&m_jit);
        } else
            failures.append(m_jit.branch32(MacroAssembler::LessThan, character, MacroAssembler::Imm32(static_cast<unsigned>(lo))));

        // At this point we will have either matched, failed, or character is >= lo. Next, let's check if we're actually in the current range.

        if (whichFirst != whichLast) {
            CharacterBitSet mask;
            for (auto range : ranges.subspan(whichFirst, whichLast - whichFirst + 1)) {
                for (char32_t ch = range.begin; ch <= range.end; ++ch)
                    mask.set(ch - lo);
            }
            for (auto character : matches.subspan(smallerMatchCount, higherMatchStart - smallerMatchCount))
                mask.set(character - lo);
            matchCharacterClassByBitTest(character, scratch, matchDest, lo, hi, mask);
        } else
            matchDest.append(m_jit.branch32(MacroAssembler::LessThanOrEqual, character, MacroAssembler::Imm32(static_cast<unsigned>(hi))));

        if (whichLast + 1 < ranges.size()) {
            bool shouldGenerateFailureJump = true;
            matchCharacterClassRange(character, scratch, failures, matchDest, ranges.subspan(whichLast + 1), matches.subspan(higherMatchStart), shouldGenerateFailureJump, false);
            if (shouldGenerateFailureJump)
                failures.append(m_jit.jump());
        } else if (higherMatchStart < matches.size()) {
            matchCharacterClassSet(character, scratch, matchDest, matches.subspan(higherMatchStart));
            if (!isTopLevel)
                failures.append(m_jit.jump());
        }
    }

    void matchCharacterClassOnlyOneRange(const MacroAssembler::RegisterID character, const MacroAssembler::RegisterID scratch, MacroAssembler::JumpList& failMatches, const CharacterRange& range)
    {
        // Instead of doing two branches, we rely on unsigned underflow - any values below ranges.begin
        // will wrap around to the top of the 32-bit unsigned integer range, meaning all values outside
        // the range will be strictly above (end - begin).
        unsigned biasedEnd = range.end - range.begin;
        m_jit.sub32(character, MacroAssembler::Imm32(static_cast<unsigned>(range.begin)), scratch);
        failMatches.append(m_jit.branch32(MacroAssembler::Above, scratch, MacroAssembler::TrustedImm32(biasedEnd)));
    }

    void matchCharacterClassOnlyOneRange(const MacroAssembler::RegisterID character, const MacroAssembler::RegisterID scratch, MacroAssembler::JumpList& failMatches, const Vector<CharacterRange>& ranges)
    {
        ASSERT(ranges.size() == 1);
        matchCharacterClassOnlyOneRange(character, scratch, failMatches, ranges[0]);
    }

    // For a class holding only non-surrogate BMP code points, the code unit at the current position is a
    // member exactly when the decoded code point would be: a surrogate code unit, a decoded non-BMP code
    // point and errorCodePoint all lie outside of such a class.
    bool shouldReadRawCodeUnitForCharacterClassTerm(const PatternTerm* term)
    {
        ASSERT(term->type == PatternTerm::Type::CharacterClass);
        return !m_decodeSurrogatePairs || (!term->invert() && term->characterClass->hasOnlyNonSurrogateBMPCharacters());
    }

    void matchCharacterClassTable(MacroAssembler::RegisterID character, MatchTargets& matchTargets, const CharacterClass* charClass)
    {
        MacroAssembler::ExtendedAddress tableEntry(character, reinterpret_cast<intptr_t>(charClass->m_table));
        if (matchTargets.hasFailedTarget())
            matchTargets.appendFailed(m_jit.branchTest8(charClass->m_tableInverted ? MacroAssembler::NonZero : MacroAssembler::Zero, tableEntry));
        else
            matchTargets.appendSucceeded(m_jit.branchTest8(charClass->m_tableInverted ? MacroAssembler::Zero : MacroAssembler::NonZero, tableEntry));
    }

    void matchCharacterClass(MacroAssembler::RegisterID character, MacroAssembler::RegisterID scratch, MatchTargets matchTargets, const PatternTerm* characterClassTerm)
    {
        ASSERT(characterClassTerm->type == PatternTerm::Type::CharacterClass);
        const CharacterClass* charClass = characterClassTerm->characterClass;
        if (charClass->m_table && shouldReadRawCodeUnitForCharacterClassTerm(characterClassTerm)) {
            matchCharacterClassTable(character, matchTargets, charClass);
            return;
        }
        matchCharacterClassMatchesAndRanges(character, scratch, matchTargets, charClass);
    }

    void matchCharacterClass(MacroAssembler::RegisterID character, MacroAssembler::RegisterID scratch, MatchTargets matchTargets, const CharacterClass* charClass)
    {
        if (charClass->m_table && !m_decodeSurrogatePairs) {
            matchCharacterClassTable(character, matchTargets, charClass);
            return;
        }
        matchCharacterClassMatchesAndRanges(character, scratch, matchTargets, charClass);
    }

    void matchCharacterClassRangeOrSet(MacroAssembler::RegisterID character, MacroAssembler::RegisterID scratch, MacroAssembler::JumpList& matchDest, std::span<const CharacterRange> ranges, std::span<const char32_t> matches)
    {
        if (ranges.empty()) {
            matchCharacterClassSet(character, scratch, matchDest, matches);
            return;
        }

        MacroAssembler::JumpList failures;
        bool shouldGenerateFailureJump = false;
        matchCharacterClassRange(character, scratch, failures, matchDest, ranges, matches, shouldGenerateFailureJump, /* isTopLevel */ true);
        failures.link(&m_jit);
    }

    static constexpr unsigned minimumCharacterClassSizeForBitTable = 128;

    const CharacterClassBitTable* bitTableFor(const CharacterClass* charClass)
    {
        if (m_charSize == CharSize::Char8 || !m_codeBlock)
            return nullptr;

        size_t coveredEntries = charClass->m_matches8.size() + charClass->m_ranges8.size();
        coveredEntries += std::ranges::lower_bound(charClass->m_matches32, CharacterClassBitTable::maxLimit) - charClass->m_matches32.begin();
        coveredEntries += std::ranges::lower_bound(charClass->m_ranges32, CharacterClassBitTable::maxLimit, { }, &CharacterRange::begin) - charClass->m_ranges32.begin();
        if (coveredEntries < minimumCharacterClassSizeForBitTable)
            return nullptr;

        // FIXME: Share the tables of Unicode properties between RegExps.
        return &m_codeBlock->addCharacterClassBitTable(*charClass);
    }

    MacroAssembler::Jump branchTestBitOfWord(MacroAssembler::ResultCondition condition, MacroAssembler::RegisterID word, MacroAssembler::RegisterID bitIndex)
    {
#if CPU(X86_64)
        return m_jit.branchTestBit64(condition, word, bitIndex);
#else
        m_jit.urshift64(word, bitIndex, word);
        return m_jit.branchTest64(condition, word, MacroAssembler::TrustedImm32(1));
#endif
    }

    void matchCharacterClassBitTable(MacroAssembler::RegisterID character, MacroAssembler::RegisterID scratch, MatchTargets matchTargets, const CharacterClass* charClass, const CharacterClassBitTable& bitTable)
    {
        char32_t limit = bitTable.limit();
        std::span<const char32_t> matchesAboveTable = charClass->m_matches32.span();
        matchesAboveTable = matchesAboveTable.subspan(std::ranges::lower_bound(matchesAboveTable, limit) - matchesAboveTable.begin());
        std::span<const CharacterRange> rangesAboveTable = charClass->m_ranges32.span();
        rangesAboveTable = rangesAboveTable.subspan(std::ranges::lower_bound(rangesAboveTable, limit, { }, &CharacterRange::end) - rangesAboveTable.begin());
        bool hasEntriesAboveTable = m_decodeSurrogatePairs && (!matchesAboveTable.empty() || !rangesAboveTable.empty());

        m_jit.urshift32(character, MacroAssembler::TrustedImm32(CharacterClassBitTable::wordShift), scratch);
        MacroAssembler::Jump aboveTable;
        if (m_decodeSurrogatePairs || limit <= 0xffff)
            aboveTable = m_jit.branch32(MacroAssembler::AboveOrEqual, scratch, MacroAssembler::TrustedImm32(limit >> CharacterClassBitTable::wordShift));
        m_jit.load16(MacroAssembler::ExtendedAddress(scratch, std::bit_cast<intptr_t>(bitTable.wordIndices().data())), scratch);
        m_jit.load64(MacroAssembler::ExtendedAddress(scratch, std::bit_cast<intptr_t>(bitTable.words().data())), scratch);

        if (!hasEntriesAboveTable && matchTargets.hasFailedTarget()) {
            matchTargets.appendFailed(aboveTable);
            matchTargets.appendFailed(branchTestBitOfWord(MacroAssembler::Zero, scratch, character));
            return;
        }

        matchTargets.appendSucceeded(branchTestBitOfWord(MacroAssembler::NonZero, scratch, character));
        if (!hasEntriesAboveTable) {
            if (aboveTable.isSet())
                aboveTable.link(&m_jit);
            return;
        }

        MacroAssembler::Jump notInTable = m_jit.jump();
        aboveTable.link(&m_jit);
        matchCharacterClassRangeOrSet(character, scratch, matchTargets.matchSucceeded(), rangesAboveTable, matchesAboveTable);
        if (matchTargets.hasFailedTarget())
            matchTargets.appendFailed(notInTable);
        else
            notInTable.link(&m_jit);
    }

    void matchCharacterClassMatchesAndRanges(MacroAssembler::RegisterID character, MacroAssembler::RegisterID scratch, MatchTargets matchTargets, const CharacterClass* charClass)
    {
        if (charClass->m_latin1Table) {
            bool pureLatin1 = charClass->m_matches32.isEmpty() && charClass->m_ranges32.isEmpty();
            if (m_charSize == CharSize::Char8 || pureLatin1) {
                const auto* table = m_boyerMooreData->addLatin1Table(*charClass->m_latin1Table);
                bool needsHighGuard = m_charSize != CharSize::Char8;
                if (matchTargets.hasFailedTarget()) {
                    if (needsHighGuard)
                        matchTargets.appendFailed(m_jit.branch32(MacroAssembler::AboveOrEqual, character, MacroAssembler::TrustedImm32(0x100)));
                    MacroAssembler::ExtendedAddress tableEntry(character, reinterpret_cast<intptr_t>(table));
                    matchTargets.appendFailed(m_jit.branchTest8(MacroAssembler::Zero, tableEntry));
                    return;
                }

                MacroAssembler::Jump isHigh;
                if (needsHighGuard)
                    isHigh = m_jit.branch32(MacroAssembler::AboveOrEqual, character, MacroAssembler::TrustedImm32(0x100));
                MacroAssembler::ExtendedAddress tableEntry(character, reinterpret_cast<intptr_t>(table));
                matchTargets.appendSucceeded(m_jit.branchTest8(MacroAssembler::NonZero, tableEntry));
                if (isHigh.isSet())
                    isHigh.link(&m_jit);
                return;
            }
        }

        if (const CharacterClassBitTable* bitTable = bitTableFor(charClass)) {
            matchCharacterClassBitTable(character, scratch, matchTargets, charClass, *bitTable);
            return;
        }

        Vector<char32_t, 32> unifiedMatches;
        Vector<CharacterRange, 32> unifiedRanges;
        unifiedMatches.appendVector(charClass->m_matches8);
        unifiedRanges.appendVector(charClass->m_ranges8);
        // m_matches32 / m_ranges32 hold non-Latin-1 entries (>= 0x100). For Char8
        // input the character register can only ever hold a value <= 0xff, so those entries
        // are unreachable — skip them to avoid emitting dead compares.
        if (m_charSize != CharSize::Char8) {
            unifiedMatches.appendVector(charClass->m_matches32);
            unifiedRanges.appendVector(charClass->m_ranges32);
        }

        ASSERT(std::is_sorted(unifiedMatches.begin(), unifiedMatches.end(), [](auto& lhs, auto& rhs) {
            return lhs < rhs;
        }));
        ASSERT(std::is_sorted(unifiedRanges.begin(), unifiedRanges.end(), [](auto& lhs, auto& rhs) {
            return lhs.begin < rhs.begin;
        }));

        std::ranges::sort(unifiedMatches, [](auto& lhs, auto& rhs) {
            return lhs < rhs;
        });
        std::ranges::sort(unifiedRanges, [](auto& lhs, auto& rhs) {
            return lhs.begin < rhs.begin;
        });

        if (!unifiedRanges.size() && !unifiedMatches.size() && matchTargets.hasFailedTarget()) {
            matchTargets.appendFailed(m_jit.jump());
            return;
        }

        matchCharacterClassRangeOrSet(character, scratch, matchTargets.matchSucceeded(), unifiedRanges.span(), unifiedMatches.span());
    }

    void matchCharacterClassTermInner(PatternTerm* term, MacroAssembler::JumpList& failures, const MacroAssembler::RegisterID character, const MacroAssembler::RegisterID scratch)
    {
        ASSERT(term->type == PatternTerm::Type::CharacterClass);

        auto processCharacterClass = [&] (const CharacterClass* characterClassToProcess) {
            if (m_decodeSurrogatePairs && (term->invert() || characterClassToProcess->m_anyCharacter))
                failures.append(m_jit.branch32(MacroAssembler::Equal, character, MacroAssembler::TrustedImm32(errorCodePoint)));
            if (term->invert())
                matchCharacterClass(character, scratch, failures, characterClassToProcess);
            else if (characterClassToProcess->m_matches8.isEmpty() && characterClassToProcess->m_matches32.isEmpty()
                && (characterClassToProcess->m_ranges8.size() + characterClassToProcess->m_ranges32.size()) == 1) {
                if (m_charSize == CharSize::Char8 && characterClassToProcess->m_ranges8.isEmpty()) {
                    // The sole range is in m_ranges32 (>= 0x100), unreachable for Char8 input.
                    failures.append(m_jit.jump());
                } else
                    matchCharacterClassOnlyOneRange(character, scratch, failures, characterClassToProcess->m_ranges8.size() ? characterClassToProcess->m_ranges8 : characterClassToProcess->m_ranges32);
            } else {
                MacroAssembler::JumpList matchDest;
                // If we are matching the "any character" builtin class for non-unicode patterns,
                // we only need to read the character and don't need to match as it will always succeed.
                if (!characterClassToProcess->m_anyCharacter) {
                    matchCharacterClass(character, scratch, MatchTargets(matchDest, failures, MatchTargets::PreferredTarget::MatchSuccessFallThrough), term);
                    if (!matchDest.empty())
                        failures.append(m_jit.jump());
                }
                matchDest.link(&m_jit);
            }
        };

        processCharacterClass(term->characterClass);

        // Note that this falls through on a successful characterClass match.
    }

    void advanceIndexAfterCharacterClassTermMatch(const PatternTerm* term, MacroAssembler::JumpList& failuresAfterIncrementingIndex, const MacroAssembler::RegisterID character)
    {
        ASSERT(term->type == PatternTerm::Type::CharacterClass);

        consumeIndex(MacroAssembler::TrustedImm32(1));
        if (term->isFixedWidthCharacterClass()) {
            if (term->characterClass->hasNonBMPCharacters()) {
                failuresAfterIncrementingIndex.append(atEndOfInput());
                consumeIndex(MacroAssembler::TrustedImm32(1));
            }
        } else {
            MacroAssembler::Jump isBMPChar = m_jit.branch32(MacroAssembler::LessThan, character, MacroAssembler::TrustedImm32(0x10000));
            failuresAfterIncrementingIndex.append(atEndOfInput());
            consumeIndex(MacroAssembler::TrustedImm32(1));
            isBMPChar.link(&m_jit);
        }
    }

    template<typename SrcType>
    void advance(MacroAssembler::RegisterID position, SrcType count)
    {
        if (m_direction == Backward)
            m_jit.sub32(count, position);
        else
            m_jit.add32(count, position);
    }

    template<typename SrcType>
    void consumeIndex(SrcType count)
    {
        advance(m_regs.index, count);
    }

    template<typename SrcType>
    void rewindIndex(SrcType count)
    {
        if (m_direction == Backward)
            m_jit.add32(count, m_regs.index);
        else
            m_jit.sub32(count, m_regs.index);
    }

    void positionFromIndex(unsigned negativeOffset, MacroAssembler::RegisterID dest)
    {
        if (m_direction == Backward)
            m_jit.add32(MacroAssembler::Imm32(negativeOffset), m_regs.index, dest);
        else
            m_jit.sub32(m_regs.index, MacroAssembler::Imm32(negativeOffset), dest);
    }

    // Jumps if input not available; will have (incorrectly) consumed it already!
    MacroAssembler::Jump jumpIfNoAvailableInput(unsigned countToCheck = 0)
    {
        if (countToCheck)
            consumeIndex(MacroAssembler::Imm32(countToCheck));
        if (m_direction == Backward)
            return m_jit.branch32(MacroAssembler::LessThan, m_regs.index, MacroAssembler::TrustedImm32(0));
        return m_jit.branch32(MacroAssembler::Above, m_regs.index, m_regs.length);
    }

    MacroAssembler::Jump jumpIfAvailableInput(unsigned countToCheck)
    {
        consumeIndex(MacroAssembler::Imm32(countToCheck));
        return checkInput();
    }

    MacroAssembler::Jump checkNotEnoughInput(MacroAssembler::RegisterID additionalAmount)
    {
        if (m_direction == Backward)
            return m_jit.branch32(MacroAssembler::LessThan, m_regs.index, additionalAmount);
        m_jit.add32(m_regs.index, additionalAmount);
        return m_jit.branch32(MacroAssembler::Above, additionalAmount, m_regs.length);
    }

    MacroAssembler::Jump checkInput()
    {
        if (m_direction == Backward)
            return m_jit.branch32(MacroAssembler::GreaterThanOrEqual, m_regs.index, MacroAssembler::TrustedImm32(0));
        return m_jit.branch32(MacroAssembler::BelowOrEqual, m_regs.index, m_regs.length);
    }

    MacroAssembler::Jump atEndOfInput()
    {
        if (m_direction == Backward)
            return m_jit.branchTest32(MacroAssembler::Zero, m_regs.index);
        return m_jit.branch32(MacroAssembler::Equal, m_regs.index, m_regs.length);
    }

    MacroAssembler::Jump notAtEndOfInput()
    {
        if (m_direction == Backward)
            return m_jit.branchTest32(MacroAssembler::NonZero, m_regs.index);
        return m_jit.branch32(MacroAssembler::NotEqual, m_regs.index, m_regs.length);
    }

    MacroAssembler::BaseIndex negativeOffsetIndexedAddress(Checked<unsigned> negativeCharacterOffset, MacroAssembler::RegisterID tempReg)
    {
        return negativeOffsetIndexedAddress(negativeCharacterOffset, tempReg, m_regs.index);
    }

    MacroAssembler::BaseIndex negativeOffsetIndexedAddress(Checked<unsigned> negativeCharacterOffset, MacroAssembler::RegisterID tempReg, MacroAssembler::RegisterID indexReg)
    {
        MacroAssembler::RegisterID base = m_regs.input;

        int64_t characterOffset = m_direction == Backward ? static_cast<int64_t>(negativeCharacterOffset.value()) - 1 : -static_cast<int64_t>(negativeCharacterOffset.value());

        // MacroAssembler::BaseIndex() addressing can take a int32_t offset. Given that we can have a regular
        // expression that has unsigned character offsets, MacroAssembler::BaseIndex's signed offset is insufficient
        // for addressing in extreme cases where we might underflow. Therefore we check to see if
        // negativeCharacterOffset will underflow directly or after converting for 16 bit characters.
        // If so, we do our own address calculating by adjusting the base, using the result register
        // as a temp address register.
        int64_t maximumOffsetForCharacterSize = m_charSize == CharSize::Char8 ? 0x7fffffff : 0x3fffffff;
        int32_t offsetAdjustAmount = 0x40000000;
        auto offsetIsTooLarge = [&] {
            return characterOffset < -maximumOffsetForCharacterSize || characterOffset > maximumOffsetForCharacterSize;
        };
        if (offsetIsTooLarge()) {
            base = tempReg;
            m_jit.move(m_regs.input, base);
            while (offsetIsTooLarge()) {
                for (unsigned i = 0; i < (m_charSize == CharSize::Char8 ? 1 : 2); ++i) {
                    if (characterOffset < 0)
                        m_jit.subPtr(MacroAssembler::TrustedImm32(offsetAdjustAmount), base);
                    else
                        m_jit.addPtr(MacroAssembler::TrustedImm32(offsetAdjustAmount), base);
                }
                characterOffset += characterOffset < 0 ? offsetAdjustAmount : -offsetAdjustAmount;
            }
        }

        if (m_charSize == CharSize::Char8)
            return MacroAssembler::BaseIndex(base, indexReg, MacroAssembler::TimesOne, Checked<int32_t>(characterOffset) * static_cast<int32_t>(sizeof(char)));
        return MacroAssembler::BaseIndex(base, indexReg, MacroAssembler::TimesTwo, Checked<int32_t>(characterOffset) * static_cast<int32_t>(sizeof(char16_t)));
    }

    void tryReadUnicodeChar(MacroAssembler::BaseIndex address, MacroAssembler::RegisterID resultReg)
    {
        ASSERT(m_charSize == CharSize::Char16);

        m_jit.getEffectiveAddress(address, m_regs.regUnicodeInputAndTrail);

        tryReadUnicodeCharImpl(*m_vm, m_jit, resultReg);
    }

    void tryReadUnicodeCharBackward(MacroAssembler::BaseIndex address, MacroAssembler::RegisterID resultReg)
    {
        ASSERT(m_charSize == CharSize::Char16);
        ASSERT(m_direction == Backward);

        MacroAssembler::JumpList done;

        m_jit.getEffectiveAddress(address, m_regs.regUnicodeInputAndTrail);
        m_jit.load16Unaligned(MacroAssembler::Address(m_regs.regUnicodeInputAndTrail), resultReg);
        m_jit.urshift32(resultReg, MacroAssembler::TrustedImm32(11), m_regs.unicodeAndSubpatternIdTemp);
        done.append(m_jit.branch32(MacroAssembler::NotEqual, m_regs.unicodeAndSubpatternIdTemp, surrogateTagShiftedRight11));
        MacroAssembler::Jump isLeadSurrogate = m_jit.branchTest32(MacroAssembler::Zero, resultReg, MacroAssembler::TrustedImm32(0x400));

        done.append(m_jit.branchPtr(MacroAssembler::BelowOrEqual, m_regs.regUnicodeInputAndTrail, m_regs.input));
        m_jit.load16Unaligned(MacroAssembler::Address(m_regs.regUnicodeInputAndTrail, -2), m_regs.unicodeAndSubpatternIdTemp);
        m_jit.sub32(MacroAssembler::TrustedImm32(0xd800), m_regs.unicodeAndSubpatternIdTemp);
        done.append(m_jit.branch32(MacroAssembler::AboveOrEqual, m_regs.unicodeAndSubpatternIdTemp, MacroAssembler::TrustedImm32(0x400)));
#if CPU(ARM64)
        m_jit.insertBitField32(m_regs.unicodeAndSubpatternIdTemp, MacroAssembler::TrustedImm32(10), MacroAssembler::TrustedImm32(10), resultReg);
        m_jit.add32(MacroAssembler::TrustedImm32(0x10000), resultReg);
#else
        m_jit.lshift32(MacroAssembler::TrustedImm32(10), m_regs.unicodeAndSubpatternIdTemp);
        m_jit.getEffectiveAddress(MacroAssembler::BaseIndex(m_regs.unicodeAndSubpatternIdTemp, resultReg, MacroAssembler::TimesOne, 0x10000 - 0xdc00), resultReg);
#endif
        done.append(m_jit.jump());

        // A leading surrogate followed by a trailing surrogate is the middle of a code point, which reads as errorCodePoint like it does forward.
        isLeadSurrogate.link(&m_jit);
        m_jit.add64(MacroAssembler::TrustedImm32(4), m_regs.regUnicodeInputAndTrail, m_regs.unicodeAndSubpatternIdTemp);
        done.append(m_jit.branchPtr(MacroAssembler::Above, m_regs.unicodeAndSubpatternIdTemp, m_regs.endOfStringAddress));
        m_jit.load16Unaligned(MacroAssembler::Address(m_regs.regUnicodeInputAndTrail, 2), m_regs.unicodeAndSubpatternIdTemp);
        m_jit.and32(MacroAssembler::TrustedImm32(0xfc00), m_regs.unicodeAndSubpatternIdTemp);
        done.append(m_jit.branch32(MacroAssembler::NotEqual, m_regs.unicodeAndSubpatternIdTemp, MacroAssembler::TrustedImm32(0xdc00)));
        m_jit.move(MacroAssembler::TrustedImm32(errorCodePoint), resultReg);

        done.link(&m_jit);
    }

    // Specialized read+match for character classes whose codepoints all share a single UTF-16
    // lead surrogate. Loads the (lead, trail) pair as a single 32-bit value, branches to
    // |failures| if the lead doesn't match |sharedLead|, otherwise leaves the trail surrogate
    // in |character| and matches it against |trailsOnlyClass| (a transient class containing
    // only the trail surrogate values from the source class). Skips the full surrogate-pair
    // decode that tryReadUnicodeCharImpl would emit (~16 instructions).
    void readSurrogatePairAndMatchTrailForSharedLead(Checked<unsigned> negativeCharacterOffset,
        MacroAssembler::RegisterID character,
        MacroAssembler::RegisterID scratch,
        MacroAssembler::RegisterID indexReg,
        char16_t sharedLead,
        const CharacterClass* trailsOnlyClass,
        MacroAssembler::JumpList& failures)
    {
        ASSERT(m_charSize == CharSize::Char16);
        ASSERT(trailsOnlyClass->m_matches8.isEmpty());
        ASSERT(trailsOnlyClass->m_ranges8.isEmpty());

        MacroAssembler::BaseIndex address = negativeOffsetIndexedAddress(negativeCharacterOffset, character, indexReg);
        m_jit.getEffectiveAddress(address, m_regs.regUnicodeInputAndTrail);
        m_jit.load32(MacroAssembler::Address(m_regs.regUnicodeInputAndTrail), character);

        // Fast path for a small matches-only trail set (e.g., OfAKindRegExp's
        // {0xa1,0xb1,0xc1,0xd1}): compare the loaded 32-bit pair directly against
        // ((trail << 16) | sharedLead) for each match. This folds the lead check
        // into each cmp — no separate and+cmp+lsr needed. ARM64's cached-temp
        // tracker emits movk-only updates between consecutive compares since only
        // the upper 16 bits change.
        if (trailsOnlyClass->m_ranges32.isEmpty() && !trailsOnlyClass->m_matches32.isEmpty()) {
            const auto& matches = trailsOnlyClass->m_matches32;
#if CPU(ARM64)
            // For 2+ matches, fold the chain into cmp + ccmp(NE, Z=1) ... + b.ne.
            // ccmp keeps the EQ flag sticky once any compare matches, so the
            // entire alternation collapses to a single conditional branch. Saves
            // (matches.size() - 1) branches and avoids creating a matchDest label
            // (which would invalidate the cached temp register holding sharedLead).
            if (matches.size() >= 2) {
                constexpr int32_t nzcvEqual = 0x4; // Z=1 → flag is Equal.
                unsigned expected0 = (static_cast<unsigned>(matches[0]) << 16) | static_cast<unsigned>(sharedLead);
                m_jit.compareOnFlags32(character, MacroAssembler::TrustedImm32(expected0));
                for (size_t i = 1; i < matches.size(); ++i) {
                    unsigned expected = (static_cast<unsigned>(matches[i]) << 16) | static_cast<unsigned>(sharedLead);
                    m_jit.compareConditionallyOnFlags32(character, MacroAssembler::TrustedImm32(expected), MacroAssembler::TrustedImm32(nzcvEqual), MacroAssembler::NotEqual);
                }
                failures.append(m_jit.branchOnFlags(MacroAssembler::NotEqual));
                return;
            }
#endif
            MacroAssembler::JumpList matchDest;
            for (size_t i = 0; i + 1 < matches.size(); ++i) {
                unsigned expected = (static_cast<unsigned>(matches[i]) << 16) | static_cast<unsigned>(sharedLead);
                matchDest.append(m_jit.branch32(MacroAssembler::Equal, character, MacroAssembler::Imm32(expected)));
            }
            unsigned expected = (static_cast<unsigned>(matches[matches.size() - 1]) << 16) | static_cast<unsigned>(sharedLead);
            failures.append(m_jit.branch32(MacroAssembler::NotEqual, character, MacroAssembler::Imm32(expected)));
            matchDest.link(&m_jit);
            return;
        }

        // Fast path for a single trail-only range (e.g., FlushRegExp's [0xa1-0xae]):
        // emit a single sub+cmp+b.hi straight to outer failures with no trampolines.
        if (trailsOnlyClass->m_matches32.isEmpty() && trailsOnlyClass->m_ranges32.size() == 1) {
            const auto& range = trailsOnlyClass->m_ranges32[0];
#if CPU(ARM64)
            // Fold the lead-check and range-check into a single conditional branch
            // via ccmp. Saves one instruction and one branch per inner iteration.
            //   uxth   scratch, character           ; scratch = lead (low 16, zero-extended)
            //   cmp    scratch, sharedLead          ; Z=1 iff lead matches
            //   lsr    character, character, 16     ; trail (no flags)
            //   sub    scratch, character, begin    ; biased trail (no flags)
            //   ccmp   scratch, biasedEnd, #2, eq   ; if lead matched: real cmp; else NZCV→hi
            //   b.hi   failures
            unsigned biasedEnd = range.end - range.begin;
            constexpr int32_t nzcvHi = 0x2; // C=1, Z=0 → b.hi takes when lead mismatched
            m_jit.zeroExtend16To32(character, scratch);
            m_jit.compareOnFlags32(scratch, MacroAssembler::TrustedImm32(sharedLead));
            m_jit.urshift32(character, MacroAssembler::TrustedImm32(16), character);
            m_jit.sub32(character, MacroAssembler::Imm32(static_cast<unsigned>(range.begin)), scratch);
            m_jit.compareConditionallyOnFlags32(scratch, MacroAssembler::TrustedImm32(biasedEnd), MacroAssembler::TrustedImm32(nzcvHi), MacroAssembler::Equal);
            failures.append(m_jit.branchOnFlags(MacroAssembler::Above));
            return;
#else
            m_jit.zeroExtend16To32(character, scratch);
            failures.append(m_jit.branch32(MacroAssembler::NotEqual, scratch, MacroAssembler::TrustedImm32(sharedLead)));
            m_jit.urshift32(character, MacroAssembler::TrustedImm32(16), character);
            matchCharacterClassOnlyOneRange(character, scratch, failures, range);
            return;
#endif
        }

        m_jit.zeroExtend16To32(character, scratch);
        failures.append(m_jit.branch32(MacroAssembler::NotEqual, scratch, MacroAssembler::TrustedImm32(sharedLead)));

        m_jit.urshift32(character, MacroAssembler::TrustedImm32(16), character);

        MacroAssembler::JumpList matchDest;
        matchCharacterClass(character, scratch, MatchTargets(matchDest, failures, MatchTargets::PreferredTarget::MatchSuccessFallThrough), trailsOnlyClass);
        if (!matchDest.empty())
            failures.append(m_jit.jump());
        matchDest.link(&m_jit);
    }

    static void buildTrailsOnlyClass(const CharacterClass& source, CharacterClass& dest)
    {
        for (auto cp : source.m_matches32) {
            ASSERT(!U_IS_BMP(cp));
            dest.m_matches32.append(U16_TRAIL(cp));
        }

        for (auto& range : source.m_ranges32) {
            ASSERT(!U_IS_BMP(range.begin));
            ASSERT(!U_IS_BMP(range.end));
            char32_t trailBegin = U16_TRAIL(range.begin);
            char32_t trailEnd = U16_TRAIL(range.end);
            dest.m_ranges32.append(CharacterRange(trailBegin, trailEnd));
        }
        std::ranges::sort(dest.m_matches32);
        std::ranges::sort(dest.m_ranges32, [](auto& a, auto& b) { return a.begin < b.begin; });
    }

#if ENABLE(YARR_JIT_UNICODE_CAN_INCREMENT_INDEX_FOR_NON_BMP)
    // Sets firstCharacterAdditionalReadSize to 1 iff the match start position (index - minimumSize) holds a
    // complete non-BMP surrogate pair, so that a failed match attempt advances past the whole code point.
    // Emitted whenever an alternative is entered as the first one attempted at a start position;
    // |minimumSize| code units are known to be readable there.
    void initAdvanceLatch(unsigned minimumSize)
    {
        if (!m_useFirstNonBMPCharacterOptimization)
            return;

        ASSERT(minimumSize);

        m_jit.move(MacroAssembler::TrustedImm32(0), m_regs.firstCharacterAdditionalReadSize);

        // If only one unit is known readable and it is the last one, no pair can follow.
        MacroAssembler::Jump startIsLastUnit;
        if (minimumSize == 1)
            startIsLastUnit = atEndOfInput();

        m_jit.load32(negativeOffsetIndexedAddress(minimumSize, m_regs.regT0, m_regs.index), m_regs.regT0);
        m_jit.and32(surrogateTagMask, m_regs.regT0);
        m_jit.compare32(MacroAssembler::Equal, m_regs.regT0, surrogatePairTags, m_regs.firstCharacterAdditionalReadSize);

        if (minimumSize == 1)
            startIsLastUnit.link(&m_jit);
    }
#endif

    void readCharacter(Checked<unsigned> negativeCharacterOffset, MacroAssembler::RegisterID resultReg)
    {
        readCharacter(negativeCharacterOffset, resultReg, m_regs.index);
    }

    void readCharacter(Checked<unsigned> negativeCharacterOffset, MacroAssembler::RegisterID resultReg, MacroAssembler::RegisterID indexReg)
    {
        MacroAssembler::BaseIndex address = negativeOffsetIndexedAddress(negativeCharacterOffset, resultReg, indexReg);

        if (m_charSize == CharSize::Char8)
            m_jit.load8(address, resultReg);
        else if (!m_decodeSurrogatePairs)
            m_jit.load16Unaligned(address, resultReg);
        else if (m_direction == Backward)
            tryReadUnicodeCharBackward(address, resultReg);
        else
            tryReadUnicodeChar(address, resultReg);
    }

    void readCharacterForCharacterClassTerm(Checked<unsigned> negativeCharacterOffset, MacroAssembler::RegisterID resultReg, const PatternTerm* term)
    {
        readCharacterForCharacterClassTerm(negativeCharacterOffset, resultReg, m_regs.index, term);
    }

    void readCharacterForCharacterClassTerm(Checked<unsigned> negativeCharacterOffset, MacroAssembler::RegisterID resultReg, MacroAssembler::RegisterID indexReg, const PatternTerm* term)
    {
        if (shouldReadRawCodeUnitForCharacterClassTerm(term))
            readCharacterRaw(negativeCharacterOffset, resultReg, indexReg);
        else
            readCharacter(negativeCharacterOffset, resultReg, indexReg);
    }

    // Read a raw code unit without surrogate pair decoding. This is used for
    // Boyer-Moore lookahead which is a hash-based prefilter where false positives
    // are safe, so exact codepoint decoding is unnecessary.
    void readCharacterRaw(Checked<unsigned> negativeCharacterOffset, MacroAssembler::RegisterID resultReg)
    {
        readCharacterRaw(negativeCharacterOffset, resultReg, m_regs.index);
    }

    void readCharacterRaw(Checked<unsigned> negativeCharacterOffset, MacroAssembler::RegisterID resultReg, MacroAssembler::RegisterID indexReg)
    {
        MacroAssembler::BaseIndex address = negativeOffsetIndexedAddress(negativeCharacterOffset, resultReg, indexReg);

        if (m_charSize == CharSize::Char8)
            m_jit.load8(address, resultReg);
        else
            m_jit.load16Unaligned(address, resultReg);
    }

#if ASSERT_ENABLED
    bool isCanonicallyUniqueCharacter(char32_t ch) const
    {
        if (m_pattern.eitherUnicode())
            return isUnicodeCanonicallyUnique(ch);
        return U_IS_BMP(ch) && isUCS2CanonicallyUnique(static_cast<char16_t>(ch));
    }
#endif

    template<MacroAssembler::RelationalCondition cond>
    MacroAssembler::Jump jumpIfCharCond(char32_t ch, Checked<unsigned> negativeCharacterOffset, MacroAssembler::RegisterID character, bool ignoreCase)
    {
        readCharacter(negativeCharacterOffset, character);

        // For case-insesitive compares, non-ascii characters that have different
        // upper & lower case representations are converted to a character class.
        ASSERT(!ignoreCase || isASCIIAlpha(ch) || isCanonicallyUniqueCharacter(ch));
        if (ignoreCase && isASCIIAlpha(ch)) {
            m_jit.or32(MacroAssembler::TrustedImm32(0x20), character);
            ch |= 0x20;
        }

        return m_jit.branch32(cond, character, MacroAssembler::Imm32(ch));
    }

    MacroAssembler::Jump jumpIfCharNotEquals(char32_t ch, Checked<unsigned> negativeCharacterOffset, MacroAssembler::RegisterID character, bool ignoreCase)
    {
        return jumpIfCharCond<MacroAssembler::NotEqual>(ch, negativeCharacterOffset, character, ignoreCase);
    }

    MacroAssembler::Jump jumpIfCharEquals(char32_t ch, Checked<unsigned> negativeCharacterOffset, MacroAssembler::RegisterID character, bool ignoreCase)
    {
        return jumpIfCharCond<MacroAssembler::Equal>(ch, negativeCharacterOffset, character, ignoreCase);
    }

    void storeToFrame(MacroAssembler::RegisterID reg, unsigned frameLocation)
    {
        m_jit.storePtr(reg, frameAddress().withOffset(frameLocation * sizeof(void*)));
    }

    void storeToFrame(MacroAssembler::TrustedImm32 imm, unsigned frameLocation)
    {
        m_jit.storePtr(imm, frameAddress().withOffset(frameLocation * sizeof(void*)));
    }

#if CPU(ARM64) || CPU(X86_64) || CPU(RISCV64)
    void storeToFrame(MacroAssembler::TrustedImmPtr imm, unsigned frameLocation)
    {
        m_jit.storePtr(imm, frameAddress().withOffset(frameLocation * sizeof(void*)));
    }
#endif

    MacroAssembler::DataLabelPtr storeToFrameWithPatch(unsigned frameLocation)
    {
        return m_jit.storePtrWithPatch(MacroAssembler::TrustedImmPtr(nullptr), frameAddress().withOffset(frameLocation * sizeof(void*)));
    }

    void loadFromFrame(unsigned frameLocation, MacroAssembler::RegisterID reg)
    {
        m_jit.loadPtr(frameAddress().withOffset(frameLocation * sizeof(void*)), reg);
    }

    void loadFromFrameAndJump(unsigned frameLocation)
    {
        m_jit.farJump(frameAddress().withOffset(frameLocation * sizeof(void*)), YarrBacktrackPtrTag);
    }

    NODELETE CCallHelpers::Address frameAddress()
    {
        if (m_executionMode == ExecutionMode::InlineTest)
            return CCallHelpers::Address(MacroAssembler::stackPointerRegister);
        size_t stackSizeForCalleeSaves = WTF::roundUpToMultipleOf<stackAlignmentBytes()>(m_calleeSaves.registerCount() * sizeof(UCPURegister));
        return CCallHelpers::Address(GPRInfo::callFrameRegister, -(stackSizeForCalleeSaves + m_callFrameSizeInBytes));
    }

    NODELETE CCallHelpers::Address internalSubpatternOutputAddress(unsigned byteOffset)
    {
        ASSERT(m_needsInternalSubpatternOutput);
        return frameAddress().withOffset(m_internalSubpatternOutputOffsetInFrame * sizeof(void*) + byteOffset);
    }

    NODELETE MacroAssembler::Address subpatternStartAddress(unsigned subpatternId)
    {
        if (m_needsInternalSubpatternOutput)
            return internalSubpatternOutputAddress((subpatternId << 1) * sizeof(int));
        return MacroAssembler::Address(m_regs.output, (subpatternId << 1) * sizeof(int));
    }

    NODELETE MacroAssembler::Address subpatternEndAddress(unsigned subpatternId)
    {
        return subpatternStartAddress(subpatternId).withOffset(sizeof(int));
    }

    NODELETE MacroAssembler::Address duplicateNamedGroupAddress(unsigned duplicateNamedGroupId)
    {
        if (m_needsInternalSubpatternOutput)
            return internalSubpatternOutputAddress(offsetForDuplicateNamedGroupId(duplicateNamedGroupId) * sizeof(int));
        return MacroAssembler::Address(m_regs.output, offsetForDuplicateNamedGroupId(duplicateNamedGroupId) * sizeof(int));
    }

    NODELETE static bool needsSubpatternRecording(ExecutionMode executionMode, const YarrPattern& pattern)
    {
        return executionMode == ExecutionMode::IncludeSubpatterns || (executionMode == ExecutionMode::MatchOnly && pattern.m_containsBackreferences);
    }

    NODELETE static unsigned alignCallFrameSizeInBytes(unsigned originalCallFrameSize)
    {
        unsigned callFrameSize = originalCallFrameSize;
        if (!callFrameSize)
            return 0;

        callFrameSize *= sizeof(void*);
        RELEASE_ASSERT(callFrameSize / sizeof(void*) == originalCallFrameSize);
        return WTF::roundUpToMultipleOf<stackAlignmentBytes()>(callFrameSize);
    }

    void generateFailReturn()
    {
        m_jit.move(MacroAssembler::TrustedImmPtr((void*)WTF::notFound), m_regs.returnRegister);
        m_jit.move(MacroAssembler::TrustedImm32(0), m_regs.returnRegister2);

        if (m_executionMode == ExecutionMode::InlineTest) {
            m_inlinedFailedMatch.append(m_jit.jump());
            return;
        }

        generateReturn();
    }

    void generateJITFailReturn()
    {
        if (m_abortExecution.empty() && m_hitMatchLimit.empty())
            return;

        MacroAssembler::JumpList finishExiting;
        if (!m_abortExecution.empty()) {
            m_abortExecution.link(&m_jit);
            m_jit.move(MacroAssembler::TrustedImmPtr((void*)static_cast<size_t>(JSRegExpResult::JITCodeFailure)), m_regs.returnRegister);
            finishExiting.append(m_jit.jump());
        }

        if (!m_hitMatchLimit.empty()) {
            m_hitMatchLimit.link(&m_jit);
            m_jit.move(MacroAssembler::TrustedImmPtr((void*)static_cast<size_t>(JSRegExpResult::ErrorNoMatch)), m_regs.returnRegister);
        }

        finishExiting.link(&m_jit);
        m_jit.move(MacroAssembler::TrustedImm32(0), m_regs.returnRegister2);
        generateReturn();
    }

    // Used to record subpatterns, should be called in ExecutionMode::IncludeSubpatterns　or when m_needsInternalSubpatternOutput is true (MatchOnly with backreferences).
    void setSubpatternStart(MacroAssembler::RegisterID reg, unsigned subpattern)
    {
        ASSERT(subpattern);
        m_jit.store32(reg, subpatternStartAddress(subpattern));
    }
    void setSubpatternEnd(MacroAssembler::RegisterID reg, unsigned subpattern)
    {
        ASSERT(subpattern);
        m_jit.store32(reg, subpatternEndAddress(subpattern));
    }
    void clearSubpattern(unsigned subpattern)
    {
        m_jit.store64(MacroAssembler::TrustedImm64(static_cast<uint64_t>(-1)), subpatternStartAddress(subpattern));
    }

    void emitClearCapturesForTerm(PatternTerm* term)
    {
        if (!shouldRecordSubpatterns() || !term->containsAnyCaptures())
            return;
        for (unsigned subpattern = term->parentheses.subpatternId; subpattern <= term->parentheses.lastSubpatternId; ++subpattern)
            clearSubpattern(subpattern);
    }

    void emitClearAllCaptures()
    {
        if (!shouldRecordSubpatterns())
            return;
        for (unsigned subpatternId = 0; subpatternId < m_pattern.m_numSubpatterns + 1; ++subpatternId)
            clearSubpattern(subpatternId);
        for (unsigned i = 1; i <= m_pattern.m_numDuplicateNamedCaptureGroups; ++i)
            m_jit.store32(MacroAssembler::TrustedImm32(0), duplicateNamedGroupAddress(i));
    }

    void emitCaptureStart(PatternTerm* term, Checked<unsigned> checkedOffset, MacroAssembler::RegisterID indexTemporary, unsigned extraOffset = 0)
    {
        // FIXME: could avoid offsetting this value in JIT code, apply offsets only afterwards, at the point the results array is being accessed.
        ASSERT(term->capture() && shouldRecordSubpatterns());
        unsigned inputOffset = checkedOffset - term->inputPosition + extraOffset;
        MacroAssembler::RegisterID positionReg = m_regs.index;
        if (inputOffset) {
            positionFromIndex(inputOffset, indexTemporary);
            positionReg = indexTemporary;
        }
        if (m_direction == Backward)
            setSubpatternEnd(positionReg, term->parentheses.subpatternId);
        else
            setSubpatternStart(positionReg, term->parentheses.subpatternId);
    }

    void emitCaptureEnd(PatternTerm* term, Checked<unsigned> checkedOffset, MacroAssembler::RegisterID indexTemporary)
    {
        // FIXME: could avoid offsetting this value in JIT code, apply offsets only afterwards, at the point the results array is being accessed.
        ASSERT(term->capture() && shouldRecordSubpatterns());
        auto subpatternId = term->parentheses.subpatternId;
        unsigned inputOffset = checkedOffset - term->inputPosition;
        MacroAssembler::RegisterID positionReg = m_regs.index;
        if (inputOffset) {
            positionFromIndex(inputOffset, indexTemporary);
            positionReg = indexTemporary;
        }
        if (m_direction == Backward)
            setSubpatternStart(positionReg, subpatternId);
        else
            setSubpatternEnd(positionReg, subpatternId);
        if (m_pattern.m_numDuplicateNamedCaptureGroups) {
            if (auto duplicateNamedGroupId = m_pattern.m_duplicateNamedGroupForSubpatternId[subpatternId])
                storeDuplicateNamedGroupSubpatternId(duplicateNamedGroupId, subpatternId);
        }
    }

    void storeDuplicateNamedGroupSubpatternId(unsigned duplicateNamedGroupId, unsigned subpatternId)
    {
        m_jit.store32(MacroAssembler::TrustedImm32(subpatternId), duplicateNamedGroupAddress(duplicateNamedGroupId));
    }

    void storeDuplicateNamedGroupSubpatternIdFromReg(unsigned duplicateNamedGroupId, MacroAssembler::RegisterID reg)
    {
        m_jit.store32(reg, duplicateNamedGroupAddress(duplicateNamedGroupId));
    }

    void loadDuplicateNamedGroupSubpatternId(unsigned duplicateNamedGroupId, MacroAssembler::RegisterID reg)
    {
        m_jit.load32(duplicateNamedGroupAddress(duplicateNamedGroupId), reg);
    }

    NODELETE bool shouldRecordSubpatterns() const
    {
        return m_executionMode == ExecutionMode::IncludeSubpatterns || m_needsInternalSubpatternOutput;
    }

    // We use one of three different strategies to track the start of the current match,
    // while matching.
    // 1) If the pattern has a fixed size, do nothing! - we calculate the value lazily
    //    at the end of matching. This is irrespective of m_executionMode, and in this case
    //    these methods should never be called.
    // 2) If we're compiling ExecutionMode::IncludeSubpatterns, 'm_regs.output' contains a pointer to an output
    //    vector, store the match start in the output vector.
    // 3) If we're compiling MatchOnly or InlinedTest, 'm_regs.output' is unused, store the match start directly
    //    in this register.
    void setMatchStart(MacroAssembler::RegisterID reg)
    {
        ASSERT(!m_pattern.m_body->m_hasFixedSize);
        if (shouldRecordSubpatterns())
            m_jit.store32(reg, subpatternStartAddress(0));
        else
            m_jit.move(reg, m_regs.output);
    }
    void getMatchStart(MacroAssembler::RegisterID reg)
    {
        ASSERT(!m_pattern.m_body->m_hasFixedSize);
        if (shouldRecordSubpatterns())
            m_jit.load32(subpatternStartAddress(0), reg);
        else
            m_jit.move(m_regs.output, reg);
    }

    enum class YarrOpCode : uint8_t {
        // These nodes wrap body alternatives - those in the main disjunction,
        // rather than subpatterns or assertions. These are chained together in
        // a doubly linked list, with a 'begin' node for the first alternative,
        // a 'next' node for each subsequent alternative, and an 'end' node at
        // the end. In the case of repeating alternatives, the 'end' node also
        // has a reference back to 'begin'.
        BodyAlternativeBegin,
        BodyAlternativeNext,
        BodyAlternativeEnd,
        // Similar to the body alternatives, but used for subpatterns with two
        // or more alternatives.
        NestedAlternativeBegin,
        NestedAlternativeNext,
        NestedAlternativeEnd,
        // Used for alternatives in subpatterns where there is only a single
        // alternative (backtracking is easier in these cases), or for alternatives
        // which never need to be backtracked (those in parenthetical assertions,
        // terminal subpatterns).
        SimpleNestedAlternativeBegin,
        SimpleNestedAlternativeNext,
        SimpleNestedAlternativeEnd,
        // Used for alternatives in subpatterns where there is a list of BOL anchored
        // string alternatives. Such a string list doesn't need backtracking. If the
        // pattern is also EOL anchored, e.g. /^(?:cat|dog|doggy)$/, the list of strings
        // needs to be sorted such that all longer strings with a prefix prior in the
        // list appear first. In the example, we'd sort the alternatives to something
        // like: /^(?:cat|doggy|dog)$/. This elimnates the need to backktrack.
        StringListAlternativeBegin,
        StringListAlternativeNext,
        StringListAlternativeEnd,
        // Used to wrap 'Once' subpattern matches (quantityMaxCount == 1).
        ParenthesesSubpatternOnceBegin,
        ParenthesesSubpatternOnceEnd,
        // Used to wrap 'Terminal' subpattern matches (at the end of the regexp).
        ParenthesesSubpatternTerminalBegin,
        ParenthesesSubpatternTerminalEnd,
        // Used to wrap non-capturing FixedCount parentheses (e.g., (?:x){3,3}).
        // These are only used for non-capturing groups; capturing FixedCount uses ParenthesesSubpatternBegin/End.
        ParenthesesSubpatternFixedCountBegin,
        ParenthesesSubpatternFixedCountEnd,
        // Used to wrap generic captured matches
        ParenthesesSubpatternBegin,
        ParenthesesSubpatternEnd,
        // Used to wrap parenthetical assertions.
        ParentheticalAssertionBegin,
        ParentheticalAssertionEnd,
        // Wraps all simple terms (pattern characters, character classes).
        Term,
        // Where an expression contains only 'once through' body alternatives
        // and no repeating ones, this op is used to return match failure.
        MatchFailed
    };

    // When every repeated alternative must start with a character from its own class, and any two of
    // those classes are either identical or disjoint, BodyAlternativeBegin reads the first character
    // once and jumps straight to the first alternative that can match it. An alternative entered that
    // way can only be followed by a later alternative with the identical class (retryOp), so a
    // failure skips every alternative in between.
    struct BodyAlternativeDispatchInfo {
        const CharacterClass* firstCharacterClass { nullptr };
        size_t retryOp { notFound };
        MacroAssembler::JumpList entries;
        // Used only by BodyAlternativeBegin: a first character that no alternative can match jumps
        // through failures to advanceLabel, which advances the start position and retries. An
        // alternative with no retryOp jumps there too.
        MacroAssembler::JumpList failures;
        MacroAssembler::Label advanceLabel;
    };

    // This structure is used to hold the compiled opcode information,
    // including reference back to the original PatternTerm/PatternAlternatives,
    // and JIT compilation data structures.
    struct YarrOp {
        explicit YarrOp(PatternTerm* term)
            : m_term(term)
            , m_op(YarrOpCode::Term)
        {
        }

        explicit YarrOp(YarrOpCode op)
            : m_op(op)
        {
        }

        // For alternatives, this holds the PatternAlternative and doubly linked
        // references to this alternative's siblings. In the case of the
        // YarrOpCode::BodyAlternativeEnd node at the end of a section of repeating nodes,
        // m_nextOp will reference the YarrOpCode::BodyAlternativeBegin node of the first
        // repeating alternative.
        PatternAlternative* m_alternative;
        size_t m_index { 0 };
        size_t m_previousOp;
        size_t m_nextOp;
        // For every Begin, Next, and End node of a set of alternatives, the indices of its Begin and End nodes.
        size_t m_beginOp { notFound };
        size_t m_endOp { notFound };

        // The operation, as a YarrOpCode, and also a reference to the PatternTerm.
        PatternTerm* m_term;
        YarrOpCode m_op;
        MatchDirection m_direction { Forward };

        // Used to record a set of Jumps out of the generated code, typically
        // used for jumps out to backtracking code, and a single reentry back
        // into the code for a node (likely where a backtrack will trigger
        // rematching).
        MacroAssembler::Label m_reentry;
        MacroAssembler::JumpList m_jumps;

        // Used for backtracking when the prior alternative did not consume any
        // characters but matched.
        MacroAssembler::Jump m_zeroLengthMatch;

        // This flag is used to null out the subsequent pattern characters, when
        // multiple are fused to match as a group.
        bool m_isDeadCode { false };

        // Currently used in the case of some of the more complex management of
        // 'm_checkedOffset', to cache the offset used in this alternative, to avoid
        // recalculating it.
        Checked<unsigned> m_checkAdjust;

        // This records the current input offset being applied due to the current
        // set of alternatives we are nested within. E.g. when matching the
        // character 'b' within the regular expression /abc/, we will know that
        // the minimum size for the alternative is 3, checked upon entry to the
        // alternative, and that 'b' is at offset 1 from the start, and as such
        // when matching 'b' we need to apply an offset of -2 to the load.
        Checked<unsigned> m_checkedOffset { };

        // Used by YarrOpCode::NestedAlternativeNext/End to hold the pointer to the
        // value that will be pushed into the pattern's frame to return to,
        // upon backtracking back into the disjunction.
        MacroAssembler::DataLabelPtr m_returnAddress;

        BoyerMooreInfo* m_bmInfo { nullptr };
        MaskedAlternativeInfo* m_maskedAltInfo { nullptr };

        // Shared UTF-16 lead surrogate across all repeated alternatives' first character.
        std::optional<char16_t> m_bodyAltSharedLead;

        // Set on every repeated body alternative when they are dispatched on their first character.
        BodyAlternativeDispatchInfo* m_bodyAltDispatchInfo { nullptr };

        // Used by YarrOpCode::BodyAlternativeBegin/Next to reject the alternative when its
        // first character cannot begin a match.
        const WTF::BitSet<256>* m_firstCharacterBitmap { nullptr };
        MacroAssembler::JumpList m_firstCharacterFailures;

        // For quantified parentheses (FixedCount/Greedy/NonGreedy): label for the
        // content's backtrack entry. BEGIN.bt jumps here to re-drive an iteration's
        // content (within-iteration / inter-iteration backtracking).
        MacroAssembler::Label m_contentBacktrackEntryLabel;
    };

    // BacktrackingState
    // This class encapsulates information about the state of code generation
    // whilst generating the code for backtracking, when a term fails to match.
    // Upon entry to code generation of the backtracking code for a given node,
    // the Backtracking state will hold references to all control flow sources
    // that are outputs in need of further backtracking from the prior node
    // generated (which is the subsequent operation in the regular expression,
    // and in the m_ops Vector, since we generated backtracking backwards).
    // These references to control flow take the form of:
    //  - A jump list of jumps, to be linked to code that will backtrack them
    //    further.
    //  - A set of DataLabelPtr values, to be populated with values to be
    //    treated effectively as return addresses backtracking into complex
    //    subpatterns.
    //  - A flag indicating that the current sequence of generated code up to
    //    this point requires backtracking.
    class BacktrackingState {
    private:
        struct ReturnAddressRecord {
            ReturnAddressRecord(MacroAssembler::DataLabelPtr dataLabel, MacroAssembler::Label backtrackLocation)
                : m_dataLabel(dataLabel)
                , m_backtrackLocation(backtrackLocation)
            {
            }

            MacroAssembler::DataLabelPtr m_dataLabel;
            MacroAssembler::Label m_backtrackLocation;
        };

    public:
        typedef Vector<ReturnAddressRecord, 4> BacktrackRecords;

        BacktrackingState()
            : m_pendingFallthrough(false)
        {
        }

        // Add a jump or jumps, a return address, or set the flag indicating
        // that the current 'fallthrough' control flow requires backtracking.
        void append(const MacroAssembler::Jump& jump)
        {
            m_laterFailures.append(jump);
        }
        void append(MacroAssembler::JumpList& jumpList)
        {
            m_laterFailures.append(jumpList);
        }
        void append(const MacroAssembler::DataLabelPtr& returnAddress)
        {
            m_pendingReturns.append(returnAddress);
        }
        NODELETE void fallthrough()
        {
            ASSERT(!m_pendingFallthrough);
            m_pendingFallthrough = true;
        }

        // These methods clear the backtracking state, either linking to the
        // current location, a provided label, or copying the backtracking out
        // to a JumpList. All actions may require code generation to take place,
        // and as such are passed a pointer to the assembler.
        void link(YarrGenerator& generator, const YarrOp& op)
        {
            if (m_pendingReturns.size()) {
                MacroAssembler::Label here(generator.m_jit);
                for (unsigned i = 0; i < m_pendingReturns.size(); ++i)
                    m_backtrackRecords.append(ReturnAddressRecord(m_pendingReturns[i], here));
                m_pendingReturns.clear();
            }
            m_laterFailures.link(generator.m_jit);
            m_laterFailures.clear();
            m_pendingFallthrough = false;

            if (Options::traceRegExpJITExecution()) [[unlikely]] {
                GPRReg indexReg = generator.m_regs.index;
                auto index = op.m_index;
                auto opcode = op.m_op;
                generator.m_jit.probeDebug([=](Probe::Context& ctx) {
                    int32_t indexValue = static_cast<int32_t>(ctx.gpr(indexReg));
                    dataLogLn("RegExpJIT [", index, "] ", opcode, ".bt index=", indexValue);
                });
            }
        }

        void linkTo(MacroAssembler::Label label, MacroAssembler* assembler)
        {
            if (m_pendingReturns.size()) {
                for (unsigned i = 0; i < m_pendingReturns.size(); ++i)
                    m_backtrackRecords.append(ReturnAddressRecord(m_pendingReturns[i], label));
                m_pendingReturns.clear();
            }
            if (m_pendingFallthrough)
                assembler->jump(label);
            m_laterFailures.linkTo(label, assembler);
            m_laterFailures.clear();
            m_pendingFallthrough = false;
        }
        void takeBacktracksToJumpList(MacroAssembler::JumpList& jumpList, MacroAssembler* assembler)
        {
            if (m_pendingReturns.size()) {
                MacroAssembler::Label here(assembler);
                for (unsigned i = 0; i < m_pendingReturns.size(); ++i)
                    m_backtrackRecords.append(ReturnAddressRecord(m_pendingReturns[i], here));
                m_pendingReturns.clear();
                m_pendingFallthrough = true;
            }
            if (m_pendingFallthrough)
                jumpList.append(assembler->jump());
            jumpList.append(m_laterFailures);
            m_laterFailures.clear();
            m_pendingFallthrough = false;
        }

        bool isEmpty()
        {
            return m_laterFailures.empty() && m_pendingReturns.isEmpty() && !m_pendingFallthrough;
        }

        NODELETE BacktrackRecords& backtrackRecords() LIFETIME_BOUND
        {
            return m_backtrackRecords;
        }

        static void linkBacktrackRecords(LinkBuffer& linkBuffer, const BacktrackRecords& backtrackRecords)
        {
            for (unsigned i = 0; i < backtrackRecords.size(); ++i)
                linkBuffer.patch(backtrackRecords[i].m_dataLabel, linkBuffer.locationOf<YarrBacktrackPtrTag>(backtrackRecords[i].m_backtrackLocation));
        }

        // Called at the end of code generation to link all return addresses.
        void linkDataLabels(LinkBuffer& linkBuffer)
        {
            ASSERT(isEmpty());
            for (unsigned i = 0; i < m_backtrackRecords.size(); ++i)
                linkBuffer.patch(m_backtrackRecords[i].m_dataLabel, linkBuffer.locationOf<YarrBacktrackPtrTag>(m_backtrackRecords[i].m_backtrackLocation));
        }

    private:
        MacroAssembler::JumpList m_laterFailures;
        bool m_pendingFallthrough;
        Vector<MacroAssembler::DataLabelPtr, 4> m_pendingReturns;
        Vector<ReturnAddressRecord, 4> m_backtrackRecords;
    };

    NODELETE unsigned offsetForDuplicateNamedGroupId(unsigned duplicateNamedGroupId)
    {
        ASSERT(duplicateNamedGroupId);
        return ((m_pattern.m_numSubpatterns + 1) << 1) + duplicateNamedGroupId - 1;
    }

    // Generation methods:
    // ===================

    // This method provides a default implementation of backtracking common
    // to many terms; terms commonly jump out of the forwards  matching path
    // on any failed conditions, and add these jumps to the m_jumps list. If
    // no special handling is required we can often just backtrack to m_jumps.
    void backtrackTermDefault(size_t opIndex)
    {
        YarrOp& op = m_ops[opIndex];
        m_backtrackingState.append(op.m_jumps);
    }

    bool canBeAtStartOfInput(const YarrOp& op)
    {
        if (m_direction == Backward)
            return op.m_term->inputPosition == op.m_checkedOffset;
        return !op.m_term->inputPosition;
    }

    MacroAssembler::Jump branchIfAtStartOfInput(const YarrOp& op, MacroAssembler::RelationalCondition condition = MacroAssembler::Equal)
    {
        ASSERT(canBeAtStartOfInput(op));
        if (m_direction == Backward)
            return m_jit.branch32(condition, m_regs.index, MacroAssembler::TrustedImm32(0));
        return m_jit.branch32(condition, m_regs.index, MacroAssembler::Imm32(op.m_checkedOffset));
    }

    bool canBeAtEndOfInput(const YarrOp& op)
    {
        if (m_direction == Backward)
            return !op.m_term->inputPosition;
        return op.m_term->inputPosition == op.m_checkedOffset;
    }

    MacroAssembler::Jump branchIfAtEndOfInput(const YarrOp& op, MacroAssembler::RegisterID scratch, MacroAssembler::RelationalCondition condition = MacroAssembler::Equal)
    {
        ASSERT(canBeAtEndOfInput(op));
        if (m_direction == Backward) {
            m_jit.add32(MacroAssembler::Imm32(op.m_checkedOffset), m_regs.index, scratch);
            return m_jit.branch32(condition, scratch, m_regs.length);
        }
        return m_jit.branch32(condition, m_regs.index, m_regs.length);
    }

    unsigned offsetOfCharacterBefore(const YarrOp& op)
    {
        return (op.m_checkedOffset - op.m_term->inputPosition + (m_direction == Backward ? 0 : 1)).value();
    }

    unsigned offsetOfCharacterAfter(const YarrOp& op)
    {
        return (op.m_checkedOffset - op.m_term->inputPosition + (m_direction == Backward ? 1 : 0)).value();
    }

    void generateAssertionBOL(size_t opIndex)
    {
        YarrOp& op = m_ops[opIndex];
        PatternTerm* term = op.m_term;

        if (term->multiline()) {
            const MacroAssembler::RegisterID character = m_regs.regT0;
            const MacroAssembler::RegisterID scratch = m_regs.regT1;

            MacroAssembler::JumpList matchDest;
            if (canBeAtStartOfInput(op))
                matchDest.append(branchIfAtStartOfInput(op));

            readCharacter(offsetOfCharacterBefore(op), character);
            matchCharacterClass(character, scratch, matchDest, m_pattern.newlineCharacterClass());
            op.m_jumps.append(m_jit.jump());

            matchDest.link(&m_jit);
        } else {
            // Erk, really should poison out these alternatives early. :-/
            if (!canBeAtStartOfInput(op))
                op.m_jumps.append(m_jit.jump());
            else
                op.m_jumps.append(branchIfAtStartOfInput(op, MacroAssembler::NotEqual));
        }
    }
    void backtrackAssertionBOL(size_t opIndex)
    {
        backtrackTermDefault(opIndex);
    }

    void generateAssertionEOL(size_t opIndex)
    {
        YarrOp& op = m_ops[opIndex];
        PatternTerm* term = op.m_term;

        const MacroAssembler::RegisterID character = m_regs.regT0;
        const MacroAssembler::RegisterID scratch = m_regs.regT1;

        if (term->multiline()) {
            MacroAssembler::JumpList matchDest;
            if (canBeAtEndOfInput(op))
                matchDest.append(branchIfAtEndOfInput(op, scratch));

            readCharacter(offsetOfCharacterAfter(op), character);
            matchCharacterClass(character, scratch, matchDest, m_pattern.newlineCharacterClass());
            op.m_jumps.append(m_jit.jump());

            matchDest.link(&m_jit);
        } else {
            if (canBeAtEndOfInput(op))
                op.m_jumps.append(branchIfAtEndOfInput(op, scratch, MacroAssembler::NotEqual));
            // Erk, really should poison out these alternatives early. :-/
            else
                op.m_jumps.append(m_jit.jump());
        }
    }
    void backtrackAssertionEOL(size_t opIndex)
    {
        backtrackTermDefault(opIndex);
    }

    void generateAssertionBOI(size_t opIndex)
    {
        YarrOp& op = m_ops[opIndex];

        if (!canBeAtStartOfInput(op))
            op.m_jumps.append(m_jit.jump());
        else
            op.m_jumps.append(branchIfAtStartOfInput(op, MacroAssembler::NotEqual));
    }
    void backtrackAssertionBOI(size_t opIndex)
    {
        backtrackTermDefault(opIndex);
    }

    void generateAssertionEOI(size_t opIndex)
    {
        YarrOp& op = m_ops[opIndex];
        PatternTerm* term = op.m_term;

        const MacroAssembler::RegisterID character = m_regs.regT0;
        const MacroAssembler::RegisterID scratch = m_regs.regT1;

        if (term->m_withOptionalLineTerminator) {
            // Equivalent to (?=(?:\r\n|\n|\r|\u2028|\u2029)?(?-m:$))
            ASSERT(m_direction == Forward);

            MacroAssembler::JumpList success;

            // Condition 1: already at EOI
            if (term->inputPosition == op.m_checkedOffset)
                success.append(atEndOfInput());

            readCharacter(op.m_checkedOffset - term->inputPosition, character);

            // Not a line terminator -> failure.
            MacroAssembler::JumpList isLineTerminator;
            matchCharacterClass(character, scratch, isLineTerminator, m_pattern.newlineCharacterClass());
            op.m_jumps.append(m_jit.jump());
            isLineTerminator.link(&m_jit);

            // Condition 2: consuming this one line terminator reaches EOI
            if (term->inputPosition == op.m_checkedOffset) {
                m_jit.sub32(m_regs.length, MacroAssembler::TrustedImm32(1), scratch);
                success.append(m_jit.branch32(MacroAssembler::Equal, m_regs.index, scratch));
            } else if (term->inputPosition + 1 == op.m_checkedOffset)
                success.append(atEndOfInput());

            // Dispatch on \r vs single-char line terminator
            MacroAssembler::Jump isCR = m_jit.branch32(MacroAssembler::Equal, character, MacroAssembler::TrustedImm32('\r'));
            op.m_jumps.append(m_jit.jump()); // single-char line terminator not at EOI -> failure.

            // \r: condition 3 (\r\n)
            isCR.link(&m_jit);

            // Condition 3: \r\n
            if (term->inputPosition == op.m_checkedOffset) {
                m_jit.sub32(m_regs.length, MacroAssembler::TrustedImm32(2), scratch);
                op.m_jumps.append(m_jit.branch32(MacroAssembler::NotEqual, m_regs.index, scratch));
                m_jit.add32(MacroAssembler::TrustedImm32(1), m_regs.index, scratch);
                readCharacter(0, character, scratch);
                op.m_jumps.append(m_jit.branch32(MacroAssembler::NotEqual, character, MacroAssembler::TrustedImm32('\n')));
            } else if (term->inputPosition + 1 == op.m_checkedOffset) {
                m_jit.sub32(m_regs.length, MacroAssembler::TrustedImm32(1), scratch);
                op.m_jumps.append(m_jit.branch32(MacroAssembler::NotEqual, m_regs.index, scratch));
                readCharacter(0, character);
                op.m_jumps.append(m_jit.branch32(MacroAssembler::NotEqual, character, MacroAssembler::TrustedImm32('\n')));
            } else if (term->inputPosition + 2 == op.m_checkedOffset) {
                op.m_jumps.append(m_jit.branch32(MacroAssembler::NotEqual, m_regs.index, m_regs.length));
                readCharacter(1, character);
                op.m_jumps.append(m_jit.branch32(MacroAssembler::NotEqual, character, MacroAssembler::TrustedImm32('\n')));
            } else
                op.m_jumps.append(m_jit.jump()); // \r not at EOI -> failure.

            success.link(&m_jit);
        } else {
            if (canBeAtEndOfInput(op))
                op.m_jumps.append(branchIfAtEndOfInput(op, scratch, MacroAssembler::NotEqual));
            else
                op.m_jumps.append(m_jit.jump());
        }
    }
    void backtrackAssertionEOI(size_t opIndex)
    {
        backtrackTermDefault(opIndex);
    }

    // Also falls though on nextIsNotWordChar.
    void matchAssertionWordchar(size_t opIndex, MacroAssembler::JumpList& nextIsWordChar, MacroAssembler::JumpList& nextIsNotWordChar)
    {
        YarrOp& op = m_ops[opIndex];
        PatternTerm* term = op.m_term;

        const MacroAssembler::RegisterID character = m_regs.regT0;
        const MacroAssembler::RegisterID scratch = m_regs.regT1;

        if (canBeAtEndOfInput(op))
            nextIsNotWordChar.append(branchIfAtEndOfInput(op, scratch));

        readCharacter(offsetOfCharacterAfter(op), character);

        const CharacterClass* wordcharCharacterClass;

        if (m_pattern.eitherUnicode() && term->ignoreCase())
            wordcharCharacterClass = m_pattern.wordUnicodeIgnoreCaseCharCharacterClass();
        else
            wordcharCharacterClass = m_pattern.wordcharCharacterClass();

        matchCharacterClass(character, scratch, nextIsWordChar, wordcharCharacterClass);
    }

    void generateAssertionWordBoundary(size_t opIndex)
    {
        YarrOp& op = m_ops[opIndex];
        PatternTerm* term = op.m_term;

        const MacroAssembler::RegisterID character = m_regs.regT0;
        const MacroAssembler::RegisterID scratch = m_regs.regT1;

        MacroAssembler::Jump atBegin;
        MacroAssembler::JumpList matchDest;
        if (canBeAtStartOfInput(op))
            atBegin = branchIfAtStartOfInput(op);
        readCharacter(offsetOfCharacterBefore(op), character);

        const CharacterClass* wordcharCharacterClass;

        if (m_pattern.eitherUnicode() && term->ignoreCase())
            wordcharCharacterClass = m_pattern.wordUnicodeIgnoreCaseCharCharacterClass();
        else
            wordcharCharacterClass = m_pattern.wordcharCharacterClass();

        matchCharacterClass(character, scratch, matchDest, wordcharCharacterClass);
        if (canBeAtStartOfInput(op))
            atBegin.link(&m_jit);

        // We fall through to here if the last character was not a wordchar.
        MacroAssembler::JumpList nonWordCharThenWordChar;
        MacroAssembler::JumpList nonWordCharThenNonWordChar;
        if (term->invert()) {
            matchAssertionWordchar(opIndex, nonWordCharThenNonWordChar, nonWordCharThenWordChar);
            nonWordCharThenWordChar.append(m_jit.jump());
        } else {
            matchAssertionWordchar(opIndex, nonWordCharThenWordChar, nonWordCharThenNonWordChar);
            nonWordCharThenNonWordChar.append(m_jit.jump());
        }
        op.m_jumps.append(nonWordCharThenNonWordChar);

        // We jump here if the last character was a wordchar.
        matchDest.link(&m_jit);
        MacroAssembler::JumpList wordCharThenWordChar;
        MacroAssembler::JumpList wordCharThenNonWordChar;
        if (term->invert()) {
            matchAssertionWordchar(opIndex, wordCharThenNonWordChar, wordCharThenWordChar);
            wordCharThenWordChar.append(m_jit.jump());
        } else {
            matchAssertionWordchar(opIndex, wordCharThenWordChar, wordCharThenNonWordChar);
            // This can fall-though!
        }

        op.m_jumps.append(wordCharThenWordChar);

        nonWordCharThenWordChar.link(&m_jit);
        wordCharThenNonWordChar.link(&m_jit);
    }

    void backtrackAssertionWordBoundary(size_t opIndex)
    {
        backtrackTermDefault(opIndex);
    }

    void matchBackreference(size_t opIndex, MacroAssembler::JumpList& characterMatchFails, MacroAssembler::RegisterID character, MacroAssembler::RegisterID patternIndex, MacroAssembler::RegisterID patternCharacter, MacroAssembler::RegisterID subpatternIdReg)
    {
        YarrOp& op = m_ops[opIndex];
        PatternTerm* term = op.m_term;
        unsigned subpatternId = term->backReferenceSubpatternId;
        unsigned duplicateNamedGroupId = m_pattern.hasDuplicateNamedCaptureGroups() ? m_pattern.m_duplicateNamedGroupForSubpatternId[subpatternId] : 0;


        MacroAssembler::Label loop(&m_jit);

        if (!m_decodeSurrogatePairs)
            readCharacter(0, patternCharacter, patternIndex);
        else {
            // For reading Unicode characters, use the standard resultReg so we can call the standard tryReadUnicodeChar()
            // helper instead of emitting an inlined version.
            readCharacter(0, character, patternIndex);
            m_jit.move(character, patternCharacter);
        }
        readCharacter(op.m_checkedOffset - term->inputPosition, character);

        if (!term->ignoreCase()) {
            // When !m_decodeSurrogatePairs, readCharacter() emits load8/load16
            // (zero-extended), so the result is always in [0, 0xFFFF] and can
            // never equal errorCodePoint (-1). Only tryReadUnicodeChar() —
            // reached when m_decodeSurrogatePairs — can produce errorCodePoint.
            if (m_decodeSurrogatePairs)
                characterMatchFails.append(m_jit.branch32(MacroAssembler::Equal, character, MacroAssembler::TrustedImm32(errorCodePoint)));
            characterMatchFails.append(m_jit.branch32(MacroAssembler::NotEqual, character, patternCharacter));
        } else if (m_charSize == CharSize::Char8) {
            MacroAssembler::Jump charactersMatch = m_jit.branch32(MacroAssembler::Equal, character, patternCharacter);
            MacroAssembler::ExtendedAddress characterTableEntry(character, reinterpret_cast<intptr_t>(&latin1CanonicalizationTable));
            m_jit.load16(characterTableEntry, character);
            MacroAssembler::ExtendedAddress patternTableEntry(patternCharacter, reinterpret_cast<intptr_t>(&latin1CanonicalizationTable));
            m_jit.load16(patternTableEntry, patternCharacter);
            characterMatchFails.append(m_jit.branch32(MacroAssembler::NotEqual, character, patternCharacter));
            charactersMatch.link(&m_jit);
        } else {
            // 16 Bit ignore case matching.
            RELEASE_ASSERT(character == areCanonicallyEquivalentCharArgReg);
            RELEASE_ASSERT(patternCharacter == areCanonicallyEquivalentPattCharArgReg);
            ASSERT(m_decode16BitForBackreferencesWithCalls);

            // When !m_decodeSurrogatePairs, readCharacter() emits load8/load16
            // (zero-extended), so the result is always in [0, 0xFFFF] and can
            // never equal errorCodePoint (-1). Only tryReadUnicodeChar() —
            // reached when m_decodeSurrogatePairs — can produce errorCodePoint.
            if (m_decodeSurrogatePairs) {
                characterMatchFails.append(m_jit.branch32(MacroAssembler::Equal, character, MacroAssembler::TrustedImm32(errorCodePoint)));
                characterMatchFails.append(m_jit.branch32(MacroAssembler::Equal, patternCharacter, MacroAssembler::TrustedImm32(errorCodePoint)));
            }

            MacroAssembler::JumpList charactersMatch;
            charactersMatch.append(m_jit.branch32(MacroAssembler::Equal, character, patternCharacter));
            // Both character and patternCharacter must be ASCII to use the latin1CanonicalizationTable
            // (which has only 256 entries). If either is non-ASCII, fall through to the slow path.
            MacroAssembler::Jump characterNotASCII = m_jit.branch32(MacroAssembler::GreaterThan, character, MacroAssembler::TrustedImm32(127));
            MacroAssembler::Jump patternCharNotASCII = m_jit.branch32(MacroAssembler::GreaterThan, patternCharacter, MacroAssembler::TrustedImm32(127));
            // The ASCII part of latin1CanonicalizationTable works for UCS2 and Unicode patterns.
            MacroAssembler::ExtendedAddress characterTableEntry(character, reinterpret_cast<intptr_t>(&latin1CanonicalizationTable));
            m_jit.load16(characterTableEntry, character);
            MacroAssembler::ExtendedAddress patternTableEntry(patternCharacter, reinterpret_cast<intptr_t>(&latin1CanonicalizationTable));
            m_jit.load16(patternTableEntry, patternCharacter);
            characterMatchFails.append(m_jit.branch32(MacroAssembler::NotEqual, character, patternCharacter));
            charactersMatch.append(m_jit.jump());

            characterNotASCII.link(&m_jit);
            patternCharNotASCII.link(&m_jit);
            ThunkGenerator thunkGenerator = m_decodeSurrogatePairs ? areUnicodeCanonicallyEquivalentThunkGenerator : areUCS2CanonicallyEquivalentThunkGenerator;
            m_jit.nearCallThunk(CodeLocationLabel { m_vm->getCTIStub(thunkGenerator).retaggedCode<NoPtrTag>() });

            // Match return as a bool in character reg.
            characterMatchFails.append(m_jit.branch32(MacroAssembler::Equal, character, MacroAssembler::Imm32(0)));
            // Add code to compare non-ASCII Unicode codepoints.
            charactersMatch.link(&m_jit);
        }

        consumeIndex(MacroAssembler::TrustedImm32(1));
        advance(patternIndex, MacroAssembler::TrustedImm32(1));

        if (m_decodeSurrogatePairs) {
            auto isBMPChar = m_jit.branch32(MacroAssembler::LessThan, patternCharacter, MacroAssembler::TrustedImm32(0x10000));
            consumeIndex(MacroAssembler::TrustedImm32(1));
            advance(patternIndex, MacroAssembler::TrustedImm32(1));
            isBMPChar.link(&m_jit);
        }

        if (!!duplicateNamedGroupId) {
            MacroAssembler::RegisterID subpatternAddress = character; // We can reuse the character register here as we already matched.

            if (subpatternIdReg == InvalidGPRReg) {
                subpatternIdReg = m_regs.unicodeAndSubpatternIdTemp;
                loadDuplicateNamedGroupSubpatternId(duplicateNamedGroupId, subpatternIdReg);
            }
            loadSubPatternAddress(subpatternIdReg, subpatternAddress);
            m_jit.branch32(MacroAssembler::NotEqual, patternIndex, MacroAssembler::Address(subpatternAddress, m_direction == Backward ? 0 : sizeof(int))).linkTo(loop, &m_jit);
        } else
            m_jit.branch32(MacroAssembler::NotEqual, patternIndex, m_direction == Backward ? subpatternStartAddress(subpatternId) : subpatternEndAddress(subpatternId)).linkTo(loop, &m_jit);
    }

    void computeBackReferenceSizeAndFirstPatternIndex(MacroAssembler::RegisterID patternIndex, MacroAssembler::RegisterID patternTemp)
    {
        m_jit.sub32(patternIndex, patternTemp);
        if (m_direction == Backward)
            m_jit.add32(patternTemp, patternIndex);
    }

    void generateBackReference(bool isNamed, size_t opIndex)
    {
        YarrOp& op = m_ops[opIndex];
        PatternTerm* term = op.m_term;

        unsigned subpatternId = term->backReferenceSubpatternId;
        unsigned duplicateNamedGroupId = (isNamed && m_pattern.hasDuplicateNamedCaptureGroups()) ? m_pattern.m_duplicateNamedGroupForSubpatternId[subpatternId] : 0;
        unsigned parenthesesFrameLocation = term->frameLocation;

        const MacroAssembler::RegisterID characterOrTemp = m_regs.regT0;
        const MacroAssembler::RegisterID patternTemp = m_regs.regT1;
        const MacroAssembler::RegisterID patternIndex = m_regs.regT2;
        m_usesT2 = true;

        MacroAssembler::RegisterID subpatternIdReg = InvalidGPRReg;

        storeToFrame(m_regs.index, parenthesesFrameLocation + BackTrackInfoBackReference::beginIndex());
        if (term->quantityType != QuantifierType::FixedCount || term->quantityMaxCount != 1)
            storeToFrame(MacroAssembler::TrustedImm32(0), parenthesesFrameLocation + BackTrackInfoBackReference::matchAmountIndex());

        MacroAssembler::JumpList matches;

        if (term->quantityType != QuantifierType::NonGreedy) {
            MacroAssembler::JumpList zeroLengthMatches;

            if (duplicateNamedGroupId) {
                if (!m_decodeSurrogatePairs)
                    subpatternIdReg  = m_regs.unicodeAndSubpatternIdTemp;
                else
                    subpatternIdReg  = patternTemp;

                loadSubPatternIdForDuplicateNamedGroup(duplicateNamedGroupId, subpatternIdReg);
                MacroAssembler::Jump emptySubpattern = m_jit.branch32(MacroAssembler::Equal, MacroAssembler::TrustedImm32(0), subpatternIdReg);
                if (term->quantityType != QuantifierType::FixedCount || term->quantityMaxCount != 1) {
                    // This is an empty match, which is successful.
                    matches.append(emptySubpattern);
                } else
                    zeroLengthMatches.append(emptySubpattern);

                loadSubPattern(subpatternIdReg, patternIndex, patternTemp);
            } else
                loadSubPattern(subpatternId, patternIndex, patternTemp);

            // An empty match is successful without consuming characters
            if (term->quantityType != QuantifierType::FixedCount || term->quantityMaxCount != 1) {
                matches.append(m_jit.branch32(MacroAssembler::Equal, MacroAssembler::TrustedImm32(-1), patternTemp));
                matches.append(m_jit.branch32(MacroAssembler::Equal, patternIndex, patternTemp));
            } else {
                zeroLengthMatches.append(m_jit.branch32(MacroAssembler::Equal, MacroAssembler::TrustedImm32(-1), patternTemp));
                MacroAssembler::Jump tryNonZeroMatch = m_jit.branch32(MacroAssembler::NotEqual, patternIndex, patternTemp);
                zeroLengthMatches.link(&m_jit);
                storeToFrame(MacroAssembler::TrustedImm32(1), parenthesesFrameLocation + BackTrackInfoBackReference::matchAmountIndex());
                if (term->quantityType == QuantifierType::Greedy)
                    storeToFrame(MacroAssembler::TrustedImm32(0), parenthesesFrameLocation + BackTrackInfoBackReference::backReferenceSizeIndex());
                matches.append(m_jit.jump());
                tryNonZeroMatch.link(&m_jit);
            }
        }

        switch (term->quantityType) {
        case QuantifierType::FixedCount: {
            MacroAssembler::Label outerLoop(&m_jit);

            // PatternIndex and patternTemp should contain the pattern start and end index at this point.
            computeBackReferenceSizeAndFirstPatternIndex(patternIndex, patternTemp);
            op.m_jumps.append(checkNotEnoughInput(patternTemp));

            matchBackreference(opIndex, op.m_jumps, characterOrTemp, patternIndex, patternTemp, subpatternIdReg == m_regs.unicodeAndSubpatternIdTemp ? subpatternIdReg : InvalidGPRReg);

            if (term->quantityMaxCount != 1) {
                loadFromFrame(parenthesesFrameLocation + BackTrackInfoBackReference::matchAmountIndex(), characterOrTemp);
                m_jit.add32(MacroAssembler::TrustedImm32(1), characterOrTemp);
                storeToFrame(characterOrTemp, parenthesesFrameLocation + BackTrackInfoBackReference::matchAmountIndex());
                matches.append(m_jit.branch32(MacroAssembler::Equal, MacroAssembler::Imm32(term->quantityMaxCount), characterOrTemp));
                if (duplicateNamedGroupId) {
                    if (m_decodeSurrogatePairs)
                        loadSubPatternIdForDuplicateNamedGroup(duplicateNamedGroupId, subpatternIdReg);
                    // At this point, we have already checked that subpatternIdReg has a valid subpatternId.
                    loadSubPattern(subpatternIdReg, patternIndex, patternTemp);
                } else
                    loadSubPattern(subpatternId, patternIndex, patternTemp);
                m_jit.jump(outerLoop);
            }
            matches.link(&m_jit);

            storeToFrame(MacroAssembler::TrustedImm32(1), parenthesesFrameLocation + BackTrackInfoBackReference::matchAmountIndex());
            break;
        }

        case QuantifierType::Greedy: {
            MacroAssembler::JumpList incompleteMatches;

            MacroAssembler::Label outerLoop(&m_jit);

            // PatternIndex and patternTemp should contain the pattern start and end index at this point.
            computeBackReferenceSizeAndFirstPatternIndex(patternIndex, patternTemp);
            storeToFrame(patternTemp, parenthesesFrameLocation + BackTrackInfoBackReference::backReferenceSizeIndex());

            matches.append(checkNotEnoughInput(patternTemp));

            matchBackreference(opIndex, incompleteMatches, characterOrTemp, patternIndex, patternTemp, subpatternIdReg == m_regs.unicodeAndSubpatternIdTemp ? subpatternIdReg : InvalidGPRReg);

            loadFromFrame(parenthesesFrameLocation + BackTrackInfoBackReference::matchAmountIndex(), characterOrTemp);
            m_jit.add32(MacroAssembler::TrustedImm32(1), characterOrTemp);
            storeToFrame(characterOrTemp, parenthesesFrameLocation + BackTrackInfoBackReference::matchAmountIndex());
            if (term->quantityMaxCount != quantifyInfinite)
                matches.append(m_jit.branch32(MacroAssembler::Equal, MacroAssembler::Imm32(term->quantityMaxCount), characterOrTemp));
            if (duplicateNamedGroupId) {
                if (m_decodeSurrogatePairs)
                    loadSubPatternIdForDuplicateNamedGroup(duplicateNamedGroupId, subpatternIdReg);
                // At this point, we have already checked that subpatternIdReg has a valid subpatternId.
                loadSubPattern(subpatternIdReg, patternIndex, patternTemp);
            } else
                loadSubPattern(subpatternId, patternIndex, patternTemp);

            // Store current index in frame for restoring after a partial match
            storeToFrame(m_regs.index, parenthesesFrameLocation + BackTrackInfoBackReference::beginIndex());
            m_jit.jump(outerLoop);

            incompleteMatches.link(&m_jit);
            loadFromFrame(parenthesesFrameLocation + BackTrackInfoBackReference::beginIndex(), m_regs.index);

            matches.link(&m_jit);
            defineReentryLabel(op);
            break;
        }

        case QuantifierType::NonGreedy: {
            MacroAssembler::JumpList incompleteMatches;
            MacroAssembler::JumpList zeroLengthMatches;

            // Save the initial index before matching so we can restore it
            // if backtracking fails completely. We reuse the backReferenceSize
            // frame slot, which is only used by Greedy for storing match size.
            // beginIndex cannot be used here because it is overwritten on
            // each reentry iteration for partial match recovery.
            storeToFrame(m_regs.index, parenthesesFrameLocation + BackTrackInfoBackReference::backReferenceSizeIndex());
            matches.append(m_jit.jump());

            defineReentryLabel(op);

            if (duplicateNamedGroupId) {
                if (!m_decodeSurrogatePairs)
                    subpatternIdReg  = m_regs.unicodeAndSubpatternIdTemp;
                else
                    subpatternIdReg  = patternTemp;

                loadSubPatternIdForDuplicateNamedGroup(duplicateNamedGroupId, subpatternIdReg);
                zeroLengthMatches.append(m_jit.branch32(MacroAssembler::Equal, MacroAssembler::TrustedImm32(0), subpatternIdReg));

                loadSubPattern(subpatternIdReg, patternIndex, patternTemp);
            } else
                loadSubPattern(subpatternId, patternIndex, patternTemp);

            // An empty match is successful without consuming characters
            zeroLengthMatches.append(m_jit.branch32(MacroAssembler::Equal, MacroAssembler::TrustedImm32(-1), patternTemp));
            MacroAssembler::Jump tryNonZeroMatch = m_jit.branch32(MacroAssembler::NotEqual, patternIndex, patternTemp);
            zeroLengthMatches.link(&m_jit);
            storeToFrame(MacroAssembler::TrustedImm32(1), parenthesesFrameLocation + BackTrackInfoBackReference::matchAmountIndex());
            matches.append(m_jit.jump());
            tryNonZeroMatch.link(&m_jit);

            // Check if we have input remaining to match.
            // Update beginIndex before the check so the backtrack code's
            // zero-width progress guard sees the current position even
            // when checkNotEnoughInput bails out early.
            storeToFrame(m_regs.index, parenthesesFrameLocation + BackTrackInfoBackReference::beginIndex());
            computeBackReferenceSizeAndFirstPatternIndex(patternIndex, patternTemp);
            matches.append(checkNotEnoughInput(patternTemp));

            matchBackreference(opIndex, incompleteMatches, characterOrTemp, patternIndex, patternTemp, subpatternIdReg == m_regs.unicodeAndSubpatternIdTemp ? subpatternIdReg : InvalidGPRReg);

            matches.append(m_jit.jump());

            incompleteMatches.link(&m_jit);
            loadFromFrame(parenthesesFrameLocation + BackTrackInfoBackReference::beginIndex(), m_regs.index);

            matches.link(&m_jit);
            break;
        }
        }
    }
    void backtrackBackReference(size_t opIndex)
    {
        YarrOp& op = m_ops[opIndex];
        PatternTerm* term = op.m_term;

        op.m_jumps.link(&m_jit);
        m_backtrackingState.link(*this, op);

        MacroAssembler::JumpList failures;

        unsigned parenthesesFrameLocation = term->frameLocation;
        switch (term->quantityType) {
        case QuantifierType::FixedCount:
            loadFromFrame(parenthesesFrameLocation + BackTrackInfoBackReference::beginIndex(), m_regs.index);
            break;

        case QuantifierType::Greedy: {
            const MacroAssembler::RegisterID matchAmount = m_regs.regT0;
            const MacroAssembler::RegisterID matchSize = m_regs.regT1;

            loadFromFrame(parenthesesFrameLocation + BackTrackInfoBackReference::matchAmountIndex(), matchAmount);
            failures.append(m_jit.branchTest32(MacroAssembler::Zero, matchAmount));

            loadFromFrame(parenthesesFrameLocation + BackTrackInfoBackReference::backReferenceSizeIndex(), matchSize);
            rewindIndex(matchSize);

            m_jit.sub32(MacroAssembler::TrustedImm32(1), matchAmount);
            storeToFrame(matchAmount, parenthesesFrameLocation + BackTrackInfoBackReference::matchAmountIndex());
            m_jit.jump(op.m_reentry);
            break;
        }

        case QuantifierType::NonGreedy: {
            const MacroAssembler::RegisterID matchAmount = m_regs.regT0;
            const MacroAssembler::RegisterID beginIndex = m_regs.regT1;

            MacroAssembler::JumpList nonGreedyFailures;
            nonGreedyFailures.append(atEndOfInput());
            loadFromFrame(parenthesesFrameLocation + BackTrackInfoBackReference::matchAmountIndex(), matchAmount);
            if (term->quantityMaxCount != quantifyInfinite)
                nonGreedyFailures.append(m_jit.branch32(MacroAssembler::AboveOrEqual, matchAmount, MacroAssembler::Imm32(term->quantityMaxCount)));

            // If the index hasn't advanced past beginIndex and matchAmount > 0,
            // the backreference matched zero-width (undefined or empty capture).
            // Repeating zero-width matches cannot make progress, so fail.
            loadFromFrame(parenthesesFrameLocation + BackTrackInfoBackReference::beginIndex(), beginIndex);
            MacroAssembler::Jump indexAdvanced = m_jit.branch32(MacroAssembler::NotEqual, m_regs.index, beginIndex);
            nonGreedyFailures.append(m_jit.branchTest32(MacroAssembler::NonZero, matchAmount));
            indexAdvanced.link(&m_jit);

            m_jit.add32(MacroAssembler::TrustedImm32(1), matchAmount);
            storeToFrame(matchAmount, parenthesesFrameLocation + BackTrackInfoBackReference::matchAmountIndex());
            m_jit.jump(op.m_reentry);

            nonGreedyFailures.link(&m_jit);
            // Restore the initial index saved before any NonGreedy matching.
            loadFromFrame(parenthesesFrameLocation + BackTrackInfoBackReference::backReferenceSizeIndex(), m_regs.index);
            break;
        }
        }
        failures.link(&m_jit);
        m_backtrackingState.fallthrough();
    }

    void generatePatternCharacterOnce(size_t opIndex, MatchTargets& matchTargets)
    {
        YarrOp& op = m_ops[opIndex];

        if (op.m_isDeadCode)
            return;

        MatchTargets defaultMatchTargets(matchTargets.hasFailedTarget() ? matchTargets.matchFailed() : op.m_jumps, MatchTargets::PreferredTarget::MatchSuccessFallThrough);
        MatchTargets lastMatchTargets(matchTargets.matchSucceeded(), matchTargets.hasFailedTarget() ? matchTargets.matchFailed() : op.m_jumps, matchTargets.preferredTarget());

        // m_ops always ends with a YarrOpCode::BodyAlternativeEnd or YarrOpCode::MatchFailed
        // node, so there must always be at least one more node.
        ASSERT(opIndex + 1 < m_ops.size());

        const MacroAssembler::RegisterID character = m_regs.regT0;
#if CPU(X86_64) || CPU(ARM64) || CPU(RISCV64)
        unsigned maxCharactersAtOnce = m_charSize == CharSize::Char8 ? 8 : 4;
#else
        unsigned maxCharactersAtOnce = m_charSize == CharSize::Char8 ? 4 : 2;
#endif

        uint64_t charMask = m_charSize == CharSize::Char8 ? 0xff : 0xffff;
        Vector<YarrOp*, 16> opList;
        unsigned firstPosition = op.m_term->inputPosition;
        unsigned lastPosition = firstPosition;
        auto firstChar = op.m_term->patternCharacter;
        bool have16BitCharacter = !isLatin1(firstChar);

        // For case-insesitive compares, non-ascii characters that have different
        // upper & lower case representations are converted to a character class.
        ASSERT(!op.m_term->ignoreCase() || isASCIIAlpha(firstChar) || isCanonicallyUniqueCharacter(firstChar));

        if (m_direction == Backward || (m_decodeSurrogatePairs && (!U_IS_BMP(firstChar) || U16_IS_SURROGATE(firstChar)))) {
            // The first term we are considering is Backward, or a non-BMP or dangling surrogate char in unicode pattern. Just try matching it and be done.
            uint64_t charToMatch = firstChar;

            auto offset = op.m_checkedOffset - op.m_term->inputPosition;

            if (!matchTargets.hasSucceedTarget() || m_ops[opIndex + 1].m_op == YarrOpCode::Term)
                defaultMatchTargets.appendFailed(jumpIfCharNotEquals(charToMatch, offset, character, op.m_term->ignoreCase()));
            else
                matchTargets.appendSucceeded(jumpIfCharEquals(charToMatch, offset, character, op.m_term->ignoreCase()));

            return;
        }

        opList.append(&m_ops[opIndex]);

        for (size_t i = opIndex + 1; i < m_ops.size(); ++i) {
            YarrOp* currOp = &m_ops[i];
            if (currOp->m_op != YarrOpCode::Term)
                break;

            PatternTerm* currTerm = currOp->m_term;

            // YarrJIT handles decoded surrogate pair as one character if unicode flag is enabled.
            // Note that the numberCharacters become 1 while the width of the pattern character becomes 32bit in this case.
            if (currTerm->quantityType != QuantifierType::FixedCount
                || currTerm->quantityMaxCount != 1
                || (currTerm->type != PatternTerm::Type::PatternCharacter
                    && currTerm->type != PatternTerm::Type::CharacterClass)
                || (m_decodeSurrogatePairs
                    && ((currTerm->type == PatternTerm::Type::PatternCharacter && (!U_IS_BMP(currTerm->patternCharacter) || U16_IS_SURROGATE(currTerm->patternCharacter)))
                        || (currTerm->type == PatternTerm::Type::CharacterClass && (currTerm->characterClass->hasNonBMPCharacters()
                            || currTerm->invert())))))
                break;

            unsigned currPosition = currTerm->inputPosition;

            constexpr unsigned maxGroupingDistance = 16;

            if (currPosition > lastPosition) {
                // If the next term is too far away, we'll handle it by itself
                if (currPosition > lastPosition + maxGroupingDistance)
                    break;
                if (currPosition > lastPosition + 1)
                    opList.insertFill(lastPosition - firstPosition + 1, nullptr, currPosition - lastPosition - 1);
                opList.append(currOp);
                lastPosition = currPosition;
            } else if (currPosition < firstPosition) {
                // If the next term is too far away, we'll handle it by itself
                if (currPosition < firstPosition - maxGroupingDistance)
                    break;
                opList.insertFill(0, nullptr, firstPosition - currPosition);
                opList.first() = currOp;
                firstPosition = currPosition;
            } else {
                ASSERT(opList[currPosition - firstPosition] == nullptr);
                opList[currPosition - firstPosition] = currOp;
            }
        }

        // Prune list after first hole and check for 16 bit characters. Also mark "dead" terms that will be checked as part of this term's processing.
        bool foundFirstCharTerm = opList[0]->m_term->type == PatternTerm::Type::PatternCharacter;
        size_t firstCharTermIndex = 0;
        for (size_t i = 1; i < opList.size(); ++i) {
            YarrOp* currOp = opList[i];

            if (!currOp) {
                // If we have characters, break out
                if (foundFirstCharTerm) {
                    opList.shrink(i);
                    break;
                }
                // Otherwise, we're still in the non-character prefix
                continue;
            }

            if (currOp->m_term->type == PatternTerm::Type::PatternCharacter) {
                // For case-insesitive compares, non-ascii characters that have different
                // upper & lower case representations are converted to a character class.
                ASSERT(!currOp->m_term->ignoreCase() || isASCIIAlpha(currOp->m_term->patternCharacter) || isCanonicallyUniqueCharacter(currOp->m_term->patternCharacter));
                if (foundFirstCharTerm)
                    currOp->m_isDeadCode = true;
                else {
                    foundFirstCharTerm = true;
                    firstCharTermIndex = i;
                }
                have16BitCharacter |= !isLatin1(currOp->m_term->patternCharacter);
            }
        }

        // We definitely should have a PatternCharacter, otherwise we shouldn't have gotten here
        // This assertion also checks that firstCharTermIndex is correct
        ASSERT(foundFirstCharTerm);
        if (firstCharTermIndex)
            opList.removeAt(0, firstCharTermIndex);

        if (have16BitCharacter && (m_charSize == CharSize::Char8)) {
            // Have a 16 bit pattern character and an 8 bit string - short circuit
            defaultMatchTargets.appendFailed(m_jit.jump());
            return;
        }

        // Remove all trailing character class terms.
        while (!opList.isEmpty() && opList.last()->m_term->type == PatternTerm::Type::CharacterClass)
            opList.removeLast();

        RELEASE_ASSERT(!opList.isEmpty());

        auto checkedOffset = opList[0]->m_checkedOffset;

        unsigned startPosition = opList[0]->m_term->inputPosition;
        unsigned numCharsToCheck { 0 };
        unsigned charsCheckedLastIter { 0 };

        for (size_t opListIdx = 0; opListIdx < opList.size(); opListIdx += numCharsToCheck, startPosition += numCharsToCheck, charsCheckedLastIter = numCharsToCheck) {
            // Skip past leading non-Character terms.
            for (; opListIdx < opList.size(); ++opListIdx, ++startPosition) {
                YarrOp* currOp = opList[opListIdx];
                ASSERT(currOp);
                if (currOp->m_term->type == PatternTerm::Type::PatternCharacter)
                    break;
            }

            if (opListIdx == opList.size()) {
                // The remaining term(s) are all character classes. Our work here is done.
                return;
            }

            unsigned numCharsRemaining = opList.size() - opListIdx;
            unsigned negativeOffset = 0;
            numCharsToCheck = std::min(numCharsRemaining, maxCharactersAtOnce);

            // We want to do the minimul number of load, compare and branch blocks.
            // This means that we want to do overlapping loads and masking if that is profitable.
            // For example, if we have 7 adjacent characters, we want to do two load32, compare and branch
            // groups with the second group offset by 1 byte. If that group of 7 adjacent characters
            // occurs after a group of 8, we want to do one load64, compare and branch offset by one byte.
            // The goal is to do as many larger loads first, followed by one smaller one.
            // After this adjustment, numCharsToCheck should be 1, 2, 4 or 8.
            switch (numCharsToCheck) {
            case 3:
                if (charsCheckedLastIter >= 4) {
                    numCharsToCheck = 4;
                    negativeOffset = 1;
                } else
                    numCharsToCheck = 2;
                break;
            case 5:
                if (charsCheckedLastIter == 8) {
                    numCharsToCheck = 8;
                    negativeOffset = 3;
                } else
                    numCharsToCheck = 4;
                break;
            case 6:
                if (charsCheckedLastIter == 8) {
                    numCharsToCheck = 8;
                    negativeOffset = 2;
                } else
                    numCharsToCheck = 4;
                break;
            case 7:
                if (charsCheckedLastIter == 8) {
                    numCharsToCheck = 8;
                    negativeOffset = 1;
                } else if (charsCheckedLastIter == 4) {
                    numCharsToCheck = 4;
                    negativeOffset = 1;
                } else
                    numCharsToCheck = 4;
                break;
            default:
                break;
            }

            if (negativeOffset) {
                opListIdx -= negativeOffset;
                startPosition -= negativeOffset;
            }

            ASSERT(numCharsToCheck == 1 || numCharsToCheck == 2 || numCharsToCheck == 4 || numCharsToCheck == 8);

            auto calcShiftAmount = [&] (unsigned positionInLoad) {
                return (m_charSize == CharSize::Char8 ? 8 : 16) * positionInLoad;
            };

            char32_t currentCharacter { 0 };
            uint64_t allCharacters { 0 };
            uint64_t caseMask { 0 };
            uint64_t ignoredCharsMask { 0 };
            unsigned positionInLoad = 0;
            unsigned firstCharInLoad = opListIdx + negativeOffset;
            unsigned lastCharInLoad { 0 };
            for (unsigned i = 0; i < negativeOffset; ++i, ++positionInLoad)
                ignoredCharsMask |= charMask << calcShiftAmount(positionInLoad);

            for (auto i = opListIdx + negativeOffset; i < opListIdx + numCharsToCheck; ++i, ++positionInLoad) {
                YarrOp* currOp = opList[i];

                ASSERT(currOp);

                PatternTerm* currTerm = currOp->m_term;

                unsigned shiftAmount = calcShiftAmount(positionInLoad);

                if (currTerm->type == PatternTerm::Type::PatternCharacter) {
                    currentCharacter = currTerm->patternCharacter;

                    lastCharInLoad = i;
                    allCharacters |= (static_cast<uint64_t>(currentCharacter) << shiftAmount);
                    if (currTerm->ignoreCase() && isASCIIAlpha(currentCharacter))
                        caseMask |= 32ULL << shiftAmount;
                } else if (currTerm->type == PatternTerm::Type::CharacterClass)
                    ignoredCharsMask |= charMask << shiftAmount;
            }

            auto numRealCharsToCheck = roundUpToPowerOfTwo(lastCharInLoad - firstCharInLoad + 1);

            MatchTargets* matchTargetForFinalComparison = (opListIdx + numCharsToCheck >= opList.size() && m_ops[opIndex + opList.size()].m_op != YarrOpCode::Term) ? &lastMatchTargets : &defaultMatchTargets;

            if (m_charSize == CharSize::Char8) {
                auto check1 = [&] (Checked<unsigned> offset, char32_t characters, uint16_t caseMask, MatchTargets& matchTargets) {
                    readCharacter(offset, character);
                    if (caseMask)
                        m_jit.or32(MacroAssembler::Imm32(caseMask), character);
                    if (!matchTargets.hasSucceedTarget())
                        defaultMatchTargets.appendFailed(m_jit.branch32(MacroAssembler::NotEqual, character, MacroAssembler::Imm32(characters | caseMask)));
                    else
                        matchTargets.appendSucceeded(m_jit.branch32(MacroAssembler::Equal, character, MacroAssembler::Imm32(characters | caseMask)));
                };

                auto check2 = [&] (Checked<unsigned> offset, uint16_t characters, uint16_t caseMask, MatchTargets& matchTargets) {
                    m_jit.load16Unaligned(negativeOffsetIndexedAddress(offset, character), character);
                    if (caseMask)
                        m_jit.or32(MacroAssembler::Imm32(caseMask), character);
                    if (!matchTargets.hasSucceedTarget())
                        defaultMatchTargets.appendFailed(m_jit.branch32(MacroAssembler::NotEqual, character, MacroAssembler::Imm32(characters | caseMask)));
                    else
                        matchTargets.appendSucceeded(m_jit.branch32(MacroAssembler::Equal, character, MacroAssembler::Imm32(characters | caseMask)));
                };

                auto check4 = [&] (Checked<unsigned> offset, unsigned characters, unsigned caseMask, uint64_t ignoredCharsMask, MatchTargets& matchTargets) {
                    m_jit.load32WithUnalignedHalfWords(negativeOffsetIndexedAddress(offset, character), character);
                    if (ignoredCharsMask)
                        m_jit.and32(MacroAssembler::Imm32(~ignoredCharsMask), character);
                    if (caseMask)
                        m_jit.or32(MacroAssembler::Imm32(caseMask), character);
                    if (!matchTargets.hasSucceedTarget())
                        defaultMatchTargets.appendFailed(m_jit.branch32(MacroAssembler::NotEqual, character, MacroAssembler::Imm32(characters | caseMask)));
                    else
                        matchTargets.appendSucceeded(m_jit.branch32(MacroAssembler::Equal, character, MacroAssembler::Imm32(characters | caseMask)));
                };

#if CPU(X86_64) || CPU(ARM64) || CPU(RISCV64)
                auto check8 = [&] (Checked<unsigned> offset, uint64_t characters, uint64_t caseMask, uint64_t ignoredCharsMask, MatchTargets& matchTargets) {
                    m_jit.load64(negativeOffsetIndexedAddress(offset, character), character);
                    if (ignoredCharsMask)
                        m_jit.and64(MacroAssembler::TrustedImm64(~ignoredCharsMask), character);
                    if (caseMask)
                        m_jit.or64(MacroAssembler::TrustedImm64(caseMask), character);
                    if (!matchTargets.hasSucceedTarget())
                        defaultMatchTargets.appendFailed(m_jit.branch64(MacroAssembler::NotEqual, character, MacroAssembler::TrustedImm64(characters | caseMask)));
                    else
                        matchTargets.appendSucceeded(m_jit.branch64(MacroAssembler::Equal, character, MacroAssembler::TrustedImm64(characters | caseMask)));
                };
#endif

                switch (numRealCharsToCheck) {
                case 1:
                    ASSERT(~ignoredCharsMask);
                    check1(checkedOffset - startPosition, allCharacters & 0xff, caseMask & 0xff, *matchTargetForFinalComparison);
                    break;
                case 2: {
                    ASSERT(~ignoredCharsMask);
                    check2(checkedOffset - startPosition, allCharacters & 0xffff, caseMask & 0xffff, *matchTargetForFinalComparison);
                    break;
                }
                case 4: {
                    check4(checkedOffset - startPosition, allCharacters & 0xffffffff, caseMask & 0xffffffff, ignoredCharsMask, *matchTargetForFinalComparison);
                    break;
                }
#if CPU(X86_64) || CPU(ARM64) || CPU(RISCV64)
                case 8: {
                    check8(checkedOffset - startPosition, allCharacters, caseMask, ignoredCharsMask, *matchTargetForFinalComparison);
                    break;
                }
#endif
                default:
                    ASSERT_NOT_REACHED();
                    break;
                }
            } else {
                // m_charSize == CharSize::Char16
                auto check1 = [&] (Checked<unsigned> offset, char32_t characters, uint16_t caseMask, MatchTargets& matchTargets) {
                    if (!matchTargets.hasSucceedTarget())
                        defaultMatchTargets.appendFailed(jumpIfCharNotEquals(characters, offset, character, caseMask));
                    else
                        matchTargets.appendSucceeded(jumpIfCharEquals(characters, offset, character, caseMask));
                };

                auto check2 = [&] (Checked<unsigned> offset, unsigned characters, unsigned caseMask, MatchTargets& matchTargets) {
                    m_jit.load32WithUnalignedHalfWords(negativeOffsetIndexedAddress(offset, character), character);
                    if (caseMask)
                        m_jit.or32(MacroAssembler::Imm32(caseMask), character);
                    if (!matchTargets.hasSucceedTarget())
                        defaultMatchTargets.appendFailed(m_jit.branch32(MacroAssembler::NotEqual, character, MacroAssembler::Imm32(characters | caseMask)));
                    else
                        matchTargets.appendSucceeded(m_jit.branch32(MacroAssembler::Equal, character, MacroAssembler::Imm32(characters | caseMask)));
                };

#if CPU(X86_64) || CPU(ARM64) || CPU(RISCV64)
                auto check4 = [&] (Checked<unsigned> offset, uint64_t characters, uint64_t caseMask, uint64_t ignoredCharsMask, MatchTargets& matchTargets) {
                    m_jit.load64(negativeOffsetIndexedAddress(offset, character), character);
                    if (ignoredCharsMask)
                        m_jit.and64(MacroAssembler::TrustedImm64(~ignoredCharsMask), character);
                    if (caseMask)
                        m_jit.or64(MacroAssembler::TrustedImm64(caseMask), character);
                    if (!matchTargets.hasSucceedTarget())
                        defaultMatchTargets.appendFailed(m_jit.branch64(MacroAssembler::NotEqual, character, MacroAssembler::TrustedImm64(characters | caseMask)));
                    else
                        matchTargets.appendSucceeded(m_jit.branch64(MacroAssembler::Equal, character, MacroAssembler::TrustedImm64(characters | caseMask)));
                };
#endif

                switch (numRealCharsToCheck) {
                case 1:
                    ASSERT(~ignoredCharsMask);
                    check1(checkedOffset - startPosition, allCharacters & 0xffffffff, caseMask & 0xffffffff, *matchTargetForFinalComparison);
                    break;
                case 2: {
                    ASSERT(~ignoredCharsMask);
                    check2(checkedOffset - startPosition, allCharacters & 0xffffffff, caseMask & 0xffffffff, *matchTargetForFinalComparison);
                    break;
                }
#if CPU(X86_64) || CPU(ARM64) || CPU(RISCV64)
                case 4: {
                    check4(checkedOffset - startPosition, allCharacters, caseMask, ignoredCharsMask, *matchTargetForFinalComparison);
                    break;
                }
#endif
                default:
                    ASSERT_NOT_REACHED();
                    break;
                }
            }
        }
    }

    void backtrackPatternCharacterOnce(size_t opIndex)
    {
        backtrackTermDefault(opIndex);
    }

    void generatePatternCharacterFixed(size_t opIndex)
    {
        YarrOp& op = m_ops[opIndex];
        PatternTerm* term = op.m_term;
        char32_t ch = term->patternCharacter;

        const MacroAssembler::RegisterID character = m_regs.regT0;
        const MacroAssembler::RegisterID countRegister = m_regs.regT1;

        if (m_decodeSurrogatePairs)
            op.m_jumps.append(jumpIfNoAvailableInput());

        Checked<unsigned> scaledMaxCount = term->quantityMaxCount;
        scaledMaxCount *= U_IS_BMP(ch) ? 1 : 2;
        positionFromIndex(scaledMaxCount, countRegister);

        MacroAssembler::Label loop(&m_jit);
        readCharacter(op.m_checkedOffset - term->inputPosition - scaledMaxCount, character, countRegister);
        // For case-insesitive compares, non-ascii characters that have different
        // upper & lower case representations are converted to a character class.
        ASSERT(!term->ignoreCase() || isASCIIAlpha(ch) || isCanonicallyUniqueCharacter(ch));
        if (term->ignoreCase() && isASCIIAlpha(ch)) {
            m_jit.or32(MacroAssembler::TrustedImm32(0x20), character);
            ch |= 0x20;
        }

        op.m_jumps.append(m_jit.branch32(MacroAssembler::NotEqual, character, MacroAssembler::Imm32(ch)));
        advance(countRegister, MacroAssembler::TrustedImm32(m_decodeSurrogatePairs && !U_IS_BMP(ch) ? 2 : 1));
        m_jit.branch32(MacroAssembler::NotEqual, countRegister, m_regs.index).linkTo(loop, &m_jit);
    }
    void backtrackPatternCharacterFixed(size_t opIndex)
    {
        backtrackTermDefault(opIndex);
    }

    void generatePatternCharacterGreedy(size_t opIndex)
    {
        YarrOp& op = m_ops[opIndex];
        PatternTerm* term = op.m_term;
        char32_t ch = term->patternCharacter;

        const MacroAssembler::RegisterID character = m_regs.regT0;
        const MacroAssembler::RegisterID countRegister = m_regs.regT1;

        m_jit.move(MacroAssembler::TrustedImm32(0), countRegister);

        // Unless have a 16 bit pattern character and an 8 bit string - short circuit
        if (!(!isLatin1(ch) && (m_charSize == CharSize::Char8))) {
            MacroAssembler::JumpList failures;
            MacroAssembler::Label loop(&m_jit);
            failures.append(atEndOfInput());
            failures.append(jumpIfCharNotEquals(ch, op.m_checkedOffset - term->inputPosition, character, term->ignoreCase()));

            consumeIndex(MacroAssembler::TrustedImm32(1));
            if (m_decodeSurrogatePairs && !U_IS_BMP(ch)) {
                MacroAssembler::Jump surrogatePairOk = notAtEndOfInput();
                rewindIndex(MacroAssembler::TrustedImm32(1));
                failures.append(m_jit.jump());
                surrogatePairOk.link(&m_jit);
                consumeIndex(MacroAssembler::TrustedImm32(1));
            }
            m_jit.add32(MacroAssembler::TrustedImm32(1), countRegister);

            if (term->quantityMaxCount == quantifyInfinite)
                m_jit.jump(loop);
            else
                m_jit.branch32(MacroAssembler::NotEqual, countRegister, MacroAssembler::Imm32(term->quantityMaxCount)).linkTo(loop, &m_jit);

            failures.link(&m_jit);
        }
        defineReentryLabel(op);

        storeToFrame(countRegister, term->frameLocation + BackTrackInfoPatternCharacter::matchAmountIndex());
    }
    void backtrackPatternCharacterGreedy(size_t opIndex)
    {
        YarrOp& op = m_ops[opIndex];
        PatternTerm* term = op.m_term;

        const MacroAssembler::RegisterID countRegister = m_regs.regT1;

        m_backtrackingState.link(*this, op);

        if (term->possessive()) {
            // When term is possessive, we do not need to do backtracking.
            // Just rewind index completely and falling through to the next backtracking.
            loadFromFrame(term->frameLocation + BackTrackInfoPatternCharacter::matchAmountIndex(), countRegister);
            if (m_decodeSurrogatePairs && !U_IS_BMP(term->patternCharacter))
                m_jit.lshift32(MacroAssembler::TrustedImm32(1), countRegister);
            rewindIndex(countRegister);
            m_backtrackingState.fallthrough();
            return;
        }

        loadFromFrame(term->frameLocation + BackTrackInfoPatternCharacter::matchAmountIndex(), countRegister);
        m_backtrackingState.append(m_jit.branchTest32(MacroAssembler::Zero, countRegister));
        m_jit.sub32(MacroAssembler::TrustedImm32(1), countRegister);
        rewindIndex(MacroAssembler::TrustedImm32(m_decodeSurrogatePairs && !U_IS_BMP(term->patternCharacter) ? 2 : 1));
        m_jit.jump(op.m_reentry);
    }

    void generatePatternCharacterNonGreedy(size_t opIndex)
    {
        YarrOp& op = m_ops[opIndex];
        PatternTerm* term = op.m_term;

        const MacroAssembler::RegisterID countRegister = m_regs.regT1;

        m_jit.move(MacroAssembler::TrustedImm32(0), countRegister);
        defineReentryLabel(op);
        storeToFrame(countRegister, term->frameLocation + BackTrackInfoPatternCharacter::matchAmountIndex());
    }
    void backtrackPatternCharacterNonGreedy(size_t opIndex)
    {
        YarrOp& op = m_ops[opIndex];
        PatternTerm* term = op.m_term;
        char32_t ch = term->patternCharacter;

        const MacroAssembler::RegisterID character = m_regs.regT0;
        const MacroAssembler::RegisterID countRegister = m_regs.regT1;

        m_backtrackingState.link(*this, op);

        loadFromFrame(term->frameLocation + BackTrackInfoPatternCharacter::matchAmountIndex(), countRegister);

        // Unless have a 16 bit pattern character and an 8 bit string - short circuit
        if (!(!isLatin1(ch) && (m_charSize == CharSize::Char8))) {
            MacroAssembler::JumpList nonGreedyFailures;
            nonGreedyFailures.append(atEndOfInput());
            if (term->quantityMaxCount != quantifyInfinite)
                nonGreedyFailures.append(m_jit.branch32(MacroAssembler::Equal, countRegister, MacroAssembler::Imm32(term->quantityMaxCount)));
            nonGreedyFailures.append(jumpIfCharNotEquals(ch, op.m_checkedOffset - term->inputPosition, character, term->ignoreCase()));

            consumeIndex(MacroAssembler::TrustedImm32(1));
            if (m_decodeSurrogatePairs && !U_IS_BMP(ch)) {
                MacroAssembler::Jump surrogatePairOk = notAtEndOfInput();
                rewindIndex(MacroAssembler::TrustedImm32(1));
                nonGreedyFailures.append(m_jit.jump());
                surrogatePairOk.link(&m_jit);
                consumeIndex(MacroAssembler::TrustedImm32(1));
            }
            m_jit.add32(MacroAssembler::TrustedImm32(1), countRegister);

            m_jit.jump(op.m_reentry);
            nonGreedyFailures.link(&m_jit);
        }

        if (m_decodeSurrogatePairs && !U_IS_BMP(ch)) {
            // subtract countRegister*2 for non-BMP characters
            m_jit.lshift32(MacroAssembler::TrustedImm32(1), countRegister);
        }

        rewindIndex(countRegister);
        m_backtrackingState.fallthrough();
    }

    void generateCharacterClassOnce(size_t opIndex)
    {
        YarrOp& op = m_ops[opIndex];
        PatternTerm* term = op.m_term;

        const MacroAssembler::RegisterID character = m_regs.regT0;
        const MacroAssembler::RegisterID scratch = m_regs.regT1;

        if (m_decodeSurrogatePairs) {
            op.m_jumps.append(jumpIfNoAvailableInput());
            storeToFrame(m_regs.index, term->frameLocation + BackTrackInfoCharacterClass::beginIndex());
        }

        if (m_decodeSurrogatePairs && !term->invert() && m_direction == Forward) {
            if (auto sharedLead = term->characterClass->hasSharedLeadSurrogate()) {
                CharacterClass trailsOnlyClass;
                buildTrailsOnlyClass(*term->characterClass, trailsOnlyClass);
                readSurrogatePairAndMatchTrailForSharedLead(op.m_checkedOffset - term->inputPosition, character, scratch, m_regs.index, sharedLead.value(), &trailsOnlyClass, op.m_jumps);
                return;
            }
        }

        readCharacterForCharacterClassTerm(op.m_checkedOffset - term->inputPosition, character, term);

        matchCharacterClassTermInner(term, op.m_jumps, character, scratch);

        if (m_decodeSurrogatePairs && (!term->characterClass->hasOneCharacterSize() || term->invert())) {
            MacroAssembler::Jump isBMPChar = m_jit.branch32(MacroAssembler::LessThan, character, MacroAssembler::TrustedImm32(0x10000));
            op.m_jumps.append(atEndOfInput());
            consumeIndex(MacroAssembler::TrustedImm32(1));
            isBMPChar.link(&m_jit);
        }
    }

    void backtrackCharacterClassOnce(size_t opIndex, bool fallThroughToCharacterClassFixedCount)
    {
        UNUSED_PARAM(fallThroughToCharacterClassFixedCount);
        if (m_decodeSurrogatePairs) {
            YarrOp& op = m_ops[opIndex];
            PatternTerm* term = op.m_term;

            m_backtrackingState.link(*this, op);
            // Skip the load if the previous term's backtrack reloads the index anyway.
            if (!fallThroughToCharacterClassFixedCount)
                loadFromFrame(term->frameLocation + BackTrackInfoCharacterClass::beginIndex(), m_regs.index);
            m_backtrackingState.fallthrough();
        }
        backtrackTermDefault(opIndex);
    }

    void generateCharacterClassFixed(size_t opIndex)
    {
        YarrOp& op = m_ops[opIndex];
        PatternTerm* term = op.m_term;

        const MacroAssembler::RegisterID character = m_regs.regT0;
        const MacroAssembler::RegisterID countRegister = m_regs.regT1;
        const MacroAssembler::RegisterID scratch = m_regs.regT2;
        m_usesT2 = true;

        if (m_decodeSurrogatePairs) {
            if (!term->isFixedWidthCharacterClass())
                storeToFrame(m_regs.index, term->frameLocation + BackTrackInfoCharacterClass::beginIndex());
            op.m_jumps.append(jumpIfNoAvailableInput());
        }

        Checked<unsigned> scaledMaxCount = term->quantityMaxCount;

        bool nonBMPOnly = m_decodeSurrogatePairs && !term->invert() && term->characterClass->hasOnlyNonBMPCharacters();
        if (nonBMPOnly)
            scaledMaxCount *= 2;

        if (nonBMPOnly && m_direction == Forward) {
            if (auto sharedLead = term->characterClass->hasSharedLeadSurrogate()) {
                // Replace tryReadUnicodeCharImpl + full-codepoint class match
                // with a single 32-bit pair load + lead check + trail-only class match.
                ASSERT(term->isFixedWidthCharacterClass());
                CharacterClass trailsOnlyClass;
                buildTrailsOnlyClass(*term->characterClass, trailsOnlyClass);

                m_jit.sub32(m_regs.index, MacroAssembler::Imm32(scaledMaxCount), countRegister);

                MacroAssembler::Label sharedLoop(&m_jit);
                readSurrogatePairAndMatchTrailForSharedLead(op.m_checkedOffset - term->inputPosition - scaledMaxCount, character, scratch, countRegister, sharedLead.value(), &trailsOnlyClass, op.m_jumps);
                m_jit.add32(MacroAssembler::TrustedImm32(2), countRegister);
                m_jit.branch32(MacroAssembler::NotEqual, countRegister, m_regs.index).linkTo(sharedLoop, &m_jit);
                return;
            }
        }

        positionFromIndex(scaledMaxCount, countRegister);

        MacroAssembler::Label loop(&m_jit);
        readCharacterForCharacterClassTerm(op.m_checkedOffset - term->inputPosition - scaledMaxCount, character, countRegister, term);

        matchCharacterClassTermInner(term, op.m_jumps, character, scratch);

        if (m_decodeSurrogatePairs) {
            if (term->isFixedWidthCharacterClass())
                advance(countRegister, MacroAssembler::TrustedImm32(term->characterClass->hasNonBMPCharacters() ? 2 : 1));
            else {
                advance(countRegister, MacroAssembler::TrustedImm32(1));
                MacroAssembler::Jump isBMPChar = m_jit.branch32(MacroAssembler::LessThan, character, MacroAssembler::TrustedImm32(0x10000));
                op.m_jumps.append(atEndOfInput());
                advance(countRegister, MacroAssembler::TrustedImm32(1));
                consumeIndex(MacroAssembler::TrustedImm32(1));
                isBMPChar.link(&m_jit);
            }
        } else
            advance(countRegister, MacroAssembler::TrustedImm32(1));

        m_jit.branch32(MacroAssembler::NotEqual, countRegister, m_regs.index).linkTo(loop, &m_jit);
    }

    void backtrackCharacterClassFixed(size_t opIndex)
    {
        if (m_decodeSurrogatePairs) {
            YarrOp& op = m_ops[opIndex];
            PatternTerm* term = op.m_term;
            if (!term->isFixedWidthCharacterClass()) {
                m_backtrackingState.link(*this, op);
                op.m_jumps.link(&m_jit);
                loadFromFrame(term->frameLocation + BackTrackInfoCharacterClass::beginIndex(), m_regs.index);
                m_backtrackingState.fallthrough();
                return;
            }
        }
        backtrackTermDefault(opIndex);
    }

    void generateCharacterClassGreedy(size_t opIndex)
    {
        YarrOp& op = m_ops[opIndex];
        PatternTerm* term = op.m_term;

        const MacroAssembler::RegisterID character = m_regs.regT0;
        const MacroAssembler::RegisterID countRegister = m_regs.regT1;
        const MacroAssembler::RegisterID scratch = m_regs.regT2;
        m_usesT2 = true;

        if (m_decodeSurrogatePairs && (!term->characterClass->hasOneCharacterSize() || term->invert()))
            storeToFrame(m_regs.index, term->frameLocation + BackTrackInfoCharacterClass::beginIndex());
        m_jit.move(MacroAssembler::TrustedImm32(0), countRegister);

        if (m_decodeSurrogatePairs && !term->invert() && m_direction == Forward) {
            if (auto sharedLead = term->characterClass->hasSharedLeadSurrogate()) {
                ASSERT(term->isFixedWidthCharacterClass());
                CharacterClass trailsOnlyClass;
                buildTrailsOnlyClass(*term->characterClass, trailsOnlyClass);

                MacroAssembler::JumpList sharedFailures;
                MacroAssembler::Label sharedLoop(&m_jit);

                // Need at least 2 code units remaining: index + 2 <= length.
                m_jit.add32(MacroAssembler::TrustedImm32(2), m_regs.index, scratch);
                sharedFailures.append(m_jit.branch32(MacroAssembler::Above, scratch, m_regs.length));

                readSurrogatePairAndMatchTrailForSharedLead(op.m_checkedOffset - term->inputPosition, character, scratch, m_regs.index, sharedLead.value(), &trailsOnlyClass, sharedFailures);

                m_jit.add32(MacroAssembler::TrustedImm32(2), m_regs.index);
                m_jit.add32(MacroAssembler::TrustedImm32(1), countRegister);

                if (term->quantityMaxCount == quantifyInfinite)
                    m_jit.jump(sharedLoop);
                else
                    m_jit.branch32(MacroAssembler::NotEqual, countRegister, MacroAssembler::Imm32(term->quantityMaxCount)).linkTo(sharedLoop, &m_jit);

                sharedFailures.link(&m_jit);
                defineReentryLabel(op);
                storeToFrame(countRegister, term->frameLocation + BackTrackInfoCharacterClass::matchAmountIndex());
                return;
            }
        }

        MacroAssembler::JumpList failures;
        MacroAssembler::JumpList failuresDecrementIndex;
        MacroAssembler::Label loop(&m_jit);
        failures.append(atEndOfInput());

        readCharacterForCharacterClassTerm(op.m_checkedOffset - term->inputPosition, character, term);

        matchCharacterClassTermInner(term, failures, character, scratch);

        if (m_decodeSurrogatePairs)
            advanceIndexAfterCharacterClassTermMatch(term, failuresDecrementIndex, character);
        else
            consumeIndex(MacroAssembler::TrustedImm32(1));
        m_jit.add32(MacroAssembler::TrustedImm32(1), countRegister);

        if (term->quantityMaxCount == quantifyInfinite)
            m_jit.jump(loop);
        else {
            m_jit.branch32(MacroAssembler::NotEqual, countRegister, MacroAssembler::Imm32(term->quantityMaxCount)).linkTo(loop, &m_jit);
            if (!failuresDecrementIndex.empty()) {
                // Don't emit the superfluous jump to the next instruction if we don't have any failuresDecrementIndex jumps to link.
                failures.append(m_jit.jump());
            }
        }

        if (!failuresDecrementIndex.empty()) {
            failuresDecrementIndex.link(&m_jit);
            rewindIndex(MacroAssembler::TrustedImm32(1));
        }

        failures.link(&m_jit);
        defineReentryLabel(op);

        storeToFrame(countRegister, term->frameLocation + BackTrackInfoCharacterClass::matchAmountIndex());
    }
    void backtrackCharacterClassGreedy(size_t opIndex)
    {
        YarrOp& op = m_ops[opIndex];
        PatternTerm* term = op.m_term;

        const MacroAssembler::RegisterID countRegister = m_regs.regT1;

        m_backtrackingState.link(*this, op);

        // Leveraging possessive flag to optimize this backtracking by rewinding entire matching so far.
        // Important thing is possessive in YarrJIT is optional optimization flag: we can leverage this only when we can use it easily.
        // We can completely ignore this flag and still this is OK.
        if (term->possessive() && (!m_decodeSurrogatePairs || term->isFixedWidthCharacterClass())) {
            loadFromFrame(term->frameLocation + BackTrackInfoCharacterClass::matchAmountIndex(), countRegister);
            if (m_decodeSurrogatePairs && term->characterClass->hasNonBMPCharacters())
                m_jit.lshift32(MacroAssembler::TrustedImm32(1), countRegister); // 2 code units per match.
            rewindIndex(countRegister);
            m_backtrackingState.fallthrough();
            return;
        }

        loadFromFrame(term->frameLocation + BackTrackInfoCharacterClass::matchAmountIndex(), countRegister);
        m_backtrackingState.append(m_jit.branchTest32(MacroAssembler::Zero, countRegister));
        m_jit.sub32(MacroAssembler::TrustedImm32(1), countRegister);

        if (!m_decodeSurrogatePairs)
            rewindIndex(MacroAssembler::TrustedImm32(1));
        else if (term->isFixedWidthCharacterClass())
            rewindIndex(MacroAssembler::TrustedImm32(term->characterClass->hasNonBMPCharacters() ? 2 : 1));
        else {
            // The last matched character occupied two code units iff the two code units
            // preceding the current position (following it when matching backward) form a surrogate pair.
            const MacroAssembler::RegisterID character = m_regs.regT0;

            MacroAssembler::Jump backtrackToBegin = m_jit.branchTest32(MacroAssembler::Zero, countRegister);

            m_jit.load32WithUnalignedHalfWords(negativeOffsetIndexedAddress(op.m_checkedOffset - term->inputPosition + (m_direction == Backward ? 1 : 2), character), character);
            m_jit.and32(surrogateTagMask, character);
            m_jit.compare32(MacroAssembler::Equal, character, surrogatePairTags, character);
            m_jit.add32(MacroAssembler::TrustedImm32(1), character);
            rewindIndex(character);
            m_jit.jump(op.m_reentry);

            backtrackToBegin.link(&m_jit);
            loadFromFrame(term->frameLocation + BackTrackInfoCharacterClass::beginIndex(), m_regs.index);
        }
        m_jit.jump(op.m_reentry);
    }

    void generateCharacterClassNonGreedy(size_t opIndex)
    {
        YarrOp& op = m_ops[opIndex];
        PatternTerm* term = op.m_term;

        const MacroAssembler::RegisterID countRegister = m_regs.regT1;

        m_jit.move(MacroAssembler::TrustedImm32(0), countRegister);

        if (m_decodeSurrogatePairs)
            storeToFrame(m_regs.index, term->frameLocation + BackTrackInfoCharacterClass::beginIndex());

        defineReentryLabel(op);

        storeToFrame(countRegister, term->frameLocation + BackTrackInfoCharacterClass::matchAmountIndex());
    }

    void backtrackCharacterClassNonGreedy(size_t opIndex)
    {
        YarrOp& op = m_ops[opIndex];
        PatternTerm* term = op.m_term;

        const MacroAssembler::RegisterID character = m_regs.regT0;
        const MacroAssembler::RegisterID countRegister = m_regs.regT1;
        const MacroAssembler::RegisterID scratch = m_regs.regT2;
        m_usesT2 = true;

        MacroAssembler::JumpList nonGreedyFailures;
        MacroAssembler::JumpList nonGreedyFailuresDecrementIndex;

        m_backtrackingState.link(*this, op);

        loadFromFrame(term->frameLocation + BackTrackInfoCharacterClass::matchAmountIndex(), countRegister);

        nonGreedyFailures.append(atEndOfInput());
        nonGreedyFailures.append(m_jit.branch32(MacroAssembler::Equal, countRegister, MacroAssembler::Imm32(term->quantityMaxCount)));

        readCharacterForCharacterClassTerm(op.m_checkedOffset - term->inputPosition, character, term);

        matchCharacterClassTermInner(term, nonGreedyFailures, character, scratch);

        if (m_decodeSurrogatePairs)
            advanceIndexAfterCharacterClassTermMatch(term, nonGreedyFailuresDecrementIndex, character);
        else
            consumeIndex(MacroAssembler::TrustedImm32(1));
        m_jit.add32(MacroAssembler::TrustedImm32(1), countRegister);

        m_jit.jump(op.m_reentry);

        if (!nonGreedyFailuresDecrementIndex.empty()) {
            nonGreedyFailuresDecrementIndex.link(&m_jit);
            rewindIndex(MacroAssembler::TrustedImm32(1));
        }
        nonGreedyFailures.link(&m_jit);

        if (m_decodeSurrogatePairs)
            loadFromFrame(term->frameLocation + BackTrackInfoCharacterClass::beginIndex(), m_regs.index);
        else
            rewindIndex(countRegister);
        m_backtrackingState.fallthrough();
    }

    void generateDotStarEnclosure(size_t opIndex)
    {
        YarrOp& op = m_ops[opIndex];
        PatternTerm* term = op.m_term;

        const MacroAssembler::RegisterID character = m_regs.regT0;
        const MacroAssembler::RegisterID matchPos = m_regs.regT1;
        const MacroAssembler::RegisterID scratch = m_regs.regT2;
        const MacroAssembler::RegisterID initialStart = m_regs.regT3;
        m_usesT2 = true;

        MacroAssembler::JumpList foundBeginningNewLine;
        MacroAssembler::JumpList saveStartIndex;
        MacroAssembler::JumpList foundEndingNewLine;

        if (term->dotAll()) {
            ASSERT(m_pattern.m_saveInitialStartValue);
            ASSERT(!m_pattern.m_body->m_hasFixedSize);
            loadFromFrame(m_pattern.m_initialStartValueFrameLocation, matchPos);

            // In dotAll mode, .* can match line terminators. A non-multiline ^ matches only if the
            // search begins at the start of the input (offset 0). A multiline ^ needs to check
            // every line and is never optimized to a DotStarEnclosure.
            ASSERT(!(term->anchors.bolAnchor && term->multiline()));
            if (!term->multiline() && term->anchors.bolAnchor)
                op.m_jumps.append(m_jit.branchTest32(MacroAssembler::NonZero, matchPos));

            setMatchStart(matchPos);
            m_jit.move(m_regs.length, m_regs.index);
            return;
        }

        ASSERT(!m_pattern.m_body->m_hasFixedSize);
        getMatchStart(matchPos);
        loadFromFrame(m_pattern.m_initialStartValueFrameLocation, initialStart);

        saveStartIndex.append(m_jit.branch32(MacroAssembler::BelowOrEqual, matchPos, initialStart));
        MacroAssembler::Label findBOLLoop(&m_jit);
        m_jit.sub32(MacroAssembler::TrustedImm32(1), matchPos);
        if (m_charSize == CharSize::Char8)
            m_jit.load8(MacroAssembler::BaseIndex(m_regs.input, matchPos, MacroAssembler::TimesOne, 0), character);
        else
            m_jit.load16(MacroAssembler::BaseIndex(m_regs.input, matchPos, MacroAssembler::TimesTwo, 0), character);
        matchCharacterClass(character, scratch, foundBeginningNewLine, m_pattern.newlineCharacterClass());

        m_jit.branch32(MacroAssembler::Above, matchPos, initialStart).linkTo(findBOLLoop, &m_jit);
        saveStartIndex.append(m_jit.jump());

        foundBeginningNewLine.link(&m_jit);
        m_jit.add32(MacroAssembler::TrustedImm32(1), matchPos); // Advance past newline
        saveStartIndex.link(&m_jit);

        if (!term->multiline() && term->anchors.bolAnchor)
            op.m_jumps.append(m_jit.branchTest32(MacroAssembler::NonZero, matchPos));

        ASSERT(!m_pattern.m_body->m_hasFixedSize);
        setMatchStart(matchPos);

        m_jit.move(m_regs.index, matchPos);

        MacroAssembler::Label findEOLLoop(&m_jit);
        foundEndingNewLine.append(m_jit.branch32(MacroAssembler::Equal, matchPos, m_regs.length));
        if (m_charSize == CharSize::Char8)
            m_jit.load8(MacroAssembler::BaseIndex(m_regs.input, matchPos, MacroAssembler::TimesOne, 0), character);
        else
            m_jit.load16(MacroAssembler::BaseIndex(m_regs.input, matchPos, MacroAssembler::TimesTwo, 0), character);
        matchCharacterClass(character, scratch, foundEndingNewLine, m_pattern.newlineCharacterClass());
        m_jit.add32(MacroAssembler::TrustedImm32(1), matchPos);
        m_jit.jump(findEOLLoop);

        foundEndingNewLine.link(&m_jit);

        if (!term->multiline() && term->anchors.eolAnchor)
            op.m_jumps.append(m_jit.branch32(MacroAssembler::NotEqual, matchPos, m_regs.length));

        m_jit.move(matchPos, m_regs.index);
    }

    void backtrackDotStarEnclosure(size_t opIndex)
    {
        backtrackTermDefault(opIndex);
    }
    
    // Code generation/backtracking for simple terms
    // (pattern characters, character classes, and assertions).
    // These methods farm out work to the set of functions above.
    void generateTerm(size_t opIndex, MatchTargets& matchTargets)
    {
        YarrOp& op = m_ops[opIndex];
        PatternTerm* term = op.m_term;

        switch (term->type) {
        case PatternTerm::Type::PatternCharacter:
            switch (term->quantityType) {
            case QuantifierType::FixedCount:
                if (term->quantityMaxCount == 1)
                    generatePatternCharacterOnce(opIndex, matchTargets);
                else
                    generatePatternCharacterFixed(opIndex);
                break;
            case QuantifierType::Greedy:
                generatePatternCharacterGreedy(opIndex);
                break;
            case QuantifierType::NonGreedy:
                generatePatternCharacterNonGreedy(opIndex);
                break;
            }
            break;

        case PatternTerm::Type::CharacterClass:
            switch (term->quantityType) {
            case QuantifierType::FixedCount:
                if (term->quantityMaxCount == 1)
                    generateCharacterClassOnce(opIndex);
                else
                    generateCharacterClassFixed(opIndex);
                break;
            case QuantifierType::Greedy:
                generateCharacterClassGreedy(opIndex);
                break;
            case QuantifierType::NonGreedy:
                generateCharacterClassNonGreedy(opIndex);
                break;
            }
            break;

        case PatternTerm::Type::AssertionBOL:
            generateAssertionBOL(opIndex);
            break;

        case PatternTerm::Type::AssertionEOL:
            generateAssertionEOL(opIndex);
            break;

        case PatternTerm::Type::AssertionBOI:
            generateAssertionBOI(opIndex);
            break;

        case PatternTerm::Type::AssertionEOI:
            generateAssertionEOI(opIndex);
            break;

        case PatternTerm::Type::AssertionWordBoundary:
            generateAssertionWordBoundary(opIndex);
            break;

        case PatternTerm::Type::NumberedForwardReference:
        case PatternTerm::Type::NamedForwardReference:
            break;

        case PatternTerm::Type::ParenthesesSubpattern:
        case PatternTerm::Type::ParentheticalAssertion:
            RELEASE_ASSERT_NOT_REACHED();

        case PatternTerm::Type::NumberedBackReference:
        case PatternTerm::Type::NamedBackReference:
            generateBackReference(term->type == PatternTerm::Type::NamedBackReference, opIndex);
            break;
        case PatternTerm::Type::DotStarEnclosure:
            generateDotStarEnclosure(opIndex);
            break;
        }
    }
    void backtrackTerm(size_t opIndex)
    {
        YarrOp& op = m_ops[opIndex];
        PatternTerm* term = op.m_term;

        switch (term->type) {
        case PatternTerm::Type::PatternCharacter:
            switch (term->quantityType) {
            case QuantifierType::FixedCount:
                if (term->quantityMaxCount == 1)
                    backtrackPatternCharacterOnce(opIndex);
                else
                    backtrackPatternCharacterFixed(opIndex);
                break;
            case QuantifierType::Greedy:
                backtrackPatternCharacterGreedy(opIndex);
                break;
            case QuantifierType::NonGreedy:
                backtrackPatternCharacterNonGreedy(opIndex);
                break;
            }
            break;

        case PatternTerm::Type::CharacterClass:
            switch (term->quantityType) {
            case QuantifierType::FixedCount:
                if (term->quantityMaxCount == 1) {
                    bool fallThroughToCharacterClassFixedCount = false;
                    if (opIndex != 0) {
                        auto& previousOp = m_ops[opIndex - 1];
                        if (previousOp.m_op == YarrOpCode::Term) {
                            auto* previousTerm = previousOp.m_term;
                            // A fixed width {n} class never moves the index, so its backtrack doesn't reload it.
                            if (previousTerm->type == PatternTerm::Type::CharacterClass && previousTerm->quantityType == QuantifierType::FixedCount
                                && (previousTerm->quantityMaxCount == 1 || !previousTerm->isFixedWidthCharacterClass()))
                                fallThroughToCharacterClassFixedCount = true;
                        }
                    }
                    backtrackCharacterClassOnce(opIndex, fallThroughToCharacterClassFixedCount);
                } else
                    backtrackCharacterClassFixed(opIndex);
                break;
            case QuantifierType::Greedy:
                backtrackCharacterClassGreedy(opIndex);
                break;
            case QuantifierType::NonGreedy:
                backtrackCharacterClassNonGreedy(opIndex);
                break;
            }
            break;

        case PatternTerm::Type::AssertionBOL:
            backtrackAssertionBOL(opIndex);
            break;

        case PatternTerm::Type::AssertionEOL:
            backtrackAssertionEOL(opIndex);
            break;

        case PatternTerm::Type::AssertionBOI:
            backtrackAssertionBOI(opIndex);
            break;

        case PatternTerm::Type::AssertionEOI:
            backtrackAssertionEOI(opIndex);
            break;

        case PatternTerm::Type::AssertionWordBoundary:
            backtrackAssertionWordBoundary(opIndex);
            break;

        case PatternTerm::Type::NumberedForwardReference:
        case PatternTerm::Type::NamedForwardReference:
            break;

        case PatternTerm::Type::ParenthesesSubpattern:
        case PatternTerm::Type::ParentheticalAssertion:
            RELEASE_ASSERT_NOT_REACHED();

        case PatternTerm::Type::NumberedBackReference:
        case PatternTerm::Type::NamedBackReference:
            backtrackBackReference(opIndex);
            break;

        case PatternTerm::Type::DotStarEnclosure:
            backtrackDotStarEnclosure(opIndex);
            break;
        }
    }

    void generateBodyAlternativeDispatch(size_t beginOpIndex, bool checkedSharedLead)
    {
        YarrOp& beginOp = m_ops[beginOpIndex];
        const MacroAssembler::RegisterID character = m_regs.regT0;
        const MacroAssembler::RegisterID scratch = m_regs.regT1;

        JIT_COMMENT(m_jit, "Body alternative dispatch on the first character");
        BodyAlternativeDispatchInfo& beginInfo = *beginOp.m_bodyAltDispatchInfo;
        // The prefilter already proved that the first unit is the shared lead surrogate, so only
        // the trail surrogate tells the classes apart.
        if (checkedSharedLead) {
            // Only the lead is known to be readable. If it is the last unit, no pair can follow.
            if (beginOp.m_checkedOffset == 1)
                beginInfo.failures.append(atEndOfInput());
            m_jit.load16Unaligned(negativeOffsetIndexedAddress(beginOp.m_checkedOffset - 1, character), character);
        } else
            readCharacter(beginOp.m_checkedOffset, character);

        BitVector retryOps;
        Vector<BodyAlternativeDispatchInfo*, 16> dispatchedInfos;
        Vector<CharacterClass, 16> trailsOnlyClasses;
        for (size_t opIndex = beginOpIndex; m_ops[opIndex].m_op != YarrOpCode::BodyAlternativeEnd; opIndex = m_ops[opIndex].m_nextOp) {
            BodyAlternativeDispatchInfo& info = *m_ops[opIndex].m_bodyAltDispatchInfo;
            if (info.retryOp != notFound)
                retryOps.set(info.retryOp);
            if (retryOps.get(opIndex))
                continue;
            dispatchedInfos.append(&info);
            if (checkedSharedLead) {
                trailsOnlyClasses.constructAndAppend();
                buildTrailsOnlyClass(*info.firstCharacterClass, trailsOnlyClasses.last());
            }
        }

        auto classFor = [&](size_t i) -> const CharacterClass* {
            return checkedSharedLead ? &trailsOnlyClasses[i] : dispatchedInfos[i]->firstCharacterClass;
        };

        // When all the characters fit in a 256-entry window, map each one to its alternative with a
        // single table load, so that only one comparison per alternative remains.
        char32_t lowest = UCHAR_MAX_VALUE;
        char32_t highest = 0;
        for (size_t i = 0; i < dispatchedInfos.size(); ++i) {
            for (auto& range : normalizedRanges(*classFor(i))) {
                lowest = std::min(lowest, range.begin);
                highest = std::max(highest, range.end);
            }
        }
        if (highest - lowest < CharacterClass::latin1TableSize && dispatchedInfos.size() < std::numeric_limits<uint8_t>::max()) {
            CharacterClass::ByteTable table;
            for (size_t i = 0; i < dispatchedInfos.size(); ++i) {
                for (auto& range : normalizedRanges(*classFor(i))) {
                    for (char32_t codePoint = range.begin; codePoint <= range.end; ++codePoint)
                        table.data[codePoint - lowest] = i + 1;
                }
            }
            const uint8_t* tableData = m_boyerMooreData->addLatin1Table(table);
            m_jit.sub32(MacroAssembler::Imm32(lowest), character);
            beginInfo.failures.append(m_jit.branch32(MacroAssembler::Above, character, MacroAssembler::TrustedImm32(highest - lowest)));
            m_jit.move(MacroAssembler::TrustedImmPtr(tableData), scratch);
            m_jit.load8(MacroAssembler::BaseIndex(scratch, character, MacroAssembler::TimesOne), character);
            for (size_t i = 0; i < dispatchedInfos.size(); ++i)
                dispatchedInfos[i]->entries.append(m_jit.branch32(MacroAssembler::Equal, character, MacroAssembler::TrustedImm32(i + 1)));
        } else {
            for (size_t i = 0; i < dispatchedInfos.size(); ++i)
                matchCharacterClass(character, scratch, MatchTargets(dispatchedInfos[i]->entries), classFor(i));
        }
        beginInfo.failures.append(m_jit.jump());
        beginInfo.entries.link(&m_jit);
    }

    void backtrackBodyAlternativeWithDispatch(YarrOp& op)
    {
        size_t retryOp = op.m_bodyAltDispatchInfo->retryOp;
        MacroAssembler::Label target;
        if (retryOp == notFound) {
            target = alternativeBeginOp(op).m_bodyAltDispatchInfo->advanceLabel;
            ASSERT(target.isSet());
        } else
            target = m_ops[retryOp].m_reentry;
        m_backtrackingState.linkTo(target, &m_jit);
    }

    const WTF::BitSet<256>* computeAlternativeFirstCharacterBitmap(PatternAlternative* alternative)
    {
        if (!alternative || alternative->m_terms.isEmpty() || !alternative->m_minimumSize)
            return nullptr;
        if (m_charSize != CharSize::Char8 && m_decodeSurrogatePairs)
            return nullptr;

        const PatternTerm& firstTerm = alternative->m_terms[0];
        bool startsWithCharacterTest = (firstTerm.type == PatternTerm::Type::PatternCharacter || firstTerm.type == PatternTerm::Type::CharacterClass)
            && firstTerm.quantityMinCount
            && firstTerm.m_matchDirection == Forward;
        if (startsWithCharacterTest)
            return nullptr;

        auto bitmap = computeFirstCharacterBitmap(alternative);
        if (!bitmap || bitmap->isFull())
            return nullptr;

        return &m_firstCharacterBitmaps.alloc(*bitmap);
    }

    // When an alternative does not start by testing a single character, it can do a lot of work
    // before failing on its first character, e.g. trying every alternative of a nested group. A
    // table of the characters that can begin it lets us move on to the next alternative at once.
    void generateAlternativeFirstCharacterFilter(YarrOp& op)
    {
        if (op.m_bodyAltDispatchInfo || !op.m_firstCharacterBitmap)
            return;

        CharacterClass::ByteTable table;
        for (unsigned character = 0; character < CharacterClass::latin1TableSize; ++character)
            table.data[character] = op.m_firstCharacterBitmap->get(character);
        const uint8_t* tableAddress = m_boyerMooreData->addLatin1Table(table);

        JIT_COMMENT(m_jit, "Alternative first-character filter");
        MacroAssembler::BaseIndex address = negativeOffsetIndexedAddress(op.m_checkedOffset, m_regs.regT0);
        MacroAssembler::Jump isAboveLatin1;
        if (m_charSize == CharSize::Char8)
            m_jit.load8(address, m_regs.regT0);
        else {
            m_jit.load16Unaligned(address, m_regs.regT0);
            isAboveLatin1 = m_jit.branch32(MacroAssembler::AboveOrEqual, m_regs.regT0, MacroAssembler::TrustedImm32(CharacterClass::latin1TableSize));
        }
        op.m_firstCharacterFailures.append(m_jit.branchTest8(MacroAssembler::Zero, MacroAssembler::ExtendedAddress(m_regs.regT0, reinterpret_cast<intptr_t>(tableAddress))));
        if (isAboveLatin1.isSet())
            isAboveLatin1.link(&m_jit);
    }

    void generate()
    {
        // Forwards generate the matching code.
        ASSERT(m_ops.size());
        size_t opIndex = 0;
        Vector<MatchTargets, 8> termMatchTargets;

        termMatchTargets.append(MatchTargets());

        do {
            if (m_disassembler)
                m_disassembler->setForGenerate(opIndex, m_jit.label());

            YarrOp& op = m_ops[opIndex];
            m_direction = op.m_direction;
            switch (op.m_op) {

            case YarrOpCode::Term:
                generateTerm(opIndex, termMatchTargets.last());
                break;

            // YarrOpCode::BodyAlternativeBegin/Next/End
            //
            // These nodes wrap the set of alternatives in the body of the regular expression.
            // There may be either one or two chains of OpBodyAlternative nodes, one representing
            // the 'once through' sequence of alternatives (if any exist), and one representing
            // the repeating alternatives (again, if any exist).
            //
            // Upon normal entry to the Begin alternative, we will check that input is available.
            // Reentry to the Begin alternative will take place after the check has taken place,
            // and will assume that the input position has already been progressed as appropriate.
            //
            // Entry to subsequent Next/End alternatives occurs when the prior alternative has
            // successfully completed a match - return a success state from JIT code.
            //
            // Next alternatives allow for reentry optimized to suit backtracking from its
            // preceding alternative. It expects the input position to still be set to a position
            // appropriate to its predecessor, and it will only perform an input check if the
            // predecessor had a minimum size less than its own.
            //
            // In the case 'once through' expressions, the End node will also have a reentry
            // point to jump to when the last alternative fails. Again, this expects the input
            // position to still reflect that expected by the prior alternative.
            case YarrOpCode::BodyAlternativeBegin: {
                PatternAlternative* alternative = op.m_alternative;

                termMatchTargets.append(MatchTargets());

#if ENABLE(YARR_JIT_UNICODE_CAN_INCREMENT_INDEX_FOR_NON_BMP)
                // Initialize before input check to prevent uninitialized data in arithmetic.
                if (m_useFirstNonBMPCharacterOptimization)
                    m_jit.move(MacroAssembler::TrustedImm32(0), m_regs.firstCharacterAdditionalReadSize);
#endif

                // Upon entry at the head of the set of alternatives, check if input is available
                // to run the first alternative. (This progresses the input position).
                op.m_jumps.append(jumpIfNoAvailableInput(alternative->m_minimumSize));

                // We will reenter after the check, and assume the input position to have been
                // set as appropriate to this alternative.
                defineReentryLabel(op);

                // These may advance |index| to a candidate position before entering the body.
                bool checkedSharedLead = false;
                auto emitStartPositionPrefilters = [&] {
#if CPU(ARM64) || CPU(X86_64)
                // Try multi-pattern SIMD search first if available (more selective for alternation patterns)
                if (op.m_maskedAltInfo) {
                    MacroAssembler::JumpList matched;
                    dataLogLnIf(Options::verboseRegExpCompilation(), "Using multi-pattern SIMD search");
                    auto simdResult = generateMultiPatternSIMDSearch(*op.m_maskedAltInfo, op.m_checkedOffset, matched);

                    // If SIMD search was generated, use backtrack entry as reentry point.
                    // The backtrack entry re-computes the SIMD threshold which gets clobbered
                    // by the scalar loop's use of regT1 as a scratch register.
                    if (simdResult) {
                        m_usesSIMD = true;
                        op.m_reentry = simdResult->backtrackTarget;

                        // Scalar loop fell through (out of input). Do not enter the
                        // body; index would be past length and the body would OOB.
                        if (!m_pattern.m_body->m_hasFixedSize) {
                            if (alternative->m_minimumSize) {
                                m_jit.sub32(m_regs.index, MacroAssembler::Imm32(alternative->m_minimumSize), m_regs.regT0);
                                setMatchStart(m_regs.regT0);
                            } else
                                setMatchStart(m_regs.index);
                        }
                        op.m_jumps.append(m_jit.jump());

                        matched.link(&m_jit);
                        if (!m_pattern.m_body->m_hasFixedSize) {
                            if (alternative->m_minimumSize) {
                                m_jit.sub32(m_regs.index, MacroAssembler::Imm32(alternative->m_minimumSize), m_regs.regT0);
                                setMatchStart(m_regs.regT0);
                            } else
                                setMatchStart(m_regs.index);
                        }
                        return;
                    }

                    ASSERT(matched.empty());
                    return;
                }
#endif

                // Emit fast skip path with stride if we have BoyerMooreInfo.
                if (op.m_bmInfo) {
                    auto range = op.m_bmInfo->findWorthwhileCharacterSequenceForLookahead(m_sampler);
                    if (range) {
                        auto [beginIndex, endIndex] = *range;
                        ASSERT(endIndex <= alternative->m_minimumSize);

                        auto [map, charactersFastPath] = op.m_bmInfo->createCandidateBitmap(beginIndex, endIndex);
                        unsigned mapCount = map.count();
                        // If candiate characters are <= 2, checking each is better than using vector.
                        MacroAssembler::JumpList matched;
                        dataLogLnIf(YarrJITInternal::verbose, "BM Bitmap is ", map);
                        // Patterns like /[]/ have zero candidates. Since it is rare, we do not do nothing for now.
                        if (!mapCount)
                            return;

                        unsigned strideLength = endIndex - beginIndex;
#if CPU(ARM64) || CPU(X86_64)
                        // Try SIMD nibble table optimization first for any number of candidates.
                        // This includes the scalar loop internally for tail processing,
                        // following the same pattern as generateMultiPatternSIMDSearch.
                        auto simdResult = generateBitInTableSIMDSearch(map, charactersFastPath, strideLength, endIndex, op.m_checkedOffset, matched);
                        if (simdResult) {
                            m_usesSIMD = true;
                            op.m_reentry = simdResult->backtrackTarget;
                            dataLogLnIf(Options::verboseRegExpCompilation(), "Using SIMD nibble table lookahead count:(", mapCount, "),range:[", beginIndex, ", ", endIndex, ")");

                            // Handle failure path - out of characters
                            // After scalar loop exhausts, we fall through here
                            if (!m_pattern.m_body->m_hasFixedSize) {
                                if (alternative->m_minimumSize) {
                                    m_jit.sub32(m_regs.index, MacroAssembler::Imm32(alternative->m_minimumSize), m_regs.regT0);
                                    setMatchStart(m_regs.regT0);
                                } else
                                    setMatchStart(m_regs.index);
                                op.m_jumps.append(m_jit.jump());
                            } else
                                op.m_jumps.append(m_jit.jump());

                            // Handle match path
                            matched.link(&m_jit);
                            if (!m_pattern.m_body->m_hasFixedSize) {
                                if (alternative->m_minimumSize) {
                                    m_jit.sub32(m_regs.index, MacroAssembler::Imm32(alternative->m_minimumSize), m_regs.regT0);
                                    setMatchStart(m_regs.regT0);
                                } else
                                    setMatchStart(m_regs.index);
                            }
                            return;
                        }
#endif

                        // SIMD not available or returned nullopt - use scalar-only paths
                        generateBoyerMooreScalarLoop(map, charactersFastPath, strideLength, endIndex, op.m_checkedOffset, matched);

                        // Fallthrough if out-of-length failure happens.

                        // If the pattern size is not fixed, then store the start index for use if we match.
                        // This is used for adjusting match-start when we failed to find the start with BoyerMoore search.
                        if (!m_pattern.m_body->m_hasFixedSize) {
                            if (alternative->m_minimumSize) {
                                m_jit.sub32(m_regs.index, MacroAssembler::Imm32(alternative->m_minimumSize), m_regs.regT0);
                                setMatchStart(m_regs.regT0);
                            } else
                                setMatchStart(m_regs.index);
                        }
                        op.m_jumps.append(m_jit.jump());

                        matched.link(&m_jit);
                        // If the pattern size is not fixed, then store the start index for use if we match.
                        // This is used for adjusting match-start when we start pattern matching with the updated index
                        // by BoyerMoore search.
                        if (!m_pattern.m_body->m_hasFixedSize) {
                            if (alternative->m_minimumSize) {
                                m_jit.sub32(m_regs.index, MacroAssembler::Imm32(alternative->m_minimumSize), m_regs.regT0);
                                setMatchStart(m_regs.regT0);
                            } else
                                setMatchStart(m_regs.index);
                        }
                    } else
                        dataLogLnIf(Options::verboseRegExpCompilation(), "BM search candidates were not efficient enough. Not using BM search");
                    return;
                }

                if (op.m_bodyAltSharedLead) {
                    // Shared-lead per-position prefilter for /u patterns whose alternatives all
                    // start with non-BMP character classes sharing the same UTF-16 lead surrogate.
                    // We scan input one UTF-16 unit at a time, falling through to per-alt dispatch
                    // only when the lead matches. Mismatch advances index by 1 and retries.
                    ASSERT(m_decodeSurrogatePairs);
                    char16_t sharedLeadSurrogate = op.m_bodyAltSharedLead.value();
                    checkedSharedLead = true;

                    // We are intentionally not using tryReadUnicodeChar here as we decomposed a non-BMP character into lead and trail surrogates
                    // and searching for a shared lead surrogate.
                    JIT_COMMENT(m_jit, "Shared-lead-surrogate body-alt filter");
                    auto loopHead = m_jit.label();
                    MacroAssembler::BaseIndex address = negativeOffsetIndexedAddress(op.m_checkedOffset, m_regs.regT0);
                    m_jit.load16Unaligned(address, m_regs.regT0);
                    auto matched = m_jit.branch32(MacroAssembler::Equal, m_regs.regT0, MacroAssembler::TrustedImm32(sharedLeadSurrogate));
                    jumpIfAvailableInput(1).linkTo(loopHead, &m_jit);

                    // Out of input: hand off to alt failure path.
                    if (!m_pattern.m_body->m_hasFixedSize) {
                        if (alternative->m_minimumSize) {
                            m_jit.sub32(m_regs.index, MacroAssembler::Imm32(alternative->m_minimumSize), m_regs.regT0);
                            setMatchStart(m_regs.regT0);
                        } else
                            setMatchStart(m_regs.index);
                    }
                    op.m_jumps.append(m_jit.jump());

                    matched.link(&m_jit);
                    if (!m_pattern.m_body->m_hasFixedSize) {
                        if (alternative->m_minimumSize) {
                            m_jit.sub32(m_regs.index, MacroAssembler::Imm32(alternative->m_minimumSize), m_regs.regT0);
                            setMatchStart(m_regs.regT0);
                        } else
                            setMatchStart(m_regs.index);
                    }
                }
                };
                emitStartPositionPrefilters();

#if ENABLE(YARR_JIT_UNICODE_CAN_INCREMENT_INDEX_FOR_NON_BMP)
                initAdvanceLatch(alternative->m_minimumSize);
#endif
                if (op.m_bodyAltDispatchInfo)
                    generateBodyAlternativeDispatch(opIndex, checkedSharedLead);
                else if (m_ops[op.m_nextOp].m_op != YarrOpCode::BodyAlternativeEnd)
                    generateAlternativeFirstCharacterFilter(op);
                break;
            }
            case YarrOpCode::BodyAlternativeNext:
            case YarrOpCode::BodyAlternativeEnd: {
                PatternAlternative* priorAlternative = m_ops[op.m_previousOp].m_alternative;
                PatternAlternative* alternative = op.m_alternative;

                if (op.m_op == YarrOpCode::BodyAlternativeEnd)
                    termMatchTargets.takeLast();

                // If we get here, the prior alternative matched - return success.

                // Load appropriate values into the return register and the first output
                // slot, and return. In the case of pattern with a fixed size, we will
                // not have yet set the value in the first 
                ASSERT(m_regs.index != m_regs.returnRegister);
                ASSERT(m_regs.output != m_regs.returnRegister);
                if (m_pattern.m_body->m_hasFixedSize) {
                    if (priorAlternative->m_minimumSize)
                        m_jit.sub32(m_regs.index, MacroAssembler::Imm32(priorAlternative->m_minimumSize), m_regs.returnRegister);
                    else
                        m_jit.move(m_regs.index, m_regs.returnRegister);
                    if (shouldRecordSubpatterns())
                        m_jit.storePair32(m_regs.returnRegister, m_regs.index, subpatternStartAddress(0));
                } else {
                    getMatchStart(m_regs.returnRegister);
                    if (shouldRecordSubpatterns())
                        m_jit.store32(m_regs.index, subpatternEndAddress(0));
                }
                m_jit.move(m_regs.index, m_regs.returnRegister2);
                generateReturn();

                // This is the divide between the tail of the prior alternative, above, and
                // the head of the subsequent alternative, below.

                if (op.m_op == YarrOpCode::BodyAlternativeNext) {
                    // This is the reentry point for the Next alternative. We expect any code
                    // that jumps here to do so with the input position matching that of the
                    // PRIOR alteranative, and we will only check input availability if we
                    // need to progress it forwards.
                    defineReentryLabel(op);
                    if (op.m_bodyAltDispatchInfo)
                        op.m_bodyAltDispatchInfo->entries.link(&m_jit);
                    if (shouldRecordSubpatterns() && priorAlternative->needToCleanupCaptures()) {
                        for (unsigned subpattern = priorAlternative->firstCleanupSubpatternId(); subpattern <= priorAlternative->m_lastSubpatternId; subpattern++)
                            clearSubpattern(subpattern);
                    }
                    if (alternative->m_minimumSize > priorAlternative->m_minimumSize) {
                        m_jit.add32(MacroAssembler::Imm32(alternative->m_minimumSize - priorAlternative->m_minimumSize), m_regs.index);
                        op.m_jumps.append(jumpIfNoAvailableInput());
                    } else if (priorAlternative->m_minimumSize > alternative->m_minimumSize)
                        m_jit.sub32(MacroAssembler::Imm32(priorAlternative->m_minimumSize - alternative->m_minimumSize), m_regs.index);
                    generateAlternativeFirstCharacterFilter(op);
                } else if (op.m_nextOp == notFound) {
                    // This is the reentry point for the End of 'once through' alternatives,
                    // jumped to when the last alternative fails to match.
                    defineReentryLabel(op);
                    m_jit.sub32(MacroAssembler::Imm32(priorAlternative->m_minimumSize), m_regs.index);
                }
                break;
            }

            // YarrOpCode::SimpleNestedAlternativeBegin/Next/End
            // YarrOpCode::StringListAlternativeBegin/Next/End
            // YarrOpCode::NestedAlternativeBegin/Next/End
            //
            // These nodes are used to handle sets of alternatives that are nested within
            // subpatterns and parenthetical assertions. The 'simple' forms are used where
            // we do not need to be able to backtrack back into any alternative other than
            // the last, the normal forms allow backtracking into any alternative.
            //
            // Each Begin/Next node is responsible for planting an input check to ensure
            // sufficient input is available on entry. Next nodes additionally need to
            // jump to the end - Next nodes use the End node's m_jumps list to hold this
            // set of jumps.
            //
            // In the non-simple forms, successful alternative matches must store a
            // 'return address' using a DataLabelPtr, used to store the address to jump
            // to when backtracking, to get to the code for the appropriate alternative.
            case YarrOpCode::SimpleNestedAlternativeBegin:
            case YarrOpCode::StringListAlternativeBegin:
            case YarrOpCode::NestedAlternativeBegin: {
                PatternTerm* term = op.m_term;
                PatternAlternative* alternative = op.m_alternative;
                PatternDisjunction* disjunction = term->parentheses.disjunction;

                if (op.m_op == YarrOpCode::StringListAlternativeBegin) {
                    YarrOp* endOp = &alternativeEndOp(op);

                    termMatchTargets.last() = alternative->m_isLastAlternative ? MatchTargets(MatchTargets::PreferredTarget::MatchSuccessFallThrough) : MatchTargets(endOp->m_jumps, op.m_jumps, MatchTargets::PreferredTarget::MatchFailFallThrough);
                }

                // Calculate how much input we need to check for, and if non-zero check.
                op.m_checkAdjust = Checked<unsigned>(alternative->m_minimumSize);
                if ((term->quantityType == QuantifierType::FixedCount) && (term->quantityMaxCount == 1) && (term->type != PatternTerm::Type::ParentheticalAssertion))
                    op.m_checkAdjust -= disjunction->m_minimumSize;

                if (isEOLStringListAlternative(op)) {
                    ASSERT(m_stringListLengthMismatches.empty());
                    ASSERT(m_stringListGroupFailures.empty());
                    if (op.m_checkAdjust)
                        consumeIndex(MacroAssembler::Imm32(op.m_checkAdjust));
                    m_stringListLengthMismatches.append(m_jit.branch32(MacroAssembler::NotEqual, m_regs.index, m_regs.length));
                    if (alternative->m_isLastAlternative) {
                        op.m_jumps.append(m_stringListLengthMismatches);
                        m_stringListLengthMismatches.clear();
                    }
                } else if (op.m_checkAdjust)
                    op.m_jumps.append(jumpIfNoAvailableInput(op.m_checkAdjust));
                break;
            }
            case YarrOpCode::SimpleNestedAlternativeNext:
            case YarrOpCode::StringListAlternativeNext:
            case YarrOpCode::NestedAlternativeNext: {
                PatternTerm* term = op.m_term;
                PatternAlternative* alternative = op.m_alternative;
                PatternDisjunction* disjunction = term->parentheses.disjunction;

                YarrOp* endOp = &alternativeEndOp(op);

                if (op.m_op == YarrOpCode::StringListAlternativeNext)
                    termMatchTargets.last() = alternative->m_isLastAlternative ? MatchTargets(MatchTargets::PreferredTarget::MatchSuccessFallThrough) : MatchTargets(endOp->m_jumps, op.m_jumps, MatchTargets::PreferredTarget::MatchFailFallThrough);

                // In the non-simple case, store a 'return address' so we can backtrack correctly.
                if (op.m_op == YarrOpCode::NestedAlternativeNext) {
                    unsigned parenthesesFrameLocation = term->frameLocation;
                    op.m_returnAddress = storeToFrameWithPatch(parenthesesFrameLocation + BackTrackInfoParentheses::returnAddressIndex());
                }

                if (term->quantityType != QuantifierType::FixedCount && !term->quantityMinCount && !m_ops[op.m_previousOp].m_alternative->m_minimumSize) {
                    // If the previous alternative matched without consuming characters then
                    // backtrack to try to match while consumming some input.
                    // For VariableMin (min > 0) we skip this check; the abort-to-interpreter
                    // branch at ParenthesesSubpatternEnd handles forced empty iterations.
                    op.m_zeroLengthMatch = m_jit.branch32(MacroAssembler::Equal, m_regs.index, frameAddress().withOffset(term->frameLocation * sizeof(void*)));
                }

                if (op.m_op != YarrOpCode::StringListAlternativeNext) {
                    // If we reach here then the last alternative has matched - jump to the
                    // End node, to skip over any further alternatives.
                    endOp->m_jumps.append(m_jit.jump());
                }

                // This is the entry point for the next alternative.
                defineReentryLabel(op);

                // Calculate how much input we need to check for, and if non-zero check.
                op.m_checkAdjust = alternative->m_minimumSize;
                if ((term->quantityType == QuantifierType::FixedCount) && (term->quantityMaxCount == 1) && (term->type != PatternTerm::Type::ParentheticalAssertion))
                    op.m_checkAdjust -= disjunction->m_minimumSize;
                if (op.m_op == YarrOpCode::StringListAlternativeNext) {
                    YarrOp* prevOp = &m_ops[op.m_previousOp];

                    prevOp->m_jumps.link(&m_jit);
                    prevOp->m_jumps.clear();
                    op.m_jumps.link(&m_jit);
                    op.m_jumps.clear();
                    auto lastCheckAdjust = prevOp->m_checkAdjust;
                    if (isEOLStringListAlternative(op)) {
                        // Alternatives of an EOL string list are sorted by length, so a length check passed by the previous
                        // alternative also holds here. A failed length check skips to the next group of a different length.
                        if (lastCheckAdjust != op.m_checkAdjust) {
                            ASSERT(lastCheckAdjust > op.m_checkAdjust);
                            // Reaching here without a length mismatch means the previous group had exactly the remaining
                            // length and none of its strings matched, so no shorter group can match either. Fail the
                            // whole list, adjusting the index to what the last alternative's failure path expects.
                            unsigned lastAlternativeCheckAdjust = disjunction->m_alternatives.last()->m_minimumSize;
                            if ((term->quantityType == QuantifierType::FixedCount) && (term->quantityMaxCount == 1) && (term->type != PatternTerm::Type::ParentheticalAssertion))
                                lastAlternativeCheckAdjust -= disjunction->m_minimumSize;
                            ASSERT(lastCheckAdjust > lastAlternativeCheckAdjust);
                            m_jit.sub32(MacroAssembler::Imm32(lastCheckAdjust - lastAlternativeCheckAdjust), m_regs.index);
                            m_stringListGroupFailures.append(m_jit.jump());

                            m_stringListLengthMismatches.link(&m_jit);
                            m_stringListLengthMismatches.clear();
                            m_jit.sub32(MacroAssembler::Imm32(lastCheckAdjust - op.m_checkAdjust), m_regs.index);
                            m_stringListLengthMismatches.append(m_jit.branch32(MacroAssembler::NotEqual, m_regs.index, m_regs.length));
                        }
                        if (alternative->m_isLastAlternative) {
                            op.m_jumps.append(m_stringListLengthMismatches);
                            m_stringListLengthMismatches.clear();
                            op.m_jumps.append(m_stringListGroupFailures);
                            m_stringListGroupFailures.clear();
                        }
                    } else {
                        if (lastCheckAdjust > op.m_checkAdjust)
                            m_jit.sub32(MacroAssembler::Imm32(lastCheckAdjust - op.m_checkAdjust), m_regs.index);
                        else if (op.m_checkAdjust > lastCheckAdjust)
                            m_jit.add32(MacroAssembler::Imm32(op.m_checkAdjust - lastCheckAdjust), m_regs.index);

                        op.m_jumps.append(jumpIfNoAvailableInput());
                    }
                } else if (op.m_checkAdjust)
                    op.m_jumps.append(jumpIfNoAvailableInput(op.m_checkAdjust));
                break;
            }
            case YarrOpCode::SimpleNestedAlternativeEnd:
            case YarrOpCode::StringListAlternativeEnd:
            case YarrOpCode::NestedAlternativeEnd: {
                PatternTerm* term = op.m_term;

                // In the non-simple case, store a 'return address' so we can backtrack correctly.
                if (op.m_op == YarrOpCode::NestedAlternativeEnd) {
                    unsigned parenthesesFrameLocation = term->frameLocation;
                    op.m_returnAddress = storeToFrameWithPatch(parenthesesFrameLocation + BackTrackInfoParentheses::returnAddressIndex());
                }

                // Zero-length match check: only for non-FixedCount with min == 0.
                // FixedCount has its own backtracking handling. For VariableMin
                // (Greedy/NonGreedy with min > 0) we want forced empty iterations
                // to satisfy quantityMinCount; that's handled by the abort-to-interpreter
                // branch in ParenthesesSubpatternEnd's forward emission.
                if (term->quantityType != QuantifierType::FixedCount && !term->quantityMinCount && !m_ops[op.m_previousOp].m_alternative->m_minimumSize) {
                    // If the previous alternative matched without consuming characters then
                    // backtrack to try to match while consumming some input.
                    op.m_zeroLengthMatch = m_jit.branch32(MacroAssembler::Equal, m_regs.index, frameAddress().withOffset(term->frameLocation * sizeof(void*)));
                }

                // If this set of alternatives contains more than one alternative,
                // then the Next nodes will have planted jumps to the End, and added
                // them to this node's m_jumps list.
                op.m_jumps.link(&m_jit);
                op.m_jumps.clear();
                break;
            }

            // YarrOpCode::ParenthesesSubpatternOnceBegin/End
            //
            // These nodes support (optionally) capturing subpatterns, that have a
            // quantity count of 1 (this covers fixed once, and ?/?? quantifiers).
            case YarrOpCode::ParenthesesSubpatternOnceBegin: {
                PatternTerm* term = op.m_term;

                termMatchTargets.append(MatchTargets());

                unsigned parenthesesFrameLocation = term->frameLocation;
                ASSERT(term->quantityMaxCount == 1);

                // Upon entry to a Greedy quantified set of parenthese store the index.
                // We'll use this for two purposes:
                //  - To indicate which iteration we are on of matching the remainder of
                //    the expression after the parentheses - the first, including the
                //    match within the parentheses, or the second having skipped over them.
                //  - To check for empty matches, which must be rejected.
                //
                // At the head of a NonGreedy set of parentheses we'll immediately set the
                // value on the stack to -1 (indicating a match skipping the subpattern),
                // and plant a jump to the end. We'll also plant a label to backtrack to
                // to reenter the subpattern later, with a store to set up index on the
                // second iteration.
                //
                // FIXME: for capturing parens, could use the index in the capture array?
                if (term->quantityType == QuantifierType::Greedy)
                    storeToFrame(m_regs.index, parenthesesFrameLocation + BackTrackInfoParenthesesOnce::beginIndex());
                else if (term->quantityType == QuantifierType::NonGreedy) {
                    storeToFrame(MacroAssembler::TrustedImm32(-1), parenthesesFrameLocation + BackTrackInfoParenthesesOnce::beginIndex());
                    op.m_jumps.append(m_jit.jump());
                    defineReentryLabel(op);
                    storeToFrame(m_regs.index, parenthesesFrameLocation + BackTrackInfoParenthesesOnce::beginIndex());
                }

                // If the parenthese are capturing, store the starting index value to the captures array.
                if (term->capture() && shouldRecordSubpatterns()) {
                    unsigned extraOffset = term->quantityType == QuantifierType::FixedCount ? term->parentheses.disjunction->m_minimumSize : 0;
                    emitCaptureStart(term, op.m_checkedOffset, m_regs.regT0, extraOffset);
                }
                break;
            }
            case YarrOpCode::ParenthesesSubpatternOnceEnd: {
                PatternTerm* term = op.m_term;
                ASSERT(term->quantityMaxCount == 1);

                termMatchTargets.takeLast();

                // If the nested alternative matched without consuming any characters, punt this back to the interpreter.
                // FIXME: <https://bugs.webkit.org/show_bug.cgi?id=200786> Add ability for the YARR JIT to properly
                // handle nested expressions that can match without consuming characters
                if (term->quantityType != QuantifierType::FixedCount && !term->parentheses.disjunction->m_minimumSize)
                    m_abortExecution.append(m_jit.branch32(MacroAssembler::Equal, m_regs.index, frameAddress().withOffset(term->frameLocation * sizeof(void*))));

                // If the parenthese are capturing, store the ending index value to the captures array.
                if (term->capture() && shouldRecordSubpatterns())
                    emitCaptureEnd(term, op.m_checkedOffset, m_regs.regT0);

                // If the parentheses are quantified Greedy then add a label to jump back
                // to if we get a failed match from after the parentheses. For NonGreedy
                // parentheses, link the jump from before the subpattern to here.
                if (term->quantityType == QuantifierType::Greedy)
                    defineReentryLabel(op);
                else if (term->quantityType == QuantifierType::NonGreedy) {
                    YarrOp& beginOp = m_ops[op.m_previousOp];
                    beginOp.m_jumps.link(&m_jit);
                }
                break;
            }

            // YarrOpCode::ParenthesesSubpatternTerminalBegin/End
            case YarrOpCode::ParenthesesSubpatternTerminalBegin: {
                PatternTerm* term = op.m_term;
                ASSERT(!term->capture());
                ASSERT(term->quantityType == QuantifierType::Greedy);
                ASSERT(term->quantityMaxCount == quantifyInfinite);
                ASSERT(!term->quantityMinCount || term->quantityMinCount == 1);

                termMatchTargets.append(MatchTargets());

                // A minimum of one has to tell a failed first iteration from a failed later one
                // when the group backtracks. Every iteration the JIT completes consumes at least
                // one character, because a group whose body can match emptily is diverted to the
                // interpreter at ParenthesesSubpatternTerminalEnd below, so the index the group was
                // entered at is enough: it differs from the current index exactly when an iteration
                // has completed. Recording it here, above the loop, keeps the iteration itself free
                // of bookkeeping.
                if (term->quantityMinCount)
                    storeToFrame(m_regs.index, term->frameLocation + BackTrackInfoParenthesesTerminal::entryPositionIndex());

                // Upon entry set a label to loop back to.
                defineReentryLabel(op);

                // Store the start index of the current match; we need to reject zero
                // length matches.
                storeToFrame(m_regs.index, term->frameLocation + BackTrackInfoParenthesesTerminal::beginIndex());
                break;
            }
            case YarrOpCode::ParenthesesSubpatternTerminalEnd: {
                YarrOp& beginOp = m_ops[op.m_previousOp];
                PatternTerm* term = op.m_term;
                ASSERT(term->quantityType == QuantifierType::Greedy);
                ASSERT(term->quantityMaxCount == quantifyInfinite);
                ASSERT(!term->quantityMinCount || term->quantityMinCount == 1);

                termMatchTargets.takeLast();

                // If the nested alternative matched without consuming any characters, punt this back to the interpreter.
                // FIXME: <https://bugs.webkit.org/show_bug.cgi?id=200786> Add ability for the YARR JIT to properly
                // handle nested expressions that can match without consuming characters
                if (!term->parentheses.disjunction->m_minimumSize)
                    m_abortExecution.append(m_jit.branch32(MacroAssembler::Equal, m_regs.index, frameAddress().withOffset((term->frameLocation + BackTrackInfoParenthesesTerminal::beginIndex()) * sizeof(void*))));

                // We know that the match is non-zero, we can accept it and
                // loop back up to the head of the subpattern.
                m_jit.jump(beginOp.m_reentry);

                // This is the entry point to jump to when we stop matching - we will
                // do so once the subpattern cannot match any more.
                defineReentryLabel(op);
                break;
            }

            // YarrOpCode::ParenthesesSubpatternFixedCountBegin/End
            //
            // Used to wrap FixedCount parentheses (capturing or non-capturing) whose
            // content has a single alternative and contains nothing backtrackable
            // (no backreferences, no variable quantifiers, no multi-alt). Examples:
            //   (?:abc){3,3}, (?:x){5,5}, ([0-9a-fA-F]){12}, ([0-9]{4}\.){2}
            //
            // The semantics are: match exactly N times. Any failure = total failure.
            // For capturing parens, the body cannot observe intermediate capture
            // values (the safety check above rejects any inner backref), so we only
            // need to set the capture to the last iteration's positions; per-iteration
            // bookkeeping in a ParenContext is not required.
            //
            // Note: We reuse BackTrackInfoParentheses offsets for frame layout
            // compatibility with the interpreter fallback path.
            case YarrOpCode::ParenthesesSubpatternFixedCountBegin: {
                termMatchTargets.append(MatchTargets());

                PatternTerm* term = op.m_term;
                unsigned parenthesesFrameLocation = term->frameLocation;

                // Save the initial index so we can restore it on backtrack.
                // The beginIndex slot is reused per-iteration for empty match detection,
                // so we use returnAddressIndex (unused in this single-alt, non-ParenContext path).
                storeToFrame(m_regs.index, parenthesesFrameLocation + BackTrackInfoParentheses::returnAddressIndex());

                // Initialize the match count to 0.
                storeToFrame(MacroAssembler::TrustedImm32(0), parenthesesFrameLocation + BackTrackInfoParentheses::matchAmountIndex());

                // Set the reentry label for looping.
                defineReentryLabel(op);

                // Clear nested captures at the start of each iteration. ECMAScript
                // requires capture groups to be reset to undefined at the start of
                // each iteration of a quantified group. For a capturing outer, we
                // skip its own id here because BEGIN's setSubpatternStart and END's
                // setSubpatternEnd unconditionally overwrite both halves.
                unsigned firstClear = term->parentheses.subpatternId + (term->capture() ? 1 : 0);
                if (shouldRecordSubpatterns() && firstClear <= term->parentheses.lastSubpatternId) {
                    for (unsigned subpattern = firstClear; subpattern <= term->parentheses.lastSubpatternId; subpattern++)
                        clearSubpattern(subpattern);
                }

                // For capturing parens, record this iteration's starting index.
                if (term->capture() && shouldRecordSubpatterns())
                    emitCaptureStart(term, op.m_checkedOffset, m_regs.regT0);

                // Store the current index for empty match detection.
                storeToFrame(m_regs.index, parenthesesFrameLocation + BackTrackInfoParentheses::beginIndex());
                break;
            }
            case YarrOpCode::ParenthesesSubpatternFixedCountEnd: {
                YarrOp& beginOp = m_ops[op.m_previousOp];
                PatternTerm* term = op.m_term;
                unsigned parenthesesFrameLocation = term->frameLocation;

                termMatchTargets.takeLast();

                // If the nested alternative matched without consuming any characters, punt to interpreter.
                // FIXME: <https://bugs.webkit.org/show_bug.cgi?id=200786>
                if (!term->parentheses.disjunction->m_minimumSize)
                    m_abortExecution.append(m_jit.branch32(MacroAssembler::Equal, m_regs.index, frameAddress().withOffset(parenthesesFrameLocation * sizeof(void*))));

                // For capturing parens, record this iteration's ending index. After
                // the loop exits with success the surviving values are exactly the
                // last iteration's positions, which is what ECMA requires.
                if (term->capture() && shouldRecordSubpatterns())
                    emitCaptureEnd(term, op.m_checkedOffset, m_regs.regT0);

                // Increment the match count.
                const MacroAssembler::RegisterID countTemporary = m_regs.regT0;
                loadFromFrame(parenthesesFrameLocation + BackTrackInfoParentheses::matchAmountIndex(), countTemporary);
                m_jit.add32(MacroAssembler::TrustedImm32(1), countTemporary);
                storeToFrame(countTemporary, parenthesesFrameLocation + BackTrackInfoParentheses::matchAmountIndex());

                // If we haven't matched enough times yet, loop back.
                m_jit.branch32(MacroAssembler::Below, countTemporary, MacroAssembler::Imm32(term->quantityMaxCount)).linkTo(beginOp.m_reentry, &m_jit);

                // We've matched the required number of times, continue to next opcode.
                // Set the reentry point for backtracking to propagate failure upward.
                defineReentryLabel(op);
                break;
            }

            // YarrOpCode::ParenthesesSubpatternBegin/End
            //
            // These nodes handle capturing subpatterns and non-capturing subpatterns
            // that need ParenContext for inter-iteration state management. All three
            // quantifier types (FixedCount, Greedy, NonGreedy) share one model:
            //
            //   - matchAmount counts the ParenContexts currently on the stack, exactly
            //     like the interpreter (++ on push, -- on pop; see
            //     append/popParenthesesDisjunctionContext in YarrInterpreter.cpp).
            //   - BEGIN.forward pushes a ParenContext snapshotting the pre-iteration
            //     state (save-at-BEGIN), increments matchAmount, and clears nested
            //     captures for the new iteration.
            //   - END.forward decides whether to loop back for another iteration. It
            //     does NOT touch matchAmount (the push already counted this iteration).
            //   - On backtrack, BEGIN.bt pops the most recent iteration's context; the
            //     pop's decrement is performed by restoreParenContext (which restores
            //     the pre-push count saved in the popped context). It then either accepts
            //     fewer iterations (Greedy) or re-drives an earlier iteration's content
            //     (FixedCount / below-min). Re-driving passes through no increment, so
            //     the count stays correct without any compensating arithmetic.
            //
            // FixedCount is just the case where min == max == N: it loops to exactly N
            // and never accepts fewer, so it always re-drives earlier content on backtrack.
            case YarrOpCode::ParenthesesSubpatternBegin: {
                termMatchTargets.append(MatchTargets());

                PatternTerm* term = op.m_term;
                unsigned parenthesesFrameLocation = term->frameLocation;

                storeToFrame(MacroAssembler::TrustedImm32(0), parenthesesFrameLocation + BackTrackInfoParentheses::matchAmountIndex());
                storeToFrame(MacroAssembler::TrustedImmPtr(nullptr), parenthesesFrameLocation + BackTrackInfoParentheses::parenContextHeadIndex());

                // NonGreedy with min == 0: initially skip the subpattern (set beginIndex = -1
                // and jump to end); on backtrack we re-enter here to try matching it. With
                // min > 0 we fall through to run the mandatory iterations first.
                if (term->quantityType == QuantifierType::NonGreedy && !term->quantityMinCount) {
                    storeToFrame(MacroAssembler::TrustedImm32(-1), parenthesesFrameLocation + BackTrackInfoParentheses::beginIndex());
                    op.m_jumps.append(m_jit.jump());
                }

                defineReentryLabel(op);
                MacroAssembler::RegisterID currParenContextReg = m_regs.regT0;
                MacroAssembler::RegisterID newParenContextReg = m_regs.regT1;
                MacroAssembler::RegisterID countTemporary = m_regs.regT2;

                loadFromFrame(parenthesesFrameLocation + BackTrackInfoParentheses::parenContextHeadIndex(), currParenContextReg);
                allocateParenContext(newParenContextReg);
                m_jit.storePtr(currParenContextReg, MacroAssembler::Address(newParenContextReg, ParenContext::nextOffset()));
                storeToFrame(newParenContextReg, parenthesesFrameLocation + BackTrackInfoParentheses::parenContextHeadIndex());

                // Save-at-BEGIN. saveParenContext leaves the pre-iteration matchAmount
                // in regT2 (countTemporary) for the increment below.
                bool savesReturnAddress = term->parentheses.disjunction->m_alternatives.size() > 1;
                saveParenContext(newParenContextReg, /* matchAmountGPR */ countTemporary, /* scratchGPR */ m_regs.regT3, term->parentheses.subpatternId, term->parentheses.lastSubpatternId, parenthesesFrameLocation, savesReturnAddress, term->parentheses.disjunction->m_callFrameSize);

                // Bump matchAmount: the just-pushed context captured the pre-increment value.
                m_jit.add32(MacroAssembler::TrustedImm32(1), countTemporary);
                storeToFrame(countTemporary, parenthesesFrameLocation + BackTrackInfoParentheses::matchAmountIndex());
                storeToFrame(m_regs.index, parenthesesFrameLocation + BackTrackInfoParentheses::beginIndex());

                // If the parenthese are capturing, store the starting index value to the captures array.
                if (term->capture() && shouldRecordSubpatterns())
                    emitCaptureStart(term, op.m_checkedOffset, m_regs.regT0);
                break;
            }
            case YarrOpCode::ParenthesesSubpatternEnd: {
                termMatchTargets.takeLast();

                PatternTerm* term = op.m_term;
                YarrOp& beginOp = m_ops[op.m_previousOp];
                unsigned parenthesesFrameLocation = term->frameLocation;

                // If the nested alternative matched without consuming any characters, punt this back to the interpreter.
                // FIXME: <https://bugs.webkit.org/show_bug.cgi?id=200786> Add ability for the YARR JIT to properly
                // handle nested expressions that can match without consuming characters
                if (!term->parentheses.disjunction->m_minimumSize)
                    m_abortExecution.append(m_jit.branch32(MacroAssembler::Equal, m_regs.index, frameAddress().withOffset(parenthesesFrameLocation * sizeof(void*))));

                // matchAmount was already incremented at this iteration's BEGIN (on
                // push), so after iteration k it equals k. We only need to read it here
                // for the loop-back comparison below.
                const MacroAssembler::RegisterID countTemporary = m_regs.regT1;
                loadFromFrame(parenthesesFrameLocation + BackTrackInfoParentheses::matchAmountIndex(), countTemporary);

                // If the parenthese are capturing, store the ending index value to the captures array.
                if (term->capture() && shouldRecordSubpatterns())
                    emitCaptureEnd(term, op.m_checkedOffset, m_regs.regT0);

                switch (term->quantityType) {
                case QuantifierType::FixedCount:
                case QuantifierType::Greedy: {
                    // FixedCount and Greedy both loop back while we are still below the
                    // maximum iteration count (FixedCount has max == N, so it stops at
                    // exactly N; Greedy with an infinite max always loops back). If we get
                    // a failed match from after the parentheses we re-enter at this label.
                    if (term->quantityMaxCount != quantifyInfinite)
                        m_jit.branch32(MacroAssembler::Below, countTemporary, MacroAssembler::Imm32(term->quantityMaxCount)).linkTo(beginOp.m_reentry, &m_jit);
                    else
                        m_jit.jump(beginOp.m_reentry);

                    defineReentryLabel(op);
                    break;
                }
                case QuantifierType::NonGreedy: {
                    // For NonGreedy parentheses, link the jump from before the subpattern to here.
                    // For min > 0, run min mandatory iterations before lazily falling through:
                    // if matchAmount < min, loop back to BEGIN.reentry to run another iteration.
                    if (term->quantityMinCount)
                        m_jit.branch32(MacroAssembler::Below, countTemporary, MacroAssembler::Imm32(term->quantityMinCount)).linkTo(beginOp.m_reentry, &m_jit);
                    beginOp.m_jumps.link(&m_jit);
                    defineReentryLabel(op);
                    break;
                }
                }
                break;
            }

            // YarrOpCode::ParentheticalAssertionBegin/End
            case YarrOpCode::ParentheticalAssertionBegin: {
                PatternTerm* term = op.m_term;

                termMatchTargets.append(MatchTargets());

                // Store the current index - assertions should not update index, so
                // we will need to restore it upon a successful match.
                unsigned parenthesesFrameLocation = term->frameLocation;
                storeToFrame(m_regs.index, parenthesesFrameLocation + BackTrackInfoParentheticalAssertion::beginIndex());

                if (op.m_checkAdjust)
                    rewindIndex(MacroAssembler::Imm32(op.m_checkAdjust));
                break;
            }
            case YarrOpCode::ParentheticalAssertionEnd: {
                PatternTerm* term = op.m_term;

                termMatchTargets.takeLast();

                // Restore the input index value.
                unsigned parenthesesFrameLocation = term->frameLocation;
                loadFromFrame(parenthesesFrameLocation + BackTrackInfoParentheticalAssertion::beginIndex(), m_regs.index);

                // If inverted, a successful match of the assertion must be treated
                // as a failure, clear any nested captures and jump to backtracking.
                if (term->invert()) {
                    emitClearCapturesForTerm(term);
                    op.m_jumps.append(m_jit.jump());
                    defineReentryLabel(op);
                }
                break;
            }

            case YarrOpCode::MatchFailed:
                generateFailReturn();
                break;
            }

            ++opIndex;
        } while (opIndex < m_ops.size());

        termMatchTargets.takeLast();
    }

    void backtrack()
    {
        // Backwards generate the backtracking code.
        size_t opIndex = m_ops.size();
        ASSERT(opIndex);

        do {
            --opIndex;

            if (m_disassembler)
                m_disassembler->setForBacktrack(opIndex, m_jit.label());

            YarrOp& op = m_ops[opIndex];
            m_direction = op.m_direction;
            switch (op.m_op) {

            case YarrOpCode::Term:
                backtrackTerm(opIndex);
                break;

            // YarrOpCode::BodyAlternativeBegin/Next/End
            //
            // For each Begin/Next node representing an alternative, we need to decide what to do
            // in two circumstances:
            //  - If we backtrack back into this node, from within the alternative.
            //  - If the input check at the head of the alternative fails (if this exists).
            //
            // We treat these two cases differently since in the former case we have slightly
            // more information - since we are backtracking out of a prior alternative we know
            // that at least enough input was available to run it. For example, given the regular
            // expression /a|b/, if we backtrack out of the first alternative (a failed pattern
            // character match of 'a'), then we need not perform an additional input availability
            // check before running the second alternative.
            //
            // Backtracking required differs for the last alternative, which in the case of the
            // repeating set of alternatives must loop. The code generated for the last alternative
            // will also be used to handle all input check failures from any prior alternatives -
            // these require similar functionality, in seeking the next available alternative for
            // which there is sufficient input.
            //
            // Since backtracking of all other alternatives simply requires us to link backtracks
            // to the reentry point for the subsequent alternative, we will only be generating any
            // code when backtracking the last alternative.
            case YarrOpCode::BodyAlternativeBegin:
            case YarrOpCode::BodyAlternativeNext: {
                PatternAlternative* alternative = op.m_alternative;

                // Rejecting the first character is the same as the first term failing to match.
                m_backtrackingState.append(op.m_firstCharacterFailures);

                // Is this the last alternative? If not, then if we backtrack to this point we just
                // need to jump to try to match the next alternative.
                if (m_ops[op.m_nextOp].m_op != YarrOpCode::BodyAlternativeEnd) {
                    if (op.m_bodyAltDispatchInfo) {
                        backtrackBodyAlternativeWithDispatch(op);
                        break;
                    }
                    m_backtrackingState.linkTo(m_ops[op.m_nextOp].m_reentry, &m_jit);
                    break;
                }
                YarrOp& endOp = m_ops[op.m_nextOp];
                ASSERT(endOp.m_op == YarrOpCode::BodyAlternativeEnd);

                YarrOp* beginOp = &alternativeBeginOp(op);

                bool onceThrough = endOp.m_nextOp == notFound;
                
                MacroAssembler::JumpList lastStickyAlternativeFailures;

                // First, generate code to handle cases where we backtrack out of an attempted match
                // of the last alternative. If this is a 'once through' set of alternatives then we
                // have nothing to do - link this straight through to the End.
                if (onceThrough)
                    m_backtrackingState.linkTo(endOp.m_reentry, &m_jit);
                else {
                    if (m_pattern.sticky()) {
                        // It is a sticky pattern and the last alternative failed, jump to the end.
                        m_backtrackingState.takeBacktracksToJumpList(lastStickyAlternativeFailures, &m_jit);
                    } else if (m_pattern.m_body->m_hasFixedSize
                        && (alternative->m_minimumSize > beginOp->m_alternative->m_minimumSize)
                        && (alternative->m_minimumSize - beginOp->m_alternative->m_minimumSize == 1)) {
                        // If we don't need to move the input position, and the pattern has a fixed size
                        // (in which case we omit the store of the start index until the pattern has matched)
                        // then we can just link the backtrack out of the last alternative straight to the
                        // head of the first alternative.
                        m_backtrackingState.linkTo(beginOp->m_reentry, &m_jit);
                    } else {
                        // We need to generate a trampoline of code to execute before looping back
                        // around to the first alternative.
                        m_backtrackingState.link(*this, op);
                        if (auto* dispatchInfo = beginOp->m_bodyAltDispatchInfo) {
                            dispatchInfo->advanceLabel = m_jit.label();
                            dispatchInfo->failures.linkTo(dispatchInfo->advanceLabel, &m_jit);
                        }

                        // No need to advance and retry for a sticky pattern. And it is already handled before this branch.
                        ASSERT(!m_pattern.sticky());

                        // If the pattern size is not fixed, then store the start index for use if we match.
                        if (!m_pattern.m_body->m_hasFixedSize) {
                            if (alternative->m_minimumSize == 1)
#if ENABLE(YARR_JIT_UNICODE_CAN_INCREMENT_INDEX_FOR_NON_BMP)
                                if (m_useFirstNonBMPCharacterOptimization) {
                                    m_jit.add32(m_regs.firstCharacterAdditionalReadSize, m_regs.index, m_regs.regT0);
                                    setMatchStart(m_regs.regT0);
                                } else
#endif
                                setMatchStart(m_regs.index);
                            else {
                                if (alternative->m_minimumSize)
                                    m_jit.sub32(m_regs.index, MacroAssembler::Imm32(alternative->m_minimumSize - 1), m_regs.regT0);
                                else
                                    m_jit.add32(MacroAssembler::TrustedImm32(1), m_regs.index, m_regs.regT0);
#if ENABLE(YARR_JIT_UNICODE_CAN_INCREMENT_INDEX_FOR_NON_BMP)
                                if (m_useFirstNonBMPCharacterOptimization)
                                    m_jit.add32(m_regs.firstCharacterAdditionalReadSize, m_regs.regT0);
#endif
                                setMatchStart(m_regs.regT0);
                            }
                        }

                        // Generate code to loop. Check whether the last alternative is longer than the
                        // first (e.g. /a|xy/ or /a|xyz/).
                        if (alternative->m_minimumSize > beginOp->m_alternative->m_minimumSize) {
                            // We want to loop, and increment input position. If the delta is 1, it is
                            // already correctly incremented, if more than one then decrement as appropriate.
                            unsigned delta = alternative->m_minimumSize - beginOp->m_alternative->m_minimumSize;
                            ASSERT(delta);
#if ENABLE(YARR_JIT_UNICODE_CAN_INCREMENT_INDEX_FOR_NON_BMP)
                            if (m_useFirstNonBMPCharacterOptimization) {
                                m_jit.add32(m_regs.firstCharacterAdditionalReadSize, m_regs.index);
                                if (delta != 1)
                                    m_jit.sub32(MacroAssembler::Imm32(delta - 1), m_regs.index);
                                checkInput().linkTo(beginOp->m_reentry, &m_jit);
                            } else {
#endif
                                if (delta != 1)
                                    m_jit.sub32(MacroAssembler::Imm32(delta - 1), m_regs.index);
                                m_jit.jump(beginOp->m_reentry);
#if ENABLE(YARR_JIT_UNICODE_CAN_INCREMENT_INDEX_FOR_NON_BMP)
                            }
#endif
                        } else {
                            // If the first alternative has minimum size 0xFFFFFFFFu, then there cannot
                            // be sufficent input available to handle this, so just fall through.
                            unsigned delta = beginOp->m_alternative->m_minimumSize - alternative->m_minimumSize;
                            if (delta != 0xFFFFFFFFu) {
                                // We need to check input because we are incrementing the input.
#if ENABLE(YARR_JIT_UNICODE_CAN_INCREMENT_INDEX_FOR_NON_BMP)
                                if (m_useFirstNonBMPCharacterOptimization)
                                    m_jit.add32(m_regs.firstCharacterAdditionalReadSize, m_regs.index);
#endif
                                m_jit.add32(MacroAssembler::Imm32(delta + 1), m_regs.index);
                                checkInput().linkTo(beginOp->m_reentry, &m_jit);
                            }
                        }
                    }
                }

                // We can reach this point in the code in two ways:
                //  - Fallthrough from the code above (a repeating alternative backtracked out of its
                //    last alternative, and did not have sufficent input to run the first).
                //  - We will loop back up to the following label when a repeating alternative loops,
                //    following a failed input check.
                //
                // Either way, we have just failed the input check for the first alternative.
                MacroAssembler::Label firstInputCheckFailed(&m_jit);

                // Generate code to handle input check failures from alternatives except the last.
                // prevOp is the alternative we're handling a bail out from (initially Begin), and
                // nextOp is the alternative we will be attempting to reenter into.
                // 
                // We will link input check failures from the forwards matching path back to the code
                // that can handle them.
                YarrOp* prevOp = beginOp;
                YarrOp* nextOp = &m_ops[beginOp->m_nextOp];
                while (nextOp->m_op != YarrOpCode::BodyAlternativeEnd) {
                    prevOp->m_jumps.link(&m_jit);

                    // We only get here if an input check fails, it is only worth checking again
                    // if the next alternative has a minimum size less than the last.
                    if (prevOp->m_alternative->m_minimumSize > nextOp->m_alternative->m_minimumSize) {
                        // FIXME: if we added an extra label to YarrOp, we could avoid needing to
                        // subtract delta back out, and reduce this code. Should performance test
                        // the benefit of this.
                        unsigned delta = prevOp->m_alternative->m_minimumSize - nextOp->m_alternative->m_minimumSize;
                        m_jit.sub32(MacroAssembler::Imm32(delta), m_regs.index);
                        MacroAssembler::Jump fail = jumpIfNoAvailableInput();
#if ENABLE(YARR_JIT_UNICODE_CAN_INCREMENT_INDEX_FOR_NON_BMP)
                        // The next alternative is entered as the first one attempted at this start position,
                        // bypassing the latch setup in BodyAlternativeBegin.
                        initAdvanceLatch(nextOp->m_alternative->m_minimumSize);
#endif
                        m_jit.add32(MacroAssembler::Imm32(delta), m_regs.index);
                        m_jit.jump(nextOp->m_reentry);
                        fail.link(&m_jit);
                    } else if (prevOp->m_alternative->m_minimumSize < nextOp->m_alternative->m_minimumSize)
                        m_jit.add32(MacroAssembler::Imm32(nextOp->m_alternative->m_minimumSize - prevOp->m_alternative->m_minimumSize), m_regs.index);
                    prevOp = nextOp;
                    nextOp = &m_ops[nextOp->m_nextOp];
                }

                // We fall through to here if there is insufficient input to run the last alternative.

                // If there is insufficient input to run the last alternative, then for 'once through'
                // alternatives we are done - just jump back up into the forwards matching path at the End.
                if (onceThrough) {
                    op.m_jumps.linkTo(endOp.m_reentry, &m_jit);
                    m_jit.jump(endOp.m_reentry);
                    break;
                }

                // For repeating alternatives, link any input check failure from the last alternative to
                // this point.
                op.m_jumps.link(&m_jit);

                bool needsToUpdateMatchStart = !m_pattern.m_body->m_hasFixedSize;

                // Check for cases where input position is already incremented by 1 for the last
                // alternative (this is particularly useful where the minimum size of the body
                // disjunction is 0, e.g. /a*|b/).
                if (needsToUpdateMatchStart && alternative->m_minimumSize == 1) {
                    // index is already incremented by 1, so just store it now!
                    setMatchStart(m_regs.index);
                    needsToUpdateMatchStart = false;
                }

                if (!m_pattern.sticky()) {
                    // Check whether there is sufficient input to loop. Increment the input position by
                    // one, and check. Also add in the minimum disjunction size before checking - there
                    // is no point in looping if we're just going to fail all the input checks around
                    // the next iteration.
                    ASSERT(alternative->m_minimumSize >= m_pattern.m_body->m_minimumSize);
                    if (alternative->m_minimumSize == m_pattern.m_body->m_minimumSize) {
                        // If the last alternative had the same minimum size as the disjunction,
                        // just simply increment input pos by 1, no adjustment based on minimum size.
#if ENABLE(YARR_JIT_UNICODE_CAN_INCREMENT_INDEX_FOR_NON_BMP)
                        if (m_useFirstNonBMPCharacterOptimization)
                            m_jit.add32(m_regs.firstCharacterAdditionalReadSize, m_regs.index);
#endif
                        m_jit.add32(MacroAssembler::TrustedImm32(1), m_regs.index);
                    } else {
                        // If the minumum for the last alternative was one greater than than that
                        // for the disjunction, we're already progressed by 1, nothing to do!
                        unsigned delta = (alternative->m_minimumSize - m_pattern.m_body->m_minimumSize) - 1;
                        if (delta)
                            m_jit.sub32(MacroAssembler::Imm32(delta), m_regs.index);
                    }
                    MacroAssembler::Jump matchFailed = jumpIfNoAvailableInput();

                    if (needsToUpdateMatchStart) {
                        if (!m_pattern.m_body->m_minimumSize)
                            setMatchStart(m_regs.index);
                        else {
                            m_jit.sub32(m_regs.index, MacroAssembler::Imm32(m_pattern.m_body->m_minimumSize), m_regs.regT0);
                            setMatchStart(m_regs.regT0);
                        }
                    }

                    // Calculate how much more input the first alternative requires than the minimum
                    // for the body as a whole. If no more is needed then we dont need an additional
                    // input check here - jump straight back up to the start of the first alternative.
                    if (beginOp->m_alternative->m_minimumSize == m_pattern.m_body->m_minimumSize)
                        m_jit.jump(beginOp->m_reentry);
                    else {
                        if (beginOp->m_alternative->m_minimumSize > m_pattern.m_body->m_minimumSize)
                            m_jit.add32(MacroAssembler::Imm32(beginOp->m_alternative->m_minimumSize - m_pattern.m_body->m_minimumSize), m_regs.index);
                        else
                            m_jit.sub32(MacroAssembler::Imm32(m_pattern.m_body->m_minimumSize - beginOp->m_alternative->m_minimumSize), m_regs.index);
                        checkInput().linkTo(beginOp->m_reentry, &m_jit);
                        m_jit.jump(firstInputCheckFailed);
                    }

                    // We jump to here if we iterate to the point that there is insufficient input to
                    // run any matches, and need to return a failure state from JIT code.
                    matchFailed.link(&m_jit);
                }

                lastStickyAlternativeFailures.link(&m_jit);
                generateFailReturn();
                break;
            }
            case YarrOpCode::BodyAlternativeEnd: {
                // We should never backtrack back into a body disjunction.
                ASSERT(m_backtrackingState.isEmpty());
                break;
            }

            // YarrOpCode::SimpleNestedAlternativeBegin/Next/End
            // YarrOpCode::StringListAlternativeBegin/Next/End
            // YarrOpCode::NestedAlternativeBegin/Next/End
            //
            // Generate code for when we backtrack back out of an alternative into
            // a Begin or Next node, or when the entry input count check fails. If
            // there are more alternatives we need to jump to the next alternative,
            // if not we backtrack back out of the current set of parentheses.
            //
            // In the case of non-simple nested assertions we need to also link the
            // 'return address' appropriately to backtrack back out into the correct
            // alternative.
            case YarrOpCode::SimpleNestedAlternativeBegin:
            case YarrOpCode::SimpleNestedAlternativeNext:
            case YarrOpCode::StringListAlternativeBegin:
            case YarrOpCode::StringListAlternativeNext:
            case YarrOpCode::NestedAlternativeBegin:
            case YarrOpCode::NestedAlternativeNext: {
                YarrOp& nextOp = m_ops[op.m_nextOp];
                bool isBegin = op.m_previousOp == notFound;
                bool isLastAlternative = nextOp.m_nextOp == notFound;
                ASSERT(isBegin == (op.m_op == YarrOpCode::SimpleNestedAlternativeBegin || op.m_op == YarrOpCode::StringListAlternativeBegin || op.m_op == YarrOpCode::NestedAlternativeBegin));
                ASSERT(isLastAlternative == (nextOp.m_op == YarrOpCode::SimpleNestedAlternativeEnd || nextOp.m_op == YarrOpCode::StringListAlternativeEnd || nextOp.m_op == YarrOpCode::NestedAlternativeEnd));

                // Treat an input check failure the same as a failed match.
                m_backtrackingState.append(op.m_jumps);

                // Set the backtracks to jump to the appropriate place. We may need
                // to link the backtracks in one of three different way depending on
                // the type of alternative we are dealing with:
                //  - A single alternative, with no siblings.
                //  - The last alternative of a set of two or more.
                //  - An alternative other than the last of a set of two or more.
                //
                // In the case of a single alternative on its own, we don't need to
                // jump anywhere - if the alternative fails to match we can just
                // continue to backtrack out of the parentheses without jumping.
                //
                // In the case of the last alternative in a set of more than one, we
                // need to jump to return back out to the beginning. We'll do so by
                // adding a jump to the End node's m_jumps list, and linking this
                // when we come to generate the Begin node. For alternatives other
                // than the last, we need to jump to the next alternative.
                //
                // If the alternative had adjusted the input position we must link
                // backtracking to here, correct, and then jump on. If not we can
                // link the backtracks directly to their destination.
                if (op.m_checkAdjust) {
                    if (!m_backtrackingState.isEmpty()) {
                        // Handle the cases where we need to link the backtracks here.
                        m_backtrackingState.link(*this, op);
                        rewindIndex(MacroAssembler::Imm32(op.m_checkAdjust));
                        if (!isLastAlternative) {
                            // An alternative that is not the last should jump to its successor.
                            m_jit.jump(nextOp.m_reentry);
                        } else if (!isBegin) {
                            // The last of more than one alternatives must jump back to the beginning.
                            nextOp.m_jumps.append(m_jit.jump());
                        } else {
                            // A single alternative on its own can fall through.
                            m_backtrackingState.fallthrough();
                        }
                    }
                } else {
                    // Handle the cases where we can link the backtracks directly to their destinations.
                    if (!isLastAlternative) {
                        // An alternative that is not the last should jump to its successor.
                        m_backtrackingState.linkTo(nextOp.m_reentry, &m_jit);
                    } else if (!isBegin) {
                        // The last of more than one alternatives must jump back to the beginning.
                        m_backtrackingState.takeBacktracksToJumpList(nextOp.m_jumps, &m_jit);
                    }
                    // In the case of a single alternative on its own do nothing - it can fall through.
                }

                // If there is a backtrack jump from a zero length match link it here.
                if (op.m_zeroLengthMatch.isSet())
                    m_backtrackingState.append(op.m_zeroLengthMatch);

                // At this point we've handled the backtracking back into this node.
                // Now link any backtracks that need to jump to here.

                // For non-simple alternatives, link the alternative's 'return address'
                // so that we backtrack back out into the previous alternative.
                if (op.m_op == YarrOpCode::NestedAlternativeNext)
                    m_backtrackingState.append(op.m_returnAddress);

                // If there is more than one alternative, then the last alternative will
                // have planted a jump to be linked to the end. This jump was added to the
                // End node's m_jumps list. If we are back at the beginning, link it here.
                if (isBegin) {
                    YarrOp* endOp = &alternativeEndOp(op);
                    m_backtrackingState.append(endOp->m_jumps);
                }
                op.m_contentBacktrackEntryLabel = m_jit.label();
                break;
            }
            case YarrOpCode::SimpleNestedAlternativeEnd:
            case YarrOpCode::StringListAlternativeEnd:
            case YarrOpCode::NestedAlternativeEnd: {
                PatternTerm* term = op.m_term;

                // If there is a backtrack jump from a zero length match link it here.
                if (op.m_zeroLengthMatch.isSet())
                    m_backtrackingState.append(op.m_zeroLengthMatch);

                // If we backtrack into the end of a simple subpattern do nothing;
                // just continue through into the last alternative. If we backtrack
                // into the end of a non-simple set of alterntives we need to jump
                // to the backtracking return address set up during generation.
                if (op.m_op == YarrOpCode::NestedAlternativeEnd) {
                    m_backtrackingState.link(*this, op);

                    // Jump to the return address stored by whichever alternative was taken
                    // (stored during forward generation by NestedAlternativeNext/End, and
                    // carried across iterations via the ParenContext save/restore).
                    unsigned parenthesesFrameLocation = term->frameLocation;
                    loadFromFrameAndJump(parenthesesFrameLocation + BackTrackInfoParentheses::returnAddressIndex());

                    // Link the DataLabelPtr associated with the end of the last alternative to this point.
                    m_backtrackingState.append(op.m_returnAddress);
                }
                op.m_contentBacktrackEntryLabel = m_jit.label();
                break;
            }

            // YarrOpCode::ParenthesesSubpatternOnceBegin/End
            //
            // When we are backtracking back out of a capturing subpattern we need
            // to clear the start index in the matches output array, to record that
            // this subpattern has not been captured.
            //
            // When backtracking back out of a Greedy quantified subpattern we need
            // to catch this, and try running the remainder of the alternative after
            // the subpattern again, skipping the parentheses.
            //
            // Upon backtracking back into a quantified set of parentheses we need to
            // check whether we were currently skipping the subpattern. If not, we
            // can backtrack into them, if we were we need to either backtrack back
            // out of the start of the parentheses, or jump back to the forwards
            // matching start, depending of whether the match is Greedy or NonGreedy.
            case YarrOpCode::ParenthesesSubpatternOnceBegin: {
                PatternTerm* term = op.m_term;
                ASSERT(term->quantityMaxCount == 1);

                // We only need to backtrack to this point if capturing or greedy.
                if ((term->capture() && shouldRecordSubpatterns()) || term->quantityType == QuantifierType::Greedy) {
                    m_backtrackingState.link(*this, op);

                    // If capturing, clear the capture (both start and end).
                    if (term->capture() && shouldRecordSubpatterns()) {
                        auto subpatternId = term->parentheses.subpatternId;
                        clearSubpattern(subpatternId);
                        if (m_pattern.m_numDuplicateNamedCaptureGroups) {
                            if (auto duplicateNamedGroupId = m_pattern.m_duplicateNamedGroupForSubpatternId[subpatternId])
                                storeDuplicateNamedGroupSubpatternId(duplicateNamedGroupId, 0);
                        }
                    }

                    // If Greedy, jump to the end.
                    if (term->quantityType == QuantifierType::Greedy) {
                        // Clear the flag in the stackframe indicating we ran through the subpattern.
                        unsigned parenthesesFrameLocation = term->frameLocation;
                        storeToFrame(MacroAssembler::TrustedImm32(-1), parenthesesFrameLocation + BackTrackInfoParenthesesOnce::beginIndex());

                        // Clear out any nested captures.
                        if (shouldRecordSubpatterns() && term->containsAnyCaptures()) {
                            unsigned firstPatternId = term->parentheses.subpatternId;
                            if (term->capture())
                                firstPatternId++;
                            for (unsigned subpattern = firstPatternId; subpattern <= term->parentheses.lastSubpatternId; subpattern++) {
                                clearSubpattern(subpattern);

                                if (m_pattern.m_numDuplicateNamedCaptureGroups) {
                                    if (auto duplicateNamedGroupId = m_pattern.m_duplicateNamedGroupForSubpatternId[subpattern])
                                        storeDuplicateNamedGroupSubpatternId(duplicateNamedGroupId, 0);
                                }
                            }
                        }

                        // Jump to after the parentheses, skipping the subpattern.
                        m_jit.jump(m_ops[op.m_nextOp].m_reentry);
                        // A backtrack from after the parentheses, when skipping the subpattern,
                        // will jump back to here.
                        op.m_jumps.link(&m_jit);
                    }

                    m_backtrackingState.fallthrough();
                }
                break;
            }
            case YarrOpCode::ParenthesesSubpatternOnceEnd: {
                PatternTerm* term = op.m_term;

                if (term->quantityType != QuantifierType::FixedCount) {
                    m_backtrackingState.link(*this, op);

                    // Check whether we should backtrack back into the parentheses, or if we
                    // are currently in a state where we had skipped over the subpattern
                    // (in which case the flag value on the stack will be -1).
                    unsigned parenthesesFrameLocation = term->frameLocation;
                    MacroAssembler::Jump hadSkipped = m_jit.branch32(MacroAssembler::Equal, frameAddress().withOffset((parenthesesFrameLocation + BackTrackInfoParenthesesOnce::beginIndex()) * sizeof(void*)), MacroAssembler::TrustedImm32(-1));

                    if (term->quantityType == QuantifierType::Greedy) {
                        // For Greedy parentheses, we skip after having already tried going
                        // through the subpattern, so if we get here we're done.
                        YarrOp& beginOp = m_ops[op.m_previousOp];
                        beginOp.m_jumps.append(hadSkipped);
                    } else {
                        // For NonGreedy parentheses, we try skipping the subpattern first,
                        // so if we get here we need to try running through the subpattern
                        // next. Jump back to the start of the parentheses in the forwards
                        // matching path.
                        ASSERT(term->quantityType == QuantifierType::NonGreedy);
                        YarrOp& beginOp = m_ops[op.m_previousOp];
                        hadSkipped.linkTo(beginOp.m_reentry, &m_jit);
                    }

                    m_backtrackingState.fallthrough();
                }

                m_backtrackingState.append(op.m_jumps);
                break;
            }

            // YarrOpCode::ParenthesesSubpatternTerminalBegin/End
            //
            // Terminal subpatterns have nothing after them (since it is terminal) to force a backtrack
            // into the previous iteration, so the only backtrack they ever see is their own inner-iteration's
            // content-backtracking. Once the minimum count is met, they can simply accept the iterations.
            case YarrOpCode::ParenthesesSubpatternTerminalBegin: {
                PatternTerm* term = op.m_term;
                YarrOp& endOp = m_ops[op.m_nextOp];
                if (!term->quantityMinCount) {
                    // With a minimum of zero, any number of iterations is accepted.
                    // Just accepting and returning back to the forward matching path.
                    m_backtrackingState.linkTo(endOp.m_reentry, &m_jit);
                    break;
                }

                // If we succeed the iteration at least once, then the group's entry index differs
                // from the current one, and the iterations can be accepted by returning back to the
                // forward matching path. Otherwise, fallthrough.
                ASSERT(term->quantityMinCount == 1);
                m_backtrackingState.link(*this, op);
                m_jit.branch32(MacroAssembler::NotEqual, m_regs.index, frameAddress().withOffset((term->frameLocation + BackTrackInfoParenthesesTerminal::entryPositionIndex()) * sizeof(void*))).linkTo(endOp.m_reentry, &m_jit);
                m_backtrackingState.fallthrough();
                break;
            }
            case YarrOpCode::ParenthesesSubpatternTerminalEnd:
                // We should never be backtracking to here (hence the 'terminal' in the name).
                ASSERT(m_backtrackingState.isEmpty());
                m_backtrackingState.append(op.m_jumps);
                break;

            // YarrOpCode::ParenthesesSubpatternFixedCountBegin/End
            //
            // For FixedCount parentheses (capturing or non-capturing) on the fast
            // path, any failure means the entire pattern fails. There's no partial
            // backtracking - we either match exactly N times or we fail completely.
            case YarrOpCode::ParenthesesSubpatternFixedCountBegin: {
                // Any backtrack to Begin means we failed to match the required count.
                // Link any pending backtrack state from the content inside, restore
                // the index to the position when we entered the group (since one or
                // more iterations may have advanced it), clear this paren's capture
                // and any nested captures, then propagate the failure upward.
                PatternTerm* term = op.m_term;
                unsigned parenthesesFrameLocation = term->frameLocation;

                m_backtrackingState.link(*this, op);

                loadFromFrame(parenthesesFrameLocation + BackTrackInfoParentheses::returnAddressIndex(), m_regs.index);

                emitClearCapturesForTerm(term);

                m_backtrackingState.fallthrough();
                break;
            }
            case YarrOpCode::ParenthesesSubpatternFixedCountEnd:
                // Backtracking into the End means something after the parentheses failed.
                // For FixedCount, we don't try alternative counts, so just fail.
                m_backtrackingState.append(op.m_jumps);
                break;

            // YarrOpCode::ParenthesesSubpatternBegin/End
            //
            // Capturing or non-capturing subpatterns that need a ParenContext for
            // inter-iteration backtracking: FixedCount with backtrackable content,
            // multi-alt FixedCount, or Greedy/NonGreedy quantifiers. (Capturing
            // FixedCount with non-backtrackable single-alt body is routed instead
            // to ParenthesesSubpatternFixedCountBegin/End above.)
            //
            // In all quantifiers, we always save the state at BEGIN (save-at-BEGIN model).
            // Each iteration's pre-iteration state is snapshotted into a ParenContext that
            // is pushed at BEGIN.fwd and popped at BEGIN.bt. matchAmount counts the
            // ParenContexts currently on the stack: it is incremented once on push at
            // BEGIN.forward, and the matching decrement happens on pop at BEGIN.bt (performed
            // by restoreParenContext, which restores the popped context's saved pre-push
            // count). END.forward does not touch it.
            //
            // On backtrack we restore the popped context and either
            //     1. accept fewer iterations (Greedy at/above min) or,
            //     2. re-drive the previous iteration's content (FixedCount / below min / NonGreedy).
            // FixedCount is simply min == max == N.

            case YarrOpCode::ParenthesesSubpatternBegin: {
                PatternTerm* term = op.m_term;
                unsigned parenthesesFrameLocation = term->frameLocation;
                m_backtrackingState.link(*this, op);

                MacroAssembler::RegisterID currParenContextReg = m_regs.regT0;
                MacroAssembler::RegisterID newParenContextReg = m_regs.regT1;
                MacroAssembler::RegisterID countTemporary = m_regs.regT2;

                loadFromFrame(parenthesesFrameLocation + BackTrackInfoParentheses::parenContextHeadIndex(), currParenContextReg);

                // restoreParenContext pops the most recent iteration: it restores m_regs.index
                // and matchAmount to the popped context's pre-push values (that restore is the
                // pop's decrement). We then free the context and either accept fewer iterations
                // (Greedy at/above min) or re-drive the topmost one (FixedCount / below min /
                // NonGreedy; FixedCount has min == max so it never accepts fewer). It returns
                // matchAmount in regT2, which survives freeParenContext below, so we skip
                // reloading it from the frame.
                bool savesReturnAddress = term->parentheses.disjunction->m_alternatives.size() > 1;
                restoreParenContext(currParenContextReg, /* matchAmountGPR */ countTemporary, /* scratchGPR */ m_regs.regT3, term->parentheses.subpatternId, term->parentheses.lastSubpatternId, parenthesesFrameLocation, savesReturnAddress, term->parentheses.disjunction->m_callFrameSize);

                m_jit.loadPtr(MacroAssembler::Address(currParenContextReg, ParenContext::nextOffset()), newParenContextReg);
                freeParenContext(currParenContextReg);
                storeToFrame(newParenContextReg, parenthesesFrameLocation + BackTrackInfoParentheses::parenContextHeadIndex());

                YarrOp& endOp = m_ops[op.m_nextOp];

                auto noPreviousIteration = m_jit.branchTest32(MacroAssembler::Zero, countTemporary);
                m_jit.load32(MacroAssembler::Address(newParenContextReg, ParenContext::beginOffset()), m_regs.regT3);
                storeToFrame(m_regs.regT3, parenthesesFrameLocation + BackTrackInfoParentheses::beginIndex());

                switch (term->quantityType) {
                case QuantifierType::NonGreedy: {
                    ASSERT(endOp.m_op == YarrOpCode::ParenthesesSubpatternEnd);
                    ASSERT(endOp.m_contentBacktrackEntryLabel.isSet());
                    m_jit.jump(endOp.m_contentBacktrackEntryLabel);

                    // No earlier iteration to retry: the parens fail. Clear captures, mark
                    // the frame as not-run, and propagate to the previous backtrack point.
                    //
                    // Even if quantityMinCount == 0, we should make it a complete failure.
                    // This is because NonGreedy already tried with count = 0, failing and reaching here.
                    // So there is no way to proceed further, just propagate a failure.
                    noPreviousIteration.link(&m_jit);
                    if (!term->parentheses.isCopy)
                        emitClearCapturesForTerm(term);
                    storeToFrame(MacroAssembler::TrustedImm32(-1), parenthesesFrameLocation + BackTrackInfoParentheses::beginIndex());
                    m_backtrackingState.fallthrough();
                    break;
                }

                case QuantifierType::FixedCount:
                case QuantifierType::Greedy: {
                    // Greedy: we took as many iterations as possible, so backtracking pops
                    // the topmost one. countTemporary now holds the surviving count (the
                    // number of contexts still on the stack after the pop). We can accept
                    // fewer iterations when that surviving count is still >= min.
                    //
                    // FixedCount is min == max: the surviving count after a pop is always
                    // < min, so the accept-fewer test below is never satisfied and it always
                    // re-drives the previous iteration's content (jumping to the content
                    // backtrack entry), exactly the desired "match exactly N" behavior.
                    // A count of 0 (no previous iteration) is a complete failure.
                    if (term->quantityMinCount) {
                        // Accept the surviving iterations when there are still at least min
                        // of them; otherwise re-drive the previous iteration's content.
                        m_jit.branch32(MacroAssembler::AboveOrEqual, countTemporary, MacroAssembler::Imm32(term->quantityMinCount)).linkTo(endOp.m_reentry, &m_jit);

                        // Jump to content backtrack entry. The earlier restoreParenContext already left m_regs.index at the end of iter k.
                        ASSERT(endOp.m_op == YarrOpCode::ParenthesesSubpatternEnd);
                        ASSERT(endOp.m_contentBacktrackEntryLabel.isSet());
                        m_jit.jump(endOp.m_contentBacktrackEntryLabel);

                        // Now we are not able to try any backtracking. So parentheses with min-count gets complete failure.
                        // We need to clear the state, and go back to the further former backtracking.
                        noPreviousIteration.link(&m_jit);
                        op.m_jumps.link(&m_jit);
                        emitClearCapturesForTerm(term);
                    } else {
                        // Try fewer iterations.
                        m_jit.jump(endOp.m_reentry);

                        noPreviousIteration.link(&m_jit);
                        // Clear the flag in the stackframe indicating we didn't run through the subpattern.
                        storeToFrame(MacroAssembler::TrustedImm32(-1), parenthesesFrameLocation + BackTrackInfoParentheses::beginIndex());

                        // After marking parens as not run, jump to reentry to skip the subpattern.
                        m_jit.jump(endOp.m_reentry);
                        // A backtrack from after the parentheses, when skipping the subpattern,
                        // will jump back to here.
                        op.m_jumps.link(&m_jit);
                    }

                    storeToFrame(MacroAssembler::TrustedImm32(-1), parenthesesFrameLocation + BackTrackInfoParentheses::beginIndex());
                    m_backtrackingState.fallthrough();
                    break;
                }
                }
                break;
            }
            case YarrOpCode::ParenthesesSubpatternEnd: {
                PatternTerm* term = op.m_term;
                YarrOp& beginOp = m_ops[op.m_previousOp];
                unsigned parenthesesFrameLocation = term->frameLocation;

                m_backtrackingState.link(*this, op);
                switch (term->quantityType) {
                case QuantifierType::Greedy: {
                    // Check whether we should backtrack back into the parentheses, or if we
                    // are currently in a state where we had skipped over the subpattern
                    // (in which case the flag value on the stack will be -1).
                    MacroAssembler::Jump hadSkipped = m_jit.branch32(MacroAssembler::Equal, frameAddress().withOffset((parenthesesFrameLocation  + BackTrackInfoParentheses::beginIndex()) * sizeof(void*)), MacroAssembler::TrustedImm32(-1));

                    // For Greedy parentheses, we skip after having already tried going
                    // through the subpattern, so if we get here we're done.
                    beginOp.m_jumps.append(hadSkipped);
                    break;
                }
                case QuantifierType::NonGreedy: {
                    // For NonGreedy parentheses, we try skipping the subpattern first,
                    // so if we get here we need to try running through the subpattern
                    // next. Jump back to the start of the parentheses in the forwards
                    // matching path.
                    ASSERT(term->quantityType == QuantifierType::NonGreedy);

                    const MacroAssembler::RegisterID beginTemporary = m_regs.regT0;
                    const MacroAssembler::RegisterID countTemporary = m_regs.regT1;

                    loadFromFrame(parenthesesFrameLocation + BackTrackInfoParentheses::beginIndex(), beginTemporary);
                    m_jit.branch32(MacroAssembler::Equal, beginTemporary, MacroAssembler::TrustedImm32(-1)).linkTo(beginOp.m_reentry, &m_jit);

                    MacroAssembler::JumpList exceededMatchLimit;

                    if (term->quantityMaxCount != quantifyInfinite) {
                        loadFromFrame(parenthesesFrameLocation + BackTrackInfoParentheses::matchAmountIndex(), countTemporary);
                        exceededMatchLimit.append(m_jit.branch32(MacroAssembler::AboveOrEqual, countTemporary, MacroAssembler::Imm32(term->quantityMaxCount)));
                    }

                    m_jit.branch32(m_direction == Backward ? MacroAssembler::Below : MacroAssembler::Above, m_regs.index, beginTemporary).linkTo(beginOp.m_reentry, &m_jit);

                    exceededMatchLimit.link(&m_jit);
                    break;
                }
                case QuantifierType::FixedCount: {
                    // Backtracking into the End means something after the parentheses failed.
                    // For FixedCount we just fall through to the content backtrack entry below
                    // to re-drive the most recent iteration's content; if it exhausts, it
                    // reaches BEGIN.bt which pops to the previous iteration. No special
                    // per-context bookkeeping is needed in the unified save-at-BEGIN model.
                    break;
                }
                }

                m_backtrackingState.fallthrough();
                m_backtrackingState.append(op.m_jumps);
                op.m_contentBacktrackEntryLabel = m_jit.label();
                break;
            }

            // YarrOpCode::ParentheticalAssertionBegin/End
            case YarrOpCode::ParentheticalAssertionBegin: {
                PatternTerm* term = op.m_term;
                YarrOp& endOp = m_ops[op.m_nextOp];

                // We need to handle the backtracks upon backtracking back out
                // of a parenthetical assertion if either we need to correct
                // the input index, or the assertion was inverted.
                if (op.m_checkAdjust || term->invert()) {
                    m_backtrackingState.link(*this, op);

                    if (op.m_checkAdjust)
                        consumeIndex(MacroAssembler::Imm32(op.m_checkAdjust));

                    // In an inverted assertion failure to match the subpattern
                    // is treated as a successful match - jump to the end of the
                    // subpattern. We already have adjusted the input position
                    // back to that before the assertion, which is correct.
                    if (term->invert()) {
                        emitClearCapturesForTerm(term);
                        m_jit.jump(endOp.m_reentry);
                    }

                    m_backtrackingState.fallthrough();
                }

                // The End node's jump list will contain any backtracks into
                // the end of the assertion. Also, if inverted, we will have
                // added the failure caused by a successful match to this.
                m_backtrackingState.append(endOp.m_jumps);
                break;
            }
            case YarrOpCode::ParentheticalAssertionEnd: {
                // Never backtrack into an assertion; later failures bail to before the begin.
                // For positive assertions with captures, we must clear the captures before
                // propagating the backtrack. The assertion matched and set captures, but
                // something after it failed, so those captures must be reset to undefined.
                PatternTerm* term = op.m_term;
                if (!term->invert() && shouldRecordSubpatterns() && term->containsAnyCaptures()) {
                    m_backtrackingState.link(*this, op);
                    emitClearCapturesForTerm(term);
                    m_backtrackingState.fallthrough();
                }
                m_backtrackingState.takeBacktracksToJumpList(op.m_jumps, &m_jit);
                // Assertions are atomic to backtracking. Once assertion completes, we can do anything at backtracking: since assertion does not consume any characters,
                // this does not change character position at this place, thus, once it completes, no backtracking exists to change the status to do the following matching again.
                // Thus, we should just jump to corresponding ParentheticalAssertionBegin's backtracking state.
                op.m_jumps.append(m_jit.jump());
                break;
            }

            case YarrOpCode::MatchFailed:
                break;
            }
        } while (opIndex);
    }

    bool isEOLStringListAlternative(const YarrOp& op)
    {
        if (op.m_op != YarrOpCode::StringListAlternativeBegin && op.m_op != YarrOpCode::StringListAlternativeNext)
            return false;
        if (!op.m_term->parentheses.isEOLStringList)
            return false;
        ASSERT(m_direction == Forward);
        return true;
    }

    YarrOp& alternativeBeginOp(const YarrOp& op)
    {
        ASSERT(op.m_beginOp != notFound);
        YarrOp& beginOp = m_ops[op.m_beginOp];
        ASSERT(beginOp.m_op == YarrOpCode::BodyAlternativeBegin || beginOp.m_op == YarrOpCode::SimpleNestedAlternativeBegin || beginOp.m_op == YarrOpCode::StringListAlternativeBegin || beginOp.m_op == YarrOpCode::NestedAlternativeBegin);
        return beginOp;
    }

    YarrOp& alternativeEndOp(const YarrOp& op)
    {
        ASSERT(op.m_endOp != notFound);
        YarrOp& endOp = m_ops[op.m_endOp];
        ASSERT(endOp.m_op == YarrOpCode::BodyAlternativeEnd || endOp.m_op == YarrOpCode::SimpleNestedAlternativeEnd || endOp.m_op == YarrOpCode::StringListAlternativeEnd || endOp.m_op == YarrOpCode::NestedAlternativeEnd);
        return endOp;
    }

    void recordAlternativeEndOp(size_t endIndex)
    {
        for (size_t index = endIndex; index != notFound; index = m_ops[index].m_previousOp)
            m_ops[index].m_endOp = endIndex;
    }

    // Compilation methods:
    // ====================

    // opCompileParenthesesSubpattern
    // Emits ops for a subpattern (set of parentheses). These consist
    // of a set of alternatives wrapped in an outer set of nodes for
    // the parentheses.
    // Supported types of parentheses are 'Once' (quantityMaxCount == 1),
    // 'Terminal' (non-capturing parentheses quantified as greedy
    // and infinite), and 0 based greedy / non-greedy quantified parentheses.
    // Alternatives will use the 'Simple' set of ops if either the
    // subpattern is terminal (in which case we will never need to
    // backtrack), or if the subpattern only contains one alternative.
    void opCompileParenthesesSubpattern(Checked<unsigned> checkedOffset, PatternTerm* term)
    {
        YarrOpCode parenthesesBeginOpCode;
        YarrOpCode parenthesesEndOpCode;
        YarrOpCode alternativeBeginOpCode = YarrOpCode::SimpleNestedAlternativeBegin;
        YarrOpCode alternativeNextOpCode = YarrOpCode::SimpleNestedAlternativeNext;
        YarrOpCode alternativeEndOpCode = YarrOpCode::SimpleNestedAlternativeEnd;

        if (!isSafeToRecurse()) [[unlikely]] {
            m_failureReason = JITFailureReason::ParenthesisNestedTooDeep;
            return;
        }

        if (term->quantityMaxCount == 1 && !term->parentheses.isCopy) {
            // Select the 'Once' nodes.
            parenthesesBeginOpCode = YarrOpCode::ParenthesesSubpatternOnceBegin;
            parenthesesEndOpCode = YarrOpCode::ParenthesesSubpatternOnceEnd;

            if (term->parentheses.isStringList) {
                // This is an anchored non-capturing string list parenthesis that can't backtrack, we use the 'string list' nodes.
                // We may need to reorder these if we have an EOL after.

                if (term->parentheses.isEOLStringList) {
                    PatternDisjunction* nestedDisjunction = term->parentheses.disjunction;
                    nestedDisjunction->m_alternatives.last()->m_isLastAlternative = false;

                    std::ranges::sort(nestedDisjunction->m_alternatives, [](auto& l, auto& r) {
                        return l->m_minimumSize > r->m_minimumSize;
                    });
                    nestedDisjunction->m_alternatives.last()->m_isLastAlternative = true;
                    RELEASE_ASSERT(nestedDisjunction->m_alternatives.last()->m_minimumSize == nestedDisjunction->m_minimumSize);
                }

                alternativeBeginOpCode = YarrOpCode::StringListAlternativeBegin;
                alternativeNextOpCode = YarrOpCode::StringListAlternativeNext;
                alternativeEndOpCode = YarrOpCode::StringListAlternativeEnd;
            } else if (term->parentheses.disjunction->m_alternatives.size() != 1) {
                // Otherwise, check if there is more than one alternative. If so, we cannot use the 'simple' nodes.
                alternativeBeginOpCode = YarrOpCode::NestedAlternativeBegin;
                alternativeNextOpCode = YarrOpCode::NestedAlternativeNext;
                alternativeEndOpCode = YarrOpCode::NestedAlternativeEnd;
            }
        } else if (term->parentheses.isTerminal) {
            // Select the 'Terminal' nodes.
            parenthesesBeginOpCode = YarrOpCode::ParenthesesSubpatternTerminalBegin;
            parenthesesEndOpCode = YarrOpCode::ParenthesesSubpatternTerminalEnd;
        } else {
            if (term->quantityType == QuantifierType::FixedCount) {
                bool hasMultipleAlternatives = term->parentheses.disjunction->m_alternatives.size() != 1;
                bool hasBacktrackableContent = term->quantityMaxCount > 1 && disjunctionContainsBacktrackableContent(term->parentheses.disjunction);

                if (!hasBacktrackableContent && !hasMultipleAlternatives) {
                    // Single-alt FixedCount whose body has nothing backtrackable —
                    // capture support is also legal here because no inner term can
                    // observe an intermediate capture value (see ParenthesesSubpattern-
                    // FixedCountBegin's header for the full argument).
                    parenthesesBeginOpCode = YarrOpCode::ParenthesesSubpatternFixedCountBegin;
                    parenthesesEndOpCode = YarrOpCode::ParenthesesSubpatternFixedCountEnd;
                } else {
                    // Multi-alt FixedCount (needs to remember which alternative each
                    // iteration took) or backtrackable inner content (needs to roll
                    // state back across iterations) — use the ParenContext path.
                    m_containsNestedSubpatterns = true;
                    m_usesT2 = true;
                    parenthesesBeginOpCode = YarrOpCode::ParenthesesSubpatternBegin;
                    parenthesesEndOpCode = YarrOpCode::ParenthesesSubpatternEnd;
                }

                // If there is more than one alternative we cannot use the 'simple' nodes.
                if (hasMultipleAlternatives) {
                    alternativeBeginOpCode = YarrOpCode::NestedAlternativeBegin;
                    alternativeNextOpCode = YarrOpCode::NestedAlternativeNext;
                    alternativeEndOpCode = YarrOpCode::NestedAlternativeEnd;
                }
            } else {
                // Greedy/NonGreedy quantifiers: use generic ParenContext-based nodes.
                m_containsNestedSubpatterns = true;
                parenthesesBeginOpCode = YarrOpCode::ParenthesesSubpatternBegin;
                parenthesesEndOpCode = YarrOpCode::ParenthesesSubpatternEnd;

                // If there is more than one alternative we cannot use the 'simple' nodes.
                if (term->parentheses.disjunction->m_alternatives.size() != 1) {
                    alternativeBeginOpCode = YarrOpCode::NestedAlternativeBegin;
                    alternativeNextOpCode = YarrOpCode::NestedAlternativeNext;
                    alternativeEndOpCode = YarrOpCode::NestedAlternativeEnd;
                }
            }
        }

        size_t parenBegin = m_ops.size();
        appendOp(parenthesesBeginOpCode);

        appendOp(alternativeBeginOpCode);
        m_ops.last().m_previousOp = notFound;
        m_ops.last().m_beginOp = m_ops.size() - 1;
        m_ops.last().m_term = term;
        PatternDisjunction* disjunction = term->parentheses.disjunction;
        auto& alternatives = disjunction->m_alternatives;
        for (unsigned i = 0; i < alternatives.size(); ++i) {
            size_t lastOpIndex = m_ops.size() - 1;

            PatternAlternative* nestedAlternative = alternatives[i].get();
            {
                // Calculate how much input we need to check for, and if non-zero check.
                YarrOp& lastOp = m_ops[lastOpIndex];
                lastOp.m_checkAdjust = nestedAlternative->m_minimumSize;
                if ((term->quantityType == QuantifierType::FixedCount) && (term->quantityMaxCount == 1) && (term->type != PatternTerm::Type::ParentheticalAssertion))
                    lastOp.m_checkAdjust -= disjunction->m_minimumSize;

                Checked<unsigned, RecordOverflow> checkedOffsetResult(checkedOffset);
                checkedOffsetResult += lastOp.m_checkAdjust;

                if (checkedOffsetResult.hasOverflowed()) [[unlikely]] {
                    m_failureReason = JITFailureReason::OffsetTooLarge;
                    return;
                }

                lastOp.m_checkedOffset = checkedOffsetResult;
            }
            opCompileAlternative(m_ops[lastOpIndex].m_checkedOffset, nestedAlternative);

            size_t thisOpIndex = m_ops.size();
            appendOp(YarrOp(alternativeNextOpCode));

            YarrOp& lastOp = m_ops[lastOpIndex];
            YarrOp& thisOp = m_ops[thisOpIndex];

            lastOp.m_alternative = nestedAlternative;
            lastOp.m_nextOp = thisOpIndex;
            thisOp.m_previousOp = lastOpIndex;
            thisOp.m_beginOp = lastOp.m_beginOp;
            thisOp.m_term = term;
        }
        YarrOp& lastOp = m_ops.last();
        ASSERT(lastOp.m_op == alternativeNextOpCode);
        lastOp.m_op = alternativeEndOpCode;
        lastOp.m_alternative = nullptr;
        lastOp.m_nextOp = notFound;
        lastOp.m_checkedOffset = checkedOffset;
        recordAlternativeEndOp(m_ops.size() - 1);

        size_t parenEnd = m_ops.size();
        appendOp(parenthesesEndOpCode);

        m_ops[parenBegin].m_term = term;
        m_ops[parenBegin].m_previousOp = notFound;
        m_ops[parenBegin].m_nextOp = parenEnd;
        m_ops[parenBegin].m_checkedOffset = checkedOffset;
        m_ops[parenEnd].m_term = term;
        m_ops[parenEnd].m_previousOp = parenBegin;
        m_ops[parenEnd].m_nextOp = notFound;
        m_ops[parenEnd].m_checkedOffset = checkedOffset;
    }

    // opCompileParentheticalAssertion
    // Emits ops for a parenthetical assertion. These consist of an
    // YarrOpCode::SimpleNestedAlternativeBegin/Next/End set of nodes wrapping
    // the alternatives, with these wrapped by an outer pair of
    // YarrOpCode::ParentheticalAssertionBegin/End nodes.
    // We can always use the OpSimpleNestedAlternative nodes in the
    // case of parenthetical assertions since these only ever match
    // once, and will never backtrack back into the assertion.
    void opCompileParentheticalAssertion(Checked<unsigned> checkedOffset, PatternTerm* term)
    {
        if (!isSafeToRecurse()) [[unlikely]] {
            m_failureReason = JITFailureReason::ParenthesisNestedTooDeep;
            return;
        }

        PatternDisjunction* disjunction = term->parentheses.disjunction;
        bool isBackward = term->matchDirection() == Backward || m_direction == Backward;

        auto originalCheckedOffset = checkedOffset;
        size_t parenBegin = m_ops.size();
        appendOp(YarrOpCode::ParentheticalAssertionBegin);
        m_ops.last().m_checkAdjust = checkedOffset - term->inputPosition;
        checkedOffset -= m_ops.last().m_checkAdjust;
        m_ops.last().m_checkedOffset = checkedOffset;

        MatchDirection previousDirection = std::exchange(m_direction, term->matchDirection());
        if (isBackward)
            checkedOffset = 0;

        appendOp(YarrOpCode::SimpleNestedAlternativeBegin);
        m_ops.last().m_previousOp = notFound;
        m_ops.last().m_beginOp = m_ops.size() - 1;
        m_ops.last().m_term = term;
        auto& alternatives = disjunction->m_alternatives;
        for (unsigned i = 0; i < alternatives.size(); ++i) {
            size_t lastOpIndex = m_ops.size() - 1;

            PatternAlternative* nestedAlternative = alternatives[i].get();
            {
                // Calculate how much input we need to check for, and if non-zero check.
                YarrOp& lastOp = m_ops[lastOpIndex];
                lastOp.m_checkAdjust = nestedAlternative->m_minimumSize;
                if ((term->quantityType == QuantifierType::FixedCount) && (term->type != PatternTerm::Type::ParentheticalAssertion))
                    lastOp.m_checkAdjust -= disjunction->m_minimumSize;
                lastOp.m_checkedOffset = checkedOffset + lastOp.m_checkAdjust;
            }
            opCompileAlternative(m_ops[lastOpIndex].m_checkedOffset, nestedAlternative);

            size_t thisOpIndex = m_ops.size();
            appendOp(YarrOp(YarrOpCode::SimpleNestedAlternativeNext));

            YarrOp& lastOp = m_ops[lastOpIndex];
            YarrOp& thisOp = m_ops[thisOpIndex];

            lastOp.m_alternative = nestedAlternative;
            lastOp.m_nextOp = thisOpIndex;
            thisOp.m_previousOp = lastOpIndex;
            thisOp.m_beginOp = lastOp.m_beginOp;
            thisOp.m_term = term;
        }
        YarrOp& lastOp = m_ops.last();
        ASSERT(lastOp.m_op == YarrOpCode::SimpleNestedAlternativeNext);
        lastOp.m_op = YarrOpCode::SimpleNestedAlternativeEnd;
        lastOp.m_alternative = nullptr;
        lastOp.m_nextOp = notFound;
        lastOp.m_checkedOffset = checkedOffset;
        recordAlternativeEndOp(m_ops.size() - 1);

        m_direction = previousDirection;

        size_t parenEnd = m_ops.size();
        appendOp(YarrOpCode::ParentheticalAssertionEnd);

        m_ops[parenBegin].m_term = term;
        m_ops[parenBegin].m_previousOp = notFound;
        m_ops[parenBegin].m_nextOp = parenEnd;
        m_ops[parenEnd].m_term = term;
        m_ops[parenEnd].m_previousOp = parenBegin;
        m_ops[parenEnd].m_nextOp = notFound;
        m_ops[parenEnd].m_checkedOffset = originalCheckedOffset;
    }

    // opCompileAlternative
    // Called to emit nodes for all terms in an alternative.
    void opCompileAlternative(Checked<unsigned> checkedOffset, PatternAlternative* alternative)
    {
        optimizeAlternative(alternative);

        for (unsigned i = 0; i < alternative->m_terms.size(); ++i) {
            PatternTerm* term = &alternative->m_terms[i];

            switch (term->type) {
            case PatternTerm::Type::ParenthesesSubpattern:
                opCompileParenthesesSubpattern(checkedOffset, term);
                break;

            case PatternTerm::Type::ParentheticalAssertion:
                opCompileParentheticalAssertion(checkedOffset, term);
                break;

            default:
                appendOp(term);
                m_ops.last().m_checkedOffset = checkedOffset;
            }
        }
    }

    // opCompileBody
    // This method compiles the body disjunction of the regular expression.
    // The body consists of two sets of alternatives - zero or more 'once
    // through' (BOL anchored) alternatives, followed by zero or more
    // repeated alternatives.
    // For each of these two sets of alteratives, if not empty they will be
    // wrapped in a set of YarrOpCode::BodyAlternativeBegin/Next/End nodes (with the
    // 'begin' node referencing the first alternative, and 'next' nodes
    // referencing any further alternatives. The begin/next/end nodes are
    // linked together in a doubly linked list. In the case of repeating
    // alternatives, the end node is also linked back to the beginning.
    // If no repeating alternatives exist, then a YarrOpCode::MatchFailed node exists
    // to return the failing result.
    void opCompileBody(PatternDisjunction* disjunction)
    {
        if (!isSafeToRecurse()) [[unlikely]] {
            m_failureReason = JITFailureReason::ParenthesisNestedTooDeep;
            return;
        }
        
        auto& alternatives = disjunction->m_alternatives;
        size_t currentAlternativeIndex = 0;

        // Emit the 'once through' alternatives.
        if (alternatives.size() && alternatives[0]->onceThrough()) {
            bool hasMultipleOnceThrough = alternatives.size() > 1 && alternatives[1]->onceThrough();
            appendOp(YarrOp(YarrOpCode::BodyAlternativeBegin));
            m_ops.last().m_previousOp = notFound;
            m_ops.last().m_beginOp = m_ops.size() - 1;

            do {
                size_t lastOpIndex = m_ops.size() - 1;

                PatternAlternative* alternative = alternatives[currentAlternativeIndex].get();
                m_ops[lastOpIndex].m_checkedOffset = alternative->m_minimumSize;
                if (hasMultipleOnceThrough)
                    m_ops[lastOpIndex].m_firstCharacterBitmap = computeAlternativeFirstCharacterBitmap(alternative);
                opCompileAlternative(alternative->m_minimumSize, alternative);

                size_t thisOpIndex = m_ops.size();
                appendOp(YarrOp(YarrOpCode::BodyAlternativeNext));

                YarrOp& lastOp = m_ops[lastOpIndex];
                YarrOp& thisOp = m_ops[thisOpIndex];

                lastOp.m_alternative = alternative;
                lastOp.m_nextOp = thisOpIndex;
                thisOp.m_previousOp = lastOpIndex;
                thisOp.m_beginOp = lastOp.m_beginOp;

                ++currentAlternativeIndex;
            } while (currentAlternativeIndex < alternatives.size() && alternatives[currentAlternativeIndex]->onceThrough());

            YarrOp& lastOp = m_ops.last();

            ASSERT(lastOp.m_op == YarrOpCode::BodyAlternativeNext);
            lastOp.m_op = YarrOpCode::BodyAlternativeEnd;
            lastOp.m_alternative = nullptr;
            lastOp.m_nextOp = notFound;
            lastOp.m_checkedOffset = 0;
            recordAlternativeEndOp(m_ops.size() - 1);
        }

        if (currentAlternativeIndex == alternatives.size()) {
            appendOp(YarrOp(YarrOpCode::MatchFailed));
            m_ops.last().m_checkedOffset = 0;
            return;
        }

        // Emit the repeated alternatives.
        size_t repeatLoop = m_ops.size();
        appendOp(YarrOp(YarrOpCode::BodyAlternativeBegin));
        m_ops.last().m_previousOp = notFound;
        m_ops.last().m_beginOp = m_ops.size() - 1;

        if (disjunction->m_minimumSize && !m_pattern.sticky()) {
            // Collect BoyerMooreInfo if it is possible and profitable. BoyerMooreInfo will be used to emit fast skip path with large stride
            // at the beginning of the body alternatives.
            // We do not emit these fast path when RegExp has sticky flag. Sticky case does not need this since
            // it fails when the body alternatives fail to match with the current offset.
            auto bmInfo = BoyerMooreInfo::create(m_charSize, std::min<unsigned>(disjunction->m_minimumSize, BoyerMooreInfo::maxLength));
            if (collectBoyerMooreInfo(disjunction, currentAlternativeIndex, bmInfo.get())) {
                dataLogLnIf(YarrJITInternal::verbose, bmInfo.get());
                m_ops.last().m_bmInfo = bmInfo.ptr();
                m_bmInfos.append(WTF::move(bmInfo));
                m_usesT2 = true;
                if (m_sampleString)
                    m_sampler.sample(m_sampleString.value());
            } else
                dataLogLnIf(YarrJITInternal::verbose, "BM collection failed");

#if CPU(ARM64) || CPU(X86_64)
            // Try multi-pattern SIMD search for alternations with 2 fixed alternatives
            // This is more effective than bitmap lookahead for patterns like /agggtaaa|tttaccct/i
            if (!m_pattern.eitherUnicode() && m_charSize == CharSize::Char8 && alternatives.size() >= 2) {
                if (auto maskedInfo = MaskedAlternativeInfo::create(*disjunction, m_pattern.ignoreCase(), m_charSize)) {
                    dataLogLnIf(Options::verboseRegExpCompilation(), "Found multi-pattern SIMD candidate: ", alternatives.size(), " alternatives, minLen=", maskedInfo->minPatternLength);
                    auto info = makeUniqueRef<MaskedAlternativeInfo>(*maskedInfo);
                    m_ops.last().m_maskedAltInfo = info.ptr();
                    m_maskedAltInfos.append(WTF::move(info));
                }
            }
#endif

            // If every repeated alternative starts with a non-BMP character class whose members
            // all share the same UTF-16 lead surrogate, then any candidate match position must
            // have that lead at the first character. We hoist a single load+compare above the
            // per-alt dispatch and skip positions that cannot match any alternative.
            if (m_decodeSurrogatePairs && !m_ops.last().m_maskedAltInfo) {
                std::optional<char16_t> sharedLead;
                for (size_t i = currentAlternativeIndex; i < alternatives.size(); ++i) {
                    auto lead = findFirstTermSharedLead(alternatives[i].get());
                    if (!lead) {
                        sharedLead = std::nullopt;
                        break;
                    }

                    if (!sharedLead)
                        sharedLead = lead;
                    else if (sharedLead.value() != lead.value()) {
                        sharedLead = std::nullopt;
                        break;
                    }
                }
                if (sharedLead) {
                    dataLogLnIf(Options::verboseRegExpCompilation(), "Found shared-lead body-alt prefilter: U+", hex(sharedLead.value()));
                    m_ops.last().m_bodyAltSharedLead = sharedLead;
                }
            }
        }

        size_t firstRepeatedAlternativeIndex = currentAlternativeIndex;
        bool hasMultipleRepeated = currentAlternativeIndex + 1 < alternatives.size();
        Vector<size_t, 16> alternativeOpIndices;
        do {
            size_t lastOpIndex = m_ops.size() - 1;
            alternativeOpIndices.append(lastOpIndex);

            PatternAlternative* alternative = alternatives[currentAlternativeIndex].get();
            ASSERT(!alternative->onceThrough());
            m_ops[lastOpIndex].m_checkedOffset = alternative->m_minimumSize;
            if (hasMultipleRepeated)
                m_ops[lastOpIndex].m_firstCharacterBitmap = computeAlternativeFirstCharacterBitmap(alternative);
            opCompileAlternative(alternative->m_minimumSize, alternative);

            size_t thisOpIndex = m_ops.size();
            appendOp(YarrOp(YarrOpCode::BodyAlternativeNext));

            YarrOp& lastOp = m_ops[lastOpIndex];
            YarrOp& thisOp = m_ops[thisOpIndex];

            lastOp.m_alternative = alternative;
            lastOp.m_nextOp = thisOpIndex;
            thisOp.m_previousOp = lastOpIndex;
            thisOp.m_beginOp = lastOp.m_beginOp;

            ++currentAlternativeIndex;
        } while (currentAlternativeIndex < alternatives.size());
        YarrOp& lastOp = m_ops.last();
        ASSERT(lastOp.m_op == YarrOpCode::BodyAlternativeNext);
        lastOp.m_op = YarrOpCode::BodyAlternativeEnd;
        lastOp.m_alternative = nullptr;
        lastOp.m_nextOp = repeatLoop;
        lastOp.m_checkedOffset = 0;
        recordAlternativeEndOp(m_ops.size() - 1);

        setUpBodyAlternativeDispatch(disjunction, firstRepeatedAlternativeIndex, alternativeOpIndices);
    }

    void setUpBodyAlternativeDispatch(PatternDisjunction* disjunction, size_t firstAlternativeIndex, const Vector<size_t, 16>& alternativeOpIndices)
    {
        auto& alternatives = disjunction->m_alternatives;
        constexpr size_t minimumAlternativeCountForDispatch = 3;
        if (alternativeOpIndices.size() < minimumAlternativeCountForDispatch)
            return;
        if (m_pattern.sticky() || m_pattern.ignoreCase() || !disjunction->m_minimumSize)
            return;

        // Returns the PatternCharacter or CharacterClass term that the character at |position| of any
        // match of the alternative must satisfy. optimizeAlternative may have moved fixed-count pattern
        // characters from later positions ahead of that term.
        auto findFirstTerm = recursableLambda([](auto self, PatternAlternative* alt, unsigned position) -> const PatternTerm* {
            bool skippedReorderedCharacters = false;
            for (auto& term : alt->m_terms) {
                if (term.type == PatternTerm::Type::PatternCharacter && term.quantityType == QuantifierType::FixedCount && term.inputPosition > position) {
                    skippedReorderedCharacters = true;
                    continue;
                }

                if (!term.quantityMinCount || term.m_matchDirection != MatchDirection::Forward)
                    return nullptr;

                switch (term.type) {
                case PatternTerm::Type::PatternCharacter:
                    // Unlike a character class, a pattern character is not case-folded at parse time.
                    if (term.inputPosition != position || term.ignoreCase())
                        return nullptr;
                    return &term;

                case PatternTerm::Type::CharacterClass: {
                    if (term.inputPosition != position || term.invert())
                        return nullptr;
                    const CharacterClass* characterClass = term.characterClass;
                    if (characterClass->m_anyCharacter || characterClass->hasStrings())
                        return nullptr;
                    return &term;
                }

                case PatternTerm::Type::ParenthesesSubpattern: {
                    // The inputPosition of parentheses is where their content ends, not where it starts.
                    if (skippedReorderedCharacters || term.m_invert)
                        return nullptr;
                    PatternDisjunction* sub = term.parentheses.disjunction;
                    if (sub->m_alternatives.size() != 1)
                        return nullptr;
                    return self(sub->m_alternatives[0].get(), position);
                }

                default:
                    return nullptr;
                }
            }
            return nullptr;
        });

        auto rangesEqual = [](const Vector<CharacterRange>& a, const Vector<CharacterRange>& b) {
            return std::ranges::equal(a, b, [](auto& x, auto& y) { return x.begin == y.begin && x.end == y.end; });
        };

        auto rangesIntersect = [](const Vector<CharacterRange>& a, const Vector<CharacterRange>& b) {
            size_t i = 0;
            size_t j = 0;
            while (i < a.size() && j < b.size()) {
                if (a[i].end < b[j].begin)
                    ++i;
                else if (b[j].end < a[i].begin)
                    ++j;
                else
                    return true;
            }
            return false;
        };

        unsigned minimumSize = alternatives[firstAlternativeIndex]->m_minimumSize;
        Vector<const PatternTerm*, 16> firstTerms;
        Vector<Vector<CharacterRange>, 16> classRanges;
        for (size_t i = firstAlternativeIndex; i < alternatives.size(); ++i) {
            PatternAlternative* alternative = alternatives[i].get();
            if (alternative->m_minimumSize != minimumSize)
                return;
            const PatternTerm* firstTerm = findFirstTerm(alternative, 0);
            if (!firstTerm)
                return;
            Vector<CharacterRange> ranges;
            if (firstTerm->type == PatternTerm::Type::PatternCharacter)
                ranges.append(CharacterRange(firstTerm->patternCharacter, firstTerm->patternCharacter));
            else
                ranges = normalizedRanges(*firstTerm->characterClass);
            if (ranges.isEmpty())
                return;
            firstTerms.append(firstTerm);
            classRanges.append(WTF::move(ranges));
        }

        // Check that all ranges are (1) equal or (2) mutually exclusive. Then we can optimize dispatching alternative and backtracking alternative.
        for (size_t i = 0; i < classRanges.size(); ++i) {
            for (size_t j = i + 1; j < classRanges.size(); ++j) {
                if (!rangesEqual(classRanges[i], classRanges[j]) && rangesIntersect(classRanges[i], classRanges[j]))
                    return;
            }
        }

        dataLogLnIf(Options::verboseRegExpCompilation(), "Using body alternative dispatch on the first character");
        for (size_t i = 0; i < alternativeOpIndices.size(); ++i) {
            BodyAlternativeDispatchInfo& info = m_bodyAltDispatchInfos.alloc();
            m_ops[alternativeOpIndices[i]].m_bodyAltDispatchInfo = &info;
            info.firstCharacterClass = characterClassForFirstTerm(*firstTerms[i]);
            for (size_t j = i + 1; j < alternativeOpIndices.size(); ++j) {
                // Fallback should be the next alternative which has the exact same class range.
                if (rangesEqual(classRanges[i], classRanges[j])) {
                    info.retryOp = alternativeOpIndices[j];
                    break;
                }
            }
        }
    }

    const CharacterClass* characterClassForFirstTerm(const PatternTerm& term)
    {
        if (term.type == PatternTerm::Type::CharacterClass)
            return term.characterClass;

        ASSERT(term.type == PatternTerm::Type::PatternCharacter);
        char32_t character = term.patternCharacter;
        CharacterClass& characterClass = m_bodyAltDispatchCharacterClasses.alloc();
        if (isLatin1(character))
            characterClass.m_matches8.append(character);
        else
            characterClass.m_matches32.append(character);
        characterClass.m_characterWidths = U_IS_BMP(character) ? CharacterClassWidths::HasBMPChars : CharacterClassWidths::HasNonBMPChars;
        return &characterClass;
    }

    static Vector<CharacterRange> normalizedRanges(const CharacterClass& characterClass)
    {
        Vector<CharacterRange> ranges;
        for (char32_t character : characterClass.m_matches8)
            ranges.append(CharacterRange(character, character));
        for (auto& range : characterClass.m_ranges8)
            ranges.append(range);
        for (char32_t character : characterClass.m_matches32)
            ranges.append(CharacterRange(character, character));
        for (auto& range : characterClass.m_ranges32)
            ranges.append(range);
        std::ranges::sort(ranges, [](auto& a, auto& b) { return a.begin < b.begin; });

        Vector<CharacterRange> merged;
        for (auto& range : ranges) {
            if (!merged.isEmpty() && range.begin <= merged.last().end + 1) {
                merged.last().end = std::max(merged.last().end, range.end);
                continue;
            }
            merged.append(range);
        }
        return merged;
    }

    // Walk an alternative's first significant term and report the shared UTF-16 lead surrogate
    // of its character class, if every codepoint that could match at position 0 shares the same
    // UTF-16 lead surrogate. Recurses through single-alternative groups so that capture groups
    // and non-capturing groups are transparent.
    std::optional<char16_t> findFirstTermSharedLead(PatternAlternative* alt)
    {
        if (alt->m_terms.isEmpty())
            return std::nullopt;

        PatternTerm& firstTerm = alt->m_terms[0];
        switch (firstTerm.type) {
        case PatternTerm::Type::PatternCharacter: {
            if (!firstTerm.quantityMinCount)
                return std::nullopt;
            char32_t cp = firstTerm.patternCharacter;
            if (U_IS_BMP(cp))
                return std::nullopt;
            return static_cast<char16_t>(U16_LEAD(cp));
        }

        case PatternTerm::Type::CharacterClass: {
            if (firstTerm.invert())
                return std::nullopt;
            if (!firstTerm.quantityMinCount)
                return std::nullopt;
            return firstTerm.characterClass->hasSharedLeadSurrogate();
        }

        case PatternTerm::Type::ParenthesesSubpattern: {
            if (!firstTerm.quantityMinCount)
                return std::nullopt;
            if (firstTerm.m_matchDirection != MatchDirection::Forward)
                return std::nullopt;
            if (firstTerm.m_invert)
                return std::nullopt;
            PatternDisjunction* sub = firstTerm.parentheses.disjunction;
            if (sub->m_alternatives.size() != 1)
                return std::nullopt;
            return findFirstTermSharedLead(sub->m_alternatives[0].get());
        }

        default:
            return std::nullopt;
        }
    }

    std::optional<unsigned> collectBoyerMooreInfoFromTerm(PatternTerm& term, unsigned cursor, BoyerMooreInfo& bmInfo)
    {
        switch (term.type) {
        case PatternTerm::Type::AssertionBOL:
        case PatternTerm::Type::AssertionEOL:
        case PatternTerm::Type::AssertionBOI:
        case PatternTerm::Type::AssertionEOI:
        case PatternTerm::Type::AssertionWordBoundary:
        case PatternTerm::Type::ParentheticalAssertion:
            // Conservatively say any assertions just match.
            return cursor;

        case PatternTerm::Type::NumberedBackReference:
        case PatternTerm::Type::NamedBackReference:
            return std::nullopt;

        case PatternTerm::Type::NumberedForwardReference:
        case PatternTerm::Type::NamedForwardReference:
            return cursor;

        case PatternTerm::Type::ParenthesesSubpattern: {
            // Right now, we only support /(...)/ or /(...)?/ case.
            PatternDisjunction* disjunction = term.parentheses.disjunction;
            if (term.quantityType != QuantifierType::FixedCount && term.quantityType != QuantifierType::Greedy)
                return std::nullopt;
            if (term.quantityMaxCount != 1)
                return std::nullopt;
            if (term.m_matchDirection != MatchDirection::Forward)
                return std::nullopt;
            if (term.m_invert)
                return std::nullopt;

            auto& alternatives = disjunction->m_alternatives;
            std::optional<unsigned> minimumCursor;
            for (unsigned i = 0; i < alternatives.size(); ++i) {
                PatternAlternative* alternative = alternatives[i].get();
                unsigned alternativeCursor = cursor;
                for (unsigned index = 0; index < alternative->m_terms.size() && alternativeCursor < bmInfo.length(); ++index) {
                    PatternTerm& term = alternative->m_terms[index];
                    std::optional<unsigned> nextCursor = collectBoyerMooreInfoFromTerm(term, alternativeCursor, bmInfo);
                    if (!nextCursor) {
                        dataLogLnIf(YarrJITInternal::verbose, "Shortening to ", alternativeCursor);
                        bmInfo.shortenLength(alternativeCursor);
                        break;
                    }
                    alternativeCursor = nextCursor.value();
                }
                if (!minimumCursor)
                    minimumCursor = alternativeCursor;
                else if (minimumCursor.value() != alternativeCursor) {
                    // Alternatives have different size.
                    // Let's say we have /(aaa|b)c/. Then, we would like to create BM info,
                    //
                    //     offset     0 1
                    //     characters a a
                    //                b c
                    //
                    // And we do not want to create 2, 3, 4 offsets since it changes based on whether we pick "aaa" or "b".
                    // So, when we encounter (aaa|b), after applying each alternative to BMInfo, we cut BMInfo candidate length
                    // with the shortest + 1 size, in this case "2".
                    if (minimumCursor.value() > alternativeCursor)
                        minimumCursor = alternativeCursor;
                    dataLogLnIf(YarrJITInternal::verbose, "Shortening to ", minimumCursor.value() + 1);
                    bmInfo.shortenLength(minimumCursor.value() + 1);
                }
            }

            if (term.quantityType == QuantifierType::FixedCount)
                cursor = minimumCursor.value();
            else {
                // Let's see /(aaaa|bbbb)?c/. In this case, we do not update the cursor since "(aaaa|bbbb)" is optional.
                // And let's shorten the candidate to "1" in this case since we do not want to apply "c" to all possible subsequent cases.
                dataLogLnIf(YarrJITInternal::verbose, "Shortening to ", cursor + 1);
                bmInfo.shortenLength(cursor + 1);
            }
            return cursor;
        }

        case PatternTerm::Type::DotStarEnclosure:
            return std::nullopt;

        case PatternTerm::Type::CharacterClass: {
            if (term.quantityType != QuantifierType::FixedCount && term.quantityType != QuantifierType::Greedy)
                return std::nullopt;
            if (term.quantityMaxCount != 1 && term.quantityType != QuantifierType::FixedCount)
                return std::nullopt;
            if (term.inputPosition != cursor)
                return std::nullopt;
            auto& characterClass = *term.characterClass;
            // In Unicode mode, a class which can match a non-BMP code point consumes one or two code
            // units, so the offsets of subsequent terms are not fixed. End the BM window here to avoid
            // false negatives (e.g. /(.A)\1/u).
            if (m_decodeSurrogatePairs && (term.invert() || characterClass.hasNonBMPCharacters()))
                return std::nullopt;
            auto addCharacterClass = [&](unsigned index) {
                if (term.invert() || characterClass.m_anyCharacter) {
                    bmInfo.setAll(index);
                    return;
                }
                if (!characterClass.m_ranges32.isEmpty())
                    bmInfo.addRanges(index, characterClass.m_ranges32);
                if (!characterClass.m_matches32.isEmpty())
                    bmInfo.addCharacters(index, characterClass.m_matches32);
                if (!characterClass.m_ranges8.isEmpty())
                    bmInfo.addRanges(index, characterClass.m_ranges8);
                if (!characterClass.m_matches8.isEmpty())
                    bmInfo.addCharacters(index, characterClass.m_matches8);
            };

            if (term.quantityType == QuantifierType::FixedCount) {
                unsigned count = term.quantityMaxCount;
                for (unsigned i = 0; i < count && cursor < bmInfo.length(); ++i)
                    addCharacterClass(cursor++);
                return cursor;
            }

            // If this is greedy one-character pattern "a?", we should not increase cursor.
            // If we see greedy pattern, then we cut bmInfo here to avoid possibility explosion.
            addCharacterClass(cursor);
            bmInfo.shortenLength(cursor + 1);
            return cursor;
        }
        case PatternTerm::Type::PatternCharacter: {
            if (term.quantityType != QuantifierType::FixedCount && term.quantityType != QuantifierType::Greedy)
                return std::nullopt;
            if (term.quantityMaxCount != 1 && term.quantityType != QuantifierType::FixedCount)
                return std::nullopt;
            if (term.inputPosition != cursor)
                return std::nullopt;
            if (U16_LENGTH(term.patternCharacter) != 1 && m_decodeSurrogatePairs)
                return std::nullopt;
            // For case-insesitive compares, non-ascii characters that have different
            // upper & lower case representations are already converted to a character class.
            ASSERT(!term.ignoreCase() || isASCIIAlpha(term.patternCharacter) || isCanonicallyUniqueCharacter(term.patternCharacter));
            auto addCharacter = [&](unsigned index) {
                if (term.ignoreCase() && isASCIIAlpha(term.patternCharacter)) {
                    bmInfo.set(index, toASCIIUpper(term.patternCharacter));
                    bmInfo.set(index, toASCIILower(term.patternCharacter));
                } else
                    bmInfo.set(index, term.patternCharacter);
            };

            if (term.quantityType == QuantifierType::FixedCount) {
                unsigned count = term.quantityMaxCount;
                for (unsigned i = 0; i < count && cursor < bmInfo.length(); ++i)
                    addCharacter(cursor++);
                return cursor;
            }

            // If this is greedy one-character pattern "a?", we should not increase cursor.
            // If we see greedy pattern, then we cut bmInfo here to avoid possibility explosion.
            addCharacter(cursor);
            bmInfo.shortenLength(cursor + 1);
            return cursor;
        }
        }
        return std::nullopt;
    }

    bool collectBoyerMooreInfo(PatternDisjunction* disjunction, size_t currentAlternativeIndex, BoyerMooreInfo& bmInfo)
    {
        // If we have a searching pattern /abcdef/, then we can check the 6th character against a set of {a, b, c, d, e, f}.
        // If it does not match, we can shift 6 characters. We use this strategy since this way can be extended easily to support
        // disjunction, character-class, and ignore-cases. For example, in the case of /(?:abc|def)/, we can check 3rd character
        // against {a, b, c, d, e, f} and shift 3 characters if it does not match.
        //
        // Then, the best way to perform the above shifting is that finding the longest character sequence which does not have
        // many candidates. In the case of /[a-z]aaaaaaa[a-z]/, we can extract "aaaaaaa" sequence and check 8th character against {a}.
        // If it does not match, then we can shift 7 characters (length of "aaaaaaa"). This shifting is better than using "[a-z]aaaaaaa[a-z]"
        // sequence and {a-z} set since {a-z} set will almost always match.
        //
        // We first collect possible characters for each character position. Then, apply heuristics to extract good character sequence from
        // that and construct fast searching with long stride.

        ASSERT(disjunction->m_minimumSize);

        // FIXME: Support non-fixed-sized lookahead (e.g. /.*abc/ and extract "abc" sequence).
        // https://bugs.webkit.org/show_bug.cgi?id=228612
        auto& alternatives = disjunction->m_alternatives;
        for (; currentAlternativeIndex < alternatives.size(); ++currentAlternativeIndex) {
            unsigned cursor = 0;
            PatternAlternative* alternative = alternatives[currentAlternativeIndex].get();
            for (unsigned index = 0; index < alternative->m_terms.size() && cursor < bmInfo.length(); ++index) {
                PatternTerm& term = alternative->m_terms[index];
                std::optional<unsigned> nextCursor = collectBoyerMooreInfoFromTerm(term, cursor, bmInfo);
                if (!nextCursor) {
                    dataLogLnIf(YarrJITInternal::verbose, "Shortening to ", cursor);
                    bmInfo.shortenLength(cursor);
                    break;
                }
                cursor = nextCursor.value();
            }
        }
        return bmInfo.length();
    }

    std::span<const BoyerMooreBitmap::Map::WordType> getBoyerMooreBitmap(const BoyerMooreBitmap::Map& map)
    {
        if (auto existing = m_boyerMooreData->tryReuseBoyerMooreBitmap(map); existing.size())
            return existing;

        auto heapMap = makeUniqueRef<BoyerMooreBitmap::Map>(map);
        auto pointer = heapMap->storage();
        m_bmMaps.append(WTF::move(heapMap));
        return pointer;
    }

    // Generate the scalar Boyer-Moore search loop.
    // This handles both the characters fast path (1-2 candidate characters) and the bitmap path.
    // Parameters:
    //   - map: the Boyer-Moore bitmap
    //   - charactersFastPath: optional fast path for 1-2 character candidates
    //   - strideLength: how much to advance on each iteration (endIndex - beginIndex)
    //   - endIndex: the end index of the BM range
    //   - checkedOffset: the offset being checked
    //   - matched: JumpList to append match jumps to
    void generateBoyerMooreScalarLoop(const BoyerMooreBitmap::Map& map, const BoyerMooreFastCandidates& charactersFastPath, unsigned strideLength, unsigned endIndex, unsigned checkedOffset, MacroAssembler::JumpList& matched)
    {
        if (charactersFastPath.isValid() && !charactersFastPath.isEmpty()) {
            static_assert(BoyerMooreFastCandidates::maxSize == 2);
            dataLogLnIf(Options::verboseRegExpCompilation(), "Found characters fastpath lookahead ", charactersFastPath);
            JIT_COMMENT(m_jit, "BMSearch characters fastpath");
            auto loopHead = m_jit.label();
            readCharacterRaw(checkedOffset - endIndex + 1, m_regs.regT0);
            matched.append(m_jit.branch32(MacroAssembler::Equal, m_regs.regT0, MacroAssembler::TrustedImm32(charactersFastPath.at(0))));
            if (charactersFastPath.size() > 1)
                matched.append(m_jit.branch32(MacroAssembler::Equal, m_regs.regT0, MacroAssembler::TrustedImm32(charactersFastPath.at(1))));
            jumpIfAvailableInput(strideLength).linkTo(loopHead, &m_jit);
            return;
        }

        dataLogLnIf(Options::verboseRegExpCompilation(), "Found bitmap lookahead count:(", map.count(), ")");
        auto span = getBoyerMooreBitmap(map);
        JIT_COMMENT(m_jit, "BMSearch bitmap lookahead");
        ASSERT(span.size());
        m_jit.move(MacroAssembler::TrustedImmPtr(span.data()), m_regs.regT1);
        auto loopHead = m_jit.label();
        readCharacterRaw(checkedOffset - endIndex + 1, m_regs.regT0);
#if CPU(ARM64) || CPU(RISCV64)
        static_assert(sizeof(BoyerMooreBitmap::Map::WordType) == sizeof(uint64_t));
        static_assert(1 << 6 == 64);
        static_assert(1 << (6 + 1) == BoyerMooreBitmap::Map::size());
        m_jit.extractUnsignedBitfield32(m_regs.regT0, MacroAssembler::TrustedImm32(6), MacroAssembler::TrustedImm32(1), m_regs.regT2);
        m_jit.load64(MacroAssembler::BaseIndex(m_regs.regT1, m_regs.regT2, MacroAssembler::TimesEight), m_regs.regT2);
        m_jit.urshift64(m_regs.regT0, m_regs.regT2);
        matched.append(m_jit.branchTest64(MacroAssembler::NonZero, m_regs.regT2, MacroAssembler::TrustedImm32(1)));
#elif CPU(X86_64)
        static_assert(sizeof(BoyerMooreBitmap::Map::WordType) == sizeof(uint64_t));
        static_assert(1 << 6 == 64);
        static_assert(1 << (6 + 1) == BoyerMooreBitmap::Map::size());
        m_jit.urshift32(m_regs.regT0, MacroAssembler::TrustedImm32(6), m_regs.regT2);
        m_jit.and32(MacroAssembler::TrustedImm32(1), m_regs.regT2);
        m_jit.load64(MacroAssembler::BaseIndex(m_regs.regT1, m_regs.regT2, MacroAssembler::TimesEight), m_regs.regT2);
        matched.append(m_jit.branchTestBit64(MacroAssembler::NonZero, m_regs.regT2, m_regs.regT0));
#else
        static_assert(sizeof(BoyerMooreBitmap::Map::WordType) == sizeof(uint32_t));
        static_assert(1 << 5 == 32);
        static_assert(1 << (5 + 2) == BoyerMooreBitmap::Map::size());
        m_jit.move(m_regs.regT0, m_regs.regT2);
        m_jit.urshift32(MacroAssembler::TrustedImm32(5), m_regs.regT2);
        m_jit.and32(MacroAssembler::TrustedImm32(0b11), m_regs.regT2);
        m_jit.load32(MacroAssembler::BaseIndex(m_regs.regT1, m_regs.regT2, MacroAssembler::TimesFour), m_regs.regT2);
        m_jit.urshift32(m_regs.regT0, m_regs.regT2);
        matched.append(m_jit.branchTest32(MacroAssembler::NonZero, m_regs.regT2, MacroAssembler::TrustedImm32(1)));
#endif
        jumpIfAvailableInput(strideLength).linkTo(loopHead, &m_jit);
    }

#if CPU(ARM64) || CPU(X86_64)
    // Generate SIMD-accelerated multi-pattern search for alternation patterns like /agggtaaa|tttaccct/i:
    // The idea comes from the SkipUntilOneOfMasked optimization from V8.
    //
    // Register allocation:
    //   Pattern constants (set once before loop, never modified):
    //   - vectorTemp0 = chars1 (masked)
    //   - vectorTemp1 = mask1
    //   - vectorTemp2 = chars2 (masked)
    //   - vectorTemp3 = mask2
    //   - vectorTemp4 = tbl extraction mask
    //
    //   Input data (loaded fresh each iteration):
    //   - vectorInput0-3 = input at offsets 0-3
    //
    //   Scratch for computation (clobbered each iteration):
    //   - vectorScratch0-3 = scratch for AND/CMEQ
    //
    // Algorithm:
    //   1. Load 16 bytes at 4 offsets (checking 4 consecutive starting positions)
    //   2. Check pattern 1 (chars1/mask1), check pattern 2 (chars2/mask2)
    //   3. If matches: fall through to scalar matching
    //   4. advance 16, loop
    //
    // Returns a label to the SIMD loop head (after constant setup) for efficient backtracking.
    // The caller should use this label as the reentry point to avoid re-executing constant setup.
    struct MultiPatternSIMDResult {
        MacroAssembler::Label simdLoopHead;
        MacroAssembler::Label backtrackTarget; // Scalar loop for efficient retry after verification failure
    };

    std::optional<MultiPatternSIMDResult> generateMultiPatternSIMDSearch(const MaskedAlternativeInfo& info, unsigned checkedOffset, MacroAssembler::JumpList& matched)
    {
        // Only for Latin1 (8-bit characters)
        if (m_charSize != CharSize::Char8)
            return std::nullopt;

        // Call can clobber SIMD registers. We avoid this case. Practically speaking,
        // this happens when m_charSize is not Char8. So this is covered by the previous `m_charSize != CharSize::Char8` check.
        // But doing this check explicitly for safety.
        if (mayCall())
            return std::nullopt;

        // Only use SIMD if we have valid SIMD registers
        if (m_regs.vectorTemp0 == InvalidFPRReg)
            return std::nullopt;

        // Need the new input/scratch registers
        if (m_regs.vectorInput0 == InvalidFPRReg)
            return std::nullopt;

        if (checkedOffset > 0x7fffffff)
            return std::nullopt;

#if CPU(X86_64)
        if (!MacroAssembler::supportsAVX())
            return std::nullopt;
#endif

        auto baseOffset = Checked<int32_t, RecordOverflow>(-static_cast<int32_t>(checkedOffset));
        int32_t minCharsNeeded = 16 + 3; // Need 19 chars from current position
        auto totalOffset = minCharsNeeded + baseOffset;
        if (totalOffset.hasOverflowed())
            return std::nullopt;

        JIT_COMMENT(m_jit, "Multi-pattern SIMD search (", info.numAlternatives, " alternatives)");

        // ==================== SETUP PATTERN CONSTANTS (OUTSIDE LOOP) ====================
        // These are set once and NEVER modified inside the loop.
        // - Skip vectorTemp0/vectorTemp1 (not needed, go straight to pattern checks)
        // - vectorTemp0 = maskedChars1, vectorTemp1 = mask1 (for pattern 1)

        // vectorTemp0 = chars1 (masked)
        uint32_t maskedChars1 = info.alternatives[0].chars & info.alternatives[0].mask;
        v128_t maskedChars1Vector { };
        maskedChars1Vector.u32x4[0] = maskedChars1;
        maskedChars1Vector.u32x4[1] = maskedChars1;
        maskedChars1Vector.u32x4[2] = maskedChars1;
        maskedChars1Vector.u32x4[3] = maskedChars1;
        m_jit.move128ToVector(maskedChars1Vector, m_regs.vectorTemp0);

        // vectorTemp1 = mask1
        uint32_t mask1 = info.alternatives[0].mask;
        v128_t mask1Vector { };
        mask1Vector.u32x4[0] = mask1;
        mask1Vector.u32x4[1] = mask1;
        mask1Vector.u32x4[2] = mask1;
        mask1Vector.u32x4[3] = mask1;
        m_jit.move128ToVector(mask1Vector, m_regs.vectorTemp1);

        // vectorTemp2 = chars2 (masked)
        uint32_t maskedChars2 = info.alternatives[1].chars & info.alternatives[1].mask;
        v128_t maskedChars2Vector { };
        maskedChars2Vector.u32x4[0] = maskedChars2;
        maskedChars2Vector.u32x4[1] = maskedChars2;
        maskedChars2Vector.u32x4[2] = maskedChars2;
        maskedChars2Vector.u32x4[3] = maskedChars2;
        if (maskedChars1 == maskedChars2)
            m_jit.moveVector(m_regs.vectorTemp0, m_regs.vectorTemp2);
        else
            m_jit.move128ToVector(maskedChars2Vector, m_regs.vectorTemp2);

        // vectorTemp3 = mask2
        uint32_t mask2 = info.alternatives[1].mask;
        v128_t mask2Vector { };
        mask2Vector.u32x4[0] = mask2;
        mask2Vector.u32x4[1] = mask2;
        mask2Vector.u32x4[2] = mask2;
        mask2Vector.u32x4[3] = mask2;
        if (mask1 == mask2)
            m_jit.moveVector(m_regs.vectorTemp1, m_regs.vectorTemp3);
        else
            m_jit.move128ToVector(mask2Vector, m_regs.vectorTemp3);

#if CPU(ARM64)
        // vectorTemp4 = TBL extraction mask (extracts byte 0 of each 32-bit word from 2-register table)
        // Indices: 0, 4, 8, 12, 16, 20, 24, 28 = 0x1c1814100c080400 (little-endian)
        constexpr uint64_t tblMask = 0x1c1814100c080400ULL;
        m_jit.move64ToDouble(MacroAssembler::TrustedImm64(tblMask), m_regs.vectorTemp4);
#endif

        // ==================== SIMD LOOP ====================
        // Bounds check at bottom, single compare instruction.
        // Pre-compute the maximum index for SIMD processing: length - (16 + 3 + baseOffset)
        // This allows a single compare instead of add+compare.
        MacroAssembler::JumpList scalarLoop;

        // Backtrack entry point - re-computes threshold since scalar loop clobbers regT1
        // When verification fails and backtracks, we need to re-compute the SIMD threshold
        // because the scalar loop at <268>+ uses regT1 as a scratch register.
        auto backtrackEntry = m_jit.label();

        // Check for underflow: if length < totalOffset, skip SIMD entirely
        // This prevents the threshold calculation from wrapping to a huge value
        scalarLoop.append(m_jit.branchSub32(MacroAssembler::Signed, m_regs.length, MacroAssembler::TrustedImm32(totalOffset), m_regs.regT1));

        // Initial bounds check before entering loop - need index <= length - totalOffset (upper bound)
        scalarLoop.append(m_jit.branch32(MacroAssembler::Above, m_regs.index, m_regs.regT1));

        // Also need index >= -baseOffset (lower bound) when baseOffset is negative
        // This prevents reading before the start of the string
        if (baseOffset < 0)
            scalarLoop.append(m_jit.branch32(MacroAssembler::Below, m_regs.index, MacroAssembler::TrustedImm32(-baseOffset)));

        auto simdLoopHead = m_jit.label();

        // Calculate base load address: input + index
        // We incorporate baseOffset into the load addresses below to save an instruction.
        m_jit.add64(m_regs.input, m_regs.index, m_regs.regT0);

        // Load 16 bytes at 4 offsets into vectorInput0-3 (these are reloaded each iteration)
        // baseOffset is incorporated into the immediate offset to avoid an extra add instruction.
        m_jit.loadVector(MacroAssembler::Address(m_regs.regT0, baseOffset + 0), m_regs.vectorInput0);
        m_jit.loadVector(MacroAssembler::Address(m_regs.regT0, baseOffset + 1), m_regs.vectorInput1);
        m_jit.loadVector(MacroAssembler::Address(m_regs.regT0, baseOffset + 2), m_regs.vectorInput2);
        m_jit.loadVector(MacroAssembler::Address(m_regs.regT0, baseOffset + 3), m_regs.vectorInput3);

        auto maskAndCompareJump = [&](uint32_t mask, FPRReg charsFPR, FPRReg maskFPR) {
            // ALL ANDs first
            auto s0 = m_regs.vectorInput0;
            auto s1 = m_regs.vectorInput1;
            auto s2 = m_regs.vectorInput2;
            auto s3 = m_regs.vectorInput3;

            if (mask != 0xffffffffU) {
                s0 = m_regs.vectorScratch0;
                s1 = m_regs.vectorScratch1;
                s2 = m_regs.vectorScratch2;
                s3 = m_regs.vectorScratch3;
                m_jit.vectorAnd(SIMDInfo { SIMDLane::v128, SIMDSignMode::None }, m_regs.vectorInput0, maskFPR, s0);
                m_jit.vectorAnd(SIMDInfo { SIMDLane::v128, SIMDSignMode::None }, m_regs.vectorInput1, maskFPR, s1);
                m_jit.vectorAnd(SIMDInfo { SIMDLane::v128, SIMDSignMode::None }, m_regs.vectorInput2, maskFPR, s2);
                m_jit.vectorAnd(SIMDInfo { SIMDLane::v128, SIMDSignMode::None }, m_regs.vectorInput3, maskFPR, s3);
            }

            // ALL CMEQs next
            m_jit.compareIntegerVector(MacroAssembler::Equal, SIMDInfo { SIMDLane::i32x4, SIMDSignMode::None }, s0, charsFPR, m_regs.vectorScratch0);
            m_jit.compareIntegerVector(MacroAssembler::Equal, SIMDInfo { SIMDLane::i32x4, SIMDSignMode::None }, s1, charsFPR, m_regs.vectorScratch1);
            m_jit.compareIntegerVector(MacroAssembler::Equal, SIMDInfo { SIMDLane::i32x4, SIMDSignMode::None }, s2, charsFPR, m_regs.vectorScratch2);
            m_jit.compareIntegerVector(MacroAssembler::Equal, SIMDInfo { SIMDLane::i32x4, SIMDSignMode::None }, s3, charsFPR, m_regs.vectorScratch3);

            // ORRs at the end
            m_jit.vectorOr(SIMDInfo { SIMDLane::v128, SIMDSignMode::None }, m_regs.vectorScratch0, m_regs.vectorScratch1, m_regs.vectorScratch0);
            m_jit.vectorOr(SIMDInfo { SIMDLane::v128, SIMDSignMode::None }, m_regs.vectorScratch2, m_regs.vectorScratch3, m_regs.vectorScratch1);

#if CPU(ARM64)
            // TBL2: extract byte 0 of each 32-bit word from {scratch0, scratch1}
            m_jit.vectorSwizzle2(m_regs.vectorScratch0, m_regs.vectorScratch1, m_regs.vectorTemp4, m_regs.vectorScratch2);
            m_jit.moveDoubleTo64(m_regs.vectorScratch2, m_regs.regT0);

            // Check if pattern matched anywhere - if so, fall through to scalar loop to find exact position
            // SIMD only tells us there's a match SOMEWHERE in the 16-char window, not WHERE
            scalarLoop.append(m_jit.branchTest64(MacroAssembler::NonZero, m_regs.regT0));
#else
            m_jit.vectorOr(SIMDInfo { SIMDLane::v128, SIMDSignMode::None }, m_regs.vectorScratch0, m_regs.vectorScratch1, m_regs.vectorScratch0);
            scalarLoop.append(m_jit.branchTest128(MacroAssembler::NonZero, m_regs.vectorScratch0));
#endif
        };

        // ==================== CHECK PATTERN 1 ====================
        // Input data still in vectorInput0-3, pattern constants still in vectorTemp0-1

        maskAndCompareJump(mask1, m_regs.vectorTemp0, m_regs.vectorTemp1);

        // ==================== CHECK PATTERN 2 ====================
        // Input data still in vectorInput0-3, pattern constants still in vectorTemp2-3

        maskAndCompareJump(mask2, m_regs.vectorTemp2, m_regs.vectorTemp3);

        // Neither pattern matched at any of the 16 positions checked.
        // The SIMD loop checked 16 distinct starting positions (P through P+15),
        // so we can safely advance by 16.
        // Bounds check at bottom of loop.
        m_jit.add32(MacroAssembler::TrustedImm32(16), m_regs.index);
        m_jit.branch32(MacroAssembler::BelowOrEqual, m_regs.index, m_regs.regT1).linkTo(simdLoopHead, &m_jit);
        // Fall through to scalar path when bounds check fails

        // ==================== SCALAR PRE-FILTER LOOP ====================
        // This handles the tail positions that can't be processed by SIMD.

        scalarLoop.link(m_jit);
        auto scalarLoopHead = m_jit.label();
        MacroAssembler::JumpList failed;

        // Bounds: index <= length keeps the body in range, and also covers
        // the 4-byte load below since MaskedAlternativeInfo::create guarantees
        // checkedOffset >= 4. baseOffset (= -checkedOffset) is therefore < 0.
        ASSERT(baseOffset < 0);
        failed.append(m_jit.branch32(MacroAssembler::Above, m_regs.index, m_regs.length));
        failed.append(m_jit.branch32(MacroAssembler::Below, m_regs.index, MacroAssembler::TrustedImm32(-baseOffset)));

        // Calculate load address: input + index
        // We incorporate baseOffset into the load address below to save an instruction.
        m_jit.add64(m_regs.input, m_regs.index, m_regs.regT0);

        // Load 4 bytes at current position (baseOffset incorporated into offset)
        m_jit.load32(MacroAssembler::Address(m_regs.regT0, baseOffset), m_regs.regT1);

        // Pattern 1: (word & mask1) == maskedChars1
        if (mask1 == 0xffffffffU)
            matched.append(m_jit.branch32(MacroAssembler::Equal, m_regs.regT1, MacroAssembler::TrustedImm32(maskedChars1)));
        else {
            m_jit.and32(MacroAssembler::TrustedImm32(mask1), m_regs.regT1, m_regs.regT0);
            matched.append(m_jit.branch32(MacroAssembler::Equal, m_regs.regT0, MacroAssembler::TrustedImm32(maskedChars1)));
        }

        // Pattern 2: (word & mask2) == maskedChars2
        if (mask2 == 0xffffffffU)
            matched.append(m_jit.branch32(MacroAssembler::Equal, m_regs.regT1, MacroAssembler::TrustedImm32(maskedChars2)));
        else {
            m_jit.and32(MacroAssembler::TrustedImm32(mask2), m_regs.regT1, m_regs.regT0);
            matched.append(m_jit.branch32(MacroAssembler::Equal, m_regs.regT0, MacroAssembler::TrustedImm32(maskedChars2)));
        }

        // Neither pattern matched - advance by 1 and continue
        m_jit.add32(MacroAssembler::TrustedImm32(1), m_regs.index);
        m_jit.jump().linkTo(scalarLoopHead, &m_jit);

        // Scalar loop exhausted. Caller routes this to op.m_jumps.
        failed.link(&m_jit);

        // Return both labels:
        // - simdLoopHead: for initial entry (after constant setup)
        // - backtrackEntry: for backtracking (re-computes threshold since scalar loop clobbers regT1)
        // We return backtrackEntry instead of simdLoopHead to ensure bounds checking is correct
        // after the scalar loop modifies regT1.
        return MultiPatternSIMDResult { simdLoopHead, backtrackEntry };
    }

    // Generate SIMD-accelerated skip search for Boyer-Moore bitmap using nibble table lookup.
    //
    // The algorithm compresses the 128-entry bitmap into a 16-byte nibble table where:
    //   - Index = low nibble of character (bits 0-3)
    //   - Value = bitmask of valid high nibbles (bits 4-6)
    //
    // For each 16-byte vector (16 Latin-1 characters, or 8 UTF-16 code units matched by their low byte):
    //   1. Extract low nibbles -> TBL lookup gets row from nibble_table
    //   2. Extract high nibbles -> TBL lookup builds bitmask
    //   3. CMTST tests if (row & mask) is non-zero for each position
    //   4. If any lane matches, move index to the first matching character and report a match
    //   5. Otherwise advance by one vector and continue
    //
    // Register allocation (ARM64):
    //   Pattern constants (set once, never modified):
    //   - vectorTemp0 = nibble_table[16] (character membership lookup)
    //   - vectorTemp1 = 0x0F repeated (low nibble mask)
    //   - vectorTemp2 = hi-nibble lookup table (0x01,0x02,0x04,0x08,0x10,0x20,0x40,0x80,0,0,0,0,0,0,0,0)
    //
    //   Input/scratch (reloaded/clobbered each iteration):
    //   - vectorInput0 = 16 input bytes
    //   - vectorScratch0-3 = computation scratch
    struct SkipBitInTableSIMDResult {
        MacroAssembler::Label simdLoopHead;
        MacroAssembler::Label backtrackTarget;
    };

    std::optional<SkipBitInTableSIMDResult> generateBitInTableSIMDSearch(const BoyerMooreBitmap::Map& bitmap, const BoyerMooreFastCandidates& charactersFastPath, unsigned strideLength, unsigned endIndex, unsigned checkedOffset, MacroAssembler::JumpList& matched)
    {
        bool is16Bit = m_charSize != CharSize::Char8;
#if !CPU(ARM64)
        if (is16Bit)
            return std::nullopt;
#endif

        // Only uses SIMD when advance_by == 1. For larger strides,
        // the scalar Boyer-Moore version can skip multiple characters per iteration,
        // which performs better than SIMD checking every character.
        if (strideLength != 1)
            return std::nullopt;

        // Call can clobber SIMD registers
        if (mayCall())
            return std::nullopt;

        // Need valid SIMD registers
        if (m_regs.vectorTemp0 == InvalidFPRReg || m_regs.vectorInput0 == InvalidFPRReg)
            return std::nullopt;

        if (checkedOffset > 0x7fffffff)
            return std::nullopt;

        // baseOffset determines where SIMD reads relative to index.
        // Scalar loop reads at: index - (checkedOffset - endIndex + 1)
        // So SIMD should read at the same position: baseOffset = -(checkedOffset - endIndex + 1) = -checkedOffset + endIndex - 1
        auto baseOffset = Checked<int32_t, RecordOverflow>(-static_cast<int32_t>(checkedOffset)) + static_cast<int32_t>(endIndex) - 1;
        if (baseOffset.hasOverflowed())
            return std::nullopt;

        auto byteOffset = is16Bit ? (baseOffset * 2) : baseOffset;
        if (byteOffset.hasOverflowed())
            return std::nullopt;

        // Need at least 16 (8-bit) or 8 (16-bit) characters from the current position to use SIMD
        int32_t minCharsNeeded = is16Bit ? 8 : 16;
        auto totalOffset = minCharsNeeded + baseOffset;
        if (totalOffset.hasOverflowed())
            return std::nullopt;

#if CPU(X86_64)
        if (!MacroAssembler::supportsAVX())
            return std::nullopt;
#endif

#if CPU(ARM64) || CPU(X86_64)
        JIT_COMMENT(m_jit, "BitInTable SIMD search");

        // ==================== SETUP CONSTANTS (OUTSIDE LOOP) ====================
        //
        // This code leverages our BoyerMoore Bitmap (128 entries) for SIMD search.
        // We spread this bitmap into SIMD register (128bits), and use this with SIMD register to
        // parallelize the matching.
        //
        // For each character c in 0-127:
        //   - Low nibble (c & 0x0F) selects which of 16 table entries to use
        //   - High nibble ((c >> 4) & 0x07) selects which bit within that entry
        // This allows checking membership via:
        //   nibble_table[low_nibble] & (1 << high_nibble)
        // SIMD can test 16 characters simultaneously using TBL/PSHUFB + CMTST/PAND+PCMPEQB.
        auto fromBitmap = [](const BoyerMooreBitmap::Map& bitmap) -> v128_t {
            v128_t table { };
            for (unsigned i = 0; i < BoyerMooreBitmap::mapSize; ++i) {
                if (bitmap.get(i)) {
                    uint8_t lowNibble = i & 0x0F;
                    uint8_t highNibble = (i >> 4) & 0x07;
                    table.u8x16[lowNibble] |= (1 << highNibble);
                }
            }
            return table;
        };

        // vectorTemp0 = nibble_table (16 bytes, for TBL/PSHUFB lookup)
        FPRReg nibbleTableFPR = m_regs.vectorTemp0;
        m_jit.move128ToVector(fromBitmap(bitmap), nibbleTableFPR);

        // vectorTemp1 = 0x0F repeated (low nibble mask)
        FPRReg lowNibbleMaskFPR = m_regs.vectorTemp1;
        v128_t lowNibbleMask;
        lowNibbleMask.u64x2[0] = 0x0f0f0f0f'0f0f0f0fULL;
        lowNibbleMask.u64x2[1] = 0x0f0f0f0f'0f0f0f0fULL;
        m_jit.move128ToVector(lowNibbleMask, lowNibbleMaskFPR);

        // vectorTemp2 = hi-nibble lookup (1 << (hi_nibble & 7) for each position 0-15)
        // Used to convert high nibble (0-7) into a bitmask (0x01, 0x02, 0x04, ..., 0x80)
        // The pattern is repeated twice so that positions 8-15 map to the same values as 0-7.
        // This implicitly performs & 0x7 on the high nibble, which is needed because
        // characters > 127 can have high nibbles in the range 8-15.
        FPRReg highNibbleLookupFPR = m_regs.vectorTemp2;
        v128_t hiNibbleLookup;
        hiNibbleLookup.u64x2[0] = 0x80402010'08040201ULL;
        hiNibbleLookup.u64x2[1] = 0x80402010'08040201ULL;
        m_jit.move128ToVector(hiNibbleLookup, highNibbleLookupFPR);

        // ==================== SIMD LOOP ====================
        MacroAssembler::JumpList scalarLoop;

        // Backtrack entry point - re-computes threshold since scalar loop clobbers regT1
        // When verification fails and backtracks, we need to re-compute the SIMD threshold
        auto backtrackEntry = m_jit.label();

        // Pre-compute max index for SIMD: length - totalOffset
        // This prevents underflow when length < totalOffset
        scalarLoop.append(m_jit.branchSub32(MacroAssembler::Signed, m_regs.length, MacroAssembler::TrustedImm32(totalOffset), m_regs.regT1));

        // Bounds check: index <= length - totalOffset
        scalarLoop.append(m_jit.branch32(MacroAssembler::Above, m_regs.index, m_regs.regT1));

        // Lower bound check when baseOffset is negative
        if (baseOffset < 0)
            scalarLoop.append(m_jit.branch32(MacroAssembler::Below, m_regs.index, MacroAssembler::TrustedImm32(-baseOffset)));

        auto simdLoopHead = m_jit.label();

        // Load 16 input bytes (16 Latin-1 chars or 8 UTF-16 code units)
        m_jit.loadVector(MacroAssembler::BaseIndex(m_regs.input, m_regs.index, is16Bit ? MacroAssembler::TimesTwo : MacroAssembler::TimesOne, byteOffset), m_regs.vectorInput0);

        // Step 1: Extract low nibbles (input & 0x0F) -> vectorScratch0
        m_jit.vectorAnd(SIMDInfo { SIMDLane::v128, SIMDSignMode::None }, m_regs.vectorInput0, lowNibbleMaskFPR, m_regs.vectorScratch0);

        // Step 2: Extract high nibbles ((input >> 4) & 0x0F) -> vectorScratch1
#if CPU(ARM64)
        // Use byte-wise shift (USHR)
        m_jit.vectorUshrInt8(m_regs.vectorInput0, 4, m_regs.vectorScratch1);
#elif CPU(X86_64)
        // Use word-wise shift (VPSRLW). This shifts 16-bit lanes, but since we
        // immediately AND with 0x0F, the cross-byte contamination is masked out.
        m_jit.vectorUshr8(SIMDInfo { SIMDLane::i16x8, SIMDSignMode::Unsigned }, m_regs.vectorInput0, MacroAssembler::TrustedImm32(4), m_regs.vectorScratch1);
#endif
        m_jit.vectorAnd(SIMDInfo { SIMDLane::v128, SIMDSignMode::None }, m_regs.vectorScratch1, lowNibbleMaskFPR, m_regs.vectorScratch1);

        // Step 3: TBL/PSHUFB lookup row = nibble_table[lo] -> vectorScratch2
        m_jit.vectorSwizzle(nibbleTableFPR, m_regs.vectorScratch0, m_regs.vectorScratch2);

        // Step 4: TBL/PSHUFB lookup mask = hi_lookup[hi] -> vectorScratch3
        m_jit.vectorSwizzle(highNibbleLookupFPR, m_regs.vectorScratch1, m_regs.vectorScratch3);

        // Step 5: Test if character is in bitmap for each lane
#if CPU(ARM64)
        // CMTST - test if (row & mask) != 0 for each lane -> vectorScratch0
        m_jit.vectorTest(SIMDInfo { SIMDLane::i8x16, SIMDSignMode::Unsigned }, m_regs.vectorScratch2, m_regs.vectorScratch3, m_regs.vectorScratch0);

        // Step 6: Narrow the 128-bit result to 64 bits using SHRN
        // SHRN treats the input as 8 16-bit elements and narrows to 8 8-bit elements.
        // With shift=4, it takes (element >> 4) & 0xFF, placing results in low 64 bits.
        // For each byte: 0xFF -> high nibble is 0xF, 0x00 -> high nibble is 0x0.
        // This gives us a 64-bit value where each nibble (4 bits) indicates a match.
        m_jit.vectorShrnInt8(m_regs.vectorScratch0, 4, m_regs.vectorScratch0);

        // Extract the 64-bit result
        m_jit.moveDoubleTo64(m_regs.vectorScratch0, m_regs.regT0);

        // For 16-bit inputs, each UTF-16 code unit occupies two bytes: the low nibble of each
        // SHRN byte comes from the low input byte (character & 0xFF, which indexes the 128-bit
        // bitmap) while the high nibble comes from the high input byte and must be cleared.
        if (is16Bit)
            m_jit.and64(MacroAssembler::TrustedImm64(0x0f0f0f0f'0f0f0f0fULL), m_regs.regT0);

        // Check if any match found
        auto matchInVector = m_jit.branchTest64(MacroAssembler::NonZero, m_regs.regT0);
#elif CPU(X86_64)
        // Compute (row & mask) and compare with mask to test if (row & mask) == mask
        // This is equivalent to testing (row & mask) != 0 because mask has exactly one bit set.
        m_jit.vectorAnd(SIMDInfo { SIMDLane::v128, SIMDSignMode::None }, m_regs.vectorScratch2, m_regs.vectorScratch3, m_regs.vectorScratch0);
        m_jit.compareIntegerVector(MacroAssembler::Equal, SIMDInfo { SIMDLane::i8x16, SIMDSignMode::None }, m_regs.vectorScratch0, m_regs.vectorScratch3, m_regs.vectorScratch0);

        // PMOVMSKB extracts the high bit of each byte into a 16-bit mask directly
        m_jit.vectorBitmask(SIMDInfo { SIMDLane::i8x16, SIMDSignMode::None }, m_regs.vectorScratch0, m_regs.regT0, m_regs.vectorScratch1);

        // Check if any match found
        auto matchInVector = m_jit.branchTest32(MacroAssembler::NonZero, m_regs.regT0);
#endif

        // ==================== NO MATCH - ADVANCE ====================

        // No match - advance by 16 (8-bit) or 8 (16-bit) and continue
        m_jit.add32(MacroAssembler::TrustedImm32(minCharsNeeded), m_regs.index);
        m_jit.branch32(MacroAssembler::BelowOrEqual, m_regs.index, m_regs.regT1).linkTo(simdLoopHead, &m_jit);
        // Jump to scalar loop when bounds check fails
        scalarLoop.append(m_jit.jump());

        // ==================== MATCH FOUND IN VECTOR ====================

        matchInVector.link(&m_jit);

#if CPU(ARM64)
        // Find exact position using RBIT + CLZ
        // RBIT reverses bits so first match becomes highest bit
        // CLZ counts leading zeros to find position
        m_jit.reverseBits64(m_regs.regT0, m_regs.regT0);
        m_jit.countLeadingZeros64(m_regs.regT0, m_regs.regT0);

        // Character index = bit position / 4 (8-bit) or bit position / 8 (16-bit)
        m_jit.urshift64(MacroAssembler::TrustedImm32(is16Bit ? 3 : 2), m_regs.regT0);
#elif CPU(X86_64)
        // BSF/TZCNT directly gives the byte index (no division needed since PMOVMSKB gives one bit per byte)
        m_jit.countTrailingZeros32(m_regs.regT0, m_regs.regT0);
#endif

        // Add to current index
        m_jit.add32(m_regs.regT0, m_regs.index);

        // Let N = minCharsNeeded, the characters per vector. When baseOffset >= 0,
        // totalOffset = N + baseOffset >= N, and the SIMD loop bound (index <= length - totalOffset)
        // guarantees index + p <= length - 1 - baseOffset <= length - 1.
        // But when baseOffset < 0, the SIMD load starts at index + baseOffset (before index),
        // so the loop bound allows index up to length - N - baseOffset = length - N + |baseOffset|.
        // Adding the match offset p (0 to N - 1) gives index up to length - 1 + |baseOffset|, which
        // can exceed length.
        //
        // Example with an 8-bit subject (N = 16): /<([^>]+?)>[\s\S]*?<\/\1>/g
        //   checkedOffset=6, endIndex=1 baseOffset = -6, totalOffset = 10
        //   SIMD loop bound: index <= length - 10 (= 185 when length = 195)
        //   At index=183, SIMD loads input[177..192] and finds '<' at vector offset 14
        //   index becomes 183 + 14 = 197, but length = 195 => out of bounds
        //
        // Falling to the scalar loop is correct here: CTZ/CLZ finds the first (lowest
        // offset) bitmap match in the vector, so all earlier positions in this window
        // did not match the bitmap and cannot be candidates. The scalar loop's own
        // bounds check (index > length) will immediately fail, producing "no match."
        if (baseOffset < 0)
            scalarLoop.append(m_jit.branch32(MacroAssembler::Above, m_regs.index, m_regs.length));

        // Jump to matched! (index now points to the matching character)
        matched.append(m_jit.jump());

        // ==================== SCALAR LOOP ====================
        // Handles tail positions after SIMD exhausts.
        scalarLoop.link(&m_jit);

        JIT_COMMENT(m_jit, "BitInTable scalar loop");

        // Initial bounds check before first iteration - SIMD may have left index beyond bounds
        auto scalarFailed = m_jit.branch32(MacroAssembler::Above, m_regs.index, m_regs.length);

        // Use the shared scalar loop implementation
        ASSERT(strideLength == 1);
        generateBoyerMooreScalarLoop(bitmap, charactersFastPath, 1, endIndex, checkedOffset, matched);

        // Fall through when out of bounds - no more characters to check
        scalarFailed.link(&m_jit);

        return SkipBitInTableSIMDResult { simdLoopHead, backtrackEntry };
#else
        UNUSED_PARAM(bitmap);
        UNUSED_PARAM(charactersFastPath);
        UNUSED_PARAM(strideLength);
        UNUSED_PARAM(endIndex);
        UNUSED_PARAM(matched);
        return std::nullopt;
#endif
    }
#endif

    NODELETE RegisterSet calleeSaveRegisters()
    {
        RegisterSet registers;
#if CPU(X86_64)
        if (m_containsNestedSubpatterns) {
            registers.add(X86Registers::ebx, IgnoreVectors); // matchingContext
            registers.add(X86Registers::r12, IgnoreVectors); // remainingMatchCount
        }

        if (mayCall() || m_callFrameSizeInBytes) {
            registers.add(X86Registers::r13, IgnoreVectors);
            registers.add(X86Registers::r14, IgnoreVectors);
            registers.add(X86Registers::r15, IgnoreVectors);
        } else if (m_pattern.hasDuplicateNamedCaptureGroups())
            registers.add(X86Registers::r14, IgnoreVectors);
#elif CPU(ARM64)
#elif CPU(RISCV64)
#endif
        return registers;
    }

    void skipToEndAnchoredStart()
    {
        if (!m_pattern.hasEndAnchoredFixedSize())
            return;

        unsigned endAnchoredFixedSize = m_pattern.m_endAnchoredFixedSize;
        MacroAssembler::JumpList noStartAdjustment;
        noStartAdjustment.append(m_jit.branch32(MacroAssembler::Below, m_regs.length, MacroAssembler::TrustedImm32(endAnchoredFixedSize)));
        m_jit.sub32(m_regs.length, MacroAssembler::TrustedImm32(endAnchoredFixedSize), m_regs.regT0);
        noStartAdjustment.append(m_jit.branch32(MacroAssembler::AboveOrEqual, m_regs.index, m_regs.regT0));
        m_jit.move(m_regs.regT0, m_regs.index);
        noStartAdjustment.link(&m_jit);
    }

    bool needsFrame() const
    {
        return mayCall() || m_callFrameSizeInBytes || m_containsNestedSubpatterns || m_calleeSaves.registerCount();
    }

    void generateEnter()
    {
        if (needsFrame())
            m_jit.emitFunctionPrologue();
        else
            m_jit.tagReturnAddress();

        if (m_calleeSaves.registerCount()) {
            size_t stackSizeForCalleeSaves = WTF::roundUpToMultipleOf<stackAlignmentBytes()>(m_calleeSaves.registerCount() * sizeof(UCPURegister));
#if CPU(X86_64) || CPU(ARM64)
            m_jit.subPtr(GPRInfo::callFrameRegister, CCallHelpers::TrustedImm32(stackSizeForCalleeSaves), MacroAssembler::stackPointerRegister);
#else
            m_jit.subPtr(GPRInfo::callFrameRegister, CCallHelpers::TrustedImm32(stackSizeForCalleeSaves), m_regs.regT0);
            m_jit.move(m_regs.regT0, MacroAssembler::stackPointerRegister);
#endif
            m_jit.emitSaveCalleeSavesFor(&m_calleeSaves);
        }
    }

    void generateReturn()
    {
        if (m_executionMode == ExecutionMode::InlineTest) {
            m_inlinedMatched.append(m_jit.jump());
            return;
        }

        m_jit.emitRestoreCalleeSavesFor(&m_calleeSaves);
        if (needsFrame())
            m_jit.emitFunctionEpilogue();
        m_jit.ret();
    }

    void loadSubPattern(unsigned subpatternId, MacroAssembler::RegisterID startIndexGPR, MacroAssembler::RegisterID endIndexOrLenGPR)
    {
        m_jit.loadPair32(subpatternStartAddress(subpatternId), startIndexGPR, endIndexOrLenGPR);
    }

    void loadSubPatternIdForDuplicateNamedGroup(unsigned duplicateNamedGroupId, MacroAssembler::RegisterID subpatternIdGPR)
    {
        m_jit.load32(duplicateNamedGroupAddress(duplicateNamedGroupId), subpatternIdGPR);
    }

    void loadSubPatternAddress(MacroAssembler::RegisterID subpatternIdGPR, MacroAssembler::RegisterID addressGPR)
    {
        if (m_needsInternalSubpatternOutput) {
            auto frameBase = frameAddress();
            m_jit.getEffectiveAddress(MacroAssembler::BaseIndex(frameBase.base, subpatternIdGPR, MacroAssembler::TimesEight, frameBase.offset + m_internalSubpatternOutputOffsetInFrame * sizeof(void*)), addressGPR);
        } else
            m_jit.getEffectiveAddress(MacroAssembler::BaseIndex(m_regs.output, subpatternIdGPR, MacroAssembler::TimesEight), addressGPR);
    }

    void loadSubPattern(MacroAssembler::RegisterID subpatternIdGPR, MacroAssembler::RegisterID startIndexGPR, MacroAssembler::RegisterID endIndexOrLenGPR)
    {
        loadSubPatternAddress(subpatternIdGPR, endIndexOrLenGPR);
        m_jit.loadPair32(endIndexOrLenGPR, startIndexGPR, endIndexOrLenGPR);
    }

public:
    YarrGenerator(CCallHelpers& jit, VM* vm, YarrCodeBlock* codeBlock, const YarrJITRegs& regs, YarrPattern& pattern, StringView patternString, CharSize charSize, ExecutionMode executionMode, std::optional<StringView> sampleString)
        : m_jit(jit)
        , m_vm(vm)
        , m_codeBlock(codeBlock)
        , m_boyerMooreData(static_cast<YarrBoyerMooreData*>(codeBlock))
        , m_regs(regs)
        , m_pattern(pattern)
        , m_patternString(patternString)
        , m_charSize(charSize)
        , m_executionMode(executionMode)
        , m_decodeSurrogatePairs(m_charSize == CharSize::Char16 && m_pattern.eitherUnicode())
        , m_unicodeIgnoreCase(m_pattern.eitherUnicode() && m_pattern.ignoreCase())
        , m_decode16BitForBackreferencesWithCalls(m_charSize == CharSize::Char16 && m_pattern.m_containsBackreferences && (m_pattern.ignoreCase() || m_pattern.m_containsModifiers))
        , m_callFrameSizeInBytes(alignCallFrameSizeInBytes(m_pattern.m_body->m_callFrameSize))
        , m_parenContextSizes(needsSubpatternRecording(executionMode, m_pattern) ? m_pattern.m_numSubpatterns : 0, needsSubpatternRecording(executionMode, m_pattern) ? m_pattern.m_numDuplicateNamedCaptureGroups : 0, m_pattern.m_maxParenContextFrameSize)
        , m_sampleString(sampleString)
        , m_sampler(charSize)
    {
        initializeInternalSubpatternStorageIfNeeded();
    }

    YarrGenerator(CCallHelpers& jit, VM* vm, YarrBoyerMooreData* yarrBMData, const YarrJITRegs& regs, YarrPattern& pattern, StringView patternString, CharSize charSize, ExecutionMode executionMode)
        : m_jit(jit)
        , m_vm(vm)
        , m_codeBlock(nullptr)
        , m_boyerMooreData(yarrBMData)
        , m_regs(regs)
        , m_pattern(pattern)
        , m_patternString(patternString)
        , m_charSize(charSize)
        , m_executionMode(executionMode)
        , m_decodeSurrogatePairs(m_charSize == CharSize::Char16 && m_pattern.eitherUnicode())
        , m_unicodeIgnoreCase(m_pattern.eitherUnicode() && m_pattern.ignoreCase())
        , m_decode16BitForBackreferencesWithCalls(m_charSize == CharSize::Char16 && m_pattern.m_containsBackreferences && (m_pattern.ignoreCase() || m_pattern.m_containsModifiers))
        , m_callFrameSizeInBytes(alignCallFrameSizeInBytes(m_pattern.m_body->m_callFrameSize))
        , m_parenContextSizes(needsSubpatternRecording(executionMode, m_pattern) ? m_pattern.m_numSubpatterns : 0, needsSubpatternRecording(executionMode, m_pattern) ? m_pattern.m_numDuplicateNamedCaptureGroups : 0, m_pattern.m_maxParenContextFrameSize)
        , m_sampler(charSize)
    {
        if (m_pattern.m_containsBackreferences)
            m_usesT2 = true;
        initializeInternalSubpatternStorageIfNeeded();
    }

    NODELETE void initializeInternalSubpatternStorageIfNeeded()
    {
        // For MatchOnly mode with backreferences, we need internal storage for subpattern results
        // since m_regs.output is not available for subpattern storage in MatchOnly mode.
        if (m_executionMode == ExecutionMode::MatchOnly && m_pattern.m_containsBackreferences) {
            m_needsInternalSubpatternOutput = true;
            // Store subpattern output after the regular frame data
            m_internalSubpatternOutputOffsetInFrame = m_pattern.m_body->m_callFrameSize;
            // Each subpattern needs 2 slots (start and end index), plus space for duplicate named groups
            unsigned subpatternSlots = (m_pattern.m_numSubpatterns + 1) * 2;
            unsigned duplicateNamedGroupSlots = m_pattern.m_numDuplicateNamedCaptureGroups;
            unsigned totalAdditionalSlots = subpatternSlots + duplicateNamedGroupSlots;
            m_callFrameSizeInBytes = alignCallFrameSizeInBytes(m_pattern.m_body->m_callFrameSize + totalAdditionalSlots);
        }
    }

    bool isSafeToRecurse() const
    {
        if (m_compilationThreadStackChecker)
            return m_compilationThreadStackChecker->isSafeToRecurse();

        return m_vm->isSafeToRecurse();
    }

    // Check if a disjunction contains terms that could require within-iteration backtracking.
    // This includes multiple alternatives (switching between them) and backtrackable content.
    NODELETE static bool disjunctionContainsBacktrackableContent(PatternDisjunction* disjunction)
    {
        // Multiple alternatives require backtracking to try the next alternative
        if (disjunction->m_alternatives.size() > 1)
            return true;

        for (auto& alternative : disjunction->m_alternatives) {
            for (auto& term : alternative->m_terms) {
                // Non-fixed quantifiers can backtrack
                if (term.quantityType != QuantifierType::FixedCount)
                    return true;

                // Back references can cause backtracking
                if (term.type == PatternTerm::Type::NumberedBackReference || term.type == PatternTerm::Type::NamedBackReference)
                    return true;
                // ForwardReference always matches empty string - no backtracking needed.

                // Recursively check nested parentheses (use the full check for nested disjunctions)
                if (term.type == PatternTerm::Type::ParenthesesSubpattern || term.type == PatternTerm::Type::ParentheticalAssertion) {
                    if (disjunctionContainsBacktrackableContent(term.parentheses.disjunction))
                        return true;
                }
            }
        }
        return false;
    }

    NODELETE void setStackChecker(StackCheck* stackChecker)
    {
        m_compilationThreadStackChecker = stackChecker;
    }

    template<typename OperationType>
    NODELETE static constexpr void functionChecks()
    {
        static_assert(FunctionTraits<OperationType>::cCallArity() == 5, "YarrJITCode takes 5 arguments");
        static_assert(std::is_same<MatchingContextHolder*, typename FunctionTraits<OperationType>::template ArgumentType<4>>::value, "MatchingContextHolder* is expected as the function 5th argument");
    }

    void compile(YarrCodeBlock& codeBlock)
    {
        MacroAssembler::Label startOfMainCode;

#if ENABLE(YARR_JIT_UNICODE_CAN_INCREMENT_INDEX_FOR_NON_BMP)
        // A zero minimum-size alternative (e.g. /aa|\B/u) can match in the middle of a surrogate pair, so it must not be skipped.
        if (m_decodeSurrogatePairs && m_executionMode != ExecutionMode::InlineTest && !m_pattern.multiline() && !m_pattern.m_containsBOL && !m_pattern.m_containsLookbehinds && !m_pattern.m_containsModifiers && m_pattern.m_body->m_minimumSize) {
            ASSERT(m_regs.firstCharacterAdditionalReadSize != InvalidGPRReg);
            m_useFirstNonBMPCharacterOptimization = true;
        }
#endif

        // We need to compile before generating code since we set flags based on compilation that
        // are used during generation.
        opCompileBody(m_pattern.m_body);

        if (m_failureReason) {
            codeBlock.setFallBackWithFailureReason(*m_failureReason);
            return;
        }

        if (Options::dumpDisassembly() || Options::dumpRegExpDisassembly()) [[unlikely]]
            m_disassembler = makeUnique<YarrDisassembler>(this);

        if (m_disassembler)
            m_disassembler->setStartOfCode(m_jit.label());

        m_calleeSaves = RegisterAtOffsetList(calleeSaveRegisters());

        MacroAssembler::Label functionEntry = m_jit.label();
        generateEnter();

        startOfMainCode = m_jit.label();

        MacroAssembler::Jump hasInput = checkInput();
        generateFailReturn();
        hasInput.link(&m_jit);

        skipToEndAnchoredStart();

        if (m_callFrameSizeInBytes) {
            // Check stack size
            m_jit.addPtr(MacroAssembler::TrustedImm32(-m_callFrameSizeInBytes), MacroAssembler::stackPointerRegister, m_regs.regT0);

            // Make sure that the JITed functions have 5 parameters and that the 5th argument is a MatchingContextHolder*
            functionChecks<YarrCodeBlock::YarrJITCode8>();
            functionChecks<YarrCodeBlock::YarrJITCode16>();
            functionChecks<YarrCodeBlock::YarrJITCodeMatchOnly8>();
            functionChecks<YarrCodeBlock::YarrJITCodeMatchOnly16>();
            // The MatchingContextHolder* arrives in the 5th argument register.
            MacroAssembler::RegisterID matchingContext = GPRInfo::argumentGPR4;
            MacroAssembler::Jump stackOk = m_jit.branchPtr(MacroAssembler::BelowOrEqual, MacroAssembler::Address(matchingContext, MatchingContextHolder::offsetOfStackLimit()), m_regs.regT0);

            // Exceeded stack limit, punt to the interpreter.
            m_jit.move(MacroAssembler::TrustedImmPtr((void*)static_cast<size_t>(JSRegExpResult::JITCodeFailure)), m_regs.returnRegister);
            m_jit.move(MacroAssembler::TrustedImm32(0), m_regs.returnRegister2);
            generateReturn();

            stackOk.link(&m_jit);
            m_jit.move(m_regs.regT0, MacroAssembler::stackPointerRegister);
        }

        if (m_decodeSurrogatePairs)
            m_jit.getEffectiveAddress(MacroAssembler::BaseIndex(m_regs.input, m_regs.length, MacroAssembler::TimesTwo), m_regs.endOfStringAddress);

        if (m_containsNestedSubpatterns) {
#if CPU(X86_64)
            // Preserve the MatchingContextHolder* in m_regs.matchingContext.
            m_jit.move(GPRInfo::argumentGPR4, m_regs.matchingContext);
#else
            ASSERT(GPRInfo::argumentGPR4 == m_regs.matchingContext);
#endif
            m_jit.move(MacroAssembler::TrustedImm32(matchLimit), m_regs.remainingMatchCount);

            // Initialize freelist to null - contexts will be allocated from stack
            // and freed contexts will be added to the freelist for reuse
            if (m_regs.freelistRegister != InvalidGPRReg)
                m_jit.move(MacroAssembler::TrustedImmPtr(nullptr), m_regs.freelistRegister);
            else
                m_jit.storePtr(MacroAssembler::TrustedImmPtr(nullptr), MacroAssembler::Address(m_regs.matchingContext, MatchingContextHolder::offsetOfFreeList()));
        }

        // Initialize subpatterns' starts. And initialize matchStart if `!m_pattern.m_body->m_hasFixedSize`.
        // If shouldRecordSubpatterns(), then matchStart is subpatterns[0]'s start.
        emitClearAllCaptures();
        if (!m_pattern.m_body->m_hasFixedSize) {
            ASSERT(!m_pattern.hasEndAnchoredFixedSize());
            setMatchStart(m_regs.index);
        }

        if (m_pattern.m_saveInitialStartValue) {
            ASSERT(!m_pattern.hasEndAnchoredFixedSize());
            storeToFrame(m_regs.index, m_pattern.m_initialStartValueFrameLocation);
        }

        generate();
        if (m_disassembler)
            m_disassembler->setEndOfGenerate(m_jit.label());
        backtrack();
        if (m_disassembler)
            m_disassembler->setEndOfBacktrack(m_jit.label());

        ptrdiff_t codeSize = MacroAssembler::differenceBetween(startOfMainCode, m_jit.label());
        bool canInline = ([&] -> bool {
            if (m_executionMode == ExecutionMode::IncludeSubpatterns)
                return false;
            if (m_pattern.global())
                return false;
            if (m_pattern.sticky())
                return false;
            if (mayCall())
                return false;
            if (m_containsNestedSubpatterns)
                return false;
            if (m_pattern.m_containsBackreferences)
                return false;
            if (m_pattern.m_saveInitialStartValue)
                return false;
            if (!m_abortExecution.empty())
                return false;

            // SIMD search path uses Vector scratch registers which is not assigned from DFG / FTL.
            if (m_usesSIMD)
                return false;

            return true;
        }());

        generateJITFailReturn();

#if CPU(ARM64E)
        // With JIT cage, C++ cannot call JIT code directly. vmEntryToYarrJIT jumps here instead,
        // and we call the regular function entry and then jump back to vmEntryToYarrJITAfter.
        bool needsVMEntry = Options::useJITCage();
        MacroAssembler::Label vmEntry;
        MacroAssembler::Call callFunctionEntry;
        if (needsVMEntry) {
            vmEntry = m_jit.label();
            callFunctionEntry = m_jit.nearCall();
            m_jit.farJump(MacroAssembler::TrustedImmPtr(retagCodePtr<void*, CFunctionPtrTag, OperationPtrTag>(&vmEntryToYarrJITAfter)), OperationPtrTag);
        }
#endif

        if (m_disassembler)
            m_disassembler->setEndOfCode(m_jit.label());

        auto backtrackRecords = m_backtrackingState.backtrackRecords();
        if (!backtrackRecords.isEmpty()) {
            m_jit.addLinkTask([=] (LinkBuffer& linkBuffer) {
                BacktrackingState::linkBacktrackRecords(linkBuffer, backtrackRecords);
            });
        }

        if (m_disassembler) {
            // Disassemble after all link tasks are complete.
            m_jit.addLinkTask([=, this] (LinkBuffer& linkBuffer) {
                m_disassembler->dump(linkBuffer);
            });
        }

        LinkBuffer linkBuffer(m_jit, &codeBlock, LinkBuffer::Profile::YarrJIT, JITCompilationCanFail);
        if (linkBuffer.didFailToAllocate()) {
            codeBlock.setFallBackWithFailureReason(JITFailureReason::ExecutableMemoryAllocationFailure);
            return;
        }

        CodePtr<YarrEntryPtrTag> vmEntryPtr;
#if CPU(ARM64E)
        if (needsVMEntry) {
            linkBuffer.link(callFunctionEntry, linkBuffer.locationOf<NoPtrTag>(functionEntry));
            vmEntryPtr = linkBuffer.locationOf<YarrEntryPtrTag>(vmEntry);
        }
#else
        UNUSED_VARIABLE(functionEntry);
#endif

        if (m_executionMode == ExecutionMode::MatchOnly) {
            if (m_charSize == CharSize::Char8) {
                codeBlock.set8BitCodeMatchOnly(FINALIZE_REGEXP_CODE(linkBuffer, YarrMatchOnly8BitPtrTag, nullptr, "Match-only 8-bit regular expression"), vmEntryPtr, WTF::move(m_bmMaps));
                codeBlock.set8BitInlineStats(codeSize, m_callFrameSizeInBytes, canInline, m_usesT2);
            } else {
                codeBlock.set16BitCodeMatchOnly(FINALIZE_REGEXP_CODE(linkBuffer, YarrMatchOnly16BitPtrTag, nullptr, "Match-only 16-bit regular expression"), vmEntryPtr, WTF::move(m_bmMaps));
                codeBlock.set16BitInlineStats(codeSize, m_callFrameSizeInBytes, canInline, m_usesT2);
            }
        } else {
            if (m_charSize == CharSize::Char8)
                codeBlock.set8BitCode(FINALIZE_REGEXP_CODE(linkBuffer, Yarr8BitPtrTag, nullptr, "8-bit regular expression"), vmEntryPtr, WTF::move(m_bmMaps));
            else
                codeBlock.set16BitCode(FINALIZE_REGEXP_CODE(linkBuffer, Yarr16BitPtrTag, nullptr, "16-bit regular expression"), vmEntryPtr, WTF::move(m_bmMaps));
        }
        if (m_failureReason)
            codeBlock.setFallBackWithFailureReason(*m_failureReason);
    }

    void compileInline(YarrBoyerMooreData& boyerMooreData, unsigned reservedFrameSizeInBytes)
    {
        RELEASE_ASSERT(!m_pattern.m_containsBackreferences);
        RELEASE_ASSERT(m_callFrameSizeInBytes <= reservedFrameSizeInBytes);

        // We need to compile before generating code since we set flags based on compilation that
        // are used during generation.
        opCompileBody(m_pattern.m_body);

        RELEASE_ASSERT(!m_containsNestedSubpatterns);

        if (Options::dumpDisassembly() || Options::dumpRegExpDisassembly()) [[unlikely]]
            m_disassembler = makeUnique<YarrDisassembler>(this);

        if (m_disassembler)
            m_disassembler->setStartOfCode(m_jit.label());

        if (m_failureReason) {
            m_jit.move(MacroAssembler::TrustedImmPtr((void*)static_cast<size_t>(JSRegExpResult::JITCodeFailure)), m_regs.returnRegister);
            m_jit.move(MacroAssembler::TrustedImm32(0), m_regs.returnRegister2);
            return;
        }

        if (m_usesT2)
            ASSERT(m_regs.regT2 != MacroAssembler::InvalidGPRReg);

        MacroAssembler::Jump hasInput = checkInput();
        generateFailReturn();
        hasInput.link(&m_jit);

        skipToEndAnchoredStart();

        if (m_decodeSurrogatePairs)
            m_jit.getEffectiveAddress(MacroAssembler::BaseIndex(m_regs.input, m_regs.length, MacroAssembler::TimesTwo), m_regs.endOfStringAddress);

        emitClearAllCaptures();
        if (!m_pattern.m_body->m_hasFixedSize) {
            ASSERT(!m_pattern.hasEndAnchoredFixedSize());
            setMatchStart(m_regs.index);
        }

        if (m_pattern.m_saveInitialStartValue) {
            ASSERT(!m_pattern.hasEndAnchoredFixedSize());
            storeToFrame(m_regs.index, m_pattern.m_initialStartValueFrameLocation);
        }

        generate();
        if (m_disassembler)
            m_disassembler->setEndOfGenerate(m_jit.label());
        backtrack();
        if (m_disassembler)
            m_disassembler->setEndOfBacktrack(m_jit.label());

        RELEASE_ASSERT(m_abortExecution.empty());
        RELEASE_ASSERT(m_hitMatchLimit.empty());

        if (m_disassembler)
            m_disassembler->setEndOfCode(m_jit.label());

        m_inlinedFailedMatch.link(&m_jit);
        m_inlinedMatched.link(&m_jit);

        auto backtrackRecords = m_backtrackingState.backtrackRecords();
        if (!backtrackRecords.isEmpty()) {
            m_jit.addLinkTask([=] (LinkBuffer& linkBuffer) {
                BacktrackingState::linkBacktrackRecords(linkBuffer, backtrackRecords);
            });
        }

        boyerMooreData.saveMaps(WTF::move(m_bmMaps));
    }

    const char* variant() final
    {
        if (m_executionMode == ExecutionMode::MatchOnly) {
            if (m_charSize == CharSize::Char8)
                return "Match-only 8-bit regular expression";

            return "Match-only 16-bit regular expression";
        }

        if (m_charSize == CharSize::Char8)
            return "8-bit regular expression";

        return "16-bit regular expression";
    }

    unsigned opCount() final
    {
        return m_ops.size();
    }

    void dumpPatternString(PrintStream& out) final
    {
        m_pattern.dumpPatternString(out, m_patternString);
    }

    int dumpFor(PrintStream& out, unsigned opIndex) final
    {
        if (opIndex >= opCount())
            return 0;

        out.printf("%4d:", opIndex);

        YarrOp& op = m_ops[opIndex];
        PatternTerm* term = op.m_term;
        switch (op.m_op) {
        case YarrOpCode::Term: {
            out.print("Term ");
            switch (term->type) {
            case PatternTerm::Type::AssertionBOL:
                out.printf("Assert BOL checked-offset:(%u)", op.m_checkedOffset.value());
                break;

            case PatternTerm::Type::AssertionEOL:
                out.printf("Assert EOL checked-offset:(%u)", op.m_checkedOffset.value());
                break;

            case PatternTerm::Type::AssertionBOI:
                out.printf("Assert BOI checked-offset:(%u),with-line-terminator:(%u)", op.m_checkedOffset.value(), term->m_withOptionalLineTerminator);
                break;

            case PatternTerm::Type::AssertionEOI:
                out.printf("Assert EOI checked-offset:(%u),with-line-terminator:(%u)", op.m_checkedOffset.value(), term->m_withOptionalLineTerminator);
                break;

            case PatternTerm::Type::NumberedBackReference:
            case PatternTerm::Type::NamedBackReference:
                out.printf("%sBackReference pattern #%u checked-offset:(%u)", term->type == PatternTerm::Type::NumberedBackReference ? "Numbered" : "Named", term->backReferenceSubpatternId, op.m_checkedOffset.value());
                term->dumpQuantifier(out);
                break;

            case PatternTerm::Type::PatternCharacter:
                out.printf("PatternCharacter checked-offset:(%u) ", op.m_checkedOffset.value());
                dumpChar32(out, term->patternCharacter);
                if (op.m_term->ignoreCase())
                    out.print("ignore case ");

                term->dumpQuantifier(out);
                break;

            case PatternTerm::Type::CharacterClass:
                out.printf("PatternCharacterClass checked-offset:(%u) ", op.m_checkedOffset.value());
                if (term->invert())
                    out.print("not ");
                dumpCharacterClass(out, &m_pattern, term->characterClass);
                term->dumpQuantifier(out);
                break;

            case PatternTerm::Type::AssertionWordBoundary:
                out.printf("%sword boundary checked-offset:(%u)", term->invert() ? "non-" : "", op.m_checkedOffset.value());
                break;

            case PatternTerm::Type::DotStarEnclosure:
                out.printf(".* enclosure checked-offset:(%u)", op.m_checkedOffset.value());
                break;

            case PatternTerm::Type::NumberedForwardReference:
            case PatternTerm::Type::NamedForwardReference:
                out.printf("%sForwardReference checked-offset:(%u)", term->type == PatternTerm::Type::NumberedForwardReference ? "Numbered" : "Named", op.m_checkedOffset.value());
                break;

            case PatternTerm::Type::ParenthesesSubpattern:
            case PatternTerm::Type::ParentheticalAssertion:
                RELEASE_ASSERT_NOT_REACHED();
                break;
            }

            if (op.m_isDeadCode)
                out.print(" already handled");
            out.print("\n");
            return 0;
        }

        case YarrOpCode::BodyAlternativeBegin:
            out.printf("BodyAlternativeBegin minimum-size:(%u),checked-offset:(%u)\n", op.m_alternative->m_minimumSize, op.m_checkedOffset.value());
            return 0;

        case YarrOpCode::BodyAlternativeNext:
            out.printf("BodyAlternativeNext minimum-size:(%u),checked-offset:(%u)\n", op.m_alternative->m_minimumSize, op.m_checkedOffset.value());
            return 0;

        case YarrOpCode::BodyAlternativeEnd:
            out.printf("BodyAlternativeEnd checked-offset:(%u)\n", op.m_checkedOffset.value());
            return 0;

        case YarrOpCode::SimpleNestedAlternativeBegin:
            out.printf("SimpleNestedAlternativeBegin minimum-size:(%u),checked-offset:(%u)\n", op.m_alternative->m_minimumSize, op.m_checkedOffset.value());
            return 1;

        case YarrOpCode::StringListAlternativeBegin:
            out.printf("StringListAlternativeBegin minimum-size:(%u),checked-offset:(%u)\n", op.m_alternative->m_minimumSize, op.m_checkedOffset.value());
            return 1;

        case YarrOpCode::NestedAlternativeBegin:
            out.printf("NestedAlternativeBegin minimum-size:(%u),checked-offset:(%u)\n", op.m_alternative->m_minimumSize, op.m_checkedOffset.value());
            return 1;

        case YarrOpCode::SimpleNestedAlternativeNext:
            out.printf("SimpleNestedAlternativeNext minimum-size:(%u),checked-offset:(%u)\n", op.m_alternative->m_minimumSize, op.m_checkedOffset.value());
            return 0;

        case YarrOpCode::StringListAlternativeNext:
            out.printf("StringListAlternativeNext minimum-size:(%u),checked-offset:(%u)\n", op.m_alternative->m_minimumSize, op.m_checkedOffset.value());
            return 0;

        case YarrOpCode::NestedAlternativeNext:
            out.printf("NestedAlternativeNext minimum-size:(%u),checked-offset:(%u)\n", op.m_alternative->m_minimumSize, op.m_checkedOffset.value());
            return 0;

        case YarrOpCode::SimpleNestedAlternativeEnd:
            out.printf("SimpleNestedAlternativeEnd checked-offset:(%u) ", op.m_checkedOffset.value());
            term->dumpQuantifier(out);
            out.print("\n");
            return -1;

        case YarrOpCode::StringListAlternativeEnd:
            out.printf("StringListAlternativeEnd checked-offset:(%u) ", op.m_checkedOffset.value());
            term->dumpQuantifier(out);
            out.print("\n");
            return -1;

        case YarrOpCode::NestedAlternativeEnd:
            out.printf("NestedAlternativeEnd checked-offset:(%u) ", op.m_checkedOffset.value());
            term->dumpQuantifier(out);
            out.print("\n");
            return -1;

        case YarrOpCode::ParenthesesSubpatternOnceBegin:
            out.printf("ParenthesesSubpatternOnceBegin checked-offset:(%u) ", op.m_checkedOffset.value());
            if (term->capture())
                out.printf("capturing pattern #%u ", term->parentheses.subpatternId);
            else
                out.print("non-capturing ");
            term->dumpQuantifier(out);
            out.print("\n");
            return 0;

        case YarrOpCode::ParenthesesSubpatternOnceEnd:
            out.printf("ParenthesesSubpatternOnceEnd checked-offset:(%u) ", op.m_checkedOffset.value());
            if (term->capture())
                out.printf("capturing pattern #%u ", term->parentheses.subpatternId);
            else
                out.print("non-capturing ");
            term->dumpQuantifier(out);
            out.print("\n");
            return 0;

        case YarrOpCode::ParenthesesSubpatternTerminalBegin:
            out.printf("ParenthesesSubpatternTerminalBegin checked-offset:(%u) ", op.m_checkedOffset.value());
            if (term->capture())
                out.printf("capturing pattern #%u\n", term->parentheses.subpatternId);
            else
                out.print("non-capturing\n");
            return 0;

        case YarrOpCode::ParenthesesSubpatternTerminalEnd:
            out.printf("ParenthesesSubpatternTerminalEnd checked-offset:(%u) ", op.m_checkedOffset.value());
            if (term->capture())
                out.printf("capturing pattern #%u\n", term->parentheses.subpatternId);
            else
                out.print("non-capturing\n");
            return 0;

        case YarrOpCode::ParenthesesSubpatternFixedCountBegin:
            out.printf("ParenthesesSubpatternFixedCountBegin checked-offset:(%u) ", op.m_checkedOffset.value());
            if (term->capture())
                out.printf("capturing pattern #%u", term->parentheses.subpatternId);
            else
                out.print("non-capturing");
            term->dumpQuantifier(out);
            out.print("\n");
            return 0;

        case YarrOpCode::ParenthesesSubpatternFixedCountEnd:
            out.printf("ParenthesesSubpatternFixedCountEnd checked-offset:(%u) ", op.m_checkedOffset.value());
            if (term->capture())
                out.printf("capturing pattern #%u", term->parentheses.subpatternId);
            else
                out.print("non-capturing");
            term->dumpQuantifier(out);
            out.print("\n");
            return 0;

        case YarrOpCode::ParenthesesSubpatternBegin:
            out.printf("ParenthesesSubpatternBegin checked-offset:(%u) ", op.m_checkedOffset.value());
            if (term->capture())
                out.printf("capturing pattern #%u", term->parentheses.subpatternId);
            else
                out.print("non-capturing");
            term->dumpQuantifier(out);
            out.print("\n");
            return 0;

        case YarrOpCode::ParenthesesSubpatternEnd:
            out.printf("ParenthesesSubpatternEnd checked-offset:(%u) ", op.m_checkedOffset.value());
            if (term->capture())
                out.printf("capturing pattern #%u", term->parentheses.subpatternId);
            else
                out.print("non-capturing");
            term->dumpQuantifier(out);
            out.print("\n");
            return 0;

        case YarrOpCode::ParentheticalAssertionBegin:
            out.printf("ParentheticalAssertionBegin%s checked-offset:(%u)\n", term->invert() ? " inverted" : "", op.m_checkedOffset.value());
            return 0;

        case YarrOpCode::ParentheticalAssertionEnd:
            out.printf("ParentheticalAssertionEnd%s checked-offset:(%u)\n", term->invert() ? " inverted" : "", op.m_checkedOffset.value());
            return 0;

        case YarrOpCode::MatchFailed:
            out.printf("MatchFailed checked-offset:(%u)\n", op.m_checkedOffset.value());
            return 0;
        }

        return 0;
    }

    NODELETE bool mayCall() const
    {
        return m_decodeSurrogatePairs || m_decode16BitForBackreferencesWithCalls;
    }

    void defineReentryLabel(YarrOp& op)
    {
        op.m_reentry = m_jit.label();
        if (Options::traceRegExpJITExecution()) [[unlikely]] {
            GPRReg indexReg = m_regs.index;
            auto opcode = op.m_op;
            auto index = op.m_index;
            m_jit.probeDebug([=](Probe::Context& ctx) {
                int32_t indexValue = static_cast<int32_t>(ctx.gpr(indexReg));
                dataLogLn("RegExpJIT [", index, "] ", opcode, " index=", indexValue);
            });
        }
    }

    template<typename... Args>
    void appendOp(Args&&... args)
    {
        unsigned index = m_ops.size();
        m_ops.constructAndAppend(std::forward<Args>(args)...);
        m_ops.last().m_index = index;
        m_ops.last().m_direction = m_direction;
    }

private:
    CCallHelpers& m_jit;
    VM* m_vm;
    YarrCodeBlock* const m_codeBlock;
    YarrBoyerMooreData* const m_boyerMooreData;
    const YarrJITRegs& m_regs;

    StackCheck* m_compilationThreadStackChecker { nullptr };
    YarrPattern& m_pattern;
    const StringView m_patternString;

    const CharSize m_charSize;
    const ExecutionMode m_executionMode;

    // Used to detect regular expression constructs that are not currently
    // supported in the JIT; fall back to the interpreter when this is detected.
    std::optional<JITFailureReason> m_failureReason;

    const bool m_decodeSurrogatePairs : 1;
    const bool m_unicodeIgnoreCase : 1;
    const bool m_decode16BitForBackreferencesWithCalls : 1;

    bool m_usesSIMD : 1 { false };
    bool m_usesT2 : 1 { false };
    // True when MatchOnly mode needs internal subpattern output storage for backreferences
    bool m_needsInternalSubpatternOutput : 1 { false };
    unsigned m_callFrameSizeInBytes;
    // Frame offset (in slots) for internal subpattern output storage
    unsigned m_internalSubpatternOutputOffsetInFrame { 0 };
    bool m_containsNestedSubpatterns { false };
    ParenContextSizes m_parenContextSizes;
#if ENABLE(YARR_JIT_UNICODE_CAN_INCREMENT_INDEX_FOR_NON_BMP)
    bool m_useFirstNonBMPCharacterOptimization { false };
#endif
    RegisterAtOffsetList m_calleeSaves;
    MacroAssembler::JumpList m_abortExecution;
    MacroAssembler::JumpList m_hitMatchLimit;
    MacroAssembler::JumpList m_inlinedMatched;
    MacroAssembler::JumpList m_inlinedFailedMatch;
    MacroAssembler::JumpList m_stringListLengthMismatches;
    MacroAssembler::JumpList m_stringListGroupFailures;

    MatchDirection m_direction { Forward };

    // The regular expression expressed as a linear sequence of operations.
    Vector<YarrOp, 128> m_ops;
    Vector<UniqueRef<BoyerMooreInfo>, 4> m_bmInfos;
    Vector<UniqueRef<BoyerMooreBitmap::Map>> m_bmMaps;
    Vector<UniqueRef<MaskedAlternativeInfo>, 2> m_maskedAltInfos; // For multi-pattern SIMD search
    SegmentedVector<BodyAlternativeDispatchInfo, 16> m_bodyAltDispatchInfos;
    SegmentedVector<CharacterClass, 16> m_bodyAltDispatchCharacterClasses;
    SegmentedVector<WTF::BitSet<256>, 8> m_firstCharacterBitmaps;

    // This class records state whilst generating the backtracking path of code.
    BacktrackingState m_backtrackingState;

    std::unique_ptr<YarrDisassembler> m_disassembler;

    std::optional<StringView> m_sampleString;
    SubjectSampler m_sampler;
};

static MacroAssemblerCodeRef<JITThunkPtrTag> tryReadUnicodeCharSlowThunkGenerator(VM&)
{
    CCallHelpers jit(nullptr);

    jit.tagReturnAddress();
    tryReadUnicodeCharSlowImpl(jit);
    jit.ret();

    LinkBuffer patchBuffer(jit, GLOBAL_THUNK_ID, LinkBuffer::Profile::Thunk);

    return FINALIZE_THUNK(patchBuffer, JITThunkPtrTag, "Yarr tryReadUnicodeChar"_s, "YARR tryReadUnicodeChar thunk");
}

template<auto operation>
static MacroAssemblerCodeRef<JITThunkPtrTag> generateAreCanonicallyEquivalentThunk(ASCIILiteral name, const char* description)
{
    CCallHelpers jit(nullptr);

    unsigned pushCount = 0;

#if CPU(ARM64)
    constexpr unsigned registersToSave = 16;

    auto pushCallerSavePair = [&]() {
        jit.pushPair(GPRInfo::toRegister(pushCount), GPRInfo::toRegister(pushCount + 1));
        pushCount += 2;
    };

    auto popCallerSavePair = [&]() {
        pushCount -= 2;
        jit.popPair(GPRInfo::toRegister(pushCount), GPRInfo::toRegister(pushCount + 1));
    };
#elif CPU(X86_64)
    constexpr unsigned registersToSave = 7;

    constexpr GPRReg callerSaves[registersToSave] = {
        // We don't save RAX since the return value ends up there.
        X86Registers::ecx,
        X86Registers::edx,
        X86Registers::esi,
        X86Registers::edi,
        X86Registers::r8,
        X86Registers::r9,
        X86Registers::r10
    };

    auto pushCallerSave = [&]() {
        jit.push(callerSaves[pushCount]);
        pushCount++;
    };

    auto popCallerSave = [&]() {
        pushCount--;
        jit.pop(callerSaves[pushCount]);
    };
#endif

    jit.emitFunctionPrologue();

#if CPU(ARM64)
    while (pushCount < registersToSave)
        pushCallerSavePair();
#elif CPU(X86_64)
    while (pushCount < registersToSave)
        pushCallerSave();
#endif

    jit.setupArguments<std::remove_pointer_t<decltype(operation)>>(areCanonicallyEquivalentCharArgReg, areCanonicallyEquivalentPattCharArgReg);
    jit.callOperation<OperationPtrTag>(operation);

#if CPU(ARM64)
    // Convert 8-bit bool result into 32 bit value and save in IP0 while restoring callee saves.
    jit.zeroExtend8To32(GPRInfo::returnValueGPR, ARM64Registers::ip0);

    while (pushCount)
        popCallerSavePair();

    jit.move(ARM64Registers::ip0, areCanonicallyEquivalentCharArgReg);
#elif CPU(X86_64)
    // Convert 8-bit bool result into 32 bit value.
    jit.zeroExtend8To32(GPRInfo::returnValueGPR, GPRInfo::returnValueGPR);

    while (pushCount)
        popCallerSave();
#endif

    ASSERT(!pushCount);

    jit.emitFunctionEpilogue();
    jit.ret();

    LinkBuffer patchBuffer(jit, GLOBAL_THUNK_ID, LinkBuffer::Profile::Thunk);

    return FINALIZE_THUNK(patchBuffer, JITThunkPtrTag, name, "%s", description);
}

static MacroAssemblerCodeRef<JITThunkPtrTag> areUCS2CanonicallyEquivalentThunkGenerator(VM&)
{
    return generateAreCanonicallyEquivalentThunk<operationAreUCS2CanonicallyEquivalent>("Yarr areUCS2CanonicallyEquivalent"_s, "YARR areUCS2CanonicallyEquivalent call");
}

static MacroAssemblerCodeRef<JITThunkPtrTag> areUnicodeCanonicallyEquivalentThunkGenerator(VM&)
{
    return generateAreCanonicallyEquivalentThunk<operationAreUnicodeCanonicallyEquivalent>("Yarr areUnicodeCanonicallyEquivalent"_s, "YARR areUnicodeCanonicallyEquivalent call");
}

JSC_DEFINE_NOEXCEPT_JIT_OPERATION(operationAreUCS2CanonicallyEquivalent, bool, (char16_t a, char16_t b))
{
    return areUCS2CanonicallyEquivalent(a, b);
}

JSC_DEFINE_NOEXCEPT_JIT_OPERATION(operationAreUnicodeCanonicallyEquivalent, bool, (char32_t a, char32_t b))
{
    return areUnicodeCanonicallyEquivalent(a, b);
}

static void dumpCompileFailure(JITFailureReason failure)
{
    switch (failure) {
    case JITFailureReason::Lookbehind:
        dataLog("Can't JIT a pattern containing this kind of lookbehind\n");
        break;
    case JITFailureReason::ParenthesisNestedTooDeep:
        dataLog("Can't JIT pattern due to parentheses nested too deeply\n");
        break;
    case JITFailureReason::ExecutableMemoryAllocationFailure:
        dataLog("Can't JIT because of failure of allocation of executable memory\n");
        break;
    case JITFailureReason::OffsetTooLarge:
        dataLog("Can't JIT because pattern exceeds string length limits\n");
        break;
    }
}

void jitCompile(YarrPattern& pattern, StringView patternString, CharSize charSize, std::optional<StringView> sampleString, VM* vm, YarrCodeBlock& codeBlock, ExecutionMode mode)
{
    CCallHelpers masm;

    ASSERT(mode == ExecutionMode::MatchOnly || mode == ExecutionMode::IncludeSubpatterns);

    YarrJITDefaultRegisters jitRegisters;
    YarrGenerator<YarrJITDefaultRegisters>(masm, vm, &codeBlock, jitRegisters, pattern, patternString, charSize, mode, sampleString).compile(codeBlock);

    if (auto failureReason = codeBlock.failureReason()) {
        if (Options::dumpCompiledRegExpPatterns()) [[unlikely]] {
            pattern.dumpPatternString(WTF::dataFile(), patternString);
            dataLog(" : ");
            dumpCompileFailure(*failureReason);
        }
    }
}

void jitCompileInlinedTest(StackCheck* m_compilationThreadStackChecker, StringView patternString, OptionSet<Yarr::Flags> flags, CharSize charSize, VM* vm, YarrBoyerMooreData& boyerMooreData, CCallHelpers& jit, YarrJITRegisters& jitRegisters, unsigned reservedFrameSizeInBytes)
{
    Yarr::ErrorCode errorCode;
    Yarr::YarrPattern pattern(patternString, flags, errorCode, ExecutionMode::InlineTest);

    if (errorCode != Yarr::ErrorCode::NoError) {
        // This path cannot clobber jitRegisters.regT1 as it is needed for the slow path we'll end up in.
        jit.move(MacroAssembler::TrustedImmPtr((void*)static_cast<size_t>(JSRegExpResult::JITCodeFailure)), jitRegisters.returnRegister);
        return;
    }

    jitRegisters.validate();

    YarrGenerator<YarrJITRegisters> yarrGenerator(jit, vm, &boyerMooreData, jitRegisters, pattern, patternString, charSize, ExecutionMode::InlineTest);
    yarrGenerator.setStackChecker(m_compilationThreadStackChecker);
    yarrGenerator.compileInline(boyerMooreData, reservedFrameSizeInBytes);
}

void emitCallMatchOnly8BitCode(CCallHelpers& jit, VM& vm)
{
    GPRReg regExpGPR = GPRInfo::nonPreservedNonArgumentGPR0;
    GPRReg codeGPR = GPRInfo::nonPreservedNonArgumentGPR1;
    GPRReg stackLimitGPR = regExpGPR;

    jit.storePtr(GPRInfo::callFrameRegister, &vm.topCallFrame);
    jit.storePtr(regExpGPR, &vm.m_executingRegExp);
    jit.loadPtr(vm.addressOfSoftStackLimit(), stackLimitGPR);
    jit.storePtr(stackLimitGPR, CCallHelpers::Address(CCallHelpers::stackPointerRegister, MatchingContextHolder::offsetOfStackLimit()));
    jit.move(CCallHelpers::stackPointerRegister, GPRInfo::argumentGPR4);
    jit.move(CCallHelpers::TrustedImmPtr(nullptr), GPRInfo::argumentGPR3);
    jit.call(codeGPR, YarrMatchOnly8BitPtrTag);
    jit.store64(CCallHelpers::TrustedImm64(0), &vm.m_executingRegExp);
}

void YarrCodeBlock::dumpSimpleName(PrintStream& out) const
{
    if (m_regExp)
        RegExp::dumpToStream(m_regExp, out);
    else
        out.print("unspecified");
}

}

#endif

WTF_ALLOW_UNSAFE_BUFFER_USAGE_END
