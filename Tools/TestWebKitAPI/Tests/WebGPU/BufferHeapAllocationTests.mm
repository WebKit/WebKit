/*
 * Copyright (c) 2026 Apple Inc. All rights reserved.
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

#import "config.h"

#if (!PLATFORM(IOS_FAMILY_SIMULATOR) || CPU(ARM64)) && !PLATFORM(WATCHOS)

#import "BufferHeapAllocator.h"
#import <Metal/Metal.h>
#import <wtf/RetainPtr.h>
#import <wtf/StdLibExtras.h>
#import <wtf/Vector.h>

namespace TestWebKitAPI {

using WebGPU::Metal::BufferHeapAllocator;

static constexpr MTLResourceOptions sharedBufferOptions = MTLResourceCPUCacheModeDefaultCache | MTLResourceStorageModeShared | MTLResourceHazardTrackingModeDefault;
static constexpr MTLResourceOptions privateBufferOptions = MTLResourceCPUCacheModeDefaultCache | MTLResourceStorageModePrivate | MTLResourceHazardTrackingModeDefault;
static constexpr NSUInteger oneMegabyte = 1024 * 1024;

class WebGPUBufferHeap : public testing::Test {
public:
    void SetUp() final
    {
        m_device = adoptNS(MTLCreateSystemDefaultDevice());
        if (!m_device)
            return;
        m_allocator = BufferHeapAllocator::create(m_device.get());
    }

    bool skip() const { return !m_allocator; }
    BufferHeapAllocator& allocator() const { return *m_allocator; }

private:
    RetainPtr<id<MTLDevice>> m_device;
    std::unique_ptr<BufferHeapAllocator> m_allocator;
};

TEST_F(WebGPUBufferHeap, SmallBufferIsSuballocatedFromAHeap)
{
    if (skip())
        return;

    @autoreleasepool {
        RetainPtr buffer = allocator().createBuffer(1024, sharedBufferOptions);
        EXPECT_TRUE(!!buffer);
        EXPECT_TRUE(!!buffer.get().heap);
        EXPECT_EQ(1u, allocator().heapCount());
        EXPECT_EQ(1u, allocator().heapBackedBufferCount());
        EXPECT_EQ(0u, allocator().fallbackBufferCount());
        EXPECT_EQ(static_cast<uint64_t>(BufferHeapAllocator::minHeapChunkSize), allocator().heapAllocatedBytes());
    }
}

TEST_F(WebGPUBufferHeap, HeapBackedBufferKeepsItsModesAndItsContents)
{
    if (skip())
        return;

    @autoreleasepool {
        constexpr NSUInteger length = 4096;
        RetainPtr buffer = allocator().createBuffer(length, sharedBufferOptions);
        ASSERT_TRUE(!!buffer);
        EXPECT_TRUE(!!buffer.get().heap);
        EXPECT_EQ(MTLStorageModeShared, buffer.get().storageMode);
        EXPECT_EQ(MTLCPUCacheModeDefaultCache, buffer.get().cpuCacheMode);
        EXPECT_EQ(MTLHazardTrackingModeTracked, buffer.get().hazardTrackingMode);
        EXPECT_GE(buffer.get().length, length);

        auto* contents = static_cast<uint32_t*>(buffer.get().contents);
        ASSERT_TRUE(!!contents);
        for (NSUInteger i = 0; i < length / sizeof(uint32_t); ++i)
            contents[i] = static_cast<uint32_t>(i * 2654435761u);

        bool everyWordReadsBack = true;
        for (NSUInteger i = 0; i < length / sizeof(uint32_t); ++i)
            everyWordReadsBack &= contents[i] == static_cast<uint32_t>(i * 2654435761u);
        EXPECT_TRUE(everyWordReadsBack);
    }
}

TEST_F(WebGPUBufferHeap, ReusedHeapMemoryIsZeroInitialized)
{
    if (skip())
        return;

    @autoreleasepool {
        constexpr NSUInteger length = 4096;
        @autoreleasepool {
            RetainPtr dirty = allocator().createBuffer(length, sharedBufferOptions);
            ASSERT_TRUE(!!dirty);
            ASSERT_TRUE(!!dirty.get().heap);
            memsetSpan(unsafeMakeSpan(static_cast<uint8_t*>(dirty.get().contents), dirty.get().length), 0xAA);
        }

        RetainPtr fresh = allocator().createBuffer(length, sharedBufferOptions);
        ASSERT_TRUE(!!fresh);
        EXPECT_TRUE(!!fresh.get().heap);
        auto bytes = unsafeMakeSpan(static_cast<const uint8_t*>(fresh.get().contents), fresh.get().length);
        bool allZero = true;
        for (uint8_t b : bytes)
            allZero &= !b;
        EXPECT_TRUE(allZero);
    }
}

TEST_F(WebGPUBufferHeap, OversizedRequestFallsBackToAStandaloneBuffer)
{
    if (skip())
        return;

    @autoreleasepool {
        RetainPtr buffer = allocator().createBuffer(BufferHeapAllocator::maxHeapBackedAllocationSize + 1, sharedBufferOptions);
        EXPECT_TRUE(!!buffer);
        EXPECT_FALSE(!!buffer.get().heap);
        EXPECT_EQ(MTLStorageModeShared, buffer.get().storageMode);
        EXPECT_EQ(0u, allocator().heapCount());
        EXPECT_EQ(0u, allocator().heapBackedBufferCount());
        EXPECT_EQ(1u, allocator().fallbackBufferCount());
    }
}

TEST_F(WebGPUBufferHeap, UnsupportedModesAreNotHeapEligible)
{
    EXPECT_TRUE(BufferHeapAllocator::isHeapEligible(sharedBufferOptions));
    EXPECT_TRUE(BufferHeapAllocator::isHeapEligible(privateBufferOptions));
    EXPECT_FALSE(BufferHeapAllocator::isHeapEligible(MTLResourceStorageModeShared | MTLResourceHazardTrackingModeUntracked));

#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
    ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    constexpr MTLResourceOptions managedBufferOptions = MTLResourceCPUCacheModeDefaultCache | MTLResourceStorageModeManaged | MTLResourceHazardTrackingModeDefault;
    ALLOW_DEPRECATED_DECLARATIONS_END
    EXPECT_FALSE(BufferHeapAllocator::isHeapEligible(managedBufferOptions));

    if (skip())
        return;

    @autoreleasepool {
        RetainPtr buffer = allocator().createBuffer(1024, managedBufferOptions);
        EXPECT_TRUE(!!buffer);
        EXPECT_FALSE(!!buffer.get().heap);
        ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        EXPECT_EQ(MTLStorageModeManaged, buffer.get().storageMode);
        ALLOW_DEPRECATED_DECLARATIONS_END
        EXPECT_EQ(0u, allocator().heapCount());
        EXPECT_EQ(1u, allocator().fallbackBufferCount());
    }
#endif
}

TEST_F(WebGPUBufferHeap, SharedAndPrivateStorageGetSeparateHeaps)
{
    if (skip())
        return;

    @autoreleasepool {
        RetainPtr sharedBuffer = allocator().createBuffer(1024, sharedBufferOptions);
        RetainPtr privateBuffer = allocator().createBuffer(1024, privateBufferOptions);
        ASSERT_TRUE(!!sharedBuffer);
        ASSERT_TRUE(!!privateBuffer);
        EXPECT_TRUE(!!sharedBuffer.get().heap);
        EXPECT_TRUE(!!privateBuffer.get().heap);
        EXPECT_NE(sharedBuffer.get().heap, privateBuffer.get().heap);
        EXPECT_EQ(2u, allocator().heapCount());
        EXPECT_EQ(2u, allocator().heapBackedBufferCount());
        EXPECT_EQ(0u, allocator().fallbackBufferCount());
    }
}

TEST_F(WebGPUBufferHeap, HeapSetGrowsWithoutFallingBack)
{
    if (skip())
        return;

    @autoreleasepool {
        const size_t bufferCount = BufferHeapAllocator::minHeapChunkSize / oneMegabyte + 1;
        Vector<RetainPtr<id<MTLBuffer>>> buffers;
        bool everyBufferIsHeapBacked = true;
        for (size_t i = 0; i < bufferCount; ++i) {
            RetainPtr buffer = allocator().createBuffer(oneMegabyte, sharedBufferOptions);
            everyBufferIsHeapBacked &= !!buffer && !!buffer.get().heap;
            buffers.append(WTF::move(buffer));
        }

        EXPECT_TRUE(everyBufferIsHeapBacked);
        EXPECT_EQ(bufferCount, static_cast<size_t>(allocator().heapBackedBufferCount()));
        EXPECT_EQ(0u, allocator().fallbackBufferCount());
        EXPECT_EQ(2u, allocator().heapCount());
        EXPECT_EQ(static_cast<uint64_t>(BufferHeapAllocator::minHeapChunkSize) * 3, allocator().heapAllocatedBytes());
        EXPECT_GE(allocator().heapUsedBytes(), static_cast<uint64_t>(bufferCount) * oneMegabyte);
    }
}

TEST_F(WebGPUBufferHeap, EmptyHeapsAreReleasedOnceTheirBuffersAreGone)
{
    if (skip())
        return;

    @autoreleasepool {
        const size_t bufferCount = BufferHeapAllocator::minHeapChunkSize / oneMegabyte + 1;
        @autoreleasepool {
            Vector<RetainPtr<id<MTLBuffer>>> buffers;
            for (size_t i = 0; i < bufferCount; ++i)
                buffers.append(RetainPtr { allocator().createBuffer(oneMegabyte, sharedBufferOptions) });
            ASSERT_EQ(2u, allocator().heapCount());
            EXPECT_GT(allocator().heapUsedBytes(), 0u);
        }
        EXPECT_EQ(0u, allocator().heapUsedBytes());

        RetainPtr buffer = allocator().createBuffer(oneMegabyte, sharedBufferOptions);
        EXPECT_TRUE(!!buffer);
        EXPECT_TRUE(!!buffer.get().heap);
        EXPECT_EQ(1u, allocator().heapCount());
        EXPECT_EQ(static_cast<uint64_t>(BufferHeapAllocator::minHeapChunkSize), allocator().heapAllocatedBytes());
        EXPECT_EQ(0u, allocator().fallbackBufferCount());
    }
}

TEST_F(WebGPUBufferHeap, ClearDropsAllCachedHeaps)
{
    if (skip())
        return;

    @autoreleasepool {
        @autoreleasepool {
            RetainPtr buffer = allocator().createBuffer(1024, sharedBufferOptions);
            EXPECT_TRUE(!!buffer);
        }
        EXPECT_EQ(1u, allocator().heapCount());
        allocator().clear();
        EXPECT_EQ(0u, allocator().heapCount());
    }
}

TEST_F(WebGPUBufferHeap, ZeroLengthRequestStillProducesABuffer)
{
    if (skip())
        return;

    @autoreleasepool {
        RetainPtr buffer = allocator().createBuffer(0, sharedBufferOptions);
        EXPECT_TRUE(!!buffer);
        EXPECT_TRUE(!!buffer.get().heap);
        EXPECT_GE(buffer.get().length, 1u);
    }
}

TEST(WebGPUBufferHeapWithoutADevice, CreateBufferReturnsNil)
{
    @autoreleasepool {
        auto allocator = BufferHeapAllocator::create(nil);
        EXPECT_FALSE(!!allocator->createBuffer(1024, sharedBufferOptions));
        EXPECT_EQ(0u, allocator->heapCount());
        EXPECT_EQ(1u, allocator->fallbackBufferCount());
    }
}

} // namespace TestWebKitAPI

#endif
