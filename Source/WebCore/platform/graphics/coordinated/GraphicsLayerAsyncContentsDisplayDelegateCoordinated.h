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

#if USE(COORDINATED_GRAPHICS)
#include "GraphicsLayerContentsDisplayDelegate.h"
#include <wtf/Lock.h>
#include <wtf/Ref.h>
#include <wtf/RefPtr.h>

namespace WebCore {

class GraphicsLayer;

class GraphicsLayerAsyncContentsDisplayDelegateCoordinated final : public GraphicsLayerAsyncContentsDisplayDelegate {
public:
    static Ref<GraphicsLayerAsyncContentsDisplayDelegateCoordinated> create(GraphicsLayer&);
    virtual ~GraphicsLayerAsyncContentsDisplayDelegateCoordinated();

    void updateGraphicsLayer(GraphicsLayer&);

private:
    GraphicsLayerAsyncContentsDisplayDelegateCoordinated();

#if USE(TEXTURE_MAPPER)
    void setDisplayBuffer(std::unique_ptr<CoordinatedPlatformLayerBuffer>&&) override;
    void setOffscreenCanvasBuffer(std::unique_ptr<CoordinatedPlatformLayerBuffer>&&, PlaceholderFrameIdentifier, const std::optional<IntRect>& dirtyRect);
#else
    void setDisplayBuffer(RefPtr<CoordinatedPlatformLayerBuffer>&&) override;
    // Can be used from any thread. Hands the buffer to the target layer, and keeps it.
    void setOffscreenCanvasBuffer(Ref<CoordinatedPlatformLayerBuffer>&&, PlaceholderFrameIdentifier, const std::optional<IntRect>& dirtyRect);
    void setTargetLayer(CoordinatedPlatformLayer&) override;
    void clearTargetLayer(CoordinatedPlatformLayer&) override;
    bool tryDisplayBuffer(Ref<CoordinatedPlatformLayerBuffer>&&, PlaceholderFrameIdentifier, const std::optional<IntRect>&) override;
#endif
    void display(CoordinatedPlatformLayer&, std::optional<Damage>&&) override;

#if USE(SKIA)
    void setThreadSafeGrContext(const sk_sp<GrContextThreadSafeProxy>&) override;
#endif

    bool tryCopyToLayer(ImageBuffer&, bool opaque, PlaceholderFrameIdentifier, const std::optional<IntRect>& dirtyRect) override;
    bool needsFrame() override;

    Lock m_displayBufferLock;
#if USE(TEXTURE_MAPPER)
    std::unique_ptr<CoordinatedPlatformLayerBuffer> m_displayBuffer WTF_GUARDED_BY_LOCK(m_displayBufferLock);
#else
    RefPtr<CoordinatedPlatformLayerBuffer> m_displayBuffer WTF_GUARDED_BY_LOCK(m_displayBufferLock);
#endif
    RefPtr<CoordinatedPlatformLayer> m_targetLayer WTF_GUARDED_BY_LOCK(m_displayBufferLock);
    bool m_targetLayerHasBuffer WTF_GUARDED_BY_LOCK(m_displayBufferLock) { false };
};

} // namespace WebCore

#endif // USE(COORDINATED_GRAPHICS)
