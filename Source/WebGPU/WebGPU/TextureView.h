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
#import <WebGPU/WebGPUCpp.h>
#import <wtf/FastMalloc.h>
#import <wtf/Ref.h>
#import <wtf/SwiftBridging.h>
#import <wtf/TZoneMalloc.h>
#import <wtf/TypeCasts.h>
#import <wtf/WeakHashSet.h>
#import <wtf/WeakPtr.h>

namespace WebGPU::Metal {

class CommandEncoder;
class Device;
class Texture;

// A WebGPU::TextureViewDescriptor after
// https://gpuweb.github.io/gpuweb/#abstract-opdef-resolving-gputextureviewdescriptor-defaults.
struct ResolvedTextureViewDescriptor {
    WebGPU::TextureFormat format;
    WebGPU::TextureViewDimension dimension;
    uint32_t baseMipLevel { 0 };
    uint32_t mipLevelCount { 0 };
    uint32_t baseArrayLayer { 0 };
    uint32_t arrayLayerCount { 0 };
    WebGPU::TextureAspect aspect { WebGPU::TextureAspect::All };
    OptionSet<WebGPU::TextureUsage> usage;
    WebGPU::TextureComponentSwizzle swizzle;
};

// https://gpuweb.github.io/gpuweb/#gputextureview
class TextureView final : public WebGPU::TextureView, public TrackedResource {
    WTF_MAKE_TZONE_ALLOCATED(TextureView);
public:
    static Ref<TextureView> create(id<MTLTexture> texture, id<MTLTexture> sampledTexture, const ResolvedTextureViewDescriptor& descriptor, const std::optional<WebGPU::Extent3D>& renderExtent, Texture& parentTexture, Device& device)
    {
        return adoptRef(*new TextureView(texture, sampledTexture, descriptor, renderExtent, parentTexture, device));
    }
    static Ref<TextureView> createInvalid(Texture& texture, Device& device)
    {
        return adoptRef(*new TextureView(texture, device));
    }

    ~TextureView();

    void setLabel(String&&) final;

    NODELETE bool isValid() const final;

    NODELETE id<MTLTexture> texture() const;
    // The view as a shader reads it: the same texels seen through the swizzle the descriptor asked
    // for, which is the plain texture whenever that swizzle is the identity.
    NODELETE id<MTLTexture> sampledTexture() const;
    NODELETE id<MTLTexture> parentTexture() const;
    // True when the descriptor asked for a swizzle other than "rgba"; the base swizzle the format
    // imposes on top of that one does not count.
    bool hasSwizzle() const { return m_hasSwizzle; }
    const std::optional<WebGPU::Extent3D>& renderExtent() const LIFETIME_BOUND { return m_renderExtent; }

    Device& device() const { return m_device; }
    bool previouslyCleared() const;
    void setPreviouslyCleared(uint32_t mipLevel = 0, uint32_t slice = 0);
    void setProvisionallyCleared(const CommandEncoder&, uint32_t mipLevel = 0, uint32_t slice = 0);
    uint32_t width() const;
    uint32_t height() const;
    uint32_t depthOrArrayLayers() const;
    NODELETE OptionSet<WebGPU::TextureUsage> usage() const;
    NODELETE uint32_t sampleCount() const;
    NODELETE WebGPU::TextureFormat parentFormat() const;
    // Invalid views may have no format or dimension. format() and dimension() then report arbitrary
    // ones, which only the validation that rejects the view sees.
    NODELETE WebGPU::TextureFormat format() const;
    const std::optional<WebGPU::TextureFormat>& optionalFormat() const { return m_format; }
    NODELETE uint32_t parentMipLevelCount() const;
    NODELETE uint32_t mipLevelCount() const;
    NODELETE uint32_t baseMipLevel() const;
    NODELETE WebGPU::TextureAspect aspect() const;
    NODELETE uint32_t arrayLayerCount() const;
    NODELETE uint32_t baseArrayLayer() const;
    NODELETE WebGPU::TextureViewDimension dimension() const;
    NODELETE WebGPU::TextureViewDimension viewDimension() const { return dimension(); }
    const std::optional<WebGPU::TextureViewDimension>& optionalDimension() const { return m_dimension; }
    NODELETE bool isDestroyed() const;
    void destroy();
    void setCommandEncoder(CommandEncoder&) const;
    void invalidateCommandEncoders() const;
    void clearCommandEncoders() const { m_commandEncoders.clear(); }
    bool trackInCommandEncoder(CommandEncoder&) const;
    const Texture& apiParentTexture() const { return m_parentTexture; }
    Texture& apiParentTexture() { return m_parentTexture; }
    uint32_t parentRelativeSlice() const;
    uint32_t parentRelativeMipLevel() const;
    bool is2DTexture() const { return m_dimension == WebGPU::TextureViewDimension::_2d; }
    bool is2DArrayTexture() const { return m_dimension == WebGPU::TextureViewDimension::_2dArray; }
    bool is3DTexture() const { return m_dimension == WebGPU::TextureViewDimension::_3d; }
    NODELETE id<MTLRasterizationRateMap> rasterizationMapForSlice(uint32_t slice) const;

private:
    TextureView(id<MTLTexture>, id<MTLTexture>, const ResolvedTextureViewDescriptor&, const std::optional<WebGPU::Extent3D>&, Texture&, Device&);
    TextureView(Texture&, Device&);

    id<MTLTexture> m_texture { nil };
    id<MTLTexture> m_sampledTexture { nil };

    // std::nullopt only for invalid views.
    const std::optional<WebGPU::TextureFormat> m_format;
    const std::optional<WebGPU::TextureViewDimension> m_dimension;
    const uint32_t m_baseMipLevel { 0 };
    const uint32_t m_mipLevelCount { 0 };
    const uint32_t m_baseArrayLayer { 0 };
    const uint32_t m_arrayLayerCount { 0 };
    const WebGPU::TextureAspect m_aspect { WebGPU::TextureAspect::All };
    const OptionSet<WebGPU::TextureUsage> m_usage;
    const bool m_hasSwizzle { false };
    const std::optional<WebGPU::Extent3D> m_renderExtent;

    const Ref<Device> m_device;
    const Ref<Texture> m_parentTexture;
} SWIFT_SHARED_REFERENCE(refTextureView, derefTextureView) SWIFT_PRIVATE_FILEID("WebGPU/TextureView.swift") SWIFT_RETURNED_AS_UNRETAINED_BY_DEFAULT;

} // namespace WebGPU::Metal

inline void refTextureView(WebGPU::Metal::TextureView* obj)
{
    obj->ref();
}

inline void derefTextureView(WebGPU::Metal::TextureView* obj)
{
    obj->deref();
}

SPECIALIZE_TYPE_TRAITS_BEGIN(WebGPU::Metal::TextureView)
    static bool isType(const WGPUTextureViewImpl&) { return true; }
    static bool isType(const WebGPU::TextureView&) { return true; }
SPECIALIZE_TYPE_TRAITS_END()
