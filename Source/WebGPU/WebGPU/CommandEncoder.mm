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
#import "CxxBridging.h"
#import "CxxBridgingPublic.h"
#import "Device.h"
#import "IsValidToUseWith.h"
#import "QuerySet.h"
#import "RenderPassEncoder.h"
#import "Texture.h"
#import "WebGPUSwift-Generated.h"
#import <WebGPU/WebGPU.h>
#import <wtf/Borrow.h>
#import <wtf/CheckedArithmetic.h>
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

// https://gpuweb.github.io/gpuweb/#abstract-opdef-validate-the-encoder-state
// Called for a command on a pass that has ended, or whose command encoder has finished. While the
// command encoder can still be finished it is made invalid, so that finish() reports the error.
void CommandEncoder::generateInvalidPassStateError(NSString* errorString)
{
    if (isFinished())
        protect(m_device)->generateAValidationError(errorString);
    else
        makeInvalid(errorString);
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

    commandBuffer.label = createNSString(descriptor.label).get();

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

RefPtr<WebGPU::ComputePassEncoder> CommandEncoder::beginComputePass(const std::optional<WebGPU::ComputePassDescriptor>& descriptor)
{
    return beginComputePass(descriptor ? *descriptor : WebGPU::ComputePassDescriptor { });
}

RefPtr<WebGPU::RenderPassEncoder> CommandEncoder::beginInvalidRenderPass(RefPtr<StringImpl>&& error)
{
    return RenderPassEncoder::createInvalid(*this, m_device, createNSString(error).get());
}

RefPtr<WebGPU::ComputePassEncoder> CommandEncoder::beginInvalidComputePass(RefPtr<StringImpl>&& error)
{
    return ComputePassEncoder::createInvalid(*this, m_device, createNSString(error).get());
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
    auto encoder = commandEncoderBeginComputePass(this, descriptor);
    if (encoder->isValid() && descriptor.timestampWrites)
        recordTimestampWrites(*descriptor.timestampWrites);
    return encoder;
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

void CommandEncoder::runClearEncoder(NSMutableDictionary<NSNumber*, TextureAndClearColor*> *attachmentsToClear, id<MTLTexture> depthStencilAttachmentToClear, bool depthAttachmentToClear, bool stencilAttachmentToClear, float depthClearValue, uint32_t stencilClearValue, id<MTLRenderCommandEncoder> existingEncoder)
{
    commandEncoderRunClearEncoder(this, attachmentsToClear, depthStencilAttachmentToClear, depthAttachmentToClear, stencilAttachmentToClear, depthClearValue, stencilClearValue, existingEncoder);
}

RefPtr<WebGPU::RenderPassEncoder> CommandEncoder::beginRenderPass(const WebGPU::RenderPassDescriptor& descriptor)
{
    RefPtr encoder = commandEncoderBeginRenderPass(this, descriptor);
    if (encoder && encoder->isValid() && descriptor.timestampWrites)
        recordTimestampWrites(*descriptor.timestampWrites);
    return encoder;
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
    // FIXME: rdar://138047285
    commandEncoderCopyBufferToBuffer(this, &const_cast<Buffer&>(source), sourceOffset, &destination, destinationOffset, size);
}

void CommandEncoder::copyBufferToTexture(const WebGPU::TexelCopyBufferInfo& source, const WebGPU::TexelCopyTextureInfo& destination, const WebGPU::Extent3D& copySize)
{
    commandEncoderCopyBufferToTexture(this, source, destination, copySize);
}

void CommandEncoder::clearTextureIfNeeded(const WebGPU::TexelCopyTextureInfo& destination, NSUInteger slice)
{
    commandEncoderClearTextureIfNeeded(this, destination, slice);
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

void CommandEncoder::makeInvalid(RefPtr<StringImpl>&& error)
{
    makeInvalid(createNSString(error).get());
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

void CommandEncoder::copyTextureToBuffer(const WebGPU::TexelCopyTextureInfo& source, const WebGPU::TexelCopyBufferInfo& destination, const WebGPU::Extent3D& copySize)
{
    commandEncoderCopyTextureToBuffer(this, source, destination, copySize);
}

void CommandEncoder::copyTextureToTexture(const WebGPU::TexelCopyTextureInfo& source, const WebGPU::TexelCopyTextureInfo& destination, const WebGPU::Extent3D& copySize)
{
    commandEncoderCopyTextureToTexture(this, source, destination, copySize);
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
    // commandEncoderClearBuffer takes UINT64_MAX for the rest of the buffer after the offset.
    uint64_t size = optionalSize.value_or(std::numeric_limits<uint64_t>::max());
    commandEncoderClearBuffer(this, &buffer, offset, size);
}

void CommandEncoder::setLastError(NSString* errorString)
{
    m_lastErrorString = errorString;
}

RefPtr<WebGPU::CommandBuffer> CommandEncoder::finish(const WebGPU::CommandBufferDescriptor& descriptor)
{
    return commandEncoderFinish(this, descriptor);
}

void CommandEncoder::insertDebugMarker(RefPtr<StringImpl>&& markerLabel)
{
    // https://gpuweb.github.io/gpuweb/#dom-gpudebugcommandsmixin-insertdebugmarker

    if (!prepareTheEncoderState()) {
        GENERATE_INVALID_ENCODER_STATE_ERROR();
        return;
    }

    finalizeBlitCommandEncoder();

    // There's no direct way of doing this, so we just push/pop an empty debug group.
    [m_commandBuffer pushDebugGroup:createNSString(markerLabel).get()];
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

void CommandEncoder::pushDebugGroup(RefPtr<StringImpl>&& groupLabel)
{
    // https://gpuweb.github.io/gpuweb/#dom-gpudebugcommandsmixin-pushdebuggroup

    if (!prepareTheEncoderState()) {
        GENERATE_INVALID_ENCODER_STATE_ERROR();
        return;
    }
    
    finalizeBlitCommandEncoder();

    ++m_debugGroupStackSize;
    [m_commandBuffer pushDebugGroup:createNSString(groupLabel).get()];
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
    // FIXME: rdar://138047285 const_cast is needed as a workaround.
    if (commandEncoderResolveQuerySet(this, const_cast<QuerySet*>(&querySet), firstQuery, queryCount, &destination, destinationOffset) && querySet.type() == WebGPU::QueryType::Timestamp) {
        clearUnusedTimestampSlots(querySet, firstQuery, queryCount, destination, destinationOffset);
        coarsenResolvedTimestamps(destination, destinationOffset, queryCount);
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

void CommandEncoder::setLabel(RefPtr<StringImpl>&& label)
{
    m_commandBuffer.label = createNSString(label).get();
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
