/*
 * Copyright (C) 2015, 2025 Igalia S.L.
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

#if USE(COORDINATED_GRAPHICS)
#include <wtf/MainThread.h>
#include <wtf/RefPtr.h>
#include <wtf/RunLoop.h>
#include <wtf/ThreadSafeRefCounted.h>

#if !USE(TEXTURE_MAPPER)
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
#include <skia/gpu/ganesh/GrContextThreadSafeProxy.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END
#endif

namespace WebCore {
class CoordinatedPlatformLayer;
class CoordinatedPlatformLayerBuffer;
class IntSize;
class TextureMapperLayer;

class CoordinatedPlatformLayerBufferProxy final : public ThreadSafeRefCounted<CoordinatedPlatformLayerBufferProxy> {
public:
    static Ref<CoordinatedPlatformLayerBufferProxy> create(Ref<CoordinatedPlatformLayer>&&);
    ~CoordinatedPlatformLayerBufferProxy();

    void invalidate();
    bool isValid() const { return !!m_layer; }

#if USE(TEXTURE_MAPPER)
    std::unique_ptr<CoordinatedPlatformLayerBuffer> takePendingBuffer();
    void setDisplayBuffer(std::unique_ptr<CoordinatedPlatformLayerBuffer>&&);
#else
#if USE(GSTREAMER) || USE(EXTERNAL_HOLEPUNCH)
    void setInitialDisplayBuffer(RefPtr<CoordinatedPlatformLayerBuffer>&&);
#endif
    RefPtr<CoordinatedPlatformLayerBuffer> takePendingBuffer();
    void setDisplayBuffer(RefPtr<CoordinatedPlatformLayerBuffer>&&);
#endif

#if ENABLE(VIDEO) && USE(GSTREAMER_GL)
    enum class ShouldWait : bool { No, Yes };
    void dropCurrentBufferWhilePreservingTexture(ShouldWait);
#endif

#if !USE(TEXTURE_MAPPER)
    sk_sp<GrContextThreadSafeProxy> threadSafeGrContext() const;
#endif

private:
    explicit CoordinatedPlatformLayerBufferProxy(Ref<CoordinatedPlatformLayer>&&);

    RefPtr<CoordinatedPlatformLayer> m_layer;
#if USE(TEXTURE_MAPPER)
    std::unique_ptr<CoordinatedPlatformLayerBuffer> m_pendingBuffer WTF_GUARDED_BY_CAPABILITY(mainThread);
#else
    RefPtr<CoordinatedPlatformLayerBuffer> m_pendingBuffer WTF_GUARDED_BY_CAPABILITY(mainThread);
#endif
#if ENABLE(VIDEO) && USE(GSTREAMER)
    RefPtr<RunLoop> m_compositingRunLoop;
#endif
};

} // namespace WebCore

#endif // USE(COORDINATED_GRAPHICS)
