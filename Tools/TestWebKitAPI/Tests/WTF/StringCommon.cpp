/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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
#include <wtf/Vector.h>
#include <wtf/text/StringCommon.h>

namespace TestWebKitAPI {

#if CPU(ARM64)
TEST(WTF_StringCommon, Find8NonASCII)
{
    Vector<Latin1Character> vector(4096);
    vector.fill('a');

    EXPECT_FALSE(WTF::find8NonASCII(vector.subspan(0, 4096)));

    vector[4095] = 0x80;
    EXPECT_EQ(WTF::find8NonASCII(vector.subspan(0, 4096)) - vector.span().data(), 4095);
    for (unsigned i = 0; i < 16; ++i)
        EXPECT_FALSE(WTF::find8NonASCII(vector.subspan(0, 4095 - i)));

    vector[1024] = 0x80;
    EXPECT_EQ(WTF::find8NonASCII(vector.subspan(0, 4096)) - vector.span().data(), 1024);
    EXPECT_FALSE(WTF::find8NonASCII(vector.subspan(0, 1023)));

    vector[1024] = 0xff;
    EXPECT_EQ(WTF::find8NonASCII(vector.subspan(0, 4096)) - vector.span().data(), 1024);
    EXPECT_FALSE(WTF::find8NonASCII(vector.subspan(0, 1023)));

    vector[1024] = 0x7f;
    EXPECT_EQ(WTF::find8NonASCII(vector.subspan(0, 4096)) - vector.span().data(), 4095);

    vector[0] = 0xff;
    EXPECT_EQ(WTF::find8NonASCII(vector.subspan(0, 4096)) - vector.span().data(), 0);
    for (int i = 0; i < 16; ++i) {
        vector[i] = 0xff;
        EXPECT_EQ(WTF::find8NonASCII(vector.subspan(i, 4096 - i)) - vector.span().data(), i);
    }
}

TEST(WTF_StringCommon, Find16NonASCII)
{
    Vector<char16_t> vector(4096);
    vector.fill('a');

    EXPECT_FALSE(WTF::find16NonASCII(vector.subspan(0, 4096)));

    vector[4095] = 0x80;
    EXPECT_EQ(WTF::find16NonASCII(vector.subspan(0, 4096)) - vector.span().data(), 4095);
    for (unsigned i = 0; i < 16; ++i)
        EXPECT_FALSE(WTF::find16NonASCII(vector.subspan(0, 4095 - i)));

    vector[1024] = 0x80;
    EXPECT_EQ(WTF::find16NonASCII(vector.subspan(0, 4096)) - vector.span().data(), 1024);
    EXPECT_FALSE(WTF::find16NonASCII(vector.subspan(0, 1023)));

    vector[1024] = 0xff;
    EXPECT_EQ(WTF::find16NonASCII(vector.subspan(0, 4096)) - vector.span().data(), 1024);
    EXPECT_FALSE(WTF::find16NonASCII(vector.subspan(0, 1023)));

    vector[1024] = 0x7f;
    EXPECT_EQ(WTF::find16NonASCII(vector.subspan(0, 4096)) - vector.span().data(), 4095);

    vector[0] = 0xff;
    EXPECT_EQ(WTF::find16NonASCII(vector.subspan(0, 4096)) - vector.span().data(), 0);
    for (int i = 0; i < 16; ++i) {
        vector[i] = 0xff;
        EXPECT_EQ(WTF::find16NonASCII(vector.subspan(i, 4096 - i)) - vector.span().data(), i);
    }
}
#endif

TEST(WTF_StringCommon, FindNaN)
{
    auto bitsToDouble = [](uint64_t bits) {
        return std::bit_cast<double>(bits);
    };

    // IEEE 754 NaN: exponent all-ones, mantissa non-zero. Cover multiple
    // bit patterns to exercise the self-compare SIMD path.
    const double nanSamples[] = {
        bitsToDouble(0x7ff8000000000000ULL), // PNaN (quiet_NaN on most platforms)
        bitsToDouble(0xfff8000000000000ULL), // -PNaN (e.g. sin(-inf))
        bitsToDouble(0x7ff0000000000001ULL), // Signaling NaN, min payload
        bitsToDouble(0x7fffffffffffffffULL), // Max payload
        bitsToDouble(0xffff000000000000ULL), // ImpureNaN in JSC terminology
        bitsToDouble(0xfffffffffffffffeULL),
    };

    // Non-NaN values that share bit patterns close to NaN boundaries.
    const double nonNaNSamples[] = {
        0.0,
        -0.0,
        1.5,
        -42.25,
        bitsToDouble(0x7ff0000000000000ULL), // +Infinity
        bitsToDouble(0xfff0000000000000ULL), // -Infinity
        bitsToDouble(0x7fefffffffffffffULL), // DBL_MAX
        bitsToDouble(0x0000000000000001ULL), // Smallest subnormal
    };

    // Empty and short inputs (scalar path).
    {
        EXPECT_FALSE(WTF::findNaN(nullptr, 0));

        double a[] = { 1.5 };
        EXPECT_FALSE(WTF::findNaN(a, 1));

        double b[] = { 1.5, 2.5, 3.5 };
        EXPECT_FALSE(WTF::findNaN(b, 3));

        double c[] = { 1.5, 2.5, nanSamples[0], 4.5 };
        EXPECT_EQ(WTF::findNaN(c, 4), c + 2);

        double d[] = { nanSamples[1], 2.5, 3.5, 4.5 };
        EXPECT_EQ(WTF::findNaN(d, 4), d);
    }

    // SIMD path: fill with non-NaN values (including Infinities) and verify no false positive.
    {
        Vector<double> v(64);
        for (unsigned i = 0; i < v.size(); ++i)
            v[i] = nonNaNSamples[i % std::size(nonNaNSamples)];
        EXPECT_FALSE(WTF::findNaN(v.span().data(), v.size()));
    }

    // SIMD path: place each NaN bit pattern at every position in 0..31 and
    // verify the returned pointer, covering scalar runway, unrolled body and
    // overlapping tail load.
    for (double nan : nanSamples) {
        for (unsigned len : { 5u, 8u, 11u, 12u, 16u, 17u, 31u, 32u }) {
            Vector<double> v(len);
            for (unsigned i = 0; i < len; ++i)
                v[i] = static_cast<double>(i) + 0.5;
            for (unsigned pos = 0; pos < len; ++pos) {
                v[pos] = nan;
                EXPECT_EQ(WTF::findNaN(v.span().data(), len), v.span().data() + pos)
                    << "len=" << len << " pos=" << pos;
                v[pos] = static_cast<double>(pos) + 0.5;
            }
        }
    }

    // Returns the first NaN when multiple are present.
    {
        Vector<double> v(32);
        for (unsigned i = 0; i < v.size(); ++i)
            v[i] = static_cast<double>(i) + 0.5;
        v[9] = nanSamples[2];
        v[20] = nanSamples[0];
        EXPECT_EQ(WTF::findNaN(v.span().data(), v.size()), v.span().data() + 9);
    }
}

TEST(WTF_StringCommon, FindIgnoringASCIICaseWithoutLengthIdentical)
{
    EXPECT_EQ(WTF::findIgnoringASCIICaseWithoutLength("needle", "needle"), 0UL);
    EXPECT_EQ(WTF::findIgnoringASCIICaseWithoutLength("needle", "needley"), WTF::notFound);
    EXPECT_EQ(WTF::findIgnoringASCIICaseWithoutLength("needley", "needle"), 0UL);
}

TEST(WTF_StringCommon, Equal)
{
    EXPECT_TRUE(WTF::equal(u8"Water🍉Melon"_span, u8"Water🍉Melon"_span));
    EXPECT_FALSE(WTF::equal(u8"Water🍉Melon"_span, u8"🍉WaterMelon🍉"_span));
    EXPECT_TRUE(WTF::equal(std::span<const char8_t>(), std::span<const char8_t>()));
    EXPECT_TRUE(WTF::equal(std::span<const char8_t>(), u8""_span));
    EXPECT_FALSE(WTF::equal(std::span<const char8_t>(), u8"🍉WaterMelon🍉"_span));
    EXPECT_TRUE(WTF::equal(u8""_span, std::span<const char8_t>()));
    EXPECT_FALSE(WTF::equal(u8""_span, u8"🍉WaterMelon🍉"_span));
    EXPECT_FALSE(WTF::equal(u8"🍉"_span, std::span<const char8_t>()));
    EXPECT_FALSE(WTF::equal(u8"Water🍉Melon"_span, std::span<const char8_t>()));
    EXPECT_FALSE(WTF::equal(u8"Water🍉Melon"_span, u8""_span));
    // EXPECT_TRUE(WTF::equal("test"_span, "test"_span8)); // This should not compile.
    RefPtr<StringImpl> string(StringImpl::create(u8"Water🍉Melon"_span));
    EXPECT_FALSE(is8Bit(string));
    EXPECT_TRUE(WTF::equal(string, u8"Water🍉Melon"_span));
    EXPECT_FALSE(WTF::equal(string, u8"🍉WaterMelon🍉"_span));
}

TEST(WTF_StringCommon, EqualIgnoringASCIICase)
{
    EXPECT_TRUE(WTF::equalIgnoringASCIICase(u8"Test"_span, u8"test"_span));
    EXPECT_FALSE(WTF::equalIgnoringASCIICase(u8"another test"_span, u8"test"_span));
    EXPECT_TRUE(WTF::equalIgnoringASCIICase(std::span<const char8_t>(), std::span<const char8_t>()));
    EXPECT_TRUE(WTF::equalIgnoringASCIICase(std::span<const char8_t>(), u8""_span));
    EXPECT_TRUE(WTF::equalIgnoringASCIICase(u8""_span, std::span<const char8_t>()));
    EXPECT_FALSE(WTF::equalIgnoringASCIICase(std::span<const char8_t>(), u8"🍉WaterMelon🍉"_span));
    EXPECT_FALSE(WTF::equalIgnoringASCIICase(u8""_span, u8"🍉WaterMelon🍉"_span));
    EXPECT_FALSE(WTF::equalIgnoringASCIICase(u8"🍉"_span, std::span<const char8_t>()));
    EXPECT_TRUE(WTF::equalIgnoringASCIICase(u8"🍉Watermelon🍉"_span, u8"🍉WaterMelon🍉"_span));
    EXPECT_FALSE(WTF::equalIgnoringASCIICase(u8"🍉Watermelon🍉"_span, std::span<const char8_t>()));
    EXPECT_FALSE(WTF::equalIgnoringASCIICase(u8"🍉Watermelon🍉"_span, u8""_span));
    // EXPECT_TRUE(WTF::equalIgnoringASCIICase(u8"test"_span, "test"_span8)); // This should not compile.
}

template<typename LaneType, typename FindFunction>
static void testFindBoundaryLengths(FindFunction findFunction, LaneType target = static_cast<LaneType>(0xBEEF), std::initializer_list<size_t> lengths = { 1, 3, 4, 5, 7, 8, 9, 15, 16, 17, 31, 32, 33, 63, 64, 65, 79, 80, 81, 128 })
{
    EXPECT_EQ(findFunction(nullptr, target, 0), nullptr);

    for (size_t length : lengths) {
        Vector<LaneType> buffer(length + 1, [](size_t i) {
            return static_cast<LaneType>(0x1000 + (i % 100));
        });

        for (size_t startOffset : { 0u, 1u }) {
            auto slice = buffer.mutableSpan().subspan(startOffset, length);
            auto* data = slice.data();
            EXPECT_EQ(findFunction(data, target, length), nullptr) << "length=" << length << " startOffset=" << startOffset;

            for (size_t position = 0; position < length; ++position) {
                LaneType saved = slice[position];
                slice[position] = target;
                EXPECT_EQ(findFunction(data, target, length), data + position)
                    << "length=" << length << " startOffset=" << startOffset << " position=" << position;
                slice[position] = saved;
            }
        }
    }
}

template<typename LaneType, typename FindFunction>
static void testFind64LaneFirstMatch(FindFunction findFunction, LaneType target)
{
    auto testPairsInChunk = [&](size_t length, size_t chunkStart, size_t chunkSize) {
        Vector<LaneType> buffer(length, [](size_t i) {
            return static_cast<LaneType>(0x1000 + (i % 100));
        });
        auto* data = buffer.span().data();
        for (size_t first = chunkStart; first < chunkStart + chunkSize; ++first) {
            LaneType savedFirst = buffer[first];
            buffer[first] = target;
            for (size_t second = first + 1; second < chunkStart + chunkSize; ++second) {
                LaneType savedSecond = buffer[second];
                buffer[second] = target;
                EXPECT_EQ(findFunction(data, target, length), data + first)
                    << "length=" << length << " first=" << first << " second=" << second;
                buffer[second] = savedSecond;
            }
            buffer[first] = savedFirst;
        }
    };

    testPairsInChunk(100, 4, 16);
    testPairsInChunk(20, 4, 8);
    testPairsInChunk(100, 84, 8);
    testPairsInChunk(100, 92, 2);
}

TEST(WTF_StringCommon, Find8BoundaryLengths)
{
    testFindBoundaryLengths<uint8_t>([](const uint8_t* pointer, uint8_t character, size_t length) {
        return WTF::find8(pointer, character, length);
    });
}

TEST(WTF_StringCommon, Find16BoundaryLengths)
{
    testFindBoundaryLengths<uint16_t>([](const uint16_t* pointer, uint16_t character, size_t length) {
        return WTF::find16(pointer, character, length);
    });
}

TEST(WTF_StringCommon, Find32BoundaryLengths)
{
    testFindBoundaryLengths<uint32_t>([](const uint32_t* pointer, uint32_t character, size_t length) {
        return WTF::find32(pointer, character, length);
    });
}

TEST(WTF_StringCommon, Find64BoundaryLengths)
{
    auto find64 = [](const uint64_t* pointer, uint64_t value, size_t length) {
        return WTF::find64(pointer, value, length);
    };
    constexpr uint64_t target = 0xBEEF0000BEEFull;
    testFindBoundaryLengths<uint64_t>(find64, target, { 1, 4, 5, 6, 12, 13, 67, 68, 69, 70, 83, 84, 85, 99, 100, 101, 131, 132, 133, 200 });
    testFind64LaneFirstMatch<uint64_t>(find64, target);

    for (uint64_t edgeTarget : std::initializer_list<uint64_t> { 0, UINT64_MAX, 0x0123456789ABCDEFULL }) {
        Vector<uint64_t> buffer(100, [edgeTarget](size_t i) {
            return edgeTarget ^ ((i & 1) ? 1ULL : (1ULL << 32));
        });
        auto* data = buffer.span().data();
        EXPECT_EQ(WTF::find64(data, edgeTarget, buffer.size()), nullptr);

        for (size_t position : { 0u, 3u, 4u, 5u, 11u, 12u, 19u, 20u, 84u, 91u, 92u, 93u, 99u }) {
            uint64_t saved = buffer[position];
            buffer[position] = edgeTarget;
            EXPECT_EQ(WTF::find64(data, edgeTarget, buffer.size()), data + position) << "position=" << position;
            buffer[position] = saved;
        }
    }
}

TEST(WTF_StringCommon, FindDoubleBoundaryLengths)
{
    auto findDouble = [](const double* pointer, double value, size_t length) {
        return WTF::findDouble(pointer, value, length);
    };
    constexpr double target = 12345.5;
    testFindBoundaryLengths<double>(findDouble, target, { 1, 4, 5, 6, 12, 13, 67, 68, 69, 70, 83, 84, 85, 99, 100, 101, 131, 132, 133, 200 });
    testFind64LaneFirstMatch<double>(findDouble, target);

    auto bitsToDouble = [](uint64_t bits) {
        return std::bit_cast<double>(bits);
    };
    double quietNaN = bitsToDouble(0x7ff8000000000000ULL);
    double positiveInfinity = bitsToDouble(0x7ff0000000000000ULL);
    double negativeInfinity = bitsToDouble(0xfff0000000000000ULL);

    Vector<double> buffer(100, [](size_t i) {
        return static_cast<double>(i) + 1.5;
    });
    auto* data = buffer.span().data();

    for (size_t position : { 1u, 4u, 11u, 12u, 19u, 67u, 68u, 84u, 92u, 99u }) {
        double saved = buffer[position];
        buffer[position] = -0.0;
        EXPECT_EQ(WTF::findDouble(data, 0.0, buffer.size()), data + position) << "position=" << position;
        EXPECT_EQ(WTF::findDouble(data, -0.0, buffer.size()), data + position) << "position=" << position;
        buffer[position] = 0.0;
        EXPECT_EQ(WTF::findDouble(data, -0.0, buffer.size()), data + position) << "position=" << position;
        buffer[position] = quietNaN;
        EXPECT_EQ(WTF::findDouble(data, quietNaN, buffer.size()), nullptr) << "position=" << position;
        buffer[position] = positiveInfinity;
        EXPECT_EQ(WTF::findDouble(data, positiveInfinity, buffer.size()), data + position) << "position=" << position;
        EXPECT_EQ(WTF::findDouble(data, negativeInfinity, buffer.size()), nullptr) << "position=" << position;
        buffer[position] = saved;
    }
}

TEST(WTF_StringCommon, StartsWith)
{
    EXPECT_TRUE(WTF::startsWith(u8"Water🍉Melon"_span, "Water"_s));
    EXPECT_FALSE(WTF::startsWith(u8"Water🍉Melon"_span, "water"_s));
    EXPECT_FALSE(WTF::startsWith(u8"🍉WaterMelon🍉"_span, "Water"_s));
    EXPECT_TRUE(WTF::startsWith(u8"🍉WaterMelon🍉"_span, u8"🍉"_span));
    EXPECT_FALSE(WTF::startsWith(u8"Water🍉Melon"_span, u8"🍉"_span));
    EXPECT_TRUE(WTF::startsWith(std::span<const char8_t>(), std::span<const char8_t>()));
    EXPECT_TRUE(WTF::startsWith(std::span<const char8_t>(), u8""_span));
    EXPECT_FALSE(WTF::startsWith(std::span<const char8_t>(), u8"🍉WaterMelon🍉"_span));
    EXPECT_TRUE(WTF::startsWith(u8""_span, std::span<const char8_t>()));
    EXPECT_FALSE(WTF::startsWith(u8""_span, u8"🍉WaterMelon🍉"_span));
    EXPECT_TRUE(WTF::startsWith(u8"🍉"_span, std::span<const char8_t>()));
    EXPECT_FALSE(WTF::startsWith(u8"🍉"_span, u8"🍉WaterMelon🍉"_span));
    EXPECT_TRUE(WTF::startsWith(u8"🍉WaterMelon🍉"_span, u8"🍉WaterMelon🍉"_span));
    EXPECT_TRUE(WTF::startsWith(u8"🍉WaterMelon🍉"_span, std::span<const char8_t>()));
    EXPECT_TRUE(WTF::startsWith(u8"🍉WaterMelon🍉"_span, u8""_span));
    // EXPECT_TRUE(WTF::startsWith(u8"test"_span, "test"_span8)); // This should not compile.
}

TEST(WTF_StringCommon, EndsWith)
{
    EXPECT_TRUE(WTF::endsWith(u8"Water🍉Melon"_span, "Melon"_s));
    EXPECT_FALSE(WTF::endsWith(u8"Water🍉Melon"_span, "melon"_s));
    EXPECT_FALSE(WTF::endsWith(u8"🍉WaterMelon🍉"_span, "Melon"_s));
    EXPECT_TRUE(WTF::endsWith(u8"🍉WaterMelon🍉"_span, u8"🍉"_span));
    EXPECT_FALSE(WTF::endsWith(u8"Water🍉Melon"_span, u8"🍉"_span));
    EXPECT_TRUE(WTF::endsWith(std::span<const char8_t>(), std::span<const char8_t>()));
    EXPECT_TRUE(WTF::endsWith(std::span<const char8_t>(), u8""_span));
    EXPECT_FALSE(WTF::endsWith(std::span<const char8_t>(), u8"🍉WaterMelon🍉"_span));
    EXPECT_TRUE(WTF::endsWith(u8""_span, std::span<const char8_t>()));
    EXPECT_FALSE(WTF::endsWith(u8""_span, u8"🍉WaterMelon🍉"_span));
    EXPECT_TRUE(WTF::endsWith(u8"🍉"_span, std::span<const char8_t>()));
    EXPECT_FALSE(WTF::endsWith(u8"🍉"_span, u8"🍉WaterMelon🍉"_span));
    EXPECT_TRUE(WTF::endsWith(u8"🍉WaterMelon🍉"_span, u8"🍉WaterMelon🍉"_span));
    EXPECT_TRUE(WTF::endsWith(u8"🍉WaterMelon🍉"_span, std::span<const char8_t>()));
    EXPECT_TRUE(WTF::endsWith(u8"🍉WaterMelon🍉"_span, u8""_span));
    // EXPECT_TRUE(WTF::endsWith(u8"test"_span, "test"_span8)); // This should not compile.
}

TEST(WTF_StringCommon, Find)
{
    EXPECT_EQ(WTF::find(u8"Water🍉Melon"_span, "ter"_s), 2UZ);
    EXPECT_EQ(WTF::find(u8"🍉WaterMelon🍉"_span, "ter"_s), 6UZ);
    EXPECT_EQ(WTF::find(u8"Water🍉Melon"_span, u8"🍉"_span), 5UZ);
    EXPECT_EQ(WTF::find(u8"🍉WaterMelon🍉"_span, u8"🍉"_span), 0UZ);
    EXPECT_EQ(WTF::find(std::span<const char8_t>(), std::span<const char8_t>()), 0UZ);
    EXPECT_EQ(WTF::find(std::span<const char8_t>(), u8""_span), 0UZ);
    EXPECT_EQ(WTF::find(std::span<const char8_t>(), u8"🍉WaterMelon🍉"_span), notFound);
    EXPECT_EQ(WTF::find(u8""_span, std::span<const char8_t>()), 0UZ);
    EXPECT_EQ(WTF::find(u8""_span, u8"🍉WaterMelon🍉"_span), notFound);
    EXPECT_EQ(WTF::find(u8"🍉"_span, std::span<const char8_t>()), 0UZ);
    EXPECT_EQ(WTF::find(u8"🍉"_span, u8"🍉WaterMelon🍉"_span), notFound);
    EXPECT_EQ(WTF::find(u8"🍉WaterMelon🍉"_span, u8"🍉WaterMelon🍉"_span), 0UZ);
    EXPECT_EQ(WTF::find(u8"🍉WaterMelon🍉"_span, std::span<const char8_t>()), 0UZ);
    EXPECT_EQ(WTF::find(u8"🍉WaterMelon🍉"_span, u8""_span), 0UZ);
    // EXPECT_NE(WTF::find(u8"test"_span, "test"_span8), notFound); // This should not compile.
}

TEST(WTF_StringCommon, ReverseFind)
{
    EXPECT_EQ(WTF::reverseFind(u8"Water🍉Melon"_span, "ter"_s), 2UZ);
    EXPECT_EQ(WTF::reverseFind(u8"🍉WaterMelon🍉"_span, "ter"_s), 6UZ);
    EXPECT_EQ(WTF::reverseFind(u8"Water🍉Melon"_span, u8"🍉"_span), 5UZ);
    EXPECT_EQ(WTF::reverseFind(u8"🍉WaterMelon🍉"_span, u8"🍉"_span), 14UZ);
    EXPECT_EQ(WTF::reverseFind(std::span<const char8_t>(), std::span<const char8_t>()), 0UZ);
    EXPECT_EQ(WTF::reverseFind(std::span<const char8_t>(), u8""_span), 0UZ);
    EXPECT_EQ(WTF::reverseFind(std::span<const char8_t>(), u8"🍉WaterMelon🍉"_span), notFound);
    EXPECT_EQ(WTF::reverseFind(u8""_span, std::span<const char8_t>()), 0UZ);
    EXPECT_EQ(WTF::reverseFind(u8""_span, u8"🍉WaterMelon🍉"_span), notFound);
    EXPECT_EQ(WTF::reverseFind(u8"🍉"_span, std::span<const char8_t>()), 4UZ);
    EXPECT_EQ(WTF::reverseFind(u8"🍉"_span, u8"🍉WaterMelon🍉"_span), notFound);
    EXPECT_EQ(WTF::reverseFind(u8"🍉WaterMelon🍉"_span, u8"🍉WaterMelon🍉"_span), 0UZ);
    EXPECT_EQ(WTF::reverseFind(u8"🍉WaterMelon🍉"_span, std::span<const char8_t>()), 18UZ);
    EXPECT_EQ(WTF::reverseFind(u8"🍉WaterMelon🍉"_span, u8""_span), 18UZ);
    // EXPECT_NE(WTF::reverseFind(u8"test"_span, "test"_span8), notFound); // This should not compile.
}

TEST(WTF_StringCommon, Contains)
{
    EXPECT_TRUE(WTF::contains(u8"Water🍉Melon"_span, "Water"_s));
    EXPECT_TRUE(WTF::contains(u8"🍉WaterMelon🍉"_span, "Water"_s));
    EXPECT_TRUE(WTF::contains(u8"Water🍉Melon"_span, u8"🍉"_span));
    EXPECT_TRUE(WTF::contains(u8"🍉WaterMelon🍉"_span, u8"🍉"_span));
    EXPECT_FALSE(WTF::contains(u8"Water🍉Melon"_span, "pear"_s));
    EXPECT_FALSE(WTF::contains(u8"🍉WaterMelon🍉"_span, "pear"_s));
    EXPECT_FALSE(WTF::contains(u8"Water🍉Melon"_span, u8"🍈"_span));
    EXPECT_FALSE(WTF::contains(u8"🍉WaterMelon🍉"_span, u8"🍈"_span));
    EXPECT_TRUE(WTF::contains(std::span<const char8_t>(), std::span<const char8_t>()));
    EXPECT_TRUE(WTF::contains(std::span<const char8_t>(), u8""_span));
    EXPECT_FALSE(WTF::contains(std::span<const char8_t>(), u8"🍉WaterMelon🍉"_span));
    EXPECT_TRUE(WTF::contains(u8""_span, std::span<const char8_t>()));
    EXPECT_FALSE(WTF::contains(u8""_span, u8"🍉WaterMelon🍉"_span));
    EXPECT_TRUE(WTF::contains(u8"🍉"_span, std::span<const char8_t>()));
    EXPECT_FALSE(WTF::contains(u8"🍉"_span, u8"🍉WaterMelon🍉"_span));
    EXPECT_TRUE(WTF::contains(u8"🍉WaterMelon🍉"_span, u8"🍉WaterMelon🍉"_span));
    EXPECT_TRUE(WTF::contains(u8"🍉WaterMelon🍉"_span, std::span<const char8_t>()));
    EXPECT_TRUE(WTF::contains(u8"🍉WaterMelon🍉"_span, u8""_span));
    // EXPECT_TRUE(WTF::contains(u8"test"_span, "test"_span8)); // This should not compile.
}

TEST(WTF_StringCommon, StartsWithLettersIgnoringASCIICase)
{
    EXPECT_TRUE(WTF::startsWithLettersIgnoringASCIICase(u8"Water🍉Melon"_span, "water"_s));
    EXPECT_FALSE(WTF::startsWithLettersIgnoringASCIICase(u8"🍉WaterMelon🍉"_span, "water"_s));
    EXPECT_TRUE(WTF::startsWithLettersIgnoringASCIICase(std::span<const char8_t>(), std::span<const char8_t>()));
    EXPECT_TRUE(WTF::startsWithLettersIgnoringASCIICase(std::span<const char8_t>(), u8""_span));
    EXPECT_FALSE(WTF::startsWithLettersIgnoringASCIICase(std::span<const char8_t>(), u8"watermelon"_span));
    EXPECT_TRUE(WTF::startsWithLettersIgnoringASCIICase(u8""_span, std::span<const char8_t>()));
    EXPECT_FALSE(WTF::startsWithLettersIgnoringASCIICase(u8""_span, u8"watermelon"_span));
    EXPECT_TRUE(WTF::startsWithLettersIgnoringASCIICase(u8"Water"_span, std::span<const char8_t>()));
    EXPECT_FALSE(WTF::startsWithLettersIgnoringASCIICase(u8"Water"_span, u8"watermelon"_span));
    EXPECT_TRUE(WTF::startsWithLettersIgnoringASCIICase(u8"WaterMelon"_span, u8"watermelon"_span));
    EXPECT_TRUE(WTF::startsWithLettersIgnoringASCIICase(u8"🍉WaterMelon🍉"_span, std::span<const char8_t>()));
    EXPECT_TRUE(WTF::startsWithLettersIgnoringASCIICase(u8"🍉WaterMelon🍉"_span, u8""_span));
    // EXPECT_TRUE(WTF::startsWithLettersIgnoringASCIICase(u8"test"_span, "test"_span8)); // This should not compile.
}

TEST(WTF_StringCommon, EndsWithLettersIgnoringASCIICase)
{
    EXPECT_TRUE(WTF::endsWithLettersIgnoringASCIICase(u8"Water🍉Melon"_span, "melon"_s));
    EXPECT_FALSE(WTF::endsWithLettersIgnoringASCIICase(u8"🍉WaterMelon🍉"_span, "melon"_s));
    EXPECT_TRUE(WTF::endsWithLettersIgnoringASCIICase(std::span<const char8_t>(), std::span<const char8_t>()));
    EXPECT_TRUE(WTF::endsWithLettersIgnoringASCIICase(std::span<const char8_t>(), u8""_span));
    EXPECT_FALSE(WTF::endsWithLettersIgnoringASCIICase(std::span<const char8_t>(), u8"watermelon"_span));
    EXPECT_TRUE(WTF::endsWithLettersIgnoringASCIICase(u8""_span, std::span<const char8_t>()));
    EXPECT_FALSE(WTF::endsWithLettersIgnoringASCIICase(u8""_span, u8"watermelon"_span));
    EXPECT_TRUE(WTF::endsWithLettersIgnoringASCIICase(u8"Water"_span, std::span<const char8_t>()));
    EXPECT_FALSE(WTF::endsWithLettersIgnoringASCIICase(u8"Water"_span, u8"watermelon"_span));
    EXPECT_TRUE(WTF::endsWithLettersIgnoringASCIICase(u8"WaterMelon"_span, u8"watermelon"_span));
    EXPECT_TRUE(WTF::endsWithLettersIgnoringASCIICase(u8"🍉WaterMelon🍉"_span, std::span<const char8_t>()));
    EXPECT_TRUE(WTF::endsWithLettersIgnoringASCIICase(u8"🍉WaterMelon🍉"_span, u8""_span));
    // EXPECT_TRUE(WTF::endsWithLettersIgnoringASCIICase(u8"test"_span, "test"_span8)); // This should not compile.
}

TEST(WTF_StringCommon, FindIgnoringASCIICase)
{
    EXPECT_EQ(WTF::findIgnoringASCIICase(u8"Water🍉Melon"_span, "water"_s), 0UZ);
    EXPECT_EQ(WTF::findIgnoringASCIICase(u8"🍉WaterMelon🍉"_span, "water"_s), 4UZ);
    EXPECT_EQ(WTF::findIgnoringASCIICase(u8"Water🍉Melon"_span, u8"🍉"_span), 5UZ);
    EXPECT_EQ(WTF::findIgnoringASCIICase(u8"🍉WaterMelon🍉"_span, u8"🍉"_span), 0UZ);
    EXPECT_EQ(WTF::findIgnoringASCIICase(std::span<const char8_t>(), std::span<const char8_t>()), 0UZ);
    EXPECT_EQ(WTF::findIgnoringASCIICase(std::span<const char8_t>(), u8""_span), 0UZ);
    EXPECT_EQ(WTF::findIgnoringASCIICase(std::span<const char8_t>(), u8"🍉WaterMelon🍉"_span), notFound);
    EXPECT_EQ(WTF::findIgnoringASCIICase(u8""_span, std::span<const char8_t>()), 0UZ);
    EXPECT_EQ(WTF::findIgnoringASCIICase(u8""_span, u8"🍉WaterMelon🍉"_span), notFound);
    EXPECT_EQ(WTF::findIgnoringASCIICase(u8"🍉"_span, std::span<const char8_t>()), 0UZ);
    EXPECT_EQ(WTF::findIgnoringASCIICase(u8"🍉"_span, u8"🍉WaterMelon🍉"_span), notFound);
    EXPECT_EQ(WTF::findIgnoringASCIICase(u8"🍉Watermelon🍉"_span, u8"🍉WaterMelon🍉"_span), 0UZ);
    EXPECT_EQ(WTF::findIgnoringASCIICase(u8"🍉Watermelon🍉"_span, u8"🍉WaterMelon🍉"_span, 5UZ), notFound);
    EXPECT_EQ(WTF::findIgnoringASCIICase(u8"🍉Watermelon🍉"_span, std::span<const char8_t>()), 0UZ);
    EXPECT_EQ(WTF::findIgnoringASCIICase(u8"🍉Watermelon🍉"_span, u8""_span), 0UZ);
    // EXPECT_NE(WTF::findIgnoringASCIICase(u8"test"_span, "test"_span8), notFound); // This should not compile.
}

TEST(WTF_StringCommon, ContainsIgnoringASCIICase)
{
    EXPECT_TRUE(WTF::containsIgnoringASCIICase(u8"Water🍉Melon"_span, "melon"_s));
    EXPECT_TRUE(WTF::containsIgnoringASCIICase(u8"🍉WaterMelon🍉"_span, "melon"_s));
    EXPECT_TRUE(WTF::containsIgnoringASCIICase(u8"Water🍉Melon"_span, u8"🍉"_span));
    EXPECT_TRUE(WTF::containsIgnoringASCIICase(u8"🍉WaterMelon🍉"_span, u8"🍉"_span));
    EXPECT_TRUE(WTF::containsIgnoringASCIICase(std::span<const char8_t>(), std::span<const char8_t>()));
    EXPECT_TRUE(WTF::containsIgnoringASCIICase(std::span<const char8_t>(), u8""_span));
    EXPECT_FALSE(WTF::containsIgnoringASCIICase(std::span<const char8_t>(), u8"🍉WaterMelon🍉"_span));
    EXPECT_TRUE(WTF::containsIgnoringASCIICase(u8""_span, std::span<const char8_t>()));
    EXPECT_FALSE(WTF::containsIgnoringASCIICase(u8""_span, u8"🍉WaterMelon🍉"_span));
    EXPECT_TRUE(WTF::containsIgnoringASCIICase(u8"🍉"_span, std::span<const char8_t>()));
    EXPECT_FALSE(WTF::containsIgnoringASCIICase(u8"🍉"_span, u8"🍉WaterMelon🍉"_span));
    EXPECT_TRUE(WTF::containsIgnoringASCIICase(u8"🍉Watermelon🍉"_span, u8"🍉WaterMelon🍉"_span));
    EXPECT_TRUE(WTF::containsIgnoringASCIICase(u8"🍉Watermelon🍉"_span, std::span<const char8_t>()));
    EXPECT_TRUE(WTF::containsIgnoringASCIICase(u8"🍉Watermelon🍉"_span, u8""_span));
    // EXPECT_TRUE(WTF::containsIgnoringASCIICase(u8"test"_span, "test"_span8)); // This should not compile.
}

TEST(WTF_StringCommon, CharactersAreAllASCII)
{
    EXPECT_TRUE(WTF::charactersAreAllASCII(u8"Test"_span));
    EXPECT_FALSE(WTF::charactersAreAllASCII(u8"🍉"_span));
    EXPECT_TRUE(WTF::charactersAreAllASCII(std::span<const char8_t>()));
    EXPECT_TRUE(WTF::charactersAreAllASCII(u8""_span));
}

TEST(WTF_StringCommon, CharactersAreAllLatin1)
{
    // Latin1Character overload — always true.
    EXPECT_TRUE(WTF::charactersAreAllLatin1(std::span<const Latin1Character>()));
    {
        std::array<Latin1Character, 3> buf { 0x00, 0x80, 0xFF };
        EXPECT_TRUE(WTF::charactersAreAllLatin1(std::span<const Latin1Character> { buf }));
    }

    // char16_t overload — cover every size regime of the SIMD scan:
    //   - empty (no iters, no tail)
    //   - size < 8 (only scalar tail)
    //   - size == 8 (one SIMD iter, empty tail)
    //   - size 9..15 (one SIMD iter + scalar tail)
    //   - size 16, 64, 128 (many SIMD iters + varying tail)
    // In each regime, verify both the all-Latin1 and has-non-Latin1 cases, and
    // that a single non-Latin1 char is detected at the start, middle, and end.

    EXPECT_TRUE(WTF::charactersAreAllLatin1(std::span<const char16_t>()));

    auto checkSize = [](size_t size) {
        Vector<char16_t> buf(size, [](size_t i) {
            // Full Latin1 range including 0x80..0xFF (which differentiate Latin1 from ASCII).
            return static_cast<char16_t>(i & 0xFF);
        });

        // All-Latin1.
        EXPECT_TRUE(WTF::charactersAreAllLatin1(buf.span())) << "size=" << size;

        if (!size)
            return;

        // Non-Latin1 at every single position — covers SIMD first/last iter,
        // chunk tail, scalar tail, depending on size.
        for (size_t poison : { size_t { 0 }, size / 2, size - 1 }) {
            auto corrupted = buf;
            corrupted[poison] = static_cast<char16_t>(0x0100); // first non-Latin1 code point
            EXPECT_FALSE(WTF::charactersAreAllLatin1(corrupted.span()))
                << "size=" << size << " poison=" << poison;

            corrupted[poison] = static_cast<char16_t>(0x4E2D); // CJK — tests upper bits too
            EXPECT_FALSE(WTF::charactersAreAllLatin1(corrupted.span()))
                << "size=" << size << " poison=" << poison << " (CJK)";

            corrupted[poison] = static_cast<char16_t>(0xFFFF); // highest code unit
            EXPECT_FALSE(WTF::charactersAreAllLatin1(corrupted.span()))
                << "size=" << size << " poison=" << poison << " (0xFFFF)";
        }
    };

    for (size_t size : { 1, 3, 7, 8, 9, 15, 16, 17, 31, 32, 63, 64, 65, 127, 128, 129 })
        checkSize(size);
}

TEST(WTF_StringCommon, CopyElements8To16)
{
    constexpr unsigned guard = 0xa55a;

    for (size_t length = 0; length <= 160; ++length) {
        for (size_t sourceOffset = 0; sourceOffset < 9; ++sourceOffset) {
            for (size_t destinationOffset = 0; destinationOffset < 9; ++destinationOffset) {
                Vector<Latin1Character> source(sourceOffset + length);
                for (size_t i = 0; i < source.size(); ++i)
                    source[i] = static_cast<Latin1Character>(0xff - 7 * i);

                Vector<char16_t> destination(FillWith { }, destinationOffset + length + 64, static_cast<char16_t>(guard));

                WTF::copyElements(destination.mutableSpan().subspan(destinationOffset), source.span().subspan(sourceOffset));

                for (size_t i = 0; i < destination.size(); ++i) {
                    bool isCopied = i >= destinationOffset && i < destinationOffset + length;
                    unsigned expected = isCopied ? static_cast<unsigned>(source[sourceOffset + i - destinationOffset]) : guard;
                    ASSERT_EQ(static_cast<unsigned>(destination[i]), expected)
                        << "length=" << length << " sourceOffset=" << sourceOffset << " destinationOffset=" << destinationOffset << " i=" << i;
                }
            }
        }
    }
}

TEST(WTF_StringCommon, CopyElements64To8)
{
    Vector<uint8_t> destination;
    destination.resize(4096);

    Vector<uint64_t> source(ReserveCapacityTag { }, 4096);
    for (unsigned i = 0; i < 4096; ++i)
        source.append(i);

    WTF::copyElements(destination.mutableSpan(), source.span());
    for (unsigned i = 0; i < 4096; ++i)
        EXPECT_EQ(destination[i], static_cast<uint8_t>(i));
}

TEST(WTF_StringCommon, CopyElements64To16)
{
    Vector<uint16_t> destination;
    destination.resize(4096 + 4 + 4096);

    Vector<uint64_t> source(ReserveCapacityTag { }, 4096 + 4 + 4096);
    for (unsigned i = 0; i < 4096; ++i)
        source.append(i);
    source.append(0xffff);
    source.append(0x10000);
    source.append(UINT64_MAX);
    source.append(0x7fff);
    for (unsigned i = 0; i < 4096; ++i)
        source.append(i);

    WTF::copyElements(destination.mutableSpan(), source.span());
    for (unsigned i = 0; i < 4096; ++i)
        EXPECT_EQ(destination[i], static_cast<uint16_t>(i));
    EXPECT_EQ(destination[4096 + 0], 0xffffU);
    EXPECT_EQ(destination[4096 + 1], 0x0000U);
    EXPECT_EQ(destination[4096 + 2], 0xffffU);
    EXPECT_EQ(destination[4096 + 3], 0x7fffU);
    for (unsigned i = 0; i < 4096; ++i)
        EXPECT_EQ(destination[4096 + 4 + i], static_cast<uint16_t>(i));
}

TEST(WTF_StringCommon, CopyElements64To32)
{
    Vector<uint32_t> destination;
    destination.resize(4096 + 4 + 4096);

    Vector<uint64_t> source(ReserveCapacityTag { }, 4096 + 4 + 4096);
    for (unsigned i = 0; i < 4096; ++i)
        source.append(i);
    source.append(0xffffffffU);
    source.append(0x100000000ULL);
    source.append(UINT64_MAX);
    source.append(0x7fffffffU);
    for (unsigned i = 0; i < 4096; ++i)
        source.append(i);

    WTF::copyElements(destination.mutableSpan(), source.span());
    for (unsigned i = 0; i < 4096; ++i)
        EXPECT_EQ(destination[i], static_cast<uint32_t>(i));
    EXPECT_EQ(destination[4096 + 0], 0xffffffffU);
    EXPECT_EQ(destination[4096 + 1], 0x00000000U);
    EXPECT_EQ(destination[4096 + 2], 0xffffffffU);
    EXPECT_EQ(destination[4096 + 3], 0x7fffffffU);
    for (unsigned i = 0; i < 4096; ++i)
        EXPECT_EQ(destination[4096 + 4 + i], static_cast<uint32_t>(i));
}

TEST(WTF_StringCommon, CopyElements32To16)
{
    Vector<uint16_t> destination;
    destination.resize(4096 + 4 + 4096);

    Vector<uint32_t> source(ReserveCapacityTag { }, 4096 + 4 + 4096);
    for (unsigned i = 0; i < 4096; ++i)
        source.append(i);
    source.append(0xffff);
    source.append(0x10000);
    source.append(UINT32_MAX);
    source.append(0x7fff);
    for (unsigned i = 0; i < 4096; ++i)
        source.append(i);

    WTF::copyElements(destination.mutableSpan(), source.span());
    for (unsigned i = 0; i < 4096; ++i)
        EXPECT_EQ(destination[i], static_cast<uint16_t>(i));
    EXPECT_EQ(destination[4096 + 0], 0xffffU);
    EXPECT_EQ(destination[4096 + 1], 0x0000U);
    EXPECT_EQ(destination[4096 + 2], 0xffffU);
    EXPECT_EQ(destination[4096 + 3], 0x7fffU);
    for (unsigned i = 0; i < 4096; ++i)
        EXPECT_EQ(destination[4096 + 4 + i], static_cast<uint16_t>(i));
}

TEST(WTF_StringCommon, CharactersContain8)
{
    {
        Vector<Latin1Character> source;
        EXPECT_FALSE((charactersContain<Latin1Character, 0>(source.span())));
        EXPECT_FALSE((charactersContain<Latin1Character, 0, 1>(source.span())));
        EXPECT_FALSE((charactersContain<Latin1Character, 0, 1, 2>(source.span())));
    }

    {
        Vector<Latin1Character> source;
        for (unsigned i = 0; i < 15; ++i)
            source.append(i);
        EXPECT_TRUE((charactersContain<Latin1Character, 0>(source.span())));
        EXPECT_TRUE((charactersContain<Latin1Character, 1>(source.span())));
        EXPECT_TRUE((charactersContain<Latin1Character, 2>(source.span())));
        EXPECT_TRUE((charactersContain<Latin1Character, 2, 3>(source.span())));
        EXPECT_TRUE((charactersContain<Latin1Character, 16, 14>(source.span())));
        EXPECT_FALSE((charactersContain<Latin1Character, 16>(source.span())));
        EXPECT_FALSE((charactersContain<Latin1Character, 16, 15>(source.span())));
        EXPECT_FALSE((charactersContain<Latin1Character, 16, 15, 17>(source.span())));
        EXPECT_FALSE((charactersContain<Latin1Character, 16, 15, 17, 18>(source.span())));
        EXPECT_FALSE((charactersContain<Latin1Character, 0x81>(source.span())));
        EXPECT_FALSE((charactersContain<Latin1Character, 0x81, 0x82>(source.span())));
    }

    {
        Vector<Latin1Character> source;
        for (unsigned i = 0; i < 250; ++i) {
            if (i & 0x1)
                source.append(i);
        }
        EXPECT_FALSE((charactersContain<Latin1Character, 0>(source.span())));
        EXPECT_FALSE((charactersContain<Latin1Character, 0>(source.span())));
        EXPECT_FALSE((charactersContain<Latin1Character, 0xff>(source.span())));
        EXPECT_TRUE((charactersContain<Latin1Character, 0x81>(source.span())));
        EXPECT_FALSE((charactersContain<Latin1Character, 250>(source.span())));
        EXPECT_TRUE((charactersContain<Latin1Character, 249>(source.span())));
    }
}

TEST(WTF_StringCommon, CharactersContain16)
{
    {
        Vector<char16_t> source;
        EXPECT_FALSE((charactersContain<char16_t, 0>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 0, 1>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 0, 1, 2>(source.span())));
    }

    {
        Vector<char16_t> source;
        for (unsigned i = 0; i < 15; ++i)
            source.append(i);
        EXPECT_TRUE((charactersContain<char16_t, 0>(source.span())));
        EXPECT_TRUE((charactersContain<char16_t, 1>(source.span())));
        EXPECT_TRUE((charactersContain<char16_t, 2>(source.span())));
        EXPECT_TRUE((charactersContain<char16_t, 2, 3>(source.span())));
        EXPECT_TRUE((charactersContain<char16_t, 16, 14>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 16>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 16, 15>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 16, 15, 17>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 16, 15, 17, 18>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 0x81>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 0x81, 0x82>(source.span())));
    }

    {
        Vector<char16_t> source;
        for (unsigned i = 0; i < 250; ++i) {
            if (i & 0x1)
                source.append(i);
        }
        EXPECT_FALSE((charactersContain<char16_t, 0>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 0xff>(source.span())));
        EXPECT_TRUE((charactersContain<char16_t, 0x81>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 250>(source.span())));
        EXPECT_TRUE((charactersContain<char16_t, 249>(source.span())));
        EXPECT_TRUE((charactersContain<char16_t, 0, 249>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 0x101>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 0x1001>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 0x1001, 0x1001>(source.span())));
    }

    {
        Vector<char16_t> source;
        for (unsigned i = 0; i < 250; ++i) {
            if (i & 0x1)
                source.append(i + 0x1000);
        }
        EXPECT_FALSE((charactersContain<char16_t, 0>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 0>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 0xff>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 0x81>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 250>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 249>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 0x101>(source.span())));
        EXPECT_TRUE((charactersContain<char16_t, 0x1001>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 0x1000>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 0x1100>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 0x1000 + 256>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 0x1000 + 250>(source.span())));
        EXPECT_TRUE((charactersContain<char16_t, 0x1000 + 249>(source.span())));
        EXPECT_TRUE((charactersContain<char16_t, 0x1000 + 249, 0>(source.span())));
        EXPECT_FALSE((charactersContain<char16_t, 0x1000 + 250, 0>(source.span())));
    }
}

TEST(WTF_StringCommon, CountMatchedCharacters8)
{
    {
        Vector<Latin1Character> source;
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 0)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 1)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 2)), 0U);
    }

    {
        Vector<Latin1Character> source;
        for (unsigned i = 0; i < 15; ++i)
            source.append(i);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 0)), 1U);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 1)), 1U);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 2)), 1U);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 3)), 1U);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 14)), 1U);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 15)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 16)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 17)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 18)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 0x81)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 0x82)), 0U);
    }

    {
        Vector<Latin1Character> source;
        for (unsigned i = 0; i < 250; ++i) {
            if (i & 0x1)
                source.append(i);
        }
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 0)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 1)), 1U);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 0xff)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 0x81)), 1U);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 250)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 249)), 1U);
    }

    {
        Vector<Latin1Character> source;
        for (unsigned c = 0; c < 1024; ++c) {
            for (unsigned i = 0; i < 250; ++i) {
                if (i & 0x1)
                    source.append(i);
            }
        }
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 0)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 1)), 1024U);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 0xff)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 0x81)), 1024U);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 250)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 249)), 1024U);
    }

    {
        Vector<Latin1Character> source;
        for (unsigned c = 0; c < 1024; ++c) {
            for (unsigned i = 0; i < 250; ++i)
                source.append(1);
        }
        source.append(1);
        source.append(1);
        source.append(1);

        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 0)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 1)), source.size());
        EXPECT_EQ((WTF::countMatchedCharacters<Latin1Character>(source.span(), 0x81)), 0U);
    }
}

TEST(WTF_StringCommon, CountMatchedCharacters16)
{
    {
        Vector<char16_t> source;
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 0)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 1)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 2)), 0U);
    }

    {
        Vector<char16_t> source;
        for (unsigned i = 0; i < 15; ++i)
            source.append(i);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 0)), 1U);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 1)), 1U);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 2)), 1U);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 3)), 1U);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 14)), 1U);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 15)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 16)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 17)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 18)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 0x81)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 0x82)), 0U);
    }

    {
        Vector<char16_t> source;
        for (unsigned i = 0; i < 250; ++i) {
            if (i & 0x1)
                source.append(i);
        }
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 0)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 1)), 1U);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 0xff)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 0x81)), 1U);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 250)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 249)), 1U);
    }

    {
        Vector<char16_t> source;
        for (unsigned c = 0; c < 1024; ++c) {
            for (unsigned i = 0; i < 250; ++i) {
                if (i & 0x1)
                    source.append(i);
            }
        }
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 0)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 1)), 1024U);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 0xff)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 0x81)), 1024U);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 250)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 249)), 1024U);
    }

    {
        Vector<char16_t> source;
        for (unsigned c = 0; c < 0xffff; ++c) {
            for (unsigned i = 0; i < 250; ++i)
                source.append(1);
        }
        source.append(1);
        source.append(1);
        source.append(1);

        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 0)), 0U);
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 1)), source.size());
        EXPECT_EQ((WTF::countMatchedCharacters<char16_t>(source.span(), 0x81)), 0U);
    }
}

class CopyElementsDoubleToFloatTest : public testing::Test {
protected:
    void testConversion(size_t length)
    {
        // Allocate source and destination.
        Vector<double> source(length);
        Vector<float> destination(length);

        // Initialize source with test data.
        for (size_t i = 0; i < length; ++i)
            source[i] = static_cast<double>(i) * 1.5 + 0.25;

        // Perform conversion.
        WTF::copyElements(std::span<float>(destination), std::span<const double>(source));

        // Verify results.
        for (size_t i = 0; i < length; ++i) {
            float expected = static_cast<float>(source[i]);
            EXPECT_FLOAT_EQ(destination[i], expected)
                << "Mismatch at index " << i << " for length " << length;
        }
    }
};

TEST_F(CopyElementsDoubleToFloatTest, VerySmallSizes)
{
    // Test sizes smaller than SIMD width.
    for (size_t length = 1; length < 8; ++length)
        testConversion(length);
}

TEST_F(CopyElementsDoubleToFloatTest, ExactlySIMDWidth)
{
    // Test exactly 8 elements (one SIMD iteration).
    testConversion(8);
}

TEST_F(CopyElementsDoubleToFloatTest, JustAboveSIMDWidth)
{
    // Test 9-15 elements (one SIMD iteration + scalar remainder).
    for (size_t length = 9; length < 16; ++length)
        testConversion(length);
}

TEST_F(CopyElementsDoubleToFloatTest, ExactlyTwoSIMDIterations)
{
    // Test exactly 16 elements (two SIMD iterations).
    testConversion(16);
}

TEST_F(CopyElementsDoubleToFloatTest, MediumSizes)
{
    // Test various medium sizes.
    Vector<size_t> sizes = { 17, 20, 24, 31, 32, 48, 63, 64, 96, 127, 128 };
    for (size_t length : sizes)
        testConversion(length);
}

TEST_F(CopyElementsDoubleToFloatTest, LargeSizes)
{
    // Test large sizes.
    Vector<size_t> sizes = { 192, 256, 512, 1024, 2048, 4096 };
    for (size_t length : sizes)
        testConversion(length);
}

TEST_F(CopyElementsDoubleToFloatTest, EdgeCasesAroundSIMDBoundaries)
{
    // Test specifically around multiples of 8 (SIMD width).
    Vector<size_t> sizes = { 7, 8, 9, 15, 16, 17, 23, 24, 25, 31, 32, 33 };
    for (size_t length : sizes)
        testConversion(length);
}

TEST_F(CopyElementsDoubleToFloatTest, SpecialValues)
{
    size_t length = 16;
    Vector<double> source(length);
    Vector<float> destination(length);

    // Test special floating point values.
    source[0] = 0.0;
    source[1] = -0.0;
    source[2] = 1.0;
    source[3] = -1.0;
    source[4] = std::numeric_limits<double>::infinity();
    source[5] = -std::numeric_limits<double>::infinity();
    source[6] = std::numeric_limits<double>::quiet_NaN();
    source[7] = std::numeric_limits<double>::max();
    source[8] = std::numeric_limits<double>::min();
    source[9] = std::numeric_limits<double>::lowest();
    source[10] = std::numeric_limits<double>::epsilon();
    source[11] = std::numeric_limits<double>::denorm_min();
    source[12] = 3.14159265358979323846;
    source[13] = 2.71828182845904523536;
    source[14] = 1.41421356237309504880;
    source[15] = 1.61803398874989484820;

    WTF::copyElements(std::span<float>(destination), std::span<const double>(source));

    // Verify special values.
    EXPECT_EQ(destination[0], 0.0f);
    EXPECT_EQ(destination[1], -0.0f);
    EXPECT_EQ(destination[2], 1.0f);
    EXPECT_EQ(destination[3], -1.0f);
    EXPECT_TRUE(std::isinf(destination[4]) && destination[4] > 0);
    EXPECT_TRUE(std::isinf(destination[5]) && destination[5] < 0);
    EXPECT_TRUE(std::isnan(destination[6]));
    EXPECT_EQ(destination[7], std::numeric_limits<float>::infinity()); // Overflow to inf.
    EXPECT_EQ(destination[8], 0.0f); // Underflows to zero.
    EXPECT_FALSE(std::signbit(destination[8])); // But should be positive zero.
    EXPECT_LT(destination[9], 0.0f); // Should be negative.

    // Check mathematical constants (with appropriate tolerance).
    EXPECT_NEAR(destination[12], 3.14159265f, 1e-6f);
    EXPECT_NEAR(destination[13], 2.71828183f, 1e-6f);
    EXPECT_NEAR(destination[14], 1.41421356f, 1e-6f);
    EXPECT_NEAR(destination[15], 1.61803399f, 1e-6f);
}

TEST_F(CopyElementsDoubleToFloatTest, PrecisionLoss)
{
    size_t length = 8;
    Vector<double> source(length);
    Vector<float> destination(length);

    // Test values that will lose precision when converted to float.
    source[0] = 1.0000000001; // Extra precision lost.
    source[1] = 1234567890.123456789; // Large number.
    source[2] = 0.123456789012345; // Many decimal places.
    source[3] = 1e-40; // Very small number.
    source[4] = 1e40; // Very large number.
    source[5] = 9007199254740992.0; // 2^53, exact in double.
    source[6] = 16777217.0; // 2^24 + 1, loses precision in float.
    source[7] = 0.1 + 0.2; // Classic floating point issue.

    WTF::copyElements(std::span<float>(destination), std::span<const double>(source));

    // Verify conversions (with appropriate tolerance for precision loss).
    for (size_t i = 0; i < length; ++i) {
        float expected = static_cast<float>(source[i]);
        EXPECT_FLOAT_EQ(destination[i], expected) << "Mismatch at index " << i;
    }
}

TEST_F(CopyElementsDoubleToFloatTest, StressTestMultipleIterations)
{
    // Stress test: run many conversions to catch any memory corruption.
    for (int iteration = 0; iteration < 100; ++iteration) {
        for (size_t length = 1; length <= 32; ++length) {
            Vector<double> source(length);
            Vector<float> destination(length);

            for (size_t i = 0; i < length; ++i)
                source[i] = static_cast<double>(iteration * 100 + i);

            WTF::copyElements(std::span<float>(destination), std::span<const double>(source));

            for (size_t i = 0; i < length; ++i) {
                EXPECT_FLOAT_EQ(destination[i], static_cast<float>(source[i]))
                    << "Iteration " << iteration << ", length " << length << ", index " << i;
            }
        }
    }
}

TEST_F(CopyElementsDoubleToFloatTest, AlignmentVariations)
{
    // Test with different alignments to ensure SIMD code handles unaligned data.
    size_t baseLength = 32;
    Vector<double> largeSource(baseLength + 8);
    Vector<float> largeDest(baseLength + 8);

    // Initialize.
    for (size_t i = 0; i < largeSource.size(); ++i)
        largeSource[i] = static_cast<double>(i) * 0.5;

    // Test with different offsets (different alignments).
    for (size_t offset = 0; offset < 8; ++offset) {
        std::span<const double> sourceSpan(largeSource.subspan(offset).data(), baseLength);
        std::span<float> destSpan(largeDest.mutableSpan().subspan(offset).data(), baseLength);

        WTF::copyElements(destSpan, sourceSpan);

        for (size_t i = 0; i < baseLength; ++i) {
            EXPECT_FLOAT_EQ(destSpan[i], static_cast<float>(sourceSpan[i]))
                << "Offset " << offset << ", index " << i;
        }
    }
}

} // namespace
