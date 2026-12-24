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

#pragma once

#import <Metal/Metal.h>
#import <memory>
#import <wtf/Function.h>
#import <wtf/Noncopyable.h>
#import <wtf/RetainPtr.h>
#import <wtf/TZoneMalloc.h>
#import <wtf/Vector.h>

namespace WebGPU::Metal {

class BufferHeapAllocator {
    WTF_MAKE_TZONE_ALLOCATED(BufferHeapAllocator);
    WTF_MAKE_NONCOPYABLE(BufferHeapAllocator);
public:
    enum class ZeroInitialize : bool { No, Yes };

    static constexpr NSUInteger minHeapChunkSize = 4 * 1024 * 1024;
    static constexpr NSUInteger maxHeapChunkSize = 64 * 1024 * 1024;
    static constexpr NSUInteger maxHeapBackedAllocationSize = maxHeapChunkSize / 2;
    static constexpr size_t maxCachedEmptyHeapsPerBucket = 1;

    static std::unique_ptr<BufferHeapAllocator> create(id<MTLDevice>);

    explicit BufferHeapAllocator(id<MTLDevice>);
    ~BufferHeapAllocator();

    id<MTLBuffer> createBuffer(NSUInteger length, MTLResourceOptions, ZeroInitialize = ZeroInitialize::Yes);
    void setHeapCreationHandler(Function<void(id<MTLHeap>)>&&);
    void clear();

    static bool isHeapEligible(MTLResourceOptions);
    static bool isCPUWritable(MTLResourceOptions);

    size_t heapCount() const;
    uint64_t heapAllocatedBytes() const;
    uint64_t heapUsedBytes() const;
    uint64_t heapBackedBufferCount() const;
    uint64_t fallbackBufferCount() const;

private:
    struct Bucket {
        MTLResourceOptions options { 0 };
        Vector<RetainPtr<id<MTLHeap>>> heaps;
    };

#if !PLATFORM(WATCHOS)
    Bucket& bucketFor(MTLResourceOptions);
    void releaseEmptyHeaps(Bucket&);
    id<MTLHeap> addHeap(Bucket&, NSUInteger minimumSize);
#endif
    id<MTLBuffer> createStandaloneBuffer(NSUInteger length, MTLResourceOptions);

    const RetainPtr<id<MTLDevice>> m_device;
    Vector<Bucket> m_buckets;
    Function<void(id<MTLHeap>)> m_heapCreationHandler;
    uint64_t m_heapBackedBufferCount { 0 };
    uint64_t m_fallbackBufferCount { 0 };
};

} // namespace WebGPU::Metal
