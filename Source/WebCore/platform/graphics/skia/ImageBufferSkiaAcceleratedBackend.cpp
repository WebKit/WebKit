/*
 * Copyright (C) 2024, 2025 Igalia S.L.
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

#include "config.h"
#include "ImageBufferSkiaAcceleratedBackend.h"

#if USE(SKIA)
#include "FontRenderOptions.h"
#include "GLContext.h"
#include "GLFence.h"
#include "GraphicsContextSkia.h"
#include "IntRect.h"
#include "NativeImage.h"
#include "PixelBuffer.h"
#include "PixelBufferConversion.h"
#include "PlatformDisplay.h"
#include "ProcessCapabilities.h"
#include "SkiaUtilities.h"
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
#include <skia/core/SkBBHFactory.h>
#include <skia/core/SkPixmap.h>
#include <skia/gpu/ganesh/GrBackendSurface.h>
#include <skia/gpu/ganesh/SkSurfaceGanesh.h>
#include <skia/utils/SkNWayCanvas.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END
#include <wtf/TZoneMallocInlines.h>

#if USE(COORDINATED_GRAPHICS)
#include "CoordinatedPlatformLayerBufferSkiaImage.h"
#include "GraphicsLayerContentsDisplayDelegateCoordinated.h"
#endif

namespace WebCore {

// A canvas proxy that delegates all drawing operations to a single target canvas,
// which can be dynamically switched. This allows GraphicsContextSkia to hold a
// reference to this canvas while the actual target (recording vs surface) changes.
class SkiaSwitchableCanvas final : public SkNWayCanvas {
WTF_MAKE_TZONE_ALLOCATED(SkiaSwitchableCanvas);
public:
    SkiaSwitchableCanvas(const IntSize& size, SkColorType colorType)
        : SkNWayCanvas(size.width(), size.height())
        , m_colorType(colorType)
    {
    }

    void switchToCanvas(SkCanvas* canvas)
    {
        SkNWayCanvas::removeAll();
        if (canvas)
            SkNWayCanvas::addCanvas(canvas);
    }

private:
    SkImageInfo onImageInfo() const final { return SkNWayCanvas::onImageInfo().makeColorType(m_colorType); }

    const SkColorType m_colorType;
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(ImageBufferSkiaAcceleratedBackend);

static inline bool shouldEnableDynamicMSAA()
{
    static std::once_flag onceFlag;
    static bool enableDynamicMSAA = false;
    std::call_once(onceFlag, [] {
        if (const char* enableDynamicMSAAEnv = getenv("WEBKIT_SKIA_ENABLE_DYNAMIC_MSAA")) {
            enableDynamicMSAA = *enableDynamicMSAAEnv != '0';
            return;
        }

#if PLATFORM(GTK)
        enableDynamicMSAA = true;
#else
        enableDynamicMSAA = false;
#endif
    });
    return enableDynamicMSAA;
}

std::unique_ptr<ImageBufferSkiaAcceleratedBackend> ImageBufferSkiaAcceleratedBackend::create(const ImageBufferParameters& parameters, const ImageBufferCreationContext& creationContext)
{
    IntSize backendSize = calculateSafeBackendSize(parameters);
    if (backendSize.isEmpty())
        return nullptr;

    // We always want to accelerate the canvas when Accelerated2DCanvas setting is true, even if skia CPU is enabled,
    // and the buffers drawn into it too.
    bool isForCanvas = parameters.purpose == RenderingPurpose::Canvas || creationContext.isDrawnIntoCanvas;
    if (!isForCanvas && !ProcessCapabilities::canUseAcceleratedBuffers())
        return nullptr;

#if !PLATFORM(WIN)
    if (!PlatformDisplay::sharedDisplayIfExists())
        return nullptr;
#endif

    auto* glContext = PlatformDisplay::sharedDisplay().skiaGLContext();
    if (!glContext || !glContext->makeContextCurrent())
        return nullptr;

    auto* grContext = PlatformDisplay::sharedDisplay().skiaGrContext();
    RELEASE_ASSERT(grContext);

    auto imageInfo = SkImageInfo::Make(backendSize.width(), backendSize.height(), kRGBA_8888_SkColorType, kPremul_SkAlphaType, parameters.colorSpace.platformColorSpace());
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    if (parameters.bufferFormat.pixelFormat == PixelFormat::RGBA16F)
        imageInfo = imageInfo.makeColorType(kRGBA_F16_SkColorType);
#endif
    // Only canvas, and the buffers drawn into a canvas (e.g. for canvas filters), use MSAA. Layer tiles are
    // painted without it, so the other buffers, which hold the same kind of content (e.g. the source and
    // result images of CSS filters), don't need it either. A multisampled surface takes sample count + 1
    // times the memory of a regular one.
    auto msaaSampleCount = isForCanvas ? PlatformDisplay::sharedDisplay().msaaSampleCount() : 0;
    uint32_t flags = 0;
    if (msaaSampleCount && shouldEnableDynamicMSAA()) {
        flags |= SkSurfaceProps::kDynamicMSAA_Flag;
        msaaSampleCount = 1;
    }
    SkSurfaceProps properties = FontRenderOptions::singleton().createSurfaceProps(flags);
    auto surface = SkSurfaces::RenderTarget(grContext, skgpu::Budgeted::kYes, imageInfo, msaaSampleCount, kTopLeft_GrSurfaceOrigin, &properties);
    if (!surface || !surface->getCanvas())
        return nullptr;

    auto backend = create(parameters, creationContext, WTF::move(surface));
    backend->m_usesMSAA = msaaSampleCount > 0;
    return backend;
}

std::unique_ptr<ImageBufferSkiaAcceleratedBackend> ImageBufferSkiaAcceleratedBackend::create(const ImageBufferParameters& parameters, const ImageBufferCreationContext&, sk_sp<SkSurface>&& surface)
{
    ASSERT(surface);
    ASSERT(surface->getCanvas());
    return std::unique_ptr<ImageBufferSkiaAcceleratedBackend>(new ImageBufferSkiaAcceleratedBackend(parameters, WTF::move(surface)));
}

ImageBufferSkiaAcceleratedBackend::ImageBufferSkiaAcceleratedBackend(const ImageBufferParameters& parameters, sk_sp<SkSurface>&& surface)
    : ImageBufferSkiaSurfaceBackend(parameters, WTF::move(surface), RenderingMode::Accelerated)
{
#if USE(COORDINATED_GRAPHICS)
    // Use a content layer for canvas.
    if (parameters.purpose == RenderingPurpose::Canvas)
        lazyInitialize(m_layerContentsDisplayDelegate, GraphicsLayerContentsDisplayDelegateCoordinated::create());
#endif
}

ImageBufferSkiaAcceleratedBackend::~ImageBufferSkiaAcceleratedBackend()
{
    PlatformDisplay::makeSkiaGLContextCurrentIfExists();

    // Unwind the surface context's save/restore stack before destruction
    if (m_canvasRecordingContext)
        m_canvasRecordingContext->unwindStateStack();
}

GraphicsContext& ImageBufferSkiaAcceleratedBackend::context()
{
    if (purpose() != RenderingPurpose::Canvas)
        return ImageBufferSkiaSurfaceBackend::context();

    ensureCanvasRecordingContext();
    return *m_canvasRecordingContext;
}

GrDirectContext* ImageBufferSkiaAcceleratedBackend::grContext() const
{
    auto* recordingContext = m_surface->recordingContext();
    return recordingContext ? recordingContext->asDirectContext() : nullptr;
}

void ImageBufferSkiaAcceleratedBackend::ensureCanvasRecordingContext()
{
    if (m_canvasRecordingContext)
        return;

    // Create a switchable canvas that will delegate to either recording or surface canvas.
    // GraphicsContextSkia holds a reference to this canvas, which never changes - only the
    // target canvas it delegates to changes.
    lazyInitialize(m_switchableCanvas, makeUnique<SkiaSwitchableCanvas>(size(), m_surface->imageInfo().colorType()));

    auto* recordingCanvas = beginPictureRecording();
    m_switchableCanvas->switchToCanvas(recordingCanvas);

    lazyInitialize(m_canvasRecordingContext, makeUnique<GraphicsContextSkia>(static_cast<SkCanvas&>(*m_switchableCanvas), RenderingMode::Accelerated, RenderingPurpose::Canvas));
    m_canvasRecordingContext->applyDeviceScaleFactor(resolutionScale());
    m_canvasRecordingContext->beginRecording(GraphicsContextSkia::RecordingMode::Canvas);
    m_hasActiveRecording = true;
}

SkCanvas* ImageBufferSkiaAcceleratedBackend::beginPictureRecording()
{
    // With a bounding box hierarchy, the cull rect of the picture becomes the bounds of what it changes.
    SkRTreeFactory rtreeFactory;
    return m_pictureRecorder.beginRecording(size().width(), size().height(), m_needsSurfaceSwitch || !m_spareSurfaces.isEmpty() ? &rtreeFactory : nullptr);
}

void ImageBufferSkiaAcceleratedBackend::replayCanvasRecordingContextIfNeeded()
{
    if (!m_canvasRecordingContext || !m_hasActiveRecording)
        return;

    auto* grContext = this->grContext();
    if (!grContext)
        return;

    if (!PlatformDisplay::sharedDisplay().skiaGLContext()->makeContextCurrent())
        return;

    ASSERT(grContext == PlatformDisplay::sharedDisplay().skiaGrContext());

    m_canvasRecordingContext->endRecording();
    auto picture = m_pictureRecorder.finishRecordingAsPicture();
    auto pictureBounds = enclosingIntRect(picture->cullRect());
    for (auto& spare : m_spareSurfaces)
        spare.dirtyRect.unite(pictureBounds);

    // Save the surface canvas save count before playback so we can undo any
    // unbalanced saves that the picture introduces.
    auto* surfaceCanvas = m_surface->getCanvas();
    auto surfaceSaveCount = surfaceCanvas->getSaveCount();

    picture->playback(surfaceCanvas);

    // Undo unbalanced saves from the picture playback on the surface canvas.
    surfaceCanvas->restoreToCount(surfaceSaveCount);

    // Switch the switchable canvas to target the surface canvas, then replay
    // state-replay state to bring the surface into the correct save/clip/CTM nesting.
    m_switchableCanvas->switchToCanvas(surfaceCanvas);
    m_canvasRecordingContext->replayStateOnCanvas(*surfaceCanvas);

    m_hasActiveRecording = false;
}

void ImageBufferSkiaAcceleratedBackend::flushContext()
{
    replayCanvasRecordingContextIfNeeded();

    auto* grContext = this->grContext();
    if (!grContext)
        return;

    if (!PlatformDisplay::sharedDisplay().skiaGLContext()->makeContextCurrent())
        return;

    ASSERT(grContext == PlatformDisplay::sharedDisplay().skiaGrContext());
    grContext->flushAndSubmit(m_surface.get(), GrSyncCpu::kNo);
}

void ImageBufferSkiaAcceleratedBackend::prepareForDisplay()
{
    switchToSpareSurfaceIfNeeded();
    flushContext();

#if USE(COORDINATED_GRAPHICS)
    if (!m_layerContentsDisplayDelegate)
        return;

    auto image = createNativeImageReference();
    if (!image)
        return;

    auto* grContext = this->grContext();
    if (!grContext)
        return;

    if (!PlatformDisplay::sharedDisplay().skiaGLContext()->makeContextCurrent())
        return;

    ASSERT(grContext == PlatformDisplay::sharedDisplay().skiaGrContext());

    if (auto threadSafeGrContext = m_layerContentsDisplayDelegate->threadSafeGrContext()) {
        m_layerContentsDisplayDelegate->setDisplayBuffer(CoordinatedPlatformLayerBufferSkiaImage::create(image->platformImage(), threadSafeGrContext));
        m_needsSurfaceSwitch = !!m_releaseSpareSurfacesTimer;
    }

    // Re-enable recording mode for subsequent drawing operations.
    // This allows batching to occur again after each prepareForDisplay() cycle.
    if (m_canvasRecordingContext) {
        // Clean up state-replayed saves on the surface canvas before switching away.
        m_surface->getCanvas()->restoreToCount(1);

        auto* recordingCanvas = beginPictureRecording();
        m_switchableCanvas->switchToCanvas(recordingCanvas);

        // Replay state onto the new recording canvas to give it the exact same save/clip/CTM nesting.
        m_canvasRecordingContext->replayStateOnCanvas(*recordingCanvas);
        m_canvasRecordingContext->beginRecording(GraphicsContextSkia::RecordingMode::Canvas);
        m_hasActiveRecording = true;
    }
#endif
}

void ImageBufferSkiaAcceleratedBackend::useSpareSurfacesForDisplay()
{
    // Only the canvas recording context follows the switch of surfaces.
    ASSERT(purpose() == RenderingPurpose::Canvas);
    if (!m_releaseSpareSurfacesTimer)
        m_releaseSpareSurfacesTimer = makeUnique<Timer>(*this, &ImageBufferSkiaAcceleratedBackend::releaseSpareSurfaces);
}

size_t ImageBufferSkiaAcceleratedBackend::memoryCost() const
{
    return ImageBufferSkiaSurfaceBackend::memoryCost() * (1 + m_spareSurfaces.size());
}

void ImageBufferSkiaAcceleratedBackend::switchToSpareSurfaceIfNeeded()
{
    // Draws outside of a recording, as after a read in the middle of the frame, go to the surface itself and are not tracked.
    IntRect surfaceRect { { }, { m_surface->width(), m_surface->height() } };
    if (!m_hasActiveRecording) {
        for (auto& spare : m_spareSurfaces)
            spare.dirtyRect = surfaceRect;
        return;
    }
    auto* grContext = this->grContext();
    if (!m_needsSurfaceSwitch || !grContext || !PlatformDisplay::sharedDisplay().skiaGLContext()->makeContextCurrent())
        return;
    m_needsSurfaceSwitch = false;

    // The compositor releases a frame one or two frames after it replaces it, so the oldest spare is usually free.
    SpareSurface spare;
    if (m_spareSurfaces.size() < maxSpareSurfaces) {
        // SkSurface::makeSurface() would make it unbudgeted.
        auto renderTarget = SkSurfaces::GetBackendRenderTarget(m_surface.get(), SkSurfaces::BackendHandleAccess::kFlushRead);
        spare = { SkSurfaces::RenderTarget(grContext, skgpu::Budgeted::kYes, m_surface->imageInfo(), renderTarget.sampleCnt(), kTopLeft_GrSurfaceOrigin, &m_surface->props()), surfaceRect };
    } else
        spare = m_spareSurfaces.takeFirst();
    if (!spare.surface)
        return;

    // Copy what the spare surface missed. With MSAA, a snapshot only sees what was flushed.
    SkIRect rect = spare.dirtyRect;
    if (rect.intersect(m_surface->imageInfo().bounds())) {
        if (m_usesMSAA)
            grContext->flush(m_surface.get());
        SkPaint paint;
        paint.setBlendMode(SkBlendMode::kSrc);
        spare.surface->getCanvas()->drawImageRect(m_surface->makeImageSnapshot(), SkRect::Make(rect), SkRect::Make(rect), SkSamplingOptions(), &paint, SkCanvas::kStrict_SrcRectConstraint);
    }

    // The replay of the recording adds the frame to the dirty rect of the surface that it leaves.
    m_spareSurfaces.append({ WTF::move(m_surface), IntRect { } });
    m_surface = WTF::move(spare.surface);
    m_releaseSpareSurfacesTimer->startOneShot(1_s);
}

void ImageBufferSkiaAcceleratedBackend::releaseSpareSurfaces()
{
    PlatformDisplay::makeSkiaGLContextCurrentIfExists();
    m_spareSurfaces.clear();
}

RefPtr<NativeImage> ImageBufferSkiaAcceleratedBackend::copyNativeImage()
{
    // SkSurface uses a copy-on-write mechanism for makeImageSnapshot(), so it's
    // always safe to return the SkImage without copying.
    return createNativeImageReference();
}

RefPtr<NativeImage> ImageBufferSkiaAcceleratedBackend::createNativeImageReference()
{
    replayCanvasRecordingContextIfNeeded();

    auto* grContext = this->grContext();
    auto& display = PlatformDisplay::sharedDisplay();
    ASSERT(!grContext || grContext == display.skiaGrContext());

    // If the surface uses MSAA, we need to flush it before calling makeImageSnapshot(),
    // because that call doesn't force the MSAA resolution, which can produce outdated results
    // in the resulting SkImage.
    if (grContext && m_usesMSAA && display.skiaGLContext()->makeContextCurrent())
        grContext->flush(m_surface.get());

    return NativeImage::create(m_surface->makeImageSnapshot(), grContext);
}

void ImageBufferSkiaAcceleratedBackend::getPixelBuffer(const IntRect& srcRect, PixelBuffer& destination)
{
    if (!PlatformDisplay::sharedDisplay().skiaGLContext()->makeContextCurrent())
        return;

    // CPU needs to read pixels now, replay the recording.
    replayCanvasRecordingContextIfNeeded();

    ImageBufferSkiaSurfaceBackend::getPixelBuffer(srcRect, destination);
}

void ImageBufferSkiaAcceleratedBackend::putPixelBuffer(const PixelBufferSourceView& pixelBuffer, const IntRect& srcRect, const IntPoint& destPoint, AlphaPremultiplication destFormat)
{
    if (!PlatformDisplay::sharedDisplay().skiaGLContext()->makeContextCurrent())
        return;

    // CPU needs to write pixels now, replay the recording.
    replayCanvasRecordingContextIfNeeded();

    ImageBufferSkiaSurfaceBackend::putPixelBuffer(pixelBuffer, srcRect, destPoint, destFormat);
}

#if USE(COORDINATED_GRAPHICS)
RefPtr<GraphicsLayerContentsDisplayDelegate> ImageBufferSkiaAcceleratedBackend::layerContentsDisplayDelegate()
{
    return m_layerContentsDisplayDelegate;
}
#endif

} // namespace WebCore

#endif // USE(SKIA)
