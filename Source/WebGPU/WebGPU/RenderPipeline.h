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

#import "Pipeline.h"
#import "PipelineLayout.h"

#import <WebGPU/WebGPUCpp.h>
#import <atomic>
#import <memory>
#import <mutex>
#import <wtf/FastMalloc.h>
#import <wtf/HashMap.h>
#import <wtf/HashTraits.h>
#import <wtf/Lock.h>
#import <wtf/Ref.h>
#import <wtf/RetainPtr.h>
#import <wtf/SwiftBridging.h>
#import <wtf/TZoneMalloc.h>
#import <wtf/WeakPtr.h>
#import <wtf/threads/BinarySemaphore.h>


namespace WebGPU::Metal {

class BindGroupLayout;
class Device;
class TextureOrTextureView;
class TextureView;
struct PendingPipelineErrorState;

struct PendingRenderPipelineCompilation {
    BinarySemaphore semaphore;
    WTF::Lock resolveLock;
    std::atomic<bool> isReady { false };
    RetainPtr<id<MTLFunction>> vertexFunction;
    RetainPtr<id<MTLFunction>> fragmentFunction;
    RetainPtr<id<MTLRenderPipelineState>> renderPipelineState;
    RetainPtr<NSString> errorMessage;
    bool hadLibraryError { false };
    bool didWait WTF_GUARDED_BY_LOCK(resolveLock) { false };

    void complete()
    {
        isReady.store(true, std::memory_order_release);
        semaphore.signal();
    }

    id<MTLRenderPipelineState> wait()
    {
        Locker locker { resolveLock };
        if (!didWait) {
            semaphore.wait();
            didWait = true;
        }
        return renderPipelineState.get();
    }
};

// https://gpuweb.github.io/gpuweb/#gpurenderpipeline
class RenderPipeline final : public WebGPU::RenderPipeline {
    WTF_MAKE_TZONE_ALLOCATED(RenderPipeline);
public:
    struct BufferData {
        uint64_t stride { 0 };
        uint64_t lastStride { 0 };
        WebGPU::VertexStepMode stepMode { WebGPU::VertexStepMode::Vertex };
    };
    using RequiredBufferIndicesContainer = HashMap<uint32_t, BufferData>;

    static Ref<RenderPipeline> create(MTLPrimitiveType primitiveType, std::optional<MTLIndexType> indexType, MTLWinding frontFace, MTLCullMode cullMode, MTLDepthClipMode depthClipMode, MTLDepthStencilDescriptor *depthStencilDescriptor, Ref<PipelineLayout>&& pipelineLayout, float depthBias, float depthBiasSlopeScale, float depthBiasClamp, uint32_t sampleMask, MTLRenderPipelineDescriptor* renderPipelineDescriptor, uint32_t colorAttachmentCount, WebGPU::PrimitiveTopology primitiveTopology, std::optional<WebGPU::IndexFormat> stripIndexFormat, uint32_t sampleCount, bool hasFragment, Vector<std::optional<WebGPU::TextureFormat>>&& colorTargetFormats, std::optional<WebGPU::TextureFormat> depthStencilFormat, bool writesStencil, RequiredBufferIndicesContainer&& requiredBufferIndices, BufferBindingSizesForPipeline&& minimumBufferSizes, uint64_t uniqueId, uint32_t vertexShaderBindingCount, Device& device)
    {
        return adoptRef(*new RenderPipeline(primitiveType, indexType, frontFace, cullMode, depthClipMode, depthStencilDescriptor, WTF::move(pipelineLayout), depthBias, depthBiasSlopeScale, depthBiasClamp, sampleMask, renderPipelineDescriptor, colorAttachmentCount, primitiveTopology, stripIndexFormat, sampleCount, hasFragment, WTF::move(colorTargetFormats), depthStencilFormat, writesStencil, WTF::move(requiredBufferIndices), WTF::move(minimumBufferSizes), uniqueId, vertexShaderBindingCount, device));
    }

    static Ref<RenderPipeline> createInvalid(Device& device)
    {
        return adoptRef(*new RenderPipeline(device));
    }

    ~RenderPipeline();

    Ref<WebGPU::BindGroupLayout> getBindGroupLayout(uint32_t groupIndex) final;
    NODELETE void setLabel(String&&) final;

    bool isValid() const final { return m_isValid && m_renderPipelineDescriptor && m_pipelineLayout->isValid(); }
    void ensureCompiled() const { waitForPendingCompilation(); }

    MTLRenderPipelineDescriptor* renderPipelineDescriptor() const;
    bool isPipelineStateReady() const { return m_renderPipelineState || !m_pendingCompilation || m_pendingCompilation->isReady.load(std::memory_order_acquire); }
    id<MTLRenderPipelineState> precompiledPipelineState() const { return m_renderPipelineState; }
    std::shared_ptr<PendingRenderPipelineCompilation> pendingCompilation() const { return m_pendingCompilation; }
    id<MTLRenderPipelineState> renderPipelineState() const;
    id<MTLRenderPipelineState> icbRenderPipelineState() const;

    void setPrecompiledRenderPipelineState(id<MTLRenderPipelineState>);
    void setPendingCompilation(std::shared_ptr<PendingRenderPipelineCompilation>&&, std::unique_ptr<PendingPipelineErrorState>&&);

    NODELETE id<MTLDepthStencilState> depthStencilState() const;
    bool validateDepthStencilState(bool depthReadOnly, bool stencilReadOnly) const;
    MTLPrimitiveType primitiveType() const { return m_primitiveType; }
    MTLWinding frontFace() const { return m_frontFace; }
    MTLCullMode cullMode() const { return m_cullMode; }
    MTLDepthClipMode depthClipMode() const { return m_clipMode; }
    MTLDepthStencilDescriptor *depthStencilDescriptor() const { return m_depthStencilDescriptor; }
    float depthBias() const { return m_depthBias; }
    float depthBiasSlopeScale() const { return m_depthBiasSlopeScale; }
    float depthBiasClamp() const { return m_depthBiasClamp; }
    uint32_t sampleMask() const { return m_sampleMask; }

    Device& device() const { return m_device; }
    PipelineLayout& pipelineLayout() const { return m_pipelineLayout; }
    NSString* errorValidatingColorDepthStencilTargets(const Vector<TextureOrTextureView>&, const std::optional<TextureOrTextureView>&) const;
    bool validateRenderBundle(bool depthReadOnly, bool stencilReadOnly, uint32_t sampleCount, std::span<const std::optional<WebGPU::TextureFormat>> colorFormats, std::optional<WebGPU::TextureFormat> depthStencilFormat) const;
    bool writesDepth() const;
    NODELETE bool writesStencil() const;

    const RequiredBufferIndicesContainer& requiredBufferIndices() const LIFETIME_BOUND { return m_requiredBufferIndices; }
    WebGPU::PrimitiveTopology primitiveTopology() const { return m_primitiveTopology; }

    // Nullopt when the pipeline did not specify a stripIndexFormat, which no index buffer format
    // can ever match.
    std::optional<MTLIndexType> stripIndexFormat() const { return m_indexType; }

    NODELETE const BufferBindingSizesForBindGroup* minimumBufferSizes(uint32_t) const;
    RefPtr<RenderPipeline> recomputeLastStrideAsStride() const;
    uint64_t uniqueId() const { return m_uniqueId; }
    uint32_t vertexShaderBindingCount() const { return m_vertexShaderBindingCount; }
    uint64_t requiredImmediateSlots() const { return m_requiredImmediateSlots; }
    bool usesVertexImmediates() const { return m_usesVertexImmediates; }
    bool usesFragmentImmediates() const { return m_usesFragmentImmediates; }
    void setImmediateInfo(uint64_t requiredImmediateSlots, bool usesVertexImmediates, bool usesFragmentImmediates)
    {
        m_requiredImmediateSlots = requiredImmediateSlots;
        m_usesVertexImmediates = usesVertexImmediates;
        m_usesFragmentImmediates = usesFragmentImmediates;
    }

private:
    RenderPipeline(MTLPrimitiveType, std::optional<MTLIndexType>, MTLWinding, MTLCullMode, MTLDepthClipMode, MTLDepthStencilDescriptor *, Ref<PipelineLayout>&&, float depthBias, float depthBiasSlopeScale, float depthBiasClamp, uint32_t sampleMask, MTLRenderPipelineDescriptor*, uint32_t colorAttachmentCount, WebGPU::PrimitiveTopology, std::optional<WebGPU::IndexFormat> stripIndexFormat, uint32_t sampleCount, bool hasFragment, Vector<std::optional<WebGPU::TextureFormat>>&& colorTargetFormats, std::optional<WebGPU::TextureFormat> depthStencilFormat, bool writesStencil, RequiredBufferIndicesContainer&&, BufferBindingSizesForPipeline&&, uint64_t uniqueId, uint32_t vertexShaderBindingCount, Device&);
    RenderPipeline(Device&);
    void waitForPendingCompilation() const;
    bool colorTargetsMatch(MTLRenderPassDescriptor*, uint32_t) const;
    bool depthAttachmentMatches(MTLRenderPassDepthAttachmentDescriptor*) const;
    bool stencilAttachmentMatches(MTLRenderPassStencilAttachmentDescriptor*) const;

    mutable id<MTLRenderPipelineState> m_renderPipelineState { nil };
    mutable std::shared_ptr<PendingRenderPipelineCompilation> m_pendingCompilation;
    mutable std::unique_ptr<PendingPipelineErrorState> m_pendingErrorState;
    mutable bool m_isValid { true };
    mutable bool m_psoCompilationFailed { false };

    const Ref<Device> m_device;
    MTLPrimitiveType m_primitiveType;
    std::optional<MTLIndexType> m_indexType;
    MTLWinding m_frontFace;
    MTLCullMode m_cullMode;
    MTLDepthClipMode m_clipMode;
    float m_depthBias { 0 };
    float m_depthBiasSlopeScale { 0 };
    float m_depthBiasClamp { 0 };
    uint32_t m_sampleMask { UINT32_MAX };
    MTLRenderPipelineDescriptor* m_renderPipelineDescriptor { nil };
    uint32_t m_colorAttachmentCount { 0 };
    MTLDepthStencilDescriptor *m_depthStencilDescriptor { nil };
    id<MTLDepthStencilState> m_depthStencilState;
    RequiredBufferIndicesContainer m_requiredBufferIndices;
    const Ref<PipelineLayout> m_pipelineLayout;
    mutable RefPtr<RenderPipeline> m_lastStrideAsStridePipeline;
    const WebGPU::PrimitiveTopology m_primitiveTopology { WebGPU::PrimitiveTopology::TriangleList };
    const std::optional<WebGPU::IndexFormat> m_stripIndexFormat;
    const uint32_t m_sampleCount { 0 };
    const bool m_hasFragment { false };
    const Vector<std::optional<WebGPU::TextureFormat>> m_colorTargetFormats;
    const std::optional<WebGPU::TextureFormat> m_depthStencilFormat;
    const BufferBindingSizesForPipeline m_minimumBufferSizes;
    const uint64_t m_uniqueId { 0 };
    const uint32_t m_vertexShaderBindingCount { 0 };
    uint64_t m_requiredImmediateSlots { 0 };
    bool m_usesVertexImmediates { false };
    bool m_usesFragmentImmediates { false };
    const bool m_writesStencil { false };
} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(refRenderPipeline, derefRenderPipeline) SWIFT_PRIVATE_FILEID("WebGPU/RenderPipeline.swift");

} // namespace WebGPU::Metal

#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
inline void refRenderPipeline(WebGPU::Metal::RenderPipeline* obj)
{
    obj->ref();
}

inline void derefRenderPipeline(WebGPU::Metal::RenderPipeline* obj)
{
    obj->deref();
}
#endif
