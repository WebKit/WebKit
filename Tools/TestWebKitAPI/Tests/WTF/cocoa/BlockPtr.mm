/*
 * Copyright (C) 2016 Apple Inc. All rights reserved.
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

#import "config.h"

#import "MoveOnly.h"
#import <wtf/BlockPtr.h>

namespace TestWebKitAPI {

TEST(BlockPtr, FromBlock)
{
    BlockPtr<unsigned ()> block { ^{
        return 10u;
    } };

    EXPECT_EQ(10u, block());
}

TEST(BlockPtr, MoveAssignmentFromBlock)
{
    BlockPtr<unsigned ()> block { ^{
        return 10u;
    } };

    block = WTF::move(block);

    EXPECT_TRUE(!!block);
    EXPECT_EQ(10u, block());
}

TEST(BlockPtr, MoveAssignmentFromCallable)
{
    auto block = makeBlockPtr([] {
        return 42u;
    });

    block = WTF::move(block);

    EXPECT_TRUE(!!block);
    EXPECT_EQ(42u, block());
}

TEST(BlockPtr, FromLambda)
{
    MoveOnly moveOnly { 10 };
    auto block = BlockPtr<unsigned ()>::fromCallable([moveOnly = WTF::move(moveOnly)] {
        return moveOnly.value();
    });

    EXPECT_EQ(10u, block());

    moveOnly = 20;
    block = makeBlockPtr([moveOnly = WTF::move(moveOnly)] {
        return moveOnly.value();
    });

    EXPECT_EQ(20u, block());

    moveOnly = 30;
    block = makeBlockPtr([moveOnly = WTF::move(moveOnly)]() mutable {
        return moveOnly.value();
    });

    EXPECT_EQ(30u, block());
}

class LiveObjectCounter {
public:
    explicit LiveObjectCounter(unsigned& count)
        : m_count(&count)
    {
        ++*m_count;
    }

    LiveObjectCounter(LiveObjectCounter&& other)
        : m_count(std::exchange(other.m_count, nullptr))
    {
    }

    ~LiveObjectCounter()
    {
        if (m_count)
            --*m_count;
    }

private:
    unsigned* m_count;
};

TEST(BlockPtr, FromCallableLifetime)
{
    unsigned liveCount = 0;
    {
        auto block = makeBlockPtr([counter = LiveObjectCounter { liveCount }, calls = 0u] mutable {
            return ++calls;
        });
        EXPECT_EQ(1u, liveCount);
        EXPECT_EQ(1u, block());

        auto copy = block;
        EXPECT_EQ(2u, copy());
        EXPECT_EQ(3u, block());
        EXPECT_EQ(1u, liveCount);

        block = nullptr;
        EXPECT_EQ(4u, copy());
        EXPECT_EQ(1u, liveCount);
    }
    EXPECT_EQ(0u, liveCount);
}

}
