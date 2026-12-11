/*
 * Copyright (c) 2021-2022 Apple Inc. All rights reserved.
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
#import "Device.h"
#import <WebGPU/WebGPU.h>
#import <WebGPU/WebGPUCpp.h>
#import <wtf/BitVector.h>
#import <wtf/FastMalloc.h>
#import <wtf/Function.h>
#import <wtf/Ref.h>
#import <wtf/RetainPtr.h>
#import <wtf/SwiftBridging.h>
#import <wtf/TZoneMalloc.h>
#import <wtf/TaggedPtr.h>
#import <wtf/Vector.h>
#import <wtf/WeakPtr.h>

IGNORE_CLANG_WARNINGS_BEGIN("nullability-completeness")

@interface TextureAndClearColor : NSObject
- (instancetype)initWithTexture:(id<MTLTexture> _Nonnull)texture NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;
@property (nonatomic, nonnull) id<MTLTexture> texture;
@property (nonatomic) MTLClearColor clearColor;
@property (nonatomic) NSUInteger depthPlane;
@end


namespace WebGPU::Metal {

class BindGroup;
class Buffer;
class CommandBuffer;
class ComputePassEncoder;
class ExternalTexture;
class QuerySet;
class RenderPassEncoder;
class Sampler;
class Texture;
class TextureView;

// https://gpuweb.github.io/gpuweb/#gpucommandencoder
class CommandEncoder final : public WebGPU::CommandEncoder, public CommandsMixin {
    WTF_MAKE_TZONE_ALLOCATED(CommandEncoder);
public:
    static Ref<CommandEncoder> create(id<MTLCommandBuffer> commandBuffer, Device& device, uint64_t uniqueId)
    {
        return adoptRef(*new CommandEncoder(commandBuffer, device, uniqueId));
    }
    static Ref<CommandEncoder> createDeferred(Device& device, uint64_t uniqueId, NSString* _Nullable label = nil)
    {
        return adoptRef(*new CommandEncoder(device, uniqueId, label));
    }
    static Ref<CommandEncoder> createInvalid(Device& device)
    {
        return adoptRef(*new CommandEncoder(device));
    }
#if ENABLE(WEBGPU_SWIFT)
    inline Ref<CommandBuffer> createCommandBuffer(id<MTLCommandBuffer> _Nullable commandBuffer, Device& device, id<MTLSharedEvent> _Nullable sharedEvent, uint64_t sharedEventSignalValue, NSString* _Nullable label = nil)
    {
        m_isValid = false;
        if (commandBuffer) {
            Ref result = CommandBuffer::create(commandBuffer, device, sharedEvent, sharedEventSignalValue, WTF::move(m_onCommitHandlers), *this);
            result->setPriorCommandBuffers(std::exchange(m_priorCommandBuffers, { }));
            return result;
        }
        auto deferredState = std::exchange(m_deferredState, nullptr);
        if (label && deferredState)
            setDeferredStateLabel(*deferredState, label);
        return CommandBuffer::createDeferred(device, sharedEvent, sharedEventSignalValue, WTF::move(m_onCommitHandlers), *this, WTF::move(deferredState));
    }
#endif

    ~CommandEncoder();

    Ref<ComputePassEncoder> beginComputePass(const WebGPU::ComputePassDescriptor&);
    RefPtr<WebGPU::RenderPassEncoder> beginRenderPass(const WebGPU::RenderPassDescriptor&) final;
    void copyBufferToBuffer(const Buffer& source, uint64_t sourceOffset, Buffer& destination, uint64_t destinationOffset, uint64_t size);
    void copyBufferToTexture(const WebGPU::TexelCopyBufferInfo& source, const WebGPU::TexelCopyTextureInfo& destination, const WebGPU::Extent3D& copySize) final;
    void copyTextureToBuffer(const WebGPU::TexelCopyTextureInfo& source, const WebGPU::TexelCopyBufferInfo& destination, const WebGPU::Extent3D& copySize) final;
    void copyTextureToTexture(const WebGPU::TexelCopyTextureInfo& source, const WebGPU::TexelCopyTextureInfo& destination, const WebGPU::Extent3D& copySize) final;
    void runClearEncoder(NSMutableDictionary<NSNumber*, TextureAndClearColor*> *attachmentsToClear, id<MTLTexture> depthStencilAttachmentToClear, bool depthAttachmentToClear, bool stencilAttachmentToClear, float depthClearValue = 0, uint32_t stencilClearValue = 0, id<MTLRenderCommandEncoder> existingEncoder = nil);
    // std::nullopt is the rest of the buffer after the offset.
    void clearBuffer(Buffer&, uint64_t offset, std::optional<uint64_t> size);
    RefPtr<WebGPU::CommandBuffer> finish(const WebGPU::CommandBufferDescriptor&) final;
    RefPtr<WebGPU::RenderPassEncoder> beginInvalidRenderPass(String&& error) final;
    RefPtr<WebGPU::ComputePassEncoder> beginInvalidComputePass(String&& error) final;
    void insertDebugMarker(String&& markerLabel) final;
    void popDebugGroup() final;
    void pushDebugGroup(String&& groupLabel) final;
    void resolveQuerySet(const QuerySet&, uint32_t firstQuery, uint32_t queryCount, Buffer& destination, uint64_t destinationOffset);
    void writeTimestamp(QuerySet&, uint32_t queryIndex);

    // The WebGPU::CommandEncoder methods that take objects. Every object they take was created
    // by this implementation, so they cast it to its WebGPU::Metal type.
    RefPtr<WebGPU::ComputePassEncoder> beginComputePass(const std::optional<WebGPU::ComputePassDescriptor>&) final;
    void copyBufferToBuffer(const WebGPU::Buffer& source, uint64_t sourceOffset, WebGPU::Buffer& destination, uint64_t destinationOffset, uint64_t size) final;
    void clearBuffer(WebGPU::Buffer&, uint64_t offset, std::optional<uint64_t> size) final;
    void writeTimestamp(WebGPU::QuerySet&, uint32_t queryIndex) final;
    void resolveQuerySet(const WebGPU::QuerySet&, uint32_t firstQuery, uint32_t queryCount, WebGPU::Buffer& destination, uint64_t destinationOffset) final;
    void setLabel(String&&) final;

    Device& device() const { return m_device; }

    bool isValid() const final { return m_isValid; }
    bool isDeferred() const { return m_isValid && !m_commandBuffer; }
    id<MTLCommandBuffer> _Nullable ensureCommandBuffer();
    bool canRecordDeferredRenderPass(MTLRenderPassDescriptor*) const;
    void appendRecordedRenderPass(RecordedRenderPassPtr&&);
    void lock(bool);
    bool isLocked() const { return m_state == EncoderState::Locked; }

    bool isFinished() const { return m_state == EncoderState::Ended; }

#if ENABLE(WEBGPU_SWIFT)
    void setEncoderState(EncoderState state) { m_state = state; }
    EncoderState getEncoderState() { return m_state; }
#endif

    id<MTLBlitCommandEncoder> ensureBlitCommandEncoder();
    void finalizeBlitCommandEncoder();
    static void clearTextureIfNeeded(const WebGPU::TexelCopyTextureInfo&, NSUInteger, const Device&, id<MTLBlitCommandEncoder>, const CommandEncoder* _Nullable owningCommandEncoder = nullptr);
    static void clearTextureIfNeeded(Texture&, NSUInteger, NSUInteger, const Device&, id<MTLBlitCommandEncoder>, const CommandEncoder* _Nullable owningCommandEncoder = nullptr);
    void clearTextureIfNeeded(const WebGPU::TexelCopyTextureInfo&, NSUInteger);
    void makeInvalid(NSString*);
    void makeInvalid(String&& error) final;
    void makeSubmitInvalid(NSString* = nil);
    void incrementBufferMapCount();
    void decrementBufferMapCount();
    void endEncoding(id<MTLCommandEncoder>);
    void setLastError(NSString*);
    bool waitForCommandBufferCompletion();
    void recordGPUExecutionWindowOnCanvasTextures(double startTime, double endTime) const;
    bool encoderIsCurrent(id<MTLCommandEncoder>) const;
    bool submitWillBeInvalid() const { return m_makeSubmitInvalid; }
    void addBuffer(id<MTLBuffer>);
    void addBuffer(id<MTLCounterSampleBuffer>);
    void addICB(id<MTLIndirectCommandBuffer>);
    void addTexture(id<MTLTexture>);
    void addTexture(const Texture&);
    void addResidentResource(id<MTLResource>);
    void addSampler(const Sampler&);
    NODELETE id<MTLCommandBuffer> _Nullable commandBuffer() const;
    void setExistingEncoder(id<MTLCommandEncoder>);

    // IOGPU can only fit on the order of 37000 MTLRenderCommandEncoders in a single MTLCommandBuffer
    // before the buffer fails with kIOGPUCommandBufferCallbackErrorOutOfMemory, which loses the
    // device. Roll over to a fresh MTLCommandBuffer well short of that and let the queue commit them
    // back to back; a page encoding tens of thousands of render passes into one GPUCommandEncoder is
    // legal WebGPU.
    void rotateCommandBufferIfNeeded();
    void didCreateRenderCommandEncoder() { ++m_renderCommandEncoderCount; }
    id<MTLRenderCommandEncoder> _Nullable makeRenderCommandEncoder(MTLRenderPassDescriptor*);
    // A render pass that loads and stores every attachment and has no occlusion query cannot change
    // anything unless it encodes a command, so its render command encoder is not created until the
    // pass actually encodes one. This keeps the (common) empty-pass case off the budget above.
    bool canDeferRenderCommandEncoder(MTLRenderPassDescriptor*) const;
    void encodeDeferredRenderPassTimestamps(MTLRenderPassDescriptor*);
    Ref<RenderPassEncoder> createRenderPassEncoder(const WebGPU::RenderPassDescriptor&, NSUInteger visibilityResultBufferSize, bool depthReadOnly, bool stencilReadOnly, id<MTLBuffer> _Nullable visibilityResultBuffer, uint64_t maxDrawCount, MTLRenderPassDescriptor*);
    void generateInvalidEncoderStateError();
    NODELETE bool validateClearBuffer(const Buffer&, uint64_t offset, uint64_t size);
    void clearTracking();
    bool trackEncoderForBuffer(const Buffer&, TrackedResourceContainer&);
    bool trackEncoderForTexture(const Texture&, TrackedResourceContainer&);
    bool trackEncoderForTextureView(const TextureView&, TrackedResourceContainer&);
    void trackEncoderForExternalTexture(const ExternalTexture&, TrackedResourceContainer&);
    void trackEncoderForQuerySet(const QuerySet&, TrackedResourceContainer&);
    static void trackEncoder(CommandEncoder&, HashSet<uint64_t>&);
    static size_t computeSize(TrackedResourceContainer&, const Device&);
    uint64_t uniqueId() const { return m_uniqueId; }
    NSMutableSet<id<MTLCounterSampleBuffer>> * _Nullable timestampBuffers() const { return m_retainedTimestampBuffers; };
    void addOnCommitHandler(Function<bool(CommandBuffer&, CommandEncoder&)>&&);
#if ENABLE(WEBGPU_BY_DEFAULT)
    bool useResidencySet(id<MTLResidencySet>);
#endif
    void skippedDrawIndexedValidation(uint64_t bufferIdentifier, DrawIndexCacheContainerIterator);
    void skippedBundleIndirectDrawValidation(uint64_t bufferIdentifier, ReusedIndirectIndexedDraw&&);
    void rebindSamplersPreCommit(const BindGroup&);
    void recordTimestampWrites(const WebGPU::PassTimestampWrites&);
    void clearUnusedTimestampSlots(const QuerySet&, uint32_t firstQuery, uint32_t queryCount, Buffer& destination, uint64_t destinationOffset);
    void addDeferredPassReplay(Function<void(id<MTLCommandBuffer>)>&&);

private:
    CommandEncoder(id<MTLCommandBuffer>, Device&, uint64_t uniqueId);
    CommandEncoder(Device&, uint64_t uniqueId, NSString* _Nullable label);
    CommandEncoder(Device&);
    void registerDefaultOnCommitHandler();
    DeferredCommandBufferState& ensureDeferredState();
    DeferredCommandBufferStatePtr takeDeferredState();

    NODELETE bool validatePopDebugGroup() const;

    NSString * _Nullable validateFinishError() const;
    NSString * _Nullable errorValidatingCopyBufferToBuffer(const Buffer& source, uint64_t sourceOffset, const Buffer& destination, uint64_t destinationOffset, uint64_t size);
    NSString * _Nullable errorValidatingComputePassDescriptor(const WebGPU::ComputePassDescriptor&) const;
    NSString * _Nullable errorValidatingRenderPassDescriptor(const WebGPU::RenderPassDescriptor&) const;
    NSString * _Nullable errorValidatingImageCopyBuffer(const WebGPU::TexelCopyBufferInfo&) const;
    NSString * _Nullable errorValidatingCopyBufferToTexture(const WebGPU::TexelCopyBufferInfo&, const WebGPU::TexelCopyTextureInfo&, const WebGPU::Extent3D&) const;
    NSString * _Nullable errorValidatingCopyTextureToBuffer(const WebGPU::TexelCopyTextureInfo&, const WebGPU::TexelCopyBufferInfo&, const WebGPU::Extent3D&) const;
    NSString * _Nullable errorValidatingCopyTextureToTexture(const WebGPU::TexelCopyTextureInfo& source, const WebGPU::TexelCopyTextureInfo& destination, const WebGPU::Extent3D& copySize) const;

    void discardCommandBuffer();
    void retainTimestampsForOneUpdateLoop();
    void releasePriorCommandBuffers();

    id<MTLCommandBuffer> _Nullable m_commandBuffer { nil };
    DeferredCommandBufferStatePtr m_deferredState;
    RetainPtr<NSString> m_label;
    bool m_isValid { false };
    Vector<RetainPtr<id<MTLCommandBuffer>>> m_priorCommandBuffers;
    uint32_t m_renderCommandEncoderCount { 0 };
    id<MTLCommandEncoder> _Nullable m_existingCommandEncoder { nil };
    id<MTLBlitCommandEncoder> _Nullable m_blitCommandEncoder { nil };
    NSString* _Nullable m_lastErrorString { nil };
    uint64_t m_debugGroupStackSize { 0 };
    ThreadSafeWeakPtr<CommandBuffer> m_cachedCommandBuffer;
#if CPU(X86_64) && (PLATFORM(MAC) || PLATFORM(MACCATALYST))
    NSMutableSet<id<MTLTexture>> * _Nullable m_managedTextures { nil };
    NSMutableSet<id<MTLBuffer>> * _Nullable m_managedBuffers { nil };
#endif // CPU(X86_64) && (PLATFORM(MAC) || PLATFORM(MACCATALYST))
private:
    NSMutableSet<id<MTLIndirectCommandBuffer>> * _Nullable m_retainedICBs { nil };
    NSMutableSet<id<MTLTexture>> * _Nullable m_retainedTextures { nil };
    NSMutableSet<id<MTLBuffer>> * _Nullable m_retainedBuffers { nil };
    HashSet<RefPtr<const Sampler>> m_retainedSamplers;
    NSMutableSet<id<MTLCounterSampleBuffer>> * _Nullable m_retainedTimestampBuffers { nil };
    Vector<Function<bool(CommandBuffer&, CommandEncoder&)>> m_onCommitHandlers;
    HashMap<uint64_t, Vector<std::pair<DrawIndexCacheContainerValue, uint32_t>>> m_skippedDrawIndexedValidationKeys;
    HashMap<uint64_t, Vector<ReusedIndirectIndexedDraw>> m_reusedIndirectIndexedDraws;
    HashSet<Ref<const BindGroup>> m_bindGroups;
    Vector<Ref<const Buffer>> m_trackedBuffers;
    Vector<Ref<const Texture>> m_trackedTextures;
    Vector<Ref<const TextureView>> m_trackedTextureViews;
    Vector<Ref<const ExternalTexture>> m_trackedExternalTextures;
    Vector<Ref<const QuerySet>> m_trackedQuerySets;
    HashMap<RefPtr<const QuerySet>, BitVector> m_writtenTimestampSlots;

    int m_bufferMapCount { 0 };
    bool m_makeSubmitInvalid { false };
    id<MTLSharedEvent> _Nullable m_sharedEvent { nil };
    uint64_t m_sharedEventSignalValue { 0 };
    const Ref<Device> m_device;
    // const so that a constructor which forgets to initialize this is a compile error rather than
    // an uninitialized read in ~CommandEncoder(). rdar://178679545
    const uint64_t m_uniqueId;
#if ENABLE(WEBGPU_BY_DEFAULT)
    uint32_t m_currentResidencySetCount { 0 };
#endif
} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(refCommandEncoder, derefCommandEncoder) SWIFT_PRIVATE_FILEID("WebGPU/CommandEncoder.swift");

} // namespace WebGPU::Metal

#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
inline void refCommandEncoder(WebGPU::Metal::CommandEncoder* obj)
{
    obj->ref();
}

inline void derefCommandEncoder(WebGPU::Metal::CommandEncoder* obj)
{
    obj->deref();
}
#endif

IGNORE_CLANG_WARNINGS_END
