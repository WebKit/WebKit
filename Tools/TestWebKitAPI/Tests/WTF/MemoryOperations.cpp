/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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
#include <wtf/MemoryOperations.h>

#include <array>

WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN

namespace TestWebKitAPI {

static constexpr size_t bufferSize = 512;
static constexpr size_t maxCount = 300;
static constexpr size_t maxOffset = 17;

// Keeps the compiler from seeing a constant count, so the runtime size dispatch is what runs.
static NEVER_INLINE size_t opaque(size_t value)
{
    return value;
}

static uint8_t patternByte(size_t index)
{
    return static_cast<uint8_t>(index * 131 + 7);
}

using Buffer = std::array<uint8_t, bufferSize>;

static void fillPattern(Buffer& buffer, size_t seed)
{
    for (size_t i = 0; i < buffer.size(); ++i)
        buffer[i] = patternByte(i + seed);
}

TEST(WTF_MemoryOperations, Copy)
{
    Buffer source;
    fillPattern(source, 0);
    for (size_t count = 0; count <= maxCount; ++count) {
        for (size_t sourceOffset = 0; sourceOffset < maxOffset; sourceOffset += 3) {
            for (size_t destinationOffset = 0; destinationOffset < maxOffset; ++destinationOffset) {
                Buffer destination;
                fillPattern(destination, 1000);
                Buffer expected = destination;
                for (size_t i = 0; i < count; ++i)
                    expected[destinationOffset + i] = source[sourceOffset + i];
                memoryCopy(destination.data() + destinationOffset, source.data() + sourceOffset, opaque(count));
                EXPECT_TRUE(destination == expected) << "count " << count << " sourceOffset " << sourceOffset << " destinationOffset " << destinationOffset;
            }
        }
    }
}

TEST(WTF_MemoryOperations, Move)
{
    constexpr size_t base = 160;
    for (size_t count = 0; count <= maxCount - base; ++count) {
        for (ptrdiff_t delta = -140; delta <= 140; ++delta) {
            Buffer buffer;
            fillPattern(buffer, 0);
            Buffer expected = buffer;
            for (size_t i = 0; i < count; ++i)
                expected[base + delta + i] = buffer[base + i];
            memoryMove(buffer.data() + base + delta, buffer.data() + base, opaque(count));
            EXPECT_TRUE(buffer == expected) << "count " << count << " delta " << delta;
        }
    }
}

TEST(WTF_MemoryOperations, Set)
{
    for (int byte : { 0, 0xa5, 0xff }) {
        for (size_t count = 0; count <= maxCount; ++count) {
            for (size_t offset = 0; offset < maxOffset; ++offset) {
                Buffer destination;
                fillPattern(destination, 0);
                Buffer expected = destination;
                for (size_t i = 0; i < count; ++i)
                    expected[offset + i] = static_cast<uint8_t>(byte);
                memorySet(destination.data() + offset, opaque(byte), opaque(count));
                EXPECT_TRUE(destination == expected) << "byte " << byte << " count " << count << " offset " << offset;
            }
        }
    }
}

TEST(WTF_MemoryOperations, ConstantCount)
{
    Buffer source;
    fillPattern(source, 0);
    Buffer destination;
    fillPattern(destination, 1000);
    Buffer expected = destination;

    memoryCopy(destination.data() + 1, source.data() + 3, 7);
    for (size_t i = 0; i < 7; ++i)
        expected[1 + i] = source[3 + i];
    memoryCopy(destination.data() + 20, source.data() + 5, 200);
    for (size_t i = 0; i < 200; ++i)
        expected[20 + i] = source[5 + i];
    memorySet(destination.data() + 300, 0x5a, 33);
    for (size_t i = 0; i < 33; ++i)
        expected[300 + i] = 0x5a;
    memoryMove(destination.data() + 21, destination.data() + 20, 24);
    for (size_t i = 24; i--;)
        expected[21 + i] = expected[20 + i];
    memoryMove(destination.data() + 3, destination.data() + 10, 127);
    for (size_t i = 0; i < 127; ++i)
        expected[3 + i] = expected[10 + i];
    memoryMove(destination.data() + 150, destination.data() + 140, 200);
    for (size_t i = 200; i--;)
        expected[150 + i] = expected[140 + i];
    EXPECT_TRUE(destination == expected);
}

template<size_t minimumCount, size_t maximumCount>
static void testBoundedCopyAndFill()
{
    Buffer source;
    fillPattern(source, 0);
    for (size_t count = minimumCount; count <= maximumCount; ++count) {
        for (size_t offset = 0; offset < maxOffset; ++offset) {
            Buffer destination;
            fillPattern(destination, 1000);
            Buffer expected = destination;
            for (size_t i = 0; i < count; ++i)
                expected[offset + i] = source[offset * 2 + i];
            WTF::copySmallMemory<minimumCount, maximumCount>(destination.data() + offset, source.data() + offset * 2, opaque(count));
            EXPECT_TRUE(destination == expected) << "copy [" << minimumCount << ", " << maximumCount << "] count " << count << " offset " << offset;

            for (size_t i = 0; i < count; ++i)
                expected[offset + i] = 0x3c;
            WTF::fillSmallMemory<minimumCount, maximumCount>(destination.data() + offset, 0x3c, opaque(count));
            EXPECT_TRUE(destination == expected) << "fill [" << minimumCount << ", " << maximumCount << "] count " << count << " offset " << offset;
        }
    }
}

TEST(WTF_MemoryOperations, BoundedSmallMemory)
{
    testBoundedCopyAndFill<0, 3>();
    testBoundedCopyAndFill<0, 128>();
    testBoundedCopyAndFill<1, 1>();
    testBoundedCopyAndFill<2, 3>();
    testBoundedCopyAndFill<2, 32>();
    testBoundedCopyAndFill<4, 7>();
    testBoundedCopyAndFill<4, 128>();
    testBoundedCopyAndFill<8, 16>();
    testBoundedCopyAndFill<9, 40>();
    testBoundedCopyAndFill<17, 64>();
    testBoundedCopyAndFill<33, 64>();
    testBoundedCopyAndFill<40, 100>();
    testBoundedCopyAndFill<65, 128>();
    testBoundedCopyAndFill<128, 128>();
}

} // namespace TestWebKitAPI

WTF_ALLOW_UNSAFE_BUFFER_USAGE_END
