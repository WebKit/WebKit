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
#import "Buffer.h"

#import "APIConversions.h"
#import "BindGroup.h"
#import "CommandBuffer.h"
#import "CxxBridging.h"
#import "CxxBridgingPublic.h"
#import "Device.h"
#import "RenderBundle.h"
#import "RenderBundleEncoder.h"
#import "WebGPUSwift-Generated.h"

#import <WebGPU/WebGPU.h>
#import <wtf/AvailableMemory.h>
#import <wtf/Borrow.h>
#import <wtf/CheckedArithmetic.h>
#import <wtf/MathExtras.h>
#import <wtf/MemoryPressureHandler.h>
#import <wtf/PageBlock.h>
#import <wtf/StdLibExtras.h>
#import <wtf/TZoneMallocInlines.h>

namespace WebGPU::Metal {

template <typename T>
static inline auto span(id<MTLBuffer> buffer)
{
    return unsafeMakeSpan(static_cast<T*>(buffer.contents), buffer.length / sizeof(T));
}

template <typename T>
static inline auto span(id<MTLBuffer> buffer, uint64_t byteOffset)
{
    auto byteSpan = span<uint8_t>(buffer).subspan(byteOffset);
    return unsafeMakeSpan(static_cast<T*>(static_cast<void*>(byteSpan.data())), (byteOffset < buffer.length) ? (buffer.length - byteOffset) / sizeof(T) : 0);
}

// The usages a mappable buffer may have. Constants, so that the NODELETE functions below do not
// construct OptionSets from initializer lists.
static constexpr OptionSet<WebGPU::BufferUsage> mapReadBufferUsages { WebGPU::BufferUsage::CopyDestination, WebGPU::BufferUsage::MapRead };
static constexpr OptionSet<WebGPU::BufferUsage> mapWriteBufferUsages { WebGPU::BufferUsage::CopySource, WebGPU::BufferUsage::MapWrite };

NODELETE static bool validateDescriptor(const Device& device, const WebGPU::BufferDescriptor& descriptor)
{
    UNUSED_PARAM(device);

    // https://gpuweb.github.io/gpuweb/#abstract-opdef-validating-gpubufferdescriptor

    if (device.isLost())
        return false;

    // FIXME: "If any of the bits of descriptor’s usage aren’t present in this device’s [[allowed buffer usages]] return false."

    if (descriptor.usage.contains(WebGPU::BufferUsage::MapRead) && descriptor.usage.contains(WebGPU::BufferUsage::MapWrite))
        return false;

    return true;
}

NODELETE static bool validateCreateBuffer(const Device& device, const WebGPU::BufferDescriptor& descriptor)
{
    if (!device.isValid())
        return false;

    if (!validateDescriptor(device, descriptor))
        return false;

    auto usage = descriptor.usage;
    if (usage.isEmpty() || usage.contains(WebGPU::BufferUsage::Invalid))
        return false;

    if (usage.contains(WebGPU::BufferUsage::MapRead) && !usage.containsOnly(mapReadBufferUsages))
        return false;

    if (usage.contains(WebGPU::BufferUsage::MapWrite) && !usage.containsOnly(mapWriteBufferUsages))
        return false;

    if (descriptor.mappedAtCreation && (descriptor.size % 4))
        return false;

    if (descriptor.size > device.limits().maxBufferSize)
        return false;

    return true;
}

NODELETE static MTLStorageMode storageMode(bool deviceHasUnifiedMemory, OptionSet<WebGPU::BufferUsage> usage, bool mappedAtCreation)
{
    if (deviceHasUnifiedMemory)
        return MTLStorageModeShared;
#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
    ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    if (usage.contains(WebGPU::BufferUsage::MapRead) || usage.contains(WebGPU::BufferUsage::MapWrite) || usage.contains(WebGPU::BufferUsage::Index))
        return MTLStorageModeManaged;
    if (mappedAtCreation)
        return MTLStorageModeManaged;
    ALLOW_DEPRECATED_DECLARATIONS_END
#else
    UNUSED_PARAM(mappedAtCreation);
    UNUSED_PARAM(usage);
#endif
    return MTLStorageModePrivate;
}

#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
static constexpr NSUInteger maxRecycledSingleBufferBytes = 256 * KB;
static constexpr size_t maxTotalRecycledBufferBytes = 4 * MB;
#else
static constexpr NSUInteger maxRecycledSingleBufferBytes = 64 * KB;
static constexpr size_t maxTotalRecycledBufferBytes = 1 * MB;
#endif
static constexpr size_t maxRecycledBuffersPerSize = 64;

id<MTLBuffer> Device::safeCreateBuffer(NSUInteger length, MTLStorageMode storageMode, bool skipAttribution, MTLCPUCacheMode cpuCacheMode, MTLHazardTrackingMode hazardTrackingMode) const
{
    NSUInteger allocationLength = std::max<NSUInteger>(1, length);
    if (storageMode == MTLStorageModeShared && !skipAttribution && cpuCacheMode == MTLCPUCacheModeDefaultCache && hazardTrackingMode == MTLHazardTrackingModeDefault && allocationLength <= maxRecycledSingleBufferBytes) {
        auto it = m_recycledBuffers.find(allocationLength);
        if (it != m_recycledBuffers.end() && !it->value.isEmpty()) {
            uint64_t completedCount = m_defaultQueue->completedCommandBufferCount();
            if (completedCount >= it->value.first().reusableAfterCompletedCount) {
                RetainPtr<id<MTLBuffer>> recycled = it->value.takeFirst().buffer;
                ASSERT(m_recycledBufferBytes >= allocationLength);
                m_recycledBufferBytes -= allocationLength;
                if (recycled.get().contents)
                    memsetSpan(span<uint8_t>(recycled.get()), 0);
                return recycled.get();
            }
        }
    }

    MTLResourceOptions resourceOptions = (cpuCacheMode << MTLResourceCPUCacheModeShift) | (storageMode << MTLResourceStorageModeShift) | (hazardTrackingMode << MTLResourceHazardTrackingModeShift);
    id<MTLBuffer> buffer = [m_device newBufferWithLength:allocationLength options:resourceOptions];
    if (!skipAttribution)
        setOwnerWithIdentity(buffer);
    return buffer;
}

void Device::recycleBuffer(id<MTLBuffer> buffer) const
{
    if (!buffer || buffer == m_placeholderBuffer || !isValid())
        return;
    if (buffer.storageMode != MTLStorageModeShared || buffer.cpuCacheMode != MTLCPUCacheModeDefaultCache || buffer.hazardTrackingMode != MTLHazardTrackingModeDefault)
        return;

    NSUInteger length = buffer.length;
    if (!length || length > maxRecycledSingleBufferBytes || m_recycledBufferBytes + length > maxTotalRecycledBufferBytes)
        return;

    auto& bucket = m_recycledBuffers.add(length, Deque<RecycledBufferEntry>()).iterator->value;
    if (bucket.size() >= maxRecycledBuffersPerSize)
        return;

    buffer.label = nil;
    uint64_t reusableAfter = m_defaultQueue->submittedCommandBufferCount() + (m_defaultQueue->hasUncommittedQueueWork() ? 1 : 0);
    bucket.append({ buffer, reusableAfter });
    m_recycledBufferBytes += length;
}

id<MTLBuffer> Device::safeCreateBuffer(NSUInteger length, bool skipAttribution) const
{
    return safeCreateBuffer(length, MTLStorageModeShared, skipAttribution);
}

id<MTLBuffer> Device::zeroBuffer(NSUInteger length) const
{
    constexpr NSUInteger minCachedZeroBufferSize = 64 * KB;
    constexpr NSUInteger maxCachedZeroBufferSize = static_cast<NSUInteger>(largeBufferSize);
    if (length > maxCachedZeroBufferSize)
        return safeCreateBuffer(length, MTLStorageModeShared);

    if (!m_zeroBuffer || m_zeroBuffer.length < length)
        m_zeroBuffer = safeCreateBuffer(std::max(length, minCachedZeroBufferSize), MTLStorageModeShared);
    return m_zeroBuffer;
}

Device::ArgumentBufferAllocation Device::suballocateArgumentBuffer(NSUInteger length, NSUInteger alignment) const
{
    if (!length || !m_device)
        return { };

    constexpr NSUInteger slabSize = 256 * KB;
    NSUInteger effectiveAlignment = std::max<NSUInteger>(256, WTF::roundUpToPowerOfTwo(alignment));
    if (length > slabSize / 2) {
        id<MTLBuffer> dedicated = safeCreateBuffer(length, MTLStorageModeShared);
        return { dedicated, 0, dedicated ? length : 0 };
    }

    NSUInteger alignedOffset = WTF::roundUpToMultipleOf(effectiveAlignment, m_argumentBufferSlabOffset);
    if (!m_argumentBufferSlab || alignedOffset + length > m_argumentBufferSlab.length) {
        m_argumentBufferSlab = safeCreateBuffer(slabSize, MTLStorageModeShared);
        if (!m_argumentBufferSlab)
            return { };
        alignedOffset = 0;
    }

    m_argumentBufferSlabOffset = alignedOffset + length;
    return { m_argumentBufferSlab, alignedOffset, length };
}

static uint64_t roundedBufferAllocationSize(uint64_t size)
{
    return WTF::roundUpToMultipleOf(WTF::pageSize(), std::max<uint64_t>(1, size));
}

uint64_t Device::maxTotalBufferSize() const
{
    uint64_t recommendedMax = m_device.recommendedMaxWorkingSetSize;
#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
    // Stay below an active single-tab WebContent process's kill threshold in
    // MemoryPressureHandler::thresholdForMemoryKillOfActiveProcess(1) so over-allocation surfaces
    // GPUOutOfMemoryError instead of terminating the tab. Note that inactive background processes
    // have a lower kill threshold (MemoryPressureHandler::thresholdForMemoryKillOfInactiveProcess).
    uint64_t processBudget = MemoryPressureHandler::thresholdForMemoryKillOfActiveProcess(1) * 3 / 4;
#else
    // WebGPU runs in the GPU process so WTF::availableMemory() reflects the GPU process's limit,
    // while attributed buffers count against WebContent's jetsam limit. Cap by 3/4 of both the
    // platform's default WebContent available-memory estimate (WTF::availableMemoryGuess) and the
    // GPU process's availableMemory().
    uint64_t processBudget = std::min<uint64_t>(WTF::availableMemory(), WTF::availableMemoryGuess) * 3 / 4;
#endif
    return recommendedMax ? std::min<uint64_t>(processBudget, recommendedMax * 3 / 4) : processBudget;
}

RefPtr<WebGPU::Buffer> Device::createBuffer(const WebGPU::BufferDescriptor& descriptor)
{
    if (!isValid())
        return Buffer::createInvalid(*this);

    // https://gpuweb.github.io/gpuweb/#dom-gpudevice-createbuffer

    if (!validateCreateBuffer(*this, descriptor)) {
        generateAValidationError("Validation failure."_s);

        return Buffer::createInvalid(*this);
    }

    uint64_t reservedSize = roundedBufferAllocationSize(descriptor.size);
    Ref bufferMemoryTracker = m_bufferMemoryTracker;
    if (!bufferMemoryTracker->tryAllocate(reservedSize, maxTotalBufferSize())) {
        generateAnOutOfMemoryError("Allocation failure."_s);

        return Buffer::createInvalid(*this);
    }

    // FIXME(PERFORMANCE): Consider write-combining CPU cache mode.
    // FIXME(PERFORMANCE): Consider implementing hazard tracking ourself.
    MTLStorageMode storageMode = WebGPU::Metal::storageMode(hasUnifiedMemory(), descriptor.usage, descriptor.mappedAtCreation);
    auto buffer = safeCreateBuffer(static_cast<NSUInteger>(descriptor.size), storageMode);
    if (!buffer) {
        bufferMemoryTracker->didFree(reservedSize);
        generateAnOutOfMemoryError("Allocation failure."_s);

        return Buffer::createInvalid(*this);
    }

    uint64_t allocatedSize = std::max<uint64_t>(reservedSize, static_cast<uint64_t>(buffer.allocatedSize));
    if (allocatedSize > reservedSize)
        bufferMemoryTracker->didAllocate(allocatedSize - reservedSize);

    if (!descriptor.label.isEmpty())
        buffer.label = descriptor.label.createNSString().get();

    auto initialMapState = Buffer::State::Unmapped;
    auto initialMappingRange = Buffer::MappingRange {
        .beginOffset = static_cast<size_t>(0),
        .endOffset = static_cast<size_t>(0)
    };
    if (descriptor.mappedAtCreation) {
        initialMapState = Buffer::State::MappedAtCreation;
        initialMappingRange = Buffer::MappingRange {
            .beginOffset = static_cast<size_t>(0),
            .endOffset = static_cast<size_t>(descriptor.size)
        };
    }

    auto apiBuffer = Buffer::create(buffer, descriptor.size, allocatedSize, descriptor.usage, initialMapState, initialMappingRange, *this);
    m_bufferMap.add(buffer.gpuAddress, apiBuffer.ptr());
    return apiBuffer;
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(Buffer);

Buffer::Buffer(id<MTLBuffer> buffer, uint64_t initialSize, uint64_t allocatedSize, OptionSet<WebGPU::BufferUsage> usage, State initialState, MappingRange initialMappingRange, Device& device)
    : m_buffer(buffer)
    , m_initialSize(initialSize)
    , m_allocatedSize(allocatedSize)
    , m_usage(usage)
    , m_state(initialState)
    , m_mappingRange(initialMappingRange)
    , m_device(device)
#if CPU(X86_64) && (PLATFORM(MAC) || PLATFORM(MACCATALYST))
    , m_mappedAtCreation(m_state == State::MappedAtCreation)
#endif
{
}

Buffer::Buffer(Device& device)
    : m_device(device)
{
}

Buffer::~Buffer()
{
    m_device->didFreeBuffer(std::exchange(m_allocatedSize, 0));
    m_device->removeBufferFromCache(m_buffer.gpuAddress);
}

void Buffer::incrementBufferMapCount()
{
    for (auto commandEncoder : m_commandEncoders) {
        if (RefPtr ptr = m_device->commandEncoderFromIdentifier(commandEncoder))
            ptr->incrementBufferMapCount();
    }
}

void Buffer::decrementBufferMapCount()
{
    for (auto commandEncoder : m_commandEncoders) {
        if (RefPtr ptr = m_device->commandEncoderFromIdentifier(commandEncoder))
            ptr->decrementBufferMapCount();
    }
}

void Buffer::setCommandEncoder(CommandEncoder& commandEncoder, bool mayModifyBuffer) const
{
    UNUSED_PARAM(mayModifyBuffer);
    m_mayBeInUseByGPU = true;
    bool isNewEntry = commandEncoder.trackEncoderForBuffer(*this, m_commandEncoders);
    if (isNewEntry) {
#if !CPU(X86_64)
        if (m_device->isShaderValidationEnabled())
#endif
            commandEncoder.addBuffer(m_buffer);

        if (m_state != State::Unmapped)
            commandEncoder.incrementBufferMapCount();
    }
    if (isDestroyed())
        commandEncoder.makeSubmitInvalid();
}

void Buffer::destroy()
{
    crashIfBorrowed();

    // https://gpuweb.github.io/gpuweb/#dom-gpubuffer-destroy

    if (m_state != State::Unmapped && m_state != State::Destroyed) {
        // FIXME: ASSERT() that this call doesn't fail.
        unmap();
    }

    setState(State::Destroyed);
    m_device->didFreeBuffer(std::exchange(m_allocatedSize, 0));
    m_device->makeSubmitInvalidClearingEncoders(m_commandEncoders);
    m_device->removeBufferFromCache(m_buffer.gpuAddress);
    id<MTLBuffer> destroyedBuffer = std::exchange(m_buffer, m_device->placeholderBuffer());

    for (Ref bindGroup : m_bindGroups.values())
        bindGroup->releaseDestroyedResources();
    m_bindGroups.clear();
    for (Ref renderBundle : m_renderBundles.values())
        renderBundle->releaseDestroyedResources();
    m_renderBundles.clear();

    m_device->recycleBuffer(destroyedBuffer);
}

void Buffer::addResourceHolder(const BindGroup& bindGroup) const
{
    if (isDestroyed())
        return;

    m_mayBeInUseByGPU = true;
    m_bindGroups.add(bindGroup);
}

void Buffer::addResourceHolder(const RenderBundle& renderBundle) const
{
    if (isDestroyed())
        return;

    m_mayBeInUseByGPU = true;
    m_renderBundles.add(renderBundle);
}

bool Buffer::validateGetMappedRange(size_t offset, size_t rangeSize) const
{
    if (!validateMappedRangeBounds(offset, rangeSize))
        return false;

    return !m_mappedRanges.overlaps({ offset, offset + rangeSize });
}

bool Buffer::validateMappedRangeBounds(size_t offset, size_t rangeSize) const
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled())
        return WebGPU::bufferValidateMappedRangeBounds(const_cast<Buffer*>(this), offset, rangeSize);
#endif
    if (m_state == State::Destroyed)
        return false;

    if (m_state != State::Mapped && m_state != State::MappedAtCreation)
        return false;

    if (offset % 8)
        return false;

    if (rangeSize % 4)
        return false;

    if (offset < m_mappingRange.beginOffset)
        return false;

    auto endOffset = checkedSum<size_t>(offset, rangeSize);
    if (endOffset.hasOverflowed() || endOffset.value() > m_mappingRange.endOffset)
        return false;

    return true;
}

NODELETE static uint64_t computeRangeSize(uint64_t size, uint64_t offset)
{
    auto result = checkedDifference<uint64_t>(size, offset);
    if (result.hasOverflowed())
        return 0;
    return result.value();
}

// The offset and size of a mapped range as size_t. std::nullopt when either does not fit in size_t
// (32-bit platforms): no buffer is that large, so such a range is out of bounds.
NODELETE static std::optional<std::pair<size_t, size_t>> mappedRangeOffsetAndSize(uint64_t bufferSize, uint64_t offset, std::optional<uint64_t> size)
{
    uint64_t rangeSize = size ? *size : computeRangeSize(bufferSize, offset);
    if (!isInBounds<size_t>(offset) || !isInBounds<size_t>(rangeSize))
        return std::nullopt;
    return std::pair { static_cast<size_t>(offset), static_cast<size_t>(rangeSize) };
}

void Buffer::getMappedRange(uint64_t offset, std::optional<uint64_t> size, NOESCAPE const Function<void(std::span<uint8_t>)>& callback)
{
    // FIXME: Remove this suppression once the uncounted checker sees through Borrow, which is `this` here.
    SUPPRESS_UNCOUNTED_ARG callback(borrow(*this)->getMappedRangeSpan(offset, size));
}

std::span<uint8_t> Buffer::getMappedRangeSpan(uint64_t apiOffset, std::optional<uint64_t> size)
{
    // https://gpuweb.github.io/gpuweb/#dom-gpubuffer-getmappedrange
    auto offsetAndSize = mappedRangeOffsetAndSize(initialSize(), apiOffset, size);
    if (!offsetAndSize)
        return std::span<uint8_t> { };
    auto [offset, rangeSize] = *offsetAndSize;

    return bufferGetMappedRange(this, offset, rangeSize);
}

std::span<uint8_t> Buffer::persistentMappedRange(uint64_t offset, std::optional<uint64_t> size)
{
    size_t rangeSize = size ? *size : computeRangeSize(initialSize(), offset);
    if (!isValid() || !validateMappedRangeBounds(offset, rangeSize) || !m_buffer.contents)
        return { };
    return getBufferContents().subspan(offset, rangeSize);
}

std::span<uint8_t> Buffer::getBufferContents()
{
    return span<uint8_t>(m_buffer);
}

void Buffer::copyFrom(std::span<const uint8_t> data, size_t offset)
{
#if CPU(X86_64) && (PLATFORM(MAC) || PLATFORM(MACCATALYST))
    // Track ranges written via copyFrom (such as mappedAtCreation buffers flushed from the WebProcess
    // without calling getMappedRange in the GPUProcess) so unmap() flushes MTLStorageModeManaged memory.
    m_mappedRanges.add({ offset, offset + data.size() });
    m_mappedRanges.compact();
#endif
    bufferCopyFrom(this, data, offset);
}

NSString *Buffer::errorValidatingMapAsync(OptionSet<WebGPU::MapMode> mode, size_t offset, size_t rangeSize) const
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled())
        return WebGPU::bufferErrorValidatingMapAsync(const_cast<Buffer*>(this), mode.toRaw(), offset, rangeSize);
#endif
#define ERROR_STRING(x) (@"GPUBuffer.mapAsync: " x)
    if (!isValid())
        return ERROR_STRING(@"Buffer is not valid");

    if (offset % 8)
        return ERROR_STRING(@"Offset is not divisible by 8");

    if (rangeSize % 4)
        return ERROR_STRING(@"range size is not divisible by 4");

    auto end = checkedSum<uint64_t>(offset, rangeSize);
    if (end.hasOverflowed() || end.value() > currentSize())
        return ERROR_STRING(@"offset and rangeSize overflowed");

    if (m_state != State::Unmapped)
        return ERROR_STRING(@"state != Unmapped");

    if (mode != WebGPU::MapMode::Read && mode != WebGPU::MapMode::Write)
        return ERROR_STRING(@"readWriteModeFlags != Read && readWriteModeFlags != Write");

    if (mode.contains(WebGPU::MapMode::Read) && !m_usage.contains(WebGPU::BufferUsage::MapRead))
        return ERROR_STRING(@"(mode & Read) && !(usage & Read)");

    if (mode.contains(WebGPU::MapMode::Write) && !m_usage.contains(WebGPU::BufferUsage::MapWrite))
        return ERROR_STRING(@"(mode & Write) && !(usage & Write)");

#undef ERROR_STRING
    return nil;
}

void Buffer::mapAsync(OptionSet<WebGPU::MapMode> mode, uint64_t apiOffset, std::optional<uint64_t> size, CompletionHandler<void(bool)>&& callback)
{
    // https://gpuweb.github.io/gpuweb/#dom-gpubuffer-mapasync

    auto offsetAndSize = mappedRangeOffsetAndSize(initialSize(), apiOffset, size);

    Ref device = m_device;
    if (device->isLost() || device->isDestroyed()) {
        callback(false);
        return;
    }

    if (NSString* error = offsetAndSize ? errorValidatingMapAsync(mode, offsetAndSize->first, offsetAndSize->second) : @"GPUBuffer.mapAsync: offset and rangeSize overflowed") {
        device->generateAValidationError(error);

        callback(false);
        return;
    }

    setState(State::MappingPending);
    incrementBufferMapCount();

    m_mapMode = mode;

    device->getQueue()->onSubmittedWorkDone(CompletionHandler<void(bool)> { [protectedThis = protect(*this), offset = offsetAndSize->first, rangeSize = offsetAndSize->second, callback = WTF::move(callback)](bool success) mutable {
        if (protectedThis->m_state == State::MappingPending) {
            protectedThis->setState(State::Mapped);

            protectedThis->m_mappingRange = { offset, offset + rangeSize };

            protectedThis->m_mappedRanges = MappedRanges();
        }

        callback(success);
    } });
}

bool Buffer::validateUnmap() const
{
    return true;
}

void Buffer::setState(State state)
{
    if (m_state != State::Destroyed)
        m_state = state;
}
  
void Buffer::unmap()
{
    // https://gpuweb.github.io/gpuweb/#dom-gpubuffer-unmap

    if (!validateUnmap() && !m_device->isValid())
        return;

    decrementBufferMapCount();
    indirectBufferInvalidated();

#if CPU(X86_64) && (PLATFORM(MAC) || PLATFORM(MACCATALYST))
    ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    if (m_buffer.storageMode == MTLStorageModeManaged) {
        if (m_mappedAtCreation)
            [m_buffer didModifyRange:NSMakeRange(0, m_buffer.length)];
        else {
            for (const auto& mappedRange : m_mappedRanges)
                [m_buffer didModifyRange:NSMakeRange(static_cast<NSUInteger>(mappedRange.begin()), static_cast<NSUInteger>(mappedRange.end() - mappedRange.begin()))];
        }
    }
    ALLOW_DEPRECATED_DECLARATIONS_END
#endif

    setState(State::Unmapped);
    m_mappedRanges = MappedRanges();
}

void Buffer::setLabel(String&& label)
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        WebGPU::bufferSetLabel(this, label.createNSString().get());
        return;
    }
#endif
    m_buffer.label = label.createNSString().get();
}

uint64_t Buffer::initialSize() const
{
    return m_initialSize;
}

WebGPU::BufferMapState Buffer::mapState() const
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled())
        return WebGPU::bufferMapState(const_cast<Buffer*>(this));
#endif
    // https://gpuweb.github.io/gpuweb/#dom-gpubuffer-mapstate
    switch (m_state) {
    case State::Mapped:
    case State::MappedAtCreation:
        return WebGPU::BufferMapState::Mapped;
    case State::MappingPending:
        return WebGPU::BufferMapState::Pending;
    case State::Unmapped:
    case State::Destroyed:
        return WebGPU::BufferMapState::Unmapped;
    }
    RELEASE_ASSERT_NOT_REACHED();
}

uint64_t Buffer::currentSize() const
{
    return m_buffer.length;
}

bool Buffer::isValid() const
{
    return isDestroyed() || m_buffer;
}

static DrawIndexCacheContainerKey makeKey(uint32_t firstIndex, uint32_t indexCount, int32_t baseVertex, MTLIndexType indexType, uint32_t primitiveOffset, id<MTLIndirectCommandBuffer> icb)
{
    // For non-negative baseVertex, the value-side comparison (cached effectiveMinVertexCount <= new
    // effectiveMinVertexCount) is sufficient because index values are unsigned and the lower bound
    // is trivially zero. A negative baseVertex additionally constrains indices to be >= -baseVertex,
    // which the cached value does not capture, so it must be part of the key.
    return { firstIndex, indexCount, primitiveOffset | static_cast<uint32_t>(indexType << 1), static_cast<uint32_t>(icb.gpuResourceID._impl & 0xffffffff), static_cast<uint32_t>((icb.gpuResourceID._impl >> 32) & 0xffffffff), static_cast<uint32_t>(std::min(baseVertex, 0)) };
}

std::optional<DrawIndexCacheContainerIterator> Buffer::canSkipDrawIndexedValidation(uint32_t firstIndex, uint32_t indexCount, uint32_t vertexCount, int32_t baseVertex, MTLIndexType indexType, uint32_t primitiveOffset, id<MTLIndirectCommandBuffer> icb) const
{
    if (hasPendingRecordedIndexWrite())
        return std::nullopt;

    auto containerIt = m_drawIndexedCache.find(makeKey(firstIndex, indexCount, baseVertex, indexType, primitiveOffset, icb));
    if (containerIt != m_drawIndexedCache.end() && containerIt->value.indexContentsGeneration == m_indexContentsGeneration && containerIt->value.vertexCount <= vertexCount)
        return containerIt;

    return std::nullopt;
}

void Buffer::drawIndexedValidated(uint32_t firstIndex, uint32_t indexCount, uint32_t vertexCount, int32_t baseVertex, MTLIndexType indexType, uint32_t primitiveOffset, uint64_t validationGeneration, id<MTLIndirectCommandBuffer> icb)
{
    if (hasPendingRecordedIndexWrite())
        return;

    constexpr auto maxCacheSize = 1000000;
    if (m_drawIndexedCache.size() > maxCacheSize)
        invalidateDrawIndexedCache();

    m_drawIndexedCache.set(makeKey(firstIndex, indexCount, baseVertex, indexType, primitiveOffset, icb), DrawIndexValidationCacheEntry { vertexCount, validationGeneration });

    m_minValidatedVertexCount = std::min(m_minValidatedVertexCount, vertexCount);
}

template <typename T>
static bool verifyIndexBufferData(id<MTLBuffer> buffer, uint32_t firstIndex, uint32_t indexCount, uint32_t vertexCount, uint32_t primitiveRestart, uint32_t indexBufferOffsetInBytes = 0)
{
    auto indexData = span<T>(buffer, indexBufferOffsetInBytes);
    if (firstIndex + indexCount > indexData.size())
        return false;
    for (size_t index = firstIndex; index < firstIndex + indexCount; ++index) {
        T vertexIndex = primitiveRestart + indexData[index];
        if (vertexIndex >= vertexCount + primitiveRestart)
            return false;
    }

    return true;
}

// Mirrors what vsUshortIndexClamp()/vsUintIndexClamp() enforce on the GPU, over every index the clamp
// dispatch could have read: the dispatch's index count is itself clamped to the index buffer's length, and
// each fetched index is offset by primitiveRestart and saturating-added to baseVertex before the bounds
// comparison. Scanning the whole buffer rather than [indexStart, indexStart + indexCount) keeps this a
// superset of what the shader reads, since the baked slot holds an already-clamped index count while the
// indirect arguments still hold the values the page asked for.
template <typename T>
static bool verifyClampedIndirectIndexBufferData(id<MTLBuffer> buffer, uint64_t indexBufferOffsetInBytes, uint32_t vertexCount, uint32_t primitiveRestart, int32_t baseVertex)
{
    auto indexData = span<T>(buffer, indexBufferOffsetInBytes);
    if (indexData.empty())
        return false;

    auto vertexCountBound = static_cast<uint64_t>(vertexCount) + primitiveRestart;
    for (auto indexValue : indexData) {
        uint32_t vertexIndex = primitiveRestart + static_cast<uint32_t>(indexValue);
        auto shiftedVertexIndex = std::min<uint64_t>(static_cast<uint64_t>(vertexIndex) + static_cast<uint32_t>(baseVertex), UINT32_MAX);
        if (shiftedVertexIndex >= vertexCountBound)
            return false;
    }

    return true;
}

id<MTLBuffer> Buffer::snapshotRangeBeforeClear(Queue& queue, NSUInteger offset, NSUInteger size)
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled())
        return WebGPU::bufferSnapshotRangeBeforeClear(this, &queue, offset, size);
#endif
    if (offset >= m_buffer.length)
        return nil;

    size = std::min<NSUInteger>(size, m_buffer.length - offset);
    if (!size)
        return nil;

    id<MTLBuffer> snapshot = m_device->safeCreateBuffer(size, MTLStorageModePrivate);
    if (!snapshot)
        return nil;

    queue.copyBuffer(m_buffer, offset, snapshot, 0, size);
    return snapshot;
}

void Buffer::restoreSnapshotAfterCommit(CommandBuffer& commandBuffer, Queue& queue, id<MTLBuffer> snapshot, NSUInteger offset)
{
    commandBuffer.addPostCommitHandler([queue = protect(queue), snapshot, offset, protectedThis = protect(*this)](id<MTLCommandBuffer> mtlCommandBuffer) mutable {
        [mtlCommandBuffer waitUntilCompleted];
        protectedThis->m_clearedForCommandBuffer = 0;
        if (!snapshot)
            return;

        protectedThis->indirectBufferInvalidated();
        if (protectedThis->isDestroyed())
            return;

        queue->copyBuffer(snapshot, 0, protectedThis->m_buffer, offset, snapshot.length);
        queue->finalizeBlitCommandEncoder();
    });
}

void Buffer::clearIndexBufferForCommandBuffer(CommandBuffer& commandBuffer)
{
    auto commandBufferIdentity = reinterpret_cast<uintptr_t>(commandBuffer.commandBuffer());
    if (commandBufferIdentity && m_clearedForCommandBuffer == commandBufferIdentity)
        return;
    m_clearedForCommandBuffer = commandBufferIdentity;
    Ref queue = m_device->getQueue();
    id<MTLBuffer> priorData = snapshotRangeBeforeClear(queue, 0, m_buffer.length);

    queue->clearBuffer(m_buffer);
    queue->finalizeBlitCommandEncoder();
#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
    ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    if (m_buffer.storageMode == MTLStorageModeManaged)
        [m_buffer didModifyRange:NSMakeRange(0, m_buffer.length)];
    ALLOW_DEPRECATED_DECLARATIONS_END
#endif
    restoreSnapshotAfterCommit(commandBuffer, queue, priorData, 0);
}

void Buffer::takeSlowIndexValidationPath(CommandBuffer& commandBuffer, uint32_t firstIndex, uint32_t indexCount, MTLIndexType indexType, uint32_t primitiveOffset, uint32_t vertexCount)
{
    WTFLogAlways("WARNING: Severe performance penalty due to encoding drawIndexed calls out of order with submission"); // NOLINT
    Ref queue = m_device->getQueue();
    queue->waitForAllCommitedWorkToComplete();
    queue->synchronizeResourceAndWait(m_buffer);
    if (vertexCount == RenderBundleEncoder::invalidVertexInstanceCount)
        vertexCount -= primitiveOffset;
    bool verified = false;
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled())
        verified = m_buffer && WebGPU::bufferVerifyIndexData(m_buffer, firstIndex, indexCount, vertexCount, primitiveOffset, indexType == MTLIndexTypeUInt16);
    else
#endif
    if (indexType == MTLIndexTypeUInt16)
        verified = verifyIndexBufferData<uint16_t>(m_buffer, firstIndex, indexCount, vertexCount, primitiveOffset);
    else
        verified = verifyIndexBufferData<uint32_t>(m_buffer, firstIndex, indexCount, vertexCount, primitiveOffset);

    if (!verified)
        clearIndexBufferForCommandBuffer(commandBuffer);
}

void Buffer::takeSlowBundleIndirectDrawValidationPath(CommandBuffer& commandBuffer, const ReusedIndirectIndexedDraw& draw)
{
    WTFLogAlways("WARNING: Severe performance penalty due to writing an index buffer used by a render bundle's indirect draw out of order with submission"); // NOLINT
    Ref queue = m_device->getQueue();
    queue->waitForAllCommitedWorkToComplete();
    queue->synchronizeResourceAndWait(m_buffer);

    RefPtr indirectBuffer = draw.indirectBuffer;
    // The baked slot holds the baseVertex the clamp shader saw, so the arguments are only a usable stand-in
    // for it while nothing has rewritten them since. Anything else falls back to clearing unconditionally.
    id<MTLBuffer> indirectMTLBuffer = indirectBuffer && !indirectBuffer->isDestroyed() && indirectBuffer->contentsGeneration() == draw.indirectGeneration ? indirectBuffer->buffer() : nil;
    if (indirectMTLBuffer)
        queue->synchronizeResourceAndWait(indirectMTLBuffer);

    bool verified = false;
    if (indirectMTLBuffer && indirectMTLBuffer.length >= draw.indirectOffset + sizeof(MTLDrawIndexedPrimitivesIndirectArguments)) {
        auto argumentsSpan = span<MTLDrawIndexedPrimitivesIndirectArguments>(indirectMTLBuffer, draw.indirectOffset);
        if (argumentsSpan.data() && argumentsSpan.size()) {
            auto primitiveOffset = draw.primitiveType == MTLPrimitiveTypeLineStrip || draw.primitiveType == MTLPrimitiveTypeTriangleStrip ? 1u : 0u;
            auto vertexCount = draw.minVertexCount == RenderBundleEncoder::invalidVertexInstanceCount ? draw.minVertexCount - primitiveOffset : draw.minVertexCount;
            auto baseVertex = argumentsSpan.data()->baseVertex;
            verified = draw.indexType == MTLIndexTypeUInt16
                ? verifyClampedIndirectIndexBufferData<uint16_t>(m_buffer, draw.indexBufferOffset, vertexCount, primitiveOffset, baseVertex)
                : verifyClampedIndirectIndexBufferData<uint32_t>(m_buffer, draw.indexBufferOffset, vertexCount, primitiveOffset, baseVertex);
        }
    }

    if (!verified)
        clearIndexBufferForCommandBuffer(commandBuffer);
}

void Buffer::skippedDrawIndexedValidation(CommandEncoder& commandEncoder, DrawIndexCacheContainerIterator it)
{
    CommandEncoder::trackEncoder(commandEncoder, m_skippedValidationCommandEncoders);
    commandEncoder.skippedDrawIndexedValidation(m_buffer.gpuAddress, it);
}

void Buffer::skippedBundleIndirectDrawValidation(CommandEncoder& commandEncoder, ReusedIndirectIndexedDraw&& draw)
{
    commandEncoder.skippedBundleIndirectDrawValidation(m_buffer.gpuAddress, WTF::move(draw));
}

bool Buffer::didReadOOB(id<MTLIndirectCommandBuffer> icb) const
{
    auto it = m_didReadOOB.find(icb.gpuResourceID._impl);
    return it == m_didReadOOB.end() ? false : it->value;
}

void Buffer::didReadOOB(uint32_t v, id<MTLIndirectCommandBuffer> icb)
{
    m_didReadOOB.set(icb.gpuResourceID._impl, !!v || didReadOOB(icb));
}

void Buffer::indirectBufferInvalidated(CommandEncoder& commandEncoder)
{
    if (!m_usage.containsAny({ WebGPU::BufferUsage::Indirect, WebGPU::BufferUsage::Index }))
        return;

    indirectBufferInvalidated();

    if (!m_pendingIndexWriteCommandEncoders.add(commandEncoder.uniqueId()).isNewEntry)
        return;

    commandEncoder.addOnCommitHandler([weakThis = ThreadSafeWeakPtr { *this }, weakCommandEncoder = ThreadSafeWeakPtr { commandEncoder }](CommandBuffer&, CommandEncoder&) {
        if (!weakThis.get() || !weakCommandEncoder.get())
            return true;

        RefPtr protectedThis = weakThis.get();
        RefPtr commandEncoder = weakCommandEncoder.get();
        protectedThis->m_pendingIndexWriteCommandEncoders.remove(commandEncoder->uniqueId());
        protectedThis->indirectBufferInvalidated(commandEncoder.get());
        return true;
    });
}

static size_t computeSize(HashSet<uint64_t>& encoders, Device& device)
{
    encoders.removeIf([&](uint64_t encoderId) {
        return !device.commandEncoderFromIdentifier(encoderId);
    });
    return encoders.size();
}

bool Buffer::hasPendingRecordedIndexWrite() const
{
    return computeSize(m_pendingIndexWriteCommandEncoders, m_device.get());
}

bool Buffer::needsIndexValidation(uint32_t maxUnsignedIndex, uint16_t maxUshortIndex)
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled())
        return WebGPU::bufferNeedsIndexValidation(this, maxUnsignedIndex, maxUshortIndex);
#endif
    // Nothing has been validated since the last invalidation, so there is no cached verdict whose
    // assumptions a write could break.
    if (m_drawIndexedCache.isEmpty())
        return true;

    // Every live cache entry was proven against a vertex count of at least m_minValidatedVertexCount,
    // and the clamp shader accepts an index only if it is below the vertex count it was proven
    // against. A write whose largest value stays below that bound therefore cannot make any cached
    // draw fetch out of bounds no matter where in the buffer it lands, so the cached verdicts may be
    // kept. Both interpretations are checked because the cache is shared across index types.
    // Anything else has to be revalidated.
    return maxUnsignedIndex >= m_minValidatedVertexCount || maxUshortIndex >= m_minValidatedVertexCount;
}

void Buffer::invalidateDrawIndexedCache(CommandEncoder* commandEncoder)
{
    if (auto currentSize = computeSize(m_skippedValidationCommandEncoders, m_device.get())) {
        bool validationNotNeeded = currentSize == 1 && commandEncoder && commandEncoder == m_device->commandEncoderFromIdentifier(*m_skippedValidationCommandEncoders.begin().get());
        if (!validationNotNeeded)
            m_mustTakeSlowIndexValidationPath = true;
    }

    m_drawIndexedCache.clear();
    m_minValidatedVertexCount = UINT32_MAX;
}

void Buffer::indirectBufferInvalidated(CommandEncoder* commandEncoder)
{
    if (!m_usage.containsAny({ WebGPU::BufferUsage::Indirect, WebGPU::BufferUsage::Index }))
        return;

    invalidateDrawIndexedCache(commandEncoder);

    m_gpuResourceMap.clear();
    ++m_contentsGeneration;
    ++m_indexContentsGeneration;
    m_indexValueUpperBoundUint = UINT32_MAX;
    m_indexValueUpperBoundUshort = UINT16_MAX;
}

void Buffer::removeSkippedValidationCommandEncoder(uint64_t uniqueId)
{
    m_skippedValidationCommandEncoders.remove(uniqueId);
}

void Buffer::clearMustTakeSlowIndexValidationPath()
{
    if (computeSize(m_skippedValidationCommandEncoders, m_device.get()))
        return;
    m_mustTakeSlowIndexValidationPath = false;
}

} // namespace WebGPU::Metal
