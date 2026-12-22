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

#import "BindGroupLayout.h"
#import "BindableResource.h"
#import "Device.h"
#import "ShaderStage.h"
#import <WebGPU/WebGPUCpp.h>
#import <wtf/EnumeratedArray.h>
#import <wtf/FastMalloc.h>
#import <wtf/HashTraits.h>
#import <wtf/Ref.h>
#import <wtf/SwiftBridging.h>
#import <wtf/TZoneMalloc.h>
#import <wtf/Vector.h>
#import <wtf/WeakPtr.h>


namespace WebGPU::Metal {

class BindGroupLayout;
class Device;
class ExternalTexture;
class Sampler;

struct ExternalTextureIndices {
    NSUInteger containerIndex { NSNotFound };
    NSUInteger resourceIndex { NSNotFound };
    NSUInteger argumentBufferIndex { NSNotFound };
};

// https://gpuweb.github.io/gpuweb/#gpubindgroup
class BindGroup final : public WebGPU::BindGroup {
    WTF_MAKE_TZONE_ALLOCATED(BindGroup);
public:
    template <typename T>
    using ShaderStageArray = EnumeratedArray<ShaderStage, T, ShaderStage::Compute>;
    using SamplersContainer = HashMap<Ref<Sampler>, ShaderStageArray<std::optional<uint32_t>>>;
    struct BufferAndType {
        BindGroupLayout::BufferBindingType type;
        uint64_t bindingSize;
        uint64_t bufferSize;
        uint32_t bindingIndex;
    };
    using DynamicBuffersContainer = Vector<BufferAndType>;

    using ArgumentBufferAllocation = Device::ArgumentBufferAllocation;

    static constexpr MTLRenderStages MTLRenderStageCompute = static_cast<MTLRenderStages>(0);
    static constexpr MTLRenderStages MTLRenderStageUndefined = static_cast<MTLRenderStages>(MTLRenderStageFragment + 1);
    static Ref<BindGroup> create(ArgumentBufferAllocation vertexArgumentBuffer, ArgumentBufferAllocation fragmentArgumentBuffer, ArgumentBufferAllocation computeArgumentBuffer, Vector<BindableResources>&& resources, const BindGroupLayout& bindGroupLayout, DynamicBuffersContainer&& dynamicBuffers, SamplersContainer&& samplers, ShaderStageArray<ExternalTextureIndices>&& externalTextureIndices, uint32_t uniqueIdentifier, Device& device)
    {
        return adoptRef(*new BindGroup(vertexArgumentBuffer, fragmentArgumentBuffer, computeArgumentBuffer, WTF::move(resources), bindGroupLayout, WTF::move(dynamicBuffers), WTF::move(samplers), WTF::move(externalTextureIndices), uniqueIdentifier, device));
    }
    static Ref<BindGroup> createInvalid(Device& device)
    {
        return adoptRef(*new BindGroup(device));
    }

    ~BindGroup();

    void setLabel(String&&) final;

    NODELETE bool isValid() const final;

    id<MTLBuffer> vertexArgumentBuffer() const { return m_vertexArgumentBuffer.buffer; }
    NSUInteger vertexArgumentBufferOffset() const { return m_vertexArgumentBuffer.offset; }
    NSUInteger vertexArgumentBufferLength() const { return m_vertexArgumentBuffer.length; }
    id<MTLBuffer> fragmentArgumentBuffer() const { return m_fragmentArgumentBuffer.buffer; }
    NSUInteger fragmentArgumentBufferOffset() const { return m_fragmentArgumentBuffer.offset; }
    NSUInteger fragmentArgumentBufferLength() const { return m_fragmentArgumentBuffer.length; }
    id<MTLBuffer> computeArgumentBuffer() const { return m_computeArgumentBuffer.buffer; }
    NSUInteger computeArgumentBufferOffset() const { return m_computeArgumentBuffer.offset; }
    NSUInteger computeArgumentBufferLength() const { return m_computeArgumentBuffer.length; }

    const Vector<BindableResources>& resources() const LIFETIME_BOUND { return m_resources; }

    Device& device() const { return m_device; }
    NODELETE static bool allowedUsage(const OptionSet<BindGroupEntryUsage>&);
    static NSString* usageName(const OptionSet<BindGroupEntryUsage>&);
    NODELETE static uint64_t makeEntryMapKey(uint32_t baseMipLevel, uint32_t baseArrayLayer, WebGPU::TextureAspect);

    const BindGroupLayout* bindGroupLayout() const { return m_bindGroupLayout.get(); }

    NODELETE const BufferAndType* dynamicBuffer(uint32_t) const;
    std::optional<BufferAndType> dynamicBufferCopy(uint32_t index) const
    {
        if (auto* buffer = dynamicBuffer(index))
            return *buffer;
        return std::nullopt;
    }
    NODELETE uint32_t dynamicOffset(uint32_t bindingIndex, const Vector<uint32_t>*) const;
    bool rebindSamplersIfNeeded() const;
    bool updateExternalTextures(WebGPU::ExternalTexture&) final;
    void releaseDestroyedResources();
    bool makeSubmitInvalid(ShaderStage, const BindGroupLayout*) const;
    const SamplersContainer& samplers() const LIFETIME_BOUND { return m_samplers; }
    uint32_t uniqueId() const { return m_uniqueIdentifier; }
    void validatedSuccessfully(uint32_t groupIndex, uint64_t pipelineIndex, uint32_t maxOffset) const;
    NODELETE bool previouslyValidatedBindGroup(uint32_t groupIndex, uint64_t pipelineIndex, uint32_t maxOffset) const;
    bool hasSamplers() const { return m_samplers.size(); }

    // Counts live RenderBundles holding this bind group; see updateExternalTextures().
    void addRenderBundleConsumer() const { ++m_renderBundleConsumerCount; }
    void removeRenderBundleConsumer() const
    {
        ASSERT(m_renderBundleConsumerCount);
        if (m_renderBundleConsumerCount)
            --m_renderBundleConsumerCount;
    }

private:
    BindGroup(ArgumentBufferAllocation vertexArgumentBuffer, ArgumentBufferAllocation fragmentArgumentBuffer, ArgumentBufferAllocation computeArgumentBuffer, Vector<BindableResources>&&, const BindGroupLayout&, DynamicBuffersContainer&&, SamplersContainer&&, ShaderStageArray<ExternalTextureIndices>&&, uint32_t uniqueIdentifier, Device&);
    BindGroup(Device&);

    ArgumentBufferAllocation m_vertexArgumentBuffer { };
    ArgumentBufferAllocation m_fragmentArgumentBuffer { };
    ArgumentBufferAllocation m_computeArgumentBuffer { };

    const Ref<Device> m_device;
    Vector<BindableResources> m_resources;
    const RefPtr<const BindGroupLayout> m_bindGroupLayout;
    const DynamicBuffersContainer m_dynamicBuffers;
    HashMap<uint32_t, uint32_t> m_dynamicOffsetsIndices;
    mutable HashMap<uint64_t, uint32_t> m_validatedBindGroup;
    SamplersContainer m_samplers;
    ShaderStageArray<ExternalTextureIndices> m_externalTextureIndices;
    uint32_t m_uniqueIdentifier { 0 };
    mutable size_t m_renderBundleConsumerCount { 0 };
} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(refBindGroup, derefBindGroup) SWIFT_PRIVATE_FILEID("WebGPU/BindGroup.swift");

} // namespace WebGPU::Metal

#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
inline void refBindGroup(WebGPU::Metal::BindGroup* obj)
{
    obj->ref();
}

inline void derefBindGroup(WebGPU::Metal::BindGroup* obj)
{
    obj->deref();
}
#endif
