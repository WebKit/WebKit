/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#include "RemoteLayerTreeTransaction.h"
#include <WebCore/FloatRect.h>
#include <WebCore/FrameIdentifier.h>
#include <WebCore/GraphicsLayerClient.h>
#include <WebCore/IntPoint.h>
#include <WebCore/PlatformLayerIdentifier.h>
#include <WebCore/ProcessIdentifier.h>
#include <wtf/CheckedPtr.h>
#include <wtf/CompletionHandler.h>
#include <wtf/HashSet.h>
#include <wtf/Markable.h>
#include <wtf/RetainPtr.h>
#include <wtf/RunLoop.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>
#include <wtf/WeakPtr.h>
#include <wtf/WeakRef.h>

OBJC_CLASS CALayer;
OBJC_CLASS WKFindOverlayLayer;
typedef struct CGImage* CGImageRef;

namespace WebKit {

class FindOverlayTiledBackingClient;
class HeldTilePaints;
struct FindOverlayMappedTextIndicator;
struct FindOverlayRootGeometry;
struct FindOverlayTextIndicatorKey;
struct FindOverlayTextIndicatorPlacement;
struct FindOverlayTiles;
struct FindOverlayLayerTreeInputs;
class RemoteLayerTreeDrawingAreaProxy;
class WebFrameProxy;
enum class FindOverlayOwnerType : uint8_t;

class RemoteLayerTreeFindOverlay final : public WebCore::GraphicsLayerClient, public CanMakeWeakPtr<RemoteLayerTreeFindOverlay>, public CanMakeCheckedPtr<RemoteLayerTreeFindOverlay> {
    WTF_MAKE_TZONE_ALLOCATED(RemoteLayerTreeFindOverlay);
    WTF_MAKE_NONCOPYABLE(RemoteLayerTreeFindOverlay);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RemoteLayerTreeFindOverlay);
public:
    RemoteLayerTreeFindOverlay(RemoteLayerTreeDrawingAreaProxy&, FindOverlayOwnerType);
    ~RemoteLayerTreeFindOverlay();

    FindOverlayOwnerType ownerType() const { return m_ownerType; }
    void setRootContentsLayerID(std::optional<WebCore::PlatformLayerIdentifier>, std::optional<WebCore::PlatformLayerIdentifier> documentOverlayRootLayerID);
    void reset();
    bool hasRootContentsLayerID() const { return !!m_rootContentsLayerID; }
    void matchRectsDidChange(WebCore::FrameIdentifier rootFrameID);
    void textIndicatorDidChange(WebCore::FrameIdentifier rootFrameID, WebCore::ProcessIdentifier, RemoteLayerTreeTransaction::FindOverlayTextIndicator&&);
    void clearTextIndicators();

    void show(CompletionHandler<void()>&& fadeInHandler = { });
    void hide();
    void detach();
    void clearMatchRectsInProcess(WebCore::ProcessIdentifier);

    void setNeedsUpdate();
    void visibleRectDidChange();
    void visibilityDidChange();
    void fadeOutAnimationDidStop(bool finished);

    struct Statistics {
        uint64_t tileLayers { 0 };
        uint64_t paintedTiles { 0 };
        uint64_t dimmingLayers { 0 };
        uint64_t backingBytes { 0 };
        uint64_t paintCount { 0 };
        uint64_t heldPaintCount { 0 };
        uint64_t mappingPasses { 0 };
        uint64_t skippedUpdates { 0 };
        uint64_t layerQueriesUnderLock { 0 };
        float contentsScale { 0 };
        bool visibleTilesWerePaintedAtFadeIn { false };
        uint64_t textIndicatorLayers { 0 };
        uint64_t textIndicatorPaintCount { 0 };
        uint64_t receivedTextIndicatorCount { 0 };
        bool textIndicatorWasPaintedAtFadeIn { false };
    };
    void statisticsForTesting(CompletionHandler<void(Statistics&&)>&&);
    Vector<WebCore::FloatRect> holeRectsForTesting() const;
    std::optional<WebCore::FloatRect> textIndicatorRectForTesting() const;
    void setHoldsTilePaintsForTesting(bool);
    void heldPaintCountDidChange();
    std::optional<WebCore::IntSize> customTileSize(const WebCore::TiledBacking&) const;
    WebCore::TilePainter createTilePainter(const WebCore::TiledBacking&, const WebCore::FloatRect& tileRect);

private:
    struct StoredTextIndicator {
        WebCore::FrameIdentifier rootFrameID;
        WebCore::ProcessIdentifier processIdentifier;
        RemoteLayerTreeTransaction::FindOverlayTextIndicator textIndicator;
    };

    // GraphicsLayerClient
    void notifyFlushRequired(const WebCore::GraphicsLayer*) final;
    bool isFlushingLayers() const final { return m_isFlushingLayers; }
    float deviceScaleFactor() const final { return m_deviceScale; }
    std::optional<float> customContentsScale(const WebCore::GraphicsLayer&) const final { return m_deviceScale * m_pageScale; }

    RetainPtr<CALayer> rootContentsLayer() const;
    bool anotherFindOverlayIsShown() const;
    void ensureContainerLayer();
    bool isShownOrFadingOut() const;
    bool attachContainerLayer(CALayer *rootContentsLayer);
    void animateOpacity(float targetOpacity);
    void fadeOutDidFinish();
    void addPreCommitHandler(void (RemoteLayerTreeFindOverlay::*)());
    void updateFromLayerTree();
    Vector<FindOverlayRootGeometry> collectRootGeometry(CALayer *rootContentsLayer, const WebCore::FloatRect& visibleRect) const;
    std::optional<FindOverlayRootGeometry> snapshotRoot(WebFrameProxy&, CALayer *, CALayer *rootContentsLayer, const WebCore::FloatRect& visibleRect) const;
    Vector<WebCore::FloatRect> mapMatchRects(FindOverlayLayerTreeInputs&, const WebCore::FloatRect& matchSearchRect) const;
    void updateTiles(FindOverlayLayerTreeInputs&);
    void updateTileKeys(FindOverlayTiles&, Vector<WebCore::FloatRect>&& matchRects, const WebCore::FloatRect& keyedRect);
    FindOverlayTiledBackingClient& tiledBackingClient();
    void ensureTiledLayer(FindOverlayTiles&);
    void destroyTiledLayer(FindOverlayTiles&);
    WebCore::FloatRect tiledLayerCoveredRect() const;
    void setNeedsLayerFlush();
    void flushLayers();
    void flushLayers(const WebCore::FloatRect& visibleRect);
    bool isInWindow() const;
    void updateIsInWindow();
    void removeTiles();
    std::optional<FindOverlayMappedTextIndicator> mapTextIndicator(const FindOverlayLayerTreeInputs&, CALayer *rootContentsLayer);
    static bool rootFrameIsGoneOrInAnotherProcess(const StoredTextIndicator&);
    void updateTextIndicatorPlacement(std::optional<FindOverlayMappedTextIndicator>&&, double scale, const WebCore::FloatRect& visibleRect);
    void updateTextIndicatorLayer();
    bool textIndicatorIsPainted() const;
    void removeTextIndicatorLayer();
    void removeTextIndicator();
    void updateDimmingLayers();
    bool isIdleForTesting() const;
    void callStatisticsCompletionHandlersIfIdle();
    bool visibleTilesArePainted() const;
    void callFadeInHandlerIfVisibleTilesArePainted();
    void callFadeInHandler();

    const WeakRef<RemoteLayerTreeDrawingAreaProxy> m_drawingArea;
    const FindOverlayOwnerType m_ownerType;
    Markable<WebCore::PlatformLayerIdentifier> m_rootContentsLayerID;
    Markable<WebCore::PlatformLayerIdentifier> m_documentOverlayRootLayerID;
    RetainPtr<WKFindOverlayLayer> m_containerLayer;
    Vector<RetainPtr<CALayer>> m_dimmingLayers;
    std::unique_ptr<FindOverlayTiles> m_tiles;
    RunLoop::Timer m_statisticsTimer;
    RunLoop::Timer m_fadeInTimer;
    CompletionHandler<void()> m_fadeInHandler;
    std::unique_ptr<FindOverlayLayerTreeInputs> m_lastUpdateInputs;
    RefPtr<HeldTilePaints> m_heldTilePaints;
    RefPtr<FindOverlayTiledBackingClient> m_tiledBackingClient;
    WebCore::FloatRect m_lastVisibleRect;
    float m_deviceScale { 1 };
    float m_pageScale { 1 };
    Statistics m_statistics;
    mutable uint64_t m_layerQueriesUnderLock { 0 };
    Vector<CompletionHandler<void(Statistics&&)>> m_statisticsCompletionHandlers;
    HashSet<WebCore::FrameIdentifier> m_rootsThatSentMatchRectsSinceHide;
    // At most one text indicator for each root frame, oldest first, and the overlay draws the newest. A process sends a text indicator
    // only when it changes, so an older text indicator stays to be drawn again when a late commit from another process removes the newest.
    Vector<StoredTextIndicator> m_textIndicators;
    std::unique_ptr<FindOverlayTextIndicatorPlacement> m_textIndicatorPlacement;
    std::unique_ptr<FindOverlayTextIndicatorKey> m_textIndicatorLayerKey;
    RefPtr<WebCore::GraphicsLayer> m_textIndicatorClipLayer;
    RefPtr<WebCore::GraphicsLayer> m_textIndicatorLayer;
    bool m_isShown { false };
    bool m_hasPendingShow { false };
    bool m_hasPendingFadeOut { false };
    bool m_hasScheduledUpdate { false };
    bool m_hasScheduledLayerFlush { false };
    bool m_isUpdating { false };
    bool m_isFlushingLayers { false };
};

} // namespace WebKit

