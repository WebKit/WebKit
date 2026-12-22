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

#import <WebGPU/WebGPUCpp.h>
#import <wtf/FastMalloc.h>
#import <wtf/Hasher.h>
#import <wtf/Lock.h>
#import <wtf/Ref.h>
#import <wtf/SwiftBridging.h>
#import <wtf/TZoneMalloc.h>
#import <wtf/WeakObjCPtr.h>


namespace WebGPU::Metal {

class Device;

// https://gpuweb.github.io/gpuweb/#gpusampler
class Sampler final : public WebGPU::Sampler {
    WTF_MAKE_TZONE_ALLOCATED(Sampler);
public:
    using UniqueSamplerIdentifier = std::array<uint32_t, 4>;

    inline void add(Hasher& hasher, const UniqueSamplerIdentifier& input)
    {
        for (auto value : input)
            WTF::add(hasher, value);
    }

    static Ref<Sampler> create(UniqueSamplerIdentifier&& samplerIdentifier, const WebGPU::SamplerDescriptor& descriptor, Device& device)
    {
        return adoptRef(*new Sampler(WTF::move(samplerIdentifier), descriptor, device));
    }
    static Ref<Sampler> createWithHash(uint32_t h0, uint32_t h1, uint32_t h2, uint32_t h3, const WebGPU::SamplerDescriptor& descriptor, Device& device)
    {
        return create(UniqueSamplerIdentifier { h0, h1, h2, h3 }, descriptor, device);
    }
    static Ref<Sampler> createInvalid(Device& device)
    {
        return adoptRef(*new Sampler(device));
    }

    ~Sampler();

    void setLabel(String&&) final;

    NODELETE bool isValid() const final;

    id<MTLSamplerState> cachedSamplerState() const { return m_cachedSamplerState; }
    void setCachedSamplerState(id<MTLSamplerState> samplerState) const { m_cachedSamplerState = samplerState; }
    id<MTLSamplerState> tryCacheSamplerState() const;
    bool isComparison() const { return !!m_compare; }
    bool isFiltering() const { return m_minFilter == WebGPU::FilterMode::Linear || m_magFilter == WebGPU::FilterMode::Linear || m_mipmapFilter == WebGPU::MipmapFilterMode::Linear; }
    bool hasSamplerIdentifier() const { return m_samplerIdentifier.has_value(); }
    uint32_t samplerIdentifierWord(size_t index) const { return m_samplerIdentifier ? (*m_samplerIdentifier)[index] : 0; }
    WebGPU::SamplerDescriptor makeDescriptor() const
    {
        return WebGPU::SamplerDescriptor {
            .label = m_label,
            .addressModeU = m_addressModeU,
            .addressModeV = m_addressModeV,
            .addressModeW = m_addressModeW,
            .magFilter = m_magFilter,
            .minFilter = m_minFilter,
            .mipmapFilter = m_mipmapFilter,
            .lodMinClamp = m_lodMinClamp,
            .lodMaxClamp = m_lodMaxClamp,
            .compare = m_compare,
            .maxAnisotropy = m_maxAnisotropy,
        };
    }

    Device& device() const { return m_device; }

private:
    Sampler(UniqueSamplerIdentifier&&, const WebGPU::SamplerDescriptor&, Device&);
    Sampler(Device&);

    const std::optional<UniqueSamplerIdentifier> m_samplerIdentifier;
    String m_label;
    WebGPU::AddressMode m_addressModeU { WebGPU::AddressMode::ClampToEdge };
    WebGPU::AddressMode m_addressModeV { WebGPU::AddressMode::ClampToEdge };
    WebGPU::AddressMode m_addressModeW { WebGPU::AddressMode::ClampToEdge };
    WebGPU::FilterMode m_magFilter { WebGPU::FilterMode::Nearest };
    WebGPU::FilterMode m_minFilter { WebGPU::FilterMode::Nearest };
    WebGPU::MipmapFilterMode m_mipmapFilter { WebGPU::MipmapFilterMode::Nearest };
    float m_lodMinClamp { 0 };
    float m_lodMaxClamp { 0 };
    std::optional<WebGPU::CompareFunction> m_compare;
    uint16_t m_maxAnisotropy { 0 };

    const Ref<Device> m_device;

    mutable __weak id<MTLSamplerState> m_cachedSamplerState { nil };
    mutable bool m_cachedInSwiftPool { false };
} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(refSampler, derefSampler) SWIFT_PRIVATE_FILEID("WebGPU/Sampler.swift");

} // namespace WebGPU::Metal

#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
inline void refSampler(WebGPU::Metal::Sampler* obj)
{
    obj->ref();
}

inline void derefSampler(WebGPU::Metal::Sampler* obj)
{
    obj->deref();
}
#endif
