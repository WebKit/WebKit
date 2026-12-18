/*
 * Copyright (C) 2017-2025 Apple Inc. All rights reserved.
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
#include "PlaceholderRenderingContext.h"

#if ENABLE(OFFSCREEN_CANVAS)

#include "ContextDestructionObserverInlines.h"
#include "GraphicsClient.h"
#include "GraphicsLayer.h"
#include "GraphicsLayerContentsDisplayDelegate.h"
#include "HTMLCanvasElement.h"
#include "NativeImage.h"
#include "OffscreenCanvas.h"
#include <wtf/TZoneMallocInlines.h>

#if USE(COORDINATED_GRAPHICS)
#include "CoordinatedPlatformLayerBuffer.h"
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(PlaceholderLayerContents);

void PlaceholderLayerContents::copyFrame(ImageBuffer& imageBuffer, bool opaque, PlaceholderFrameIdentifier frame, const std::optional<IntRect>& dirtyRect)
{
    Locker locker { m_lock };
    if (!m_delegate || frame <= m_frame)
        return;
    protect(m_delegate)->tryCopyToLayer(imageBuffer, opaque, frame, dirtyRect);
    m_frame = frame;
}

#if PLATFORM(COCOA)
bool PlaceholderLayerContents::displaySurface(const MachSendRight& surface, ContentsFormat contentsFormat, bool opaque, PlaceholderFrameIdentifier frame)
{
    Locker locker { m_lock };
    if (!m_delegate || frame <= m_frame)
        return false;
    if (!protect(m_delegate)->tryDisplaySurface(surface, contentsFormat, opaque, frame))
        return false;
    m_frame = frame;
    return true;
}
#elif USE(COORDINATED_GRAPHICS)
bool PlaceholderLayerContents::displayBuffer(std::unique_ptr<CoordinatedPlatformLayerBuffer>&& buffer, PlaceholderFrameIdentifier frame, const std::optional<IntRect>& dirtyRect)
{
    Locker locker { m_lock };
    // While the page reads the placeholder back, frames take the copy path.
    if (!m_delegate || m_frameBuffersRequested || frame <= m_frame)
        return false;
    if (!protect(m_delegate)->tryDisplayBuffer(WTF::move(buffer), frame, dirtyRect))
        return false;
    m_frame = frame;
    return true;
}

void PlaceholderLayerContents::prepareContentsDisplayDelegate(GraphicsLayerContentsDisplayDelegate& delegate)
{
#if USE(SKIA)
    Locker locker { m_lock };
    if (m_delegate)
        delegate.setThreadSafeGrContext(m_delegate->threadSafeGrContext());
#else
    UNUSED_PARAM(delegate);
#endif
}
#endif

void PlaceholderLayerContents::setNeedsFrameNotifications(bool needsFrameNotifications)
{
    assertIsMainThread();
    m_needsFrameNotifications = needsFrameNotifications;
}

bool PlaceholderLayerContents::needsFrameBuffers() const
{
    Locker locker { m_lock };
    return !m_delegate || m_frameBuffersRequested;
}

void PlaceholderLayerContents::requestFrameBuffers()
{
    assertIsMainThread();
    Locker locker { m_lock };
    if (std::exchange(m_frameBuffersRequested, true))
        return;
    if (m_recommitHandler)
        m_recommitHandler();
}

void PlaceholderLayerContents::setRecommitHandler(Function<void()>&& handler)
{
    Locker locker { m_lock };
    m_recommitHandler = WTF::move(handler);
}

std::optional<PlatformLayerIdentifier> PlaceholderLayerContents::attach(GraphicsLayer& layer, ImageBuffer* buffer, bool opaque, PlaceholderFrameIdentifier frame)
{
    assertIsMainThread();
    Locker locker { m_lock };
    if (!(m_delegate = layer.createAsyncContentsDisplayDelegate(m_delegate.get())))
        return std::nullopt;
    if (buffer) {
        protect(m_delegate)->tryCopyToLayer(*buffer, opaque, frame, std::nullopt);
        m_frame = frame;
    }
#if USE(COORDINATED_GRAPHICS)
    else if (protect(m_delegate)->needsFrame() && m_recommitHandler)
        m_recommitHandler();
#endif
    return protect(m_delegate)->destinationLayerID();
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(PlaceholderRenderingContextSource);

Ref<PlaceholderRenderingContextSource> PlaceholderRenderingContextSource::create(PlaceholderRenderingContext& context)
{
    return adoptRef(*new PlaceholderRenderingContextSource(context));
}

PlaceholderRenderingContextSource::PlaceholderRenderingContextSource(PlaceholderRenderingContext& placeholder)
    : m_placeholder(placeholder)
    , m_layerContents(placeholder.layerContents())
{
}

PlaceholderRenderingContextSource::~PlaceholderRenderingContextSource() = default;

void PlaceholderRenderingContextSource::setPlaceholderBuffer(ImageBuffer& imageBuffer, bool originClean, bool opaque, const std::optional<IntRect>& dirtyRect)
{
    auto frame = m_lastFrame.increment();
    m_layerContents->copyFrame(imageBuffer, opaque, frame, dirtyRect);

    if (!m_layerContents->needsFrameBuffers()) {
        setPlaceholderFrameWithoutBuffer(imageBuffer.truncatedLogicalSize(), frame, originClean, opaque);
        return;
    }
    // The next frame without a buffer has to mark the buffer of the placeholder as stale.
    m_lastPlaceholderState = std::nullopt;

    RefPtr clone = imageBuffer.clone();
    if (!clone)
        return;
    std::unique_ptr serializedClone = ImageBuffer::sinkIntoSerializedImageBuffer(WTF::move(clone));
    if (!serializedClone)
        return;
    callOnMainThread([weakPlaceholder = m_placeholder, buffer = WTF::move(serializedClone), frame, originClean, opaque] () mutable {
        assertIsMainThread();
        RefPtr placeholder = weakPlaceholder.get();
        if (!placeholder)
            return;
        RefPtr imageBuffer = SerializedImageBuffer::sinkIntoImageBuffer(WTF::move(buffer), protect(protect(placeholder->canvas())->scriptExecutionContext())->graphicsClient());
        if (!imageBuffer)
            return;
        // Compares the frames, so that a possibly already historical buffer in this main thread
        // task does not override the newest buffer that the worker thread already set.
        protect(placeholder->layerContents())->copyFrame(*imageBuffer, opaque, frame, std::nullopt);
        placeholder->setPlaceholderBuffer(imageBuffer.releaseNonNull(), frame, originClean, opaque);
    });
}

#if PLATFORM(COCOA)
bool PlaceholderRenderingContextSource::setPlaceholderSurface(const MachSendRight& surface, ContentsFormat contentsFormat, const IntSize& size, bool originClean, bool opaque)
{
    if (m_layerContents->needsFrameBuffers())
        return false;
    auto frame = m_lastFrame.increment();
    if (!m_layerContents->displaySurface(surface, contentsFormat, opaque, frame))
        return false;
    setPlaceholderFrameWithoutBuffer(size, frame, originClean, opaque);
    return true;
}
#elif USE(COORDINATED_GRAPHICS)
void PlaceholderRenderingContextSource::prepareContentsDisplayDelegate(GraphicsLayerContentsDisplayDelegate& delegate)
{
    m_layerContents->prepareContentsDisplayDelegate(delegate);
}

bool PlaceholderRenderingContextSource::acceptsDisplayBuffer() const
{
    return !m_layerContents->needsFrameBuffers();
}

bool PlaceholderRenderingContextSource::setPlaceholderDisplayBuffer(std::unique_ptr<CoordinatedPlatformLayerBuffer>&& buffer, const IntSize& size, bool originClean, bool opaque, const std::optional<IntRect>& dirtyRect)
{
    auto frame = m_lastFrame.increment();
    if (!m_layerContents->displayBuffer(WTF::move(buffer), frame, dirtyRect))
        return false;
    setPlaceholderFrameWithoutBuffer(size, frame, originClean, opaque);
    return true;
}
#endif

void PlaceholderRenderingContextSource::setRecommitHandler(Function<void()>&& handler)
{
    m_layerContents->setRecommitHandler(WTF::move(handler));
}

void PlaceholderRenderingContextSource::setPlaceholderFrameWithoutBuffer(const IntSize& size, PlaceholderFrameIdentifier frame, bool originClean, bool opaque)
{
#if USE(COORDINATED_GRAPHICS) && !USE(TEXTURE_MAPPER)
    // The frame is already on the layer, so the placeholder only needs to hear about state changes, or for observers.
    PlaceholderState state { size, originClean, opaque };
    if (std::exchange(m_lastPlaceholderState, state) == state && !m_layerContents->needsFrameNotifications())
        return;
#endif

    callOnMainThread([weakPlaceholder = m_placeholder, size, frame, originClean, opaque] {
        assertIsMainThread();
        if (RefPtr placeholder = weakPlaceholder.get())
            placeholder->setPlaceholderFrameWithoutBuffer(size, frame, originClean, opaque);
    });
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(PlaceholderRenderingContext);

std::unique_ptr<PlaceholderRenderingContext> PlaceholderRenderingContext::create(HTMLCanvasElement& element)
{
    return std::unique_ptr<PlaceholderRenderingContext> { new PlaceholderRenderingContext(element) };
}

PlaceholderRenderingContext::PlaceholderRenderingContext(HTMLCanvasElement& canvas)
    : CanvasRenderingContext(canvas, Type::Placeholder)
    , m_layerContents(PlaceholderLayerContents::create())
{
    updateNeedsFrameNotifications();
}

void PlaceholderRenderingContext::updateNeedsFrameNotifications()
{
    Ref canvas = this->canvas();
    m_layerContents->setNeedsFrameNotifications(canvas->hasObservers() || canvas->hasDisplayBufferObservers());
}

PlaceholderRenderingContext::~PlaceholderRenderingContext() = default;

HTMLCanvasElement& PlaceholderRenderingContext::canvas() const
{
    return downcast<HTMLCanvasElement>(canvasBase());
}

IntSize PlaceholderRenderingContext::size() const
{
    return canvas().size();
}

void PlaceholderRenderingContext::setContentsToLayer(GraphicsLayer& layer)
{
    auto layerID = m_layerContents->attach(layer, m_bufferIsStale ? nullptr : protect(m_buffer).get(), m_opaque, m_frame);
    if (m_layerID.asOptional() == layerID)
        return;
    // With the Skia compositor, attach() already asks the OffscreenCanvas to commit the frame again for the new layer.
#if !USE(COORDINATED_GRAPHICS) || USE(TEXTURE_MAPPER)
    if (m_bufferIsStale)
        m_layerContents->requestFrameBuffers();
#endif
    m_layerID = layerID;
}

void PlaceholderRenderingContext::setPlaceholderBuffer(Ref<ImageBuffer>&& newBufferMoveIn, PlaceholderFrameIdentifier frame, bool originClean, bool opaque)
{
    Ref newBuffer = WTF::move(newBufferMoveIn);
    if (frame <= m_frame)
        return;
    m_frame = frame;
    IntSize newSize = newBuffer->truncatedLogicalSize();
    protect(canvas())->willUpdateContents(FloatRect { { }, newSize }, ShouldApplyPostProcessingToDirtyRect::No);
    m_opaque = opaque;
    updateMemoryCost(newBuffer->memoryCost());
    m_buffer = WTF::move(newBuffer);
    m_bufferNativeImage = nullptr;
    m_bufferIsStale = false;
    updateCanvasForFrame(newSize, originClean);
}

void PlaceholderRenderingContext::setPlaceholderFrameWithoutBuffer(const IntSize& size, PlaceholderFrameIdentifier frame, bool originClean, bool opaque)
{
    if (frame <= m_frame)
        return;
    m_frame = frame;
    protect(canvas())->willUpdateContents(FloatRect { { }, size }, ShouldApplyPostProcessingToDirtyRect::No);
    m_opaque = opaque;
    updateMemoryCost(0);
    m_buffer = nullptr;
    m_bufferNativeImage = nullptr;
    m_bufferIsStale = true;
    updateCanvasForFrame(size, originClean);
}

void PlaceholderRenderingContext::updateCanvasForFrame(const IntSize& size, bool originClean)
{
    Ref canvas = this->canvas();
    canvas->setSizeForControllingContext(size);
    if (originClean)
        canvas->setOriginClean();
    else
        canvas->setOriginTainted();
}

void PlaceholderRenderingContext::requestFrameBuffersIfStale()
{
    if (m_bufferIsStale)
        m_layerContents->requestFrameBuffers();
}

PixelFormat PlaceholderRenderingContext::pixelFormat() const
{
    if (auto* buffer = m_buffer.get())
        return buffer->pixelFormat();
    return CanvasRenderingContext::pixelFormat();
}

RefPtr<ImageBuffer> PlaceholderRenderingContext::surfaceBufferToImageBuffer(SurfaceBuffer)
{
    requestFrameBuffersIfStale();
    if (!m_buffer) {
        // Transparent black bitmaps are not cached.
        return protect(canvas())->createTransparentBlackImageBuffer();
    }
    ASSERT(!m_bufferIsStale);
    return m_buffer;
}

RefPtr<NativeImage> PlaceholderRenderingContext::surfaceBufferToNativeImage(SurfaceBuffer)
{
    requestFrameBuffersIfStale();
    if (m_bufferNativeImage) {
        ASSERT(!m_bufferIsStale);
        return m_bufferNativeImage;
    }
    RefPtr buffer = m_buffer;
    if (!buffer) {
        // No frame has been committed yet, so the placeholder reads as transparent black.
        return ImageBuffer::sinkIntoNativeImage(protect(canvas())->createTransparentBlackImageBuffer());
    }
    ASSERT(!m_bufferIsStale);
    m_bufferNativeImage = buffer->copyNativeImage();
    return m_bufferNativeImage;
}

bool PlaceholderRenderingContext::isSurfaceBufferTransparentBlack(SurfaceBuffer) const
{
    return !m_buffer && !m_bufferIsStale;
}

void PlaceholderRenderingContext::didUpdateCanvasSizeProperties(bool)
{
}

}

#endif
