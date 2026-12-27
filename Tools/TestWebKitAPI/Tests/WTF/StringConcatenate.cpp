/*
 * Copyright (C) 2017-2020 Apple Inc. All rights reserved.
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

#include "MoveOnly.h"
#include "Helpers/Test.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <unicode/uvernum.h>
#include <wtf/HexNumber.h>
#include <wtf/Int128.h>
#include <wtf/StringPrintStream.h>
#include <wtf/text/IntegerToStringConversion.h>
#include <wtf/text/MakeString.h>

namespace TestWebKitAPI {

enum class BoolEnum : bool {
    A,
    B
};

enum class SignedEnum : int8_t {
    A = -1,
    B = 0,
    C = 1
};

enum class UnsignedEnum : uint8_t {
    A,
    B,
    C
};

static int arr[2];
struct S {
    char c;
    int i;
};

TEST(WTF, StringConcatenate)
{
    EXPECT_EQ("hello world"_s, makeString("hello"_s, " "_s, "world"_s));
}

TEST(WTF, StringConcatenate_Int)
{
    EXPECT_EQ(5u, WTF::lengthOfIntegerAsString(17890));
    EXPECT_EQ("hello 17890 world"_s, makeString("hello "_s, 17890 , " world"_s));
    EXPECT_EQ("hello 17890 world"_s, makeString("hello "_s, 17890l , " world"_s));
    EXPECT_EQ("hello 17890 world"_s, makeString("hello "_s, 17890ll , " world"_s));
    EXPECT_EQ("hello 17890 world"_s, makeString("hello "_s, static_cast<int64_t>(17890) , " world"_s));
    EXPECT_EQ("hello 17890 world"_s, makeString("hello "_s, static_cast<int64_t>(17890) , " world"_s));

    EXPECT_EQ(6u, WTF::lengthOfIntegerAsString(-17890));
    EXPECT_EQ("hello -17890 world"_s, makeString("hello "_s, -17890 , " world"_s));
    EXPECT_EQ("hello -17890 world"_s, makeString("hello "_s, -17890l , " world"_s));
    EXPECT_EQ("hello -17890 world"_s, makeString("hello "_s, -17890ll , " world"_s));
    EXPECT_EQ("hello -17890 world"_s, makeString("hello "_s, static_cast<int64_t>(-17890) , " world"_s));
    EXPECT_EQ("hello -17890 world"_s, makeString("hello "_s, static_cast<int64_t>(-17890) , " world"_s));

    EXPECT_EQ(1u, WTF::lengthOfIntegerAsString(0));
    EXPECT_EQ("hello 0 world"_s, makeString("hello "_s, 0 , " world"_s));

    EXPECT_EQ("hello 42 world"_s, makeString("hello "_s, static_cast<signed char>(42) , " world"_s));
    EXPECT_EQ("hello 42 world"_s, makeString("hello "_s, static_cast<short>(42) , " world"_s));
    EXPECT_EQ("hello 1 world"_s, makeString("hello "_s, &arr[1] - &arr[0] , " world"_s));
}

TEST(WTF, StringConcatenate_Unsigned)
{
    EXPECT_EQ(5u, WTF::lengthOfIntegerAsString(17890u));
    EXPECT_EQ("hello 17890 world"_s, makeString("hello "_s, 17890u , " world"_s));
    EXPECT_EQ("hello 17890 world"_s, makeString("hello "_s, 17890ul , " world"_s));
    EXPECT_EQ("hello 17890 world"_s, makeString("hello "_s, 17890ull , " world"_s));
    EXPECT_EQ("hello 17890 world"_s, makeString("hello "_s, static_cast<uint64_t>(17890) , " world"_s));
    EXPECT_EQ("hello 17890 world"_s, makeString("hello "_s, static_cast<uint64_t>(17890) , " world"_s));

    EXPECT_EQ(1u, WTF::lengthOfIntegerAsString(0u));
    EXPECT_EQ("hello 0 world"_s, makeString("hello "_s, 0u , " world"_s));

    EXPECT_EQ("hello 42 world"_s, makeString("hello "_s, static_cast<unsigned char>(42) , " world"_s));
    EXPECT_EQ("hello 42 world"_s, makeString("hello "_s, static_cast<unsigned short>(42) , " world"_s));
    EXPECT_EQ("hello 4 world"_s, makeString("hello "_s, sizeof(int) , " world"_s)); // size_t
    EXPECT_EQ("hello 4 world"_s, makeString("hello "_s, offsetof(S, i) , " world"_s)); // size_t
    EXPECT_EQ("hello 3235839742 world"_s, makeString("hello "_s, static_cast<size_t>(0xc0defefe), " world"_s));
}

template<typename IntegerType>
static void testIntegerAsStringAtPowersOf10()
{
    auto check = [](IntegerType value) {
        auto expected = std::to_string(value);
        EXPECT_EQ(expected.size(), WTF::lengthOfIntegerAsString(value));

        std::array<Latin1Character, 21> latin1 { };
        size_t latin1Length = WTF::writeIntegerToBuffer(value, std::span { latin1 }.first(expected.size()));
        EXPECT_EQ(expected.size(), latin1Length);
        EXPECT_EQ(String::fromLatin1(expected.c_str()), String(std::span { latin1 }.first(latin1Length)));

        std::array<char16_t, 21> utf16 { };
        size_t utf16Length = WTF::writeIntegerToBuffer(value, std::span { utf16 }.first(expected.size()));
        EXPECT_EQ(expected.size(), utf16Length);
        EXPECT_EQ(String::fromLatin1(expected.c_str()), String(std::span { utf16 }.first(utf16Length)));

        EXPECT_EQ(String::fromLatin1(expected.c_str()), makeString(value));
        EXPECT_EQ(String::fromLatin1(expected.c_str()), String::number(value));
    };
    check(std::numeric_limits<IntegerType>::min());
    check(std::numeric_limits<IntegerType>::max());
    for (uint64_t power = 1; ; power *= 10) {
        for (uint64_t value : { power - 1, power, power + 1 }) {
            if (value > static_cast<uint64_t>(std::numeric_limits<IntegerType>::max()))
                continue;
            check(static_cast<IntegerType>(value));
            if constexpr (std::is_signed_v<IntegerType>)
                check(-static_cast<IntegerType>(value));
        }
        if (power > std::numeric_limits<uint64_t>::max() / 10)
            break;
    }
}

TEST(WTF, StringConcatenate_IntegerAsString)
{
    testIntegerAsStringAtPowersOf10<int8_t>();
    testIntegerAsStringAtPowersOf10<uint8_t>();
    testIntegerAsStringAtPowersOf10<int16_t>();
    testIntegerAsStringAtPowersOf10<uint16_t>();
    testIntegerAsStringAtPowersOf10<int32_t>();
    testIntegerAsStringAtPowersOf10<uint32_t>();
    testIntegerAsStringAtPowersOf10<int64_t>();
    testIntegerAsStringAtPowersOf10<uint64_t>();
}

template<typename UInt128Type>
static void testUInt128AsString()
{
    auto toString = [](UInt128Type value) {
        return String(numberToStringUnsigned<Vector<Latin1Character, 50>>(value).span());
    };
    auto expect = [](const std::string& expected) {
        return String::fromLatin1(expected.c_str());
    };

    EXPECT_EQ("0"_s, toString(0));
    EXPECT_EQ("9"_s, toString(9));
    EXPECT_EQ("10"_s, toString(10));
    EXPECT_EQ("18446744073709551615"_s, toString(std::numeric_limits<uint64_t>::max()));
    EXPECT_EQ("18446744073709551616"_s, toString(static_cast<UInt128Type>(std::numeric_limits<uint64_t>::max()) + 1));
    EXPECT_EQ("340282366920938463463374607431768211455"_s, toString(std::numeric_limits<UInt128Type>::max()));

    UInt128Type power = 1;
    for (unsigned exponent = 1; exponent <= std::numeric_limits<UInt128Type>::digits10; ++exponent) {
        power *= 10;
        EXPECT_EQ(expect(std::string(exponent, '9')), toString(power - 1));
        EXPECT_EQ(expect("1" + std::string(exponent, '0')), toString(power));
        EXPECT_EQ(expect("1" + std::string(exponent - 1, '0') + "1"), toString(power + 1));
    }
}

TEST(WTF, StringConcatenate_UInt128AsString)
{
    testUInt128AsString<UInt128>();
    testUInt128AsString<WTF::UInt128Impl>();
}

TEST(WTF, StringConcatenate_Int128AsString)
{
    EXPECT_EQ("0"_s, toString(static_cast<Int128>(0)));
    EXPECT_EQ("-1"_s, toString(static_cast<Int128>(-1)));
    EXPECT_EQ("-10000000000000000000"_s, toString(-static_cast<Int128>(10'000'000'000'000'000'000ULL)));
    EXPECT_EQ("170141183460469231731687303715884105727"_s, toString(std::numeric_limits<Int128>::max()));
    EXPECT_EQ("-170141183460469231731687303715884105728"_s, toString(std::numeric_limits<Int128>::min()));
}

TEST(WTF, StringConcatenate_Enum)
{
    EXPECT_EQ("0"_s, makeString(BoolEnum::A));
    EXPECT_EQ("1"_s, makeString(BoolEnum::B));

    EXPECT_EQ("-1"_s, makeString(SignedEnum::A));
    EXPECT_EQ("0"_s, makeString(SignedEnum::B));
    EXPECT_EQ("1"_s, makeString(SignedEnum::C));

    EXPECT_EQ("0"_s, makeString(UnsignedEnum::A));
    EXPECT_EQ("1"_s, makeString(UnsignedEnum::B));
    EXPECT_EQ("2"_s, makeString(UnsignedEnum::C));
}

TEST(WTF, StringConcatenate_Float)
{
    EXPECT_EQ("hello 17890 world"_s, makeString("hello "_s, 17890.0f , " world"_s));
    EXPECT_EQ("hello 17890.5 world"_s, makeString("hello "_s, 17890.5f , " world"_s));

    EXPECT_EQ("hello -17890 world"_s, makeString("hello "_s, -17890.0f , " world"_s));
    EXPECT_EQ("hello -17890.5 world"_s, makeString("hello "_s, -17890.5f , " world"_s));

    EXPECT_EQ("hello 0 world"_s, makeString("hello "_s, 0.0f , " world"_s));
}

TEST(WTF, StringConcatenate_Double)
{
    EXPECT_EQ("hello 17890 world"_s, makeString("hello "_s, 17890.0 , " world"_s));
    EXPECT_EQ("hello 17890.5 world"_s, makeString("hello "_s, 17890.5 , " world"_s));

    EXPECT_EQ("hello -17890 world"_s, makeString("hello "_s, -17890.0 , " world"_s));
    EXPECT_EQ("hello -17890.5 world"_s, makeString("hello "_s, -17890.5 , " world"_s));

    EXPECT_EQ("hello 0 world"_s, makeString("hello "_s, 0.0 , " world"_s));
}

TEST(WTF, StringConcatenate_FormattedDoubleFixedPrecision)
{
    EXPECT_EQ("hello 17890 world"_s, makeString("hello "_s, FormattedNumber::fixedPrecision(17890.0) , " world"_s));
    EXPECT_EQ("hello 17890.0 world"_s, makeString("hello "_s, FormattedNumber::fixedPrecision(17890.0, 6, TrailingZerosPolicy::Keep) , " world"_s));
    EXPECT_EQ("hello 1.79e+4 world"_s, makeString("hello "_s, FormattedNumber::fixedPrecision(17890.0, 3, TrailingZerosPolicy::Keep) , " world"_s));
    EXPECT_EQ("hello 17890.000 world"_s, makeString("hello "_s, FormattedNumber::fixedPrecision(17890.0, 8, TrailingZerosPolicy::Keep) , " world"_s));
    EXPECT_EQ("hello 17890 world"_s, makeString("hello "_s, FormattedNumber::fixedPrecision(17890.0, 8) , " world"_s));

    EXPECT_EQ("hello 17890.5 world"_s, makeString("hello "_s, FormattedNumber::fixedPrecision(17890.5) , " world"_s));
    EXPECT_EQ("hello 1.79e+4 world"_s, makeString("hello "_s, FormattedNumber::fixedPrecision(17890.5, 3, TrailingZerosPolicy::Keep) , " world"_s));
    EXPECT_EQ("hello 17890.500 world"_s, makeString("hello "_s, FormattedNumber::fixedPrecision(17890.5, 8, TrailingZerosPolicy::Keep) , " world"_s));
    EXPECT_EQ("hello 17890.5 world"_s, makeString("hello "_s, FormattedNumber::fixedPrecision(17890.5, 8) , " world"_s));

    EXPECT_EQ("hello -17890 world"_s, makeString("hello "_s, FormattedNumber::fixedPrecision(-17890.0) , " world"_s));
    EXPECT_EQ("hello -17890.0 world"_s, makeString("hello "_s, FormattedNumber::fixedPrecision(-17890.0, 6, TrailingZerosPolicy::Keep) , " world"_s));
    EXPECT_EQ("hello -1.79e+4 world"_s, makeString("hello "_s, FormattedNumber::fixedPrecision(-17890.0, 3, TrailingZerosPolicy::Keep) , " world"_s));
    EXPECT_EQ("hello -17890.000 world"_s, makeString("hello "_s, FormattedNumber::fixedPrecision(-17890.0, 8, TrailingZerosPolicy::Keep) , " world"_s));
    EXPECT_EQ("hello -17890 world"_s, makeString("hello "_s, FormattedNumber::fixedPrecision(-17890.0, 8) , " world"_s));

    EXPECT_EQ("hello -17890.5 world"_s, makeString("hello "_s, FormattedNumber::fixedPrecision(-17890.5) , " world"_s));
    EXPECT_EQ("hello -1.79e+4 world"_s, makeString("hello "_s, FormattedNumber::fixedPrecision(-17890.5, 3, TrailingZerosPolicy::Keep) , " world"_s));
    EXPECT_EQ("hello -17890.500 world"_s, makeString("hello "_s, FormattedNumber::fixedPrecision(-17890.5, 8, TrailingZerosPolicy::Keep) , " world"_s));
    EXPECT_EQ("hello -17890.5 world"_s, makeString("hello "_s, FormattedNumber::fixedPrecision(-17890.5, 8) , " world"_s));

    EXPECT_EQ("hello 0 world"_s, makeString("hello "_s, FormattedNumber::fixedPrecision(0.0) , " world"_s));
    EXPECT_EQ("hello 0.00000 world"_s, makeString("hello "_s, FormattedNumber::fixedPrecision(0.0, 6, TrailingZerosPolicy::Keep) , " world"_s));
    EXPECT_EQ("hello 0.00 world"_s, makeString("hello "_s, FormattedNumber::fixedPrecision(0.0, 3, TrailingZerosPolicy::Keep) , " world"_s));
    EXPECT_EQ("hello 0.0000000 world"_s, makeString("hello "_s, FormattedNumber::fixedPrecision(0.0, 8, TrailingZerosPolicy::Keep) , " world"_s));
    EXPECT_EQ("hello 0 world"_s, makeString("hello "_s, FormattedNumber::fixedPrecision(0.0, 8) , " world"_s));
}

TEST(WTF, StringConcatenate_FormattedDoubleFixedWidth)
{
    EXPECT_EQ("hello 17890.000 world"_s, makeString("hello "_s, FormattedNumber::fixedWidth(17890.0, 3) , " world"_s));
    EXPECT_EQ("hello 17890.500 world"_s, makeString("hello "_s, FormattedNumber::fixedWidth(17890.5, 3) , " world"_s));

    EXPECT_EQ("hello -17890.000 world"_s, makeString("hello "_s, FormattedNumber::fixedWidth(-17890.0, 3) , " world"_s));
    EXPECT_EQ("hello -17890.500 world"_s, makeString("hello "_s, FormattedNumber::fixedWidth(-17890.5, 3) , " world"_s));

    EXPECT_EQ("hello 0.000 world"_s, makeString("hello "_s, FormattedNumber::fixedWidth(0.0, 3) , " world"_s));
}

TEST(WTF, StringConcatenate_Pad)
{
    EXPECT_EQ(""_s, makeString(pad('x', 0, ""_s)));
    EXPECT_EQ("x"_s, makeString(pad('x', 1, ""_s)));
    EXPECT_EQ("y"_s, makeString(pad('x', 1, "y"_s)));
    EXPECT_EQ("xy"_s, makeString(pad('x', 2, "y"_s)));

    EXPECT_EQ("xxxxxxxxxxxxxxx1E240"_s, makeString(pad('x', 20, hex(123456))));
    EXPECT_EQ("xxxxxxxxxxxxxxx1E2400.000"_s, makeString(pad('x', 20, hex(123456)), FormattedNumber::fixedWidth(0.f, 3)));
    EXPECT_EQ(" B32AF0071F9 id 1231232312313231 (0.000,0.000-0.000,0.000) 0.00KB"_s, makeString(pad(' ', 12, hex(12312312312313)), " id "_s, 1231232312313231, " ("_s, FormattedNumber::fixedWidth(0.f, 3), ',', FormattedNumber::fixedWidth(0.f, 3), '-', FormattedNumber::fixedWidth(0.f, 3), ',', FormattedNumber::fixedWidth(0.f, 3), ") "_s, FormattedNumber::fixedWidth(0.f, 2), "KB"_s));
}

TEST(WTF, StringConcatenate_Tuple)
{
    EXPECT_EQ("hello 42 world"_s, makeString("hello"_s, ' ', 42, ' ', "world"_s));
    EXPECT_EQ("hello 42 world"_s, makeString("hello"_s, ' ', std::make_tuple(unsigned(42)), ' ', "world"_s));
    EXPECT_EQ("hello 42 world"_s, makeString("hello"_s, ' ', std::make_tuple(unsigned(42), ' ', "world"_s)));
    EXPECT_EQ("hello 42 world"_s, makeString(std::make_tuple("hello"_s, ' ', unsigned(42), ' ', "world"_s)));

    char16_t checkmarkCodepoint = 0x2713;
    EXPECT_EQ(UTF8CString { u8"hello \xE2\x9C\x93 world"_span }, makeUTF8CString(makeString("hello"_s, ' ', checkmarkCodepoint, ' ', "world"_s)));
    EXPECT_EQ(UTF8CString { u8"hello \xE2\x9C\x93 world"_span }, makeUTF8CString(makeString("hello"_s, ' ', std::make_tuple(checkmarkCodepoint), ' ', "world"_s)));
    EXPECT_EQ(UTF8CString { u8"hello \xE2\x9C\x93 world"_span }, makeUTF8CString(makeString("hello"_s, ' ', std::make_tuple(checkmarkCodepoint, ' ', "world"_s))));
    EXPECT_EQ(UTF8CString { u8"hello \xE2\x9C\x93 world"_span }, makeUTF8CString(makeString(std::make_tuple("hello"_s, ' ', checkmarkCodepoint, ' ', "world"_s))));

    const char16_t helloCodepoints[] = { 'h', 'e', 'l', 'l', 'o', '\0' };
    EXPECT_EQ("hello 42 world"_s, makeString(helloCodepoints, ' ', unsigned(42), ' ', "world"_s));
    EXPECT_EQ("hello 42 world"_s, makeString(std::make_tuple(helloCodepoints), ' ', unsigned(42), ' ', "world"_s));
    EXPECT_EQ("hello 42 world"_s, makeString(std::make_tuple(helloCodepoints, ' ', unsigned(42)), ' ', "world"_s));
    EXPECT_EQ("hello 42 world"_s, makeString(std::make_tuple(helloCodepoints, ' ', unsigned(42), ' ', "world"_s)));
}

TEST(WTF, StringConcatenate_Interleave)
{
    std::array strings { "a"_s, "b"_s, "c"_s };

    {
        auto result = makeString('[', interleave(strings, [](auto& builder, auto& s) { builder.append(s); }, ", "_s), ']');

        EXPECT_EQ(String("[a, b, c]"_s), result);
    }

    {
        auto result = makeString('[', interleave(strings, [](auto& s) { return s; }, ", "_s), ']');

        EXPECT_EQ(String("[a, b, c]"_s), result);
    }

    {
        auto result = makeString('[', interleave(strings, ", "_s), ']');

        EXPECT_EQ(String("[a, b, c]"_s), result);
    }
}

struct A { int value; };
struct B { int value; };

[[maybe_unused]] static void serializeOverloadBuilder(StringBuilder& builder, const A& a)
{
    builder.append(a.value);
}

[[maybe_unused]] static void serializeOverloadBuilder(StringBuilder& builder, const B& b)
{
    builder.append(b.value);
}

[[maybe_unused]] static int serializeOverloadReturn(const A& a)
{
    return a.value;
}

[[maybe_unused]] static int serializeOverloadReturn(const B& b)
{
    return b.value;
}

TEST(WTF, StringConcatenate_InterleaveOverload)
{
    std::array as { A { 1 }, A { 2 }, A { 3 } };

    {
        auto result = makeString('[', interleave(as, serializeOverloadBuilder, ", "_s), ']');

        EXPECT_EQ(String("[1, 2, 3]"_s), result);
    }
}

TEST(WTF, StringConcatenate_InterleaveNoCopies)
{
    std::array values { MoveOnly { 1 }, MoveOnly { 2 }, MoveOnly { 3 } };

    {
        auto result = makeString('[', interleave(values, [](auto& builder, auto& moveOnly) { builder.append(moveOnly.value()); }, ", "_s), ']');

        EXPECT_EQ(String("[1, 2, 3]"_s), result);
    }

    {
        auto result = makeString('[', interleave(values, [](auto& moveOnly) { return moveOnly.value(); }, ", "_s), ']');

        EXPECT_EQ(String("[1, 2, 3]"_s), result);
    }

    {
        auto result = makeString('[', interleave(values, ", "_s), ']');

        EXPECT_EQ(String("[1, 2, 3]"_s), result);
    }
}

TEST(WTF, StringConcatenate_MakeUTF8CString)
{
    EXPECT_EQ(UTF8CString { "hello 42 world"_s }, makeUTF8CString("hello"_s, ' ', 42, ' ', String { "world"_s }));
    EXPECT_EQ(UTF8CString { "[1, 2, 3]"_s }, makeUTF8CString('[', interleave(std::array { 1, 2, 3 }, ", "_s), ']'));

    // The result is never null.
    auto empty = makeUTF8CString(""_s, String { });
    EXPECT_FALSE(empty.isNull());
    EXPECT_EQ(0u, empty.length());
    EXPECT_EQ('\0', *empty.legacyCStringPointer());

    // Latin-1.
    EXPECT_EQ(UTF8CString { u8"caf\u00E9!"_span }, makeUTF8CString("caf"_s, static_cast<char16_t>(0x00E9), '!'));

    // 16-bit, alone and mixed with Latin-1.
    char16_t checkmark = 0x2713;
    EXPECT_EQ(UTF8CString { u8"hello \u2713"_span }, makeUTF8CString("hello "_s, checkmark));
    EXPECT_EQ(UTF8CString { u8"\u00E9\u2713"_span }, makeUTF8CString(static_cast<char16_t>(0x00E9), checkmark));

    // UTF-8.
    EXPECT_EQ(UTF8CString { u8"\u2713 \u2713"_span }, makeUTF8CString(u8"\u2713 "_span, UTF8CString { u8"\u2713"_span }));

    // Longer than the inline buffer used for 16-bit characters.
    auto longString = makeString(pad('a', 1000, checkmark));
    EXPECT_EQ(makeUTF8CString(makeString(longString, '!')), makeUTF8CString(longString, '!'));
}

TEST(WTF, StringConcatenate_MakeUTF8CStringSurrogates)
{
    char16_t lead = 0xD83D;
    char16_t trail = 0xDE00;

    // A pair split between two arguments is still a pair.
    EXPECT_EQ(UTF8CString { u8"\U0001F600"_span }, makeUTF8CString(lead, trail));
    EXPECT_EQ(UTF8CString { u8"a\U0001F600b"_span }, makeUTF8CString('a', lead, trail, 'b'));

    // Unpaired surrogates become replacement characters.
    EXPECT_EQ(UTF8CString { u8"a\uFFFD"_span }, makeUTF8CString('a', lead));
    EXPECT_EQ(UTF8CString { u8"\uFFFDa"_span }, makeUTF8CString(trail, 'a'));
    EXPECT_EQ(UTF8CString { u8"\uFFFD\uFFFD"_span }, makeUTF8CString(trail, lead));
}

TEST(WTF, StringConcatenate_MakeUTF8CStringWithConversionMode)
{
    char16_t lead = 0xD83D;
    char16_t trail = 0xDE00;
    String unpaired { std::span<const char16_t> { &lead, 1 } };

    EXPECT_EQ(UTF8CString { "a"_s }, makeUTF8CStringWithConversionMode(ConversionMode::Strict, "a"_s));
    EXPECT_EQ(UTF8CString { "ab"_s }, makeUTF8CStringWithConversionMode(ConversionMode::Strict, "a"_s, 'b'));
    EXPECT_EQ(UTF8CString { u8"\u2713b"_span }, makeUTF8CStringWithConversionMode(ConversionMode::Strict, static_cast<char16_t>(0x2713), 'b'));
    EXPECT_EQ(UTF8CString { u8"\uFFFD"_span }, makeUTF8CStringWithConversionMode(ConversionMode::Lenient, unpaired));
    EXPECT_EQ(UTF8CString { u8"\uFFFDb"_span }, makeUTF8CStringWithConversionMode(ConversionMode::Lenient, unpaired, 'b'));

    // The mode applies to the concatenated string, so a pair split between two arguments is not an error.
    EXPECT_EQ(UTF8CString { u8"\U0001F600"_span }, makeUTF8CStringWithConversionMode(ConversionMode::Strict, unpaired, trail));

    for (auto& result : {
        tryMakeUTF8CStringWithConversionMode(ConversionMode::Strict, unpaired),
        tryMakeUTF8CStringWithConversionMode(ConversionMode::Strict, 'a', unpaired),
        tryMakeUTF8CStringWithConversionMode(ConversionMode::Strict, unpaired, 'a', trail),
        tryMakeUTF8CStringWithConversionMode(ConversionMode::Strict, interleave(std::array { unpaired, unpaired }, ","_s), 'a'),
    }) {
        ASSERT_FALSE(result);
        EXPECT_EQ(UTF8ConversionError::Invalid, result.error());
    }
}

TEST(WTF, StringConcatenate_MakeUTF8CStringOverflow)
{
    // Padding gives a huge length without needing a huge argument.
    unsigned maxLength = String::MaxLength;
    auto result = tryMakeUTF8CString(pad(' ', maxLength, 'a'), 'b');
    ASSERT_FALSE(result);
    EXPECT_EQ(UTF8ConversionError::OutOfMemory, result.error());

    char16_t checkmark = 0x2713;
    result = tryMakeUTF8CString(pad(' ', maxLength - 1, 'a'), checkmark);
    ASSERT_FALSE(result);
    EXPECT_EQ(UTF8ConversionError::OutOfMemory, result.error());
}

}
