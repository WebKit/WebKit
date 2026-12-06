/*
 * Copyright (C) 2012-2017 Apple Inc. All rights reserved.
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

#include <array>
#include <atomic>
#include <numbers>
#include <wtf/Threading.h>
#include <wtf/Vector.h>
#include <wtf/text/AtomString.h>
#include <wtf/text/AtomStrings.h>

namespace TestWebKitAPI {

TEST(WTF, AtomStringCreationFromLiteral)
{
    AtomString stringWithTemplate("Template Literal"_s);
    ASSERT_EQ(strlen("Template Literal"), stringWithTemplate.length());
    ASSERT_TRUE(stringWithTemplate == "Template Literal"_s);
    ASSERT_TRUE(stringWithTemplate.string().is8Bit());

    ASCIILiteral literal("Source literal");
    AtomString stringFromLiteral(literal);
    ASSERT_EQ(strlen("Source literal"), stringFromLiteral.length());
    ASSERT_TRUE(stringFromLiteral == "Source literal"_s);
    ASSERT_TRUE(stringFromLiteral.string().is8Bit());
    ASSERT_TRUE(std::bit_cast<uintptr_t>(stringFromLiteral.impl()->span8().data()) == std::bit_cast<uintptr_t>(literal.span().data()));
}

TEST(WTF, AtomStringCreationFromLiteralUniqueness)
{
    AtomString string1("Template Literal"_s);
    AtomString string2("Template Literal"_s);
    ASSERT_EQ(string1.impl(), string2.impl());

    AtomString string3("Template Literal"_s);
    ASSERT_EQ(string1.impl(), string3.impl());
}

TEST(WTF, AtomStringExistingHash)
{
    AtomString string1("Template Literal"_s);
    ASSERT_EQ(string1.existingHash(), string1.impl()->existingHash());
    AtomString string2;
    ASSERT_EQ(string2.existingHash(), 0u);
}

static inline UTF8CString testAtomStringNumber(double number)
{
    return makeUTF8CString(AtomString::number(number).string());
}

TEST(WTF, AtomStringCreationFromNullASCIILiteral)
{
    AtomString stringFromNull { ASCIILiteral() };
    ASSERT_TRUE(stringFromNull.isNull());
    ASSERT_TRUE(stringFromNull.isEmpty());

    AtomString stringFromEmpty(""_s);
    ASSERT_FALSE(stringFromEmpty.isNull());
    ASSERT_TRUE(stringFromEmpty.isEmpty());
}

TEST(WTF, AtomStringCreationFromUTF8)
{
    EXPECT_TRUE(AtomString { std::span<const char8_t> { } }.isNull());
    EXPECT_TRUE(AtomString::fromUTF8(static_cast<const char*>(nullptr)).isNull());

    AtomString empty { u8""_span };
    EXPECT_FALSE(empty.isNull());
    EXPECT_EQ(emptyAtom().impl(), empty.impl());

    AtomString ascii { u8"abc"_span };
    EXPECT_EQ(AtomString { "abc"_s }.impl(), ascii.impl());
    EXPECT_TRUE(ascii.is8Bit());

    AtomString nonASCII { u8"é一\U0001F600"_span };
    EXPECT_EQ(AtomString { String { u8"é一\U0001F600"_span } }.impl(), nonASCII.impl());
    EXPECT_EQ(AtomString::fromUTF8("\xC3\xA9\xE4\xB8\x80\xF0\x9F\x98\x80"), nonASCII);

    EXPECT_TRUE(AtomString { u8"a\xFF"_span }.isNull());
    EXPECT_TRUE(AtomString::fromUTF8("\xED\xA0\x80").isNull());
}

TEST(WTF, AtomStringNumberDouble)
{
    using Limits = std::numeric_limits<double>;

    EXPECT_EQ("Infinity"_s, testAtomStringNumber(Limits::infinity()));
    EXPECT_EQ("-Infinity"_s, testAtomStringNumber(-Limits::infinity()));

    EXPECT_EQ("NaN"_s, testAtomStringNumber(-Limits::quiet_NaN()));

    EXPECT_EQ("0"_s, testAtomStringNumber(0));
    EXPECT_EQ("0"_s, testAtomStringNumber(-0));

    EXPECT_EQ("2.2250738585072014e-308"_s, testAtomStringNumber(Limits::min()));
    EXPECT_EQ("-1.7976931348623157e+308"_s, testAtomStringNumber(Limits::lowest()));
    EXPECT_EQ("1.7976931348623157e+308"_s, testAtomStringNumber(Limits::max()));

    EXPECT_EQ("3.141592653589793"_s, testAtomStringNumber(std::numbers::pi));
    EXPECT_EQ("3.1415927410125732"_s, testAtomStringNumber(std::numbers::pi_v<float>));
    EXPECT_EQ("1.5707963267948966"_s, testAtomStringNumber(piOverTwoDouble));
    EXPECT_EQ("1.5707963705062866"_s, testAtomStringNumber(piOverTwoFloat));
    EXPECT_EQ("0.7853981633974483"_s, testAtomStringNumber(piOverFourDouble));
    EXPECT_EQ("0.7853981852531433"_s, testAtomStringNumber(piOverFourFloat));

    EXPECT_EQ("2.718281828459045"_s, testAtomStringNumber(2.71828182845904523536028747135266249775724709369995));

    EXPECT_EQ("299792458"_s, testAtomStringNumber(299792458));

    EXPECT_EQ("1.618033988749895"_s, testAtomStringNumber(1.6180339887498948482));

    EXPECT_EQ("1000"_s, testAtomStringNumber(1e3));
    EXPECT_EQ("10000000000"_s, testAtomStringNumber(1e10));
    EXPECT_EQ("100000000000000000000"_s, testAtomStringNumber(1e20));
    EXPECT_EQ("1e+21"_s, testAtomStringNumber(1e21));
    EXPECT_EQ("1e+30"_s, testAtomStringNumber(1e30));

    EXPECT_EQ("1100"_s, testAtomStringNumber(1.1e3));
    EXPECT_EQ("11000000000"_s, testAtomStringNumber(1.1e10));
    EXPECT_EQ("110000000000000000000"_s, testAtomStringNumber(1.1e20));
    EXPECT_EQ("1.1e+21"_s, testAtomStringNumber(1.1e21));
    EXPECT_EQ("1.1e+30"_s, testAtomStringNumber(1.1e30));
}

static String string16(std::initializer_list<char16_t> characters)
{
    return String { std::span { characters.begin(), characters.size() } };
}

static String replace(const String& string)
{
    return replaceUnpairedSurrogatesWithReplacementCharacter(String { string });
}

TEST(WTF, ReplaceUnpairedSurrogatesWithReplacementCharacter)
{
    EXPECT_TRUE(replace(String { }).isNull());

    String latin1 = "abc"_s;
    EXPECT_EQ(latin1.impl(), replace(latin1).impl());

    String wellFormed = string16({ 'a', 0x4E00, 0xD83D, 0xDE00, 'b' });
    EXPECT_EQ(wellFormed.impl(), replace(wellFormed).impl());

    EXPECT_EQ(string16({ 'a', 0xFFFD }), replace(string16({ 'a', 0xD800 })));
    EXPECT_EQ(string16({ 0xFFFD, 'a' }), replace(string16({ 0xDC00, 'a' })));
    EXPECT_EQ(string16({ 0xFFFD, 0xFFFD }), replace(string16({ 0xDC00, 0xD800 })));
    EXPECT_EQ(string16({ 0xFFFD, 0xD800, 0xDC00 }), replace(string16({ 0xD800, 0xD800, 0xDC00 })));

    Vector<char16_t> longString(FillWith { }, 100, char16_t('a'));
    longString[0] = 0x4E00;
    longString[70] = 0xDBFF;
    auto expected = longString;
    expected[70] = 0xFFFD;
    EXPECT_EQ(String { expected.span() }, replace(String { longString.span() }));
}

TEST(WTF, ReplaceUnpairedSurrogatesWithReplacementCharacterAtomString)
{
    AtomString wellFormed { string16({ 'a', 0xD83D, 0xDE00 }) };
    EXPECT_EQ(wellFormed.impl(), replaceUnpairedSurrogatesWithReplacementCharacter(AtomString { wellFormed }).impl());

    auto replaced = replaceUnpairedSurrogatesWithReplacementCharacter(AtomString { string16({ 'a', 0xD800 }) });
    EXPECT_TRUE(replaced.impl()->isAtom());
    EXPECT_EQ(AtomString { string16({ 'a', 0xFFFD }) }, replaced);
}

static Vector<char16_t> utf16Characters(ASCIILiteral literal)
{
    Vector<char16_t> characters;
    for (auto character : literal.span8())
        characters.append(character);
    return characters;
}

TEST(WTF, AtomStringIsSameObjectOnAllThreads)
{
    constexpr auto characters = "AtomStringIsSameObjectOnAllThreads"_s;
    AtomString mainThreadAtom { characters.span8() };

    RefPtr<AtomStringImpl> otherThreadAtom;
    RefPtr<AtomStringImpl> otherThreadLookUp;
    Thread::create("AtomStringIsSameObjectOnAllThreads"_s, [&] {
        otherThreadAtom = AtomString { String { characters.span8() } }.releaseImpl();
        otherThreadLookUp = AtomStringImpl::lookUp(characters.span8());
    })->waitForCompletion();

    EXPECT_EQ(otherThreadAtom.get(), mainThreadAtom.impl());
    EXPECT_EQ(otherThreadLookUp.get(), mainThreadAtom.impl());
}

TEST(WTF, AtomStringDestroyedOnAnotherThread)
{
    constexpr auto characters = "AtomStringDestroyedOnAnotherThread"_s;
    AtomString atom { characters.span8() };
    EXPECT_EQ(AtomStringImpl::lookUp(characters.span8()).get(), atom.impl());

    // Dropping the only reference on another thread removes the atom from the table there.
    Thread::create("AtomStringDestroyedOnAnotherThread"_s, [atom = WTF::move(atom)] mutable {
        atom = nullAtom();
    })->waitForCompletion();
    EXPECT_FALSE(AtomStringImpl::lookUp(characters.span8()));

    AtomString newAtom { characters.span8() };
    EXPECT_EQ(AtomStringImpl::lookUp(characters.span8()).get(), newAtom.impl());
}

TEST(WTF, AtomStringConcurrentAddAndRemove)
{
    // Every thread keeps creating and dropping the same few atoms, so a thread often finds an atom in the table just as
    // another thread drops its last reference, and has to replace it.
    static constexpr std::array literals { "AtomStringConcurrent0"_s, "AtomStringConcurrent1"_s, "AtomStringConcurrent2"_s, "AtomStringConcurrent3"_s };
    constexpr unsigned threadCount = 8;
    constexpr unsigned iterationCount = 5000;

    std::atomic<unsigned> failureCount { 0 };
    Vector<Ref<Thread>> threads(ReserveCapacityTag { }, threadCount);
    for (unsigned i = 0; i < threadCount; ++i) {
        threads.append(Thread::create("AtomStringConcurrentAddAndRemove"_s, [&failureCount, i] {
            for (unsigned j = 0; j < iterationCount; ++j) {
                auto literal = literals[(i + j) % literals.size()];
                auto characters16 = utf16Characters(literal);

                // Vary which way into the table comes first, so that each of them sometimes adds the atom.
                AtomString atom;
                switch (j % 3) {
                case 0:
                    atom = AtomString { literal.span8() };
                    break;
                case 1:
                    atom = AtomString { String { literal.span8() } };
                    break;
                default: {
                    String string { literal.span8() };
                    atom = AtomString { string };
                    break;
                }
                }

                // While a reference is held, every way into the table finds the same atom.
                String string { literal.span8() };
                AtomString fromString { string };
                AtomString fromMovedString { String { literal.span8() } };
                AtomString from8BitCharacters { literal.span8() };
                AtomString from16BitCharacters { characters16.span() };
                if (fromString.impl() != atom.impl() || fromMovedString.impl() != atom.impl() || from8BitCharacters.impl() != atom.impl() || from16BitCharacters.impl() != atom.impl())
                    ++failureCount;

                RefPtr lookedUp8Bit = AtomStringImpl::lookUp(literal.span8());
                RefPtr lookedUp16Bit = AtomStringImpl::lookUp(characters16.span());
                RefPtr lookedUpString = AtomStringImpl::lookUp(String { literal.span8() }.impl());
                if (lookedUp8Bit != atom.impl() || lookedUp16Bit != atom.impl() || lookedUpString != atom.impl())
                    ++failureCount;
            }
        }));
    }
    for (auto& thread : threads)
        thread->waitForCompletion();

    EXPECT_EQ(failureCount.load(), 0u);

    // Every reference was dropped, so none of these atoms may be left in the table.
    for (auto literal : literals)
        EXPECT_FALSE(AtomStringImpl::lookUp(literal.span8()));
}

TEST(WTF, StaticAtomStringsAreTableAtoms)
{
    for (auto& entry : WTF::AtomStrings::data.atoms) {
        auto& staticImpl = static_cast<StringImpl&>(*entry.m_pointer);
        EXPECT_TRUE(staticImpl.isAtom());
        EXPECT_TRUE(staticImpl.isStatic());
        EXPECT_TRUE(staticImpl.is8Bit());

        Vector<Latin1Character> characters(staticImpl.span8());
        String copy { characters.span() };
        EXPECT_FALSE(copy.impl()->isStatic());
        AtomString atom { copy };
        EXPECT_EQ(atom.impl(), &staticImpl);
        EXPECT_EQ(AtomStringImpl::lookUp(characters.span()).get(), &staticImpl);
    }
}

TEST(WTF, OtherStaticAtomResolvesToRegisteredStaticAtom)
{
    static constexpr StringImpl::StaticStringImpl otherLengthData("length", StringImpl::StringAtom);
    EXPECT_EQ(AtomString(otherLengthData).impl(), WTF::AtomStrings::lengthAtom().impl());
    EXPECT_NE(static_cast<const StringImpl*>(WTF::AtomStrings::lengthAtom().impl()), &static_cast<const StringImpl&>(otherLengthData));
}

TEST(WTF, StaticAtomStringAccessors)
{
    EXPECT_EQ(WTF::AtomStrings::lengthAtom(), "length"_s);
    EXPECT_EQ(WTF::AtomStrings::thisAtom(), "this"_s);
    EXPECT_EQ(WTF::AtomStrings::nullKeywordAtom(), "null"_s);
    EXPECT_FALSE(WTF::AtomStrings::nullKeywordAtom().isNull());
    EXPECT_EQ(WTF::AtomStrings::underscoreProtoAtom(), "__proto__"_s);
    EXPECT_EQ(WTF::AtomStrings::dollarAtom().impl(), WTF::AtomStrings::singleCharacterAtom('$').impl());
    EXPECT_EQ(AtomString("length"_s).impl(), WTF::AtomStrings::lengthAtom().impl());

    for (unsigned character = 0; character < WTF::AtomStrings::singleCharacterCount; ++character) {
        auto& atom = WTF::AtomStrings::singleCharacterAtom(character);
        EXPECT_EQ(atom.length(), 1u);
        EXPECT_EQ(atom[0], character);
        std::array<Latin1Character, 1> buffer { static_cast<Latin1Character>(character) };
        EXPECT_EQ(atom.existingHash(), StringHasher::computeHashAndMaskTop8Bits(std::span<const Latin1Character> { buffer }));
    }
}

} // namespace TestWebKitAPI
