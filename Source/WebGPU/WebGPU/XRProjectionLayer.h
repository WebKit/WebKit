/*
 * Copyright (c) 2024 Apple Inc. All rights reserved.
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
#import <utility>
#import <wtf/CompletionHandler.h>
#import <wtf/FastMalloc.h>
#import <wtf/Ref.h>
#import <wtf/WeakPtr.h>


namespace WebGPU::Metal {

class CommandEncoder;
class Device;

class XRProjectionLayer final : public WebGPU::XRProjectionLayer {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(XRProjectionLayer);
public:
    static Ref<XRProjectionLayer> create(const WebGPU::XRProjectionLayerDescriptor& descriptor, Device& device)
    {
        return adoptRef(*new XRProjectionLayer(descriptor, device));
    }
    static Ref<XRProjectionLayer> createInvalid(Device& device)
    {
        return adoptRef(*new XRProjectionLayer(device));
    }

    ~XRProjectionLayer();

    NODELETE void setLabel(RefPtr<StringImpl>&&) final;

    NODELETE bool isValid() const final;
    NODELETE void startFrame(size_t frameIndex, MachSendRight&& colorBuffer, MachSendRight&& depthBuffer, MachSendRight&& completionSyncEvent, size_t reusableTextureIndex, unsigned screenWidth, unsigned screenHeight, Vector<float>&& horizontalSamplesLeft, Vector<float>&& horizontalSamplesRight, Vector<float>&& verticalSamples) final;
    void endFrame() final;
    void destroy() final;

    NODELETE id<MTLTexture> colorTexture() const;
    NODELETE id<MTLTexture> depthTexture() const;
    NODELETE const std::pair<id<MTLSharedEvent>, uint64_t>& completionEvent() const LIFETIME_BOUND;
    bool needsDisplayP3ToLinearConversion() const;
    NODELETE size_t reusableTextureIndex() const;
    WebGPU::TextureFormat colorFormat() const { return m_colorFormat; }
    std::optional<WebGPU::TextureFormat> optionalDepthStencilFormat() const { return m_optionalDepthStencilFormat; }
    OptionSet<WebGPU::TextureUsage> flags() const { return m_flags; }
    double scale() const { return m_scale; }

    std::pair<id<MTLRasterizationRateMap>, id<MTLRasterizationRateMap>> rasterizationRateMaps() const { return std::make_pair(m_rasterizationMapLeft, m_rasterizationMapRight); }
private:
    XRProjectionLayer(const WebGPU::XRProjectionLayerDescriptor&, Device&);
    XRProjectionLayer(Device&);

    void clearDepthTexture();
#if PLATFORM(VISION)
    id<MTLRenderPipelineState> displayP3ToLinearTilePipelineState();
#endif

    NSMutableDictionary<NSNumber*, id<MTLTexture>>* m_colorTextures { nil };
    NSMutableDictionary<NSNumber*, id<MTLTexture>>* m_depthTextures { nil };
    id<MTLTexture> m_colorTexture { nil };
    id<MTLTexture> m_depthTexture { nil };
    std::pair<id<MTLSharedEvent>, uint64_t> m_sharedEvent;
    size_t m_reusableTextureIndex { 0 };
    WebGPU::TextureFormat m_colorFormat { WebGPU::TextureFormat::Bgra8unorm };
    std::optional<WebGPU::TextureFormat> m_optionalDepthStencilFormat;
    OptionSet<WebGPU::TextureUsage> m_flags;
    id<MTLRasterizationRateMap> m_rasterizationMapLeft { nil };
    id<MTLRasterizationRateMap> m_rasterizationMapRight { nil };
#if PLATFORM(VISION)
    id<MTLRenderPipelineState> m_displayP3ToLinearTilePipelineState { nil };
    bool m_displayP3ToLinearTilePipelineCreationFailed { false };
#endif
    double m_scale { 1.f };

    const Ref<Device> m_device;
};

} // namespace WebGPU::Metal
