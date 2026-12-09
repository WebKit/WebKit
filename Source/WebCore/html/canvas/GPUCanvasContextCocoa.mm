/*
 * Copyright (C) 2021-2025 Apple Inc. All rights reserved.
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

#include "config.h"
#include "GPUCanvasContextCocoa.h"

#if ENABLE(WEBGPU)

#include "Chrome.h"
#include "ChromeClient.h"
#include "ColorSpace.h"
#include "Document.h"
#include "DocumentPage.h"
#include "GPUAdapter.h"
#include "GPUCanvasConfiguration.h"
#include "GPUDevice.h"
#include "GPUPresentationContext.h"
#include "GPUPresentationContextDescriptor.h"
#include "GPUTextureDescriptor.h"
#include "GraphicsClient.h"
#include "GraphicsLayerContentsDisplayDelegate.h"
#include "GraphicsLayerEnums.h"
#include "ImageBitmap.h"
#include "InspectorInstrumentation.h"
#include "NativeImage.h"
#include "Page.h"
#include "PlaceholderRenderingContextSource.h"
#include "PlatformCALayerDelegatedContents.h"
#include "PlatformDynamicRangeLimit.h"
#include "PlatformScreen.h"
#include "RenderBox.h"
#include "RenderingUpdateScheduler.h"
#include "ScreenProperties.h"
#include "ScriptExecutionContext.h"
#include "Settings.h"
#include "TaskSource.h"
#include "VideoFrame.h"
#include <wtf/TZoneMallocInlines.h>
#include <wtf/ThreadSafeRefCounted.h>

namespace WebCore {

class GPUDisplayBufferDisplayDelegate final : public GraphicsLayerContentsDisplayDelegate {
public:
    NODELETE static Ref<GPUDisplayBufferDisplayDelegate> create(bool isOpaque = true, float contentsScale = 1)
    {
        return adoptRef(*new GPUDisplayBufferDisplayDelegate(isOpaque, contentsScale));
    }
    // GraphicsLayerContentsDisplayDelegate overrides.
    void prepareToDelegateDisplay(PlatformCALayer& layer) final
    {
        layer.setOpaque(m_isOpaque);
        layer.setContentsScale(m_contentsScale);
        layer.setContentsFormat(m_contentsFormat);
    }
    void display(PlatformCALayer& layer) final
    {
        if (layer.isOpaque() != m_isOpaque)
            layer.setOpaque(m_isOpaque);
        if (m_displayBuffer) {
            layer.setContentsFormat(m_contentsFormat);
            layer.setDelegatedContents({ MachSendRight { m_displayBuffer }, { } });
        } else
            layer.clearContents();
    }
    NODELETE GraphicsLayerCompositingCoordinatesOrientation orientation() const final
    {
        return GraphicsLayerCompositingCoordinatesOrientation::TopDown;
    }
    void setDisplayBuffer(WTF::MachSendRight& displayBuffer)
    {
        if (!displayBuffer) {
            m_displayBuffer = { };
            return;
        }

        if (m_displayBuffer && displayBuffer.sendRight() == m_displayBuffer.sendRight())
            return;

        m_displayBuffer = MachSendRight { displayBuffer };
    }
    NODELETE void setContentsFormat(ContentsFormat contentsFormat)
    {
        m_contentsFormat = contentsFormat;
    }
    NODELETE ContentsFormat contentsFormat() const { return m_contentsFormat; }
    NODELETE bool isOpaque() const { return m_isOpaque; }
    NODELETE void setOpaque(bool opaque)
    {
        m_isOpaque = opaque;
    }
    NODELETE bool hasExtendedRange() const
    {
#if ENABLE(PIXEL_FORMAT_RGBA16F)
        return m_contentsFormat == ContentsFormat::RGBA16F;
#else
        return false;
#endif
    }
private:
    GPUDisplayBufferDisplayDelegate(bool isOpaque, float contentsScale)
        : m_contentsScale(contentsScale)
        , m_isOpaque(isOpaque)
    {
    }
    WTF::MachSendRight m_displayBuffer;
    const float m_contentsScale;
    bool m_isOpaque;
    ContentsFormat m_contentsFormat { ContentsFormat::RGBA8 };
};

#if HAVE(SUPPORT_HDR_DISPLAY)
struct ScreenHeadroom {
    float maxEDRHeadroom { 1.f };
    bool suppressEDR { false };

    NODELETE friend bool operator==(const ScreenHeadroom&, const ScreenHeadroom&) = default;
};

static ScreenHeadroom gatherScreenHeadroom()
{
    assertIsMainThread();
    ScreenHeadroom result;
    auto screen = PlatformScreen::singleton();
    for (const auto& screenData : screen->screenProperties().screenDataMap.values()) {
        result.maxEDRHeadroom = std::max(result.maxEDRHeadroom, screenData.currentEDRHeadroom);
        result.suppressEDR |= screenData.suppressEDR;
    }
    return result;
}

class GPUOffMainThreadScreenHeadroom final : public ThreadSafeRefCounted<GPUOffMainThreadScreenHeadroom> {
public:
    NODELETE static Ref<GPUOffMainThreadScreenHeadroom> create() { return adoptRef(*new GPUOffMainThreadScreenHeadroom); }

    // Screen properties are only available on the main thread, but this must never wait on it: the main
    // thread can itself be blocked on the calling worker, e.g. while terminating it. Returns the last
    // value the main thread gathered, if any, and asks it for a fresh one. didChange runs on the main
    // thread when the fresh value differs from the one returned.
    std::optional<ScreenHeadroom> read(Function<void(ScreenHeadroom)>&& didChange)
    {
        Locker locker { m_lock };
        if (!m_isRefreshing) {
            m_isRefreshing = true;
            callOnMainThread([protectedThis = Ref { *this }, didChange = WTF::move(didChange)] {
                auto headroom = gatherScreenHeadroom();
                bool changed;
                {
                    Locker locker { protectedThis->m_lock };
                    changed = protectedThis->m_headroom != headroom;
                    protectedThis->m_headroom = headroom;
                    protectedThis->m_isRefreshing = false;
                }
                if (changed)
                    didChange(headroom);
            });
        }
        return m_headroom;
    }

private:
    GPUOffMainThreadScreenHeadroom() = default;

    Lock m_lock;
    std::optional<ScreenHeadroom> m_headroom WTF_GUARDED_BY_LOCK(m_lock);
    bool m_isRefreshing WTF_GUARDED_BY_LOCK(m_lock) { false };
};
#endif // HAVE(SUPPORT_HDR_DISPLAY)

WTF_MAKE_TZONE_ALLOCATED_IMPL(GPUCanvasContextCocoa);

std::unique_ptr<GPUCanvasContext> GPUCanvasContext::create(CanvasBase& canvas, GPU& gpu, Document* document)
{
    auto context = GPUCanvasContextCocoa::create(canvas, gpu, document);
    if (context)
        context->suspendIfNeeded();
    return context;
}

NODELETE static GPUPresentationContextDescriptor presentationContextDescriptor(GPUCompositorIntegration& compositorIntegration)
{
    return GPUPresentationContextDescriptor {
        compositorIntegration,
    };
}

std::unique_ptr<GPUCanvasContextCocoa> GPUCanvasContextCocoa::create(CanvasBase& canvas, GPU& gpu, Document* document)
{
    Ref backing = gpu.backing();
    RefPtr compositorIntegration = GPU::createCompositorIntegration(backing);
    if (!compositorIntegration)
        return nullptr;
    RefPtr presentationContext = GPU::createPresentationContext(backing, presentationContextDescriptor(*compositorIntegration));
    if (!presentationContext)
        return nullptr;
    return std::unique_ptr<GPUCanvasContextCocoa>(new GPUCanvasContextCocoa(canvas, WTF::move(backing), compositorIntegration.releaseNonNull(), presentationContext.releaseNonNull(), document));
}

static GPUIntegerCoordinate getCanvasWidth(const GPUCanvasContext::CanvasType& canvas)
{
    return WTF::switchOn(canvas,
        [](const GCPersistent<HTMLCanvasElement>& htmlCanvas) -> GPUIntegerCoordinate {
            return htmlCanvas->width();
        }
#if ENABLE(OFFSCREEN_CANVAS)
        , [](const Ref<OffscreenCanvas>& offscreenCanvas) -> GPUIntegerCoordinate {
            return offscreenCanvas->width();
        }
#endif
    );
}

static GPUIntegerCoordinate getCanvasHeight(const GPUCanvasContext::CanvasType& canvas)
{
    return WTF::switchOn(canvas,
        [](const GCPersistent<HTMLCanvasElement>& htmlCanvas) -> GPUIntegerCoordinate {
            return htmlCanvas->height();
        }
#if ENABLE(OFFSCREEN_CANVAS)
        , [](const Ref<OffscreenCanvas>& offscreenCanvas) -> GPUIntegerCoordinate {
            return offscreenCanvas->height();
        }
#endif
    );
}

GPUCanvasContext::CanvasType GPUCanvasContextCocoa::htmlOrOffscreenCanvas() const
{
    if (auto* canvas = htmlCanvas())
        return GCPersistent { canvas };
    return downcast<OffscreenCanvas>(canvasBase());
}

GPUCanvasContextCocoa::GPUCanvasContextCocoa(CanvasBase& canvas, Ref<WebGPUIntegration>&& integration, Ref<GPUCompositorIntegration>&& compositorIntegration, Ref<GPUPresentationContext>&& presentationContext, Document* document)
    : GPUCanvasContext(canvas)
    , m_layerContentsDisplayDelegate(GPUDisplayBufferDisplayDelegate::create())
    , m_integration(WTF::move(integration))
    , m_compositorIntegration(WTF::move(compositorIntegration))
    , m_presentationContext(WTF::move(presentationContext))
    , m_width(getCanvasWidth(htmlOrOffscreenCanvas()))
    , m_height(getCanvasHeight(htmlOrOffscreenCanvas()))
{
#if HAVE(SUPPORT_HDR_DISPLAY)
    if (document) {
        lazyInitialize(m_screenPropertiesChangedObserver, ScreenPropertiesChangedObserver::create([weakThis = WeakPtr { *this }](PlatformDisplayID displayID) {
            RefPtr protectedThis = weakThis.get();
            if (!protectedThis)
                return;

            Ref screen = PlatformScreen::singleton();
            if (auto* screenData = screen->screenData(displayID))
                protectedThis->updateScreenHeadroom(screenData->currentEDRHeadroom, screenData->suppressEDR);
        }));
        document->addScreenPropertiesChangedObserver(*m_screenPropertiesChangedObserver);
    }
#else
    UNUSED_PARAM(document);
#endif
}

GPUCanvasContextCocoa::~GPUCanvasContextCocoa()
{
    protect(m_presentationContext)->unconfigure();
    CanvasRenderingContext::updateMemoryCost(0);

    if (auto configuration = std::exchange(m_configuration, std::nullopt))
        InspectorInstrumentation::didChangeGPUDeviceClientNodes(configuration->device);
}

#if HAVE(SUPPORT_HDR_DISPLAY)
void GPUCanvasContextCocoa::updateContentsHeadroom()
{
    if (!m_layerContentsDisplayDelegate->hasExtendedRange())
        return;

    protect(m_compositorIntegration)->updateContentsHeadroom(headroomForDynamicRangeLimit(m_dynamicRangeLimit, m_currentEDRHeadroom, m_suppressEDR));
}

void GPUCanvasContextCocoa::updateHeadroomFromScreenProperties()
{
    updateScreenHeadroom(m_screenEDRHeadroom, m_screenSuppressEDR);
}

void GPUCanvasContextCocoa::updateScreenHeadroom(float currentEDRHeadroom, bool suppressEDR)
{
    if (m_suppressEDR == suppressEDR && m_currentEDRHeadroom == currentEDRHeadroom)
        return;

    m_currentEDRHeadroom = currentEDRHeadroom;
    m_suppressEDR = suppressEDR;
    updateContentsHeadroom();
}

void GPUCanvasContextCocoa::updateScreenHeadroomFromScreenPropertiesIfNeeded()
{
    if (!m_layerContentsDisplayDelegate->hasExtendedRange())
        return;

    ScreenHeadroom headroom;
    if (isMainThread())
        headroom = gatherScreenHeadroom();
    else {
        if (!m_offMainThreadScreenHeadroom)
            lazyInitialize(m_offMainThreadScreenHeadroom, GPUOffMainThreadScreenHeadroom::create());
        RefPtr scriptExecutionContext = protect(canvasBase())->scriptExecutionContext();
        if (!scriptExecutionContext)
            return;
        auto cachedHeadroom = m_offMainThreadScreenHeadroom->read([contextIdentifier = scriptExecutionContext->identifier(), weakThis = WeakPtr { *this }](ScreenHeadroom headroom) mutable {
            ScriptExecutionContext::postTaskTo(contextIdentifier, [weakThis = WTF::move(weakThis), headroom](ScriptExecutionContext&) {
                if (RefPtr protectedThis = weakThis.get())
                    protectedThis->updateScreenHeadroom(headroom.maxEDRHeadroom, headroom.suppressEDR);
            });
        });
        // Until the main thread first answers, keep the current headroom; didChange applies its answer.
        if (!cachedHeadroom)
            return;
        headroom = *cachedHeadroom;
    }

    updateScreenHeadroom(headroom.maxEDRHeadroom, headroom.suppressEDR);
}

#if ENABLE(PIXEL_FORMAT_RGBA16F)
void GPUCanvasContextCocoa::setDynamicRangeLimit(PlatformDynamicRangeLimit dynamicRangeLimit)
{
    if (m_dynamicRangeLimit == dynamicRangeLimit)
        return;

    m_dynamicRangeLimit = dynamicRangeLimit;

    updateScreenHeadroomFromScreenPropertiesIfNeeded();

    updateContentsHeadroom();
}

std::optional<double> GPUCanvasContextCocoa::getEffectiveDynamicRangeLimitValue() const
{
    return effectiveDynamicRangeLimit(m_dynamicRangeLimit, m_suppressEDR).value();
}
#endif // ENABLE(PIXEL_FORMAT_RGBA16F)
#endif // HAVE(SUPPORT_HDR_DISPLAY)

void GPUCanvasContextCocoa::didUpdateCanvasSizeProperties(bool)
{
    if (RefPtr currentTexture = m_currentTexture) {
        currentTexture->destroy();
        m_currentTexture = nullptr;
    }
    m_readDisplayBuffer = nullptr;
    m_readDisplayBufferImage = nullptr;
    updateMemoryCost();
    auto newSize = canvasBase().size();
    auto newWidth = static_cast<GPUIntegerCoordinate>(newSize.width());
    auto newHeight = static_cast<GPUIntegerCoordinate>(newSize.height());
    if (m_width == newWidth && m_height == newHeight)
        return;

    m_width = newWidth;
    m_height = newHeight;

    auto configuration = WTF::move(m_configuration);
    m_configuration.reset();
    unconfigure();
    if (configuration) {
        GPUCanvasConfiguration canvasConfiguration {
            configuration->device,
            configuration->format,
            configuration->usage,
            configuration->viewFormats,
            configuration->colorSpace,
            configuration->toneMapping,
            configuration->compositingAlphaMode,
        };
        if (configure(WTF::move(canvasConfiguration), true).hasException())
            InspectorInstrumentation::didChangeGPUDeviceClientNodes(configuration->device);
    }
}

NODELETE static PixelFormat readbackPixelFormat(PixelFormat format)
{
    // ImageBufferCGBitmapBackend only supports BGRA8 and RGBA16F.
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    if (format == PixelFormat::RGBA16F)
        return format;
#else
    UNUSED_PARAM(format);
#endif
    return PixelFormat::BGRA8;
}

static void drawDisplayBufferImage(NativeImage& image, ImageBuffer& buffer)
{
    auto& context = buffer.context();
    GraphicsContextStateSaver stateSaver(context);
    context.setImageInterpolationQuality(InterpolationQuality::DoNotInterpolate);
    context.drawNativeImage(image, FloatRect { { }, buffer.logicalSize() }, FloatRect { { }, image.size() }, { CompositeOperator::Copy });
}

RefPtr<ImageBuffer> GPUCanvasContextCocoa::surfaceBufferToImageBuffer(SurfaceBuffer sourceBuffer)
{
    RefPtr scriptExecutionContext = protect(canvasBase())->scriptExecutionContext();
    if (!scriptExecutionContext)
        return nullptr;
    const auto size = canvasBase().size();
    if (size.isEmpty())
        return nullptr;
    RefPtr image = m_configuration ? surfaceBufferToNativeImage(sourceBuffer) : nullptr;
    if (!m_readDisplayBuffer) {
        m_readDisplayBuffer = ImageBuffer::create(size, RenderingMode::Accelerated, RenderingPurpose::Canvas, 1, colorSpace(), readbackPixelFormat(pixelFormat()), scriptExecutionContext->graphicsClient());
        updateMemoryCost();
    }
    RefPtr<ImageBuffer> buffer = m_readDisplayBuffer;
    if (!buffer || !image)
        return buffer;
    drawDisplayBufferImage(*image, *buffer);
    return buffer;
}

uint32_t GPUCanvasContextCocoa::displayBufferIndexForReading(SurfaceBuffer sourceBuffer)
{
    ASSERT(m_configuration);

    // FIXME: https://bugs.webkit.org/show_bug.cgi?id=294654 - OffscreenCanvas may not reflect the display the OffscreenCanvas is displayed on during background / resume
#if HAVE(SUPPORT_HDR_DISPLAY)
    updateScreenHeadroomFromScreenPropertiesIfNeeded();
#endif

    if (m_configuration->lastPresentedFrameIndex && (sourceBuffer == SurfaceBuffer::DisplayBufferForInspector || !m_compositingResultsNeedsUpdating))
        return *m_configuration->lastPresentedFrameIndex;

    // The frame is presented before it is read. The read is sent after the presentation, so it
    // reads the presented frame.
    auto frameCount = m_configuration->frameCount;
    protect(m_compositorIntegration)->prepareForDisplay(frameCount, [weakThis = WeakPtr { *this }](MachSendRight&&, std::optional<uint32_t> replacedRenderBufferIndex) {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;
        if (replacedRenderBufferIndex)
            protect(protectedThis->m_presentationContext)->renderBufferWasReplaced(*replacedRenderBufferIndex);
    });
    return frameCount;
}

RefPtr<NativeImage> GPUCanvasContextCocoa::surfaceBufferToNativeImage(SurfaceBuffer sourceBuffer)
{
    // The inspector reads the last presented frame instead of the current contents, so it does not
    // use the cached image of the read buffer.
    bool useCache = sourceBuffer != SurfaceBuffer::DisplayBufferForInspector;
    if (useCache && m_readDisplayBufferImage)
        return m_readDisplayBufferImage;
    const auto size = canvasBase().size();
    if (size.isEmpty())
        return nullptr;
    RefPtr<NativeImage> image;
    if (m_configuration)
        image = protect(m_compositorIntegration)->copyNativeImage(displayBufferIndexForReading(sourceBuffer));
    else {
        // The drawing buffer of an unconfigured context is transparent black.
        image = ImageBuffer::sinkIntoNativeImage(ImageBuffer::create(size, RenderingMode::Unaccelerated, RenderingPurpose::Unspecified, 1, colorSpace(), PixelFormat::BGRA8));
    }
    // The image is cached, as reading the display buffer again would make a new copy. The cached
    // image is discarded whenever the contents of the canvas change.
    if (!useCache)
        return image;
    m_readDisplayBufferImage = WTF::move(image);
    updateMemoryCost();
    return m_readDisplayBufferImage;
}

#if ENABLE(MEDIA_STREAM) || ENABLE(WEB_CODECS)
RefPtr<VideoFrame> GPUCanvasContextCocoa::surfaceBufferToVideoFrame(SurfaceBuffer sourceBuffer)
{
    if (!m_configuration || canvasBase().size().isEmpty())
        return nullptr;
    return protect(m_compositorIntegration)->copyVideoFrame(displayBufferIndexForReading(sourceBuffer));
}
#endif

RefPtr<ImageBuffer> GPUCanvasContextCocoa::transferToImageBuffer()
{
    RefPtr scriptExecutionContext = protect(canvasBase())->scriptExecutionContext();
    if (!scriptExecutionContext)
        return nullptr;
    const auto size = canvasBase().size();
    if (size.isEmpty())
        return nullptr;
    RefPtr buffer = ImageBuffer::create(size, RenderingMode::Accelerated, RenderingPurpose::Canvas, 1, colorSpace(), readbackPixelFormat(pixelFormat()), scriptExecutionContext->graphicsClient());
    if (!buffer)
        return nullptr;
    Ref<ImageBuffer> bufferRef = buffer.releaseNonNull();
    if (m_configuration) {
        auto frameCount = m_configuration->frameCount;
        m_currentTexture = nullptr;
        // The frame has to be presented before it can be read. For a texture format the surface
        // cannot hold as it stands, such as rgba16float, presenting is the step that converts the
        // rendered frame into the surface being read here, so reading first hands back a frame
        // that has not been drawn yet.
        Ref compositorIntegration = m_compositorIntegration;
        compositorIntegration->prepareForDisplay(frameCount, [weakThis = WeakPtr { *this }](MachSendRight&&, std::optional<uint32_t> replacedRenderBufferIndex) {
            RefPtr protectedThis = weakThis.get();
            if (!protectedThis)
                return;
            if (replacedRenderBufferIndex)
                protect(protectedThis->m_presentationContext)->renderBufferWasReplaced(*replacedRenderBufferIndex);
        });
        if (RefPtr image = compositorIntegration->copyNativeImage(frameCount))
            drawDisplayBufferImage(*image, bufferRef);
        // Transferring a frame away ends it, so the texture the page drew into expires and the next
        // getCurrentTexture() has to hand back a new one.
        protect(m_presentationContext)->present();
        m_configuration->lastPresentedFrameIndex = std::nullopt;
        m_configuration->lastPresentedDisplayBuffer = { };
        m_readDisplayBuffer = nullptr;
        m_readDisplayBufferImage = nullptr;
        updateMemoryCost();
    }
    return bufferRef;
}

bool GPUCanvasContextCocoa::hasFrameForPlaceholder() const
{
    if (!m_configuration)
        return true;
    return m_configuration->lastPresentedFrameIndex || m_compositingResultsNeedsUpdating;
}

#if ENABLE(OFFSCREEN_CANVAS)
bool GPUCanvasContextCocoa::commitToPlaceholder(PlaceholderRenderingContextSource& source, const std::optional<IntRect>&)
{
    if (!m_configuration || !m_configuration->lastPresentedFrameIndex || !m_configuration->lastPresentedDisplayBuffer)
        return false;
#if HAVE(SUPPORT_HDR_DISPLAY)
    updateScreenHeadroomFromScreenPropertiesIfNeeded();
#endif
    Ref canvas = canvasBase();
    return source.setPlaceholderSurface(m_configuration->lastPresentedDisplayBuffer, m_layerContentsDisplayDelegate->contentsFormat(), canvas->size(), canvas->originClean(), m_layerContentsDisplayDelegate->isOpaque());
}
#endif

GPUCanvasContext::CanvasType GPUCanvasContextCocoa::canvas()
{
    return htmlOrOffscreenCanvas();
}

static bool equalConfigurations(const auto& a, const auto& b)
{
    return a.device.ptr()   == b.device.ptr()
        && a.format         == b.format
        && a.usage          == b.usage
        && a.viewFormats    == b.viewFormats
        && a.colorSpace     == b.colorSpace;
}

static ColorSpace toWebCoreColorSpace(const PredefinedColorSpace& colorSpace, const GPUCanvasToneMapping& toneMapping)
{
    switch (colorSpace) {
    case PredefinedColorSpace::SRGB:
        return toneMapping.mode == GPUCanvasToneMappingMode::Standard ? ColorSpace::SRGB() : ColorSpace::ExtendedSRGB();
    case PredefinedColorSpace::SRGBLinear:
        return toneMapping.mode == GPUCanvasToneMappingMode::Standard ? ColorSpace::LinearSRGB() : ColorSpace::ExtendedLinearSRGB();
#if ENABLE(PREDEFINED_COLOR_SPACE_DISPLAY_P3)
    case PredefinedColorSpace::DisplayP3:
        return toneMapping.mode == GPUCanvasToneMappingMode::Standard ? ColorSpace::DisplayP3() : ColorSpace::ExtendedDisplayP3();
    case PredefinedColorSpace::DisplayP3Linear:
        return toneMapping.mode == GPUCanvasToneMappingMode::Standard ? ColorSpace::LinearDisplayP3() : ColorSpace::ExtendedLinearDisplayP3();
#endif
#if ENABLE(PREDEFINED_COLOR_SPACE_REC2100)
    case PredefinedColorSpace::Rec2100HLG:
        return ColorSpace::Rec2100HLG();
    case PredefinedColorSpace::Rec2100PQ:
        return ColorSpace::Rec2100PQ();
    case PredefinedColorSpace::Rec2100Linear:
        return ColorSpace::ExtendedLinearRec2020();
#endif
    }

    return ColorSpace::SRGB();
}

NODELETE static WebGPU::TextureFormat computeTextureFormat(GPUTextureFormat format, GPUCanvasToneMappingMode toneMappingMode)
{
    // Force Bgra8unorm to both: clamp color values to SDR, and opt out of CALayer HDR.
    if (format == GPUTextureFormat::Rgba16float && toneMappingMode == GPUCanvasToneMappingMode::Standard)
        return WebGPU::TextureFormat::Bgra8unorm;

    return WebCore::convertToBacking(format);
}

NODELETE static bool isSupportedContextFormat(GPUTextureFormat format)
{
    return format == GPUTextureFormat::Bgra8unorm || format == GPUTextureFormat::Rgba8unorm || format == GPUTextureFormat::Rgba16float;
}

ExceptionOr<void> GPUCanvasContextCocoa::configure(GPUCanvasConfiguration&& configuration, bool dueToReshape)
{
    if (isConfigured()) {
        if (dueToReshape && equalConfigurations(*m_configuration, configuration))
            return { };

        unconfigure();
    }

    if (configuration.usage & GPUTextureUsage::TRANSIENT_ATTACHMENT)
        return Exception { ExceptionCode::TypeError, "GPUCanvasContextCocoa::configure: Can not configure a canvas with a transient backing"_s };

    if (auto error = protect(configuration.device)->errorValidatingSupportedFormat(configuration.format))
        return Exception { ExceptionCode::TypeError, makeString("GPUCanvasContext.configure: Unsupported texture format: "_s, *error) };

    for (auto viewFormat : configuration.viewFormats) {
        if (auto error = protect(configuration.device)->errorValidatingSupportedFormat(viewFormat))
            return Exception { ExceptionCode::TypeError, makeString("Unsupported texture view format: "_s, *error) };
    }

    if (!isSupportedContextFormat(configuration.format))
        return Exception { ExceptionCode::TypeError, "GPUCanvasContext.configure: Unsupported context format."_s };

    // The device and the objects that present it have to come from the same integration. A canvas
    // that outlived its GPU process holds objects from a lost one, so a device from the integration
    // that replaced it brings new ones.
    Ref integration = protect(configuration.device)->integration();
    if (integration.ptr() != m_integration.ptr()) {
        RefPtr compositorIntegration = GPU::createCompositorIntegration(integration);
        RefPtr presentationContext = compositorIntegration ? GPU::createPresentationContext(integration, presentationContextDescriptor(*compositorIntegration)) : nullptr;
        if (!presentationContext)
            return Exception { ExceptionCode::InvalidStateError, "GPUCanvasContext.configure: Unable to configure."_s };
        m_integration = WTF::move(integration);
        m_compositorIntegration = compositorIntegration.releaseNonNull();
        m_presentationContext = presentationContext.releaseNonNull();
    }

    if (configuration.toneMapping.mode != GPUCanvasToneMappingMode::Standard) {
#if ENABLE(HDR_FOR_WEBGPU)
        RefPtr scriptExecutionContext = protect(canvasBase())->scriptExecutionContext();
        if (!scriptExecutionContext || !scriptExecutionContext->settingsValues().webGPUHDREnabled)
            configuration.toneMapping.mode = GPUCanvasToneMappingMode::Standard;
#else
        configuration.toneMapping.mode = GPUCanvasToneMappingMode::Standard;
#endif
    }

    auto textureFormat = computeTextureFormat(configuration.format, configuration.toneMapping.mode);
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    // Only use RGBA16F when CALayer HDR is needed.
    m_layerContentsDisplayDelegate->setContentsFormat(textureFormat != WebGPU::TextureFormat::Rgba16float ? ContentsFormat::RGBA8 : ContentsFormat::RGBA16F);
#endif

#if HAVE(SUPPORT_HDR_DISPLAY)
    m_currentEDRHeadroom = 0.f;
    m_suppressEDR = false;
#endif // HAVE(SUPPORT_HDR_DISPLAY)
    auto renderBufferCount = protect(m_compositorIntegration)->recreateRenderBuffers(m_width, m_height, toWebCoreColorSpace(configuration.colorSpace, configuration.toneMapping), configuration.alphaMode == GPUCanvasAlphaMode::Premultiplied ? WebCore::AlphaPremultiplication::Premultiplied : WebCore::AlphaPremultiplication::Unpremultiplied, textureFormat, protect(configuration.device->backing()));
    // FIXME: This ASSERT() is wrong. It's totally possible for the IPC to the GPU process to timeout if the GPUP is busy, and return nothing here.
    ASSERT(renderBufferCount);

#if HAVE(SUPPORT_HDR_DISPLAY)
    updateScreenHeadroomFromScreenPropertiesIfNeeded();
#endif

    bool reportValidationErrors = !dueToReshape;
    if (!protect(m_presentationContext)->configure(configuration, m_width, m_height, reportValidationErrors))
        return Exception { ExceptionCode::InvalidStateError, "GPUCanvasContext.configure: Unable to configure."_s };

    m_layerContentsDisplayDelegate->setOpaque(configuration.alphaMode == GPUCanvasAlphaMode::Opaque);
    m_configuration = {
        configuration.device,
        configuration.format,
        configuration.usage,
        configuration.viewFormats,
        configuration.colorSpace,
        configuration.toneMapping,
        configuration.alphaMode,
        renderBufferCount,
        0,
        std::nullopt,
        { },
    };
    updateMemoryCost();
    if (!dueToReshape)
        InspectorInstrumentation::didChangeGPUDeviceClientNodes(protect(m_configuration->device));
    return { };
}

ExceptionOr<void> GPUCanvasContextCocoa::configure(GPUCanvasConfiguration&& configuration)
{
    if (isRec2100ColorSpace(configuration.colorSpace))
        return Exception { ExceptionCode::TypeError, "GPUCanvasContext.configure: Rec. 2100 color spaces are not supported"_s };

    return configure(WTF::move(configuration), false);
}

void GPUCanvasContextCocoa::unconfigure()
{
    if (m_isRegisteredForPacing) {
        if (RefPtr page = this->page())
            page->removeGPUCanvasRequestingRenderingUpdatePacing(*this);
        m_isRegisteredForPacing = false;
    }
    m_framePacer.reset();
    m_lastPreferredFrameRate = std::nullopt;
    protect(m_presentationContext)->unconfigure();
    auto configuration = std::exchange(m_configuration, std::nullopt);
    m_currentTexture = nullptr;
    m_readDisplayBuffer = nullptr;
    m_readDisplayBufferImage = nullptr;
    updateMemoryCost();
    ASSERT(!isConfigured());

    if (configuration)
        InspectorInstrumentation::didChangeGPUDeviceClientNodes(configuration->device);
}

std::optional<GPUCanvasConfiguration> GPUCanvasContextCocoa::getConfiguration() const
{
    std::optional<GPUCanvasConfiguration> configuration;
    if (m_configuration) {
        configuration.emplace(GPUCanvasConfiguration {
            m_configuration->device,
            m_configuration->format,
            m_configuration->usage,
            m_configuration->viewFormats,
            m_configuration->colorSpace,
            m_configuration->toneMapping,
            m_configuration->compositingAlphaMode,
        });
    }

    return configuration;
}

ExceptionOr<Ref<GPUTexture>> GPUCanvasContextCocoa::getCurrentTexture()
{
    if (!isConfigured())
        return Exception { ExceptionCode::InvalidStateError, "GPUCanvasContextCocoa::getCurrentTexture: canvas is not configured"_s };

    RefPtr currentTexture = m_currentTexture;
    if (currentTexture)
        return currentTexture.releaseNonNull();

    willUpdateDisplayBufferContents();
    m_currentTexture = protect(m_presentationContext)->getCurrentTexture(m_configuration->frameCount);
    currentTexture = m_currentTexture;

    // The texture expires once the task it was handed out in has run to completion, so that the
    // next task draws a new frame instead of drawing over the frame this one has finished. Presenting
    // expires it too, but that happens later in the rendering update than the animation frame
    // callbacks do, so waiting for it would hand the same texture, and the previous frame's contents,
    // to the first animation frame callback that asks for one.
    if (RefPtr scriptExecutionContext = protect(canvasBase())->scriptExecutionContext()) {
        scriptExecutionContext->queueTask(TaskSource::WebGPU, [weakThis = WeakPtr { *this }, texture = currentTexture] {
            RefPtr protectedThis = weakThis.get();
            // Anything which expired the texture in the meantime, presenting above all, has already
            // moved on to a new frame.
            if (!protectedThis || protectedThis->m_currentTexture != texture)
                return;
            protectedThis->expireCurrentTexture();
        });
    }

    return currentTexture.releaseNonNull();
}

PixelFormat GPUCanvasContextCocoa::pixelFormat() const
{
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    if (m_configuration)
        return m_configuration->toneMapping.mode == GPUCanvasToneMappingMode::Extended ? PixelFormat::RGBA16F : PixelFormat::BGRA8;
#endif
    return PixelFormat::BGRX8;
}

bool GPUCanvasContextCocoa::isOpaque() const
{
    if (m_configuration)
        return m_configuration->compositingAlphaMode == GPUCanvasAlphaMode::Opaque;
    return true;
}

ColorSpace GPUCanvasContextCocoa::colorSpace() const
{
    if (!m_configuration)
        return ColorSpace::SRGB();

    return toWebCoreColorSpace(m_configuration->colorSpace, m_configuration->toneMapping);
}

RefPtr<GraphicsLayerContentsDisplayDelegate> GPUCanvasContextCocoa::layerContentsDisplayDelegate()
{
    return m_layerContentsDisplayDelegate.ptr();
}

void GPUCanvasContextCocoa::expireCurrentTexture()
{
    if (RefPtr currentTexture = m_currentTexture)
        currentTexture->destroy();
    m_currentTexture = nullptr;
}

void GPUCanvasContextCocoa::present(uint32_t frameIndex)
{
    if (!m_configuration)
        return;

    m_compositingResultsNeedsUpdating = false;
    m_configuration->lastPresentedFrameIndex = frameIndex;
    m_configuration->frameCount = (m_configuration->frameCount + 1) % m_configuration->renderBufferCount;
    expireCurrentTexture();
    protect(m_presentationContext)->present();
}

void GPUCanvasContextCocoa::prepareForDisplay()
{
    if (!isConfigured())
        return;
    m_readDisplayBuffer = nullptr;
    m_readDisplayBufferImage = nullptr;
    updateMemoryCost();
    ASSERT(m_configuration->frameCount < m_configuration->renderBufferCount);

    auto frameIndex = m_configuration->frameCount;
    protect(m_compositorIntegration)->prepareForDisplay(frameIndex, [weakThis = WeakPtr { *this }, frameIndex](MachSendRight&& displayBuffer, std::optional<uint32_t> replacedRenderBufferIndex) {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;
        if (replacedRenderBufferIndex)
            protect(protectedThis->m_presentationContext)->renderBufferWasReplaced(*replacedRenderBufferIndex);
        if (frameIndex >= protectedThis->m_configuration->renderBufferCount)
            return;
        protectedThis->m_configuration->lastPresentedDisplayBuffer = WTF::move(displayBuffer);
        protectedThis->m_layerContentsDisplayDelegate->setDisplayBuffer(protectedThis->m_configuration->lastPresentedDisplayBuffer);
        protectedThis->present(frameIndex);
        protectedThis->updateFramePacing();
    });
}

Page* GPUCanvasContextCocoa::page() const
{
    auto* document = dynamicDowncast<Document>(protect(canvasBase())->scriptExecutionContext());
    return document ? document->page() : nullptr;
}

void GPUCanvasContextCocoa::updateFramePacing()
{
    RefPtr page = this->page();
    if (!page)
        return;

    if (auto nominal = page->displayNominalFramesPerSecond())
        m_framePacer.setDisplayNominalFramesPerSecond(*nominal);

    auto now = MonotonicTime::now();
    auto gpuCost = protect(m_compositorIntegration)->lastFrameGPUCost();
    auto presentStall = protect(m_compositorIntegration)->lastFramePresentStall();
    m_framePacer.recordFrame(gpuCost, presentStall, now);

    if (!m_isRegisteredForPacing) {
        page->addGPUCanvasRequestingRenderingUpdatePacing(*this);
        m_isRegisteredForPacing = true;
    }

    auto preferred = m_framePacer.preferredFramesPerSecond(now);
    if (preferred != m_lastPreferredFrameRate) {
        m_lastPreferredFrameRate = preferred;
        protect(page->renderingUpdateScheduler())->adjustRenderingUpdateFrequency();
        page->chrome().client().renderingUpdateFramesPerSecondChanged();
    }
}

std::optional<FramesPerSecond> GPUCanvasContextCocoa::preferredRenderingUpdateFramesPerSecond() const
{
    return m_framePacer.preferredFramesPerSecond(MonotonicTime::now());
}

void GPUCanvasContextCocoa::willUpdateDisplayBufferContents()
{
    m_compositingResultsNeedsUpdating = true;
    if (m_readDisplayBuffer || m_readDisplayBufferImage) {
        m_readDisplayBuffer = nullptr;
        m_readDisplayBufferImage = nullptr;
        updateMemoryCost();
    }
    willUpdateCanvasContents();
}

void GPUCanvasContextCocoa::updateMemoryCost() const
{
    // Computes only a rough ballpark figure to drive garbage collection.
    size_t newMemoryCost = 0;
    if (m_configuration) {
        size_t bytesPerPixel = m_configuration->format == GPUTextureFormat::Rgba16float ? 8 : 4;
        CheckedSize surfaceBytes = CheckedSize { m_width } * m_height * bytesPerPixel;
        size_t perBufferCost = surfaceBytes.hasOverflowed() ? std::numeric_limits<size_t>::max() / 4 : std::max<size_t>(surfaceBytes.value(), 64 * KB);
        newMemoryCost += perBufferCost * m_configuration->renderBufferCount;
    }
    if (RefPtr readDisplayBuffer = m_readDisplayBuffer)
        newMemoryCost += readDisplayBuffer->memoryCost();
    if (RefPtr image = m_readDisplayBufferImage)
        newMemoryCost += image->sizeInBytes();
    if (RefPtr currentTexture = m_currentTexture)
        newMemoryCost += currentTexture->estimatedMemoryCost();
    CanvasRenderingContext::updateMemoryCost(newMemoryCost);
}


} // namespace WebCore

#endif // ENABLE(WEBGPU)
