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

#pragma once

#if !__has_feature(objc_arc)
#error This header requires ARC. Include it only from files compiled with -fobjc-arc.
#endif

#import "BindableResource.h"
#import "CommandBuffer.h"
#import "CommandsMixin.h"
#import "TextureOrTextureView.h"
#import <WebGPU/WebGPUCpp.h>
#import <wtf/FastMalloc.h>
#import <wtf/HashMap.h>
#import <wtf/HashSet.h>
#import <wtf/HashTraits.h>
#import <wtf/Ref.h>
#import <wtf/RetainPtr.h>
#import <wtf/SwiftBridging.h>
#import <wtf/TZoneMalloc.h>
#import <wtf/ThreadSafeRefCounted.h>
#import <wtf/Vector.h>
#import <wtf/WeakPtr.h>

@class TextureAndClearColor;


namespace WebGPU::Metal {

class BindGroup;
class Buffer;
class CommandEncoder;
class Device;
class QuerySet;
class RenderBundle;
class RenderPipeline;
class TextureView;

struct BindableResources;

// https://gpuweb.github.io/gpuweb/#gpurenderpassencoder
class RenderPassEncoder final : public WebGPU::RenderPassEncoder, public CommandsMixin {
    WTF_MAKE_TZONE_ALLOCATED(RenderPassEncoder);
public:
    static Ref<RenderPassEncoder> create(id<MTLRenderCommandEncoder> renderCommandEncoder, const WebGPU::RenderPassDescriptor& descriptor, NSUInteger visibilityResultBufferSize, bool depthReadOnly, bool stencilReadOnly, CommandEncoder& parentEncoder, id<MTLBuffer> visibilityResultBuffer, uint64_t maxDrawCount, Device& device, MTLRenderPassDescriptor* mtlDescriptor)
    {
        return adoptRef(*new RenderPassEncoder(renderCommandEncoder, descriptor, visibilityResultBufferSize, depthReadOnly, stencilReadOnly, parentEncoder, visibilityResultBuffer, maxDrawCount, device, mtlDescriptor));
    }
    static Ref<RenderPassEncoder> createInvalid(CommandEncoder& parentEncoder, Device& device, NSString* errorString)
    {
        return adoptRef(*new RenderPassEncoder(parentEncoder, device, errorString));
    }
    static Ref<RenderPassEncoder> createInvalidWithEncoderStateNotOpen(CommandEncoder& parentEncoder, Device& device, NSString* errorString)
    {
        Ref renderPassEncoder = createInvalid(parentEncoder, device, errorString);
        renderPassEncoder->markEncoderStateWasNotOpen();
        return renderPassEncoder;
    }

    ~RenderPassEncoder();

    void beginOcclusionQuery(uint32_t queryIndex) final;
    void draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance) final;
    void drawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t baseVertex, uint32_t firstInstance) final;
    void drawIndexedIndirect(Buffer& indirectBuffer, uint64_t indirectOffset);
    void drawIndirect(Buffer& indirectBuffer, uint64_t indirectOffset);
    void endOcclusionQuery() final;
    void endPass();
    void executeBundles(std::span<const Ref<WebGPU::RenderBundle>>) final;
    void insertDebugMarker(String&& markerLabel) final;
    void popDebugGroup() final;
    void pushDebugGroup(String&& groupLabel) final;
    // std::nullopt dynamic offsets are not validated against the bind group layout.
    void setBindGroup(uint32_t groupIndex, const BindGroup*, std::optional<std::span<const uint32_t>> dynamicOffsets);
    void setBlendConstant(const WebGPU::Color&) final;
    // A std::nullopt size is the rest of the buffer after the offset.
    void setIndexBuffer(Buffer&, WebGPU::IndexFormat, uint64_t offset, std::optional<uint64_t> size);
    void setPipeline(const RenderPipeline&);
    void setScissorRect(uint32_t x, uint32_t y, uint32_t width, uint32_t height) final;
    void setStencilReference(uint32_t) final;
    void setVertexBuffer(uint32_t slot, const Buffer*, uint64_t offset, std::optional<uint64_t> size);
    void setViewport(float x, float y, float width, float height, float minDepth, float maxDepth) final;

    // The WebGPU::RenderPassEncoder methods that take objects. Every object they take was
    // created by this implementation, so they cast it to its WebGPU::Metal type.
    void setPipeline(const WebGPU::RenderPipeline&) final;
    void setIndexBuffer(WebGPU::Buffer&, WebGPU::IndexFormat, uint64_t offset, std::optional<uint64_t> size) final;
    void setVertexBuffer(uint32_t slot, WebGPU::Buffer*, uint64_t offset, std::optional<uint64_t> size) final;
    void drawIndirect(WebGPU::Buffer& indirectBuffer, uint64_t indirectOffset) final;
    void drawIndexedIndirect(WebGPU::Buffer& indirectBuffer, uint64_t indirectOffset) final;
    void setBindGroup(uint32_t groupIndex, const WebGPU::BindGroup*, std::optional<std::span<const uint32_t>> dynamicOffsets) final;
    void setImmediates(uint32_t rangeOffset, std::span<const uint8_t> data) final;
    void end() final { endPass(); }
    void setLabel(String&&) final;

    Device& device() const { return m_device; }

    bool isValid() const final { return m_renderCommandEncoder || m_deferredDescriptor || m_recordedPass; }
    // A pass begun while its command encoder was not open never took the encoder over, so it can
    // never be ended. https://gpuweb.github.io/gpuweb/#dom-gpurenderpassencoder-end
    void markEncoderStateWasNotOpen() { m_encoderStateWasNotOpen = true; }
    NSString* errorValidatingColorDepthStencilTargets(const RenderPipeline&) const;
    id<MTLRenderCommandEncoder> renderCommandEncoder() const;

    // A render pass whose attachments all load and store and which has no occlusion query cannot
    // change anything unless it encodes a command, so CommandEncoder hands the descriptor over here
    // instead of creating the MTLRenderCommandEncoder up front. The encoder is created the first time
    // this pass actually needs one; if nothing ever does, the pass costs nothing. See
    // CommandEncoder::canDeferRenderCommandEncoder.
    void deferRenderCommandEncoder(MTLRenderPassDescriptor* descriptor) { m_deferredDescriptor = descriptor; }
    void beginDeferredRecording(MTLRenderPassDescriptor* descriptor, bool skipIfEmpty) { m_recordedPass = createRecordedRenderPass(descriptor, skipIfEmpty); }
    bool isRecordingDeferredCommands() const { return !m_renderCommandEncoder && m_recordedPass != nullptr; }
    id<MTLRenderCommandEncoder> materializeRenderCommandEncoder() const;
    void makeInvalid(NSString* = nil);
    void makeInvalid(String&& error) final;
    CommandEncoder& parentEncoder() const { return m_parentEncoder; }

    bool setCommandEncoder(const BindGroupEntryUsageData::Resource&);
    void addResourceToActiveResources(const BindGroupEntryUsageData::Resource&, OptionSet<BindGroupEntryUsage>);
    static double quantizedDepthValue(double, WebGPU::TextureFormat);
    NSString* errorValidatingPipeline(const RenderPipeline&) const;

    static std::pair<id<MTLBuffer>, uint64_t> clampIndirectIndexBufferToValidValues(Buffer*, Buffer&, MTLIndexType, NSUInteger indexBufferOffsetInBytes, uint64_t indirectOffset, uint32_t minVertexCount, uint32_t minInstanceCount, MTLPrimitiveType, Device&, uint32_t rasterSampleCount, RenderPassEncoder&, bool& splitEncoder);
    static std::pair<id<MTLBuffer>, uint64_t> clampIndirectBufferToValidValues(Buffer&, uint64_t indirectOffset, uint32_t minVertexCount, uint32_t minInstanceCount, Device&, uint32_t rasterSampleCount, RenderPassEncoder&, bool& splitEncoder);
    // Batched (no-internal-barrier, per-draw-scratch) clamp helpers used by executeBundles.
    static std::pair<id<MTLBuffer>, uint64_t> newZeroedIndirectScratch(Device&, size_t);
    static bool clampIndirectBufferDispatchBatched(Buffer& indirectBuffer, uint64_t indirectOffset, uint32_t minVertexCount, uint32_t minInstanceCount, Device&, uint32_t rasterSampleCount, RenderPassEncoder&, id<MTLBuffer> finalScratch, uint64_t finalScratchOffset);
    static bool clampIndirectIndexBufferDispatch1Batched(Buffer* apiIndexBuffer, Buffer& indexedIndirectBuffer, MTLIndexType, NSUInteger indexBufferOffsetInBytes, uint64_t indirectOffset, uint32_t minInstanceCount, Device&, uint32_t rasterSampleCount, RenderPassEncoder&, id<MTLBuffer> finalScratch, uint64_t finalScratchOffset, id<MTLBuffer> intermediateScratch, uint64_t intermediateScratchOffset, uint32_t& outIndexBufferCount);
    static bool clampIndirectIndexBufferDispatch2Batched(Buffer* apiIndexBuffer, MTLIndexType, NSUInteger indexBufferOffsetInBytes, uint32_t minVertexCount, MTLPrimitiveType, uint32_t indexBufferCount, Device&, uint32_t rasterSampleCount, RenderPassEncoder&, id<MTLBuffer> finalScratch, uint64_t finalScratchOffset, id<MTLBuffer> intermediateScratch, uint64_t intermediateScratchOffset);
    enum class IndexCall { Draw, IndirectDraw, Skip, CachedIndirectDraw };
    struct DrawIndexResult {
        IndexCall result;
        id<MTLBuffer> buffer;
        uint64_t offset;
    };
    static DrawIndexResult clampIndexBufferToValidValues(uint32_t indexCount, uint32_t instanceCount, int32_t baseVertex, uint32_t firstInstance, MTLIndexType, NSUInteger indexBufferOffsetInBytes, Buffer*, uint32_t minVertexCount, uint32_t minInstanceCount, RenderPassEncoder&, Device&, uint32_t rasterSampleCount, MTLPrimitiveType);
    [[nodiscard]] bool splitRenderPass();
    static std::pair<uint32_t, uint32_t> computeMininumVertexInstanceCount(const RenderPipeline*, bool& needsValidationLayerWorkaround, uint64_t (^)(uint32_t));
    void trackIndirectDeviceLostCheck(id<MTLBuffer> scratch, uint64_t scratchOffset, id<MTLBuffer> alsoRetain);

private:
    struct DeferredRenderState;
    RenderPassEncoder(id<MTLRenderCommandEncoder>, const WebGPU::RenderPassDescriptor&, NSUInteger, bool depthReadOnly, bool stencilReadOnly, CommandEncoder&, id<MTLBuffer>, uint64_t maxDrawCount, Device&, MTLRenderPassDescriptor*);
    RenderPassEncoder(CommandEncoder&, Device&, NSString*);

    NODELETE bool validatePopDebugGroup() const;
    void flushDeferredStateToMetalEncoder();
    bool executePreDrawCommands(uint32_t firstInstance, uint32_t instanceCount, bool passWasSplit, const Buffer*, bool needsValidationLayerWorkaround, bool allowDeferral = false);
    bool runIndexBufferValidation(uint32_t firstInstance, uint32_t instanceCount);
    void runVertexBufferValidation(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance);
    void addResourceToActiveResources(const TextureView&, OptionSet<BindGroupEntryUsage>);
    void addResourceToActiveResources(const TextureOrTextureView&, OptionSet<BindGroupEntryUsage>);
    void addResourceToActiveResources(const TextureView&, OptionSet<BindGroupEntryUsage>, WebGPU::TextureAspect);
    void addResourceToActiveResources(const TextureOrTextureView&, OptionSet<BindGroupEntryUsage>, WebGPU::TextureAspect);
    void addResourceToActiveResources(const Texture&, OptionSet<BindGroupEntryUsage>);
    void addTextureToActiveResources(const void*, id<MTLResource>, OptionSet<BindGroupEntryUsage>, uint32_t baseMipLevel, uint32_t mipLevelCount, uint32_t baseArrayLayer, uint32_t arrayLayerCount, WebGPU::TextureAspect);
    void addResourceToActiveResources(const void*, OptionSet<BindGroupEntryUsage>);

    NSString* errorValidatingAndBindingBuffers();
    NSString* errorValidatingDrawIndexed() const;
    NSString* errorValidatingStripIndexFormat() const;
    NODELETE uint32_t maxVertexBufferIndex() const;
    NODELETE uint32_t maxBindGroupIndex() const;
    NODELETE bool issuedDrawCall() const;
    void incrementDrawCount(uint32_t = 1);
    NODELETE bool occlusionQueryIsDestroyed() const;
    DrawIndexResult clampIndexBufferToValidValues(uint32_t indexCount, uint32_t instanceCount, int32_t baseVertex, uint32_t firstInstance, MTLIndexType, NSUInteger indexBufferOffsetInBytes, bool& needsValidationLayerWorkaround);
    std::pair<uint32_t, uint32_t> computeMininumVertexInstanceCount(bool& needsValidationLayerWorkaround) const;
    std::pair<id<MTLBuffer>, uint64_t> clampIndirectIndexBufferToValidValues(Buffer&, MTLIndexType, NSUInteger indexBufferOffsetInBytes, uint64_t indirectOffset, uint32_t minVertexCount, uint32_t minInstanceCount, bool& splitEncoder);
    std::pair<id<MTLBuffer>, uint64_t> clampIndirectBufferToValidValues(Buffer&, uint64_t indirectOffset, uint32_t minVertexCount, uint32_t minInstanceCount, bool& splitEncoder);
    void setCachedRenderPassState(id<MTLRenderCommandEncoder>);
    void emitMemoryBarrier(id<MTLRenderCommandEncoder>);
    void setVertexBuffer(id<MTLRenderCommandEncoder>, id<MTLBuffer>, uint32_t offset, uint32_t bufferIndex);
    void setFragmentBuffer(id<MTLRenderCommandEncoder>, id<MTLBuffer>, uint32_t offset, uint32_t bufferIndex);

    void setVertexBytes(id<MTLRenderCommandEncoder>, std::span<const uint8_t>, uint32_t bufferIndex);
    void setFragmentBytes(id<MTLRenderCommandEncoder>, std::span<const uint8_t>, uint32_t bufferIndex);
    mutable id<MTLRenderCommandEncoder> m_renderCommandEncoder { nil };
    // Non-nil only while this pass is deferred: cleared when the encoder is materialized, when the
    // pass ends, and when the pass is invalidated.
    mutable MTLRenderPassDescriptor* m_deferredDescriptor { nil };
    mutable RecordedRenderPassPtr m_recordedPass;

    uint64_t m_debugGroupStackSize { 0 };

    const Ref<Device> m_device;
    RefPtr<Buffer> m_indexBuffer;
    MTLIndexType m_indexType { MTLIndexTypeUInt16 };
    NSUInteger m_indexBufferOffset { 0 };
    NSUInteger m_indexBufferSize { 0 };
    RefPtr<const RenderPipeline> m_pipeline;
    uint32_t m_maxVertexBufferSlot { 0 };
    uint32_t m_maxBindGroupSlot { 0 };
    MTLPrimitiveType m_primitiveType { MTLPrimitiveTypeTriangle };
    NSUInteger m_visibilityResultBufferOffset { 0 };
    NSUInteger m_visibilityResultBufferSize { 0 };
    bool m_depthReadOnly { false };
    bool m_stencilReadOnly { false };
    Vector<uint32_t> m_vertexDynamicOffsets;
    Vector<uint32_t> m_priorVertexDynamicOffsets;
    Vector<uint32_t> m_fragmentDynamicOffsets;
    Vector<uint32_t> m_priorFragmentDynamicOffsets;
    const Ref<CommandEncoder> m_parentEncoder;
    HashMap<uint32_t, Vector<uint32_t>> m_bindGroupDynamicOffsets;
    using EntryUsage = OptionSet<BindGroupEntryUsage>;
    using EntryMap = HashMap<uint64_t, EntryUsage>;
    HashMap<const void*, EntryMap> m_usagesForTexture;
    HashMap<const void*, EntryUsage> m_usagesForBuffer;
    HashSet<uint64_t> m_queryBufferIndicesToClear;
    HashSet<uint64_t> m_queryBufferUtilizedIndices;
    id<MTLBuffer> m_visibilityResultBuffer { nil };
    uint32_t m_renderTargetWidth { 0 };
    uint32_t m_renderTargetHeight { 0 };
    uint32_t m_rasterSampleCount { 1 };
    uint32_t m_memoryBarrierCount { 0 };
    NSMutableDictionary<NSNumber*, TextureAndClearColor*> *m_attachmentsToClear { nil };
    id<MTLTexture> m_depthStencilAttachmentToClear { nil };
    Vector<TextureOrTextureView> m_colorAttachmentViews;
    std::optional<TextureOrTextureView> m_depthStencilView;
    struct BufferAndOffset {
        id<MTLBuffer> buffer { nil };
        uint64_t offset { 0 };
        uint64_t size { 0 };
    };
    static constexpr uint32_t maxBufferSlots = 31;
    std::array<BufferAndOffset, maxBufferSlots> m_vertexBuffers;
    using ExistingBufferKey = std::pair<uint64_t, uint32_t>;
    std::array<ExistingBufferKey, maxBufferSlots> m_existingVertexBuffers;
    std::array<ExistingBufferKey, maxBufferSlots> m_existingFragmentBuffers;
    HashMap<uint32_t, Ref<const BindGroup>> m_bindGroups;
    std::array<uint32_t, 32> m_maxDynamicOffsetAtIndex;
    NSString* m_lastErrorString { nil };
    MTLRenderPassDescriptor* m_metalDescriptor { nil };
    std::optional<WebGPU::Color> m_blendColor;
    std::optional<MTLScissorRect> m_scissorRect;
    std::optional<uint32_t> m_stencilReferenceValue;
    bool m_scissorRectNeedsApplying { false };
    bool m_stencilReferenceValueNeedsApplying { false };
    float m_depthClearValue { 0 };
    uint64_t m_drawCount { 0 };
    const uint64_t m_maxDrawCount { 0 };
    id<MTLRasterizationRateMap> m_rasterizationRateMap { nil };
    uint32_t m_stencilClearValue { 0 };
    // Kept for the lifetime of the pass rather than cleared once applied: every draw reads the depth
    // range back out to tell the fragment shader what to clamp frag_depth to, and splitting the pass
    // has to reapply the viewport to the new command encoder.
    std::optional<MTLViewport> m_viewport;
    bool m_viewportNeedsApplying { false };
    MTLDepthClipMode m_overrideDepthClipMode { MTLDepthClipModeClip };
    bool m_clearDepthAttachment { false };
    bool m_clearStencilAttachment { false };
    bool m_occlusionQueryActive { false };
    bool m_passEnded { false };
    bool m_encoderStateWasNotOpen { false };
    bool m_ignoreBufferCache { false };
    bool m_canDeferEncoding { false };
    bool m_isDeferringEncoding { false };
    bool m_hasEncodedToMetalEncoder { false };
    RetainPtr<MTLRenderPassDescriptor> m_replayPassDescriptor;
    std::unique_ptr<DeferredRenderState> m_deferredState;
    std::array<uint8_t, maxSupportedImmediateSize> m_immediateData { };
    uint64_t m_setImmediateSlots { 0 };
    bool m_vertexImmediatesDirty { false };
    bool m_fragmentImmediatesDirty { false };
    Vector<bool> m_bindGroupDynamicOffsetsChanged;

    // Scratch records whose lostOrOOBRead flag the pass checks once, from a single completion handler,
    // rather than one handler per clamping indirect draw. Shared with that handler, hence thread-safe.
    struct IndirectDeviceLostChecks : public ThreadSafeRefCounted<IndirectDeviceLostChecks> {
        struct Entry {
            RetainPtr<id<MTLBuffer>> scratch;
            uint64_t offset { 0 };
            RetainPtr<id<MTLBuffer>> alsoRetain;
        };
        Vector<Entry> entries;
    };
    RefPtr<IndirectDeviceLostChecks> m_indirectDeviceLostChecks;
} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(refRenderPassEncoder, derefRenderPassEncoder);

} // namespace WebGPU::Metal

#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
inline void refRenderPassEncoder(WebGPU::Metal::RenderPassEncoder* obj)
{
    obj->ref();
}

inline void derefRenderPassEncoder(WebGPU::Metal::RenderPassEncoder* obj)
{
    obj->deref();
}
#endif
