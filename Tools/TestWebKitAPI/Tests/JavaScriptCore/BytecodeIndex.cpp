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

#include <JavaScriptCore/BytecodeIndex.h>

#ifndef RC_REMOVE_SEC_ACCEL_4

namespace TestWebKitAPI {

using JSC::BytecodeIndex;

// Verify that an offset up to and including maxOffset survives a round trip through
// BytecodeIndex at every checkpoint.
TEST(JavaScriptCore_BytecodeIndex, OffsetRoundTripsAtEveryCheckpoint)
{
    // The bits representing the top checkpoint of this offset are the same as the offset part
    // of deletedValue. The validity check must not be confused by this overlap.
    const uint32_t offsetAliasingDeletedValueOffset =
        BytecodeIndex::deletedValue().offset() >> BytecodeIndex::checkpointShift;

    for (uint32_t offset : { 0u, offsetAliasingDeletedValueOffset, BytecodeIndex::maxOffset - 1, BytecodeIndex::maxOffset }) {
        for (JSC::Checkpoint checkpoint = 0; checkpoint < BytecodeIndex::numberOfCheckpoints; ++checkpoint) {
            BytecodeIndex index(offset, checkpoint);
            EXPECT_EQ(offset, index.offset());
            EXPECT_EQ(checkpoint, index.checkpoint());
            EXPECT_TRUE(!!index);
            EXPECT_FALSE(index.isHashTableDeletedValue());
            EXPECT_EQ(index, BytecodeIndex::fromBits(index.asBits()));
            EXPECT_EQ(index, BytecodeIndex(offset).withCheckpoint(checkpoint));
        }
    }
}

TEST(JavaScriptCore_BytecodeIndex, OffsetPastMaxOffsetIsNotValid)
{
    // One past maxOffset is not usable because its two higher checkpoints overlap
    // the invalid and deleted bit patterns.
    uint32_t tooLarge = BytecodeIndex::maxOffset + 1;
    EXPECT_EQ(BytecodeIndex().asBits(),
        tooLarge << BytecodeIndex::checkpointShift | BytecodeIndex::checkpointMask);
    EXPECT_EQ(BytecodeIndex(WTF::HashTableDeletedValue).asBits(),
        tooLarge << BytecodeIndex::checkpointShift | (BytecodeIndex::checkpointMask - 1));

    // Its two lower checkpoints do not overlap anything reserved, but the offset is still out of
    // range, so validity has to be decided on the offset rather than on the bit pattern. fromBits
    // because the constructor asserts validity.
    for (JSC::Checkpoint checkpoint = 0; checkpoint < BytecodeIndex::numberOfCheckpoints; ++checkpoint)
        EXPECT_FALSE(!!BytecodeIndex::fromBits(tooLarge << BytecodeIndex::checkpointShift | checkpoint));
}

TEST(JavaScriptCore_BytecodeIndex, ReservedBitsAreNotValid)
{
    EXPECT_FALSE(!!BytecodeIndex());
    EXPECT_FALSE(!!BytecodeIndex(WTF::HashTableDeletedValue));
    EXPECT_TRUE(BytecodeIndex(WTF::HashTableDeletedValue).isHashTableDeletedValue());
}

} // namespace TestWebKitAPI

#endif // RC_REMOVE_SEC_ACCEL_4
