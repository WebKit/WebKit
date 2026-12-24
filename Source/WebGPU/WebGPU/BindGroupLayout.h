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

#import "ShaderStage.h"
#import <WebGPU/WebGPUCpp.h>
#import <wtf/EnumeratedArray.h>
#import <wtf/FastMalloc.h>
#import <wtf/HashMap.h>
#import <wtf/HashSet.h>
#import <wtf/HashTraits.h>
#import <wtf/Ref.h>
#import <wtf/SwiftBridging.h>
#import <wtf/TZoneMalloc.h>
#import <wtf/Vector.h>
#import <wtf/WeakPtr.h>


namespace WebGPU::Metal {

class BindGroup;
class Device;
class PipelineLayout;

// https://gpuweb.github.io/gpuweb/#gpubindgrouplayout
class BindGroupLayout final : public WebGPU::BindGroupLayout {
    WTF_MAKE_TZONE_ALLOCATED(BindGroupLayout);
public:
    template <typename T>
    using ShaderStageArray = EnumeratedArray<ShaderStage, T, ShaderStage::Compute>;
    using ArgumentBufferIndices = ShaderStageArray<std::optional<uint32_t>>;
    // The buffer binding types of the API, followed by those of the bindings that the implementation
    // adds: the parameters of external textures and the array lengths of runtime-sized buffers.
    enum class BufferBindingType : uint8_t {
        Uniform,
        Storage,
        ReadOnlyStorage,
        Float3x2,
        Float4x3,
        Float3x4,
        UInt2,
        ArrayLength,
    };
    static constexpr BufferBindingType bufferBindingType(WebGPU::BufferBindingType type)
    {
        switch (type) {
        case WebGPU::BufferBindingType::Uniform:
            return BufferBindingType::Uniform;
        case WebGPU::BufferBindingType::Storage:
            return BufferBindingType::Storage;
        case WebGPU::BufferBindingType::ReadOnlyStorage:
            return BufferBindingType::ReadOnlyStorage;
        }
    }
    struct BufferBindingLayout {
        BufferBindingType type { BufferBindingType::Uniform };
        bool hasDynamicOffset { false };
        uint64_t minBindingSize { 0 };
        uint64_t bufferSizeForBinding { 0 };
    };
    struct SamplerBindingLayout {
        WebGPU::SamplerBindingType type { WebGPU::SamplerBindingType::Filtering };
    };
    struct TextureBindingLayout {
        WebGPU::TextureSampleType sampleType { WebGPU::TextureSampleType::Float };
        WebGPU::TextureViewDimension viewDimension { WebGPU::TextureViewDimension::_2d };
        bool multisampled { false };
    };
    struct StorageTextureBindingLayout {
        WebGPU::StorageTextureAccess access { WebGPU::StorageTextureAccess::WriteOnly };
        WebGPU::TextureFormat format;
        WebGPU::TextureViewDimension viewDimension { WebGPU::TextureViewDimension::_2d };
    };
    struct ExternalTextureBindingLayout { };
    struct Entry {
        uint32_t binding;
        OptionSet<WebGPU::ShaderStage> visibility;
        using BindingLayout = Variant<BufferBindingLayout, SamplerBindingLayout, TextureBindingLayout, StorageTextureBindingLayout, ExternalTextureBindingLayout>;
        BindingLayout bindingLayout;
        ArgumentBufferIndices argumentBufferIndices;
        ArgumentBufferIndices bufferSizeArgumentBufferIndices;
        std::optional<uint32_t> vertexDynamicOffset;
        std::optional<uint32_t> fragmentDynamicOffset;
        std::optional<uint32_t> computeDynamicOffset;
        uint32_t dynamicOffsetsIndex;
    };
    using EntriesContainer = HashMap<uint32_t, Entry>;

    using BindingAccess = MTLBindingAccess;
    static constexpr auto BindingAccessReadOnly = MTLBindingAccessReadOnly;
    static constexpr auto BindingAccessReadWrite = MTLBindingAccessReadWrite;
    static constexpr auto BindingAccessWriteOnly = MTLBindingAccessWriteOnly;
    using StageMapValue = BindingAccess;
    using StageMapTable = HashMap<uint64_t, StageMapValue>;
    using ArgumentIndices = HashSet<uint32_t>;

    static Ref<BindGroupLayout> create(StageMapTable&& stageMapTable, id<MTLArgumentEncoder> vertexArgumentEncoder, id<MTLArgumentEncoder> fragmentArgumentEncoder, id<MTLArgumentEncoder> computeArgumentEncoder, EntriesContainer&& entries, size_t sizeOfVertexDynamicOffsets, size_t sizeOfFragmentDynamicOffsets, size_t sizeOfComputeDynamicOffsets, bool isAutoGenerated, ShaderStageArray<uint32_t>&& uniformBuffersPerStage, ShaderStageArray<uint32_t>&& storageBuffersPerStage, ShaderStageArray<uint32_t>&& samplersPerStage, ShaderStageArray<uint32_t>&& texturesPerStage, ShaderStageArray<uint32_t>&& storageTexturesPerStage, uint32_t dynamicUniformBuffers, uint32_t dynamicStorageBuffers, ShaderStageArray<ArgumentIndices>&& argumentIndices, uint32_t identifier, const Device& device)
    {
        return adoptRef(*new BindGroupLayout(WTF::move(stageMapTable), vertexArgumentEncoder, fragmentArgumentEncoder, computeArgumentEncoder, WTF::move(entries), sizeOfVertexDynamicOffsets, sizeOfFragmentDynamicOffsets, sizeOfComputeDynamicOffsets, isAutoGenerated, WTF::move(uniformBuffersPerStage), WTF::move(storageBuffersPerStage), WTF::move(samplersPerStage), WTF::move(texturesPerStage), WTF::move(storageTexturesPerStage), dynamicUniformBuffers, dynamicStorageBuffers, WTF::move(argumentIndices), identifier, device));
    }
    static Ref<BindGroupLayout> createInvalid(const Device& device)
    {
        return adoptRef(*new BindGroupLayout(device));
    }

    ~BindGroupLayout();

    void setLabel(String&&) final;

    bool isValid() const final { return m_valid; }

    NSUInteger encodedLength(ShaderStage) const;

    id<MTLArgumentEncoder> vertexArgumentEncoder() const { return m_vertexArgumentEncoder; }
    id<MTLArgumentEncoder> fragmentArgumentEncoder() const { return m_fragmentArgumentEncoder; }
    id<MTLArgumentEncoder> computeArgumentEncoder() const { return m_computeArgumentEncoder; }

    NODELETE std::optional<StageMapValue> bindingAccessForBindingIndex(uint32_t bindingIndex, ShaderStage renderStage) const;
    NODELETE NSUInteger argumentBufferIndexForEntryIndex(uint32_t bindingIndex, ShaderStage renderStage) const;
    NODELETE std::optional<uint32_t> bufferSizeIndexForEntryIndex(uint32_t bindingIndex, ShaderStage renderStage) const;

    const EntriesContainer& entries() const LIFETIME_BOUND { return m_bindGroupLayoutEntries; }
    NODELETE const Vector<const Entry*> sortedEntries() const;
    NODELETE uint32_t sizeOfVertexDynamicOffsets() const;
    NODELETE uint32_t sizeOfFragmentDynamicOffsets() const;
    NODELETE uint32_t sizeOfComputeDynamicOffsets() const;
    NODELETE const Device& device() const SWIFT_RETURNS_INDEPENDENT_VALUE;
    NODELETE bool isAutoGenerated() const;
    NODELETE uint64_t autogeneratedPipelineLayoutIdentifier() const;
    NODELETE void setAutogeneratedPipelineLayout(const PipelineLayout&);

    NODELETE uint32_t uniformBuffersPerStage(ShaderStage) const;
    NODELETE uint32_t storageBuffersPerStage(ShaderStage) const;
    NODELETE uint32_t samplersPerStage(ShaderStage) const;
    NODELETE uint32_t texturesPerStage(ShaderStage) const;
    NODELETE uint32_t storageTexturesPerStage(ShaderStage) const;
    NODELETE uint32_t dynamicUniformBuffers() const;
    NODELETE uint32_t dynamicStorageBuffers() const;
    NODELETE uint32_t dynamicBufferCount() const;
    NSString* errorValidatingDynamicOffsets(std::span<const uint32_t>, const BindGroup&, uint32_t& maxOffset) const;
    NSString* errorValidatingBindGroupCompatibility(const BindGroupLayout&) const;
    static bool equalBindingEntries(const BindGroupLayout::Entry::BindingLayout&, const BindGroupLayout::Entry::BindingLayout&);
    NODELETE const ArgumentIndices& argumentIndices(ShaderStage) const;
    uint32_t uniqueId() const { return m_uniqueIdentifier; }
private:
    BindGroupLayout(StageMapTable&&, id<MTLArgumentEncoder>, id<MTLArgumentEncoder>, id<MTLArgumentEncoder>, EntriesContainer&&, size_t sizeOfVertexDynamicOffsets, size_t sizeOfFragmentDynamicOffsets, size_t sizeOfComputeDynamicOffsets, bool isAutoGenerated, ShaderStageArray<uint32_t>&& uniformBuffersPerStage, ShaderStageArray<uint32_t>&& storageBuffersPerStage, ShaderStageArray<uint32_t>&& samplersPerStage, ShaderStageArray<uint32_t>&& texturesPerStage, ShaderStageArray<uint32_t>&& storageTexturesPerStage, uint32_t dynamicUniformBuffers, uint32_t dynamicStorageBuffers, ShaderStageArray<ArgumentIndices>&&, uint32_t identifier, const Device&);
    explicit BindGroupLayout(const Device&);

    const StageMapTable m_indicesForBinding;

    const id<MTLArgumentEncoder> m_vertexArgumentEncoder { nil };
    const id<MTLArgumentEncoder> m_fragmentArgumentEncoder { nil };
    const id<MTLArgumentEncoder> m_computeArgumentEncoder { nil };

    const EntriesContainer m_bindGroupLayoutEntries;
    Vector<const Entry*> m_sortedEntries;
    const bool m_valid { true };
    const size_t m_sizeOfVertexDynamicOffsets { 0 };
    const size_t m_sizeOfFragmentDynamicOffsets { 0 };
    const size_t m_sizeOfComputeDynamicOffsets { 0 };
    const Ref<const Device> m_device;
    // Identifier of the auto-generated PipelineLayout which produced this layout, i.e. the WebGPU
    // [[exclusivePipeline]] slot. Not a WeakPtr: that PipelineLayout can be destroyed while a BindGroup
    // still references this layout, and a decayed pointer would make unrelated auto-generated layouts
    // compare equal. 0 means no owning auto-generated PipelineLayout, not !m_isAutoGenerated.
    uint64_t m_autogeneratedPipelineLayoutIdentifier { 0 };
    bool m_isAutoGenerated { false };
    ShaderStageArray<uint32_t> m_uniformBuffersPerStage;
    ShaderStageArray<uint32_t> m_storageBuffersPerStage;
    ShaderStageArray<uint32_t> m_samplersPerStage;
    ShaderStageArray<uint32_t> m_texturesPerStage;
    ShaderStageArray<uint32_t> m_storageTexturesPerStage;
    ShaderStageArray<ArgumentIndices> m_argumentIndices;
    uint32_t m_dynamicUniformBuffers { 0 };
    uint32_t m_dynamicStorageBuffers { 0 };
    uint32_t m_uniqueIdentifier { 0 };
} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(refBindGroupLayout, derefBindGroupLayout) SWIFT_PRIVATE_FILEID("WebGPU/BindGroupLayout.swift");

// An entry of a bind group layout to create. The entries of the layouts that pipelines generate
// from their shaders have their own Metal binding per stage, and they include entries for the
// array lengths of runtime-sized buffers, with the binding type BufferBindingType::ArrayLength.
struct ResolvedBindGroupLayoutEntry {
    uint32_t binding { 0 };
    std::array<uint32_t, static_cast<size_t>(ShaderStage::Compute) + 1> metalBinding { };
    OptionSet<WebGPU::ShaderStage> visibility;
    BindGroupLayout::Entry::BindingLayout bindingLayout;
};

} // namespace WebGPU::Metal

#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
inline void refBindGroupLayout(WebGPU::Metal::BindGroupLayout* obj)
{
    obj->ref();
}

inline void derefBindGroupLayout(WebGPU::Metal::BindGroupLayout* obj)
{
    obj->deref();
}
#endif
