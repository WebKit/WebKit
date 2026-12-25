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
#include "GraphicsLayerAsyncContentsDisplayDelegateCoordinated.h"

#if USE(COORDINATED_GRAPHICS)
#include "CoordinatedPlatformLayer.h"
#include "CoordinatedPlatformLayerBuffer.h"
#include "GraphicsLayer.h"
#include "ImageBuffer.h"
#include "NativeImage.h"
#include <wtf/Locker.h>

#if USE(TEXTURE_MAPPER)
#include "CoordinatedPlatformLayerBufferNativeImage.h"
#else
#include "CoordinatedPlatformLayerBufferSkiaImage.h"
#endif

namespace WebCore {

Ref<GraphicsLayerAsyncContentsDisplayDelegateCoordinated> GraphicsLayerAsyncContentsDisplayDelegateCoordinated::create(GraphicsLayer& layer)
{
    Ref delegate = adoptRef(*new GraphicsLayerAsyncContentsDisplayDelegateCoordinated());
    delegate->updateGraphicsLayer(layer);
    return delegate;
}

GraphicsLayerAsyncContentsDisplayDelegateCoordinated::GraphicsLayerAsyncContentsDisplayDelegateCoordinated() = default;

GraphicsLayerAsyncContentsDisplayDelegateCoordinated::~GraphicsLayerAsyncContentsDisplayDelegateCoordinated() = default;

#if USE(TEXTURE_MAPPER)
void GraphicsLayerAsyncContentsDisplayDelegateCoordinated::setDisplayBuffer(std::unique_ptr<CoordinatedPlatformLayerBuffer>&&)
{
    RELEASE_ASSERT_NOT_REACHED();
}

// TextureMapper does not compose buffers set from other threads, so there frames wait for display().
void GraphicsLayerAsyncContentsDisplayDelegateCoordinated::setOffscreenCanvasBuffer(std::unique_ptr<CoordinatedPlatformLayerBuffer>&& displayBuffer, PlaceholderFrameIdentifier frame, const std::optional<IntRect>& dirtyRect)
{
    // Hold the lock while handing the buffer over, so it cannot reach a layer after clearTargetLayer().
    Locker locker { m_displayBufferLock };
    UNUSED_PARAM(frame);
    UNUSED_PARAM(dirtyRect);
    m_displayBuffer = WTF::move(displayBuffer);
}

void GraphicsLayerAsyncContentsDisplayDelegateCoordinated::display(CoordinatedPlatformLayer& layer, std::optional<Damage>&& dirtyRegion)
{
    assertIsMainThread();
    assertIsHeld(layer.lock());

    std::unique_ptr<CoordinatedPlatformLayerBuffer> displayBuffer;
    {
        Locker locker { m_displayBufferLock };
        displayBuffer = WTF::move(m_displayBuffer);
    }
    if (displayBuffer)
        layer.setContentsBuffer(WTF::move(displayBuffer), WTF::move(dirtyRegion));
}

bool GraphicsLayerAsyncContentsDisplayDelegateCoordinated::tryCopyToLayer(ImageBuffer& imageBuffer, bool, PlaceholderFrameIdentifier frame, const std::optional<IntRect>& dirtyRect)
{
    RefPtr image = ImageBuffer::sinkIntoNativeImage(imageBuffer.clone());
    if (!image)
        return false;

    setOffscreenCanvasBuffer(CoordinatedPlatformLayerBufferNativeImage::create(image.releaseNonNull(), nullptr), frame, dirtyRect);
    return true;
}

#else

void GraphicsLayerAsyncContentsDisplayDelegateCoordinated::setDisplayBuffer(RefPtr<CoordinatedPlatformLayerBuffer>&&)
{
    RELEASE_ASSERT_NOT_REACHED();
}

void GraphicsLayerAsyncContentsDisplayDelegateCoordinated::setOffscreenCanvasBuffer(Ref<CoordinatedPlatformLayerBuffer>&& displayBuffer, PlaceholderFrameIdentifier frame, const std::optional<IntRect>& dirtyRect)
{
    // Hold the lock while handing the buffer over, so it cannot reach a layer after clearTargetLayer().
    Locker locker { m_displayBufferLock };
    m_displayBuffer = WTF::move(displayBuffer);

    if (RefPtr targetLayer = m_targetLayer) {
        targetLayer->setOffscreenCanvasContentsBuffer(Ref { *m_displayBuffer }, frame, dirtyRect);
        m_targetLayerHasBuffer = true;
        return;
    }
}

void GraphicsLayerAsyncContentsDisplayDelegateCoordinated::display(CoordinatedPlatformLayer& layer, std::optional<Damage>&& dirtyRegion)
{
    assertIsMainThread();
    // Frames come through setOffscreenCanvasContentsBuffer(), so the layer flush only commits their size.
    UNUSED_PARAM(dirtyRegion);
    layer.commitOffscreenCanvasBufferSize();
}

void GraphicsLayerAsyncContentsDisplayDelegateCoordinated::setTargetLayer(CoordinatedPlatformLayer& layer)
{
    assertIsMainThread();
    Locker locker { m_displayBufferLock };
    m_targetLayer = &layer;
    m_targetLayerHasBuffer = !!m_displayBuffer;
    if (m_displayBuffer)
        layer.setOffscreenCanvasContentsBuffer(Ref { *m_displayBuffer }, { }, std::nullopt);
}

void GraphicsLayerAsyncContentsDisplayDelegateCoordinated::clearTargetLayer(CoordinatedPlatformLayer& layer)
{
    assertIsMainThread();
    Locker locker { m_displayBufferLock };
    if (m_targetLayer == &layer)
        m_targetLayer = nullptr;
    layer.discardOffscreenCanvasContentsBuffer();
}

bool GraphicsLayerAsyncContentsDisplayDelegateCoordinated::tryCopyToLayer(ImageBuffer& imageBuffer, bool, PlaceholderFrameIdentifier frame, const std::optional<IntRect>& dirtyRect)
{
    RefPtr image = ImageBuffer::sinkIntoNativeImage(imageBuffer.clone());
    if (!image)
        return false;

    auto buffer = CoordinatedPlatformLayerBufferSkiaImage::create(image->platformImage(), m_threadSafeGrContext);
    if (!buffer)
        return false;
    setOffscreenCanvasBuffer(buffer.releaseNonNull(), frame, dirtyRect);

    return true;
}

bool GraphicsLayerAsyncContentsDisplayDelegateCoordinated::tryDisplayBuffer(Ref<CoordinatedPlatformLayerBuffer>&& buffer, PlaceholderFrameIdentifier frame, const std::optional<IntRect>& dirtyRect)
{
    setOffscreenCanvasBuffer(WTF::move(buffer), frame, dirtyRect);
    return true;
}
#endif

#if USE(SKIA)
void GraphicsLayerAsyncContentsDisplayDelegateCoordinated::setThreadSafeGrContext(const sk_sp<GrContextThreadSafeProxy>& threadSafeGrContext)
{
    // FIXME: we could rebind the buffer for the new context.
    if (m_threadSafeGrContext != threadSafeGrContext) {
        Locker locker { m_displayBufferLock };
        m_displayBuffer = nullptr;
    }

    GraphicsLayerAsyncContentsDisplayDelegate::setThreadSafeGrContext(threadSafeGrContext);
}
#endif

bool GraphicsLayerAsyncContentsDisplayDelegateCoordinated::needsFrame()
{
    Locker locker { m_displayBufferLock };
    return m_targetLayer && !m_targetLayerHasBuffer;
}

void GraphicsLayerAsyncContentsDisplayDelegateCoordinated::updateGraphicsLayer(GraphicsLayer& layer)
{
    layer.setContentsDisplayDelegate(this, GraphicsLayer::ContentsLayerPurpose::Canvas);
}

} // namespace WebCore

#endif // USE(COORDINATED_GRAPHICS)
