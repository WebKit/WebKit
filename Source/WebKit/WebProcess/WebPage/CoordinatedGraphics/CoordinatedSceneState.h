/*
 * Copyright (C) 2024 Igalia S.L.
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
#include <WebCore/CoordinatedCompositionReason.h>
#include <WebCore/IntSize.h>
#include <atomic>
#include <wtf/Deque.h>
#include <wtf/HashSet.h>
#include <wtf/Lock.h>
#include <wtf/MainThread.h>
#include <wtf/ThreadSafeRefCounted.h>

namespace WebCore {
class CoordinatedPlatformLayer;
}

namespace WebKit {

class CoordinatedSceneState final : public ThreadSafeRefCounted<CoordinatedSceneState> {
    WTF_MAKE_TZONE_ALLOCATED(CoordinatedSceneState);
public:
    static Ref<CoordinatedSceneState> create()
    {
        return adoptRef(*new CoordinatedSceneState());
    }
    ~CoordinatedSceneState();

    WebCore::CoordinatedPlatformLayer& rootLayer() const { return m_rootLayer.get(); }

    void setRootLayerChildren(Vector<Ref<WebCore::CoordinatedPlatformLayer>>&&);
    void addLayer(WebCore::CoordinatedPlatformLayer&);
    void removeLayer(WebCore::CoordinatedPlatformLayer&);
    void setViewportSize(const WebCore::IntSize&, float deviceScaleFactor);

    bool flush(uint64_t renderingUpdateID);
    void commitPendingScrollingPositions();

    struct ViewportSize {
        WebCore::IntSize size;
        float deviceScaleFactor { 1 };
    };

    struct RenderingUpdate {
        explicit RenderingUpdate(uint64_t renderingUpdateID)
            : id(renderingUpdateID)
        {
        }

        bool isEmpty() const { return layersAdded.isEmpty() && layersRemoved.isEmpty() && !hasLayerChanges && !viewportSize; }

        uint64_t id { 0 };
        std::optional<ViewportSize> viewportSize;
        HashSet<Ref<WebCore::CoordinatedPlatformLayer>> layersAdded;
        HashSet<Ref<WebCore::CoordinatedPlatformLayer>> layersRemoved;
        bool hasLayerChanges { false };
    };

    Vector<RenderingUpdate, 2> takeRenderingUpdates(uint64_t renderingUpdateID);

    enum class ChangedPreRenderedTiles : bool { No, Yes };
    ChangedPreRenderedTiles flushCompositingState(const OptionSet<WebCore::CompositionReason>&, Vector<RenderingUpdate, 2>&&, std::optional<uint64_t> renderingUpdateID);
    void purgeBackingStores();
    void invalidate();

    void invalidateCommittedLayers();

    void waitUntilPaintingFinished();

    void didChangeLayerPendingScrollingPosition(WebCore::CoordinatedPlatformLayer&);
    void layerNeedsBackingStoreUpdate(WebCore::CoordinatedPlatformLayer&);
    void updatePendingBackingStores();

    void willPaintTile(uint64_t);
    bool didPaintTile(uint64_t);
    ChangedPreRenderedTiles didPaintPreRenderedTile(WebCore::CoordinatedPlatformLayer&);
    ChangedPreRenderedTiles processLayersWithPreRenderedTiles(const Function<bool()>& shouldStopProcessingTiles);
    bool hasPendingTiles(uint64_t) const;

private:
    CoordinatedSceneState();

    const Ref<WebCore::CoordinatedPlatformLayer> m_rootLayer;
    HashSet<Ref<WebCore::CoordinatedPlatformLayer>> m_layers WTF_GUARDED_BY_CAPABILITY(mainThread);
    HashSet<Ref<WebCore::CoordinatedPlatformLayer>> m_layersToAdd WTF_GUARDED_BY_CAPABILITY(mainThread);
    HashSet<Ref<WebCore::CoordinatedPlatformLayer>> m_layersToRemove WTF_GUARDED_BY_CAPABILITY(mainThread);
    std::atomic<bool> m_didChangeLayers { false };
    std::optional<ViewportSize> m_pendingViewportSize WTF_GUARDED_BY_CAPABILITY(mainThread);
    Lock m_renderingUpdatesQueueLock;
    Deque<RenderingUpdate> m_renderingUpdatesQueue WTF_GUARDED_BY_LOCK(m_renderingUpdatesQueueLock);
    HashSet<Ref<WebCore::CoordinatedPlatformLayer>> m_committedLayers;
    Lock m_layersWithPendingScrollingPositionLock;
    Vector<Ref<WebCore::CoordinatedPlatformLayer>> m_layersWithPendingScrollingPosition WTF_GUARDED_BY_LOCK(m_layersWithPendingScrollingPositionLock);
    Vector<Ref<WebCore::CoordinatedPlatformLayer>> m_layersWithPendingBackingStoreUpdate WTF_GUARDED_BY_CAPABILITY(mainThread);
    Lock m_layersWithPreRenderedTilesLock;
    HashSet<Ref<WebCore::CoordinatedPlatformLayer>> m_layersWithPreRenderedTiles WTF_GUARDED_BY_LOCK(m_layersWithPreRenderedTilesLock);
    mutable Lock m_pendingTilesLock;
    struct PendingTilesCounter {
        uint64_t renderingUpdateID { 0 };
        unsigned count { 0 };
    };
    Vector<PendingTilesCounter, 2> m_pendingTiles WTF_GUARDED_BY_LOCK(m_pendingTilesLock);
    Lock m_stateLock;
};

} // namespace WebKit

#endif // USE(COORDINATED_GRAPHICS)

