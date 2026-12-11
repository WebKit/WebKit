/*
 * Copyright (C) 2021-2023 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#if ENABLE(WEBGPU)

#include "GPU.h"
#include "GPUBasedCanvasRenderingContext.h"
#include "GPUCanvasConfiguration.h"
#include "GPUCanvasContext.h"
#include "GPUPresentationContext.h"
#include "GPUTexture.h"
#include "GraphicsLayerContentsDisplayDelegate.h"
#include "HTMLCanvasElement.h"
#include "IOSurface.h"
#include "OffscreenCanvas.h"
#include "PlatformCALayer.h"
#include "WebGPUFramePacer.h"
#include <wtf/MachSendRight.h>
#include <wtf/Ref.h>
#include <wtf/RefCounted.h>
#include <wtf/RefPtr.h>

namespace WebCore {

class Document;
class GPUDisplayBufferDisplayDelegate;
#if HAVE(SUPPORT_HDR_DISPLAY)
class GPUOffMainThreadScreenHeadroom;
#endif

class GPUCanvasContextCocoa final : public GPUCanvasContext {
    WTF_MAKE_TZONE_ALLOCATED(GPUCanvasContextCocoa);
public:
    static std::unique_ptr<GPUCanvasContextCocoa> create(CanvasBase&, GPU&, Document*);

    ~GPUCanvasContextCocoa();

    ColorSpace colorSpace() const override;
    bool compositingResultsNeedUpdating() const override { return m_compositingResultsNeedsUpdating; }
    bool hasFrameForPlaceholder() const override;
    RefPtr<GraphicsLayerContentsDisplayDelegate> layerContentsDisplayDelegate() override;
    bool needsPreparationForDisplay() const override { return true; }
    void prepareForDisplay() override;
    PixelFormat pixelFormat() const override;
    bool isOpaque() const override;
    void didUpdateCanvasSizeProperties(bool) override;
    std::optional<FramesPerSecond> preferredRenderingUpdateFramesPerSecond() const override;

    RefPtr<ImageBuffer> surfaceBufferToImageBuffer(SurfaceBuffer) override;
    RefPtr<NativeImage> surfaceBufferToNativeImage(SurfaceBuffer) override;
#if ENABLE(MEDIA_STREAM) || ENABLE(WEB_CODECS)
    RefPtr<VideoFrame> surfaceBufferToVideoFrame(SurfaceBuffer) final;
#endif
    bool isSurfaceBufferTransparentBlack(SurfaceBuffer) const final { return false; }

    // GPUCanvasContext methods:
    CanvasType canvas() override;
    ExceptionOr<void> configure(GPUCanvasConfiguration&&) override;
    void unconfigure() override;
    std::optional<GPUCanvasConfiguration> getConfiguration() const override;
    GPUDevice* device() const LIFETIME_BOUND override { return m_configuration ? m_configuration->device.ptr() : nullptr; }
    ExceptionOr<Ref<GPUTexture>> getCurrentTexture() override;
    RefPtr<ImageBuffer> transferToImageBuffer() override;
#if ENABLE(OFFSCREEN_CANVAS)
    bool commitToPlaceholder(PlaceholderRenderingContextSource&, const std::optional<IntRect>&) override;
#endif

#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
    void setDynamicRangeLimit(PlatformDynamicRangeLimit) override;
    std::optional<double> getEffectiveDynamicRangeLimitValue() const override;
#endif

private:
    explicit GPUCanvasContextCocoa(CanvasBase&, Ref<WebGPUIntegration>&&, Ref<GPUCompositorIntegration>&&, Ref<GPUPresentationContext>&&, Document*);

    void willUpdateDisplayBufferContents();
    // Returns the index of the display buffer that has the contents to read, presenting the
    // current frame first when needed.
    uint32_t displayBufferIndexForReading(SurfaceBuffer);

    bool isConfigured() const
    {
        return static_cast<bool>(m_configuration);
    }

    CanvasType htmlOrOffscreenCanvas() const;
    ExceptionOr<void> configure(GPUCanvasConfiguration&&, bool);
    void expireCurrentTexture();
    void present(uint32_t frameIndex);
    void updateFramePacing();
    Page* page() const;
#if HAVE(SUPPORT_HDR_DISPLAY)
    void updateContentsHeadroom();
    void updateScreenHeadroom(float, bool suppressEDR);
    void updateScreenHeadroomFromScreenPropertiesIfNeeded();
    void updateHeadroomFromScreenProperties();
#endif // HAVE(SUPPORT_HDR_DISPLAY)
    void updateMemoryCost() const;

    struct Configuration {
        Ref<GPUDevice> device;
        GPUTextureFormat format { GPUTextureFormat::R8unorm };
        GPUTextureUsageFlags usage { GPUTextureUsage::RENDER_ATTACHMENT };
        Vector<GPUTextureFormat> viewFormats;
        PredefinedColorSpace colorSpace { PredefinedColorSpace::SRGB };
        GPUCanvasToneMapping toneMapping;
        GPUCanvasAlphaMode compositingAlphaMode { GPUCanvasAlphaMode::Opaque };
        uint32_t renderBufferCount { 0 };
        unsigned frameCount { 0 };
        std::optional<unsigned> lastPresentedFrameIndex;
        MachSendRight lastPresentedDisplayBuffer;
    };
    std::optional<Configuration> m_configuration;

    const Ref<GPUDisplayBufferDisplayDelegate> m_layerContentsDisplayDelegate;
    // The integration that m_compositorIntegration and m_presentationContext came from.
    Ref<WebGPUIntegration> m_integration;
    Ref<GPUCompositorIntegration> m_compositorIntegration;
    Ref<GPUPresentationContext> m_presentationContext;
    RefPtr<GPUTexture> m_currentTexture;
    WebGPUFramePacer m_framePacer;
    std::optional<FramesPerSecond> m_lastPreferredFrameRate;
    bool m_isRegisteredForPacing { false };

    GPUIntegerCoordinate m_width { 0 };
    GPUIntegerCoordinate m_height { 0 };
#if HAVE(SUPPORT_HDR_DISPLAY)
    using ScreenPropertiesChangedObserver = Observer<void(PlatformDisplayID)>;
    const RefPtr<ScreenPropertiesChangedObserver> m_screenPropertiesChangedObserver;
    const RefPtr<GPUOffMainThreadScreenHeadroom> m_offMainThreadScreenHeadroom;
    PlatformDynamicRangeLimit m_dynamicRangeLimit { PlatformDynamicRangeLimit::initialValue() };
    float m_currentEDRHeadroom { 1 };
    float m_screenEDRHeadroom { 0.f };
    bool m_screenSuppressEDR { false };
    bool m_suppressEDR { false };
#endif // HAVE(SUPPORT_HDR_DISPLAY)
    bool m_compositingResultsNeedsUpdating { false };
    RefPtr<ImageBuffer> m_readDisplayBuffer; // Temporary until content is provided as NativeImage.
    RefPtr<NativeImage> m_readDisplayBufferImage;
};

} // namespace WebCore

#endif // ENABLE(WEBGPU)
