/*
 * Copyright (C) 2017 Apple Inc. All rights reserved.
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

#include <pal/text/TextCodec.h>
#include <pal/text/TextEncoding.h>
#include <pal/text/TextEncodingRegistry.h>
#include <wtf/text/StringBuilder.h>

namespace TestWebKitAPI {

// Expects hex bytes with optional spaces between them.
// Returns an empty vector if it encounters non-hex-digit characters.
static Vector<uint8_t> decodeHexTestBytes(const char* input)
{
    Vector<uint8_t> result;
    for (size_t i = 0; input[i]; ) {
        if (!isASCIIHexDigit(input[i]))
            return { };
        if (!isASCIIHexDigit(input[i + 1]))
            return { };
        result.append(toASCIIHexValue(input[i], input[i + 1]));
        i += 2;
        if (input[i] == ' ')
            ++i;
    }
    return result;
}

// The word "escape" here just means a format easy to read in test results.
// It doesn't have to be a format suitable for other users or even one
// that is completely unambiguous.
static const char* escapeNonASCIIPrintableCharacters(StringView string)
{
    static std::array<char, 100> resultBuffer;
    size_t i = 0;
    auto append = [&i] (char character) {
        if (i < resultBuffer.size())
            resultBuffer[i++] = character;
    };
    auto appendNibble = [append] (char nibble) {
        if (nibble)
            append(lowerNibbleToASCIIHexDigit(nibble));
    };
    auto appendLastNibble = [append] (char nibble) {
        append(lowerNibbleToASCIIHexDigit(nibble));
    };
    for (auto character : string.codePoints()) {
        if (isASCIIPrintable(character))
            append(character);
        else {
            append('{');
            for (unsigned i = 32 - 4; i; i -= 4)
                appendNibble(character >> i);
            appendLastNibble(character);
            append('}');
        }
    }
    if (i == sizeof(resultBuffer))
        return "";
    resultBuffer[i] = '\0';
    return resultBuffer.data();
}

static const char* testDecode(ASCIILiteral encodingName, std::initializer_list<const char*> inputs)
{
    StringBuilder resultBuilder;
    auto codec = newTextCodec(PAL::TextEncoding { encodingName });
    size_t size = inputs.size();
    for (size_t i = 0; i < size; ++i) {
        auto vector = decodeHexTestBytes(inputs.begin()[i]);
        bool last = i == size - 1;
        bool sawError = false;
        resultBuilder.append(unsafeSpan(escapeNonASCIIPrintableCharacters(codec->decode(vector.span(), last, false, sawError))));
        if (sawError)
            resultBuilder.append(" ERROR"_s);
    }
    return escapeNonASCIIPrintableCharacters(resultBuilder.toString());
}

TEST(TextCodec, UTF8)
{
    EXPECT_STREQ("", testDecode("UTF-8"_s, { "" }));

    EXPECT_STREQ("{0}", testDecode("UTF-8"_s, { "00" }));

    EXPECT_STREQ("a", testDecode("UTF-8"_s, { "61" }));
    EXPECT_STREQ("a", testDecode("UTF-8"_s, { "", "61" }));
    EXPECT_STREQ("a", testDecode("UTF-8"_s, { "61", "" }));
    EXPECT_STREQ("a", testDecode("UTF-8"_s, { "", "61", "" }));

    EXPECT_STREQ("{B6}", testDecode("UTF-8"_s, { "C2 B6" }));
    EXPECT_STREQ("{B6}", testDecode("UTF-8"_s, { "C2", "B6" }));
    EXPECT_STREQ("{B6}", testDecode("UTF-8"_s, { "", "C2", "", "B6", "" }));
    EXPECT_STREQ("x{B6}", testDecode("UTF-8"_s, { "78 C2 B6" }));
    EXPECT_STREQ("{B6}x", testDecode("UTF-8"_s, { "C2 B6 78" }));

    EXPECT_STREQ("{2603}", testDecode("UTF-8"_s, { "E2 98 83" }));
    EXPECT_STREQ("{2603}", testDecode("UTF-8"_s, { "E2", "98", "83" }));
    EXPECT_STREQ("{2603}", testDecode("UTF-8"_s, { "", "E2", "", "98", "83" }));
    EXPECT_STREQ("{2603}", testDecode("UTF-8"_s, { "E2 98", "83" }));
    EXPECT_STREQ("{2603}", testDecode("UTF-8"_s, { "", "E2 98", "", "83", "" }));
    EXPECT_STREQ("{2603}", testDecode("UTF-8"_s, { "E2", "9883" }));
    EXPECT_STREQ("{2603}", testDecode("UTF-8"_s, { "", "E2", "", "9883", "" }));
    EXPECT_STREQ("x{2603}", testDecode("UTF-8"_s, { "78 E2 98 83" }));
    EXPECT_STREQ("{2603}x", testDecode("UTF-8"_s, { "E2 98 83 78" }));

    EXPECT_STREQ("{1F4A9}", testDecode("UTF-8"_s, { "F0 9F 92 A9" }));
    EXPECT_STREQ("{1F4A9}", testDecode("UTF-8"_s, { "F0", "9F", "92", "A9" }));
    EXPECT_STREQ("{1F4A9}", testDecode("UTF-8"_s, { "", "F0", "", "9F", "", "92", "" , "A9", "" }));
    EXPECT_STREQ("{1F4A9}", testDecode("UTF-8"_s, { "F09F92", "A9" }));
    EXPECT_STREQ("x{1F4A9}", testDecode("UTF-8"_s, { "78 F0 9F 92 A9" }));
    EXPECT_STREQ("{1F4A9}x", testDecode("UTF-8"_s, { "F0 9F 92 A9 78" }));
}

TEST(TextCodec, UTF8InvalidSequences)
{
    EXPECT_STREQ("{FFFD}? ERROR", testDecode("UTF-8"_s, { "E0 A5 3F" }));
    EXPECT_STREQ("{FFFD}? ERROR", testDecode("UTF-8"_s, { "E0 A5", "3F" }));
    EXPECT_STREQ("{FFFD}? ERROR", testDecode("UTF-8"_s, { "E0", "A5 3F" }));
    EXPECT_STREQ("{FFFD}? ERROR", testDecode("UTF-8"_s, { "E0", "A5", "3F" }));
    EXPECT_STREQ("{FFFD}? ERROR", testDecode("UTF-8"_s, { "E0", "", "A5", "", "3F" }));
    EXPECT_STREQ("{FFFD}? ERROR", testDecode("UTF-8"_s, { "E0", "", "A5", "", "3F", "" }));
    EXPECT_STREQ("{FFFD}? ERROR", testDecode("UTF-8"_s, { "", "E0", "", "A5", "", "3F", "" }));

    EXPECT_STREQ("a{FFFD}? ERROR", testDecode("UTF-8"_s, { "61 E0 A5 3F" }));
    EXPECT_STREQ("a{FFFD}? ERROR", testDecode("UTF-8"_s, { "61 E0 A5", "3F" }));
    EXPECT_STREQ("a{FFFD}? ERROR", testDecode("UTF-8"_s, { "61 E0", "A5 3F" }));
    EXPECT_STREQ("a{FFFD}? ERROR", testDecode("UTF-8"_s, { "61 E0", "A5", "3F" }));

    EXPECT_STREQ("{B6}{FFFD}? ERROR", testDecode("UTF-8"_s, { "C2 B6 E0 A5 3F" }));
    EXPECT_STREQ("{B6}{FFFD}? ERROR", testDecode("UTF-8"_s, { "C2 B6 E0 A5", "3F" }));
    EXPECT_STREQ("{B6}{FFFD}? ERROR", testDecode("UTF-8"_s, { "C2 B6 E0", "A5 3F" }));
    EXPECT_STREQ("{B6}{FFFD}? ERROR", testDecode("UTF-8"_s, { "C2 B6 E0", "A5", "3F" }));

    EXPECT_STREQ("{FFFD} ERROR", testDecode("UTF-8"_s, { "C2" }));
    EXPECT_STREQ("{FFFD} ERROR", testDecode("UTF-8"_s, { "E2" }));
    EXPECT_STREQ("{FFFD} ERROR", testDecode("UTF-8"_s, { "E2 98" }));
    EXPECT_STREQ("{FFFD} ERROR", testDecode("UTF-8"_s, { "F0" }));
    EXPECT_STREQ("{FFFD} ERROR", testDecode("UTF-8"_s, { "F0 9F" }));
    EXPECT_STREQ("{FFFD} ERROR", testDecode("UTF-8"_s, { "F0 9F 92" }));

    EXPECT_STREQ("{FFFD} ERROR", testDecode("UTF-8"_s, { "E2", "98" }));
    EXPECT_STREQ("{FFFD} ERROR", testDecode("UTF-8"_s, { "F0", "9F" }));
    EXPECT_STREQ("{FFFD} ERROR", testDecode("UTF-8"_s, { "F0 9F", "92" }));
    EXPECT_STREQ("{FFFD} ERROR", testDecode("UTF-8"_s, { "F0", "9F92" }));
    EXPECT_STREQ("{FFFD} ERROR", testDecode("UTF-8"_s, { "F0", "9F", "92" }));

    EXPECT_STREQ("{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "C0 80" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "E0 80 80" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "F0 80 80 80" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "F8 80 80 80 80" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "FC 80 80 80 80 80" }));

    EXPECT_STREQ("{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "C1 BF" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "E0 81 BF" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "F0 80 81 BF" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "F8 80 80 81 BF" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "FC 80 80 80 81 BF" }));

    EXPECT_STREQ("{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "E0 82 80" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "F0 80 82 80" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "F8 80 80 82 80" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "FC 80 80 80 82 80" }));

    EXPECT_STREQ("{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "E0 9F BF" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "F0 80 9F BF" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "F8 80 80 9F BF" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "FC 80 80 80 9F BF" }));

    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "F0 80 A0 80" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "F8 80 80 A0 80" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "FC 80 80 80 A0 80" }));

    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "F0 8F BF BF" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "F8 80 8F BF BF" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "FC 80 80 8F BF BF" }));

    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "F8 80 90 80 80" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "FC 80 80 90 80 80" }));

    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "F8 84 8F BF BF" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "FC 80 84 8F BF BF" }));

    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "F4 90 80 80" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "FB BF BF BF BF" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "FD BF BF BF BF BF" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "ED A0 80" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "ED BF BF" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "ED A0 BD ED B2 A9" }));

    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "F8 84 90 80 80" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "FC 80 84 90 80 80" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "F0 8D A0 80" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "F0 8D BF BF" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "F0 8D A0 BD F0 8D B2 A9" }));

    EXPECT_STREQ("{FFFD} ERROR", testDecode("UTF-8"_s, { "80" }));
    EXPECT_STREQ("{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "80 80" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "80 80 80" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "80 80 80 80" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "80 80 80 80 80" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "80 80 80 80 80 80" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "80 80 80 80 80 80 80" }));
    EXPECT_STREQ("{B6}{FFFD} ERROR", testDecode("UTF-8"_s, { "C2 B6 80" }));
    EXPECT_STREQ("{2603}{FFFD} ERROR", testDecode("UTF-8"_s, { "E2 98 83 80" }));
    EXPECT_STREQ("{1F4A9}{FFFD} ERROR", testDecode("UTF-8"_s, { "F0 9F 92 A9 80" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "FB BF BF BF BF 80" }));
    EXPECT_STREQ("{FFFD}{FFFD}{FFFD}{FFFD}{FFFD}{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "FD BF BF BF BF BF 80" }));

    EXPECT_STREQ("{FFFD} ERROR", testDecode("UTF-8"_s, { "FE" }));
    EXPECT_STREQ("{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "FE 80" }));
    EXPECT_STREQ("{FFFD} ERROR", testDecode("UTF-8"_s, { "FF" }));
    EXPECT_STREQ("{FFFD}{FFFD} ERROR", testDecode("UTF-8"_s, { "FF 80" }));
}

static Vector<uint8_t> testEncode(StringView string)
{
    auto bytes = PAL::TextEncoding { "UTF-8"_s }.encode(string, PAL::UnencodableHandling::Entities, PAL::NFCNormalize::No);
    EXPECT_EQ(bytes.capacity(), bytes.size()) << escapeNonASCIIPrintableCharacters(string);
    return bytes;
}

static Vector<uint8_t> testEncodeLatin1(std::initializer_list<Latin1Character> characters)
{
    return testEncode(std::span<const Latin1Character> { characters });
}

static Vector<uint8_t> testEncodeUTF16(std::initializer_list<char16_t> characters)
{
    return testEncode(std::span<const char16_t> { characters });
}

static String decodeUTF8InChunks(std::span<const uint8_t> input, size_t chunkSize, bool stopOnError, bool& sawError)
{
    auto codec = newTextCodec(PAL::TextEncoding { "UTF-8"_s });
    StringBuilder result;
    sawError = false;
    for (size_t offset = 0; ; offset += chunkSize) {
        auto chunk = input.subspan(std::min(offset, input.size()));
        bool flush = chunk.size() <= chunkSize;
        result.append(codec->decode(chunk.first(std::min(chunk.size(), chunkSize)), flush, stopOnError, sawError));
        if (flush || (stopOnError && sawError))
            return result.toString();
    }
}

TEST(TextCodec, UTF8LongInputs)
{
    static constexpr std::array<std::span<const char8_t>, 13> pieces { {
        u8"\u00E9"_span, u8"\u00FF"_span, u8"\u0100"_span, u8"\u4E00"_span, u8"\U0001F600"_span, u8"\uFEFF"_span, u8"\0"_span,
        u8"\x80"_span, u8"\xFF"_span, u8"\xC0\x80"_span, u8"\xE4\xB8"_span, u8"\xF0\x9F\x98"_span, u8"\xED\xA0\x80"_span,
    } };

    // Long enough for simdutf's vectorized paths, with the piece around their block boundaries, and split
    // into chunks of various sizes.
    for (size_t position : { 0, 15, 16, 17, 31, 32, 63, 64, 65, 95 }) {
        for (auto piece : pieces) {
            Vector<uint8_t> input(FillWith { }, 100, 'a');
            memcpySpan(input.mutableSpan().subspan(position), byteCast<uint8_t>(piece));
            auto expected = String::fromUTF8ReplacingInvalidSequences(input.span());
            bool expectedError = String::fromUTF8(input.span()).isNull();
            for (size_t chunkSize : { 1, 2, 3, 5, 16, 17, 64, 100 }) {
                bool sawError;
                EXPECT_EQ(expected, decodeUTF8InChunks(input.span(), chunkSize, false, sawError));
                EXPECT_EQ(expectedError, sawError);
            }

            bool sawError = false;
            auto codec = newTextCodec(PAL::TextEncoding { "UTF-8"_s });
            auto decoded = codec->decode(input.span(), true, false, sawError);
            EXPECT_EQ(!expectedError && expected.containsOnlyLatin1(), decoded.is8Bit());

            size_t validLength = 0;
            while (validLength < input.size() && !String::fromUTF8(input.span().first(validLength + 1)).isNull())
                ++validLength;
            for (size_t chunkSize : { 1, 3, 64, 100 }) {
                bool sawErrorStopping;
                auto decodedStopping = decodeUTF8InChunks(input.span(), chunkSize, true, sawErrorStopping);
                EXPECT_EQ(expectedError, sawErrorStopping);
                EXPECT_EQ(expectedError ? String::fromUTF8(input.span().first(validLength)) : expected, decodedStopping);
            }
        }
    }
}

TEST(TextCodec, UTF8ByteOrderMark)
{
    auto decode = [](std::initializer_list<std::span<const char8_t>> chunks, bool stripByteOrderMark) {
        auto codec = newTextCodec(PAL::TextEncoding { "UTF-8"_s });
        if (stripByteOrderMark)
            codec->stripByteOrderMark();
        StringBuilder result;
        bool is8Bit = true;
        for (size_t i = 0; i < chunks.size(); ++i) {
            bool sawError = false;
            auto decoded = codec->decode(byteCast<uint8_t>(chunks.begin()[i]), i == chunks.size() - 1, false, sawError);
            is8Bit &= decoded.is8Bit();
            result.append(decoded);
        }
        return std::pair { result.toString(), is8Bit };
    };

    EXPECT_EQ(std::pair(String { "abc"_s }, true), decode({ u8"\uFEFFabc"_span }, true));
    EXPECT_EQ(std::pair(String { u8"\u00E9"_span }, true), decode({ u8"\uFEFF\u00E9"_span }, true));
    EXPECT_EQ(std::pair(String { u8"\uFEFFabc"_span }, false), decode({ u8"\uFEFFabc"_span }, false));
    EXPECT_EQ(String { "a"_s }, decode({ u8"\xEF"_span, u8"\xBB\xBF"_span, u8"a"_span }, true).first);
    EXPECT_EQ(String { "a"_s }, decode({ u8""_span, u8"\uFEFFa"_span }, true).first);
    EXPECT_EQ(String { u8"\uFEFF"_span }, decode({ u8"\uFEFF\uFEFF"_span }, true).first);
    EXPECT_EQ(String { u8"a\uFEFF"_span }, decode({ u8"a"_span, u8"\uFEFF"_span }, true).first);
}

TEST(TextCodec, Windows1252LongInputs)
{
    auto decode = [](std::span<const uint8_t> bytes) {
        bool sawError = false;
        return newTextCodec(PAL::TextEncoding { "windows-1252"_s })->decode(bytes, true, false, sawError);
    };

    // Long enough for the vectorized search, with the bytes around its block boundaries. Decoding one byte
    // at a time gives the expected result.
    for (size_t position : { 0, 15, 16, 17, 31, 32, 63, 64, 99 }) {
        for (uint8_t byte : { 0x7F, 0x80, 0x81, 0x9F, 0xA0, 0xE9 }) {
            for (bool withEarlierLatin1TableByte : { false, true }) {
                Vector<uint8_t> input(FillWith { }, 100, 'a');
                input[position] = byte;
                if (withEarlierLatin1TableByte && position)
                    input[position / 2] = 0x81;
                StringBuilder expected;
                for (auto inputByte : input)
                    expected.append(decode(std::span { &inputByte, 1 }));
                auto decoded = decode(input.span());
                EXPECT_EQ(expected.toString(), decoded);
                EXPECT_EQ(expected.toString().containsOnlyLatin1(), decoded.is8Bit());
            }
        }
    }

    // Every byte value at every lane position.
    Vector<uint8_t> allBytes;
    for (unsigned i = 0; i < 2 * 256 + 16; ++i)
        allBytes.append(i);
    for (size_t offset = 0; offset < 16; ++offset) {
        auto input = allBytes.span().subspan(offset);
        StringBuilder expected;
        for (auto inputByte : input)
            expected.append(decode(std::span { &inputByte, 1 }));
        EXPECT_EQ(expected.toString(), decode(input));
    }
}

static String decodeSingleByte(ASCIILiteral encodingName, std::span<const uint8_t> bytes, bool stopOnError, bool& sawError)
{
    return newTextCodec(PAL::TextEncoding { encodingName })->decode(bytes, true, stopOnError, sawError);
}

// Decoding one byte at a time stays below the vector width, so it gives the expected result.
static String decodeSingleByteOneAtATime(ASCIILiteral encodingName, std::span<const uint8_t> bytes, bool stopOnError, bool& sawError)
{
    StringBuilder result;
    for (auto byte : bytes) {
        bool sawErrorInByte = false;
        result.append(decodeSingleByte(encodingName, std::span { &byte, 1 }, stopOnError, sawErrorInByte));
        if (sawErrorInByte) {
            sawError = true;
            if (stopOnError)
                break;
        }
    }
    return result.toString();
}

static void expectSingleByteDecodingMatchesOneAtATime(ASCIILiteral encodingName, std::span<const uint8_t> bytes)
{
    for (bool stopOnError : { false, true }) {
        bool expectedSawError = false;
        auto expected = decodeSingleByteOneAtATime(encodingName, bytes, stopOnError, expectedSawError);
        bool sawError = false;
        auto decoded = decodeSingleByte(encodingName, bytes, stopOnError, sawError);
        EXPECT_EQ(expected, decoded) << encodingName.characters();
        EXPECT_EQ(expectedSawError, sawError) << encodingName.characters();
        EXPECT_EQ(expected.containsOnlyLatin1(), decoded.is8Bit()) << encodingName.characters();
    }
}

TEST(TextCodec, SingleByteLongInputs)
{
    for (auto encodingName : { "ISO-8859-3"_s, "ISO-8859-6"_s, "ISO-8859-7"_s, "ISO-8859-8"_s, "ISO-8859-8-I"_s, "windows-874"_s, "windows-1253"_s, "windows-1255"_s, "windows-1257"_s, "KOI8-U"_s, "IBM866"_s }) {
        // A byte of each kind the decoder tells apart: one that decodes to Latin-1, one that doesn't, and one
        // that decodes to the replacement character. Not every encoding has all three.
        std::optional<uint8_t> latin1Byte;
        std::optional<uint8_t> nonLatin1Byte;
        std::optional<uint8_t> errorByte;
        for (unsigned byte = 0x80; byte <= 0xFF; ++byte) {
            bool sawError = false;
            uint8_t input = byte;
            auto decoded = decodeSingleByte(encodingName, std::span { &input, 1 }, false, sawError);
            ASSERT_EQ(1u, decoded.length());
            if (sawError)
                errorByte = errorByte.value_or(byte);
            else if (isLatin1(decoded[0]))
                latin1Byte = latin1Byte.value_or(byte);
            else
                nonLatin1Byte = nonLatin1Byte.value_or(byte);
        }

        // Long enough for the vector code, with the bytes around its block boundaries.
        for (size_t position : { 0, 15, 16, 17, 31, 32, 63, 64, 99 }) {
            for (auto byte : { latin1Byte, nonLatin1Byte, errorByte }) {
                if (!byte)
                    continue;
                for (bool withEarlierLatin1Byte : { false, true }) {
                    if (withEarlierLatin1Byte && (!latin1Byte || !position))
                        continue;
                    Vector<uint8_t> input(FillWith { }, 100, 'a');
                    input[position] = *byte;
                    if (withEarlierLatin1Byte)
                        input[position / 2] = *latin1Byte;
                    expectSingleByteDecodingMatchesOneAtATime(encodingName, input.span());
                }
            }
        }

        // Every byte value at every lane position.
        Vector<uint8_t> allBytes;
        for (unsigned i = 0; i < 2 * 256 + 16; ++i)
            allBytes.append(i);
        for (size_t offset = 0; offset < 16; ++offset)
            expectSingleByteDecodingMatchesOneAtATime(encodingName, allBytes.span().subspan(offset));
    }
}

TEST(TextCodec, UTF8Encode)
{
    EXPECT_EQ(decodeHexTestBytes("61 62 63"), testEncode("abc"_s));
    EXPECT_EQ(decodeHexTestBytes("78 C2 B6 C3 BF"), testEncodeLatin1({ 'x', 0xB6, 0xFF }));

    EXPECT_EQ(decodeHexTestBytes("61 62 63"), testEncodeUTF16({ 'a', 'b', 'c' }));
    EXPECT_EQ(decodeHexTestBytes("C2 B6 E2 98 83 E4 B8 AD"), testEncodeUTF16({ 0xB6, 0x2603, 0x4E2D }));
    EXPECT_EQ(decodeHexTestBytes("78 F0 9F 92 A9"), testEncodeUTF16({ 'x', 0xD83D, 0xDCA9 }));

    EXPECT_EQ(decodeHexTestBytes("61 EF BF BD 62"), testEncodeUTF16({ 'a', 0xD800, 'b' }));
    EXPECT_EQ(decodeHexTestBytes("EF BF BD"), testEncodeUTF16({ 0xDC00 }));
    EXPECT_EQ(decodeHexTestBytes("E2 98 83 EF BF BD"), testEncodeUTF16({ 0x2603, 0xD83D }));
    EXPECT_EQ(decodeHexTestBytes("EF BF BD EF BF BD"), testEncodeUTF16({ 0xDCA9, 0xD83D }));
    EXPECT_EQ(decodeHexTestBytes("F0 9F 92 A9 EF BF BD"), testEncodeUTF16({ 0xD83D, 0xDCA9, 0xD800 }));
}

}
