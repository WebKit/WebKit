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

#include "Helpers/Test.h"
#include <atomic>
#include <limits>
#include <numbers>
#include <sstream>
#include <wtf/ASCIICType.h>
#include <wtf/MathExtras.h>
#include <wtf/Threading.h>
#include <wtf/Vector.h>
#include <wtf/text/CString.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/WTFString.h>

namespace TestWebKitAPI {

TEST(WTF, StringCreationFromLiteral)
{
    String stringFromLiteralViaASCII("Explicit construction syntax"_s);
    EXPECT_EQ(strlen("Explicit construction syntax"), stringFromLiteralViaASCII.length());
    EXPECT_EQ("Explicit construction syntax"_s, stringFromLiteralViaASCII);
    EXPECT_TRUE(stringFromLiteralViaASCII.is8Bit());
    EXPECT_EQ(String("Explicit construction syntax"_s), stringFromLiteralViaASCII);

    String stringFromLiteral = "String Literal"_str;
    EXPECT_EQ(strlen("String Literal"), stringFromLiteral.length());
    EXPECT_EQ("String Literal"_s, stringFromLiteral);
    EXPECT_TRUE(stringFromLiteral.is8Bit());
    EXPECT_EQ(String("String Literal"_s), stringFromLiteral);
}

TEST(WTF, StringASCII)
{
    ASCIICString output;

    // Null String.
    output = makeASCIICString(String());
    EXPECT_STREQ("", output.data());

    // Empty String.
    output = makeASCIICString(emptyString());
    EXPECT_STREQ("", output.data());

    // Regular String.
    output = makeASCIICString(String("foobar"_s));
    EXPECT_STREQ("foobar", output.data());
}

TEST(WTF, StringStartsWithEmptyVsNull)
{
    String nullString;
    String emptyString = WTF::emptyString();
    String stringWithCharacters("hello"_s);

    EXPECT_TRUE(stringWithCharacters.startsWith(nullString));
    EXPECT_TRUE(stringWithCharacters.startsWith(emptyString));
}

static inline UTF8CString testStringNumberFixedPrecision(double number)
{
    return makeUTF8CString(String::numberToStringFixedPrecision(number));
}

TEST(WTF, StringNumberFixedPrecision)
{
    using Limits = std::numeric_limits<double>;

    EXPECT_EQ("Infinity"_s, testStringNumberFixedPrecision(Limits::infinity()));
    EXPECT_EQ("-Infinity"_s, testStringNumberFixedPrecision(-Limits::infinity()));

    EXPECT_EQ("NaN"_s, testStringNumberFixedPrecision(-Limits::quiet_NaN()));

    EXPECT_EQ("0"_s, testStringNumberFixedPrecision(0));
    EXPECT_EQ("0"_s, testStringNumberFixedPrecision(-0));

    EXPECT_EQ("2.22507e-308"_s, testStringNumberFixedPrecision(Limits::min()));
    EXPECT_EQ("-1.79769e+308"_s, testStringNumberFixedPrecision(Limits::lowest()));
    EXPECT_EQ("1.79769e+308"_s, testStringNumberFixedPrecision(Limits::max()));

    EXPECT_EQ("3.14159"_s, testStringNumberFixedPrecision(std::numbers::pi));
    EXPECT_EQ("3.14159"_s, testStringNumberFixedPrecision(std::numbers::pi_v<float>));
    EXPECT_EQ("1.5708"_s, testStringNumberFixedPrecision(piOverTwoDouble));
    EXPECT_EQ("1.5708"_s, testStringNumberFixedPrecision(piOverTwoFloat));
    EXPECT_EQ("0.785398"_s, testStringNumberFixedPrecision(piOverFourDouble));
    EXPECT_EQ("0.785398"_s, testStringNumberFixedPrecision(piOverFourFloat));

    EXPECT_EQ("2.71828"_s, testStringNumberFixedPrecision(2.71828182845904523536028747135266249775724709369995));

    EXPECT_EQ("2.99792e+8"_s, testStringNumberFixedPrecision(299792458));

    EXPECT_EQ("1.61803"_s, testStringNumberFixedPrecision(1.6180339887498948482));

    EXPECT_EQ("1000"_s, testStringNumberFixedPrecision(1e3));
    EXPECT_EQ("1e+10"_s, testStringNumberFixedPrecision(1e10));
    EXPECT_EQ("1e+20"_s, testStringNumberFixedPrecision(1e20));
    EXPECT_EQ("1e+21"_s, testStringNumberFixedPrecision(1e21));
    EXPECT_EQ("1e+30"_s, testStringNumberFixedPrecision(1e30));

    EXPECT_EQ("1100"_s, testStringNumberFixedPrecision(1.1e3));
    EXPECT_EQ("1.1e+10"_s, testStringNumberFixedPrecision(1.1e10));
    EXPECT_EQ("1.1e+20"_s, testStringNumberFixedPrecision(1.1e20));
    EXPECT_EQ("1.1e+21"_s, testStringNumberFixedPrecision(1.1e21));
    EXPECT_EQ("1.1e+30"_s, testStringNumberFixedPrecision(1.1e30));
}

static inline UTF8CString testStringNumberFixedWidth(double number)
{
    return makeUTF8CString(String::numberToStringFixedWidth(number, 6));
}

TEST(WTF, StringNumberFixedWidth)
{
    using Limits = std::numeric_limits<double>;

    EXPECT_EQ("Infinity"_s, testStringNumberFixedWidth(Limits::infinity()));
    EXPECT_EQ("-Infinity"_s, testStringNumberFixedWidth(-Limits::infinity()));

    EXPECT_EQ("NaN"_s, testStringNumberFixedWidth(-Limits::quiet_NaN()));

    EXPECT_EQ("0.000000"_s, testStringNumberFixedWidth(0));
    EXPECT_EQ("0.000000"_s, testStringNumberFixedWidth(-0));

    EXPECT_EQ("0.000000"_s, testStringNumberFixedWidth(Limits::min()));
    EXPECT_EQ(""_s, testStringNumberFixedWidth(Limits::lowest()));
    EXPECT_EQ(""_s, testStringNumberFixedWidth(Limits::max()));

    EXPECT_EQ("3.141593"_s, testStringNumberFixedWidth(std::numbers::pi));
    EXPECT_EQ("3.141593"_s, testStringNumberFixedWidth(std::numbers::pi_v<float>));
    EXPECT_EQ("1.570796"_s, testStringNumberFixedWidth(piOverTwoDouble));
    EXPECT_EQ("1.570796"_s, testStringNumberFixedWidth(piOverTwoFloat));
    EXPECT_EQ("0.785398"_s, testStringNumberFixedWidth(piOverFourDouble));
    EXPECT_EQ("0.785398"_s, testStringNumberFixedWidth(piOverFourFloat));

    EXPECT_EQ("2.718282"_s, testStringNumberFixedWidth(2.71828182845904523536028747135266249775724709369995));

    EXPECT_EQ("299792458.000000"_s, testStringNumberFixedWidth(299792458));

    EXPECT_EQ("1.618034"_s, testStringNumberFixedWidth(1.6180339887498948482));

    EXPECT_EQ("1000.000000"_s, testStringNumberFixedWidth(1e3));
    EXPECT_EQ("10000000000.000000"_s, testStringNumberFixedWidth(1e10));
    EXPECT_EQ("100000000000000000000.000000"_s, testStringNumberFixedWidth(1e20));
    EXPECT_EQ(""_s, testStringNumberFixedWidth(1e21));

    EXPECT_EQ("1100.000000"_s, testStringNumberFixedWidth(1.1e3));
    EXPECT_EQ("11000000000.000000"_s, testStringNumberFixedWidth(1.1e10));
    EXPECT_EQ("110000000000000000000.000000"_s, testStringNumberFixedWidth(1.1e20));
    EXPECT_EQ(""_s, testStringNumberFixedWidth(1.1e21));
}

static inline UTF8CString testStringNumber(double number)
{
    return makeUTF8CString(String::number(number));
}

TEST(WTF, StringNumber)
{
    using Limits = std::numeric_limits<double>;

    EXPECT_EQ("Infinity"_s, testStringNumber(Limits::infinity()));
    EXPECT_EQ("-Infinity"_s, testStringNumber(-Limits::infinity()));

    EXPECT_EQ("NaN"_s, testStringNumber(-Limits::quiet_NaN()));

    EXPECT_EQ("0"_s, testStringNumber(0));
    EXPECT_EQ("0"_s, testStringNumber(-0));

    EXPECT_EQ("2.2250738585072014e-308"_s, testStringNumber(Limits::min()));
    EXPECT_EQ("-1.7976931348623157e+308"_s, testStringNumber(Limits::lowest()));
    EXPECT_EQ("1.7976931348623157e+308"_s, testStringNumber(Limits::max()));

    EXPECT_EQ("3.141592653589793"_s, testStringNumber(std::numbers::pi));
    EXPECT_EQ("3.1415927410125732"_s, testStringNumber(std::numbers::pi_v<float>));
    EXPECT_EQ("1.5707963267948966"_s, testStringNumber(piOverTwoDouble));
    EXPECT_EQ("1.5707963705062866"_s, testStringNumber(piOverTwoFloat));
    EXPECT_EQ("0.7853981633974483"_s, testStringNumber(piOverFourDouble));
    EXPECT_EQ("0.7853981852531433"_s, testStringNumber(piOverFourFloat));

    EXPECT_EQ("2.718281828459045"_s, testStringNumber(2.71828182845904523536028747135266249775724709369995));

    EXPECT_EQ("299792458"_s, testStringNumber(299792458));

    EXPECT_EQ("1.618033988749895"_s, testStringNumber(1.6180339887498948482));

    EXPECT_EQ("1000"_s, testStringNumber(1e3));
    EXPECT_EQ("10000000000"_s, testStringNumber(1e10));
    EXPECT_EQ("100000000000000000000"_s, testStringNumber(1e20));
    EXPECT_EQ("1e+21"_s, testStringNumber(1e21));
    EXPECT_EQ("1e+30"_s, testStringNumber(1e30));

    EXPECT_EQ("1100"_s, testStringNumber(1.1e3));
    EXPECT_EQ("11000000000"_s, testStringNumber(1.1e10));
    EXPECT_EQ("110000000000000000000"_s, testStringNumber(1.1e20));
    EXPECT_EQ("1.1e+21"_s, testStringNumber(1.1e21));
    EXPECT_EQ("1.1e+30"_s, testStringNumber(1.1e30));
}

TEST(WTF, StringNumberIntMin)
{
    constexpr int intMin = std::numeric_limits<int>::min();
    String result = String::number(intMin);

    std::stringstream stringStream;
    stringStream << intMin;
    std::string expectedString;
    stringStream >> expectedString;

    EXPECT_TRUE(result == String::fromLatin1(expectedString.c_str()));
}

TEST(WTF, StringReplaceWithLiteral)
{
    // Cases for 8Bit source.
    String testString = "1224"_s;
    EXPECT_TRUE(testString.is8Bit());
    testString = makeStringByReplacingAll(testString, '2', ""_s);
    EXPECT_EQ("14"_s, testString);

    testString = "1224"_s;
    EXPECT_TRUE(testString.is8Bit());
    testString = makeStringByReplacingAll(testString, '2', "3"_s);
    EXPECT_EQ("1334"_s, testString);

    testString = "1224"_s;
    EXPECT_TRUE(testString.is8Bit());
    testString = makeStringByReplacingAll(testString, '2', "555"_s);
    EXPECT_EQ("15555554"_s, testString);

    testString = "1224"_s;
    EXPECT_TRUE(testString.is8Bit());
    testString = makeStringByReplacingAll(testString, '3', "NotFound"_s);
    EXPECT_EQ("1224"_s, testString);

    // Cases for 16Bit source.
    testString = String::fromUTF8("résumé");
    EXPECT_FALSE(testString.is8Bit());
    testString = makeStringByReplacingAll(testString, char16_t(0x00E9 /*U+00E9 is 'é'*/), "e"_s);
    EXPECT_EQ("resume"_s, testString);

    testString = String::fromUTF8("résumé");
    EXPECT_FALSE(testString.is8Bit());
    testString = makeStringByReplacingAll(testString, char16_t(0x00E9 /*U+00E9 is 'é'*/), ""_s);
    EXPECT_EQ("rsum"_s, testString);

    testString = String::fromUTF8("résumé");
    EXPECT_FALSE(testString.is8Bit());
    testString = makeStringByReplacingAll(testString, '3', "NotFound"_s);
    EXPECT_EQ(UTF8CString { u8"résumé"_span }, makeUTF8CString(testString));
}

TEST(WTF, StringIsolatedCopy)
{
    String original = "1234"_s;
    auto copy = WTF::move(original).isolatedCopy();
    EXPECT_FALSE(original.impl() == copy.impl());
}

TEST(WTF, StringIsolatedCopySharesString)
{
    String original = String::number(1234);
    auto copy = original.isolatedCopy();
    EXPECT_EQ(copy, original);
    EXPECT_EQ(copy.impl(), original.impl());
}

TEST(WTF, StringToDouble)
{
    bool ok = false;

    EXPECT_EQ(0.0, String().toDouble());
    EXPECT_EQ(0.0, String().toDouble(&ok));
    EXPECT_FALSE(ok);

    EXPECT_EQ(0.0, emptyString().toDouble());
    EXPECT_EQ(0.0, emptyString().toDouble(&ok));
    EXPECT_FALSE(ok);

    EXPECT_EQ(0.0, String("0"_s).toDouble());
    EXPECT_EQ(0.0, String("0"_s).toDouble(&ok));
    EXPECT_TRUE(ok);

    EXPECT_EQ(1.0, String("1"_s).toDouble());
    EXPECT_EQ(1.0, String("1"_s).toDouble(&ok));
    EXPECT_TRUE(ok);

    // fail if we see leading junk
    EXPECT_EQ(0.0, String("x1"_s).toDouble());
    EXPECT_EQ(0.0, String("x1"_s).toDouble(&ok));
    EXPECT_FALSE(ok);

    // succeed if we see leading spaces
    EXPECT_EQ(1.0, String(" 1"_s).toDouble());
    EXPECT_EQ(1.0, String(" 1"_s).toDouble(&ok));
    EXPECT_TRUE(ok);

    // ignore trailing junk, but return false for "ok"
    // FIXME: This is an inconsistency with toInt, which always guarantees
    // it will return 0 if it's also going to return false for ok.
    EXPECT_EQ(1.0, String("1x"_s).toDouble());
    EXPECT_EQ(1.0, String("1x"_s).toDouble(&ok));
    EXPECT_FALSE(ok);

    // parse only numbers, not special values such as "infinity"
    EXPECT_EQ(0.0, String("infinity"_s).toDouble());
    EXPECT_EQ(0.0, String("infinity"_s).toDouble(&ok));
    EXPECT_FALSE(ok);

    // parse only numbers, not special values such as "nan"
    EXPECT_EQ(0.0, String("nan"_s).toDouble());
    EXPECT_EQ(0.0, String("nan"_s).toDouble(&ok));
    EXPECT_FALSE(ok);
}

TEST(WTF, StringToFloat)
{
    bool succeeded = false;

    EXPECT_EQ(0.0f, String().toFloat());
    EXPECT_EQ(0.0f, String().toFloat(&succeeded));
    EXPECT_FALSE(succeeded);

    EXPECT_EQ(0.0f, emptyString().toFloat());
    EXPECT_EQ(0.0f, emptyString().toFloat(&succeeded));
    EXPECT_FALSE(succeeded);

    EXPECT_EQ(0.0f, String("0"_s).toFloat());
    EXPECT_EQ(0.0f, String("0"_s).toFloat(&succeeded));
    EXPECT_TRUE(succeeded);

    EXPECT_EQ(1.0f, String("1"_s).toFloat());
    EXPECT_EQ(1.0f, String("1"_s).toFloat(&succeeded));
    EXPECT_TRUE(succeeded);

    // fail if we see leading junk
    EXPECT_EQ(0.0f, String("x1"_s).toFloat());
    EXPECT_EQ(0.0f, String("x1"_s).toFloat(&succeeded));
    EXPECT_FALSE(succeeded);

    // succeed if we see leading spaces
    EXPECT_EQ(1.0f, String(" 1"_s).toFloat());
    EXPECT_EQ(1.0f, String(" 1"_s).toFloat(&succeeded));
    EXPECT_TRUE(succeeded);

    // ignore trailing junk, but return false for "succeeded"
    EXPECT_EQ(1.0f, String("1x"_s).toFloat());
    EXPECT_EQ(1.0f, String("1x"_s).toFloat(&succeeded));
    EXPECT_FALSE(succeeded);

    // fits in a double, but overflows a float: succeeded should be false
    EXPECT_TRUE(std::isinf(String("1e300"_s).toFloat()));
    EXPECT_TRUE(std::isinf(String("1e300"_s).toFloat(&succeeded)));
    EXPECT_FALSE(succeeded);

    EXPECT_TRUE(std::isinf(String("-1e300"_s).toFloat(&succeeded)));
    EXPECT_FALSE(succeeded);

    // a value that fits comfortably in both double and float should still report success
    EXPECT_FLOAT_EQ(1e30f, String("1e30"_s).toFloat(&succeeded));
    EXPECT_TRUE(succeeded);
}

TEST(WTF, StringhasInfixStartingAt)
{
    EXPECT_TRUE(String("Test"_s).is8Bit());
    EXPECT_TRUE(String("Te"_s).is8Bit());
    EXPECT_TRUE(String("st"_s).is8Bit());
    EXPECT_TRUE(String("Test"_s).hasInfixStartingAt("Te"_s, 0));
    EXPECT_FALSE(String("Test"_s).hasInfixStartingAt("Te"_s, 2));
    EXPECT_TRUE(String("Test"_s).hasInfixStartingAt("st"_s, 2));
    EXPECT_FALSE(String("Test"_s).hasInfixStartingAt("ST"_s, 2));

    EXPECT_FALSE(String::fromUTF8("中国").is8Bit());
    EXPECT_FALSE(String::fromUTF8("中").is8Bit());
    EXPECT_FALSE(String::fromUTF8("国").is8Bit());
    EXPECT_TRUE(String::fromUTF8("中国").hasInfixStartingAt(String::fromUTF8("中"), 0));
    EXPECT_FALSE(String::fromUTF8("中国").hasInfixStartingAt(String::fromUTF8("中"), 1));
    EXPECT_TRUE(String::fromUTF8("中国").hasInfixStartingAt(String::fromUTF8("国"), 1));

    EXPECT_FALSE(String::fromUTF8("中国").hasInfixStartingAt("Te"_s, 0));
    EXPECT_FALSE(String("Test"_s).hasInfixStartingAt(String::fromUTF8("中"), 2));
}

TEST(WTF, StringExistingHash)
{
    String string1("Template Literal"_s);
    EXPECT_FALSE(string1.isNull());
    EXPECT_FALSE(string1.impl()->hasHash());
    string1.impl()->hash();
    EXPECT_EQ(string1.existingHash(), string1.impl()->existingHash());
    String string2;
    EXPECT_EQ(string2.existingHash(), 0u);
}

TEST(WTF, StringUnicodeEqualUTF16Array)
{
    String string1("abc"_s);
    EXPECT_FALSE(string1.isNull());
    EXPECT_TRUE(string1.is8Bit());
    char16_t ab[] = { 'a', 'b' };
    char16_t abc[] = { 'a', 'b', 'c' };
    char16_t abcd[] = { 'a', 'b', 'c', 'd' };
    char16_t aBc[] = { 'a', 'B', 'c' };
    EXPECT_FALSE(equal(string1, ab));
    EXPECT_TRUE(equal(string1, abc));
    EXPECT_FALSE(equal(string1, abcd));
    EXPECT_FALSE(equal(string1, aBc));

    String string2({ abc, 3 });
    EXPECT_FALSE(equal(string2, ab));
    EXPECT_TRUE(equal(string2, abc));
    EXPECT_FALSE(equal(string2, abcd));
    EXPECT_FALSE(equal(string2, aBc));
}

TEST(WTF, StringRightBasic)
{
    auto reference = String::fromUTF8("Cappuccino");
    EXPECT_EQ(String::fromUTF8(""), reference.right(0));
    EXPECT_EQ(String::fromUTF8("o"), reference.right(1));
    EXPECT_EQ(String::fromUTF8("no"), reference.right(2));
    EXPECT_EQ(String::fromUTF8("ino"), reference.right(3));
    EXPECT_EQ(String::fromUTF8("cino"), reference.right(4));
    EXPECT_EQ(String::fromUTF8("ccino"), reference.right(5));
    EXPECT_EQ(String::fromUTF8("uccino"), reference.right(6));
    EXPECT_EQ(String::fromUTF8("puccino"), reference.right(7));
    EXPECT_EQ(String::fromUTF8("ppuccino"), reference.right(8));
    EXPECT_EQ(String::fromUTF8("appuccino"), reference.right(9));
    EXPECT_EQ(String::fromUTF8("Cappuccino"), reference.right(10));
}

TEST(WTF, StringLeftBasic)
{
    auto reference = String::fromUTF8("Cappuccino");
    EXPECT_EQ(String::fromUTF8(""), reference.left(0));
    EXPECT_EQ(String::fromUTF8("C"), reference.left(1));
    EXPECT_EQ(String::fromUTF8("Ca"), reference.left(2));
    EXPECT_EQ(String::fromUTF8("Cap"), reference.left(3));
    EXPECT_EQ(String::fromUTF8("Capp"), reference.left(4));
    EXPECT_EQ(String::fromUTF8("Cappu"), reference.left(5));
    EXPECT_EQ(String::fromUTF8("Cappuc"), reference.left(6));
    EXPECT_EQ(String::fromUTF8("Cappucc"), reference.left(7));
    EXPECT_EQ(String::fromUTF8("Cappucci"), reference.left(8));
    EXPECT_EQ(String::fromUTF8("Cappuccin"), reference.left(9));
    EXPECT_EQ(String::fromUTF8("Cappuccino"), reference.left(10));
}

TEST(WTF, StringReverseFindBasic)
{
    auto reference = String::fromUTF8("Cappuccino");
    EXPECT_EQ(reference.reverseFind('o'), 9U);
    EXPECT_EQ(reference.reverseFind('n'), 8U);
    EXPECT_EQ(reference.reverseFind('c'), 6U);
    EXPECT_EQ(reference.reverseFind('p'), 3U);
    EXPECT_EQ(reference.reverseFind('k'), notFound);

    EXPECT_EQ(reference.reverseFind('o', 8), notFound);
    EXPECT_EQ(reference.reverseFind('c', 8), 6U);
    EXPECT_EQ(reference.reverseFind('c', 6), 6U);
    EXPECT_EQ(reference.reverseFind('c', 5), 5U);
    EXPECT_EQ(reference.reverseFind('c', 4), notFound);
}

TEST(WTF, StringSplitWithConsecutiveSeparators)
{
    String string { " This     is  a       sentence. "_s };

    Vector<String> actual = string.split(' ');
    Vector<String> expected { "This"_s, "is"_s, "a"_s, "sentence."_s };
    ASSERT_EQ(expected.size(), actual.size());
    for (auto i = 0u; i < actual.size(); ++i)
        EXPECT_EQ(expected[i], actual[i]) << "Vectors differ at index " << i;

    actual = string.splitAllowingEmptyEntries(' ');
    expected = { ""_s, "This"_s, ""_s, ""_s, ""_s, ""_s, "is"_s, ""_s, "a"_s, ""_s, ""_s, ""_s, ""_s, ""_s, ""_s, "sentence."_s, ""_s };
    ASSERT_EQ(expected.size(), actual.size());
    for (auto i = 0u; i < actual.size(); ++i)
        EXPECT_EQ(expected[i], actual[i]) << "Vectors differ at index " << i;
}

TEST(WTF, StringMakeStringByJoining)
{
    Vector<String> test1 = { "hello"_s, "foo"_s, "bar"_s };
    auto test1_result = makeStringByJoining(test1, " "_s);
    ASSERT_EQ(test1_result, "hello foo bar"_s);

    std::array<String, 1> test2 = { "hello"_s };
    auto test2_result = makeStringByJoining(test2, "sdf"_s);
    ASSERT_EQ(test2_result, "hello"_s);

    std::vector<String> test3 = { "foo"_s, "bar"_s };
    auto test3_result = makeStringByJoining(test3, ", "_s);
    ASSERT_EQ(test3_result, "foo, bar"_s);

    Vector<String> test4 = { emptyString(), "a"_s };
    ASSERT_EQ(makeStringByJoining(test4, "\n"_s), "\na"_s);

    Vector<String> test5 = { emptyString(), emptyString(), "a"_s, "b"_s };
    ASSERT_EQ(makeStringByJoining(test5, "\n"_s), "\n\na\nb"_s);

    Vector<String> test6 = { emptyString(), emptyString() };
    ASSERT_EQ(makeStringByJoining(test6, "\n"_s), "\n"_s);

    Vector<String> test7 = { String { }, "a"_s };
    ASSERT_EQ(makeStringByJoining(test7, "\n"_s), "\na"_s);

    Vector<String> test8 = { "a"_s, emptyString(), "b"_s };
    ASSERT_EQ(makeStringByJoining(test8, "\n"_s), "a\n\nb"_s);

    auto test9_result = makeStringByJoining(Vector<String> { }, ", "_s);
    ASSERT_TRUE(test9_result.isEmpty());
    ASSERT_FALSE(test9_result.isNull());
}

TEST(WTF, StringUTF8ConversionInvalidUTF16LenientMode)
{
    // Test invalid UTF-16 (orphan surrogates) with ConversionMode::Lenient.
    // Invalid sequences should be replaced with U+FFFD (replacement character).

    // Create a string with an orphan high surrogate (0xD800)
    char16_t orphanHighSurrogate[] = { 'a', 'b', 'c', 0xD800, 'd', 'e', 'f', 0 };
    String stringWithOrphanHigh = String(std::span { orphanHighSurrogate, 7 });

    auto result = makeUTF8CString(stringWithOrphanHigh);
    // U+FFFD in UTF-8 is 0xEF 0xBF 0xBD
    EXPECT_EQ(UTF8CString { u8"abc\xEF\xBF\xBD" "def"_span }, result);

    // Create a string with an orphan low surrogate (0xDC00)
    char16_t orphanLowSurrogate[] = { 'x', 0xDC00, 'y', 0 };
    String stringWithOrphanLow = String(std::span { orphanLowSurrogate, 3 });

    auto resultLow = makeUTF8CString(stringWithOrphanLow);
    EXPECT_EQ(UTF8CString { u8"x\xEF\xBF\xBDy"_span }, resultLow);

    // Create a string with two consecutive orphan surrogates
    char16_t doubleOrphan[] = { 0xD800, 0xD800, 0 };
    String stringWithDoubleOrphan = String(std::span { doubleOrphan, 2 });

    auto resultDouble = makeUTF8CString(stringWithDoubleOrphan);
    // Each orphan should become one replacement character
    EXPECT_EQ(UTF8CString { u8"\xEF\xBF\xBD\xEF\xBF\xBD"_span }, resultDouble);

    // Create a string with reversed surrogate pair (low then high)
    char16_t reversedPair[] = { 0xDC00, 0xD800, 0 };
    String stringWithReversed = String(std::span { reversedPair, 2 });

    auto resultReversed = makeUTF8CString(stringWithReversed);
    // Both are invalid, should become two replacement characters
    EXPECT_EQ(UTF8CString { u8"\xEF\xBF\xBD\xEF\xBF\xBD"_span }, resultReversed);
}

TEST(WTF, StringUTF8ConversionLongStrings)
{
    // Long enough for simdutf's vectorized paths, with the interesting character around their block boundaries.
    for (size_t position : { 0, 15, 16, 17, 31, 32, 63, 64, 99 }) {
        for (Latin1Character filler : { 0x61, 0xB6 }) {
            Vector<Latin1Character> characters(FillWith { }, 100, filler);
            characters[position] = 0xFF;
            String string { characters.span() };
            auto bytes = utf8Bytes(string);
            EXPECT_EQ(bytes.size(), bytes.capacity());
            EXPECT_EQ(string, String::fromUTF8(bytes.span()));
            EXPECT_EQ(string, String::fromUTF8(makeUTF8CString(string).span()));
        }

        for (char16_t filler : { 0x61, 0xB6, 0x2603 }) {
            for (char16_t surrogate : { 0xD800, 0xDC00 }) {
                Vector<char16_t> characters(FillWith { }, 100, filler);
                characters[position] = surrogate;
                String string { characters.span() };
                characters[position] = 0xFFFD;
                String expected { characters.span() };

                auto bytes = utf8Bytes(string);
                EXPECT_EQ(bytes.size(), bytes.capacity());
                EXPECT_EQ(expected, String::fromUTF8(bytes.span()));
                EXPECT_EQ(expected, String::fromUTF8(makeUTF8CString(string).span()));
                EXPECT_FALSE(tryMakeUTF8CString(string, ConversionMode::Strict).has_value());
            }
        }
    }
}

TEST(WTF, StringSimplifyWhiteSpace)
{
    auto simplify = [](const String& string) {
        return string.simplifyWhiteSpace(isASCIIWhitespace);
    };

    // Null and empty are returned unchanged.
    EXPECT_TRUE(simplify(String()).isNull());
    EXPECT_EQ(emptyString(), simplify(emptyString()));

    // Already-simplified strings come back equal (fast path).
    EXPECT_EQ("word"_s, simplify("word"_s));
    EXPECT_EQ("two words"_s, simplify("two words"_s));
    EXPECT_EQ("a b c d e"_s, simplify("a b c d e"_s));

    // Leading and trailing whitespace is stripped.
    EXPECT_EQ("word"_s, simplify(" word"_s));
    EXPECT_EQ("word"_s, simplify("word "_s));
    EXPECT_EQ("word"_s, simplify("   word   "_s));
    EXPECT_EQ("two words"_s, simplify("  two words  "_s));

    // Interior runs collapse to a single space.
    EXPECT_EQ("two words"_s, simplify("two  words"_s));
    EXPECT_EQ("a b c"_s, simplify("a    b     c"_s));

    // Non-space whitespace is converted to a single space.
    EXPECT_EQ("a b"_s, simplify("a\tb"_s));
    EXPECT_EQ("a b"_s, simplify("a\nb"_s));
    EXPECT_EQ("a b"_s, simplify("a\r\n\t b"_s));
    EXPECT_EQ("a b"_s, simplify("\t a \f b \n"_s));

    // All-whitespace and single whitespace collapse to empty.
    EXPECT_EQ(emptyString(), simplify(" "_s));
    EXPECT_EQ(emptyString(), simplify(" \t\n\r "_s));

    // Vertical tab is not ASCII whitespace, so it is preserved unchanged.
    EXPECT_EQ("a\vb"_s, simplify("a\vb"_s));

    // 16-bit strings take the same path.
    char16_t wide[] = { ' ', ' ', 0x4E2D, '\t', 0x6587, ' ', ' ', 0 };
    char16_t expected[] = { 0x4E2D, ' ', 0x6587, 0 };
    String wideString { std::span { wide, 7 } };
    EXPECT_FALSE(wideString.is8Bit());
    EXPECT_EQ(String(std::span { expected, 3 }), simplify(wideString));
}

TEST(WTF, StringSharedAcrossThreads)
{
    // Several threads use the same strings at the same time: they hash them, look them up as atoms, atomize them in place
    // and take substrings of them. Each thread then drops its references, so each string is destroyed on whichever thread
    // drops the last one.
    constexpr unsigned threadCount = 8;
    constexpr unsigned stringCount = 2000;
    auto makeTestString = [](unsigned i) {
        return makeString("StringSharedAcrossThreads"_s, i);
    };

    Vector<String> strings;
    Vector<unsigned> expectedHashes;
    for (unsigned i = 0; i < stringCount; ++i) {
        strings.append(makeTestString(i));
        expectedHashes.append(makeTestString(i).hash());
    }

    std::atomic<unsigned> startedThreadCount { 0 };
    std::atomic<unsigned> failureCount { 0 };
    Vector<Ref<Thread>> threads(ReserveCapacityTag { }, threadCount);
    for (unsigned i = 0; i < threadCount; ++i) {
        threads.append(Thread::create("StringSharedAcrossThreads"_s, [&, strings] mutable {
            // Start together, so that the threads use each string at the same time.
            ++startedThreadCount;
            while (startedThreadCount.load() < threadCount) { }

            Vector<String> substrings;
            for (unsigned j = 0; j < stringCount; ++j) {
                auto& string = strings[j];
                if (string.hash() != expectedHashes[j])
                    ++failureCount;
                RefPtr existingAtom = AtomStringImpl::lookUp(string.impl());
                if (existingAtom && !isSameImpl(existingAtom, string.impl()))
                    ++failureCount;
                AtomString atom { string };
                if (atom.impl() != string.impl())
                    ++failureCount;
                substrings.append(string.substring(1));
            }
            strings.clear();

            for (unsigned j = 0; j < stringCount; ++j) {
                String expected = makeTestString(j);
                if (substrings[j] != StringView(expected).substring(1))
                    ++failureCount;
            }
        }));
    }
    // The threads now hold the only references.
    strings.clear();
    for (auto& thread : threads)
        thread->waitForCompletion();
    EXPECT_EQ(failureCount.load(), 0u);

    // Each string was removed from the atom string table when its last reference was dropped.
    for (unsigned i = 0; i < stringCount; i += 100)
        EXPECT_FALSE(AtomStringImpl::lookUp(makeTestString(i).impl()));
}

} // namespace TestWebKitAPI
