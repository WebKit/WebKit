/*
 * Copyright (c) 2021-2023 Apple Inc. All rights reserved.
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
#import "QuerySet.h"

#import "APIConversions.h"
#import "Buffer.h"
#import "CommandEncoder.h"
#import "Device.h"
#import "HardwareCapabilities.h"
#if ENABLE(WEBGPU_SWIFT)
#import "CxxBridging.h"
#import "CxxBridgingPublic.h"
#import "WebGPUSwift-Generated.h"
#import <WebGPU/WebGPU.h>
#endif
#import <time.h>
#import <wtf/StdLibExtras.h>
#import <wtf/TZoneMallocInlines.h>

namespace WebGPU::Metal {

Lock QuerySet::querySetLock;
__attribute__((no_destroy)) std::unique_ptr<Vector<id<MTLCounterSampleBuffer>>> QuerySet::m_counterSampleBuffers;
__attribute__((no_destroy)) std::unique_ptr<Vector<RangeSet<Range<uint32_t>>>> QuerySet::m_counterSampleBufferFreeRanges;

RefPtr<WebGPU::QuerySet> Device::createQuerySet(const WebGPU::QuerySetDescriptor& descriptor)
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled())
        return WebGPU::deviceCreateQuerySet(this, descriptor);
#endif
    QuerySet::createContainersIfNeeded();

    auto count = descriptor.count;
    constexpr auto maxCountAllowed = 4096;
    if (count > maxCountAllowed || !isValid()) {
        generateAValidationError("GPUQuerySetDescriptor.count must be <= 4096"_s);
        return QuerySet::createInvalid(*this);
    }

    switch (descriptor.type) {
    case WebGPU::QueryType::Timestamp: {
        ensureTimestampCoarseningParameters();
#if PLATFORM(IOS_FAMILY_SIMULATOR) && CPU(ARM64)
        if (!baseCapabilities().timestampCounterSet) {
            auto buffer = safeCreateBuffer(sizeof(uint64_t) * count, MTLStorageModeShared);
            buffer.label = descriptor.label.createNSString().get();
            return QuerySet::create(buffer, count, WebGPU::QueryType::Timestamp, *this);
        }
#endif
        auto querySetWithOffset = QuerySet::counterSampleBufferWithOffsetForDevice(count, *this);
        if (!querySetWithOffset.buffer)
            return QuerySet::createInvalid(*this);

        return QuerySet::create(WTF::move(querySetWithOffset), count, WebGPU::QueryType::Timestamp, *this);
    } case WebGPU::QueryType::Occlusion: {
        auto buffer = safeCreateBuffer(sizeof(uint64_t) * count, MTLStorageModePrivate);
        buffer.label = descriptor.label.createNSString().get();
        return QuerySet::create(buffer, count, WebGPU::QueryType::Occlusion, *this);
    }
    }
    RELEASE_ASSERT_NOT_REACHED();
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(QuerySet);

QuerySet::QuerySet(id<MTLBuffer> buffer, uint32_t count, WebGPU::QueryType type, Device& device)
    : m_device(device)
    , m_visibilityBuffer(buffer)
    , m_count(count)
    , m_type(type)
{
}

QuerySet::QuerySet(CounterSampleBuffer&& buffer, uint32_t count, WebGPU::QueryType type, Device& device)
    : m_device(device)
    , m_timestampBufferWithOffset(WTF::move(buffer))
    , m_count(count)
    , m_type(type)
{
}

QuerySet::QuerySet(Device& device)
    : m_device(device)
{
}

QuerySet::~QuerySet()
{
    QuerySet::destroyQuerySet(*this);
}

bool QuerySet::isValid() const
{
    return isDestroyed() || m_visibilityBuffer || m_timestampBufferWithOffset.buffer;
}

bool QuerySet::isDestroyed() const
{
    return m_destroyed;
}

void QuerySet::destroy()
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        WebGPU::querySetDestroy(this);
        return;
    }
#endif
    m_destroyed = true;
    QuerySet::destroyQuerySet(*this);
    // https://gpuweb.github.io/gpuweb/#dom-gpuqueryset-destroy
    m_visibilityBuffer = nil;
    m_timestampBufferWithOffset.buffer = nil;
    m_timestampBufferWithOffset.allocatedInSwiftPool = false;
    m_device->makeSubmitInvalidClearingEncoders(m_commandEncoders);
}

void QuerySet::setLabel(String&& label)
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        WebGPU::querySetSetLabel(this, label.createNSString().get());
        return;
    }
#endif
    m_visibilityBuffer.label = label.createNSString().get();
    // MTLCounterSampleBuffer's label property is read-only.
}

void QuerySet::setOverrideLocation(QuerySet&, uint32_t, uint32_t)
{
}

void QuerySet::invalidateCommandEncoders() const
{
    m_device->makeSubmitInvalidClearingEncoders(m_commandEncoders);
}

void QuerySet::trackInCommandEncoder(CommandEncoder& commandEncoder) const
{
    commandEncoder.trackEncoderForQuerySet(*this, m_commandEncoders);
}

void QuerySet::setCommandEncoder(CommandEncoder& commandEncoder) const
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        WebGPU::querySetSetCommandEncoder(const_cast<QuerySet*>(this), &commandEncoder);
        return;
    }
#endif
    commandEncoder.trackEncoderForQuerySet(*this, m_commandEncoders);
    commandEncoder.addBuffer(m_visibilityBuffer);
    commandEncoder.addBuffer(m_timestampBufferWithOffset.buffer);
    if (isDestroyed())
        commandEncoder.makeSubmitInvalid();
}

QuerySet::CounterSampleBuffer QuerySet::counterSampleBufferWithOffset() const
{
    return m_timestampBufferWithOffset;
}

void QuerySet::writeCPUTimestamp(uint32_t queryIndex) const
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        WebGPU::querySetWriteCPUTimestamp(const_cast<QuerySet*>(this), queryIndex);
        return;
    }
#endif
    if (!m_visibilityBuffer || queryIndex >= m_count || m_type != WebGPU::QueryType::Timestamp)
        return;
    auto timestamps = unsafeMakeSpan(static_cast<uint64_t*>(m_visibilityBuffer.contents), m_visibilityBuffer.length / sizeof(uint64_t));
    if (queryIndex < timestamps.size())
        timestamps[queryIndex] = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
}

void QuerySet::destroyCppCounterSampleBuffer(id<MTLCounterSampleBuffer> sampleBuffer, uint32_t offset, uint32_t count)
{
    if (!sampleBuffer)
        return;

    auto sampleCountInBytes = count * sizeof(uint64_t);
    Locker locker { querySetLock };
    if (!m_counterSampleBuffers || !m_counterSampleBufferFreeRanges)
        return;

    for (uint32_t i = 0; i < maxCounterSampleBuffers; ++i) {
        if (sampleBuffer != (*m_counterSampleBuffers)[i])
            continue;

        uint32_t offsetInBytes = static_cast<uint32_t>(offset * sizeof(uint64_t));
        auto endOffset = static_cast<uint32_t>(offsetInBytes + sampleCountInBytes);
        RELEASE_ASSERT(offsetInBytes < 32 * KB);
        (*m_counterSampleBufferFreeRanges)[i].add({ offsetInBytes, endOffset });
        (*m_counterSampleBufferFreeRanges)[i].compact();
    }
}

void QuerySet::destroyQuerySet(const QuerySet& querySet)
{
    auto querySetWithOffset = querySet.counterSampleBufferWithOffset();
    if (!querySetWithOffset.buffer)
        return;

#if ENABLE(WEBGPU_SWIFT)
    if (querySetWithOffset.allocatedInSwiftPool) {
        WebGPU::querySetDestroyCounterSampleBuffer(querySetWithOffset.buffer, querySetWithOffset.offset, querySet.count());
        return;
    }
#endif
    destroyCppCounterSampleBuffer(querySetWithOffset.buffer, querySetWithOffset.offset, querySet.count());
}

QuerySet::CounterSampleBuffer QuerySet::counterSampleBufferWithOffsetForDevice(size_t sampleCount, const Device& device)
{
    constexpr size_t maxSampleCount = 4096;
    if (sampleCount > maxSampleCount)
        return CounterSampleBuffer { nil, 0, false };
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled())
        return WebGPU::querySetCounterSampleBufferWithOffsetForDevice(sampleCount, const_cast<Device*>(&device));
#endif
    createContainersIfNeeded();
    Locker locker { querySetLock };
    uint32_t sampleCountInBytes = static_cast<uint32_t>(sampleCount * sizeof(uint64_t));
    constexpr uint32_t maxSampleBufferSize = 32 * KB;

    for (uint32_t i = 0; i < maxCounterSampleBuffers; ++i) {
        if ((*m_counterSampleBuffers)[i]) {
            RangeSet<Range<uint32_t>> newRangeSet;
            std::optional<uint32_t> result { std::nullopt };

            for (auto& r : (*m_counterSampleBufferFreeRanges)[i]) {
                if (!result && r.end() - r.begin() >= sampleCountInBytes) {
                    newRangeSet.add({ static_cast<uint32_t>(r.begin() + sampleCountInBytes), r.end() });
                    result = r.begin();
                } else
                    newRangeSet.add(r);
            }

            if (result) {
                (*m_counterSampleBufferFreeRanges)[i] = newRangeSet;
                RELEASE_ASSERT(*result / sizeof(uint64_t) < 4096);
                return CounterSampleBuffer { (*m_counterSampleBuffers)[i], static_cast<uint32_t>(*result / sizeof(uint64_t)), false };
            }

            continue;
        }

        MTLCounterSampleBufferDescriptor* sampleBufferDesc = [MTLCounterSampleBufferDescriptor new];
        sampleBufferDesc.sampleCount = maxSampleBufferSize / sizeof(uint64_t);
        sampleBufferDesc.storageMode = MTLStorageModeShared;
        sampleBufferDesc.counterSet = device.baseCapabilities().timestampCounterSet;

        NSError* error;
        id<MTLCounterSampleBuffer> result = [device.device() newCounterSampleBufferWithDescriptor:sampleBufferDesc error:&error];
        if (error)
            return CounterSampleBuffer { nil, 0, false };

        (*m_counterSampleBuffers)[i] = result;
        (*m_counterSampleBufferFreeRanges)[i].add({ sampleCountInBytes, maxSampleBufferSize });
        return CounterSampleBuffer { result, 0, false };
    }

    return CounterSampleBuffer { nil, 0, false };
}

void QuerySet::createContainersIfNeeded()
{
    {
        Locker locker { querySetLock };
        if (!QuerySet::m_counterSampleBuffers)
            QuerySet::m_counterSampleBuffers = makeUnique<Vector<id<MTLCounterSampleBuffer>>>(QuerySet::maxCounterSampleBuffers);

        if (!QuerySet::m_counterSampleBufferFreeRanges)
            QuerySet::m_counterSampleBufferFreeRanges = makeUnique<Vector<RangeSet<Range<uint32_t>>>>(QuerySet::maxCounterSampleBuffers);
    }
}

} // namespace WebGPU::Metal
