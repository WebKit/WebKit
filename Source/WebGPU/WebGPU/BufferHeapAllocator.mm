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
#import "BufferHeapAllocator.h"

#import <algorithm>
#import <wtf/Borrow.h>
#import <wtf/StdLibExtras.h>
#import <wtf/TZoneMallocInlines.h>

namespace WebGPU::Metal {

WTF_MAKE_TZONE_ALLOCATED_IMPL(BufferHeapAllocator);

static MTLStorageMode storageModeFromOptions(MTLResourceOptions options)
{
    return static_cast<MTLStorageMode>((options & MTLResourceStorageModeMask) >> MTLResourceStorageModeShift);
}

#if !PLATFORM(WATCHOS)
static constexpr MTLResourceOptions heapRelevantOptionsMask = MTLResourceCPUCacheModeMask | MTLResourceStorageModeMask | MTLResourceHazardTrackingModeMask;

static MTLCPUCacheMode cpuCacheModeFromOptions(MTLResourceOptions options)
{
    return static_cast<MTLCPUCacheMode>((options & MTLResourceCPUCacheModeMask) >> MTLResourceCPUCacheModeShift);
}

static MTLHazardTrackingMode hazardTrackingModeFromOptions(MTLResourceOptions options)
{
    return static_cast<MTLHazardTrackingMode>((options & MTLResourceHazardTrackingModeMask) >> MTLResourceHazardTrackingModeShift);
}

static NSUInteger chunkSizeForNextHeap(size_t existingHeapCount)
{
    static_assert(BufferHeapAllocator::minHeapChunkSize << 4 == BufferHeapAllocator::maxHeapChunkSize);
    return BufferHeapAllocator::minHeapChunkSize << std::min<size_t>(existingHeapCount, 4);
}

static void zeroInitializeBufferIfAccessible(id<MTLBuffer> buffer, BufferHeapAllocator::ZeroInitialize zeroInitialize)
{
    if (zeroInitialize == BufferHeapAllocator::ZeroInitialize::Yes && buffer.contents && buffer.length)
        memsetSpan(unsafeMakeSpan(static_cast<uint8_t*>(buffer.contents), buffer.length), 0);
}
#endif

std::unique_ptr<BufferHeapAllocator> BufferHeapAllocator::create(id<MTLDevice> device)
{
    return makeUnique<BufferHeapAllocator>(device);
}

BufferHeapAllocator::BufferHeapAllocator(id<MTLDevice> device)
    : m_device(device)
{
}

BufferHeapAllocator::~BufferHeapAllocator() = default;

void BufferHeapAllocator::setHeapCreationHandler(Function<void(id<MTLHeap>)>&& handler)
{
    m_heapCreationHandler = WTF::move(handler);
}

void BufferHeapAllocator::clear()
{
    m_buckets.clear();
}

bool BufferHeapAllocator::isHeapEligible(MTLResourceOptions options)
{
#if PLATFORM(WATCHOS)
    UNUSED_PARAM(options);
    return false;
#else
    switch (storageModeFromOptions(options)) {
    case MTLStorageModeShared:
    case MTLStorageModePrivate:
        break;
    default:
        return false;
    }

    if (hazardTrackingModeFromOptions(options) == MTLHazardTrackingModeUntracked)
        return false;

    return true;
#endif
}

bool BufferHeapAllocator::isCPUWritable(MTLResourceOptions options)
{
    auto storageMode = storageModeFromOptions(options);
    if (storageMode == MTLStorageModeShared)
        return true;
#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
    ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    if (storageMode == MTLStorageModeManaged)
        return true;
    ALLOW_DEPRECATED_DECLARATIONS_END
#endif
    return false;
}

id<MTLBuffer> BufferHeapAllocator::createBuffer(NSUInteger length, MTLResourceOptions options, ZeroInitialize zeroInitialize)
{
    length = std::max<NSUInteger>(1, length);

#if PLATFORM(WATCHOS)
    UNUSED_PARAM(zeroInitialize);
    return createStandaloneBuffer(length, options);
#else
    if (!m_device || !isHeapEligible(options))
        return createStandaloneBuffer(length, options);

    // An MTLHeap resolves MTLHazardTrackingModeDefault to untracked, whereas a standalone
    // MTLBuffer resolves it to tracked. Request tracked explicitly to preserve Metal hazard tracking.
    auto heapOptions = options;
    if (hazardTrackingModeFromOptions(heapOptions) == MTLHazardTrackingModeDefault)
        heapOptions = (heapOptions & ~MTLResourceHazardTrackingModeMask) | MTLResourceHazardTrackingModeTracked;

    auto sizeAndAlign = [m_device.get() heapBufferSizeAndAlignWithLength:length options:heapOptions];
    if (!sizeAndAlign.size || sizeAndAlign.size > maxHeapBackedAllocationSize)
        return createStandaloneBuffer(length, options);
    auto alignment = std::max<NSUInteger>(1, sizeAndAlign.align);

    auto& bucket = bucketFor(heapOptions);
    releaseEmptyHeaps(bucket);

    for (auto& heap : borrow(bucket.heaps)) {
        if ([heap.get() maxAvailableSizeWithAlignment:alignment] < sizeAndAlign.size)
            continue;
        if (id<MTLBuffer> buffer = [heap.get() newBufferWithLength:length options:heapOptions]) {
            zeroInitializeBufferIfAccessible(buffer, zeroInitialize);
            ++m_heapBackedBufferCount;
            return buffer;
        }
    }

    if (id<MTLHeap> heap = addHeap(bucket, sizeAndAlign.size)) {
        if (id<MTLBuffer> buffer = [heap newBufferWithLength:length options:heapOptions]) {
            zeroInitializeBufferIfAccessible(buffer, zeroInitialize);
            ++m_heapBackedBufferCount;
            return buffer;
        }
    }

    return createStandaloneBuffer(length, options);
#endif
}

#if !PLATFORM(WATCHOS)
auto BufferHeapAllocator::bucketFor(MTLResourceOptions options) -> Bucket&
{
    auto key = options & heapRelevantOptionsMask;
    for (auto& bucket : borrow(m_buckets)) {
        if (bucket.options == key)
            return bucket;
    }

    m_buckets.append(Bucket { key, { } });
    return m_buckets.last();
}

void BufferHeapAllocator::releaseEmptyHeaps(Bucket& bucket)
{
    size_t emptyHeapsSeen = 0;
    bucket.heaps.removeAllMatching([&](auto& heap) {
        if (heap.get().usedSize)
            return false;
        return ++emptyHeapsSeen > maxCachedEmptyHeapsPerBucket;
    });
}

id<MTLHeap> BufferHeapAllocator::addHeap(Bucket& bucket, NSUInteger minimumSize)
{
    auto size = std::max(chunkSizeForNextHeap(bucket.heaps.size()), minimumSize);

    MTLHeapDescriptor *descriptor = [MTLHeapDescriptor new];
    descriptor.type = MTLHeapTypeAutomatic;
    descriptor.size = size;
    descriptor.storageMode = storageModeFromOptions(bucket.options);
    descriptor.cpuCacheMode = cpuCacheModeFromOptions(bucket.options);
    descriptor.hazardTrackingMode = hazardTrackingModeFromOptions(bucket.options);

    id<MTLHeap> heap = [m_device.get() newHeapWithDescriptor:descriptor];
    if (!heap)
        return nil;

    bucket.heaps.append(RetainPtr { heap });

    if (m_heapCreationHandler)
        m_heapCreationHandler(heap);

    return heap;
}
#endif

id<MTLBuffer> BufferHeapAllocator::createStandaloneBuffer(NSUInteger length, MTLResourceOptions options)
{
    ++m_fallbackBufferCount;
    return [m_device.get() newBufferWithLength:length options:options];
}

size_t BufferHeapAllocator::heapCount() const
{
    size_t count = 0;
    for (auto& bucket : borrow(m_buckets))
        count += bucket.heaps.size();
    return count;
}

uint64_t BufferHeapAllocator::heapAllocatedBytes() const
{
    uint64_t bytes = 0;
    for (auto& bucket : borrow(m_buckets)) {
        for (auto& heap : borrow(bucket.heaps))
            bytes += heap.get().currentAllocatedSize;
    }
    return bytes;
}

uint64_t BufferHeapAllocator::heapUsedBytes() const
{
    uint64_t bytes = 0;
    for (auto& bucket : borrow(m_buckets)) {
        for (auto& heap : borrow(bucket.heaps))
            bytes += heap.get().usedSize;
    }
    return bytes;
}

uint64_t BufferHeapAllocator::heapBackedBufferCount() const
{
    return m_heapBackedBufferCount;
}

uint64_t BufferHeapAllocator::fallbackBufferCount() const
{
    return m_fallbackBufferCount;
}

} // namespace WebGPU::Metal
