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
#import "CommandEncoder.h"

#import "APIConversions.h"
#import "Buffer.h"
#import "CommandBuffer.h"
#import "ComputePassEncoder.h"
#import "Device.h"
#import "IsValidToUseWith.h"
#import "QuerySet.h"
#import "RenderPassEncoder.h"
#import "Texture.h"
#import "TextureOrTextureView.h"
#if ENABLE(WEBGPU_SWIFT)
#import "CxxBridging.h"
#import <WebGPU/CxxBridgingPublic.h>
#import <WebGPU/WebGPU.h>
#import "WebGPUSwift-Generated.h"
#endif
#import <wtf/Borrow.h>
#import <wtf/CheckedArithmetic.h>
#import <wtf/IndexedRange.h>
#import <wtf/TZoneMallocInlines.h>

@implementation TextureAndClearColor
- (instancetype)initWithTexture:(id<MTLTexture>)texture
{
    if (!(self = [super init]))
        return nil;

    _texture = texture;
    _clearColor = MTLClearColorMake(0, 0, 0, 0);

    return self;
}
@end

namespace WebGPU::Metal {

#define GENERATE_INVALID_ENCODER_STATE_ERROR() \
if (m_state == EncoderState::Ended) \
    protect(m_device)->generateAValidationError([NSString stringWithFormat:@"%s: encoder state is %@", __PRETTY_FUNCTION__, encoderStateName()]); \
else \
    makeInvalid(m_lastErrorString ?: @"Encoder state is locked");

void CommandEncoder::generateInvalidEncoderStateError()
{
    GENERATE_INVALID_ENCODER_STATE_ERROR();
}

NODELETE static MTLLoadAction loadAction(std::optional<WebGPU::LoadOp> loadOp, bool readOnly = false)
{
    if (!loadOp)
        return readOnly ? MTLLoadActionLoad : MTLLoadActionDontCare;
    switch (*loadOp) {
    case WebGPU::LoadOp::Load:
        return MTLLoadActionLoad;
    case WebGPU::LoadOp::Clear:
        return MTLLoadActionClear;
    }
}

NODELETE static MTLStoreAction storeAction(std::optional<WebGPU::StoreOp> storeOp, bool hasResolveTarget = false)
{
    if (!storeOp)
        return hasResolveTarget ? MTLStoreActionMultisampleResolve : MTLStoreActionDontCare;
    switch (*storeOp) {
    case WebGPU::StoreOp::Store:
        return hasResolveTarget ? MTLStoreActionStoreAndMultisampleResolve : MTLStoreActionStore;
    case WebGPU::StoreOp::Discard:
        return hasResolveTarget ? MTLStoreActionMultisampleResolve : MTLStoreActionDontCare;
    }
}

RefPtr<WebGPU::CommandEncoder> Device::createCommandEncoder(const WebGPU::CommandEncoderDescriptor& descriptor)
{
    if (!isValid())
        return CommandEncoder::createInvalid(*this);

    captureFrameIfNeeded();
    // https://gpuweb.github.io/gpuweb/#dom-gpudevice-createcommandencoder

    auto *commandBufferDescriptor = [MTLCommandBufferDescriptor new];
    auto commandBuffer = protect(m_defaultQueue)->commandBufferWithDescriptor(commandBufferDescriptor);
    if (!commandBuffer)
        return CommandEncoder::createInvalid(*this);

    commandBuffer.label = descriptor.label.createNSString().get();

    auto commandEncoder = CommandEncoder::create(commandBuffer, *this, generateCommandEncoderId());
    m_commandEncoderMap.set(commandEncoder->uniqueId(), commandEncoder.ptr());
    return commandEncoder;
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(CommandEncoder);

CommandEncoder::CommandEncoder(id<MTLCommandBuffer> commandBuffer, Device& device, uint64_t uniqueId)
    : m_commandBuffer(commandBuffer)
    , m_device(device)
    , m_uniqueId(uniqueId)
{
#if CPU(X86_64) && (PLATFORM(MAC) || PLATFORM(MACCATALYST))
    m_managedTextures = [NSMutableSet set];
    m_managedBuffers = [NSMutableSet set];
#endif
    if (device.isShaderValidationEnabled()) {
        m_retainedBuffers = [NSMutableSet set];
        m_retainedTextures = [NSMutableSet set];
        m_retainedICBs = [NSMutableSet set];
    }
    m_retainedTimestampBuffers = [NSMutableSet set];

    addOnCommitHandler([](CommandBuffer& commandBuffer, CommandEncoder& commandEncoder) {
        for (auto& [bufferIdentifier, skippedDrawIndexedValidationKeys] : commandEncoder.m_skippedDrawIndexedValidationKeys) {
            RefPtr apiBuffer = commandBuffer.device().lookupBuffer(bufferIdentifier);
            if (!apiBuffer)
                continue;
            apiBuffer->removeSkippedValidationCommandEncoder(commandEncoder.uniqueId());
            if (apiBuffer->mustTakeSlowIndexValidationPath()) {
                for (auto& keyValuePair : borrow(skippedDrawIndexedValidationKeys)) {
                    auto& key = keyValuePair.first;
                    auto& value = keyValuePair.second;
                    apiBuffer->takeSlowIndexValidationPath(commandBuffer, key.firstIndex, key.indexCount, key.indexType(), key.primitiveOffset(), value);
                    commandBuffer.addPostCommitHandler([bufferIdentifier, device = protect(commandBuffer.device())](id<MTLCommandBuffer>) {
                        if (RefPtr apiBuffer = device->lookupBuffer(bufferIdentifier))
                            apiBuffer->clearMustTakeSlowIndexValidationPath();
                    });
                }
            }
        }
        for (auto& [bufferIdentifier, reusedIndirectIndexedDraws] : commandEncoder.m_reusedIndirectIndexedDraws) {
            RefPtr apiBuffer = commandBuffer.device().lookupBuffer(bufferIdentifier);
            if (!apiBuffer)
                continue;
            for (auto& draw : borrow(reusedIndirectIndexedDraws)) {
                bool indexContentsUnchanged = draw.indexGeneration == apiBuffer->indexContentsGeneration();
                // A still-recorded write bumped the generation already, so equality does not rule it out.
                if (indexContentsUnchanged && apiBuffer->hasPendingRecordedIndexWrite())
                    indexContentsUnchanged = false;
                if (indexContentsUnchanged)
                    continue;
                apiBuffer->takeSlowBundleIndirectDrawValidationPath(commandBuffer, draw);
            }
        }
        for (Ref group : commandEncoder.m_bindGroups)
            group->rebindSamplersIfNeeded();

        return true;
    });
}

CommandEncoder::CommandEncoder(Device& device)
    : m_device(device)
    // Invalid encoders take an id from the same counter as valid ones, so ~CommandEncoder() never
    // reads an uninitialized m_uniqueId nor evicts a live encoder. rdar://178679545
    , m_uniqueId(device.generateCommandEncoderId())
{
}

void CommandEncoder::retainTimestampsForOneUpdateLoop()
{
    // Workaround for rdar://143905417
    m_device->getQueue()->retainTimestampsForOneUpdate(m_retainedTimestampBuffers);
}

CommandEncoder::~CommandEncoder()
{
    finalizeBlitCommandEncoder();
    releasePriorCommandBuffers();
    m_device->getQueue()->removeMTLCommandBuffer(m_commandBuffer);
    retainTimestampsForOneUpdateLoop();
    m_commandBuffer = nil; // Do not remove, this is needed to workaround rdar://143905417
    clearTracking();
    m_device->getQueue()->discardProvisionalTextureClears(m_uniqueId);
    m_device->removeCommandEncoder(m_uniqueId);
}

void CommandEncoder::releasePriorCommandBuffers()
{
    auto priorCommandBuffers = std::exchange(m_priorCommandBuffers, { });
    Ref queue = m_device->getQueue();
    for (auto& commandBuffer : borrow(priorCommandBuffers))
        queue->removeMTLCommandBuffer(commandBuffer.get());
}

void CommandEncoder::rotateCommandBufferIfNeeded()
{
    constexpr uint32_t maxRenderCommandEncodersPerCommandBuffer = 4096;
    if (m_renderCommandEncoderCount < maxRenderCommandEncodersPerCommandBuffer)
        return;

    // The blit encoder belongs to the buffer being retired, so it has to be ended before the swap:
    // afterwards finalizeBlitCommandEncoder() would look it up against the new buffer and find
    // nothing, leaving the retired buffer with an open encoder.
    finalizeBlitCommandEncoder();

    if (!m_commandBuffer || m_existingCommandEncoder || m_commandBuffer.status >= MTLCommandBufferStatusEnqueued)
        return;

    id<MTLCommandBuffer> nextCommandBuffer = m_device->getQueue()->commandBufferWithDescriptor([MTLCommandBufferDescriptor new]);
    if (!nextCommandBuffer)
        return;

    nextCommandBuffer.label = m_commandBuffer.label;
    m_priorCommandBuffers.append(m_commandBuffer);
    m_commandBuffer = nextCommandBuffer;
    m_renderCommandEncoderCount = 0;
}

void CommandEncoder::addDeferredPassReplay(Function<void(id<MTLCommandBuffer>)>&& replay)
{
    finalizeBlitCommandEncoder();
    if (!m_commandBuffer || m_existingCommandEncoder || m_commandBuffer.status >= MTLCommandBufferStatusEnqueued)
        return;

    Ref queue = m_device->getQueue();
    id<MTLCommandBuffer> deferredCommandBuffer = queue->commandBufferWithDescriptor([MTLCommandBufferDescriptor new]);
    id<MTLCommandBuffer> nextCommandBuffer = queue->commandBufferWithDescriptor([MTLCommandBufferDescriptor new]);
    if (!deferredCommandBuffer || !nextCommandBuffer) {
        if (deferredCommandBuffer)
            queue->removeMTLCommandBuffer(deferredCommandBuffer);
        if (nextCommandBuffer)
            queue->removeMTLCommandBuffer(nextCommandBuffer);
        replay(m_commandBuffer);
        return;
    }

    deferredCommandBuffer.label = m_commandBuffer.label;
    nextCommandBuffer.label = m_commandBuffer.label;
    queue->registerDeferredPassReplay(deferredCommandBuffer, WTF::move(replay));
    m_priorCommandBuffers.append(m_commandBuffer);
    m_priorCommandBuffers.append(deferredCommandBuffer);
    m_commandBuffer = nextCommandBuffer;
    m_renderCommandEncoderCount = 0;
}

id<MTLRenderCommandEncoder> CommandEncoder::makeRenderCommandEncoder(MTLRenderPassDescriptor* descriptor)
{
    if (!m_device->isValid())
        return nil;

    ASSERT(!m_existingCommandEncoder);
    id<MTLRenderCommandEncoder> renderCommandEncoder = [m_commandBuffer renderCommandEncoderWithDescriptor:descriptor];
    if (!renderCommandEncoder)
        return nil;

    setExistingEncoder(renderCommandEncoder);
    didCreateRenderCommandEncoder();
    return renderCommandEncoder;
}

bool CommandEncoder::canDeferRenderCommandEncoder(MTLRenderPassDescriptor* descriptor) const
{
    if (m_device->enableEncoderTimestamps())
        return false;

    if (descriptor.visibilityResultBuffer || descriptor.rasterizationRateMap)
        return false;

    for (NSUInteger i = 0; i < 8; ++i) {
        // MTLRenderPassColorAttachmentDescriptorArray is bounds-checked internally.
        MTLRenderPassColorAttachmentDescriptor *attachment = descriptor.colorAttachments[i];
        if (!attachment.texture)
            continue;
        if (attachment.loadAction != MTLLoadActionLoad || attachment.storeAction != MTLStoreActionStore || attachment.resolveTexture)
            return false;
    }

    if (descriptor.depthAttachment.texture && (descriptor.depthAttachment.loadAction != MTLLoadActionLoad || descriptor.depthAttachment.storeAction != MTLStoreActionStore))
        return false;

    if (descriptor.stencilAttachment.texture && (descriptor.stencilAttachment.loadAction != MTLLoadActionLoad || descriptor.stencilAttachment.storeAction != MTLStoreActionStore))
        return false;

    return true;
}

void CommandEncoder::encodeDeferredRenderPassTimestamps(MTLRenderPassDescriptor* descriptor)
{
    id<MTLCounterSampleBuffer> sampleBuffer = descriptor.sampleBufferAttachments[0].sampleBuffer;
    if (!sampleBuffer || !m_commandBuffer || m_existingCommandEncoder || m_commandBuffer.status >= MTLCommandBufferStatusEnqueued)
        return;

    MTLComputePassDescriptor* computePassDescriptor = [MTLComputePassDescriptor new];
    computePassDescriptor.dispatchType = MTLDispatchTypeSerial;
    computePassDescriptor.sampleBufferAttachments[0].sampleBuffer = sampleBuffer;
    computePassDescriptor.sampleBufferAttachments[0].startOfEncoderSampleIndex = descriptor.sampleBufferAttachments[0].startOfVertexSampleIndex;
    computePassDescriptor.sampleBufferAttachments[0].endOfEncoderSampleIndex = descriptor.sampleBufferAttachments[0].endOfFragmentSampleIndex;

    id<MTLComputeCommandEncoder> computeCommandEncoder = [m_commandBuffer computeCommandEncoderWithDescriptor:computePassDescriptor];
    setExistingEncoder(computeCommandEncoder);
    endEncoding(computeCommandEncoder);
}

id<MTLBlitCommandEncoder> CommandEncoder::ensureBlitCommandEncoder()
{
    if (m_commandBuffer.status >= MTLCommandBufferStatusEnqueued) {
        m_blitCommandEncoder = nil;
        return nil;
    }

    if (m_blitCommandEncoder) {
        if (encoderIsCurrent(m_blitCommandEncoder))
            return m_blitCommandEncoder;

        finalizeBlitCommandEncoder();
    }

    if (!m_device->isValid())
        return nil;

    MTLBlitPassDescriptor *descriptor = [MTLBlitPassDescriptor new];
    m_blitCommandEncoder = [m_commandBuffer blitCommandEncoderWithDescriptor:descriptor];
    setExistingEncoder(m_blitCommandEncoder);

    return m_blitCommandEncoder;
}

void CommandEncoder::finalizeBlitCommandEncoder()
{
    if (!encoderIsCurrent(m_blitCommandEncoder))
        return;

    endEncoding(m_blitCommandEncoder);
    m_blitCommandEncoder = nil;
    setExistingEncoder(nil);
}

NODELETE static uint32_t timestampWriteIndex(std::optional<uint32_t> writeIndex)
{
    return writeIndex.value_or(0);
}

NODELETE static NSUInteger timestampWriteIndex(std::optional<uint32_t> writeIndex, NSUInteger defaultValue, uint32_t offset)
{
    return writeIndex ? (static_cast<NSUInteger>(*writeIndex) + offset) : defaultValue;
}

static NSString* errorValidatingTimestampWrites(const auto& timestampWrites, const CommandEncoder& commandEncoder)
{
    if (timestampWrites) {
        if (!protect(commandEncoder.device())->hasFeature(WebGPU::FeatureName::TimestampQuery))
            return @"device does not have timestamp query feature";

        const auto& timestampWrite = *timestampWrites;
        Ref querySet = metal(timestampWrite.querySet);
        if (querySet->type() != WebGPU::QueryType::Timestamp)
            return [NSString stringWithFormat:@"query type is not timestamp but %s", querySet->type() ? "occlusion" : "invalid"];

        if (!isValidToUseWith(querySet, commandEncoder))
            return @"device mismatch";

        auto querySetCount = querySet->count();
        auto beginningOfPassWriteIndex = timestampWriteIndex(timestampWrite.beginningOfPassWriteIndex);
        auto endOfPassWriteIndex = timestampWriteIndex(timestampWrite.endOfPassWriteIndex);
        if (beginningOfPassWriteIndex >= querySetCount || endOfPassWriteIndex >= querySetCount || timestampWrite.beginningOfPassWriteIndex == timestampWrite.endOfPassWriteIndex)
            return [NSString stringWithFormat:@"writeIndices mismatch: beginningOfPassWriteIndex(%u) >= querySetCount(%u) || endOfPassWriteIndex(%u) >= querySetCount(%u) || timestampWrite.beginningOfPassWriteIndex(%u) == timestampWrite.endOfPassWriteIndex(%u)", beginningOfPassWriteIndex, querySetCount, endOfPassWriteIndex, querySetCount, timestampWrite.beginningOfPassWriteIndex.value_or(WGPU_QUERY_SET_INDEX_UNDEFINED), timestampWrite.endOfPassWriteIndex.value_or(WGPU_QUERY_SET_INDEX_UNDEFINED)];
    }

    return nil;
}

NSString* CommandEncoder::errorValidatingComputePassDescriptor(const WebGPU::ComputePassDescriptor& descriptor) const
{
    return errorValidatingTimestampWrites(descriptor.timestampWrites, *this);
}

RefPtr<WebGPU::ComputePassEncoder> CommandEncoder::beginComputePass(const std::optional<WebGPU::ComputePassDescriptor>& descriptor)
{
    return beginComputePass(descriptor ? *descriptor : WebGPU::ComputePassDescriptor { });
}

RefPtr<WebGPU::RenderPassEncoder> CommandEncoder::beginInvalidRenderPass(String&& error)
{
    return RenderPassEncoder::createInvalid(*this, m_device, error.createNSString().get());
}

RefPtr<WebGPU::ComputePassEncoder> CommandEncoder::beginInvalidComputePass(String&& error)
{
    return ComputePassEncoder::createInvalid(*this, m_device, error.createNSString().get());
}

void CommandEncoder::copyBufferToBuffer(const WebGPU::Buffer& source, uint64_t sourceOffset, WebGPU::Buffer& destination, uint64_t destinationOffset, uint64_t size)
{
    copyBufferToBuffer(downcast<Buffer>(source), sourceOffset, downcast<Buffer>(destination), destinationOffset, size);
}

void CommandEncoder::clearBuffer(WebGPU::Buffer& buffer, uint64_t offset, std::optional<uint64_t> size)
{
    clearBuffer(downcast<Buffer>(buffer), offset, size);
}

void CommandEncoder::writeTimestamp(WebGPU::QuerySet& querySet, uint32_t queryIndex)
{
    writeTimestamp(downcast<QuerySet>(querySet), queryIndex);
}

void CommandEncoder::resolveQuerySet(const WebGPU::QuerySet& querySet, uint32_t firstQuery, uint32_t queryCount, WebGPU::Buffer& destination, uint64_t destinationOffset)
{
    resolveQuerySet(downcast<QuerySet>(querySet), firstQuery, queryCount, downcast<Buffer>(destination), destinationOffset);
}

Ref<ComputePassEncoder> CommandEncoder::beginComputePass(const WebGPU::ComputePassDescriptor& descriptor)
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        auto encoder = commandEncoderBeginComputePass(this, descriptor);
        if (encoder->isValid() && descriptor.timestampWrites)
            recordTimestampWrites(*descriptor.timestampWrites);
        return encoder;
    }
#endif

    if (!prepareTheEncoderState()) {
        GENERATE_INVALID_ENCODER_STATE_ERROR();
        // https://gpuweb.github.io/gpuweb/#dom-gpucomputepassencoder-end
        // A pass begun while the command encoder was already locked by another pass never took the
        // encoder over. Ending it is a validation error the page can catch, not a no-op.
        return ComputePassEncoder::createInvalidWithEncoderStateNotOpen(*this, m_device, @"encoder state is invalid");
    }

    if (NSString* error = errorValidatingComputePassDescriptor(descriptor))
        return ComputePassEncoder::createInvalid(*this, m_device, error);

    if (m_commandBuffer.status >= MTLCommandBufferStatusEnqueued)
        return ComputePassEncoder::createInvalid(*this, m_device, @"command buffer has already been committed");

    finalizeBlitCommandEncoder();

    if (!m_device->isValid())
        return ComputePassEncoder::createInvalid(*this, m_device, @"GPUDevice was invalid, this will be an error submitting the command buffer");

    MTLComputePassDescriptor* computePassDescriptor = [MTLComputePassDescriptor new];
    computePassDescriptor.dispatchType = MTLDispatchTypeSerial;
    QuerySet::CounterSampleBuffer counterSampleBuffer;
    if (auto& apiTimestampWrites = descriptor.timestampWrites) {
        Ref timestampWrites = metal(apiTimestampWrites->querySet);
        counterSampleBuffer = timestampWrites->counterSampleBufferWithOffset();
        timestampWrites->setCommandEncoder(*this);
        recordTimestampWrites(*apiTimestampWrites);
    }

    if (m_device->enableEncoderTimestamps() || counterSampleBuffer.buffer) {
        auto& timestampWrites = descriptor.timestampWrites;
        computePassDescriptor.sampleBufferAttachments[0].sampleBuffer = counterSampleBuffer.buffer ?: m_device->timestampsBuffer(m_commandBuffer, 2);
        computePassDescriptor.sampleBufferAttachments[0].startOfEncoderSampleIndex = timestampWrites ? timestampWriteIndex(timestampWrites->beginningOfPassWriteIndex, MTLCounterDontSample, counterSampleBuffer.offset) : 0;
        computePassDescriptor.sampleBufferAttachments[0].endOfEncoderSampleIndex = timestampWrites ? timestampWriteIndex(timestampWrites->endOfPassWriteIndex, MTLCounterDontSample, counterSampleBuffer.offset) : 1;
        m_device->trackTimestampsBuffer(m_commandBuffer, counterSampleBuffer.buffer);
    }

    id<MTLComputeCommandEncoder> computeCommandEncoder = [m_commandBuffer computeCommandEncoderWithDescriptor:computePassDescriptor];
    setExistingEncoder(computeCommandEncoder);
    computeCommandEncoder.label = descriptor.label.createNSString().get();

    return ComputePassEncoder::create(computeCommandEncoder, descriptor, *this, m_device);
}

void CommandEncoder::setExistingEncoder(id<MTLCommandEncoder> encoder)
{
    ASSERT(!m_existingCommandEncoder || !encoder);
    m_existingCommandEncoder = encoder;
    m_device->getQueue()->setEncoderForBuffer(m_commandBuffer, encoder);
}

void CommandEncoder::discardCommandBuffer()
{
    releasePriorCommandBuffers();
    m_device->getQueue()->discardProvisionalTextureClears(m_uniqueId);

    if (!m_commandBuffer || m_commandBuffer.status >= MTLCommandBufferStatusCommitted) {
        retainTimestampsForOneUpdateLoop();
        m_commandBuffer = nil;
        return;
    }

    id<MTLCommandEncoder> existingEncoder = m_device->getQueue()->encoderForBuffer(m_commandBuffer);
    Ref queue = m_device->getQueue();
    queue->endEncoding(existingEncoder, m_commandBuffer);
    queue->removeMTLCommandBuffer(m_commandBuffer);
    retainTimestampsForOneUpdateLoop();
    m_commandBuffer = nil;
}

void CommandEncoder::endEncoding(id<MTLCommandEncoder> encoder)
{
    Ref queue = m_device->getQueue();
    id<MTLCommandEncoder> existingEncoder = queue->encoderForBuffer(m_commandBuffer);
    if (existingEncoder != encoder) {
        queue->endEncoding(existingEncoder, m_commandBuffer);
        setExistingEncoder(nil);
        if (m_lastErrorString)
            discardCommandBuffer();
        return;
    }

    queue->endEncoding(m_existingCommandEncoder, m_commandBuffer);
    setExistingEncoder(nil);
    m_blitCommandEncoder = nil;
    if (m_lastErrorString)
        discardCommandBuffer();
}

NSString* CommandEncoder::errorValidatingRenderPassDescriptor(const WebGPU::RenderPassDescriptor& descriptor) const
{
    if (auto& apiOcclusionQuery = descriptor.occlusionQuerySet) {
        Ref occlusionQuery = metal(*apiOcclusionQuery);
        if (!isValidToUseWith(occlusionQuery, *this))
            return @"occlusion query does not match the device";
        if (occlusionQuery->type() != WebGPU::QueryType::Occlusion)
            return @"occlusion query type is not occlusion";
    }

    return errorValidatingTimestampWrites(descriptor.timestampWrites, *this);
}

bool Device::isStencilOnlyFormat(MTLPixelFormat format)
{
    switch (format) {
    case MTLPixelFormatStencil8:
    case MTLPixelFormatX32_Stencil8:
        return true;
    default:
        return false;
    }
}

id<MTLFunction> Device::nopVertexFunction(id<MTLDevice> device)
{
    static id<MTLFunction> function = [&] {
        NSError *error = nil;
        MTLCompileOptions* options = [MTLCompileOptions new];
        ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        options.fastMathEnabled = YES;
        ALLOW_DEPRECATED_DECLARATIONS_END
        id<MTLLibrary> library = [device newLibraryWithSource:@"[[vertex]] float4 vsNop() { return (float4)0; }" options:options error:&error];
        if (error)
            WTFLogAlways("%@", error); // NOLINT
        return [library newFunctionWithName:@"vsNop"];
    }();

    return function;
}

id<MTLDepthStencilState> Device::clearDepthStencilState() const
{
    if (!m_device)
        return nil;
    if (!m_clearDepthStencilState) {
        MTLDepthStencilDescriptor *depthStencilDescriptor = [MTLDepthStencilDescriptor new];
        depthStencilDescriptor.depthWriteEnabled = NO;
        m_clearDepthStencilState = [m_device newDepthStencilStateWithDescriptor:depthStencilDescriptor];
    }
    return m_clearDepthStencilState;
}

struct ClearRenderPipelineKey {
    uintptr_t devicePtr { 0 };
    uint32_t sampleCount { 0 };
    std::array<uint16_t, 8> colorFormats { };
    uint16_t depthFormat { 0 };
    uint16_t stencilFormat { 0 };
    bool isEmptyValue { false };
    bool isDeletedValue { false };

    friend bool operator==(const ClearRenderPipelineKey&, const ClearRenderPipelineKey&) = default;
};

struct ClearRenderPipelineKeyHash {
    static unsigned hash(const ClearRenderPipelineKey& key)
    {
        unsigned h = WTF::pairIntHash(WTF::intHash(static_cast<uint64_t>(key.devicePtr)), WTF::intHash(key.sampleCount));
        for (size_t i = 0; i < key.colorFormats.size(); i += 2)
            h = WTF::pairIntHash(h, WTF::intHash((static_cast<uint32_t>(key.colorFormats[i]) << 16) | key.colorFormats[i + 1]));
        uint64_t depthStencilAndFlags = (static_cast<uint64_t>(key.depthFormat) << 24)
            | (static_cast<uint64_t>(key.stencilFormat) << 8)
            | (key.isEmptyValue ? 2u : 0u)
            | (key.isDeletedValue ? 1u : 0u);
        return WTF::pairIntHash(h, WTF::intHash(depthStencilAndFlags));
    }
    static bool equal(const ClearRenderPipelineKey& a, const ClearRenderPipelineKey& b) { return a == b; }
    static constexpr bool safeToCompareToEmptyOrDeleted = true;
};

struct ClearRenderPipelineKeyTraits : WTF::SimpleClassHashTraits<ClearRenderPipelineKey> {
    static constexpr bool emptyValueIsZero = false;
    static ClearRenderPipelineKey emptyValue()
    {
        ClearRenderPipelineKey key;
        key.isEmptyValue = true;
        return key;
    }
    static void constructDeletedValue(ClearRenderPipelineKey& slot)
    {
        slot = ClearRenderPipelineKey { };
        slot.isDeletedValue = true;
    }
    static bool isDeletedValue(const ClearRenderPipelineKey& value) { return value.isDeletedValue; }
};

id<MTLRenderPipelineState> Device::clearRenderPipelineState(NSUInteger sampleCount, MTLPixelFormat color0, MTLPixelFormat color1, MTLPixelFormat color2, MTLPixelFormat color3, MTLPixelFormat color4, MTLPixelFormat color5, MTLPixelFormat color6, MTLPixelFormat color7, MTLPixelFormat depthFormat, MTLPixelFormat stencilFormat) const
{
    if (!m_device || !sampleCount)
        return nil;

    ClearRenderPipelineKey key {
        .devicePtr = reinterpret_cast<uintptr_t>((__bridge void*)m_device),
        .sampleCount = static_cast<uint32_t>(sampleCount),
        .colorFormats = {
            static_cast<uint16_t>(color0), static_cast<uint16_t>(color1),
            static_cast<uint16_t>(color2), static_cast<uint16_t>(color3),
            static_cast<uint16_t>(color4), static_cast<uint16_t>(color5),
            static_cast<uint16_t>(color6), static_cast<uint16_t>(color7),
        },
        .depthFormat = static_cast<uint16_t>(depthFormat),
        .stencilFormat = static_cast<uint16_t>(stencilFormat),
    };

    static WTF::Lock cacheLock;
    static LazyNeverDestroyed<HashMap<ClearRenderPipelineKey, RetainPtr<id<MTLRenderPipelineState>>, ClearRenderPipelineKeyHash, ClearRenderPipelineKeyTraits>> cache;
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [&] {
        cache.construct();
    });

    {
        Locker locker { cacheLock };
        if (auto it = cache->find(key); it != cache->end())
            return it->value.get();
    }

    MTLRenderPipelineDescriptor *mtlRenderPipelineDescriptor = [MTLRenderPipelineDescriptor new];
    const std::array<MTLPixelFormat, 8> colors { color0, color1, color2, color3, color4, color5, color6, color7 };
    for (size_t i = 0; i < colors.size(); ++i) {
        if (colors[i] != MTLPixelFormatInvalid) {
            const auto& mtlColorAttachment = mtlRenderPipelineDescriptor.colorAttachments[i];
            mtlColorAttachment.pixelFormat = colors[i];
            mtlColorAttachment.blendingEnabled = NO;
        }
    }
    mtlRenderPipelineDescriptor.depthAttachmentPixelFormat = depthFormat;
    mtlRenderPipelineDescriptor.stencilAttachmentPixelFormat = stencilFormat;

    id<MTLFunction> function = Device::nopVertexFunction(m_device);
    RELEASE_ASSERT(function);
    mtlRenderPipelineDescriptor.vertexFunction = function;
    mtlRenderPipelineDescriptor.fragmentFunction = nil;
    mtlRenderPipelineDescriptor.rasterSampleCount = sampleCount;
    mtlRenderPipelineDescriptor.inputPrimitiveTopology = MTLPrimitiveTopologyClassPoint;

    NSError *error = nil;
    id<MTLRenderPipelineState> pso = [m_device newRenderPipelineStateWithDescriptor:mtlRenderPipelineDescriptor error:&error];
    RELEASE_ASSERT(!error);
    ASSERT_UNUSED(error, !error);

    if (pso) {
        Locker locker { cacheLock };
        if (cache->size() >= 1024)
            cache->clear();
        cache->set(key, pso);
    }
    return pso;
}

static std::pair<id<MTLRenderPipelineState>, id<MTLDepthStencilState>> createSimplePso(NSMutableDictionary<NSNumber*, TextureAndClearColor*> *attachmentsToClear, id<MTLTexture> depthStencilAttachmentToClear, bool depthAttachmentToClear, bool stencilAttachmentToClear, const Device& device)
{
    NSUInteger sampleCount = 0;
    std::array<MTLPixelFormat, 8> colorFormats { MTLPixelFormatInvalid, MTLPixelFormatInvalid, MTLPixelFormatInvalid, MTLPixelFormatInvalid, MTLPixelFormatInvalid, MTLPixelFormatInvalid, MTLPixelFormatInvalid, MTLPixelFormatInvalid };
    for (NSNumber *key in attachmentsToClear) {
        int i = key.intValue;
        TextureAndClearColor *textureAndClearColor = [attachmentsToClear objectForKey:key];
        id<MTLTexture> t = textureAndClearColor.texture;
        sampleCount = t.sampleCount;
        if (i >= 0 && static_cast<size_t>(i) < colorFormats.size())
            colorFormats[static_cast<size_t>(i)] = t.pixelFormat;
    }

    MTLPixelFormat depthFormat = MTLPixelFormatInvalid;
    MTLPixelFormat stencilFormat = MTLPixelFormatInvalid;
    id<MTLDepthStencilState> depthStencil = nil;
    if (depthStencilAttachmentToClear) {
        id<MTLTexture> t = depthStencilAttachmentToClear;
        sampleCount = t.sampleCount;
        depthFormat = (!depthAttachmentToClear || Device::isStencilOnlyFormat(t.pixelFormat)) ? MTLPixelFormatInvalid : t.pixelFormat;
        if ((stencilAttachmentToClear || depthAttachmentToClear) && (t.pixelFormat == MTLPixelFormatDepth32Float_Stencil8 || t.pixelFormat == MTLPixelFormatStencil8 || t.pixelFormat == MTLPixelFormatX32_Stencil8))
            stencilFormat = t.pixelFormat;
        depthStencil = device.clearDepthStencilState();
    }

    RELEASE_ASSERT(sampleCount);
    id<MTLRenderPipelineState> pso = device.clearRenderPipelineState(sampleCount, colorFormats[0], colorFormats[1], colorFormats[2], colorFormats[3], colorFormats[4], colorFormats[5], colorFormats[6], colorFormats[7], depthFormat, stencilFormat);
    return std::make_pair(pso, depthStencil);
}

void CommandEncoder::runClearEncoder(NSMutableDictionary<NSNumber*, TextureAndClearColor*> *attachmentsToClear, id<MTLTexture> depthStencilAttachmentToClear, bool depthAttachmentToClear, bool stencilAttachmentToClear, float depthClearValue, uint32_t stencilClearValue, id<MTLRenderCommandEncoder> existingEncoder)
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        commandEncoderRunClearEncoder(this, attachmentsToClear, depthStencilAttachmentToClear, depthAttachmentToClear, stencilAttachmentToClear, depthClearValue, stencilClearValue, existingEncoder);
        return;
    }
#endif

    if (!attachmentsToClear.count && !depthAttachmentToClear && !stencilAttachmentToClear) {
        endEncoding(existingEncoder);
        return;
    }

    if (!stencilAttachmentToClear && !depthAttachmentToClear)
        depthStencilAttachmentToClear = nil;

    id<MTLDevice> device = m_device->device();
    if (!device) {
        endEncoding(existingEncoder);
        return;
    }
    id<MTLRenderCommandEncoder> clearRenderCommandEncoder = existingEncoder;
    if (!clearRenderCommandEncoder) {
        MTLRenderPassDescriptor* clearDescriptor = [MTLRenderPassDescriptor new];
        if (depthAttachmentToClear) {
            clearDescriptor.depthAttachment.loadAction = MTLLoadActionClear;
            clearDescriptor.depthAttachment.storeAction = MTLStoreActionStore;
            clearDescriptor.depthAttachment.clearDepth = depthClearValue;
            clearDescriptor.depthAttachment.texture = depthStencilAttachmentToClear;
        }

        if (stencilAttachmentToClear) {
            clearDescriptor.stencilAttachment.loadAction = MTLLoadActionClear;
            clearDescriptor.stencilAttachment.storeAction = MTLStoreActionStore;
            clearDescriptor.stencilAttachment.clearStencil = stencilClearValue;
            clearDescriptor.stencilAttachment.texture = depthStencilAttachmentToClear;
        } else if (depthAttachmentToClear && depthStencilAttachmentToClear) {
            // Depth is being pre-cleared but stencil has valid data (previously cleared).
            // Load the stencil to preserve it — without this, the pre-clear pass uses
            // MTLLoadActionDontCare for stencil, silently discarding what was written.
            MTLPixelFormat fmt = depthStencilAttachmentToClear.pixelFormat;
            bool hasStencil = (fmt == MTLPixelFormatDepth32Float_Stencil8
                || fmt == MTLPixelFormatX32_Stencil8
                || fmt == MTLPixelFormatStencil8);
            if (hasStencil) {
                clearDescriptor.stencilAttachment.loadAction = MTLLoadActionLoad;
                clearDescriptor.stencilAttachment.storeAction = MTLStoreActionStore;
                clearDescriptor.stencilAttachment.texture = depthStencilAttachmentToClear;
            }
        }

        if (!attachmentsToClear.count) {
            RELEASE_ASSERT(depthStencilAttachmentToClear);
            clearDescriptor.defaultRasterSampleCount = depthStencilAttachmentToClear.sampleCount;
            clearDescriptor.renderTargetWidth = depthStencilAttachmentToClear.width;
            clearDescriptor.renderTargetHeight = depthStencilAttachmentToClear.height;
        }

        for (NSNumber *key in attachmentsToClear) {
            int i = key.intValue;
            TextureAndClearColor *textureAndClearColor = [attachmentsToClear objectForKey:key];
            id<MTLTexture> t = textureAndClearColor.texture;
            const auto& mtlAttachment = clearDescriptor.colorAttachments[i];
            mtlAttachment.loadAction = MTLLoadActionClear;
            mtlAttachment.storeAction = MTLStoreActionStore;
            mtlAttachment.clearColor = textureAndClearColor.clearColor;
            mtlAttachment.texture = t;
            mtlAttachment.level = 0;
            mtlAttachment.slice = 0;
            mtlAttachment.depthPlane = textureAndClearColor.depthPlane;
        }
        clearRenderCommandEncoder = [m_commandBuffer renderCommandEncoderWithDescriptor:clearDescriptor];
        setExistingEncoder(clearRenderCommandEncoder);
        didCreateRenderCommandEncoder();
    }

    auto [pso, depthStencil] = createSimplePso(attachmentsToClear, depthStencilAttachmentToClear, depthAttachmentToClear, stencilAttachmentToClear, m_device.get());
    [clearRenderCommandEncoder setRenderPipelineState:pso];
    if (depthStencil)
        [clearRenderCommandEncoder setDepthStencilState:depthStencil];
    [clearRenderCommandEncoder setCullMode:MTLCullModeNone];
    [clearRenderCommandEncoder drawPrimitives:MTLPrimitiveTypePoint vertexStart:0 vertexCount:1 instanceCount:1 baseInstance:0];
    m_device->getQueue()->endEncoding(clearRenderCommandEncoder, m_commandBuffer);
    setExistingEncoder(nil);
}

static bool isMultisampleTexture(id<MTLTexture> texture)
{
    return texture.textureType == MTLTextureType2DMultisample || texture.textureType == MTLTextureType2DMultisampleArray;
}

RefPtr<WebGPU::RenderPassEncoder> CommandEncoder::beginRenderPass(const WebGPU::RenderPassDescriptor& descriptor)
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        RefPtr encoder = commandEncoderBeginRenderPass(this, descriptor);
        if (encoder && encoder->isValid() && descriptor.timestampWrites)
            recordTimestampWrites(*descriptor.timestampWrites);
        return encoder;
    }
#endif

    auto maxDrawCount = descriptor.maxDrawCount.value_or(std::numeric_limits<uint64_t>::max());

    if (!prepareTheEncoderState()) {
        GENERATE_INVALID_ENCODER_STATE_ERROR();
        // https://gpuweb.github.io/gpuweb/#dom-gpurenderpassencoder-end
        // A pass begun while the command encoder was already locked by another pass never took the
        // encoder over. Ending it is a validation error the page can catch, not a no-op.
        return RenderPassEncoder::createInvalidWithEncoderStateNotOpen(*this, m_device, @"encoder state is not valid");
    }

    if (NSString* error = errorValidatingRenderPassDescriptor(descriptor))
        return RenderPassEncoder::createInvalid(*this, m_device, error);

    if (m_commandBuffer.status >= MTLCommandBufferStatusEnqueued)
        return RenderPassEncoder::createInvalid(*this, m_device, @"command buffer has already been committed");

    // Before anything in this pass is attached to m_commandBuffer, including the timestamps buffer
    // tracked below.
    rotateCommandBufferIfNeeded();

    MTLRenderPassDescriptor* mtlDescriptor = [MTLRenderPassDescriptor new];
    QuerySet::CounterSampleBuffer counterSampleBuffer;
    if (auto& apiTimestampWrites = descriptor.timestampWrites) {
        Ref timestampWrites = metal(apiTimestampWrites->querySet);
        timestampWrites->setCommandEncoder(*this);
        counterSampleBuffer = timestampWrites->counterSampleBufferWithOffset();
    }

    if (m_device->enableEncoderTimestamps() || counterSampleBuffer.buffer) {
        if (counterSampleBuffer.buffer) {
            mtlDescriptor.sampleBufferAttachments[0].sampleBuffer = counterSampleBuffer.buffer;
            mtlDescriptor.sampleBufferAttachments[0].startOfVertexSampleIndex = timestampWriteIndex(descriptor.timestampWrites->beginningOfPassWriteIndex, MTLCounterDontSample, counterSampleBuffer.offset);
            mtlDescriptor.sampleBufferAttachments[0].endOfVertexSampleIndex = timestampWriteIndex(descriptor.timestampWrites->endOfPassWriteIndex, MTLCounterDontSample, counterSampleBuffer.offset);
            mtlDescriptor.sampleBufferAttachments[0].startOfFragmentSampleIndex = timestampWriteIndex(descriptor.timestampWrites->endOfPassWriteIndex, MTLCounterDontSample, counterSampleBuffer.offset);
            mtlDescriptor.sampleBufferAttachments[0].endOfFragmentSampleIndex = timestampWriteIndex(descriptor.timestampWrites->endOfPassWriteIndex, MTLCounterDontSample, counterSampleBuffer.offset);
            m_device->trackTimestampsBuffer(m_commandBuffer, counterSampleBuffer.buffer);
        } else {
            mtlDescriptor.sampleBufferAttachments[0].sampleBuffer = m_device->timestampsBuffer(m_commandBuffer, 4);
            mtlDescriptor.sampleBufferAttachments[0].startOfVertexSampleIndex = 0;
            mtlDescriptor.sampleBufferAttachments[0].endOfVertexSampleIndex = 1;
            mtlDescriptor.sampleBufferAttachments[0].startOfFragmentSampleIndex = 2;
            mtlDescriptor.sampleBufferAttachments[0].endOfFragmentSampleIndex = 3;
        }
    }

    if (descriptor.colorAttachments.size() > 8)
        return RenderPassEncoder::createInvalid(*this, m_device, @"color attachment count is > 8");

    finalizeBlitCommandEncoder();
    NSMutableDictionary<NSNumber*, TextureAndClearColor*> *attachmentsToClear = [NSMutableDictionary dictionary];
    bool zeroColorTargets = true;
    uint32_t bytesPerSample = 0;
    const auto maxColorAttachmentBytesPerSample = m_device->limits().maxColorAttachmentBytesPerSample;
    uint32_t textureWidth = 0, textureHeight = 0, sampleCount = 0;
    using SliceSet = HashSet<uint64_t>;
    HashMap<void*, SliceSet> depthSlices;
    NSUInteger compositorTextureSlice = 0;
    uint8_t promotedLazyClearMask = 0;
    for (size_t i = 0; i < descriptor.colorAttachments.size(); ++i) {
        auto optionalAttachment = resolvedColorAttachment(descriptor, i);
        if (!optionalAttachment)
            continue;
        auto& attachment = *optionalAttachment;

        // MTLRenderPassColorAttachmentDescriptorArray is bounds-checked internally.
        const auto& mtlAttachment = mtlDescriptor.colorAttachments[i];

        mtlAttachment.clearColor = MTLClearColorMake(attachment.clearValue.r,
            attachment.clearValue.g,
            attachment.clearValue.b,
            attachment.clearValue.a);

        auto texture = attachment.view;

        if (!isValidToUseWith(texture, *this))
            return RenderPassEncoder::createInvalid(*this, m_device, @"device mismatch");
        if (textureWidth && (texture.width() != textureWidth || texture.height() != textureHeight || sampleCount != texture.sampleCount()))
            return RenderPassEncoder::createInvalid(*this, m_device, @"texture size does not match");
        textureWidth = texture.width();
        textureHeight = texture.height();
        sampleCount = texture.sampleCount();
        auto textureFormat = texture.format();
        bytesPerSample = roundUpToMultipleOfNonPowerOfTwo(Texture::renderTargetPixelByteAlignment(textureFormat), bytesPerSample);
        bytesPerSample += Texture::renderTargetPixelByteCost(textureFormat);
        if (bytesPerSample > maxColorAttachmentBytesPerSample)
            return RenderPassEncoder::createInvalid(*this, m_device, @"total bytes per sample exceeds limit");

        bool textureIsDestroyed = texture.isDestroyed();
        if (!textureIsDestroyed) {
            if (!texture.usage().contains(WebGPU::TextureUsage::RenderAttachment) || !Texture::isColorRenderableFormat(textureFormat, m_device))
                return RenderPassEncoder::createInvalid(*this, m_device, @"color attachment is not renderable");

            if (!isRenderableTextureView(texture, attachment.loadOp, attachment.storeOp))
                return RenderPassEncoder::createInvalid(*this, m_device, @"texture view is not renderable");
        }
        if (!isAllowableTextureView(texture, attachment.loadOp, attachment.storeOp))
            return RenderPassEncoder::createInvalid(*this, m_device, @"texture view is not renderable");

        texture.setCommandEncoder(*this);

        id<MTLTexture> mtlTexture = texture.texture();
        mtlAttachment.texture = mtlTexture;
        if (!mtlAttachment.texture) {
            if (!textureIsDestroyed)
                return RenderPassEncoder::createInvalid(*this, m_device, @"color attachment's texture is nil");
            continue;
        }
        mtlAttachment.level = 0;
        mtlAttachment.slice = 0;
        uint64_t depthSliceOrArrayLayer = 0;
        if (attachment.depthSlice) {
            if (!texture.is3DTexture())
                return RenderPassEncoder::createInvalid(*this, m_device, @"depthSlice specified on 2D texture");
            depthSliceOrArrayLayer = textureIsDestroyed ? 0 : *attachment.depthSlice;
            if (depthSliceOrArrayLayer >= texture.depthOrArrayLayers())
                return RenderPassEncoder::createInvalid(*this, m_device, @"depthSlice is greater than texture's depth or array layers");

        } else {
            if (texture.is3DTexture())
                return RenderPassEncoder::createInvalid(*this, m_device, @"textureDimension is 3D and no depth slice is specified");
            depthSliceOrArrayLayer = textureIsDestroyed ? 0 : texture.baseArrayLayer();
        }

        auto* bridgedTexture = (__bridge void*)texture.parentTexture();
        auto baseMipLevel = textureIsDestroyed ? 0 : texture.baseMipLevel();
        uint64_t depthAndMipLevel = depthSliceOrArrayLayer | (static_cast<uint64_t>(baseMipLevel) << 32);
        if (auto it = depthSlices.find(bridgedTexture); it != depthSlices.end()) {
            auto addResult = it->value.add(depthAndMipLevel);
            if (!addResult.isNewEntry)
                return RenderPassEncoder::createInvalid(*this, m_device, @"attempting to render to overlapping color attachment");
        } else
            depthSlices.set(bridgedTexture, SliceSet { depthAndMipLevel });

        mtlAttachment.depthPlane = texture.is3DTexture() ? depthSliceOrArrayLayer : 0;
        mtlAttachment.slice = 0;
        mtlAttachment.loadAction = loadAction(attachment.loadOp);
        mtlAttachment.storeAction = storeAction(attachment.storeOp, !!attachment.resolveTarget);

        zeroColorTargets = false;
        id<MTLTexture> textureToClear = nil;
        if (mtlAttachment.loadAction == MTLLoadActionLoad && !texture.previouslyCleared())
            textureToClear = mtlAttachment.texture;

        auto compositorTexture = texture;
        if (attachment.resolveTarget) {
            auto resolveTarget = *attachment.resolveTarget;
            compositorTexture = resolveTarget;

            if (!isValidToUseWith(resolveTarget, *this))
                return RenderPassEncoder::createInvalid(*this, m_device, @"resolve target created from different device");
            resolveTarget.setCommandEncoder(*this);
            id<MTLTexture> resolveTexture = resolveTarget.texture();
            if (mtlTexture.sampleCount == 1 || resolveTexture.sampleCount != 1 || isMultisampleTexture(resolveTexture) || !isMultisampleTexture(mtlTexture) || !isRenderableTextureView(resolveTarget, attachment.loadOp, attachment.storeOp) || mtlTexture.pixelFormat != resolveTexture.pixelFormat || !Texture::supportsResolve(resolveTarget.format(), m_device))
                return RenderPassEncoder::createInvalid(*this, m_device, @"resolve target is invalid");

            if (!resolveTarget.isDestroyed() || (resolveTexture.width == mtlTexture.width && resolveTexture.height == mtlTexture.height)) {
                mtlAttachment.resolveTexture = resolveTexture;
                mtlAttachment.resolveLevel = 0;
                mtlAttachment.resolveSlice = 0;
                mtlAttachment.resolveDepthPlane = 0;
            } else
                mtlAttachment.storeAction = storeAction(attachment.storeOp);
            if (resolveTarget.width() != texture.width() || resolveTarget.height() != texture.height() || (!textureIsDestroyed && !resolveTarget.isDestroyed() && (resolveTexture.width != mtlTexture.width || resolveTexture.height != mtlTexture.height)))
                return RenderPassEncoder::createInvalid(*this, m_device, [NSString stringWithFormat:@"resolve target dimensions (%u x %u) don't match expected dimensions (%u x %u)", resolveTarget.width(), resolveTarget.height(), texture.width(), texture.height()]);
        }

        if (id<MTLRasterizationRateMap> rateMap = compositorTexture.apiParentTexture().rasterizationMapForSlice(compositorTexture.parentRelativeSlice())) {
            mtlDescriptor.rasterizationRateMap = rateMap;
            compositorTextureSlice = compositorTexture.parentRelativeSlice();
        }

        if (textureToClear) {
            if (texture.is3DTexture()) {
                if (RefPtr parentTexture = texture.parentTextureObject()) {
                    CommandEncoder::clearTextureIfNeeded(*parentTexture, baseMipLevel, 0, m_device, ensureBlitCommandEncoder(), this);
                    finalizeBlitCommandEncoder();
                }
            } else if (mtlAttachment.storeAction == MTLStoreActionStore && !attachment.resolveTarget && !mtlDescriptor.rasterizationRateMap) {
                // Promoting to MTLLoadActionClear also keeps canDeferRenderCommandEncoder false so a draw-less pass still clears.
                mtlAttachment.loadAction = MTLLoadActionClear;
                mtlAttachment.clearColor = MTLClearColorMake(0, 0, 0, 0);
                promotedLazyClearMask |= static_cast<uint8_t>(1u << i);
            } else {
                TextureAndClearColor *textureWithResolve = [[TextureAndClearColor alloc] initWithTexture:textureToClear];
                [attachmentsToClear setObject:textureWithResolve forKey:@(i)];
            }
            if (!texture.is3DTexture())
                texture.setProvisionallyCleared(*this);
            if (auto resolveTarget = attachment.resolveTarget)
                resolveTarget->setProvisionallyCleared(*this);
        }
    }

    if (mtlDescriptor.rasterizationRateMap && promotedLazyClearMask) {
        for (size_t i = 0; i < descriptor.colorAttachments.size(); ++i) {
            if (!(promotedLazyClearMask & (1u << i)))
                continue;
            const auto& mtlAttachment = mtlDescriptor.colorAttachments[i];
            mtlAttachment.loadAction = MTLLoadActionLoad;
            TextureAndClearColor *textureWithResolve = [[TextureAndClearColor alloc] initWithTexture:mtlAttachment.texture];
            [attachmentsToClear setObject:textureWithResolve forKey:@(i)];
        }
    }

    bool depthReadOnly = false, stencilReadOnly = false;
    bool hasStencilComponent = false;
    id<MTLTexture> depthStencilAttachmentToClear = nil;
    bool depthAttachmentToClear = false;
    bool hasDepthComponent = false;
    auto resolvedDepthStencil = resolvedDepthStencilAttachment(descriptor);
    auto* depthStencilAttachment = resolvedDepthStencil ? &*resolvedDepthStencil : nullptr;
    if (const auto* attachment = depthStencilAttachment) {
        auto textureView = attachment->view;
        if (!isValidToUseWith(textureView, *this))
            return RenderPassEncoder::createInvalid(*this, m_device, @"depth stencil texture device mismatch");
        id<MTLTexture> metalDepthStencilTexture = textureView.texture();
        auto textureFormat = textureView.format();
        hasStencilComponent = Texture::containsStencilAspect(textureFormat);
        hasDepthComponent = Texture::containsDepthAspect(textureFormat);
        bool isDestroyed = textureView.isDestroyed();
        if (!isDestroyed) {
            if (textureWidth && (textureView.width() != textureWidth || textureView.height() != textureHeight || sampleCount != textureView.sampleCount()))
                return RenderPassEncoder::createInvalid(*this, m_device, @"depth stencil texture dimensions mismatch");
            if (textureView.arrayLayerCount() > 1 || textureView.mipLevelCount() > 1)
                return RenderPassEncoder::createInvalid(*this, m_device, @"depth stencil texture has more than one array layer or mip level");
        }

        if (!isRenderableDepthStencilTextureView(textureView, m_device, isDestroyed, hasDepthComponent, attachment->depthLoadOp, attachment->depthStoreOp, hasStencilComponent, attachment->stencilLoadOp, attachment->stencilStoreOp))
            return RenderPassEncoder::createInvalid(*this, m_device, @"depth stencil texture is not renderable");

        depthReadOnly = attachment->depthReadOnly;
        if (hasDepthComponent) {
            const auto& mtlAttachment = mtlDescriptor.depthAttachment;
            auto clearDepth = std::clamp(RenderPassEncoder::quantizedDepthValue(attachment->depthClearValue, textureView.format()), 0., 1.);
            mtlAttachment.clearDepth = attachment->depthLoadOp == WebGPU::LoadOp::Clear ? clearDepth : 1.0;
            mtlAttachment.texture = metalDepthStencilTexture;
            mtlAttachment.level = 0;
            mtlAttachment.loadAction = loadAction(attachment->depthLoadOp, attachment->depthReadOnly);
            mtlAttachment.storeAction = storeAction(attachment->depthStoreOp);

            if (mtlDescriptor.rasterizationRateMap && metalDepthStencilTexture.sampleCount > 1) {
                if (auto xrSubImage = m_device->getXRViewSubImage()) {
                    if (RefPtr depthTexture = xrSubImage->depthTexture()) {
                        mtlAttachment.resolveTexture = depthTexture->texture();
                        mtlAttachment.storeAction = storeAction(attachment->depthStoreOp, true);
                        mtlAttachment.resolveSlice = compositorTextureSlice;
                    }
                }
            }

            if (mtlAttachment.loadAction == MTLLoadActionLoad && mtlAttachment.storeAction == MTLStoreActionDontCare && !textureView.previouslyCleared()) {
                depthStencilAttachmentToClear = mtlAttachment.texture;
                depthAttachmentToClear = !!mtlAttachment.texture;
            }
        }

        if (!isDestroyed) {
            if (hasDepthComponent && !depthReadOnly) {
                if (!attachment->depthLoadOp || !attachment->depthStoreOp)
                    return RenderPassEncoder::createInvalid(*this, m_device, @"depth load and store op were not specified");
            } else if (attachment->depthLoadOp || attachment->depthStoreOp)
                return RenderPassEncoder::createInvalid(*this, m_device, @"depth load and store op were specified");
        }

        if (attachment->depthLoadOp == WebGPU::LoadOp::Clear && (attachment->depthClearValue < 0 || attachment->depthClearValue > 1))
            return RenderPassEncoder::createInvalid(*this, m_device, @"depth clear value is invalid");

        if (zeroColorTargets) {
            mtlDescriptor.defaultRasterSampleCount = metalDepthStencilTexture.sampleCount;
            if (!mtlDescriptor.defaultRasterSampleCount)
                return RenderPassEncoder::createInvalid(*this, m_device, @"no color targets and depth-stencil texture is nil");
            mtlDescriptor.renderTargetWidth = metalDepthStencilTexture.width;
            mtlDescriptor.renderTargetHeight = metalDepthStencilTexture.height;
        }
    }

    bool stencilAttachmentToClear = false;
    if (const auto* attachment = depthStencilAttachment) {
        const auto& mtlAttachment = mtlDescriptor.stencilAttachment;
        stencilReadOnly = attachment->stencilReadOnly;
        auto textureView = attachment->view;
        if (hasStencilComponent)
            mtlAttachment.texture = textureView.texture();
        mtlAttachment.clearStencil = attachment->stencilClearValue;
        mtlAttachment.loadAction = loadAction(attachment->stencilLoadOp, attachment->stencilReadOnly);
        mtlAttachment.storeAction = storeAction(attachment->stencilStoreOp);

        bool isDestroyed = textureView.isDestroyed();
        if (!isDestroyed) {
            if (hasStencilComponent && !stencilReadOnly) {
                if (!attachment->stencilLoadOp || !attachment->stencilStoreOp)
                    return RenderPassEncoder::createInvalid(*this, m_device, @"stencil load and store op were not specified");
            } else if (attachment->stencilLoadOp || attachment->stencilStoreOp)
                return RenderPassEncoder::createInvalid(*this, m_device, @"stencil load and store op were specified");
        }

        textureView.setCommandEncoder(*this);

        if (hasStencilComponent && mtlAttachment.loadAction == MTLLoadActionLoad && mtlAttachment.storeAction == MTLStoreActionDontCare && !textureView.previouslyCleared()) {
            depthStencilAttachmentToClear = mtlAttachment.texture;
            stencilAttachmentToClear = !!mtlAttachment.texture;
        }
    }

    if (zeroColorTargets && !mtlDescriptor.renderTargetWidth)
        return RenderPassEncoder::createInvalid(*this, m_device, @"zero color and depth targets");

    size_t visibilityResultBufferSize = 0;
    id<MTLBuffer> visibilityResultBuffer = nil;
    if (auto& apiOcclusionQuery = descriptor.occlusionQuerySet) {
        Ref occlusionQuery = metal(*apiOcclusionQuery);
        occlusionQuery->setCommandEncoder(*this);
        if (occlusionQuery->type() != WebGPU::QueryType::Occlusion)
            return RenderPassEncoder::createInvalid(*this, m_device, @"querySet for occlusion query was not of type occlusion");
        mtlDescriptor.visibilityResultBuffer = occlusionQuery->visibilityBuffer();
        visibilityResultBuffer = mtlDescriptor.visibilityResultBuffer;
        visibilityResultBufferSize = occlusionQuery->isDestroyed() ? NSUIntegerMax : occlusionQuery->visibilityBuffer().length;
    }

    if (attachmentsToClear.count || depthStencilAttachmentToClear) {
        if (const auto* attachment = depthStencilAttachment; depthStencilAttachmentToClear) {
            auto textureView = attachment->view;
            textureView.setProvisionallyCleared(*this);
        }

        runClearEncoder(attachmentsToClear, depthStencilAttachmentToClear, depthAttachmentToClear, stencilAttachmentToClear);
    }

    if (!m_device->isValid())
        return RenderPassEncoder::createInvalid(*this, m_device, @"GPUDevice was invalid, this will be an error submitting the command buffer");

    if (descriptor.timestampWrites)
        recordTimestampWrites(*descriptor.timestampWrites);

    return createRenderPassEncoder(descriptor, visibilityResultBufferSize, depthReadOnly, stencilReadOnly, visibilityResultBuffer, maxDrawCount, mtlDescriptor);
}

Ref<RenderPassEncoder> CommandEncoder::createRenderPassEncoder(const WebGPU::RenderPassDescriptor& descriptor, NSUInteger visibilityResultBufferSize, bool depthReadOnly, bool stencilReadOnly, id<MTLBuffer> visibilityResultBuffer, uint64_t maxDrawCount, MTLRenderPassDescriptor* mtlDescriptor)
{
    if (canDeferRenderCommandEncoder(mtlDescriptor)) {
        Ref renderPassEncoder = RenderPassEncoder::create(nil, descriptor, visibilityResultBufferSize, depthReadOnly, stencilReadOnly, *this, visibilityResultBuffer, maxDrawCount, m_device, mtlDescriptor);
        renderPassEncoder->deferRenderCommandEncoder(mtlDescriptor);
        return renderPassEncoder;
    }

    auto mtlRenderCommandEncoder = makeRenderCommandEncoder(mtlDescriptor);
    return RenderPassEncoder::create(mtlRenderCommandEncoder, descriptor, visibilityResultBufferSize, depthReadOnly, stencilReadOnly, *this, visibilityResultBuffer, maxDrawCount, m_device, mtlDescriptor);
}

id<MTLCommandBuffer> CommandEncoder::commandBuffer() const
{
    return m_commandBuffer;
}

NSString* CommandEncoder::errorValidatingCopyBufferToBuffer(const Buffer& source, uint64_t sourceOffset, const Buffer& destination, uint64_t destinationOffset, uint64_t size)
{
#define ERROR_STRING(x) (@"GPUCommandEncoder.copyBufferToBuffer: " x)
    if (!source.isDestroyed() && !isValidToUseWith(source, *this))
        return ERROR_STRING(@"source buffer is not valid");

    if (!destination.isDestroyed() && !isValidToUseWith(destination, *this))
        return ERROR_STRING(@"destination buffer is not valid");

    if (!source.usage().contains(WebGPU::BufferUsage::CopySource))
        return ERROR_STRING(@"source usage does not have COPY_SRC");

    if (!destination.usage().contains(WebGPU::BufferUsage::CopyDestination))
        return ERROR_STRING(@"destination usage does not have COPY_DST");

    if (destination.state() == Buffer::State::MappingPending || source.state() == Buffer::State::MappingPending)
        return ERROR_STRING(@"destination state is not unmapped or source state is not unmapped");

    if (size % 4)
        return ERROR_STRING(@"size is not a multiple of 4");

    if (sourceOffset % 4)
        return ERROR_STRING(@"source offset is not a multiple of 4");

    if (destinationOffset % 4)
        return ERROR_STRING(@"destination offset is not a multiple of 4");

    auto sourceEnd = checkedSum<uint64_t>(sourceOffset, size);
    if (sourceEnd.hasOverflowed())
        return ERROR_STRING(@"source size + offset overflows");

    auto destinationEnd = checkedSum<uint64_t>(destinationOffset, size);
    if (destinationEnd.hasOverflowed())
        return ERROR_STRING(@"destination size + offset overflows");

    if (source.initialSize() < sourceEnd.value())
        return ERROR_STRING(@"source size + offset overflows");

    if (destination.initialSize() < destinationEnd.value())
        return ERROR_STRING(@"destination size + offset overflows");

    if (&source == &destination)
        return ERROR_STRING(@"source equals destination not valid");

#undef ERROR_STRING
    return nil;
}

void CommandEncoder::incrementBufferMapCount()
{
    ++m_bufferMapCount;
    if (RefPtr commandBuffer = m_cachedCommandBuffer.get())
        commandBuffer->setBufferMapCount(m_bufferMapCount);
}

void CommandEncoder::decrementBufferMapCount()
{
    if (m_bufferMapCount <= 0)
        return;
    --m_bufferMapCount;
    if (RefPtr commandBuffer = m_cachedCommandBuffer.get())
        commandBuffer->setBufferMapCount(m_bufferMapCount);
}

void CommandEncoder::copyBufferToBuffer(const Buffer& source, uint64_t sourceOffset, Buffer& destination, uint64_t destinationOffset, uint64_t size)
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        // FIXME: rdar://138047285
        commandEncoderCopyBufferToBuffer(this, &const_cast<Buffer&>(source), sourceOffset, &destination, destinationOffset, size);
        return;
    }
#endif

    // https://gpuweb.github.io/gpuweb/#dom-gpucommandencoder-copybuffertobuffer
    if (!prepareTheEncoderState()) {
        GENERATE_INVALID_ENCODER_STATE_ERROR();
        return;
    }

    if (NSString* error = errorValidatingCopyBufferToBuffer(source, sourceOffset, destination, destinationOffset, size)) {
        makeInvalid(error);
        return;
    }

    source.setCommandEncoder(*this);
    destination.setCommandEncoder(*this);
    destination.indirectBufferInvalidated(*this);
    if (!size || source.isDestroyed() || destination.isDestroyed())
        return;

    ensureBlitCommandEncoder();

    [m_blitCommandEncoder copyFromBuffer:source.buffer() sourceOffset:static_cast<NSUInteger>(sourceOffset) toBuffer:destination.buffer() destinationOffset:static_cast<NSUInteger>(destinationOffset) size:static_cast<NSUInteger>(size)];
}

NSString* CommandEncoder::errorValidatingImageCopyBuffer(const WebGPU::TexelCopyBufferInfo& imageCopyBuffer) const
{
    // https://gpuweb.github.io/gpuweb/#abstract-opdef-validating-gpuimagecopybuffer
    Ref buffer = metal(imageCopyBuffer.buffer);
    if (!isValidToUseWith(buffer, *this))
        return @"buffer is not valid";

    if (auto bytesPerRow = imageCopyBuffer.layout.bytesPerRow; bytesPerRow && (*bytesPerRow % 256))
        return @"imageCopyBuffer.layout.bytesPerRow is not a multiple of 256";

    return nil;
}

NODELETE static bool refersToAllAspects(WebGPU::TextureFormat format, WebGPU::TextureAspect aspect)
{
    switch (aspect) {
    case WebGPU::TextureAspect::All:
        return true;
    case WebGPU::TextureAspect::StencilOnly:
        return Texture::containsStencilAspect(format) && !Texture::containsDepthAspect(format);
    case WebGPU::TextureAspect::DepthOnly:
        return Texture::containsDepthAspect(format) && !Texture::containsStencilAspect(format);
    }
}

NSString* CommandEncoder::errorValidatingCopyBufferToTexture(const WebGPU::TexelCopyBufferInfo& source, const WebGPU::TexelCopyTextureInfo& destination, const WebGPU::Extent3D& copySize) const
{
#define ERROR_STRING(x) [NSString stringWithFormat:@"GPUCommandEncoder.copyBufferToTexture: %@", x]
    Ref destinationTexture = metal(destination.texture);
    Ref sourceBuffer = metal(source.buffer);

    if (NSString* error = errorValidatingImageCopyBuffer(source))
        return ERROR_STRING(error);

    if (!sourceBuffer->usage().contains(WebGPU::BufferUsage::CopySource))
        return ERROR_STRING(@"source usage does not contain CopySrc");

    if (!isValidToUseWith(destinationTexture, *this))
        return ERROR_STRING(@"destination texture is not valid to use with this GPUCommandEncoder");

    if (NSString* error = Texture::errorValidatingImageCopyTexture(destination, copySize))
        return ERROR_STRING(error);

    if (!destinationTexture->usage().contains(WebGPU::TextureUsage::CopyDestination))
        return ERROR_STRING(@"destination usage does not contain CopyDst");

    if (destinationTexture->sampleCount() != 1)
        return ERROR_STRING(@"destination sample count is not one");

    WebGPU::TextureFormat aspectSpecificFormat = destinationTexture->format();

    if (Texture::isDepthOrStencilFormat(destinationTexture->format())) {
        if (!Texture::refersToSingleAspect(destinationTexture->format(), destination.aspect))
            return ERROR_STRING(@"destination aspect refers to more than one asepct");

        if (!Texture::isValidDepthStencilCopyDestination(destinationTexture->format(), destination.aspect))
            return ERROR_STRING(@"destination is not valid depthStencilCopyDestination");

        auto format = Texture::aspectSpecificFormat(destinationTexture->format(), destination.aspect);
        if (!format)
            return ERROR_STRING(@"destination aspect has no aspect-specific format");
        aspectSpecificFormat = *format;
    }

    if (NSString* error = Texture::errorValidatingTextureCopyRange(destination, copySize))
        return ERROR_STRING(error);

    if (!Texture::isDepthOrStencilFormat(destinationTexture->format())) {
        auto texelBlockSize = Texture::texelBlockSize(destinationTexture->format());
        if (source.layout.offset % texelBlockSize.value())
            return ERROR_STRING(@"source.layout.offset is not a multiple of texelBlockSize");
    }

    if (Texture::isDepthOrStencilFormat(destinationTexture->format())) {
        if (source.layout.offset % 4)
            return ERROR_STRING(@"source.layout.offset is not a multiple of four for depth stencil format");
    }

    if (NSString* errorString = Texture::errorValidatingLinearTextureData(source.layout, Ref { metal(source.buffer) }->initialSize(), aspectSpecificFormat, copySize))
        return ERROR_STRING(errorString);
#undef ERROR_STRING
    return nil;
}

void CommandEncoder::copyBufferToTexture(const WebGPU::TexelCopyBufferInfo& source, const WebGPU::TexelCopyTextureInfo& destination, const WebGPU::Extent3D& copySize)
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        commandEncoderCopyBufferToTexture(this, source, destination, copySize);
        return;
    }
#endif

    // https://gpuweb.github.io/gpuweb/#dom-gpucommandencoder-copybuffertotexture

    if (!prepareTheEncoderState()) {
        GENERATE_INVALID_ENCODER_STATE_ERROR();
        return;
    }

    Ref destinationTexture = metal(destination.texture);
    if (NSString* error = errorValidatingCopyBufferToTexture(source, destination, copySize)) {
        makeInvalid(error);
        return;
    }

    Ref apiBuffer = metal(source.buffer);
    apiBuffer->setCommandEncoder(*this);
    destinationTexture->setCommandEncoder(*this);

    if (!copySize.width && !copySize.height && !copySize.depthOrArrayLayers)
        return;

    if (apiBuffer->isDestroyed() || destinationTexture->isDestroyed())
        return;

    ensureBlitCommandEncoder();

    NSUInteger sourceBytesPerRow = source.layout.bytesPerRow.value_or(WGPU_COPY_STRIDE_UNDEFINED);
    id<MTLBuffer> sourceBuffer = apiBuffer->buffer();
    RELEASE_ASSERT(sourceBuffer);
    if (sourceBytesPerRow == WGPU_COPY_STRIDE_UNDEFINED)
        sourceBytesPerRow = sourceBuffer.length;

    auto optionalAspectSpecificFormat = Texture::aspectSpecificFormat(destinationTexture->format(), destination.aspect);
    if (!optionalAspectSpecificFormat)
        return;
    auto aspectSpecificFormat = *optionalAspectSpecificFormat;
    auto blockSize = Texture::texelBlockSize(aspectSpecificFormat);
    switch (destinationTexture->dimension()) {
    case WebGPU::TextureDimension::_1d: {
        auto checkedBlockSizeTimesTextureDimension = checkedProduct<uint32_t>(blockSize, m_device->limits().maxTextureDimension1D);
        sourceBytesPerRow = checkedBlockSizeTimesTextureDimension.hasOverflowed() ? sourceBytesPerRow : std::min<uint32_t>(sourceBytesPerRow, checkedBlockSizeTimesTextureDimension.value());
    } break;
    case WebGPU::TextureDimension::_2d:
    case WebGPU::TextureDimension::_3d: {
        auto checkedBlockSizeTimesTextureDimension = checkedProduct<uint32_t>(blockSize, m_device->limits().maxTextureDimension2D);
        sourceBytesPerRow = checkedBlockSizeTimesTextureDimension.hasOverflowed() ? sourceBytesPerRow : std::min<uint32_t>(sourceBytesPerRow, checkedBlockSizeTimesTextureDimension.value());
    } break;
    }


    MTLBlitOption options = MTLBlitOptionNone;
    switch (destination.aspect) {
    case WebGPU::TextureAspect::All:
        options = MTLBlitOptionNone;
        break;
    case WebGPU::TextureAspect::StencilOnly:
        options = MTLBlitOptionStencilFromDepthStencil;
        break;
    case WebGPU::TextureAspect::DepthOnly:
        options = MTLBlitOptionDepthFromDepthStencil;
        break;
    }

    auto logicalSize = protect(metal(destination.texture))->logicalMiplevelSpecificTextureExtent(destination.mipLevel);
    auto widthForMetal = logicalSize.width < destination.origin.x ? 0 : std::min(copySize.width, logicalSize.width - destination.origin.x);
    auto heightForMetal = logicalSize.height < destination.origin.y ? 0 : std::min(copySize.height, logicalSize.height - destination.origin.y);
    auto depthForMetal = logicalSize.depthOrArrayLayers < destination.origin.z ? 0 : std::min(copySize.depthOrArrayLayers, logicalSize.depthOrArrayLayers - destination.origin.z);

    auto rowsPerImage = source.layout.rowsPerImage.value_or(WGPU_COPY_STRIDE_UNDEFINED);
    if (rowsPerImage == WGPU_COPY_STRIDE_UNDEFINED)
        rowsPerImage = heightForMetal ?: 1;

    auto checkedSourceBytesPerImage = checkedProduct<NSUInteger>(rowsPerImage, sourceBytesPerRow);
    if (checkedSourceBytesPerImage.hasOverflowed())
        return;
    NSUInteger sourceBytesPerImage = checkedSourceBytesPerImage.value();

    id<MTLTexture> mtlDestinationTexture = destinationTexture->texture();

    auto textureDimension = destinationTexture->dimension();
    uint32_t sliceCount = textureDimension == WebGPU::TextureDimension::_3d ? 1 : copySize.depthOrArrayLayers;
    for (uint32_t layer = 0; layer < sliceCount; ++layer) {
        auto originPlusLayer = checkedSum<NSUInteger>(destination.origin.z, layer);
        if (originPlusLayer.hasOverflowed())
            return;
        NSUInteger destinationSlice = destinationTexture->dimension() == WebGPU::TextureDimension::_3d ? 0 : originPlusLayer.value();
        RELEASE_ASSERT(mtlDestinationTexture.parentTexture == nil);
        if (Queue::writeWillCompletelyClear(textureDimension, widthForMetal, logicalSize.width, heightForMetal, logicalSize.height, depthForMetal, logicalSize.depthOrArrayLayers))
            destinationTexture->setProvisionallyCleared(destination.mipLevel, destinationSlice, *this);
        else
            clearTextureIfNeeded(destination, destinationSlice);
    }

    NSUInteger maxSourceBytesPerRow = textureDimension == WebGPU::TextureDimension::_3d ? (2048 * blockSize.value()) : sourceBytesPerRow;

    auto blockHeight = Texture::texelBlockHeight(aspectSpecificFormat);
    if (!blockHeight)
        return;
    if (textureDimension == WebGPU::TextureDimension::_3d && copySize.depthOrArrayLayers <= 1 && copySize.height <= blockHeight)
        sourceBytesPerRow = 0;

    if (sourceBytesPerRow > maxSourceBytesPerRow) {
        for (uint32_t z = 0; z < copySize.depthOrArrayLayers; ++z) {
            auto destinationOriginPlusZ = checkedSum<uint32_t>(destination.origin.z, z);
            auto zTimesSourceBytesPerImage = checkedProduct<uint32_t>(z, sourceBytesPerImage);
            if (zTimesSourceBytesPerImage.hasOverflowed())
                return;
            for (uint32_t y = 0; y < copySize.height; y += blockHeight) {
                auto blockRowTimesSourceBytesPerRow = checkedProduct<uint32_t>(y / blockHeight, sourceBytesPerRow);
                if (blockRowTimesSourceBytesPerRow.hasOverflowed())
                    return;
                auto tripleSum = checkedSum<uint64_t>(zTimesSourceBytesPerImage.value(), blockRowTimesSourceBytesPerRow.value(), source.layout.offset);
                if (tripleSum.hasOverflowed())
                    return;
                WebGPU::TexelCopyBufferInfo newSource {
                    .layout = { .offset = tripleSum.value(), .bytesPerRow = std::nullopt, .rowsPerImage = std::nullopt },
                    .buffer = source.buffer
                };
                auto destinationOriginPlusY = checkedSum<uint32_t>(destination.origin.y, y);
                if (destinationOriginPlusY.hasOverflowed())
                    return;
                WebGPU::TexelCopyTextureInfo newDestination {
                    .texture = destination.texture,
                    .mipLevel = destination.mipLevel,
                    .origin = { .x = destination.origin.x, .y = destinationOriginPlusY.value(), .z = destinationOriginPlusZ.value() },
                    .aspect = destination.aspect
                };

                copyBufferToTexture(newSource, newDestination, {
                    .width = copySize.width,
                    .height = blockHeight,
                    .depthOrArrayLayers = 1
                });
            }
        }
        return;
    }

    if (sourceBuffer.length < Texture::bytesPerRow(aspectSpecificFormat, widthForMetal, destinationTexture->sampleCount()))
        return;

    switch (destinationTexture->dimension()) {
    case WebGPU::TextureDimension::_1d: {
        // https://developer.apple.com/documentation/metal/mtlblitcommandencoder/1400771-copyfrombuffer?language=objc
        // "When you copy to a 1D texture, height and depth must be 1."
        auto sourceSize = MTLSizeMake(widthForMetal, 1, 1);
        if (!widthForMetal)
            return;

        auto destinationOrigin = MTLOriginMake(destination.origin.x, 0, 0);
        auto widthTimesBlockSize = checkedProduct<uint32_t>(widthForMetal, blockSize);
        if (widthTimesBlockSize.hasOverflowed())
            return;
        sourceBytesPerRow = std::min<NSUInteger>(sourceBytesPerRow, widthTimesBlockSize.value());
        for (uint32_t layer = 0; layer < copySize.depthOrArrayLayers; ++layer) {
            auto layerTimesSourceBytesPerImage = checkedProduct<NSUInteger>(layer, sourceBytesPerImage);
            if (layerTimesSourceBytesPerImage.hasOverflowed())
                return;

            auto checkedSourceOffset = checkedSum<NSUInteger>(source.layout.offset, layerTimesSourceBytesPerImage.value());
            auto checkedDestinationSlice = checkedSum<NSUInteger>(destination.origin.z, layer);
            if (checkedSourceOffset.hasOverflowed() || checkedDestinationSlice.hasOverflowed())
                return;
            auto sourceOffset = checkedSourceOffset.value();
            NSUInteger destinationSlice = checkedDestinationSlice.value();
            auto sourceOffsetPlusSourceBytesPerRow = checkedSum<NSUInteger>(sourceOffset, sourceBytesPerRow);
            if (sourceOffsetPlusSourceBytesPerRow.hasOverflowed())
                return;
            if (sourceOffsetPlusSourceBytesPerRow.value() > sourceBuffer.length)
                continue;
            [m_blitCommandEncoder
                copyFromBuffer:sourceBuffer
                sourceOffset:sourceOffset
                sourceBytesPerRow:sourceBytesPerRow
                sourceBytesPerImage:sourceBytesPerImage
                sourceSize:sourceSize
                toTexture:mtlDestinationTexture
                destinationSlice:destinationSlice
                destinationLevel:destination.mipLevel
                destinationOrigin:destinationOrigin
                options:options];
        }
        break;
    }
    case WebGPU::TextureDimension::_2d: {
        // https://developer.apple.com/documentation/metal/mtlblitcommandencoder/1400771-copyfrombuffer?language=objc
        // "When you copy to a 2D texture, depth must be 1."
        auto sourceSize = MTLSizeMake(widthForMetal, heightForMetal, 1);
        if (!widthForMetal || !heightForMetal)
            return;

        auto destinationOrigin = MTLOriginMake(destination.origin.x, destination.origin.y, 0);
        for (uint32_t layer = 0; layer < copySize.depthOrArrayLayers; ++layer) {
            auto layerTimesSourceBytesPerImage = checkedProduct<NSUInteger>(layer, sourceBytesPerImage);
            if (layerTimesSourceBytesPerImage.hasOverflowed())
                return;
            auto checkedSourceOffset = checkedSum<NSUInteger>(source.layout.offset, layerTimesSourceBytesPerImage.value());
            if (checkedSourceOffset.hasOverflowed())
                return;
            auto sourceOffset = checkedSourceOffset;

            auto checkedDestinationSlice = checkedSum<NSUInteger>(destination.origin.z, layer);
            if (checkedDestinationSlice.hasOverflowed())
                return;
            NSUInteger destinationSlice = checkedDestinationSlice.value();
            [m_blitCommandEncoder
                copyFromBuffer:sourceBuffer
                sourceOffset:sourceOffset
                sourceBytesPerRow:sourceBytesPerRow
                sourceBytesPerImage:sourceBytesPerImage
                sourceSize:sourceSize
                toTexture:mtlDestinationTexture
                destinationSlice:destinationSlice
                destinationLevel:destination.mipLevel
                destinationOrigin:destinationOrigin
                options:options];
        }
        break;
    }
    case WebGPU::TextureDimension::_3d: {
        auto sourceSize = MTLSizeMake(widthForMetal, heightForMetal, depthForMetal);
        if (!widthForMetal || !heightForMetal || !depthForMetal)
            return;

        auto destinationOrigin = MTLOriginMake(destination.origin.x, destination.origin.y, destination.origin.z);
        auto sourceOffset = static_cast<NSUInteger>(source.layout.offset);
        [m_blitCommandEncoder
            copyFromBuffer:sourceBuffer
            sourceOffset:sourceOffset
            sourceBytesPerRow:sourceBytesPerRow
            sourceBytesPerImage:sourceBytesPerImage
            sourceSize:sourceSize
            toTexture:mtlDestinationTexture
            destinationSlice:0
            destinationLevel:destination.mipLevel
            destinationOrigin:destinationOrigin
            options:options];
        break;
    }
    }
}

NSString* CommandEncoder::errorValidatingCopyTextureToBuffer(const WebGPU::TexelCopyTextureInfo& source, const WebGPU::TexelCopyBufferInfo& destination, const WebGPU::Extent3D& copySize) const
{
#define ERROR_STRING(x) [NSString stringWithFormat:@"GPUCommandEncoder.copyTextureToBuffer: %@", x]
    Ref sourceTexture = metal(source.texture);

    if (!isValidToUseWith(sourceTexture, *this))
        return ERROR_STRING(@"source texture is not valid to use with this GPUCommandEncoder");

    if (NSString* error = Texture::errorValidatingImageCopyTexture(source, copySize))
        return ERROR_STRING(error);

    if (!sourceTexture->usage().contains(WebGPU::TextureUsage::CopySource))
        return ERROR_STRING(@"sourceTexture usage does not contain CopySrc");

    if (sourceTexture->sampleCount() != 1)
        return ERROR_STRING(@"sourceTexture sample count != 1");

    WebGPU::TextureFormat aspectSpecificFormat = sourceTexture->format();

    if (Texture::isDepthOrStencilFormat(sourceTexture->format())) {
        if (!Texture::refersToSingleAspect(sourceTexture->format(), source.aspect))
            return ERROR_STRING(@"copying to depth stencil texture with more than one aspect");

        if (!Texture::isValidDepthStencilCopySource(sourceTexture->format(), source.aspect))
            return ERROR_STRING(@"copying to depth stencil texture, validDepthStencilCopySource fails");

        auto format = Texture::aspectSpecificFormat(sourceTexture->format(), source.aspect);
        if (!format)
            return ERROR_STRING(@"source aspect has no aspect-specific format");
        aspectSpecificFormat = *format;
    }

    if (NSString* error = errorValidatingImageCopyBuffer(destination))
        return ERROR_STRING(error);

    if (!metal(destination.buffer).usage().contains(WebGPU::BufferUsage::CopyDestination))
        return ERROR_STRING(@"destination buffer usage does not contain CopyDst");

    if (NSString* error = Texture::errorValidatingTextureCopyRange(source, copySize))
        return ERROR_STRING(error);

    if (!Texture::isDepthOrStencilFormat(sourceTexture->format())) {
        auto texelBlockSize = Texture::texelBlockSize(sourceTexture->format());
        if (destination.layout.offset % texelBlockSize.value())
            return ERROR_STRING(@"destination.layout.offset is not a multiple of texelBlockSize");
    }

    if (Texture::isDepthOrStencilFormat(sourceTexture->format())) {
        if (destination.layout.offset % 4)
            return ERROR_STRING(@"destination.layout.offset is not a multiple of 4");
    }

    if (NSString* errorString = Texture::errorValidatingLinearTextureData(destination.layout, Ref { metal(destination.buffer) }->initialSize(), aspectSpecificFormat, copySize))
        return ERROR_STRING(errorString);
#undef ERROR_STRING
    return nil;
}

void CommandEncoder::clearTextureIfNeeded(const WebGPU::TexelCopyTextureInfo& destination, NSUInteger slice)
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        commandEncoderClearTextureIfNeeded(this, destination, slice);
        return;
    }
#endif

    clearTextureIfNeeded(destination, slice, m_device, m_blitCommandEncoder, this);
}


void CommandEncoder::clearTextureIfNeeded(const WebGPU::TexelCopyTextureInfo& destination, NSUInteger slice, const Device& device, id<MTLBlitCommandEncoder> blitCommandEncoder, const CommandEncoder* owningCommandEncoder)
{
    Ref texture = metal(destination.texture);
    NSUInteger mipLevel = destination.mipLevel;
    CommandEncoder::clearTextureIfNeeded(texture, mipLevel, slice, device, blitCommandEncoder, owningCommandEncoder);
}


void CommandEncoder::clearTextureIfNeeded(Texture& texture, NSUInteger mipLevel, NSUInteger slice, const Device& device, id<MTLBlitCommandEncoder> blitCommandEncoder, const CommandEncoder* owningCommandEncoder)
{
    if (!blitCommandEncoder || texture.previouslyCleared(mipLevel, slice))
        return;

    // A transient texture is memoryless, so it cannot be the destination of a blit. Its contents
    // never exist outside of the render pass which produces them, and every render pass using it
    // has to clear it, so there is nothing to lazily initialize here.
    if (texture.usage().contains(WebGPU::TextureUsage::Transient))
        return;

    auto logicalExtent = texture.logicalMiplevelSpecificTextureExtent(mipLevel);
    if (!logicalExtent.width)
        return;
    if (texture.dimension() != WebGPU::TextureDimension::_1d && !logicalExtent.height)
        return;
    if (texture.dimension() == WebGPU::TextureDimension::_3d && !logicalExtent.depthOrArrayLayers)
        return;

    id<MTLTexture> mtlTexture = texture.texture();
    if (!mtlTexture)
        return;
    auto textureFormat = texture.format();
    if (mtlTexture.pixelFormat == MTLPixelFormatDepth32Float_Stencil8 || mtlTexture.pixelFormat == MTLPixelFormatX32_Stencil8)
        textureFormat = WebGPU::TextureFormat::Depth32float;
    auto physicalExtent = Texture::physicalTextureExtent(texture.dimension(), textureFormat, logicalExtent);
    NSUInteger sourceBytesPerRow = Texture::bytesPerRow(textureFormat, physicalExtent.width, texture.sampleCount());
    NSUInteger depth = texture.dimension() == WebGPU::TextureDimension::_3d ? physicalExtent.depthOrArrayLayers : 1;
    auto checkedBytesPerImage = checkedProduct<NSUInteger>(sourceBytesPerRow, physicalExtent.height);
    if (checkedBytesPerImage.hasOverflowed())
        return;
    NSUInteger bytesPerImage = checkedBytesPerImage.value();
    auto checkedBufferLength = checkedProduct<NSUInteger>(bytesPerImage, depth);
    if (checkedBufferLength.hasOverflowed())
        return;
    NSUInteger bufferLength = checkedBufferLength.value();
    if (!bufferLength)
        return;
    id<MTLBuffer> temporaryBuffer = device.zeroBuffer(bufferLength);

    if (!temporaryBuffer)
        return;

    MTLSize sourceSize;
    NSUInteger sourceBytesPerImage = 0;
    switch (texture.dimension()) {
    case WebGPU::TextureDimension::_1d:
        sourceSize = MTLSizeMake(logicalExtent.width, 1, 1);
        break;
    case WebGPU::TextureDimension::_2d:
        sourceSize = MTLSizeMake(logicalExtent.width, logicalExtent.height, 1);
        break;
    case WebGPU::TextureDimension::_3d:
        sourceSize = MTLSizeMake(logicalExtent.width, logicalExtent.height, logicalExtent.depthOrArrayLayers);
        sourceBytesPerImage = bytesPerImage;
        slice = 0;
        break;
    }

    MTLBlitOption options = MTLBlitOptionNone;
    if (mtlTexture.pixelFormat == MTLPixelFormatDepth32Float_Stencil8)
        options = MTLBlitOptionDepthFromDepthStencil;

    if (slice >= mtlTexture.arrayLength)
        return;

    if (owningCommandEncoder)
        texture.setProvisionallyCleared(mipLevel, slice, *owningCommandEncoder);
    else
        texture.setPreviouslyCleared(mipLevel, slice);
    [blitCommandEncoder
        copyFromBuffer:temporaryBuffer
        sourceOffset:0
        sourceBytesPerRow:sourceBytesPerRow
        sourceBytesPerImage:sourceBytesPerImage
        sourceSize:sourceSize
        toTexture:mtlTexture
        destinationSlice:slice
        destinationLevel:mipLevel
        destinationOrigin:MTLOriginMake(0, 0, 0)
        options:options];

    if (options != MTLBlitOptionNone) {
        sourceBytesPerRow /= sizeof(float);
        sourceBytesPerImage /= sizeof(float);
        [blitCommandEncoder
            copyFromBuffer:temporaryBuffer
            sourceOffset:0
            sourceBytesPerRow:sourceBytesPerRow
            sourceBytesPerImage:sourceBytesPerImage
            sourceSize:sourceSize
            toTexture:mtlTexture
            destinationSlice:slice
            destinationLevel:mipLevel
            destinationOrigin:MTLOriginMake(0, 0, 0)
            options:MTLBlitOptionStencilFromDepthStencil];
    }
}

bool CommandEncoder::waitForCommandBufferCompletion()
{
    if (RefPtr cachedCommandBuffer = m_cachedCommandBuffer.get()) {
        bool completed = cachedCommandBuffer->waitForCompletion();
        if (double duration = cachedCommandBuffer->gpuExecutionDurationSeconds())
            recordGPUExecutionWindowOnCanvasTextures(0, duration);
        return completed;
    }

    return true;
}

void CommandEncoder::recordGPUExecutionWindowOnCanvasTextures(double startTime, double endTime) const
{
    for (auto& texture : borrow(m_trackedTextures)) {
        if (texture->isCanvasBacking())
            texture->recordGPUExecutionWindow(startTime, endTime);
    }
}

bool CommandEncoder::encoderIsCurrent(id<MTLCommandEncoder> commandEncoder) const
{
    return m_device->isValid() && m_existingCommandEncoder == commandEncoder;
}

void CommandEncoder::makeInvalid(NSString* errorString)
{
    if (!m_commandBuffer || m_commandBuffer.status >= MTLCommandBufferStatusCommitted)
        return;

    endEncoding(m_existingCommandEncoder);
    m_blitCommandEncoder = nil;
    m_existingCommandEncoder = nil;
    releasePriorCommandBuffers();
    m_device->getQueue()->removeMTLCommandBuffer(m_commandBuffer);
    m_device->getQueue()->discardProvisionalTextureClears(m_uniqueId);

    m_commandBuffer = nil;
    m_lastErrorString = errorString;
    if (RefPtr commandBuffer = m_cachedCommandBuffer.get())
        commandBuffer->makeInvalid(errorString);
}

void CommandEncoder::makeInvalid(String&& error)
{
    makeInvalid(error.createNSString().get());
}

void CommandEncoder::addICB(id<MTLIndirectCommandBuffer> icb)
{
    if (!icb)
        return;
    [m_retainedICBs addObject:icb];
}
void CommandEncoder::addBuffer(id<MTLCounterSampleBuffer> buffer)
{
    if (!buffer)
        return;
    [m_retainedTimestampBuffers addObject:buffer];
}
void CommandEncoder::addBuffer(id<MTLBuffer> buffer)
{
    if (!buffer)
        return;

#if CPU(X86_64) && (PLATFORM(MAC) || PLATFORM(MACCATALYST))
    ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    if (buffer.storageMode == MTLStorageModeManaged)
        [m_managedBuffers addObject:buffer];
    else
    ALLOW_DEPRECATED_DECLARATIONS_END
#endif
        [m_retainedBuffers addObject:buffer];
}
void CommandEncoder::addTexture(id<MTLTexture> texture)
{
    if (!texture)
        return;

#if CPU(X86_64) && (PLATFORM(MAC) || PLATFORM(MACCATALYST))
    ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    if (texture.storageMode == MTLStorageModeManaged)
        [m_managedTextures addObject:texture];
    else
    ALLOW_DEPRECATED_DECLARATIONS_END
#endif
        [m_retainedTextures addObject:texture];
}

void CommandEncoder::addResidentResource(id<MTLResource> resource)
{
    if (!m_retainedTextures && !m_retainedBuffers)
        return;

    if ([resource conformsToProtocol:@protocol(MTLTexture)])
        addTexture((id<MTLTexture>)resource);
    else if ([resource conformsToProtocol:@protocol(MTLBuffer)])
        addBuffer((id<MTLBuffer>)resource);
}

void CommandEncoder::addTexture(const Texture& baseTexture)
{
    addTexture(baseTexture.texture());

    if (id<MTLSharedEvent> event = baseTexture.sharedEvent()) {
        m_sharedEvent = event;
        m_sharedEventSignalValue = baseTexture.sharedEventSignalValue();
    }
}

void CommandEncoder::addSampler(const Sampler& sampler)
{
    m_retainedSamplers.add(protect(sampler));
}

void CommandEncoder::makeSubmitInvalid(NSString* errorString)
{
    m_makeSubmitInvalid = true;
    if (RefPtr commandBuffer = m_cachedCommandBuffer.get())
        commandBuffer->makeInvalid(errorString ?: m_lastErrorString);
}

NODELETE static bool hasValidDimensions(WebGPU::TextureDimension dimension, NSUInteger width, NSUInteger height, NSUInteger depth)
{
    switch (dimension) {
    case WebGPU::TextureDimension::_1d:
        return !!width;
    case WebGPU::TextureDimension::_2d:
        return width && height;
    case WebGPU::TextureDimension::_3d:
        return width && height && depth;
    default:
        return true;
    }
}

void CommandEncoder::copyTextureToBuffer(const WebGPU::TexelCopyTextureInfo& source, const WebGPU::TexelCopyBufferInfo& destination, const WebGPU::Extent3D& copySize)
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        commandEncoderCopyTextureToBuffer(this, source, destination, copySize);
        return;
    }
#endif

    // https://gpuweb.github.io/gpuweb/#dom-gpucommandencoder-copytexturetobuffer

    if (!prepareTheEncoderState()) {
        GENERATE_INVALID_ENCODER_STATE_ERROR();
        return;
    }

    Ref sourceTexture = metal(source.texture);
    if (NSString* error = errorValidatingCopyTextureToBuffer(source, destination, copySize)) {
        makeInvalid(error);
        return;
    }

    Ref apiDestinationBuffer = metal(destination.buffer);
    sourceTexture->setCommandEncoder(*this);
    apiDestinationBuffer->setCommandEncoder(*this);
    apiDestinationBuffer->indirectBufferInvalidated(*this);
    if (sourceTexture->isDestroyed() || apiDestinationBuffer->isDestroyed())
        return;

    MTLBlitOption options = MTLBlitOptionNone;
    switch (source.aspect) {
    case WebGPU::TextureAspect::All:
        options = MTLBlitOptionNone;
        break;
    case WebGPU::TextureAspect::StencilOnly:
        options = MTLBlitOptionStencilFromDepthStencil;
        break;
    case WebGPU::TextureAspect::DepthOnly:
        options = MTLBlitOptionDepthFromDepthStencil;
        break;
    }

    auto logicalSize = sourceTexture->logicalMiplevelSpecificTextureExtent(source.mipLevel);
    auto widthForMetal = logicalSize.width < source.origin.x ? 0 : std::min(copySize.width, logicalSize.width - source.origin.x);
    auto heightForMetal = logicalSize.height < source.origin.y ? 0 : std::min(copySize.height, logicalSize.height - source.origin.y);
    auto depthForMetal = logicalSize.depthOrArrayLayers < source.origin.z ? 0 : std::min(copySize.depthOrArrayLayers, logicalSize.depthOrArrayLayers - source.origin.z);

    auto destinationBuffer = apiDestinationBuffer->buffer();
    NSUInteger destinationBytesPerRow = destination.layout.bytesPerRow.value_or(WGPU_COPY_STRIDE_UNDEFINED);
    if (destinationBytesPerRow == WGPU_COPY_STRIDE_UNDEFINED)
        destinationBytesPerRow = destinationBuffer.length;

    auto sourceTextureFormat = sourceTexture->format();
    auto optionalAspectSpecificFormat = Texture::aspectSpecificFormat(sourceTextureFormat, source.aspect);
    if (!optionalAspectSpecificFormat)
        return;
    auto aspectSpecificFormat = *optionalAspectSpecificFormat;
    auto blockSize = Texture::texelBlockSize(aspectSpecificFormat);
    auto textureDimension = sourceTexture->dimension();
    switch (textureDimension) {
    case WebGPU::TextureDimension::_1d: {
        auto product = checkedProduct<uint32_t>(blockSize, m_device->limits().maxTextureDimension1D);
        destinationBytesPerRow = product.hasOverflowed() ? destinationBytesPerRow : std::min<uint32_t>(destinationBytesPerRow, product.value());
    } break;
    case WebGPU::TextureDimension::_2d:
    case WebGPU::TextureDimension::_3d: {
        auto product = checkedProduct<uint32_t>(blockSize, m_device->limits().maxTextureDimension2D);
        destinationBytesPerRow = product.hasOverflowed() ? destinationBytesPerRow : std::min<uint32_t>(destinationBytesPerRow, product.value());
    } break;
    }

    destinationBytesPerRow = roundUpToMultipleOfNonPowerOfTwo(blockSize, destinationBytesPerRow);
    auto blockHeight = Texture::texelBlockHeight(aspectSpecificFormat);
    if (!blockHeight)
        return;
    if (textureDimension == WebGPU::TextureDimension::_3d && copySize.depthOrArrayLayers <= 1 && copySize.height <= blockHeight)
        destinationBytesPerRow = 0;

    auto rowsPerImage = destination.layout.rowsPerImage.value_or(WGPU_COPY_STRIDE_UNDEFINED);
    if (rowsPerImage == WGPU_COPY_STRIDE_UNDEFINED)
        rowsPerImage = heightForMetal ?: 1;
    auto checkedDestinationBytesPerImage = checkedProduct<NSUInteger>(rowsPerImage, destinationBytesPerRow);
    if (checkedDestinationBytesPerImage.hasOverflowed())
        return;
    NSUInteger destinationBytesPerImage = checkedDestinationBytesPerImage.value();

    NSUInteger maxDestinationBytesPerRow = textureDimension == WebGPU::TextureDimension::_3d ? (2048 * blockSize.value()) : destinationBytesPerRow;
    if (destinationBytesPerRow > maxDestinationBytesPerRow) {
        for (uint32_t z = 0; z < copySize.depthOrArrayLayers; ++z) {
            auto zPlusOriginZ = checkedSum<uint32_t>(source.origin.z, z);
            auto zTimesDestinationBytesPerImage = checkedProduct<uint32_t>(z, destinationBytesPerImage);
            if (zPlusOriginZ.hasOverflowed() || zTimesDestinationBytesPerImage.hasOverflowed())
                return;
            for (uint32_t y = 0; y < copySize.height; y += blockHeight) {
                auto yPlusOriginY = checkedSum<uint32_t>(source.origin.y, y);
                auto blockRowTimesDestinationBytesPerRow = checkedProduct<uint32_t>(y / blockHeight, destinationBytesPerRow);
                if (yPlusOriginY.hasOverflowed() || blockRowTimesDestinationBytesPerRow.hasOverflowed())
                    return;
                WebGPU::TexelCopyTextureInfo newSource {
                    .texture = source.texture,
                    .mipLevel = source.mipLevel,
                    .origin = { .x = source.origin.x, .y = yPlusOriginY, .z = zPlusOriginZ },
                    .aspect = source.aspect
                };
                auto tripleSum = checkedSum<uint64_t>(zTimesDestinationBytesPerImage.value(), blockRowTimesDestinationBytesPerRow.value(), destination.layout.offset);
                if (tripleSum.hasOverflowed())
                    return;
                WebGPU::TexelCopyBufferInfo newDestination {
                    .layout = { .offset = tripleSum.value(), .bytesPerRow = std::nullopt, .rowsPerImage = std::nullopt },
                    .buffer = destination.buffer
                };
                copyTextureToBuffer(newSource, newDestination, {
                    .width = copySize.width,
                    .height = blockHeight,
                    .depthOrArrayLayers = 1
                });
            }
        }
        return;
    }

    ensureBlitCommandEncoder();

    for (uint32_t layer = 0; layer < copySize.depthOrArrayLayers; ++layer) {
        auto originZPlusLayer = checkedSum<NSUInteger>(source.origin.z, layer);
        if (originZPlusLayer.hasOverflowed())
            return;
        NSUInteger sourceSlice = sourceTexture->dimension() == WebGPU::TextureDimension::_3d ? 0 : originZPlusLayer.value();
        if (!sourceTexture->previouslyCleared(source.mipLevel, sourceSlice))
            clearTextureIfNeeded(source, sourceSlice);
    }

    if (!hasValidDimensions(sourceTexture->dimension(), widthForMetal, heightForMetal, depthForMetal))
        return;

    if (destinationBuffer.length < Texture::bytesPerRow(aspectSpecificFormat, widthForMetal, sourceTexture->sampleCount()))
        return;

    switch (sourceTexture->dimension()) {
    case WebGPU::TextureDimension::_1d: {
        // https://developer.apple.com/documentation/metal/mtlblitcommandencoder/1400756-copyfromtexture?language=objc
        // "When you copy to a 1D texture, height and depth must be 1."
        auto sourceSize = MTLSizeMake(widthForMetal, 1, 1);
        auto sourceOrigin = MTLOriginMake(source.origin.x, 0, 0);
        for (uint32_t layer = 0; layer < copySize.depthOrArrayLayers; ++layer) {
            auto layerTimesDestinatinBytesPerImage = checkedProduct<NSUInteger>(layer, destinationBytesPerImage);
            if (layerTimesDestinatinBytesPerImage.hasOverflowed())
                return;
            auto checkedDestinationOffset = checkedSum<NSUInteger>(destination.layout.offset, layerTimesDestinatinBytesPerImage.value());
            if (checkedDestinationOffset.hasOverflowed())
                return;
            auto destinationOffset = checkedDestinationOffset.value();
            auto checkedSourceSlice = checkedSum<NSUInteger>(source.origin.z, layer);
            if (checkedSourceSlice.hasOverflowed())
                return;
            NSUInteger sourceSlice = checkedSourceSlice.value();
            auto widthTimesBlockSize = checkedProduct<NSUInteger>(widthForMetal, blockSize);
            if (widthTimesBlockSize.hasOverflowed())
                return;

            auto sum = checkedSum<NSUInteger>(destinationOffset, widthTimesBlockSize);
            if (sum.value() > destinationBuffer.length)
                continue;
            [m_blitCommandEncoder
                copyFromTexture:sourceTexture->texture()
                sourceSlice:sourceSlice
                sourceLevel:source.mipLevel
                sourceOrigin:sourceOrigin
                sourceSize:sourceSize
                toBuffer:destinationBuffer
                destinationOffset:destinationOffset
                destinationBytesPerRow:destinationBytesPerRow
                destinationBytesPerImage:destinationBytesPerImage
                options:options];
        }
        break;
    }
    case WebGPU::TextureDimension::_2d: {
        // https://developer.apple.com/documentation/metal/mtlblitcommandencoder/1400756-copyfromtexture?language=objc
        // "When you copy to a 2D texture, depth must be 1."
        auto sourceSize = MTLSizeMake(widthForMetal, heightForMetal, 1);
        auto sourceOrigin = MTLOriginMake(source.origin.x, source.origin.y, 0);
        for (uint32_t layer = 0; layer < copySize.depthOrArrayLayers; ++layer) {
            auto layerTimesBytesPerImage = checkedProduct<NSUInteger>(layer, destinationBytesPerImage);
            if (layerTimesBytesPerImage.hasOverflowed())
                return;

            auto checkedDestinationOffset = checkedSum<NSUInteger>(destination.layout.offset, layerTimesBytesPerImage.value());
            if (checkedDestinationOffset.hasOverflowed())
                return;
            auto destinationOffset = checkedDestinationOffset.value();
            auto checkedSourceSlice = checkedSum<NSUInteger>(source.origin.z, layer);
            if (checkedSourceSlice.hasOverflowed())
                return;
            NSUInteger sourceSlice = checkedSourceSlice.value();
            [m_blitCommandEncoder
                copyFromTexture:sourceTexture->texture()
                sourceSlice:sourceSlice
                sourceLevel:source.mipLevel
                sourceOrigin:sourceOrigin
                sourceSize:sourceSize
                toBuffer:destinationBuffer
                destinationOffset:destinationOffset
                destinationBytesPerRow:destinationBytesPerRow
                destinationBytesPerImage:destinationBytesPerImage
                options:options];
        }
        break;
    }
    case WebGPU::TextureDimension::_3d: {
        auto sourceSize = MTLSizeMake(widthForMetal, heightForMetal, depthForMetal);
        auto sourceOrigin = MTLOriginMake(source.origin.x, source.origin.y, source.origin.z);
        auto destinationOffset = static_cast<NSUInteger>(destination.layout.offset);
            [m_blitCommandEncoder
                copyFromTexture:sourceTexture->texture()
                sourceSlice:0
                sourceLevel:source.mipLevel
                sourceOrigin:sourceOrigin
                sourceSize:sourceSize
                toBuffer:destinationBuffer
                destinationOffset:destinationOffset
                destinationBytesPerRow:destinationBytesPerRow
                destinationBytesPerImage:destinationBytesPerImage
                options:options];
        break;
    }
    }
}

NODELETE static bool areCopyCompatible(WebGPU::TextureFormat format1, WebGPU::TextureFormat format2)
{
    // https://gpuweb.github.io/gpuweb/#copy-compatible

    if (format1 == format2)
        return true;

    return Texture::removeSRGBSuffix(format1) == Texture::removeSRGBSuffix(format2);
}

NSString* CommandEncoder::errorValidatingCopyTextureToTexture(const WebGPU::TexelCopyTextureInfo& source, const WebGPU::TexelCopyTextureInfo& destination, const WebGPU::Extent3D& copySize) const
{
#define ERROR_STRING(x) [NSString stringWithFormat:@"GPUCommandEncoder.copyTextureToTexture: %@", x]
    Ref sourceTexture = metal(source.texture);
    if (!isValidToUseWith(sourceTexture, *this))
        return ERROR_STRING(@"source texture is not valid to use with this GPUCommandEncoder");

    Ref destinationTexture = metal(destination.texture);
    if (!isValidToUseWith(destinationTexture, *this))
        return ERROR_STRING(@"desintation texture is not valid to use with this GPUCommandEncoder");

    if (NSString* error = Texture::errorValidatingImageCopyTexture(source, copySize))
        return ERROR_STRING(error);

    if (!sourceTexture->usage().contains(WebGPU::TextureUsage::CopySource))
        return ERROR_STRING(@"source texture usage does not contain CopySrc");

    if (NSString* error = Texture::errorValidatingImageCopyTexture(destination, copySize))
        return ERROR_STRING(error);

    if (!destinationTexture->usage().contains(WebGPU::TextureUsage::CopyDestination))
        return ERROR_STRING(@"destination texture usage does not contain CopyDst");

    if (sourceTexture->sampleCount() != destinationTexture->sampleCount())
        return ERROR_STRING(@"destination texture sample count does not equal source texture sample count");

    if (!areCopyCompatible(sourceTexture->format(), destinationTexture->format()))
        return ERROR_STRING(@"destination texture and source texture are not copy compatible");

    bool srcIsDepthOrStencil = Texture::isDepthOrStencilFormat(sourceTexture->format());
    bool dstIsDepthOrStencil = Texture::isDepthOrStencilFormat(destinationTexture->format());

    if (srcIsDepthOrStencil) {
        if (!refersToAllAspects(sourceTexture->format(), source.aspect)
            || !refersToAllAspects(destinationTexture->format(), destination.aspect))
            return ERROR_STRING(@"source or destination do not refer to a single copy aspect");
    } else {
        if (source.aspect != WebGPU::TextureAspect::All)
            return ERROR_STRING(@"source aspect is not All");
        if (!dstIsDepthOrStencil) {
            if (destination.aspect != WebGPU::TextureAspect::All)
                return ERROR_STRING(@"destination aspect is not All");
        }
    }

    if (NSString* error = Texture::errorValidatingTextureCopyRange(source, copySize))
        return ERROR_STRING(error);

    if (NSString* error = Texture::errorValidatingTextureCopyRange(destination, copySize))
        return ERROR_STRING(error);

    // https://gpuweb.github.io/gpuweb/#abstract-opdef-set-of-subresources-for-texture-copy
    if (source.texture == destination.texture) {
        // Mip levels are never ranges.
        if (source.mipLevel == destination.mipLevel) {
            switch (Ref { metal(source.texture) }->dimension()) {
            case WebGPU::TextureDimension::_1d:
                return ERROR_STRING(@"can't copy 1D texture to itself");
            case WebGPU::TextureDimension::_2d: {
                Range<uint32_t> sourceRange(source.origin.z, source.origin.z + copySize.depthOrArrayLayers);
                Range<uint32_t> destinationRange(destination.origin.z, destination.origin.z + copySize.depthOrArrayLayers);
                if (sourceRange.overlaps(destinationRange))
                    return ERROR_STRING(@"can't copy 2D texture to itself with overlapping array range");
                break;
            }
            case WebGPU::TextureDimension::_3d:
                return ERROR_STRING(@"can't copy 3D texture to itself");
            }
        }
    }

#undef ERROR_STRING
    return nil;
}

void CommandEncoder::copyTextureToTexture(const WebGPU::TexelCopyTextureInfo& source, const WebGPU::TexelCopyTextureInfo& destination, const WebGPU::Extent3D& copySize)
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        commandEncoderCopyTextureToTexture(this, source, destination, copySize);
        return;
    }
#endif

    // https://gpuweb.github.io/gpuweb/#dom-gpucommandencoder-copytexturetotexture

    if (!prepareTheEncoderState()) {
        GENERATE_INVALID_ENCODER_STATE_ERROR();
        return;
    }

    if (NSString* error = errorValidatingCopyTextureToTexture(source, destination, copySize)) {
        makeInvalid(error);
        return;
    }

    Ref sourceTexture = metal(source.texture);
    Ref destinationTexture = metal(destination.texture);
    sourceTexture->setCommandEncoder(*this);
    destinationTexture->setCommandEncoder(*this);

    if (sourceTexture->isDestroyed() || destinationTexture->isDestroyed())
        return;

    ensureBlitCommandEncoder();

    auto destinationTextureDimension = destinationTexture->dimension();
    uint32_t sliceCount = destinationTextureDimension == WebGPU::TextureDimension::_3d ? 1 : copySize.depthOrArrayLayers;
    auto destinationLogicalSize = destinationTexture->logicalMiplevelSpecificTextureExtent(destination.mipLevel);
    for (uint32_t layer = 0; layer < sliceCount; ++layer) {
        auto sourceOriginPlusLayer = checkedSum<NSUInteger>(source.origin.z, layer);
        if (sourceOriginPlusLayer.hasOverflowed())
            return;
        NSUInteger sourceSlice = sourceTexture->dimension() == WebGPU::TextureDimension::_3d ? 0 : sourceOriginPlusLayer.value();
        clearTextureIfNeeded(source, sourceSlice);

        auto destinationOriginPlusLayer = checkedSum<NSUInteger>(destination.origin.z, layer);
        if (destinationOriginPlusLayer.hasOverflowed())
            return;
        NSUInteger destinationSlice = destinationTexture->dimension() == WebGPU::TextureDimension::_3d ? 0 : destinationOriginPlusLayer.value();
        if (Queue::writeWillCompletelyClear(destinationTextureDimension, copySize.width, destinationLogicalSize.width, copySize.height, destinationLogicalSize.height, copySize.depthOrArrayLayers, destinationLogicalSize.depthOrArrayLayers))
            destinationTexture->setProvisionallyCleared(destination.mipLevel, destinationSlice, *this);
        else
            clearTextureIfNeeded(destination, destinationSlice);
    }

    id<MTLTexture> mtlDestinationTexture = destinationTexture->texture();
    id<MTLTexture> mtlSourceTexture = metal(source.texture).texture();

    // FIXME(PERFORMANCE): Is it actually faster to use the -[MTLBlitCommandEncoder copyFromTexture:...toTexture:...levelCount:]
    // variant, where possible, rather than calling the other variant in a loop?
    switch (sourceTexture->dimension()) {
    case WebGPU::TextureDimension::_1d: {
        // https://developer.apple.com/documentation/metal/mtlblitcommandencoder/1400756-copyfromtexture?language=objc
        // "When you copy to a 1D texture, height and depth must be 1."
        auto sourceSize = MTLSizeMake(copySize.width, 1, 1);
        if (!sourceSize.width)
            return;

        auto sourceOrigin = MTLOriginMake(source.origin.x, 0, 0);
        auto destinationOrigin = MTLOriginMake(destination.origin.x, 0, 0);

        for (uint32_t layer = 0; layer < copySize.depthOrArrayLayers; ++layer) {
            auto sourceOriginPlusLayer = checkedSum<NSUInteger>(source.origin.z, layer);
            if (sourceOriginPlusLayer.hasOverflowed())
                return;
            NSUInteger sourceSlice = sourceOriginPlusLayer.value();
            auto destinationOriginPlusLayer = checkedSum<NSUInteger>(destination.origin.z, layer);
            if (destinationOriginPlusLayer.hasOverflowed())
                return;
            NSUInteger destinationSlice = destinationOriginPlusLayer.value();
            if (destinationSlice >= mtlDestinationTexture.arrayLength || sourceSlice >= mtlSourceTexture.arrayLength)
                continue;
            [m_blitCommandEncoder
                copyFromTexture:mtlSourceTexture
                sourceSlice:sourceSlice
                sourceLevel:source.mipLevel
                sourceOrigin:sourceOrigin
                sourceSize:sourceSize
                toTexture:mtlDestinationTexture
                destinationSlice:destinationSlice
                destinationLevel:destination.mipLevel
                destinationOrigin:destinationOrigin];
        }
        break;
    }
    case WebGPU::TextureDimension::_2d: {
        // https://developer.apple.com/documentation/metal/mtlblitcommandencoder/1400756-copyfromtexture?language=objc
        // "When you copy to a 2D texture, depth must be 1."
        auto sourceSize = MTLSizeMake(copySize.width, copySize.height, 1);
        if (!sourceSize.width || !sourceSize.height)
            return;

        auto sourceOrigin = MTLOriginMake(source.origin.x, source.origin.y, 0);
        auto destinationOrigin = MTLOriginMake(destination.origin.x, destination.origin.y, 0);

        for (uint32_t layer = 0; layer < copySize.depthOrArrayLayers; ++layer) {
            auto sourceOriginPlusLayer = checkedSum<NSUInteger>(source.origin.z, layer);
            if (sourceOriginPlusLayer.hasOverflowed())
                return;
            NSUInteger sourceSlice = sourceOriginPlusLayer.value();
            auto checkedDestinationSlice = checkedSum<NSUInteger>(destination.origin.z, layer);
            if (checkedDestinationSlice.hasOverflowed())
                return;
            NSUInteger destinationSlice = checkedDestinationSlice.value();
            if (destinationSlice >= mtlDestinationTexture.arrayLength || sourceSlice >= mtlSourceTexture.arrayLength)
                continue;
            [m_blitCommandEncoder
                copyFromTexture:mtlSourceTexture
                sourceSlice:sourceSlice
                sourceLevel:source.mipLevel
                sourceOrigin:sourceOrigin
                sourceSize:sourceSize
                toTexture:mtlDestinationTexture
                destinationSlice:destinationSlice
                destinationLevel:destination.mipLevel
                destinationOrigin:destinationOrigin];
        }
        break;
    }
    case WebGPU::TextureDimension::_3d: {
        auto sourceSize = MTLSizeMake(copySize.width, copySize.height, copySize.depthOrArrayLayers);
        if (!sourceSize.width || !sourceSize.height || !sourceSize.depth)
            return;

        auto originPlusSourceSize = checkedSum<uint32_t>(destination.origin.z, sourceSize.depth);
        if (originPlusSourceSize.hasOverflowed())
            return;
        if (originPlusSourceSize.value() > std::min<uint32_t>(destinationLogicalSize.depthOrArrayLayers, mtlDestinationTexture.depth)) {
            makeInvalid(@"GPUCommandEncoder.copyTextureToTexture: destination.origin.z + sourceSize.depth > destinationLogicalSize.depthOrArrayLayers");
            return;
        }

        auto sourceOrigin = MTLOriginMake(source.origin.x, source.origin.y, source.origin.z);
        auto destinationOrigin = MTLOriginMake(destination.origin.x, destination.origin.y, destination.origin.z);

        [m_blitCommandEncoder
            copyFromTexture:mtlSourceTexture
            sourceSlice:0
            sourceLevel:source.mipLevel
            sourceOrigin:sourceOrigin
            sourceSize:sourceSize
            toTexture:mtlDestinationTexture
            destinationSlice:0
            destinationLevel:destination.mipLevel
            destinationOrigin:destinationOrigin];
        break;
    }
    }
}

bool CommandEncoder::validateClearBuffer(const Buffer& buffer, uint64_t offset, uint64_t size)
{
    if (!isValidToUseWith(buffer, *this))
        return false;

    if (!buffer.usage().contains(WebGPU::BufferUsage::CopyDestination))
        return false;

    if (size % 4)
        return false;

    if (offset % 4)
        return false;

    auto end = checkedSum<uint64_t>(offset, size);
    if (end.hasOverflowed() || buffer.initialSize() < end.value())
        return false;

    return true;
}

void CommandEncoder::clearBuffer(Buffer& buffer, uint64_t offset, std::optional<uint64_t> optionalSize)
{
    // https://gpuweb.github.io/gpuweb/#dom-gpucommandencoder-clearbuffer
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        // The Swift implementation takes UINT64_MAX for the rest of the buffer after the offset.
        uint64_t swiftSize = optionalSize.value_or(std::numeric_limits<uint64_t>::max());
        commandEncoderClearBuffer(this, &buffer, offset, swiftSize);
        return;
    }
#endif

    if (!prepareTheEncoderState()) {
        GENERATE_INVALID_ENCODER_STATE_ERROR();
        return;
    }

    uint64_t size;
    if (optionalSize)
        size = *optionalSize;
    else {
        auto localSize = checkedDifference<uint64_t>(buffer.initialSize(), offset);
        if (localSize.hasOverflowed()) {
            protect(m_device)->generateAValidationError("CommandEncoder::clearBuffer(): offset > buffer.size"_s);
            return;
        }
        size = localSize.value();
    }

    if (!validateClearBuffer(buffer, offset, size)) {
        makeInvalid(@"GPUCommandEncoder.clearBuffer validation failed");
        return;
    }

    buffer.setCommandEncoder(*this);
    buffer.indirectBufferInvalidated(*this);
    auto range = NSMakeRange(static_cast<NSUInteger>(offset), static_cast<NSUInteger>(size));
    if (buffer.isDestroyed() || !size || NSMaxRange(range) > buffer.buffer().length)
        return;

    ensureBlitCommandEncoder();

    [m_blitCommandEncoder fillBuffer:buffer.buffer() range:range value:0];
}

void CommandEncoder::setLastError(NSString* errorString)
{
    m_lastErrorString = errorString;
}

NSString* CommandEncoder::validateFinishError() const
{
    if (!isValid())
        return @"GPUCommandEncoder.finish: encoder is not valid";

    if (m_state != EncoderState::Open)
        return [NSString stringWithFormat:@"GPUCommandEncoder.finish: encoder state is '%@', expected 'Open'", encoderStateName()];

    if (m_debugGroupStackSize)
        return [NSString stringWithFormat:@"GPUCommandEncoder.finish: encoder stack size '%llu'", m_debugGroupStackSize];

    // FIXME: "Every usage scope contained in this must satisfy the usage scope validation."

    return nil;
}

RefPtr<WebGPU::CommandBuffer> CommandEncoder::finish(const WebGPU::CommandBufferDescriptor& descriptor)
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled())
        return commandEncoderFinish(this, descriptor);
#endif

    if (!isValid() || (m_existingCommandEncoder && m_existingCommandEncoder != m_blitCommandEncoder)) {
        m_state = EncoderState::Ended;
        discardCommandBuffer();
        protect(m_device)->generateAValidationError(m_lastErrorString ?: @"Invalid CommandEncoder.");
        return CommandBuffer::createInvalid(m_device);
    }

    // https://gpuweb.github.io/gpuweb/#dom-gpucommandencoder-finish

    auto validationFailedError = validateFinishError();

    auto priorState = m_state;
    m_state = EncoderState::Ended;
    UNUSED_PARAM(priorState);
    if (validationFailedError) {
        discardCommandBuffer();
        protect(m_device)->generateAValidationError(m_lastErrorString ?: validationFailedError);
        return CommandBuffer::createInvalid(m_device);
    }

    finalizeBlitCommandEncoder();

    auto *commandBuffer = m_commandBuffer;
    m_commandBuffer = nil;
    m_existingCommandEncoder = nil;

    commandBuffer.label = descriptor.label.createNSString().get();
    for (auto& priorCommandBuffer : borrow(m_priorCommandBuffers))
        [priorCommandBuffer.get() setLabel:commandBuffer.label];

#if CPU(X86_64) && (PLATFORM(MAC) || PLATFORM(MACCATALYST))
    ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    if (m_managedBuffers.count || m_managedTextures.count) {
        id<MTLBlitCommandEncoder> blitCommandEncoder = [commandBuffer blitCommandEncoder];
        for (id<MTLBuffer> buffer in m_managedBuffers)
            [blitCommandEncoder synchronizeResource:buffer];
        for (id<MTLTexture> texture in m_managedTextures)
            [blitCommandEncoder synchronizeResource:texture];
        [blitCommandEncoder endEncoding];
    }
    ALLOW_DEPRECATED_DECLARATIONS_END
#endif

    auto result = CommandBuffer::create(commandBuffer, m_device, m_sharedEvent, m_sharedEventSignalValue, WTF::move(m_onCommitHandlers), *this);
    // The buffers this encoder filled up and rolled over from have to be committed before the one
    // above, so they travel with it.
    result->setPriorCommandBuffers(std::exchange(m_priorCommandBuffers, { }));
    m_sharedEvent = nil;
    m_cachedCommandBuffer = result.ptr();
    result->setBufferMapCount(m_bufferMapCount);
    if (m_makeSubmitInvalid)
        result->makeInvalid(m_lastErrorString);

    return result;
}

void CommandEncoder::insertDebugMarker(String&& markerLabel)
{
    // https://gpuweb.github.io/gpuweb/#dom-gpudebugcommandsmixin-insertdebugmarker

    if (!prepareTheEncoderState()) {
        GENERATE_INVALID_ENCODER_STATE_ERROR();
        return;
    }

    finalizeBlitCommandEncoder();

    // There's no direct way of doing this, so we just push/pop an empty debug group.
    [m_commandBuffer pushDebugGroup:markerLabel.createNSString().get()];
    [m_commandBuffer popDebugGroup];
}

bool CommandEncoder::validatePopDebugGroup() const
{
    if (!m_debugGroupStackSize)
        return false;

    return true;
}

void CommandEncoder::popDebugGroup()
{
    // https://gpuweb.github.io/gpuweb/#dom-gpudebugcommandsmixin-popdebuggroup

    if (!prepareTheEncoderState()) {
        GENERATE_INVALID_ENCODER_STATE_ERROR();
        return;
    }

    if (!validatePopDebugGroup()) {
        makeInvalid(@"validatePopDebugGroup failed");
        return;
    }

    finalizeBlitCommandEncoder();

    --m_debugGroupStackSize;
    [m_commandBuffer popDebugGroup];
}

void CommandEncoder::pushDebugGroup(String&& groupLabel)
{
    // https://gpuweb.github.io/gpuweb/#dom-gpudebugcommandsmixin-pushdebuggroup

    if (!prepareTheEncoderState()) {
        GENERATE_INVALID_ENCODER_STATE_ERROR();
        return;
    }
    
    finalizeBlitCommandEncoder();

    ++m_debugGroupStackSize;
    [m_commandBuffer pushDebugGroup:groupLabel.createNSString().get()];
}

NODELETE static bool validateResolveQuerySet(const QuerySet& querySet, uint32_t firstQuery, uint32_t queryCount, const Buffer& destination, uint64_t destinationOffset)
{
    if (!querySet.isDestroyed() && !querySet.isValid())
        return false;
    if (!destination.isDestroyed() && !destination.isValid())
        return false;
    if (!destination.usage().contains(WebGPU::BufferUsage::QueryResolve))
        return false;

    if (firstQuery >= querySet.count())
        return false;

    auto countEnd = checkedSum<uint32_t>(firstQuery, queryCount);
    if (countEnd.hasOverflowed() || countEnd.value() > querySet.count())
        return false;

    if (destinationOffset % 256)
        return false;

    auto queryCountTimes8 = checkedProduct<uint64_t>(8, static_cast<uint64_t>(queryCount));
    if (queryCountTimes8.hasOverflowed())
        return false;
    auto countTimes8PlusOffset = checkedSum<uint64_t>(destinationOffset, queryCountTimes8);
    if (countTimes8PlusOffset.hasOverflowed() || countTimes8PlusOffset.value() > destination.initialSize())
        return false;

    return true;
}

void CommandEncoder::resolveQuerySet(const QuerySet& querySet, uint32_t firstQuery, uint32_t queryCount, Buffer& destination, uint64_t destinationOffset)
{
#if ENABLE(WEBGPU_SWIFT)
    // FIXME: rdar://138047285 const_cast is needed as a workaround.
    if (isWebGPUSwiftEnabled()) {
        if (commandEncoderResolveQuerySet(this, const_cast<QuerySet*>(&querySet), firstQuery, queryCount, &destination, destinationOffset) && querySet.type() == WebGPU::QueryType::Timestamp) {
            clearUnusedTimestampSlots(querySet, firstQuery, queryCount, destination, destinationOffset);
            coarsenResolvedTimestamps(destination, destinationOffset, queryCount);
        }
        return;
    }
#endif
    if (!prepareTheEncoderState()) {
        GENERATE_INVALID_ENCODER_STATE_ERROR();
        return;
    }

    if (!validateResolveQuerySet(querySet, firstQuery, queryCount, destination, destinationOffset) || !isValidToUseWith(querySet, *this) || !isValidToUseWith(destination, *this)) {
        makeInvalid(@"GPUCommandEncoder.resolveQuerySet validation failed");
        return;
    }

    querySet.setCommandEncoder(*this);
    destination.setCommandEncoder(*this);
    destination.indirectBufferInvalidated(*this);
    if (querySet.isDestroyed() || destination.isDestroyed() || !queryCount)
        return;

    auto type = querySet.type();
    if (!type)
        return;
    switch (*type) {
    case WebGPU::QueryType::Occlusion: {
        ensureBlitCommandEncoder();
        [m_blitCommandEncoder copyFromBuffer:querySet.visibilityBuffer() sourceOffset:sizeof(uint64_t) * firstQuery toBuffer:destination.buffer() destinationOffset:destinationOffset size:sizeof(uint64_t) * queryCount];
        break;
    }
    case WebGPU::QueryType::Timestamp: {
        auto counterSampleBuffer = querySet.counterSampleBufferWithOffset();
        if (counterSampleBuffer.buffer) {
            // FIXME: https://bugs.webkit.org/show_bug.cgi?id=283385 - https://bugs.webkit.org/show_bug.cgi?id=283088 should be reverted when the blocking issue is resolved
            finalizeBlitCommandEncoder();
            id<MTLSharedEvent> workaround = m_device->resolveTimestampsSharedEvent();
            // The signal value does not matter, the event alone prevents reordering
            [m_commandBuffer encodeSignalEvent:workaround value:1];
            [m_commandBuffer encodeWaitForEvent:workaround value:1];
            ensureBlitCommandEncoder();
            [m_blitCommandEncoder resolveCounters:counterSampleBuffer.buffer inRange:NSMakeRange(firstQuery + counterSampleBuffer.offset, queryCount) destinationBuffer:destination.buffer() destinationOffset:destinationOffset];
        } else if (id<MTLBuffer> timestampBuffer = querySet.visibilityBuffer()) {
            ensureBlitCommandEncoder();
            [m_blitCommandEncoder copyFromBuffer:timestampBuffer sourceOffset:sizeof(uint64_t) * firstQuery toBuffer:destination.buffer() destinationOffset:destinationOffset size:sizeof(uint64_t) * queryCount];
        }
        clearUnusedTimestampSlots(querySet, firstQuery, queryCount, destination, destinationOffset);
        coarsenResolvedTimestamps(destination, destinationOffset, queryCount);
        break;
    }
    default:
        ASSERT_NOT_REACHED();
        break;
    }
}

void CommandEncoder::writeTimestamp(QuerySet& querySet, uint32_t queryIndex)
{
    if (!prepareTheEncoderState()) {
        GENERATE_INVALID_ENCODER_STATE_ERROR();
        return;
    }

    if (!protect(m_device)->hasFeature(WebGPU::FeatureName::TimestampQuery))
        return;

    if (querySet.type() != WebGPU::QueryType::Timestamp || queryIndex >= querySet.count() || !isValidToUseWith(querySet, *this)) {
        makeInvalid(@"GPUCommandEncoder.writeTimestamp validation failed");
        return;
    }

    querySet.setCommandEncoder(*this);
#if PLATFORM(IOS_FAMILY_SIMULATOR) && CPU(ARM64)
    if (!querySet.counterSampleBufferWithOffset().buffer) {
        auto& slots = m_writtenTimestampSlots.add(&querySet, BitVector { }).iterator->value;
        slots.set(queryIndex);
        querySet.writeCPUTimestamp(queryIndex);
        addOnCommitHandler([querySet = Ref { querySet }, queryIndex](CommandBuffer&, CommandEncoder&) {
            querySet->markSlotWritten(queryIndex);
            return true;
        });
    }
#endif
}

void CommandEncoder::setLabel(String&& label)
{
    m_commandBuffer.label = label.createNSString().get();
}

void CommandEncoder::lock(bool shouldLock)
{
    if (m_state == EncoderState::Ended)
        return;

    m_state = shouldLock ? EncoderState::Locked : EncoderState::Open;
    if (!shouldLock)
        setExistingEncoder(nil);
}

size_t CommandEncoder::computeSize(TrackedResourceContainer& container, const Device& device)
{
    container.removeIf([&](auto commandEncoder) {
        return !device.commandEncoderFromIdentifier(commandEncoder);
    });
    return container.size();
}

void CommandEncoder::clearTracking()
{
    auto identifier = uniqueId();
    for (auto& resource : borrow(m_trackedBuffers))
        resource->removeEncoder(identifier);
    for (auto& resource : borrow(m_trackedTextures))
        resource->removeEncoder(identifier);
    for (auto& resource : borrow(m_trackedTextureViews))
        resource->removeEncoder(identifier);
    for (auto& resource : borrow(m_trackedExternalTextures))
        resource->removeEncoder(identifier);
    for (auto& resource : borrow(m_trackedQuerySets))
        resource->removeEncoder(identifier);

    m_trackedBuffers.clear();
    m_trackedTextures.clear();
    m_trackedTextureViews.clear();
    m_trackedExternalTextures.clear();
    m_trackedQuerySets.clear();
    m_writtenTimestampSlots.clear();
}

bool CommandEncoder::trackEncoderForBuffer(const Buffer& buffer, TrackedResourceContainer& encoderContainer)
{
    auto addResult = encoderContainer.add(uniqueId());
    if (addResult.isNewEntry)
        m_trackedBuffers.append(buffer);
    return addResult.isNewEntry;
}
bool CommandEncoder::trackEncoderForTexture(const Texture& texture, TrackedResourceContainer& encoderContainer)
{
    auto addResult = encoderContainer.add(uniqueId());
    if (addResult.isNewEntry)
        m_trackedTextures.append(texture);
    return addResult.isNewEntry;
}
bool CommandEncoder::trackEncoderForTextureView(const TextureView& textureView, TrackedResourceContainer& encoderContainer)
{
    auto addResult = encoderContainer.add(uniqueId());
    if (addResult.isNewEntry)
        m_trackedTextureViews.append(textureView);
    return addResult.isNewEntry;
}
void CommandEncoder::trackEncoderForExternalTexture(const ExternalTexture& externalTexture, TrackedResourceContainer& encoderContainer)
{
    if (encoderContainer.add(uniqueId()).isNewEntry)
        m_trackedExternalTextures.append(externalTexture);
}
void CommandEncoder::trackEncoderForQuerySet(const QuerySet& querySet, TrackedResourceContainer& encoderContainer)
{
    if (encoderContainer.add(uniqueId()).isNewEntry)
        m_trackedQuerySets.append(querySet);
}

void CommandEncoder::trackEncoder(CommandEncoder& commandEncoder, HashSet<uint64_t>& encoderContainer)
{
    encoderContainer.add(commandEncoder.uniqueId());
}

void CommandEncoder::addOnCommitHandler(Function<bool(CommandBuffer&, CommandEncoder&)>&& onCommitHandler)
{
    if (!m_commandBuffer)
        return;
    m_onCommitHandlers.append(WTF::move(onCommitHandler));
}

#if ENABLE(WEBGPU_BY_DEFAULT)
bool CommandEncoder::useResidencySet(id<MTLResidencySet> residencySet)
{
    if (residencySet && m_currentResidencySetCount < 32) {
        [m_commandBuffer useResidencySet:residencySet];
        [residencySet requestResidency];
        ++m_currentResidencySetCount;
        return true;
    }

    return false;
}
#endif

#undef GENERATE_INVALID_ENCODER_STATE_ERROR

void CommandEncoder::skippedDrawIndexedValidation(uint64_t bufferIdentifier, DrawIndexCacheContainerIterator it)
{
    m_skippedDrawIndexedValidationKeys.add(bufferIdentifier, Vector<std::pair<DrawIndexCacheContainerValue, uint32_t>> { }).iterator->value.append(std::make_pair(DrawIndexCacheContainerValue(it->key), it->value.vertexCount));
}

void CommandEncoder::skippedBundleIndirectDrawValidation(uint64_t bufferIdentifier, ReusedIndirectIndexedDraw&& draw)
{
    auto& reusedDraws = m_reusedIndirectIndexedDraws.add(bufferIdentifier, Vector<ReusedIndirectIndexedDraw> { }).iterator->value;
    if (!reusedDraws.contains(draw))
        reusedDraws.append(WTF::move(draw));
}

void CommandEncoder::rebindSamplersPreCommit(const BindGroup& group)
{
    m_bindGroups.add(group);
}

void CommandEncoder::recordTimestampWrites(const WebGPU::PassTimestampWrites& timestampWrites)
{
    Ref querySet = metal(timestampWrites.querySet);
    auto& slots = m_writtenTimestampSlots.add(querySet.ptr(), BitVector { }).iterator->value;
    std::optional<uint32_t> beginningIndex = timestampWrites.beginningOfPassWriteIndex;
    std::optional<uint32_t> endIndex = timestampWrites.endOfPassWriteIndex;
    if (beginningIndex && *beginningIndex < querySet->count()) {
        slots.set(*beginningIndex);
#if PLATFORM(IOS_FAMILY_SIMULATOR) && CPU(ARM64)
        if (!querySet->counterSampleBufferWithOffset().buffer)
            querySet->writeCPUTimestamp(*beginningIndex);
#endif
    }
    if (endIndex && *endIndex < querySet->count())
        slots.set(*endIndex);
    addOnCommitHandler([querySet, beginningIndex, endIndex](CommandBuffer&, CommandEncoder&) {
        if (beginningIndex)
            querySet->markSlotWritten(*beginningIndex);
        if (endIndex) {
            querySet->markSlotWritten(*endIndex);
#if PLATFORM(IOS_FAMILY_SIMULATOR) && CPU(ARM64)
            if (!querySet->counterSampleBufferWithOffset().buffer)
                querySet->writeCPUTimestamp(*endIndex);
#endif
        }
        return true;
    });
}

void CommandEncoder::clearUnusedTimestampSlots(const QuerySet& querySet, uint32_t firstQuery, uint32_t queryCount, Buffer& destination, uint64_t destinationOffset)
{
    if (!isValid() || !m_blitCommandEncoder || !encoderIsCurrent(m_blitCommandEncoder) || querySet.isDestroyed() || destination.isDestroyed() || !queryCount)
        return;
    if (!validateResolveQuerySet(querySet, firstQuery, queryCount, destination, destinationOffset) || !isValidToUseWith(querySet, *this) || !isValidToUseWith(destination, *this))
        return;
    id<MTLBuffer> destinationBuffer = destination.buffer();
    auto endQueryChecked = checkedSum<uint32_t>(firstQuery, queryCount);
    auto endByteChecked = checkedSum<uint64_t>(destinationOffset, checkedProduct<uint64_t>(queryCount, sizeof(uint64_t)));
    if (!destinationBuffer || endQueryChecked.hasOverflowed() || endQueryChecked.value() > querySet.count() || endByteChecked.hasOverflowed() || endByteChecked.value() > destinationBuffer.length)
        return;
    auto it = m_writtenTimestampSlots.find(&querySet);
    BitVector encoderSlots = it != m_writtenTimestampSlots.end() ? it->value : BitVector { };
    uint32_t endQuery = endQueryChecked.value();
    uint32_t query = firstQuery;
    while (query < endQuery) {
        if (querySet.isSlotWritten(query) || encoderSlots.get(query)) {
            ++query;
            continue;
        }
        uint32_t runStart = query;
        while (query < endQuery && !querySet.isSlotWritten(query) && !encoderSlots.get(query))
            ++query;
        NSUInteger byteOffset = static_cast<NSUInteger>(destinationOffset + static_cast<uint64_t>(runStart - firstQuery) * sizeof(uint64_t));
        NSUInteger byteLength = static_cast<NSUInteger>(query - runStart) * sizeof(uint64_t);
        [m_blitCommandEncoder fillBuffer:destinationBuffer range:NSMakeRange(byteOffset, byteLength) value:0];
    }
}

struct CoarsenTimestampsArguments {
    uint64_t origin;
    uint64_t randomPhase;
    uint64_t randomBase;
    uint64_t quantization;
    uint32_t count;
    uint32_t padding { 0 };
};
static_assert(sizeof(CoarsenTimestampsArguments) == 40);
static_assert(!offsetof(CoarsenTimestampsArguments, origin));
static_assert(offsetof(CoarsenTimestampsArguments, randomPhase) == 8);
static_assert(offsetof(CoarsenTimestampsArguments, randomBase) == 16);
static_assert(offsetof(CoarsenTimestampsArguments, quantization) == 24);
static_assert(offsetof(CoarsenTimestampsArguments, count) == 32);

void CommandEncoder::coarsenResolvedTimestamps(Buffer& destination, uint64_t destinationOffset, uint32_t queryCount)
{
    if (!isValid() || !m_commandBuffer || m_commandBuffer.status >= MTLCommandBufferStatusEnqueued || destination.isDestroyed() || !queryCount)
        return;
    id<MTLBuffer> destinationBuffer = destination.buffer();
    auto byteLengthChecked = checkedProduct<uint64_t>(queryCount, sizeof(uint64_t));
    auto endByteChecked = checkedSum<uint64_t>(destinationOffset, byteLengthChecked);
    if (!destinationBuffer || byteLengthChecked.hasOverflowed() || endByteChecked.hasOverflowed() || endByteChecked.value() > destinationBuffer.length) {
        makeInvalid(@"GPUCommandEncoder.resolveQuerySet: failed to coarsen resolved timestamps");
        return;
    }

    Ref device = m_device;
    id<MTLComputePipelineState> pipelineState = device->coarsenTimestampsPipelineState();
    if (!pipelineState) {
        if (id<MTLBlitCommandEncoder> blitEncoder = ensureBlitCommandEncoder())
            [blitEncoder fillBuffer:destinationBuffer range:NSMakeRange(static_cast<NSUInteger>(destinationOffset), static_cast<NSUInteger>(byteLengthChecked.value())) value:0];
        else
            makeInvalid(@"GPUCommandEncoder.resolveQuerySet: failed to coarsen resolved timestamps");
        return;
    }

    finalizeBlitCommandEncoder();
    if (m_existingCommandEncoder) {
        makeInvalid(@"GPUCommandEncoder.resolveQuerySet: failed to coarsen resolved timestamps");
        return;
    }

    MTLComputePassDescriptor* computePassDescriptor = [MTLComputePassDescriptor new];
    computePassDescriptor.dispatchType = MTLDispatchTypeSerial;
    id<MTLComputeCommandEncoder> computeCommandEncoder = [m_commandBuffer computeCommandEncoderWithDescriptor:computePassDescriptor];
    if (!computeCommandEncoder) {
        makeInvalid(@"GPUCommandEncoder.resolveQuerySet: failed to coarsen resolved timestamps");
        return;
    }
    setExistingEncoder(computeCommandEncoder);

    auto parameters = device->ensureTimestampCoarseningParameters();
    CoarsenTimestampsArguments args {
        .origin = parameters.origin,
        .randomPhase = parameters.randomPhase,
        .randomBase = parameters.randomBase,
        .quantization = Device::timestampQuantizationNanoseconds,
        .count = queryCount,
    };

    [computeCommandEncoder setComputePipelineState:pipelineState];
    [computeCommandEncoder setBuffer:destinationBuffer offset:static_cast<NSUInteger>(destinationOffset) atIndex:0];
    [computeCommandEncoder setBytes:&args length:sizeof(args) atIndex:1];
    NSUInteger threadsPerThreadgroup = std::max<NSUInteger>(1, std::min<NSUInteger>(pipelineState.maxTotalThreadsPerThreadgroup, std::min<NSUInteger>(64, queryCount)));
    NSUInteger threadgroupCount = (queryCount + threadsPerThreadgroup - 1) / threadsPerThreadgroup;
    [computeCommandEncoder dispatchThreadgroups:MTLSizeMake(threadgroupCount, 1, 1) threadsPerThreadgroup:MTLSizeMake(threadsPerThreadgroup, 1, 1)];
    endEncoding(computeCommandEncoder);
}

} // namespace WebGPU::Metal
