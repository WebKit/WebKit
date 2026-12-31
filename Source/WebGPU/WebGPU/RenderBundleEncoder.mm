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
#import "RenderBundleEncoder.h"

#import "APIConversions.h"
#import "BindGroup.h"
#import "BindableResource.h"
#import "Buffer.h"
#import "Device.h"
#import "IsValidToUseWith.h"
#import "RenderBundle.h"
#import "RenderPipeline.h"
#import <wtf/Borrow.h>
#import <wtf/IndexedRange.h>
#import <wtf/SetForScope.h>
#import <wtf/TZoneMallocInlines.h>

#define ENABLE_WEBGPU_ALWAYS_USE_ICB_REPLAY 0

@implementation RenderBundleICBWithResources {
    Vector<WebGPU::Metal::BindableResources> _resources;
    HashMap<uint64_t, WebGPU::Metal::IndexBufferAndIndexData> _minVertexCountForDrawCommand;
    WebGPU::Metal::IndirectDrawForSlotContainer _indirectDrawsForSlot;
    Vector<uint64_t> _fragmentDynamicOffsetsHeaderOffsets;
}

static bool setCommandEncoder(auto& buffer, auto& renderPassEncoder)
{
    buffer.setCommandEncoder(renderPassEncoder->parentEncoder());
    return !!renderPassEncoder->renderCommandEncoder();
}

- (instancetype)initWithICB:(id<MTLIndirectCommandBuffer>)icb containerBuffer:(id<MTLBuffer>)containerBuffer pipelineState:(id<MTLRenderPipelineState>)pipelineState depthStencilState:(id<MTLDepthStencilState>)depthStencilState cullMode:(MTLCullMode)cullMode frontFace:(MTLWinding)frontFace depthClipMode:(MTLDepthClipMode)depthClipMode depthBias:(float)depthBias depthBiasSlopeScale:(float)depthBiasSlopeScale depthBiasClamp:(float)depthBiasClamp fragmentDynamicOffsetsBuffer:(id<MTLBuffer>)fragmentDynamicOffsetsBuffer fragmentDynamicOffsetsHeaderOffsets:(Vector<uint64_t>*)fragmentDynamicOffsetsHeaderOffsets pipeline:(const WebGPU::Metal::RenderPipeline*)pipeline minVertexCounts:(WebGPU::Metal::RenderBundle::MinVertexCountsContainer*)minVertexCounts indirectDraws:(WebGPU::Metal::IndirectDrawForSlotContainer*)indirectDraws outOfBoundsReadFlag:(id<MTLBuffer>)outOfBoundsReadFlag
{
    if (!(self = [super init]))
        return nil;

    _outOfBoundsReadFlag = outOfBoundsReadFlag;
    _indirectCommandBuffer = icb;
    _indirectCommandBufferContainer = containerBuffer;
    _currentPipelineState = pipelineState;
    _depthStencilState = depthStencilState;
    _cullMode = cullMode;
    _frontFace = frontFace;
    _depthClipMode = depthClipMode;
    _depthBias = depthBias;
    _depthBiasSlopeScale = depthBiasSlopeScale;
    _depthBiasClamp = depthBiasClamp;
    _fragmentDynamicOffsetsBuffer = fragmentDynamicOffsetsBuffer;
    _fragmentDynamicOffsetsHeaderOffsets = WTF::move(*fragmentDynamicOffsetsHeaderOffsets);
    _pipeline = pipeline;
    _minVertexCountForDrawCommand = WTF::move(*minVertexCounts);
    _indirectDrawsForSlot = WTF::move(*indirectDraws);

    return self;
}

- (Vector<WebGPU::Metal::BindableResources>*)resources
{
    return &_resources;
}

- (WebGPU::Metal::RenderBundle::MinVertexCountsContainer*)minVertexCountForDrawCommand
{
    return &_minVertexCountForDrawCommand;
}

- (WebGPU::Metal::IndirectDrawForSlotContainer*)indirectDrawsForSlot
{
    return &_indirectDrawsForSlot;
}

- (std::span<const uint64_t>)fragmentDynamicOffsetsHeaderOffsets
{
    return _fragmentDynamicOffsetsHeaderOffsets.span();
}

@end

namespace WebGPU::Metal {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderBundleEncoder);

static constexpr uint64_t maxCommandCount = 0x4000;

bool RenderBundleEncoder::returnIfEncodingIsFinished(NSString* errorString)
{
    if (!validToEncodeCommand()) {
        protect(m_device)->generateAValidationError(errorString);
        return true;
    }

    return false;
}

#define RETURN_IF_FINISHED() \
if (returnIfEncodingIsFinished([NSString stringWithFormat:@"%s: failed as encoding has finished", __PRETTY_FUNCTION__]) || !m_icbDescriptor) \
    return;

#define RETURN_IF_FINISHED_RENDER_COMMAND() \
if (returnIfEncodingIsFinished([NSString stringWithFormat:@"%s: failed as encoding has finished", __PRETTY_FUNCTION__]) || !m_icbDescriptor) \
    return finalizeRenderCommand();

static RenderBundleICBWithResources* makeRenderBundleICBWithResources(id<MTLIndirectCommandBuffer> icb, id<MTLRenderPipelineState> renderPipelineState, id<MTLDepthStencilState> depthStencilState, MTLCullMode cullMode, MTLWinding frontFace, MTLDepthClipMode depthClipMode, float depthBias, float depthBiasSlopeScale, float depthBiasClamp, id<MTLBuffer> fragmentDynamicOffsetsBuffer, const RenderPipeline* pipeline, Device& device, RenderBundle::MinVertexCountsContainer& vertexCountContainer, IndirectDrawForSlotContainer& indirectDrawContainer, Vector<uint64_t>& fragmentDynamicOffsetsHeaderOffsets)
{
    id<MTLArgumentEncoder> argumentEncoder =
        [device.icbCommandClampFunction(MTLIndexTypeUInt32) newArgumentEncoderWithBufferIndex:device.bufferIndexForICBContainer()];
    id<MTLBuffer> container = device.safeCreateBuffer(argumentEncoder.encodedLength);
    id<MTLBuffer> outOfBoundsRead = device.safeCreateBuffer(sizeof(uint32_t));
    outOfBoundsRead.label = @"Out of bounds read flag";
    container.label = @"ICB Argument Buffer";
    [argumentEncoder setArgumentBuffer:container offset:0];
    [argumentEncoder setBuffer:outOfBoundsRead offset:0 atIndex:0];
    [argumentEncoder setIndirectCommandBuffer:icb atIndex:1];

    RenderBundleICBWithResources* renderBundle = [[RenderBundleICBWithResources alloc] initWithICB:icb containerBuffer:container pipelineState:renderPipelineState depthStencilState:depthStencilState cullMode:cullMode frontFace:frontFace depthClipMode:depthClipMode depthBias:depthBias depthBiasSlopeScale:depthBiasSlopeScale depthBiasClamp:depthBiasClamp fragmentDynamicOffsetsBuffer:fragmentDynamicOffsetsBuffer fragmentDynamicOffsetsHeaderOffsets:&fragmentDynamicOffsetsHeaderOffsets pipeline:pipeline minVertexCounts:&vertexCountContainer indirectDraws:&indirectDrawContainer outOfBoundsReadFlag:outOfBoundsRead];

    vertexCountContainer.clear();
    indirectDrawContainer.clear();
    fragmentDynamicOffsetsHeaderOffsets.clear();

    return renderBundle;
}

RefPtr<WebGPU::RenderBundleEncoder> Device::createRenderBundleEncoder(const WebGPU::RenderBundleEncoderDescriptor& descriptor)
{
    if (!isValid())
        return RenderBundleEncoder::createInvalid(*this, @"createRenderBundleEncoder: invalid device");

    MTLIndirectCommandBufferDescriptor *icbDescriptor = [MTLIndirectCommandBufferDescriptor new];
    icbDescriptor.inheritBuffers = NO;
    icbDescriptor.inheritPipelineState = NO;
    icbDescriptor.maxFragmentBufferBindCount = 1;

    uint32_t bytesPerSample = 0;
    const auto maxColorAttachmentBytesPerSample = limits().maxColorAttachmentBytesPerSample;

    if (descriptor.colorFormats.size() > limits().maxColorAttachments) {
        NSString* error = [NSString stringWithFormat:@"descriptor.colorFormatCount(%zu) > limits().maxColorAttachments(%u)", descriptor.colorFormats.size(), limits().maxColorAttachments];
        generateAValidationError(error);
        return RenderBundleEncoder::createInvalid(*this, error);
    }
    for (auto [ i, apiTextureFormat ] : indexedRange(descriptor.colorFormats)) {
        if (!apiTextureFormat)
            continue;
        auto textureFormat = *apiTextureFormat;
        if (!Texture::isColorRenderableFormat(textureFormat, *this)) {
            NSString* error = [NSString stringWithFormat:@"createRenderBundleEncoder - colorAttachment[%zu] with format %s is not renderable", i, Texture::formatToString(textureFormat).characters()];
            generateAValidationError(error);
            return RenderBundleEncoder::createInvalid(*this, error);
        }
        bytesPerSample = roundUpToMultipleOfNonPowerOfTwo(Texture::renderTargetPixelByteAlignment(textureFormat), bytesPerSample);
        bytesPerSample += Texture::renderTargetPixelByteCost(textureFormat);
        if (bytesPerSample > maxColorAttachmentBytesPerSample) {
            NSString* error = @"createRenderBundleEncoder - bytesPerSample > maxColorAttachmentBytesPerSample";
            generateAValidationError(error);
            return RenderBundleEncoder::createInvalid(*this, error);
        }
    }

    if (auto apiDepthStencilFormat = descriptor.depthStencilFormat) {
        auto depthStencilFormat = *apiDepthStencilFormat;
        if (!Texture::isDepthOrStencilFormat(depthStencilFormat)) {
            NSString* error = [NSString stringWithFormat:@"createRenderBundleEncoder - provided depthStencilFormat %s is not a depth or stencil format", Texture::formatToString(depthStencilFormat).characters()];
            generateAValidationError(error);
            return RenderBundleEncoder::createInvalid(*this, error);
        }
    } else if (descriptor.colorFormats.empty()) {
        NSString* error = @"createRenderBundleEncoder - zero color and depth-stencil formats provided";
        generateAValidationError(error);
        return RenderBundleEncoder::createInvalid(*this, error);
    }

    return RenderBundleEncoder::create(icbDescriptor, descriptor, *this);
}

RenderBundleEncoder::RenderBundleEncoder(MTLIndirectCommandBufferDescriptor *indirectCommandBufferDescriptor, const WebGPU::RenderBundleEncoderDescriptor& descriptor, Device& device)
    : m_device(device)
    , m_icbDescriptor(indirectCommandBufferDescriptor)
    , m_resources([NSMapTable strongToStrongObjectsMapTable])
    , m_vertexBuffers(m_device->maxBuffersPlusVertexBuffersForVertexStage() + 1)
    , m_fragmentBuffers(m_device->maxBuffersForFragmentStage() + 1)
    , m_colorFormats(descriptor.colorFormats)
    , m_depthStencilFormat(descriptor.depthStencilFormat)
    , m_sampleCount(descriptor.sampleCount)
    , m_depthReadOnly(descriptor.depthReadOnly)
    , m_stencilReadOnly(descriptor.stencilReadOnly)
{
    m_icbArray = [NSMutableArray array];
    m_bindGroupDynamicOffsets = BindGroupDynamicOffsetsContainer();
    // The ICB path stores the ICB in an argument buffer and writes its render_command slots from a
    // shader, both of which require argument buffers tier 2. Fall back to command replay otherwise.
    if (!m_device->supportsIndirectCommandBuffersInArgumentBuffers())
        m_requiresCommandReplay = true;
#if ENABLE(WEBGPU_ALWAYS_USE_ICB_REPLAY)
    m_requiresCommandReplay = true;
#endif
}

RenderBundleEncoder::RenderBundleEncoder(Device& device, NSString* errorString)
    : m_device(device)
    , m_lastErrorString(errorString)
{
}

void RenderBundleEncoder::makeInvalid(NSString* errorString)
{
    m_indirectCommandBuffer = nil;
    m_icbDescriptor = nil;
    m_resources = nil;
    m_lastErrorString = errorString;
    m_icbArray = nil;
    if (RefPtr renderPassEncoder = m_renderPassEncoder.get())
        renderPassEncoder->makeInvalid(errorString);
}

void RenderBundleEncoder::makeInvalid(RefPtr<StringImpl>&& error)
{
    makeInvalid(createNSString(error).get());
}

RenderBundleEncoder::~RenderBundleEncoder() = default;

bool RenderBundleEncoder::replayingCommands() const
{
    return m_replayingCommands || m_renderPassEncoder.get() || m_currentCommand || m_indirectCommandBuffer;
}

id<MTLIndirectRenderCommand> RenderBundleEncoder::currentRenderCommand()
{
    if (RefPtr renderPassEncoder = m_renderPassEncoder.get())
        return (id<MTLIndirectRenderCommand>)renderPassEncoder->renderCommandEncoder();

    if (m_currentCommand)
        return m_currentCommand;

    ASSERT(!m_indirectCommandBuffer || m_currentCommandIndex < m_indirectCommandBuffer.size);
    m_currentCommand = m_currentCommandIndex < m_indirectCommandBuffer.size ? [m_indirectCommandBuffer indirectRenderCommandAtIndex:m_currentCommandIndex] : nil;
    return m_currentCommand;
}

static bool isResourceDestroyed(const BindGroupEntryUsageData::Resource& resource)
{
    return WTF::switchOn(resource, [](const RefPtr<Buffer>& buffer) {
        return buffer && buffer->isDestroyed();
    }, [](const RefPtr<const Texture>& texture) {
        return texture && texture->isDestroyed() && !texture->isCanvasBacking();
    }, [](const RefPtr<const TextureView>& textureView) {
        return textureView && textureView->isDestroyed() && !textureView->apiParentTexture().isCanvasBacking();
    }, [](const RefPtr<const ExternalTexture>& externalTexture) {
        return externalTexture && externalTexture->isDestroyed();
    });
}

bool RenderBundleEncoder::addResource(RenderBundle::ResourcesContainer* resources, id<MTLResource> mtlResource, ResourceUsageAndRenderStage *resource)
{
    RefPtr renderPassEncoder = m_renderPassEncoder.get();
    if (renderPassEncoder) {
        if (resource.renderStages && mtlResource)
            [renderPassEncoder->renderCommandEncoder() useResource:mtlResource usage:resource.usage stages:resource.renderStages];
        ASSERT(resource.entryUsage.hasExactlyOneBitSet());
        renderPassEncoder->addResourceToActiveResources(resource.resource, resource.entryUsage);
        renderPassEncoder->setCommandEncoder(resource.resource);
        return renderPassEncoder->renderCommandEncoder();
    }

    if (isResourceDestroyed(resource.resource)) {
        m_makeSubmitInvalid = true;
        return true;
    }

    if (ResourceUsageAndRenderStage *existingResource = [resources objectForKey:mtlResource]) {
        existingResource.usage |= resource.usage;
        existingResource.renderStages |= resource.renderStages;
        existingResource.entryUsage |= resource.entryUsage;
        existingResource.binding = resource.binding;
        [existingResource addAdditionalResource:BindGroupEntryUsageData { .usage = resource.entryUsage, .binding = resource.binding, .resource = resource.resource }];
    } else
        [resources setObject:resource forKey:mtlResource];

    return true;
}

bool RenderBundleEncoder::addResource(RenderBundle::ResourcesContainer* container, id<MTLResource> mtlResource, MTLRenderStages stage)
{
    RefPtr<Buffer> placeholderBuffer;
    return addResource(container, mtlResource, stage, placeholderBuffer);
}

bool RenderBundleEncoder::addResource(RenderBundle::ResourcesContainer* resources, id<MTLResource> mtlResource, MTLRenderStages stage, const BindGroupEntryUsageData::Resource& resource)
{
    RefPtr renderPassEncoder = m_renderPassEncoder.get();
    if (renderPassEncoder && mtlResource) {
        id<MTLRenderCommandEncoder> renderCommandEncoder = renderPassEncoder->renderCommandEncoder();
        [renderCommandEncoder useResource:mtlResource usage:MTLResourceUsageRead stages:stage];
        return !!renderCommandEncoder;
    }

    return addResource(resources, mtlResource, [[ResourceUsageAndRenderStage alloc] initWithUsage:MTLResourceUsageRead renderStages:stage entryUsage:BindGroupEntryUsage::Input binding:BindGroupEntryUsageData::invalidBindingIndex resource:resource]);
}

template<typename T>
static std::span<T> makeSpanFromBuffer(id<MTLBuffer> buffer, size_t byteOffset = 0)
{
    auto bufferLength = buffer.length;
    if (bufferLength < byteOffset || (bufferLength - byteOffset < sizeof(T))) [[unlikely]]
        return { };

    return unsafeMakeSpan(static_cast<T*>(buffer.contents), (bufferLength - byteOffset) / sizeof(T));
}

static void initializeFragmentDynamicOffsetsHeader(id<MTLBuffer> buffer, size_t index, float minDepth, float maxDepth, uint32_t sampleMask)
{
    static_assert(sizeof(float) == sizeof(uint32_t));
    auto floats = makeSpanFromBuffer<float>(buffer).subspan(index, RenderBundleEncoder::startIndexForFragmentDynamicOffsets);
    auto words = makeSpanFromBuffer<uint32_t>(buffer).subspan(index, RenderBundleEncoder::startIndexForFragmentDynamicOffsets);
    floats[0] = minDepth;
    floats[1] = maxDepth;
    words[2] = sampleMask;
}

bool RenderBundleEncoder::executePreDrawCommands(bool needsValidationLayerWorkaround, bool passWasSplit, uint32_t firstInstance, uint32_t instanceCount)
{
    if (!isValid())
        return false;

    if (checkedSum<uint64_t>(instanceCount, firstInstance) > std::numeric_limits<uint32_t>::max())
        return false;

    auto vertexDynamicOffset = m_vertexDynamicOffset;
    auto fragmentDynamicOffset = m_fragmentDynamicOffset;
    RefPtr pipeline = m_pipeline.get();
    if (!pipeline) {
        makeInvalid(@"Pipeline was not set prior to draw command");
        return false;
    }

    if (!pipeline->isValid()) {
        makeInvalid(@"pipeline is not valid prior to draw");
        return false;
    }

    Ref pipelineLayout = pipeline->pipelineLayout();
    auto requiredImmediateSlots = pipeline->requiredImmediateSlots();
    if ((m_setImmediateSlots & requiredImmediateSlots) != requiredImmediateSlots) {
        makeInvalid(@"Missing required immediate data slots prior to draw");
        return false;
    }

    uint64_t currentImmediateOffset = m_immediateBufferOffset;
    if (pipeline->usesVertexImmediates() || pipeline->usesFragmentImmediates()) {
        // Metal requires 256-byte offset alignment when binding a constant address space buffer slice.
        static constexpr uint64_t immediateBufferOffsetAlignment = 256;
        auto immediateOffsetSum = checkedSum<uint64_t>(m_immediateBufferOffset, immediateBufferOffsetAlignment);
        if (immediateOffsetSum.hasOverflowed()) {
            makeInvalid(@"Invalid immediateBufferOffset");
            return false;
        }
        m_immediateBufferOffset = immediateOffsetSum.value();
    }

    auto vertexDynamicOffsetSum = checkedSum<uint64_t>(m_vertexDynamicOffset, sizeof(uint32_t) * pipelineLayout->sizeOfVertexDynamicOffsets());
    if (vertexDynamicOffsetSum.hasOverflowed()) {
        makeInvalid(@"Invalid vertexDynamicOffset");
        return false;
    }
    m_vertexDynamicOffset = vertexDynamicOffsetSum.value();

    auto fragmentDynamicOffsetCount = pipelineLayout->sizeOfFragmentDynamicOffsets();
    bool needsFragmentDynamicOffsetsSlice = fragmentDynamicOffsetCount || pipeline->sampleMask() != defaultSampleMask;
    auto fragmentDynamicOffsetSum = checkedSum<uint64_t>(m_fragmentDynamicOffset, needsFragmentDynamicOffsetsSlice ? sizeof(uint32_t) * (RenderBundleEncoder::startIndexForFragmentDynamicOffsets + fragmentDynamicOffsetCount) : 0);
    if (fragmentDynamicOffsetSum.hasOverflowed()) {
        makeInvalid(@"Invalid fragmentDynamicOffset");
        return false;
    }
    m_fragmentDynamicOffset = fragmentDynamicOffsetSum.value();
    if (!needsFragmentDynamicOffsetsSlice)
        fragmentDynamicOffset = 0;

    if (needsValidationLayerWorkaround) {
        pipeline = pipeline->recomputeLastStrideAsStride();
        m_currentPipelineState = pipeline->icbRenderPipelineState();
    }

    if (!m_currentPipelineState)
        return false;

    id<MTLIndirectRenderCommand> icbCommand = currentRenderCommand();
    if (!icbCommand)
        return true;

    RefPtr renderPassEncoder = m_renderPassEncoder.get();
    if (renderPassEncoder && passWasSplit) {
        id<MTLRenderCommandEncoder> commandEncoder = renderPassEncoder->renderCommandEncoder();
        if (id<MTLRenderPipelineState> renderPipeline = m_currentPipelineState)
            [commandEncoder setRenderPipelineState:renderPipeline];
        if (id<MTLDepthStencilState> depthStencilState = m_depthStencilState)
            [commandEncoder setDepthStencilState:depthStencilState];

        [commandEncoder setCullMode:m_cullMode];
        [commandEncoder setFrontFacingWinding:m_frontFace];
        [commandEncoder setDepthClipMode:m_depthClipMode];
        [commandEncoder setDepthBias:m_depthBias slopeScale:m_depthBiasSlopeScale clamp:m_depthBiasClamp];

        for (auto& [groupIndex, bindGroup] : m_bindGroups) {
            for (const auto& resource : bindGroup->resources()) {
                ASSERT(resource.mtlResources.size() == resource.resourceUsages.size());
                for (size_t i = 0, resourceCount = resource.resourceUsages.size(); i < resourceCount; ++i) {
                    if (resource.renderStages && resource.mtlResources[i])
                        [renderPassEncoder->renderCommandEncoder() useResource:resource.mtlResources[i] usage:resource.usage stages:resource.renderStages];
                }
            }
        }
    }

    for (auto& [groupIndex, bindGroup] : m_bindGroups) {
        Ref group = bindGroup;
        RefPtr pipelineOptionalBindGroupLayout = pipelineLayout->optionalBindGroupLayout(groupIndex);
        const Vector<uint32_t>* dynamicOffsets = nullptr;
        if (m_bindGroupDynamicOffsets) {
            if (auto it = m_bindGroupDynamicOffsets->find(groupIndex); it != m_bindGroupDynamicOffsets->end())
                dynamicOffsets = &it->value;
        }
        if (NSString* error = errorValidatingBindGroup(group, pipeline->minimumBufferSizes(groupIndex), dynamicOffsets)) {
            makeInvalid(error);
            return false;
        }

        if (group->makeSubmitInvalid(ShaderStage::Vertex, pipelineOptionalBindGroupLayout.get()) || group->makeSubmitInvalid(ShaderStage::Fragment, pipelineOptionalBindGroupLayout.get()))
            m_makeSubmitInvalid = true;
    }

    if (NSString* error = pipeline->pipelineLayout().errorValidatingBindGroupCompatibility(m_bindGroups)) {
        makeInvalid(error);
        return false;
    }

    if (NSString* error = errorValidatingDraw()) {
        makeInvalid(error);
        return false;
    }

    if (m_currentPipelineState)
        [icbCommand setRenderPipelineState:m_currentPipelineState];

    for (size_t i = 0, sz = m_vertexBuffers.size(); i < sz; ++i) {
        if (m_vertexBuffers[i].buffer) {
            if (m_vertexBuffers[i].offset < m_vertexBuffers[i].buffer.length)
                [icbCommand setVertexBuffer:m_vertexBuffers[i].buffer offset:m_vertexBuffers[i].offset atIndex:i];
            else if (m_vertexBuffers[i].size) {
                makeInvalid(@"attempting to set non-zero sized buffer");
                return false;
            } else
                [icbCommand setVertexBuffer:m_device->placeholderBuffer() offset:0 atIndex:i];
        }
    }

    for (size_t i = 0, sz = m_fragmentBuffers.size(); i < sz; ++i) {
        if (m_fragmentBuffers[i].buffer)
            [icbCommand setFragmentBuffer:m_fragmentBuffers[i].buffer offset:m_fragmentBuffers[i].offset atIndex:i];
    }

    if (m_dynamicOffsetsFragmentBuffer && needsFragmentDynamicOffsetsSlice) {
        initializeFragmentDynamicOffsetsHeader(m_dynamicOffsetsFragmentBuffer, fragmentDynamicOffset / sizeof(uint32_t), m_minDepth, m_maxDepth, m_sampleMask);
        // updateMinMaxDepths always patches offset 0, and replaying into a pass never hands this list to an ICB to be cleared.
        if (fragmentDynamicOffset && !renderPassEncoder)
            m_fragmentDynamicOffsetsHeaderOffsets.append(fragmentDynamicOffset);
    }

    // Each draw has its own slice of the dynamic offset buffers, so write the offsets of every bound
    // group, not only of the groups set since the previous draw.
    if (m_bindGroupDynamicOffsets) {
        auto vertexDynamicOffsetInElements = vertexDynamicOffset / sizeof(uint32_t);
        auto fragmentDynamicOffsetInElements = fragmentDynamicOffset / sizeof(uint32_t);
        for (auto& kvp : *m_bindGroupDynamicOffsets) {
            Ref pipelineLayout = pipeline->pipelineLayout();
            auto bindGroupIndex = kvp.key;

            if (m_dynamicOffsetsVertexBuffer) {
                auto dynamicOffsetsVertexBuffer = makeSpanFromBuffer<uint32_t>(m_dynamicOffsetsVertexBuffer);
                auto vertexBufferContentsSpan = dynamicOffsetsVertexBuffer.subspan(vertexDynamicOffsetInElements);
                if (!pipelineLayout->updateVertexOffsets(bindGroupIndex, kvp.value, vertexBufferContentsSpan)) {
                    makeInvalid(@"Incorrect data for vertexBuffer");
                    return false;
                }
            }

            if (m_dynamicOffsetsFragmentBuffer && fragmentDynamicOffsetCount) {
                auto dynamicOffsetsFragmentBuffer = makeSpanFromBuffer<uint32_t>(m_dynamicOffsetsFragmentBuffer);
                auto fragmentBufferContents = dynamicOffsetsFragmentBuffer.subspan(fragmentDynamicOffsetInElements + RenderBundleEncoder::startIndexForFragmentDynamicOffsets);
                if (!pipelineLayout->updateFragmentOffsets(bindGroupIndex, kvp.value, fragmentBufferContents)) {
                    makeInvalid(@"Incorrect data for fragmentBuffer");
                    return false;
                }
            }
        }
    }

    if (m_dynamicOffsetsVertexBuffer && vertexDynamicOffset < m_dynamicOffsetsVertexBuffer.length)
        [icbCommand setVertexBuffer:m_dynamicOffsetsVertexBuffer offset:vertexDynamicOffset atIndex:m_device->maxBuffersPlusVertexBuffersForVertexStage()];

    if (m_dynamicOffsetsFragmentBuffer && fragmentDynamicOffset < m_dynamicOffsetsFragmentBuffer.length) {
        RELEASE_ASSERT(m_fragmentBuffers.size());
        auto fragmentDynamicOffsetsBufferIndex = m_fragmentBuffers.size() - 1;
        if (renderPassEncoder) {
            // A replayed draw copies what it reads rather than binding the buffer, which is written again after the draw.
            std::array<uint32_t, startIndexForFragmentDynamicOffsets> header { std::bit_cast<uint32_t>(m_minDepth), std::bit_cast<uint32_t>(m_maxDepth), m_sampleMask };
            std::span<const uint8_t> bytes = fragmentDynamicOffsetCount
                ? makeSpanFromBuffer<uint8_t>(m_dynamicOffsetsFragmentBuffer).subspan(fragmentDynamicOffset, sizeof(uint32_t) * (startIndexForFragmentDynamicOffsets + fragmentDynamicOffsetCount))
                : asByteSpan(std::span { header });
            [renderPassEncoder->renderCommandEncoder() setFragmentBytes:bytes.data() length:bytes.size() atIndex:fragmentDynamicOffsetsBufferIndex];
        } else
            [icbCommand setFragmentBuffer:m_dynamicOffsetsFragmentBuffer offset:fragmentDynamicOffset atIndex:fragmentDynamicOffsetsBufferIndex];
    }

    if (pipeline->usesVertexImmediates() || pipeline->usesFragmentImmediates()) {
        if (renderPassEncoder) {
            if (pipeline->usesVertexImmediates())
                [renderPassEncoder->renderCommandEncoder() setVertexBytes:m_immediateData.data() length:m_immediateData.size() atIndex:m_device->maxBuffersPlusVertexBuffersForVertexStage() + 1];
            if (pipeline->usesFragmentImmediates())
                [renderPassEncoder->renderCommandEncoder() setFragmentBytes:m_immediateData.data() length:m_immediateData.size() atIndex:m_device->maxBuffersForFragmentStage() + 1];
        } else if (m_immediatesBuffer && currentImmediateOffset + m_immediateData.size() <= m_immediatesBuffer.length) {
            memcpySpan(makeSpanFromBuffer<uint8_t>(m_immediatesBuffer).subspan(currentImmediateOffset, m_immediateData.size()), std::span<const uint8_t> { m_immediateData });
            if (pipeline->usesVertexImmediates())
                [icbCommand setVertexBuffer:m_immediatesBuffer offset:currentImmediateOffset atIndex:m_device->maxBuffersPlusVertexBuffersForVertexStage() + 1];
            if (pipeline->usesFragmentImmediates())
                [icbCommand setFragmentBuffer:m_immediatesBuffer offset:currentImmediateOffset atIndex:m_device->maxBuffersForFragmentStage() + 1];
        } else {
            ASSERT_NOT_REACHED();
            makeInvalid(@"Immediate data buffer out of bounds");
            return false;
        }
    }

    return true;
}

void RenderBundleEncoder::drawIndirect(WebGPU::Buffer& indirectBuffer, uint64_t indirectOffset)
{
    encodeDrawIndirect(downcast<Buffer>(indirectBuffer), indirectOffset);
}

void RenderBundleEncoder::drawIndexedIndirect(WebGPU::Buffer& indirectBuffer, uint64_t indirectOffset)
{
    encodeDrawIndexedIndirect(downcast<Buffer>(indirectBuffer), indirectOffset);
}

void RenderBundleEncoder::setPipeline(const WebGPU::RenderPipeline& pipeline)
{
    setPipeline(downcast<RenderPipeline>(pipeline));
}

void RenderBundleEncoder::setIndexBuffer(WebGPU::Buffer& buffer, WebGPU::IndexFormat format, uint64_t offset, std::optional<uint64_t> size)
{
    setIndexBuffer(downcast<Buffer>(buffer), format, offset, size);
}

void RenderBundleEncoder::setVertexBuffer(uint32_t slot, WebGPU::Buffer* buffer, uint64_t offset, std::optional<uint64_t> size)
{
    setVertexBuffer(slot, downcast<Buffer>(buffer), offset, size);
}

void RenderBundleEncoder::setBindGroup(uint32_t groupIndex, const WebGPU::BindGroup* group, std::optional<std::span<const uint32_t>> dynamicOffsets)
{
    setBindGroup(groupIndex, downcast<BindGroup>(group), dynamicOffsets);
}

void RenderBundleEncoder::setImmediates(uint32_t rangeOffset, std::span<const uint8_t> data)
{
    RETURN_IF_FINISHED();

    auto endOffset = checkedSum<uint64_t>(rangeOffset, data.size());
    if ((rangeOffset % 4) || (data.size() % 4) || endOffset.hasOverflowed() || endOffset.value() > m_device->limits().maxImmediateSize) {
        makeInvalid(@"GPURenderBundleEncoder.setImmediates: invalid rangeOffset or contentSize");
        return;
    }

    if (data.size()) {
        memcpySpan(std::span { m_immediateData }.subspan(rangeOffset, data.size()), data);
        for (size_t slot = rangeOffset / 4, endSlot = endOffset.value() / 4; slot < endSlot; ++slot)
            m_setImmediateSlots |= (1ull << slot);
    }

    if (!replayingCommands()) {
        recordCommand([rangeOffset, ownedData = Vector<uint8_t> { data }, protectedThis = protect(*this)] {
            protectedThis->setImmediates(rangeOffset, borrow(ownedData)->span());
            return false;
        });
    }
}

RenderBundleEncoder::FinalizeRenderCommand RenderBundleEncoder::encodeDraw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance)
{
    RETURN_IF_FINISHED_RENDER_COMMAND();
    bool needsValidationLayerWorkaround;
    computeMininumVertexInstanceCount(needsValidationLayerWorkaround);
    if (!executePreDrawCommands(needsValidationLayerWorkaround, false, firstInstance, instanceCount))
        return finalizeRenderCommand();
    if (id<MTLIndirectRenderCommand> icbCommand = currentRenderCommand()) {
        if (!m_makeSubmitInvalid && vertexCount && instanceCount)
            [icbCommand drawPrimitives:m_primitiveType vertexStart:firstVertex vertexCount:vertexCount instanceCount:instanceCount baseInstance:firstInstance];
    } else {
        if (!runVertexBufferValidation(vertexCount, instanceCount, firstVertex, firstInstance))
            return finalizeRenderCommand();

        // A draw with a zero vertex or instance count still has to be validated, so record it like
        // any other draw and skip only the encoded command when it is replayed.
        recordCommand([vertexCount, instanceCount, firstVertex, firstInstance, protectedThis = protect(*this)] {
            protectedThis->encodeDraw(vertexCount, instanceCount, firstVertex, firstInstance);
            return true;
        });
    }

    return finalizeRenderCommand(MTLIndirectCommandTypeDraw);
}

uint32_t RenderBundleEncoder::maxVertexBufferIndex() const
{
    return m_maxVertexBufferSlot;
}

uint32_t RenderBundleEncoder::maxBindGroupIndex() const
{
    return m_maxBindGroupSlot;
}

NSString* RenderBundleEncoder::errorValidatingDraw() const
{
    RefPtr pipeline = m_pipeline.get();
    if (!pipeline)
        return @"pipeline is not set";

    auto& requiredBufferIndices = pipeline->requiredBufferIndices();
    for (auto& [bufferIndex, _] : requiredBufferIndices) {
        if (!m_utilizedBufferIndices.contains(bufferIndex))
            return [NSString stringWithFormat:@"Buffer index[%u] is missing", bufferIndex];
    }

    auto bindGroupSpaceUsedPlusVertexBufferSpaceUsed = checkedSum<uint32_t>(maxBindGroupIndex(), 1, maxVertexBufferIndex(), 1);
    if (bindGroupSpaceUsedPlusVertexBufferSpaceUsed.hasOverflowed() || bindGroupSpaceUsedPlusVertexBufferSpaceUsed.value() > m_device->limits().maxBindGroupsPlusVertexBuffers)
        return @"Too many bind groups and vertex buffers used";

    return nil;
}

NSString* RenderBundleEncoder::errorValidatingStripIndexFormat() const
{
    RefPtr pipeline = m_pipeline.get();
    if (!pipeline)
        return nil;

    auto topology = pipeline->primitiveTopology();
    if (topology != WebGPU::PrimitiveTopology::LineStrip && topology != WebGPU::PrimitiveTopology::TriangleStrip)
        return nil;

    if (m_indexType != pipeline->stripIndexFormat())
        return @"Primitive topology mismatch with render pipeline";

    return nil;
}

NSString* RenderBundleEncoder::errorValidatingDrawIndexed() const
{
    RefPtr pipeline = m_pipeline.get();
    RELEASE_ASSERT(pipeline);
    if (!pipeline->requiredBufferIndices().size())
        return nil;

    if (!m_indexBuffer)
        return @"Index buffer is not set";

    return errorValidatingStripIndexFormat();
}

RenderBundleEncoder::FinalizeRenderCommand RenderBundleEncoder::finalizeRenderCommand(MTLIndirectCommandType commandTypes)
{
    m_icbDescriptor.commandTypes |= commandTypes;
    ++m_currentCommandIndex;

    return finalizeRenderCommand();
}

RenderBundleEncoder::FinalizeRenderCommand RenderBundleEncoder::finalizeRenderCommand()
{
    m_currentCommand = nil;

    // Every ICB is allocated at its final size, at most maxCommandCount, so a full ICB ends here.
    if (isValid() && m_indirectCommandBuffer && m_currentCommandIndex >= m_indirectCommandBuffer.size && !m_requiresCommandReplay)
        splitICB();

    return FinalizeRenderCommand { };
}

bool RenderBundleEncoder::runIndexBufferValidation(uint32_t firstInstance, uint32_t instanceCount)
{
    RefPtr pipeline = m_pipeline.get();
    if (!pipeline || !m_indexBuffer) {
        makeInvalid(@"Missing pipeline before draw command");
        return false;
    }

    auto checkedStrideCount = checkedSum<NSUInteger>(firstInstance, instanceCount);
    if (checkedStrideCount.hasOverflowed())
        return false;

    auto strideCount = checkedStrideCount.value();
    if (!strideCount)
        return true;

    auto& requiredBufferIndices = pipeline->requiredBufferIndices();
    Borrow vertexBuffers { m_vertexBuffers };
    for (auto& [bufferIndex, bufferData] : requiredBufferIndices) {
        RELEASE_ASSERT(bufferIndex < vertexBuffers->size());
        auto& vertexBuffer = vertexBuffers[bufferIndex];
        auto bufferSize = vertexBuffer.size;
        auto stride = bufferData.stride;
        auto lastStride = bufferData.lastStride;
        if (bufferData.stepMode == WebGPU::VertexStepMode::Instance) {
            auto product = checkedProduct<NSUInteger>(strideCount - 1, stride);
            if (product.hasOverflowed())
                return false;
            auto sum = checkedSum<NSUInteger>(product.value(), lastStride);
            if (sum.hasOverflowed())
                return false;

            if (sum.value() > bufferSize) {
                makeInvalid([NSString stringWithFormat:@"(RenderBundle) Buffer[%d] fails: (strideCount(%lu) - 1) * stride(%llu) + lastStride(%llu) > bufferSize(%llu), metalBufferLength(%lu)", bufferIndex, static_cast<unsigned long>(strideCount), stride, lastStride, bufferSize, static_cast<unsigned long>(vertexBuffer.buffer.length)]);
                return false;
            }
        }
    }

    return true;
}

bool RenderBundleEncoder::runVertexBufferValidation(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance)
{
    RefPtr pipeline = m_pipeline.get();
    if (!pipeline) {
        makeInvalid(@"Missing pipeline before draw command");
        return false;
    }

    if (checkedSum<uint32_t>(firstVertex, vertexCount).hasOverflowed()) {
        makeInvalid(@"Overflow in vertex count + firstVertex");
        return false;
    }

    auto& requiredBufferIndices = pipeline->requiredBufferIndices();
    Borrow vertexBuffers { m_vertexBuffers };
    for (auto& [bufferIndex, bufferData] : requiredBufferIndices) {
        Checked<uint64_t, WTF::RecordOverflow> strideCount = 0;
        switch (bufferData.stepMode) {
        case WebGPU::VertexStepMode::Vertex:
            strideCount = checkedSum<uint32_t>(firstVertex, vertexCount);
            if (strideCount.hasOverflowed()) {
                makeInvalid(@"StrideCount invalid");
                return false;
            }
            break;
        case WebGPU::VertexStepMode::Instance:
            strideCount = checkedSum<uint32_t>(firstInstance, instanceCount);
            if (strideCount.hasOverflowed()) {
                makeInvalid(@"StrideCount invalid");
                return false;
            }
            break;
        default:
            break;
        }
        if (!strideCount.value())
            continue;

        if (bufferIndex >= m_vertexBuffers.size()) {
            makeInvalid([NSString stringWithFormat:@"vertex buffer validation failed as vertex buffer %d was not set", bufferIndex]);
            return false;
        }
        auto& vertexBuffer = vertexBuffers[bufferIndex];
        auto bufferSize = vertexBuffer.size;
        auto strideSize = checkedProduct<uint64_t>((strideCount.value() - 1), bufferData.stride);
        auto requiredSize = checkedSum<uint64_t>(strideSize.value(), bufferData.lastStride);
        if (strideSize.hasOverflowed() || requiredSize.hasOverflowed() ||  requiredSize.value() > bufferSize) {
            makeInvalid([NSString stringWithFormat:@"Buffer[%d] fails: (strideCount(%llu) - 1) * bufferData.stride(%llu) + bufferData.lastStride(%llu) > bufferSize(%llu)", bufferIndex, strideCount.value(), bufferData.stride,  bufferData.lastStride, bufferSize]);
            return false;
        }
    }

    return true;
}

std::pair<uint32_t, uint32_t> RenderBundleEncoder::computeMininumVertexInstanceCount(bool& needsValidationLayerWorkaround) const
{
    RefPtr pipeline = m_pipeline.get();
    return RenderPassEncoder::computeMininumVertexInstanceCount(pipeline.get(), needsValidationLayerWorkaround, ^(uint32_t bufferIndex) {
        return bufferIndex < m_vertexBuffers.size() ? m_vertexBuffers[bufferIndex].size : 0;
    });
}

bool RenderBundleEncoder::storeVertexBufferCountsForValidation(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t baseVertex, uint32_t firstInstance, MTLIndexType indexType, NSUInteger indexBufferOffsetInBytes)
{
    if (m_renderPassEncoder.get())
        return true;

    id<MTLBuffer> indexBuffer = m_indexBuffer.get() ? m_indexBuffer->buffer() : nil;
    id<MTLIndirectRenderCommand> icbCommand = currentRenderCommand();
    if (!icbCommand || !indexBuffer || m_indexBuffer->isDestroyed())
        return false;

    bool needsValidationLayerWorkaround;
    auto indexSizeInBytes = (m_indexType == MTLIndexTypeUInt16 ? sizeof(uint16_t) : sizeof(uint32_t));
    auto elementCount = indexBuffer.length / indexSizeInBytes;
    RELEASE_ASSERT(elementCount);

    auto [minVertexCount, minInstanceCount] = computeMininumVertexInstanceCount(needsValidationLayerWorkaround);
    m_minVertexCountForDrawCommand.add(m_currentCommandIndex, IndexBufferAndIndexData {
        .indexBuffer = m_indexBuffer,
        .indexType = indexType,
        .indexBufferOffsetInBytes = indexBufferOffsetInBytes,
        .indexData = IndexData {
            .renderCommand = m_currentCommandIndex,
            .minVertexCount = minVertexCount,
            .minInstanceCount = minInstanceCount,
            .bufferGpuAddress = indexBuffer.gpuAddress,
            .indexBufferElementCountMinusOne = static_cast<uint32_t>(elementCount - 1),
            .indexCount = indexCount,
            .instanceCount = instanceCount,
            .firstIndex = firstIndex,
            .baseVertex = baseVertex,
            .firstInstance = firstInstance,
            .primitiveType = static_cast<decltype(IndexData::primitiveType)>(m_primitiveType),
        }
    });
    return true;
}

RenderBundleEncoder::FinalizeRenderCommand RenderBundleEncoder::encodeDrawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t baseVertex, uint32_t firstInstance)
{
    RETURN_IF_FINISHED_RENDER_COMMAND();

    // Checked here rather than only in errorValidatingDrawIndexed() below, which the ICB path skips.
    if (NSString* error = errorValidatingStripIndexFormat()) {
        makeInvalid(error);
        return finalizeRenderCommand();
    }

    auto indexSizeInBytes = (m_indexType == MTLIndexTypeUInt16 ? sizeof(uint16_t) : sizeof(uint32_t));
    auto firstIndexOffsetInBytes = checkedProduct<size_t>(firstIndex, indexSizeInBytes);
    auto indexBufferOffsetInBytes = checkedSum<size_t>(m_indexBufferOffset, firstIndexOffsetInBytes);
    if (indexBufferOffsetInBytes.hasOverflowed() || firstIndexOffsetInBytes.hasOverflowed())
        return finalizeRenderCommand();

    id<MTLBuffer> indexBuffer = m_indexBuffer ? m_indexBuffer->buffer() : nil;
    RenderPassEncoder::IndexCall useIndirectCall { RenderPassEncoder::IndexCall::Draw };
    id<MTLBuffer> indirectBuffer = nil;
    uint64_t indirectBufferOffset = 0;
    RefPtr renderPassEncoder = m_renderPassEncoder.get();
    bool needsValidationLayerWorkaround = false;
    bool passWasSplit = false;
    if (renderPassEncoder) {
        auto [minVertexCount, minInstanceCount] = computeMininumVertexInstanceCount(needsValidationLayerWorkaround);
        auto result = RenderPassEncoder::clampIndexBufferToValidValues(indexCount, instanceCount, baseVertex, firstInstance, m_indexType, indexBufferOffsetInBytes, protect(m_indexBuffer).get(), minVertexCount, minInstanceCount, *renderPassEncoder, m_device.get(), m_sampleCount, m_primitiveType);
        useIndirectCall = result.result;
        indirectBuffer = result.buffer;
        indirectBufferOffset = result.offset;
        if (useIndirectCall == RenderPassEncoder::IndexCall::IndirectDraw || useIndirectCall == RenderPassEncoder::IndexCall::CachedIndirectDraw)
            passWasSplit = renderPassEncoder->splitRenderPass();
    }

    if (!executePreDrawCommands(needsValidationLayerWorkaround, passWasSplit, firstInstance, instanceCount))
        return finalizeRenderCommand();

    auto indexCountTimesSizeInBytes = checkedProduct<size_t>(indexCount, indexSizeInBytes);
    if (id<MTLIndirectRenderCommand> icbCommand = currentRenderCommand()) {
        if (!storeVertexBufferCountsForValidation(indexCount, instanceCount, indexBufferOffsetInBytes / indexSizeInBytes, baseVertex, firstInstance, m_indexType, indexBufferOffsetInBytes))
            return finalizeRenderCommand();

        RefPtr renderPassEncoder = m_renderPassEncoder.get();
        if (renderPassEncoder && (useIndirectCall == RenderPassEncoder::IndexCall::IndirectDraw || useIndirectCall == RenderPassEncoder::IndexCall::CachedIndirectDraw)) {
            if (!m_makeSubmitInvalid)
                [renderPassEncoder->renderCommandEncoder() drawIndexedPrimitives:m_primitiveType indexType:m_indexType indexBuffer:indexBuffer indexBufferOffset:0 indirectBuffer:indirectBuffer indirectBufferOffset:indirectBufferOffset];
        } else if (useIndirectCall != RenderPassEncoder::IndexCall::Skip) {
            auto checkedAddition = checkedSum<size_t>(indexBufferOffsetInBytes, indexCountTimesSizeInBytes);
            if (!checkedAddition.hasOverflowed() && checkedAddition.value() <= indexBuffer.length && !m_makeSubmitInvalid && indexCount && instanceCount)
                [icbCommand drawIndexedPrimitives:m_primitiveType indexCount:indexCount indexType:m_indexType indexBuffer:indexBuffer indexBufferOffset:indexBufferOffsetInBytes instanceCount:instanceCount baseVertex:baseVertex baseInstance:firstInstance];
        }
    } else {
        if (NSString* error = errorValidatingDrawIndexed()) {
            makeInvalid(error);
            return finalizeRenderCommand();
        }

        auto lastIndexOffset = checkedSum<size_t>(firstIndexOffsetInBytes, indexCountTimesSizeInBytes);
        if (lastIndexOffset.hasOverflowed() || lastIndexOffset.value() > m_indexBufferSize || m_indexBufferSize < indexSizeInBytes) {
            makeInvalid(@"firstIndexOffsetInBytes + indexCount * indexSizeInBytes > m_indexBufferSize");
            return finalizeRenderCommand();
        }

        if (!runIndexBufferValidation(firstInstance, instanceCount))
            return finalizeRenderCommand();

        if (!indexBuffer || m_indexBuffer->isDestroyed())
            return finalizeRenderCommand();

        // A draw with a zero index or instance count still has to be validated, so record it like
        // any other draw and skip only the encoded command when it is replayed.
        recordCommand([indexCount, instanceCount, firstIndex, baseVertex, firstInstance, protectedThis = protect(*this)] {
            protectedThis->encodeDrawIndexed(indexCount, instanceCount, firstIndex, baseVertex, firstInstance);
            return true;
        });
    }

    return finalizeRenderCommand(MTLIndirectCommandTypeDrawIndexed);
}

RenderBundleEncoder::FinalizeRenderCommand RenderBundleEncoder::encodeDrawIndexedIndirect(Buffer& indirectBuffer, uint64_t indirectOffset)
{
    RETURN_IF_FINISHED_RENDER_COMMAND();

    if (NSString* error = errorValidatingStripIndexFormat()) {
        makeInvalid(error);
        return finalizeRenderCommand();
    }

    id<MTLBuffer> mtlIndirectBuffer = nil;
    uint64_t modifiedIndirectOffset = 0;
    bool splitPass = false;
    RefPtr renderPassEncoder = m_renderPassEncoder.get();
    bool needsValidationLayerWorkaround = false;
    if (renderPassEncoder) {
        auto [minVertexCount, minInstanceCount] = computeMininumVertexInstanceCount(needsValidationLayerWorkaround);
        auto result = RenderPassEncoder::clampIndirectIndexBufferToValidValues(protect(m_indexBuffer).get(), indirectBuffer, m_indexType, m_indexBufferOffset, indirectOffset, minVertexCount, minInstanceCount, m_primitiveType, m_device.get(), m_sampleCount, *renderPassEncoder.get(), splitPass);
        if (splitPass)
            splitPass = renderPassEncoder->splitRenderPass();
        mtlIndirectBuffer = result.first;
        modifiedIndirectOffset = result.second;
    }

    if (!executePreDrawCommands(needsValidationLayerWorkaround, splitPass))
        return finalizeRenderCommand();
    id<MTLBuffer> indexBuffer = m_indexBuffer ? m_indexBuffer->buffer() : nil;
    if (currentRenderCommand()) {
        if (renderPassEncoder) {
            if (!::setCommandEncoder(indirectBuffer, renderPassEncoder))
                return finalizeRenderCommand();
            if (!indirectBuffer.isDestroyed() && indexBuffer.length && mtlIndirectBuffer && !m_makeSubmitInvalid)
                [renderPassEncoder->renderCommandEncoder() drawIndexedPrimitives:m_primitiveType indexType:m_indexType indexBuffer:indexBuffer indexBufferOffset:m_indexBufferOffset indirectBuffer:mtlIndirectBuffer indirectBufferOffset:modifiedIndirectOffset];
        } else if (indexBuffer.length) {
            // Record the command; its draw is encoded into this ICB slot on the GPU at executeBundles() time.
            if (!isValidToUseWith(indirectBuffer, *this)) {
                makeInvalid(@"drawIndexedIndirect: buffer was invalid");
                return finalizeRenderCommand();
            }

            if (!(indirectBuffer.usage() & WGPUBufferUsage_Indirect) || (indirectOffset % 4)) {
                makeInvalid(@"drawIndexedIndirect: validation failed");
                return finalizeRenderCommand();
            }

            auto indirectOffsetSum = checkedSum<uint64_t>(indirectOffset, sizeof(MTLDrawIndexedPrimitivesIndirectArguments));
            if (indirectOffsetSum.hasOverflowed() || indirectBuffer.initialSize() < indirectOffsetSum.value()) {
                makeInvalid(@"drawIndexedIndirect: validation failed");
                return finalizeRenderCommand();
            }

            bool unusedWorkaround = false;
            auto [minVertexCount, minInstanceCount] = computeMininumVertexInstanceCount(unusedWorkaround);
            m_indirectDrawsForSlot.set(m_currentCommandIndex, IndirectDrawData {
                .renderCommand = m_currentCommandIndex,
                .indirectBuffer = &indirectBuffer,
                .indirectOffset = indirectOffset,
                .minVertexCount = minVertexCount,
                .minInstanceCount = minInstanceCount,
                .indexBuffer = m_indexBuffer,
                .indexType = m_indexType,
                .indexBufferOffset = m_indexBufferOffset,
                .primitiveType = m_primitiveType,
                .isIndexed = true,
            });
            addResource(m_resources, indirectBuffer.buffer(), MTLRenderStageVertex, &indirectBuffer);
            if (m_indexBuffer)
                addResource(m_resources, indexBuffer, MTLRenderStageVertex, m_indexBuffer.get());
        }
    } else {
        if (!indexBuffer.length)
            return finalizeRenderCommand();

        if (!isValidToUseWith(indirectBuffer, *this)) {
            makeInvalid(@"drawIndexedIndirect: buffer was invalid");
            return finalizeRenderCommand();
        }

        if (!indirectBuffer.usage().contains(WebGPU::BufferUsage::Indirect) || (indirectOffset % 4)) {
            makeInvalid(@"drawIndexedIndirect: validation failed");
            return finalizeRenderCommand();
        }

        auto indirectOffsetSum = checkedSum<uint64_t>(indirectOffset,  sizeof(MTLDrawIndexedPrimitivesIndirectArguments));
        if (indirectOffsetSum.hasOverflowed() || indirectBuffer.initialSize() < indirectOffsetSum.value()) {
            makeInvalid(@"drawIndexedIndirect: validation failed");
            return finalizeRenderCommand();
        }

        recordCommand([indirectBuffer = protect(indirectBuffer), indirectOffset, protectedThis = protect(*this)] {
            protectedThis->encodeDrawIndexedIndirect(indirectBuffer.get(), indirectOffset);
            return true;
        });
    }

    return finalizeRenderCommand(MTLIndirectCommandTypeDrawIndexed);
}

RenderBundleEncoder::FinalizeRenderCommand RenderBundleEncoder::encodeDrawIndirect(Buffer& indirectBuffer, uint64_t indirectOffset)
{
    RETURN_IF_FINISHED_RENDER_COMMAND();

    id<MTLBuffer> clampedIndirectBuffer = nil;
    bool splitPass = false;
    RefPtr renderPassEncoder = m_renderPassEncoder.get();
    bool needsValidationLayerWorkaround = false;
    if (renderPassEncoder) {
        auto [minVertexCount, minInstanceCount] = computeMininumVertexInstanceCount(needsValidationLayerWorkaround);
        auto [adjustedBuffer, adjustedOffset] = RenderPassEncoder::clampIndirectBufferToValidValues(indirectBuffer, indirectOffset, minVertexCount, minInstanceCount, m_device.get(), m_sampleCount, *renderPassEncoder.get(), splitPass);
        clampedIndirectBuffer = adjustedBuffer;
        indirectOffset = adjustedOffset;
        if (splitPass)
            splitPass = renderPassEncoder->splitRenderPass();
    }

    if (!executePreDrawCommands(needsValidationLayerWorkaround, splitPass))
        return finalizeRenderCommand();
    if (currentRenderCommand()) {
        if (renderPassEncoder) {
            if (!::setCommandEncoder(indirectBuffer, renderPassEncoder))
                return finalizeRenderCommand();
            if (!indirectBuffer.isDestroyed() && clampedIndirectBuffer && !m_makeSubmitInvalid)
                [renderPassEncoder->renderCommandEncoder() drawPrimitives:m_primitiveType indirectBuffer:clampedIndirectBuffer indirectBufferOffset:indirectOffset];
        } else {
            // Record the command; its draw is encoded into this ICB slot on the GPU at executeBundles() time.
            if (!isValidToUseWith(indirectBuffer, *this)) {
                makeInvalid(@"drawIndirect: buffer was invalid");
                return finalizeRenderCommand();
            }

            if (!(indirectBuffer.usage() & WGPUBufferUsage_Indirect) || (indirectOffset % 4)) {
                makeInvalid(@"drawIndirect: validation failed");
                return finalizeRenderCommand();
            }

            auto indirectOffsetSum = checkedSum<uint64_t>(indirectOffset, sizeof(MTLDrawPrimitivesIndirectArguments));
            if (indirectOffsetSum.hasOverflowed() || indirectBuffer.initialSize() < indirectOffsetSum.value()) {
                makeInvalid(@"drawIndirect: validation failed");
                return finalizeRenderCommand();
            }

            bool unusedWorkaround = false;
            auto [minVertexCount, minInstanceCount] = computeMininumVertexInstanceCount(unusedWorkaround);
            m_indirectDrawsForSlot.set(m_currentCommandIndex, IndirectDrawData {
                .renderCommand = m_currentCommandIndex,
                .indirectBuffer = &indirectBuffer,
                .indirectOffset = indirectOffset,
                .minVertexCount = minVertexCount,
                .minInstanceCount = minInstanceCount,
                .indexBuffer = nullptr,
                .primitiveType = m_primitiveType,
                .isIndexed = false,
            });
            addResource(m_resources, indirectBuffer.buffer(), MTLRenderStageVertex, &indirectBuffer);
        }
    } else {
        if (!isValidToUseWith(indirectBuffer, *this)) {
            makeInvalid(@"drawIndirect: buffer was invalid");
            return finalizeRenderCommand();
        }

        if (!indirectBuffer.usage().contains(WebGPU::BufferUsage::Indirect) || (indirectOffset % 4)) {
            makeInvalid(@"drawIndirect: validation failed");
            return finalizeRenderCommand();
        }

        auto indirectOffsetSum = checkedSum<uint64_t>(indirectOffset, sizeof(MTLDrawPrimitivesIndirectArguments));
        if (indirectOffsetSum.hasOverflowed() || indirectBuffer.initialSize() < indirectOffsetSum.value()) {
            makeInvalid(@"drawIndirect: validation failed");
            return finalizeRenderCommand();
        }

        recordCommand([indirectBuffer = protect(indirectBuffer), indirectOffset, protectedThis = protect(*this)] {
            protectedThis->encodeDrawIndirect(indirectBuffer.get(), indirectOffset);
            return true;
        });
    }

    return finalizeRenderCommand(MTLIndirectCommandTypeDraw);
}

id<MTLIndirectCommandBuffer> RenderBundleEncoder::makeICB(uint64_t commandCount)
{
    if (!m_icbDescriptor.commandTypes)
        return nil;

    Ref device = m_device;
    commandCount = std::clamp(commandCount, 1ull, maxCommandCount);
    id<MTLIndirectCommandBuffer> icb = [device->device() newIndirectCommandBufferWithDescriptor:m_icbDescriptor maxCommandCount:commandCount options:0];
    if (!icb || icb.size != commandCount) {
        makeInvalid(@"MTLIndirectCommandBuffer allocation failed, likely tried to encode too many commands");
        return nil;
    }

    device->setOwnerWithIdentity(icb);
    return icb;
}

uint64_t RenderBundleEncoder::nextICBCommandCount() const
{
    return m_commandsLeftForCurrentICBs ?: m_previousCommandCount;
}

void RenderBundleEncoder::cleanup(bool resetPipeline)
{
    m_currentCommand = nil;
    m_currentPipelineState = nil;
    m_minVertexCountForDrawCommand.clear();
    m_indirectDrawsForSlot.clear();
    m_depthStencilState = nil;
    m_cullMode = MTLCullModeNone;
    m_frontFace = static_cast<MTLWinding>(0);
    m_depthClipMode = static_cast<MTLDepthClipMode>(0);
    m_depthBiasSlopeScale = 0.f;
    m_depthBias = 0.f;
    m_depthBiasClamp = 0.f;

    if (RefPtr pipeline = m_pipeline; resetPipeline && m_pipeline && validToEncodeCommand())
        setPipeline(*pipeline);
}

void RenderBundleEncoder::endCurrentICB()
{
    auto commandCount = m_currentCommandIndex;
    m_previousCommandCount = m_currentCommandIndex;
    m_currentCommandIndex = 0;

    RELEASE_ASSERT(!commandCount || !!m_icbDescriptor);
    m_requiresCommandReplay = m_requiresCommandReplay ?: (!commandCount && !m_icbArray.count);
    if (!m_icbDescriptor.commandTypes && !m_requiresCommandReplay) {
        m_recordedCommands.clear();
        cleanup(false);
        return;
    }

    Ref device = m_device;

    m_icbDescriptor.maxVertexBufferBindCount = device->maxBuffersPlusVertexBuffersForVertexStage() + 2;
    m_icbDescriptor.maxFragmentBufferBindCount = device->maxBuffersForFragmentStage() + 2;
    if (m_vertexDynamicOffset && !m_dynamicOffsetsVertexBuffer) {
        m_dynamicOffsetsVertexBuffer = device->safeCreateBuffer(m_vertexDynamicOffset);
        if (!addResource(m_resources, m_dynamicOffsetsVertexBuffer, MTLRenderStageVertex))
            return;
    }
    m_vertexDynamicOffset = 0;

    if (m_immediateBufferOffset && !m_renderPassEncoder.get() && !m_immediatesBuffer) {
        m_immediatesBuffer = device->safeCreateBuffer(m_immediateBufferOffset);
        if (!addResource(m_resources, m_immediatesBuffer, MTLRenderStageVertex | MTLRenderStageFragment))
            return;
    }
    m_immediateBufferOffset = 0;
    m_immediateData.fill(0);
    m_setImmediateSlots = 0;

    if (!m_dynamicOffsetsFragmentBuffer) {
        m_dynamicOffsetsFragmentBuffer = device->safeCreateBuffer(std::max<uint64_t>(m_fragmentDynamicOffset, initialFragmentDynamicOffset));
        RELEASE_ASSERT(makeSpanFromBuffer<float>(m_dynamicOffsetsFragmentBuffer).size());
        initializeFragmentDynamicOffsetsHeader(m_dynamicOffsetsFragmentBuffer, 0, m_minDepth, m_maxDepth, defaultSampleMask);
        if (!addResource(m_resources, m_dynamicOffsetsFragmentBuffer, MTLRenderStageFragment))
            return;
    }
    m_fragmentDynamicOffset = initialFragmentDynamicOffset;

    if (commandCount > m_commandIndexAtLastICBSplit)
        m_icbCommandCounts.append(commandCount - m_commandIndexAtLastICBSplit);
    m_commandIndexAtLastICBSplit = 0;
    m_icbCommandCountsIndex = 0;
    m_commandsLeftForCurrentICBs = m_icbCommandCounts.isEmpty() ? 0 : m_icbCommandCounts[0];

    if (!m_renderPassEncoder.get() && !m_requiresCommandReplay)
        m_indirectCommandBuffer = makeICB(nextICBCommandCount());

    {
        SetForScope replayingCommands(m_replayingCommands, true);
        for (auto& command : borrow(m_recordedCommands))
            command();

        m_pipeline = nullptr;
        m_previousCommandCount = 0;
        splitICB();
    }
    m_currentCommandIndex = 0;
    m_icbCommandCounts.clear();
    m_icbCommandCountsIndex = 0;
    m_commandsLeftForCurrentICBs = 0;

    m_indirectCommandBuffer = nil;
    m_dynamicOffsetsFragmentBuffer = nil;
    m_dynamicOffsetsVertexBuffer = nil;
    m_immediatesBuffer = nil;
    m_immediateData.fill(0);
    m_setImmediateSlots = 0;
}

bool RenderBundleEncoder::validToEncodeCommand() const
{
    if (!m_device->isValid())
        return false;

    if (!m_finished)
        return true;
    RefPtr renderPassEncoder = m_renderPassEncoder.get();
    return renderPassEncoder && renderPassEncoder->renderCommandEncoder() && !m_makeSubmitInvalid;
}

void RenderBundleEncoder::resetIndexBuffer()
{
    m_indexBuffer = nullptr;
    m_indexType = MTLIndexTypeUInt16;
    m_indexBufferOffset = 0;
    m_indexBufferSize = 0;
}

static Vector<WebGPU::Metal::BindableResources> makeBindableResources(RenderBundle::ResourcesContainer* resources)
{
    Vector<WebGPU::Metal::BindableResources> result;
    constexpr auto maxResourceUsageValue = MTLResourceUsageRead | MTLResourceUsageWrite;
    constexpr auto maxStageValue = (MTLRenderStageVertex | MTLRenderStageFragment) + 1;
    static_assert(maxResourceUsageValue == 3 && maxStageValue == 4, "Code path assumes MTLResourceUsageRead | MTLResourceUsageWrite == 3 and MTLRenderStageVertex | MTLRenderStageFragment == 3");
    std::array<std::array<Vector<id<MTLResource>>, maxResourceUsageValue>, maxStageValue> stageResources { };
    std::array<std::array<Vector<BindGroupEntryUsageData>, maxResourceUsageValue>, maxStageValue> stageResourceUsages { };

    for (id<MTLResource> r : resources) {
        if (!r)
            continue;

        ResourceUsageAndRenderStage *usageAndStage = [resources objectForKey:r];
        if (!usageAndStage.renderStages || !usageAndStage.usage)
            continue;
        stageResources[usageAndStage.renderStages - 1][usageAndStage.usage - 1].append(r);
        stageResourceUsages[usageAndStage.renderStages - 1][usageAndStage.usage - 1].append(BindGroupEntryUsageData { .usage = usageAndStage.entryUsage, .binding = usageAndStage.binding, .resource = usageAndStage.resource });
        for (const auto& additional : [usageAndStage additionalResources]) {
            stageResources[usageAndStage.renderStages - 1][usageAndStage.usage - 1].append(r);
            stageResourceUsages[usageAndStage.renderStages - 1][usageAndStage.usage - 1].append(additional);
        }
    }

    for (size_t stage = 0; stage < maxStageValue; ++stage) {
        for (size_t i = 0; i < maxResourceUsageValue; ++i) {
            auto &v = stageResources[stage][i];
            auto &u = stageResourceUsages[stage][i];
            if (v.size()) {
                result.append(BindableResources {
                    .mtlResources = WTF::move(v),
                    .resourceUsages = WTF::move(u),
                    .usage = static_cast<MTLResourceUsage>(i + 1),
                    .renderStages = static_cast<MTLRenderStages>(stage + 1)
                });
            }
        }
    }

    return result;
}

RefPtr<WebGPU::RenderBundle> RenderBundleEncoder::finish(const WebGPU::RenderBundleDescriptor& descriptor)
{
    auto device = m_device;
    if (!m_icbDescriptor || m_debugGroupStackSize || !device->isValid() || m_finished) {
        device->generateAValidationError(m_lastErrorString);
        return RenderBundle::createInvalid(device, m_lastErrorString);
    }

    m_requiresCommandReplay = m_requiresCommandReplay ?: (!m_currentCommandIndex && !m_icbArray.count);
    resetIndexBuffer();

    auto createRenderBundle = ^{
        if (m_requiresCommandReplay)
            return RenderBundle::create(nil, makeBindableResources(m_resources), this, m_colorFormats.span(), m_depthStencilFormat, m_sampleCount, m_depthReadOnly, m_stencilReadOnly, m_currentCommandIndex, m_makeSubmitInvalid, WTF::move(m_allBindGroups), device);

        auto commandCount = m_currentCommandIndex;
        endCurrentICB();
        if (m_requiresCommandReplay)
            return RenderBundle::create(nil, makeBindableResources(m_resources), this, m_colorFormats.span(), m_depthStencilFormat, m_sampleCount, m_depthReadOnly, m_stencilReadOnly, m_currentCommandIndex, m_makeSubmitInvalid, WTF::move(m_allBindGroups), device);

        m_vertexBuffers.clear();
        m_fragmentBuffers.clear();
        m_icbDescriptor.maxVertexBufferBindCount = 0;
        m_icbDescriptor.maxFragmentBufferBindCount = 0;
        m_recordedCommands.clear();

        RELEASE_ASSERT(m_icbArray || m_lastErrorString);
        if (m_icbArray)
            return RenderBundle::create(m_icbArray, makeBindableResources(m_resources), nullptr, m_colorFormats.span(), m_depthStencilFormat, m_sampleCount, m_depthReadOnly, m_stencilReadOnly, commandCount, m_makeSubmitInvalid, WTF::move(m_allBindGroups), device);

        device->generateAValidationError(m_lastErrorString);
        return RenderBundle::createInvalid(device, m_lastErrorString);
    };

    auto renderBundle = createRenderBundle();
    renderBundle->setLabel(RefPtr { descriptor.label });
    m_finished = true;

    registerResourceHolder(renderBundle->resources(), renderBundle);

    return renderBundle;
}

void RenderBundleEncoder::releaseDestroyedResources()
{
    if (!m_resources)
        return;

    Vector<id<MTLResource>> destroyedResources;
    for (id<MTLResource> mtlResource : m_resources) {
        ResourceUsageAndRenderStage *usageAndStage = [m_resources objectForKey:mtlResource];
        if (!usageAndStage)
            continue;
        bool hasDestroyed = !!placeholderForDestroyedResource(usageAndStage.resource);
        if (!hasDestroyed) {
            for (const auto& additional : [usageAndStage additionalResources]) {
                if (placeholderForDestroyedResource(additional.resource)) {
                    hasDestroyed = true;
                    break;
                }
            }
        }
        if (hasDestroyed)
            destroyedResources.append(mtlResource);
    }

    for (id<MTLResource> mtlResource : destroyedResources)
        [m_resources removeObjectForKey:mtlResource];
}

bool RenderBundleEncoder::isValid() const
{
    return !!m_icbDescriptor;
}

void RenderBundleEncoder::replayCommands(RenderPassEncoder& renderPassEncoder, float minDepth, float maxDepth)
{
    if (!renderPassEncoder.renderCommandEncoder() || !isValid() || !m_device->isValid())
        return;

    m_renderPassEncoder = renderPassEncoder;
    m_minDepth = minDepth;
    m_maxDepth = maxDepth;
    endCurrentICB();
    m_renderPassEncoder = nullptr;
    m_minDepth = 0.f;
    m_maxDepth = 1.f;
    m_currentPipelineState = nil;
    m_depthStencilState = nil;
    m_bindGroupDynamicOffsets = BindGroupDynamicOffsetsContainer();
    resetIndexBuffer();
}

void RenderBundleEncoder::insertDebugMarker(RefPtr<StringImpl>&&)
{
    RETURN_IF_FINISHED();
    // https://gpuweb.github.io/gpuweb/#dom-gpudebugcommandsmixin-insertdebugmarker

    if (!prepareTheEncoderState())
        return;

    // MTLIndirectCommandBuffers don't support debug commands.
}

bool RenderBundleEncoder::validatePopDebugGroup() const
{
    if (!m_debugGroupStackSize)
        return false;

    return true;
}

void RenderBundleEncoder::popDebugGroup()
{
    RETURN_IF_FINISHED();
    // https://gpuweb.github.io/gpuweb/#dom-gpudebugcommandsmixin-popdebuggroup

    if (!prepareTheEncoderState())
        return;

    if (!validatePopDebugGroup()) {
        makeInvalid(@"validatePopDebugGroup failed");
        return;
    }

    --m_debugGroupStackSize;
    // MTLIndirectCommandBuffers don't support debug commands.
}

void RenderBundleEncoder::pushDebugGroup(RefPtr<StringImpl>&&)
{
    RETURN_IF_FINISHED();
    // https://gpuweb.github.io/gpuweb/#dom-gpudebugcommandsmixin-pushdebuggroup

    if (!prepareTheEncoderState())
        return;

    ++m_debugGroupStackSize;
    // MTLIndirectCommandBuffers don't support debug commands.
}

void RenderBundleEncoder::setBindGroup(uint32_t groupIndex, const BindGroup* groupPtr, std::optional<std::span<const uint32_t>> dynamicOffsets)
{
    // The encoder keeps the dynamic offsets, and so do the recorded commands.
    std::optional<Vector<uint32_t>> ownedDynamicOffsets;
    if (dynamicOffsets)
        ownedDynamicOffsets = Vector<uint32_t> { *dynamicOffsets };
    setBindGroupWithOwnedDynamicOffsets(groupIndex, groupPtr, WTF::move(ownedDynamicOffsets));
}

void RenderBundleEncoder::setBindGroupWithOwnedDynamicOffsets(uint32_t groupIndex, const BindGroup* groupPtr, std::optional<Vector<uint32_t>>&& dynamicOffsets)
{
    RETURN_IF_FINISHED();

    if (groupPtr && !isValidToUseWith(*groupPtr, *this)) {
        makeInvalid(@"setBindGroup: invalid bind group");
        return;
    }

    m_maxBindGroupSlot = std::max(groupIndex, m_maxBindGroupSlot);
    if (!replayingCommands()) {
        if (groupPtr)
            m_allBindGroups.add(protect(groupPtr));

        if (groupIndex >= m_device->limits().maxBindGroups) {
            makeInvalid(@"setBindGroup: groupIndex >= limits.maxBindGroups");
            return;
        }

        if (groupPtr) {
            auto& group = *groupPtr;
            if (dynamicOffsets) {
                RefPtr bindGroupLayout = group.bindGroupLayout();
                if (!bindGroupLayout) {
                    makeInvalid(@"GPURenderBundleEncoder.setBindGroup: bind group is nil");
                    return;
                }
                uint32_t maxDynamicOffset = 0;
                if (NSString* error = bindGroupLayout->errorValidatingDynamicOffsets(borrow(*dynamicOffsets)->span(), group, maxDynamicOffset)) {
                    makeInvalid([NSString stringWithFormat:@"GPURenderBundleEncoder.setBindGroup: %@", error]);
                    return;
                }
            }

            if (group.fragmentArgumentBuffer())
                m_icbDescriptor.maxFragmentBufferBindCount = std::max<NSUInteger>(m_icbDescriptor.maxFragmentBufferBindCount, 2 + groupIndex);
        }

        recordCommand([groupIndex, group = protect(groupPtr), protectedThis = protect(*this), dynamicOffsets = WTF::move(dynamicOffsets)]() {
            auto offsetsCopy = dynamicOffsets;
            protectedThis->setBindGroupWithOwnedDynamicOffsets(groupIndex, group.get(), WTF::move(offsetsCopy));
            return false;
        });
        return;
    }

    if (!groupPtr) {
        m_bindGroups.remove(groupIndex);
        if (m_bindGroupDynamicOffsets)
            m_bindGroupDynamicOffsets->remove(groupIndex);
        return;
    }

    auto& group = *groupPtr;
    uint32_t dynamicOffsetCount = dynamicOffsets ? dynamicOffsets->size() : 0;
    if (m_bindGroupDynamicOffsets) {
        if (dynamicOffsetCount)
            m_bindGroupDynamicOffsets->set(groupIndex, WTF::move(*dynamicOffsets));
        else
            m_bindGroupDynamicOffsets->remove(groupIndex);
    }

    for (const auto& resource : group.resources()) {
        ASSERT(resource.mtlResources.size() == resource.resourceUsages.size());
        Borrow resourceUsages { resource.resourceUsages };
        for (size_t i = 0, resourceCount = resourceUsages->size(); i < resourceCount; ++i) {
            auto& resourceUsage = resourceUsages[i];
            ResourceUsageAndRenderStage* usageAndRenderStage = [[ResourceUsageAndRenderStage alloc] initWithUsage:resource.usage renderStages:resource.renderStages entryUsage:resourceUsage.usage binding:resourceUsage.binding resource:resourceUsage.resource];
            if (!addResource(m_resources, resource.mtlResources[i], usageAndRenderStage))
                return;
        }
        if (RefPtr renderPassEncoder = m_renderPassEncoder.get()) {
            for (size_t i = 0, resourceCount = resourceUsages->size(); i < resourceCount; ++i) {
                auto& resourceUsage = resourceUsages[i];
                if (!renderPassEncoder->setCommandEncoder(resourceUsage.resource))
                    return;
            }
        }
    }

    m_bindGroups.set(groupIndex, group);
    if (auto vertexBindGroupBufferIndex = m_device->vertexBufferIndexForBindGroup(groupIndex); group.vertexArgumentBuffer() && m_vertexBuffers.size() > vertexBindGroupBufferIndex) {
        if (!addResource(m_resources, group.vertexArgumentBuffer(), MTLRenderStageVertex))
            return;
        m_vertexBuffers[vertexBindGroupBufferIndex] = { .buffer = group.vertexArgumentBuffer(), .offset = group.vertexArgumentBufferOffset(), .dynamicOffsetCount = dynamicOffsetCount, .dynamicOffsets = dynamicOffsets->span().data(), .size = group.vertexArgumentBufferLength() };
    }
    if (group.fragmentArgumentBuffer() && m_fragmentBuffers.size() > groupIndex) {
        if (!addResource(m_resources, group.fragmentArgumentBuffer(), MTLRenderStageFragment))
            return;
        m_fragmentBuffers[groupIndex] = { .buffer = group.fragmentArgumentBuffer(), .offset = group.fragmentArgumentBufferOffset(), .dynamicOffsetCount = dynamicOffsetCount, .dynamicOffsets = dynamicOffsets->span().data(), .size = group.fragmentArgumentBufferLength() };
    }
}

void RenderBundleEncoder::setIndexBuffer(Buffer& buffer, WebGPU::IndexFormat format, uint64_t offset, std::optional<uint64_t> optionalSize)
{
    RETURN_IF_FINISHED();
    auto size = bufferRangeSize(buffer, offset, optionalSize);
    m_indexBuffer = buffer;
    RELEASE_ASSERT(m_indexBuffer);
    m_indexType = format == WebGPU::IndexFormat::Uint32 ? MTLIndexTypeUInt32 : MTLIndexTypeUInt16;
    m_indexBufferOffset = offset;
    m_indexBufferSize = size.value_or(0);
    if (RefPtr renderPassEncoder = m_renderPassEncoder; renderPassEncoder && !::setCommandEncoder(buffer, renderPassEncoder))
        return;

    if (!isValidToUseWith(buffer, *this)) {
        makeInvalid(@"setIndexBuffer: invalid index buffer");
        return;
    }

    id<MTLBuffer> indexBuffer = m_indexBuffer->buffer();

    if (!replayingCommands()) {
        if (!size) {
            makeInvalid(@"setIndexBuffer: computed size overflows");
            return;
        }

        auto indexSizeInBytes = (format == WebGPU::IndexFormat::Uint16 ? sizeof(uint16_t) : sizeof(uint32_t));
        if (!buffer.usage().contains(WebGPU::BufferUsage::Index) || (offset % indexSizeInBytes)) {
            makeInvalid(@"setIndexBuffer: validation failed");
            return;
        }

        if (!isValidToUseWith(buffer, *this)) {
            makeInvalid(@"setIndexBuffer: buffer is not valid");
            return;
        }

        recordCommand([buffer = protect(buffer), format, offset, optionalSize, protectedThis = protect(*this)] {
            protectedThis->setIndexBuffer(buffer.get(), format, offset, optionalSize);
            return false;
        });
        return;
    }

    addResource(m_resources, indexBuffer, MTLRenderStageVertex, &buffer);
}

bool RenderBundleEncoder::icbNeedsToBeSplit(const RenderPipeline& a, const RenderPipeline& b)
{
    if (m_requiresCommandReplay || m_renderPassEncoder.get())
        return false;

    if (&a == &b)
        return false;

    if (a.cullMode() != b.cullMode())
        return true;

    if (a.frontFace() != b.frontFace())
        return true;

    if (a.depthClipMode() != b.depthClipMode())
        return true;

    MTLDepthStencilDescriptor *aDepthStencil = a.depthStencilDescriptor();
    MTLDepthStencilDescriptor *bDepthStencil = b.depthStencilDescriptor();
    if ((aDepthStencil || bDepthStencil) && ![aDepthStencil isEqual:bDepthStencil])
        return true;

    if (a.depthBias() != b.depthBias())
        return true;

    if (a.depthBiasSlopeScale() != b.depthBiasSlopeScale())
        return true;

    if (a.depthBiasClamp() != b.depthBiasClamp())
        return true;

    return false;
}

void RenderBundleEncoder::recordCommand(WTF::Function<bool(void)>&& function)
{
    if (!isValid())
        return;

    ASSERT(!m_renderPassEncoder.get() || m_renderPassEncoder.get()->renderCommandEncoder());
    RELEASE_ASSERT(!m_dynamicOffsetsFragmentBuffer);
    m_recordedCommands.append(WTF::move(function));
}

void RenderBundleEncoder::splitICB(bool needsPipelineReset)
{
    // Command replay (on Tier 1 devices or Tier 2 fallbacks such as non-default sample masks)
    // does not allocate or encode into an MTLIndirectCommandBuffer.
    if (m_requiresCommandReplay || m_renderPassEncoder.get()) {
        ASSERT(!m_indirectCommandBuffer);
        m_currentCommandIndex = 0;
        cleanup(needsPipelineReset);
        return;
    }

    Ref device = m_device;
    if (m_indirectCommandBuffer.size > m_currentCommandIndex) {
        if (m_currentCommandIndex) {
            id<MTLIndirectCommandBuffer> newICB = makeICB(m_currentCommandIndex);
            m_indirectCommandBuffer = m_device->getQueue()->trimICB(newICB, m_indirectCommandBuffer, m_currentCommandIndex);
        } else
            m_indirectCommandBuffer = nil;
    }
    auto consumedCommandCount = m_currentCommandIndex;
    if (!needsPipelineReset) {
        // A pipeline-driven split ends the current recorded segment even if replay skipped some of its draws.
        consumedCommandCount = std::max(consumedCommandCount, m_commandsLeftForCurrentICBs);
        m_commandsLeftForCurrentICBs = 0;
    } else
        m_commandsLeftForCurrentICBs -= std::min(m_currentCommandIndex, m_commandsLeftForCurrentICBs);
    m_previousCommandCount -= std::min(m_previousCommandCount, consumedCommandCount);
    if (!m_commandsLeftForCurrentICBs && ++m_icbCommandCountsIndex < m_icbCommandCounts.size())
        m_commandsLeftForCurrentICBs = m_icbCommandCounts[m_icbCommandCountsIndex];
    m_currentCommandIndex = 0;

    if (m_indirectCommandBuffer.size)
        [m_icbArray addObject:makeRenderBundleICBWithResources(m_indirectCommandBuffer, m_currentPipelineState, m_depthStencilState, m_cullMode, m_frontFace, m_depthClipMode, m_depthBias, m_depthBiasSlopeScale, m_depthBiasClamp, m_dynamicOffsetsFragmentBuffer, protect(m_pipeline).get(), device.get(), m_minVertexCountForDrawCommand, m_indirectDrawsForSlot, m_fragmentDynamicOffsetsHeaderOffsets)];

    m_indirectCommandBuffer = m_previousCommandCount ? makeICB(nextICBCommandCount()) : nil;
    cleanup(needsPipelineReset);
}

void RenderBundleEncoder::setPipeline(const RenderPipeline& pipeline)
{
    setPipeline(pipeline, std::nullopt);
}

void RenderBundleEncoder::setPipeline(const RenderPipeline& pipeline, std::optional<size_t> icbSplitIndex)
{
    RETURN_IF_FINISHED();

    if (!isValidToUseWith(pipeline, *this)) {
        makeInvalid(@"setPipeline: invalid index buffer");
        return;
    }

    id<MTLRenderPipelineState> previousRenderPipelineState = m_currentPipelineState;
    m_currentPipelineState = pipeline.icbRenderPipelineState();

    if (replayingCommands()) {
        auto currentPipeline = m_pipeline;
        bool hasUnfinishedICBSegment = m_indirectCommandBuffer && icbSplitIndex && m_icbCommandCountsIndex == *icbSplitIndex && *icbSplitIndex < m_icbCommandCounts.size();
        if (m_pipeline && (m_currentCommandIndex || hasUnfinishedICBSegment) && icbNeedsToBeSplit(*currentPipeline, pipeline)) {
            m_currentPipelineState = previousRenderPipelineState;
            splitICB(false);
            m_currentPipelineState = pipeline.icbRenderPipelineState();
        }

        id<MTLDepthStencilState> previousDepthStencilState = m_depthStencilState;
        auto previous_cullMode = m_cullMode;
        auto previous_frontFace = m_frontFace;
        auto previous_depthClipmpde = m_depthClipMode;
        auto previous_depthBias = m_depthBias;
        auto previous_depthBiasSlopeScale = m_depthBiasSlopeScale;
        auto previous_depthBiasClamp = m_depthBiasClamp;

        m_depthStencilState = pipeline.depthStencilState();
        m_cullMode = pipeline.cullMode();
        m_frontFace = pipeline.frontFace();
        m_depthClipMode = pipeline.depthClipMode();
        m_primitiveType = pipeline.primitiveType();
        m_depthBias = pipeline.depthBias();
        m_depthBiasSlopeScale = pipeline.depthBiasSlopeScale();
        m_depthBiasClamp = pipeline.depthBiasClamp();
        m_sampleMask = pipeline.sampleMask();

        RefPtr renderPassEncoder = m_renderPassEncoder.get();
        if (renderPassEncoder) {
            if (NSString* error = renderPassEncoder->errorValidatingPipeline(pipeline)) {
                makeInvalid(error);
                return;
            }

        id<MTLRenderCommandEncoder> commandEncoder = renderPassEncoder->renderCommandEncoder();
        id<MTLRenderPipelineState> renderPipeline = m_currentPipelineState;
        if (renderPipeline && previousRenderPipelineState != m_currentPipelineState)
            [commandEncoder setRenderPipelineState:renderPipeline];
        id<MTLDepthStencilState> depthStencilState = m_depthStencilState;
        if (depthStencilState && previousDepthStencilState != depthStencilState)
            [commandEncoder setDepthStencilState:depthStencilState];

        if (previous_cullMode != m_cullMode)
            [commandEncoder setCullMode:m_cullMode];
        if (previous_frontFace != m_frontFace)
            [commandEncoder setFrontFacingWinding:m_frontFace];
        if (previous_depthClipmpde != m_depthClipMode)
            [commandEncoder setDepthClipMode:m_depthClipMode];
        if (previous_depthBias != m_depthBias || previous_depthBiasSlopeScale != m_depthBiasSlopeScale || previous_depthBiasClamp != m_depthBiasClamp)
            [commandEncoder setDepthBias:m_depthBias slopeScale:m_depthBiasSlopeScale clamp:m_depthBiasClamp];
        }
    } else {
        if (!pipeline.icbRenderPipelineState())
            return;

        if (!pipeline.validateRenderBundle(m_depthReadOnly, m_stencilReadOnly, m_sampleCount, m_colorFormats.span(), m_depthStencilFormat)) {
            makeInvalid(@"setPipeline: validation failed");
            return;
        }

        // Replaying this setPipeline() splits the ICB at the same point.
        std::optional<size_t> recordedICBSplitIndex;
        if (RefPtr previousPipeline = m_pipeline; previousPipeline && m_currentCommandIndex > m_commandIndexAtLastICBSplit && icbNeedsToBeSplit(*previousPipeline, pipeline)) {
            recordedICBSplitIndex = m_icbCommandCounts.size();
            m_icbCommandCounts.append(m_currentCommandIndex - m_commandIndexAtLastICBSplit);
            m_commandIndexAtLastICBSplit = m_currentCommandIndex;
        }

        recordCommand([pipeline = protect(pipeline), recordedICBSplitIndex, protectedThis = protect(*this)] {
            protectedThis->setPipeline(pipeline, recordedICBSplitIndex);
            return false;
        });
    }

    m_pipeline = pipeline;
}

void RenderBundleEncoder::setVertexBuffer(uint32_t slot, Buffer* optionalBuffer, uint64_t offset, std::optional<uint64_t> optionalSize)
{
    RETURN_IF_FINISHED();
    std::optional<uint64_t> size;
    if (optionalBuffer)
        size = bufferRangeSize(*optionalBuffer, offset, optionalSize);
    m_maxVertexBufferSlot = std::max(m_maxVertexBufferSlot, slot);

    if (optionalBuffer && !isValidToUseWith(*optionalBuffer, *this)) {
        makeInvalid(@"setVertexBuffer: invalid index buffer");
        return;
    }

    if (!replayingCommands()) {
        if (optionalBuffer) {
            auto& buffer = *optionalBuffer;
            if (!isValidToUseWith(buffer, *this)) {
                makeInvalid(@"setVertexBuffer: buffer is not valid");
                return;
            }
            if (!size) {
                makeInvalid(@"setVertexBuffer: size overflowed");
                return;
            }
            if (slot >= m_device->limits().maxVertexBuffers || !buffer.usage().contains(WebGPU::BufferUsage::Vertex) || (offset % 4)) {
                makeInvalid(@"setVertexBuffer: validation failed");
                return;
            }
        }

        recordCommand([slot, optionalBuffer = protect(optionalBuffer), offset, optionalSize, protectedThis = protect(*this)] {
            protectedThis->setVertexBuffer(slot, optionalBuffer.get(), offset, optionalSize);
            return false;
        });
    }

    if (!optionalBuffer) {
        if (slot < m_device->limits().maxVertexBuffers)
            m_utilizedBufferIndices.remove(slot);
        if (slot < m_vertexBuffers.size())
            m_vertexBuffers[slot] = BufferAndOffset();

        return;
    }

    auto& buffer = *optionalBuffer;
    m_utilizedBufferIndices.add(slot, *size);
    if (!addResource(m_resources, buffer.buffer(), MTLRenderStageVertex, &buffer))
        return;

    m_vertexBuffers[slot] = { .buffer = buffer.buffer(), .offset = offset, .dynamicOffsetCount = 0, .dynamicOffsets = nullptr, .size = *size };
    if (RefPtr renderPassEncoder = m_renderPassEncoder; renderPassEncoder && !::setCommandEncoder(buffer, renderPassEncoder))
        return;
}

void RenderBundleEncoder::setLabel(RefPtr<StringImpl>&& label)
{
    m_indirectCommandBuffer.label = createNSString(label).get();
}

#undef RETURN_IF_FINISHED

} // namespace WebGPU::Metal
