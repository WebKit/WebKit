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
#include "SkiaPaintingEngine.h"

#if USE(COORDINATED_GRAPHICS) && USE(SKIA)
#include "BitmapTexturePool.h"
#include "CoordinatedTileBuffer.h"
#include "FontRenderOptions.h"
#include "GLContext.h"
#include "GraphicsContextSkia.h"
#include "GraphicsLayerCoordinated.h"
#include "PlatformDisplay.h"
#include "RenderingMode.h"
#include "SkiaGPUAtlas.h"
#include "SkiaImageAtlasLayout.h"
#include "SkiaRecordingResult.h"
#include "SkiaReplayCanvas.h"
#include "SkiaUtilities.h"

#if USE(GBM)
#include "MemoryMappedGPUBuffer.h"
#endif
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
#include <skia/core/SkBBHFactory.h>
#include <skia/core/SkColorSpace.h>
#include <skia/core/SkPictureRecorder.h>
#include <skia/core/SkSurface.h>
#include <skia/gpu/ganesh/GrBackendSurface.h>
#include <skia/gpu/ganesh/GrDirectContext.h>
#include <skia/gpu/ganesh/SkImageGanesh.h>
#include <skia/gpu/ganesh/SkSurfaceGanesh.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END
#include <wtf/SystemTracing.h>
#include <wtf/text/StringToIntegerConversion.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(SkiaPaintingEngine);

SkiaPaintingEngine::SkiaPaintingEngine(sk_sp<GrContextThreadSafeProxy>&& threadSafeGrContext)
    : m_threadSafeGrContext(WTF::move(threadSafeGrContext))
{
}

SkiaPaintingEngine::~SkiaPaintingEngine() = default;

std::unique_ptr<SkiaPaintingEngine> SkiaPaintingEngine::create(sk_sp<GrContextThreadSafeProxy>&& threadSafeGrContext)
{
    return makeUnique<SkiaPaintingEngine>(WTF::move(threadSafeGrContext));
}

void SkiaPaintingEngine::paintIntoGraphicsContext(const GraphicsLayer& layer, GraphicsContext& context, const IntRect& dirtyRect, bool contentsOpaque, float contentsScale) const
{
    IntRect initialClip(IntPoint::zero(), dirtyRect.size());
    context.clip(initialClip);

    if (!contentsOpaque) {
        context.setCompositeOperation(CompositeOperator::Copy);
        context.fillRect(initialClip, Color::transparentBlack);
        context.setCompositeOperation(CompositeOperator::SourceOver);
    }

    FloatRect clipRect(dirtyRect);
    clipRect.scale(1 / contentsScale);

    context.translate(-dirtyRect.x(), -dirtyRect.y());
    context.scale(contentsScale);
    layer.paintGraphicsLayerContents(context, clipRect);
}

RefPtr<SkiaGPUAtlas> SkiaPaintingEngine::createAtlas(const SkiaImageAtlasLayout& layout, AtlasUploadCondition& uploadCondition)
{
    const auto& atlasSize = layout.atlasSize();

    OptionSet<BitmapTexture::Flags> textureFlags { BitmapTexture::Flags::UseBGRALayout, BitmapTexture::Flags::NearestFiltering, BitmapTexture::Flags::SupportsAlpha };
    bool isDMABufBackedTexture = false;
#if USE(GBM)
    if (shouldUseDMABufAtlasTextures())
        textureFlags.add({ BitmapTexture::Flags::BackedByDMABuf, BitmapTexture::Flags::ForceLinearBuffer });
#endif

    // Verify the texture actually has DMA-buf backing. BitmapTexture silently
    // falls back to GL if DMA-buf allocation fails, but we must not dispatch
    // GL operations to the upload worker thread (which has no GL context).
    auto texture = BitmapTexturePool::singleton().acquireTexture(atlasSize, textureFlags);
#if USE(GBM)
    if (texture->memoryMappedGPUBuffer())
        isDMABufBackedTexture = true;
#endif

    auto atlas = SkiaGPUAtlas::create(layout, WTF::move(texture), Ref { uploadCondition }, m_threadSafeGrContext);
    if (!atlas)
        return nullptr;

    // GL path: upload synchronously.
    if (!isDMABufBackedTexture) [[unlikely]] {
        atlas->uploadImages();
        return atlas;
    }

    // DMA-buf path: create atlas without uploading, dispatch pixel writes to worker.
    if (!m_uploadWorkQueue)
        lazyInitialize(m_uploadWorkQueue, WorkQueue::create("AtlasUpload"_s));
    uploadCondition.addPending();
    m_uploadWorkQueue->dispatch([atlas = Ref { *atlas }]() mutable {
        atlas->uploadImages();
    });
    return atlas;
}

bool SkiaPaintingEngine::tryReuseCachedAtlases(SkiaRecordingResult& result, unsigned fingerprint)
{
    if (m_cachedGPUAtlases.isEmpty() || fingerprint != m_cachedImageFingerprint)
        return false;

    // Cache hit — reuse GPU atlases.
    result.setGPUAtlases(copyToVectorOf<Ref<SkiaGPUAtlas>>(m_cachedGPUAtlases));
    return true;
}

Ref<SkiaRecordingResult> SkiaPaintingEngine::record(const GraphicsLayerCoordinated& layer, const IntRect& recordRect, RenderingMode renderingMode, bool contentsOpaque, float contentsScale, unsigned dirtyTilesCount)
{
    WTFBeginSignpost(this, RecordTile);
    SkPictureRecorder pictureRecorder;
    // Use a bounding box hierarchy factory when the picture is going be replayed more than once,
    // so that every playback uses only the operations intersecting the dirty rect.
    SkRTreeFactory rtreeFactory;
    auto* recordingCanvas = pictureRecorder.beginRecording(recordRect.width(), recordRect.height(), dirtyTilesCount > 1 ? &rtreeFactory : nullptr);
    GraphicsContextSkia recordingContext(*recordingCanvas, renderingMode, RenderingPurpose::LayerBacking);
    recordingContext.beginRecording(GraphicsContextSkia::RecordingMode::Tile, m_threadSafeGrContext);
    paintIntoGraphicsContext(layer, recordingContext, recordRect, contentsOpaque, contentsScale);
    auto recordingData = recordingContext.endRecording();

    auto picture = pictureRecorder.finishRecordingAsPicture();
    WTFEndSignpost(this, RecordTile);

    auto result = SkiaRecordingResult::create(WTF::move(picture), WTF::move(recordingData), recordRect, renderingMode, contentsOpaque, contentsScale);

    // Prepare GPU atlases on main thread before dispatching to workers.
    if (result->hasAtlasLayouts()) {
        auto fingerprint = result->imageSetFingerprint();

        // Fast path: reuse cached atlases if the image set is unchanged.
        if (!tryReuseCachedAtlases(result.get(), fingerprint)) {
            PlatformDisplay::sharedDisplay().skiaGLContext()->makeContextCurrent();

            auto* grContext = PlatformDisplay::sharedDisplay().skiaGrContext();
            RELEASE_ASSERT(grContext);

            auto uploadCondition = AtlasUploadCondition::create();
            Vector<Ref<SkiaGPUAtlas>> gpuAtlases(ReserveCapacityTag { }, result->atlasLayouts().size());

            const int maxTextureSize = grContext->maxTextureSize();
            for (const auto& layout : result->atlasLayouts()) {
                // The layout builder never exceeds the GPU's maximum texture size; Skia can't wrap a larger texture.
                RELEASE_ASSERT(layout->atlasSize().maxDimension() <= maxTextureSize);
                if (auto atlas = createAtlas(layout.get(), uploadCondition.get()))
                    gpuAtlases.append(atlas.releaseNonNull());
            }

            if (!gpuAtlases.isEmpty()) {
                // Only populate atlas cache when we see the same fingerprint twice in a row.
                // This avoids holding the BitmapTextures by an extra frame, if not needed.
                if (fingerprint == m_cachedImageFingerprint) {
                    m_cachedGPUAtlases = WTF::move(gpuAtlases);
                    result->setGPUAtlases(copyToVectorOf<Ref<SkiaGPUAtlas>>(m_cachedGPUAtlases));
                } else {
                    m_cachedImageFingerprint = fingerprint;
                    m_cachedGPUAtlases.clear();
                    result->setGPUAtlases(WTF::move(gpuAtlases));
                }
            }
        }
    } else {
        // No atlas layouts — clear cache to release GPU memory.
        m_cachedImageFingerprint = 0;
        m_cachedGPUAtlases.clear();
    }

    return result;
}

void SkiaPaintingEngine::replay(const Ref<CoordinatedTileBuffer>& buffer, const Ref<SkiaRecordingResult>& recording, const IntRect& tileRect, const IntRect& dirtyRect) const
{
    auto* canvas = buffer->canvas();
    if (!canvas)
        return;

    auto replayPicture = [](const sk_sp<SkPicture>& picture, SkCanvas* canvas, const IntRect& recordRect, const IntRect& tileRect, const IntRect& dirtyRect, bool isAcceleratedBuffer) {
        canvas->save();
        if (isAcceleratedBuffer) {
            canvas->clipRect(SkRect::MakeXYWH(dirtyRect.x() - tileRect.x(), dirtyRect.y() - tileRect.y(), dirtyRect.width(), dirtyRect.height()));
            canvas->translate(recordRect.x() - tileRect.x(), recordRect.y() - tileRect.y());
        } else {
            canvas->clear(SkColors::kTransparent);
            canvas->clipRect(SkRect::MakeXYWH(0, 0, dirtyRect.width(), dirtyRect.height()));
            canvas->translate(recordRect.x() - dirtyRect.x(), recordRect.y() - dirtyRect.y());
        }
        picture->playback(canvas);
        canvas->restore();
    };

    const bool isAcceleratedBuffer = buffer->isBackedByOpenGL();
    const bool needsReplayCanvas = recording->hasGPUAtlases();

    WTFBeginSignpost(canvas, PaintTile, "Skia/%s threaded, dirty region %ix%i+%i+%i, distance %u", isAcceleratedBuffer ? "GPU" : "CPU", dirtyRect.x(), dirtyRect.y(), dirtyRect.width(), dirtyRect.height(), buffer->distance());

    // Use SkiaReplayCanvas if there are GPU atlases to handle.
    if (needsReplayCanvas) {
        auto replayCanvas = SkiaReplayCanvas::create(tileRect.size(), recording, m_threadSafeGrContext);
        replayCanvas->addCanvas(canvas);
        replayPicture(replayCanvas->picture(), &replayCanvas.get(), recording->recordRect(), tileRect, dirtyRect, isAcceleratedBuffer);
        replayCanvas->removeCanvas(canvas);
    } else
        replayPicture(recording->picture(), canvas, recording->recordRect(), tileRect, dirtyRect, isAcceleratedBuffer);
    WTFEndSignpost(canvas, PaintTile);
}

bool SkiaPaintingEngine::shouldUseDMABufAtlasTextures()
{
#if USE(GBM)
    static std::once_flag onceFlag;
    static bool shouldUseDMABufAtlas = true;

    std::call_once(onceFlag, [] {
        if (const char* envString = getenv("WEBKIT_DISABLE_DMABUF_ATLAS")) {
            auto envStringView = StringView::fromLatin1(envString);
            if (envStringView == "1"_s)
                shouldUseDMABufAtlas = false;
        }

        // On systems where allocating/exporting a gbm_bo succeeds but mmap'ing its dma-buf FD
        // does not, stay on the pure-OpenGL path from the start rather than tripping the
        // RELEASE_ASSERT in SkiaGPUAtlas::uploadImages() later.
        if (shouldUseDMABufAtlas && !MemoryMappedGPUBuffer::isSupported())
            shouldUseDMABufAtlas = false;
    });

    return shouldUseDMABufAtlas;
#else
    return false;
#endif
}

bool SkiaPaintingEngine::shouldUseLinearTileTextures()
{
    static std::once_flag onceFlag;
    static bool shouldUseLinearTextures = false;

    std::call_once(onceFlag, [] {
        if (const char* envString = getenv("WEBKIT_SKIA_USE_LINEAR_TILE_TEXTURES")) {
            auto envStringView = StringView::fromLatin1(envString);
            if (envStringView == "1"_s)
                shouldUseLinearTextures = true;
        }
    });

    return shouldUseLinearTextures;
}

bool SkiaPaintingEngine::shouldUseVivanteSuperTiledTileTextures()
{
    static std::once_flag onceFlag;
    static bool shouldUseVivanteSuperTiledTextures = false;

    std::call_once(onceFlag, [] {
        if (const char* envString = getenv("WEBKIT_SKIA_USE_VIVANTE_SUPER_TILED_TILE_TEXTURES")) {
            auto envStringView = StringView::fromLatin1(envString);
            if (envStringView == "1"_s)
                shouldUseVivanteSuperTiledTextures = true;
        }
    });

    return shouldUseVivanteSuperTiledTextures;
}

} // namespace WebCore

#endif // USE(COORDINATED_GRAPHICS) && USE(SKIA)
