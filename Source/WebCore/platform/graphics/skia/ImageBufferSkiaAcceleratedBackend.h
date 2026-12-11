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

#pragma once

#if USE(SKIA)
#include "ImageBuffer.h"
#include "ImageBufferSkiaSurfaceBackend.h"
#include "Timer.h"

WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
#include <skia/core/SkPictureRecorder.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END

#include <wtf/CheckedPtr.h>
#include <wtf/Deque.h>
#include <wtf/TZoneMalloc.h>

class GrDirectContext;

namespace WebCore {

class GraphicsContextSkia;
class SkiaSwitchableCanvas;

class ImageBufferSkiaAcceleratedBackend final : public ImageBufferSkiaSurfaceBackend, public CanMakeCheckedPtr<ImageBufferSkiaAcceleratedBackend> {
    WTF_MAKE_TZONE_ALLOCATED(ImageBufferSkiaAcceleratedBackend);
    WTF_MAKE_NONCOPYABLE(ImageBufferSkiaAcceleratedBackend);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(ImageBufferSkiaAcceleratedBackend);
public:
    static std::unique_ptr<ImageBufferSkiaAcceleratedBackend> create(const ImageBufferParameters&, const ImageBufferCreationContext&);
    static std::unique_ptr<ImageBufferSkiaAcceleratedBackend> create(const ImageBufferParameters&, const ImageBufferCreationContext&, sk_sp<SkSurface>&&);
    ~ImageBufferSkiaAcceleratedBackend();

    RenderingMode renderingMode() const final { return RenderingMode::Accelerated; }

private:
    ImageBufferSkiaAcceleratedBackend(const ImageBufferParameters&, sk_sp<SkSurface>&&);

    GraphicsContext& context() final;
    void flushContext() final;
    void prepareForDisplay() final;
    void useSpareSurfacesForDisplay() final;
    size_t memoryCost() const final;

    RefPtr<NativeImage> copyNativeImage() final;
    RefPtr<NativeImage> createNativeImageReference() final;

    void getPixelBuffer(const IntRect&, PixelBuffer&) final;
    void putPixelBuffer(const PixelBufferSourceView&, const IntRect& srcRect, const IntPoint& destPoint, AlphaPremultiplication destFormat) final;

    GrDirectContext* grContext() const;
    void replayCanvasRecordingContextIfNeeded();
    void ensureCanvasRecordingContext();
    SkCanvas* beginPictureRecording();
    void switchToSpareSurfaceIfNeeded();
    void releaseSpareSurfaces();

#if USE(COORDINATED_GRAPHICS)
    RefPtr<GraphicsLayerContentsDisplayDelegate> layerContentsDisplayDelegate() final;

    const RefPtr<GraphicsLayerContentsDisplayDelegate> m_layerContentsDisplayDelegate;
#endif

    bool m_hasActiveRecording : 1 { false };
    bool m_needsSurfaceSwitch : 1 { false };
    bool m_usesMSAA : 1 { false };

    // While the compositor holds a frame, the next one goes to a spare surface instead of a copy-on-write of the whole surface.
    struct SpareSurface {
        sk_sp<SkSurface> surface;
        IntRect dirtyRect; // What changed since this surface was last in use.
    };
    static constexpr size_t maxSpareSurfaces = 2;
    Deque<SpareSurface, maxSpareSurfaces> m_spareSurfaces;
    std::unique_ptr<Timer> m_releaseSpareSurfacesTimer;
    SkPictureRecorder m_pictureRecorder;
    const std::unique_ptr<SkiaSwitchableCanvas> m_switchableCanvas;
    const std::unique_ptr<GraphicsContextSkia> m_canvasRecordingContext;
};

} // namespace WebCore

#endif // USE(SKIA)
