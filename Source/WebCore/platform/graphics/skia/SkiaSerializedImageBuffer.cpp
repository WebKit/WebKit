/*
 * Copyright (C) 2026 Igalia S.L.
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
#include "SkiaSerializedImageBuffer.h"

#if USE(SKIA)
#include "GLContext.h"
#include "GLFence.h"
#include "GraphicsContext.h"
#include "NativeImage.h"
#include "PlatformDisplay.h"
#include <wtf/HashSet.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(SkiaSerializedImageBuffer);

static Lock s_buffersWithContextImageLock;

static HashSet<SkiaSerializedImageBuffer*>& buffersWithContextImage() WTF_REQUIRES_LOCK(s_buffersWithContextImageLock)
{
    static NeverDestroyed<HashSet<SkiaSerializedImageBuffer*>> buffers;
    return buffers;
}

SkiaSerializedImageBuffer::SkiaSerializedImageBuffer(ImageBuffer& imageBuffer)
    : m_memoryCost(imageBuffer.memoryCost())
{
    // Non accelerated ImageBuffer can be transferred to other threads.
    if (imageBuffer.renderingMode() != RenderingMode::Accelerated) {
        lazyInitialize(m_imageBuffer, Ref { imageBuffer });
        return;
    }

    // Accelerated ImageBuffer can't be transferred to other threads, so
    // we take an image snapshot and the parameters needed to create a
    // new ImageBuffer to draw the image snapshot into.
    imageBuffer.flushDrawingContext();
    m_image = imageBuffer.createNativeImageReference();
    m_runLoop = RunLoop::currentSingleton();
    m_logicalSize = imageBuffer.logicalSize();
    m_resolutionScale = imageBuffer.resolutionScale();
    m_colorSpace = imageBuffer.colorSpace();
    m_bufferFormat = { imageBuffer.pixelFormat() };
    m_fence = GLFence::create(PlatformDisplay::sharedDisplay().glDisplay());
    m_imageContext = m_image ? m_image->grContext() : nullptr;
    if (m_imageContext) {
        Locker locker { s_buffersWithContextImageLock };
        buffersWithContextImage().add(this);
    }
}

SkiaSerializedImageBuffer::~SkiaSerializedImageBuffer()
{
    if (m_imageContext) {
        Locker locker { s_buffersWithContextImageLock };
        buffersWithContextImage().remove(this);
    }

    // The snapshot holds the last reference to a texture of this thread's GrContext once the source
    // ImageBuffer is gone, so it has to be released here too: Skia's resource cache is not thread safe.
    if (!m_image)
        return;

    if (auto runLoop = m_runLoop.get(); runLoop && runLoop.get() != &RunLoop::currentSingleton()) {
        runLoop->dispatch([image = WTF::move(m_image), fence = WTF::move(m_releaseFence)] mutable {
            if (fence) {
                PlatformDisplay::makeSkiaGLContextCurrentIfExists();
                fence->serverWait();
            }
            image = nullptr;
        });
    }
}

RefPtr<ImageBuffer> SkiaSerializedImageBuffer::sinkIntoImageBuffer()
{
    if (m_imageBuffer)
        return m_imageBuffer;

    // The thread that took the image waits for this lock before it releases the resources of its GrDirectContext.
    Locker locker { m_imageLock };
    m_didSinkImage = true;
    if (!m_image)
        return nullptr;

    if (!PlatformDisplay::sharedDisplay().skiaGLContext()->makeContextCurrent())
        return nullptr;

    auto copiedImageBuffer = ImageBuffer::create(m_logicalSize, RenderingMode::Accelerated, RenderingPurpose::Unspecified, m_resolutionScale, m_colorSpace, m_bufferFormat);
    if (!copiedImageBuffer)
        return nullptr;

    if (m_fence) {
        m_fence->serverWait();
        m_fence = nullptr;
    }

    FloatRect destination({ }, m_logicalSize);
    FloatRect source = destination;
    source.scale(m_resolutionScale);
    copiedImageBuffer->context().drawNativeImage(*m_image, destination, source, { CompositeOperator::Copy });
    copiedImageBuffer->flushDrawingContext();
    // The fence makes the thread that owns the source image wait for these operations before it releases the image.
    m_releaseFence = GLFence::create(PlatformDisplay::sharedDisplay().glDisplay());
    return copiedImageBuffer;
}

void SkiaSerializedImageBuffer::detachFromContext(GrDirectContext& grContext)
{
    Locker locker { s_buffersWithContextImageLock };
    buffersWithContextImage().removeIf([&](auto& buffer) {
        if (buffer->m_imageContext != &grContext)
            return false;
        buffer->detachImageFromContext(grContext);
        return true;
    });
}

void SkiaSerializedImageBuffer::detachImageFromContext(GrDirectContext& grContext)
{
    Locker locker { m_imageLock };
    m_fence = nullptr;
    RefPtr image = std::exchange(m_image, nullptr);
    if (image && !m_didSinkImage)
        m_image = NativeImage::create(image->platformImage()->makeRasterImage(&grContext));
}

size_t SkiaSerializedImageBuffer::memoryCost() const
{
    return m_memoryCost;
}

} // namespace WebCore

#endif // USE(SKIA)
