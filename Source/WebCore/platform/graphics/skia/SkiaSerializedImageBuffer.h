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

#pragma once

#if USE(SKIA)
#include "ImageBuffer.h"
#include <wtf/Lock.h>
#include <wtf/RunLoop.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/ThreadSafeWeakPtr.h>

class GrDirectContext;

namespace WebCore {
class GLFence;
class ImageBuffer;
class Nativeimage;

class SkiaSerializedImageBuffer final : public SerializedImageBuffer {
    WTF_MAKE_TZONE_ALLOCATED(SkiaSerializedImageBuffer);
public:
    explicit SkiaSerializedImageBuffer(ImageBuffer&);
    virtual ~SkiaSerializedImageBuffer();

    // Has to be called in the thread of the context, before the context releases its resources.
    static void detachFromContext(GrDirectContext&);

private:
    RefPtr<ImageBuffer> sinkIntoImageBuffer() override;
    size_t memoryCost() const override;
    void detachImageFromContext(GrDirectContext&);

    const RefPtr<ImageBuffer> m_imageBuffer;
    FloatSize m_logicalSize;
    float m_resolutionScale { 1 };
    ColorSpace m_colorSpace { ColorSpace::SRGB() };
    ImageBufferFormat m_bufferFormat;
    Lock m_imageLock;
    RefPtr<NativeImage> m_image WTF_GUARDED_BY_LOCK(m_imageLock);
    std::unique_ptr<GLFence> m_fence WTF_GUARDED_BY_LOCK(m_imageLock);
    std::unique_ptr<GLFence> m_releaseFence WTF_GUARDED_BY_LOCK(m_imageLock);
    bool m_didSinkImage WTF_GUARDED_BY_LOCK(m_imageLock) { false };
    GrDirectContext* m_imageContext { nullptr };
    ThreadSafeWeakPtr<RunLoop> m_runLoop;
    size_t m_memoryCost { 0 };
};

} // namespace WebCore

#endif // USE(SKIA)
