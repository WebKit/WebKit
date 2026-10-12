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

#if PLATFORM(MAC)

#include <WebCore/FloatRect.h>
#include <WebCore/FrameIdentifier.h>
#include <WebCore/IntPoint.h>
#include <WebCore/PlatformLayerIdentifier.h>
#include <WebCore/ProcessIdentifier.h>
#include <wtf/CheckedPtr.h>
#include <wtf/CompletionHandler.h>
#include <wtf/HashMap.h>
#include <wtf/HashSet.h>
#include <wtf/Markable.h>
#include <wtf/MonotonicObjectIdentifier.h>
#include <wtf/MonotonicTime.h>
#include <wtf/ObjectIdentifier.h>
#include <wtf/RetainPtr.h>
#include <wtf/RunLoop.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>
#include <wtf/WeakPtr.h>
#include <wtf/WeakRef.h>

OBJC_CLASS CALayer;
OBJC_CLASS WKFindOverlayLayer;

namespace WebKit {

struct FindOverlayDataGenerationType;
struct FindOverlayRasterGenerationType;
struct FindOverlayRasterResult;
struct FindOverlayRootRectRounding;
struct FindOverlayRootSnapshot;
struct FindOverlaySurface;
struct FindOverlayTileArea;
struct FindOverlayTilePlane;
struct FindOverlayTilePlaneIdentifierType;
struct FindOverlayUpdateInputs;
class RemoteLayerTreeDrawingAreaProxyMac;
class WebFrameProxy;

using FindOverlayDataGeneration = MonotonicObjectIdentifier<FindOverlayDataGenerationType>;
using FindOverlayRasterGeneration = MonotonicObjectIdentifier<FindOverlayRasterGenerationType>;
using FindOverlayTilePlaneIdentifier = ObjectIdentifier<FindOverlayTilePlaneIdentifierType>;

class RemoteLayerTreeFindOverlay final : public CanMakeWeakPtr<RemoteLayerTreeFindOverlay>, public CanMakeCheckedPtr<RemoteLayerTreeFindOverlay> {
    WTF_MAKE_TZONE_ALLOCATED(RemoteLayerTreeFindOverlay);
    WTF_MAKE_NONCOPYABLE(RemoteLayerTreeFindOverlay);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RemoteLayerTreeFindOverlay);
public:
    explicit RemoteLayerTreeFindOverlay(RemoteLayerTreeDrawingAreaProxyMac&);
    ~RemoteLayerTreeFindOverlay();

    void setRootContentsLayerID(std::optional<WebCore::PlatformLayerIdentifier>, std::optional<WebCore::PlatformLayerIdentifier> documentOverlayRootLayerID);
    void reset();
    bool hasRootContentsLayerID() const { return !!m_rootContentsLayerID; }
    void matchRectsDidChange(WebCore::FrameIdentifier rootFrameID);

    void show();
    void hide();
    void clearMatchRectsInProcess(WebCore::ProcessIdentifier);

    void setNeedsUpdate();
    void visibilityDidChange();
    void fadeOutAnimationDidStop(bool finished);

    struct Statistics {
        uint64_t tileLayers { 0 };
        uint64_t paintedTiles { 0 };
        uint64_t dimmingLayers { 0 };
        uint64_t rootPlanes { 0 };
        uint64_t backingBytes { 0 };
        uint64_t rasterCount { 0 };
        uint64_t mappingPasses { 0 };
        uint64_t skippedUpdates { 0 };
        uint64_t layerQueriesUnderLock { 0 };
        float rasterScale { 0 };
        uint64_t rootPlaneRasterCount { 0 };
        uint64_t contentsUpdates { 0 };
        uint64_t planePromotions { 0 };
        uint64_t planeDemotions { 0 };
        uint64_t incomingMainPlanes { 0 };
        uint64_t droppedRasterResults { 0 };
        uint64_t heldRasterResults { 0 };
    };
    void statisticsForTesting(CompletionHandler<void(Statistics&&)>&&);
    Vector<WebCore::FloatRect> holeRectsForTesting() const;
    Vector<Vector<WebCore::FloatRect>> rootPlaneHoleRectsForTesting() const;
    void setHoldsRasterResultsForTesting(bool);

private:
    using OriginCorrections = HashMap<WebCore::FrameIdentifier, std::optional<WebCore::FloatSize>>;

    struct RootMotion {
        WebCore::FloatPoint origin;
        WebCore::FloatRect clipRect;
        FindOverlayDataGeneration generation;
        MonotonicTime lastMoveTime { -MonotonicTime::infinity() };
        MonotonicTime lastSelfScrollTime { -MonotonicTime::infinity() };
        bool isMoving { false };
    };

    RetainPtr<CALayer> rootContentsLayer() const;
    void ensureContainerLayer();
    void didPaintDimmingSurface(std::unique_ptr<FindOverlaySurface>&&);
    bool containerLayerIsInUse() const;
    void attachContainerLayer(CALayer *rootContentsLayer);
    void animateOpacity(float targetOpacity);
    void fadeOutDidFinish();
    void addPreCommitHandler();
    void update();
    Vector<FindOverlayRootSnapshot> snapshotRoots(CALayer *rootContentsLayer, const WebCore::FloatRect& visibleRect) const;
    RetainPtr<CALayer> hostedRootLayer(const WebFrameProxy&) const;
    std::optional<WebCore::FloatSize> originCorrection(WebFrameProxy& rootFrame, OriginCorrections&) const;
    std::optional<WebCore::FloatRect> clipRectForRoot(WebFrameProxy& rootFrame, CALayer *, CALayer *rootContentsLayer, const WebCore::FloatRect& visibleRect, OriginCorrections&) const;
    Vector<WebCore::FloatRect> mapMatchRects(FindOverlayUpdateInputs&, const WebCore::FloatRect& matchSearchRect, const FindOverlayTilePlane&) const;
    void updateRootMotions(const FindOverlayUpdateInputs&);
    void chooseRootPlanes(FindOverlayUpdateInputs&);
    void updateMainPlane(FindOverlayUpdateInputs&);
    void updateRootPlanes(const FindOverlayUpdateInputs&);
    void updateRootPlane(FindOverlayTilePlane&, const WebCore::FloatPoint& rootOrigin, const FindOverlayRootRectRounding&, const FindOverlayUpdateInputs&);
    void updateTilePlane(FindOverlayTilePlane&, FindOverlayTileArea&&, Vector<WebCore::FloatRect>&& matchRects);
    void updateTileLayer(FindOverlayTilePlane&, const WebCore::IntPoint& tileIndex);
    void setLayerContents(CALayer *, id contents);
    Vector<FindOverlayTilePlane*> planes() const;
    FindOverlayTilePlane* planeWithIdentifier(FindOverlayTilePlaneIdentifier);
    bool canTakeSurfaceFromMainPlane(const FindOverlayTilePlane&, const WebCore::IntPoint& tileIndex) const;
    bool tileWaitsForRaster(const FindOverlayTilePlane&, const WebCore::IntPoint& tileIndex) const;
    bool tileNeedsRaster(const FindOverlayTilePlane&, const WebCore::IntPoint& tileIndex) const;
    bool canStartRaster(const FindOverlayTilePlane&, const WebCore::IntPoint& tileIndex) const;
    void scheduleRasters();
    bool hasVisibleTileWaitingForRaster() const;
    void didRasterizeTile(FindOverlayRasterResult&&);
    void setNeedsRasterResultsUpdate();
    void updateRasterResults();
    void applyRasterResults();
    void swapInIncomingPlanesIfReady();
    void updateTileSurfaceVolatility();
    void setTileSurfacesVolatile(bool);
    void removeTiles();
    void updateDimmingLayers();
    uint64_t budgetBytes() const;
    uint64_t budgetBytes(const FindOverlayTilePlane&) const;
    bool isIdleForTesting() const;
    void callStatisticsCompletionHandlersIfIdle();

    const WeakRef<RemoteLayerTreeDrawingAreaProxyMac> m_drawingArea;
    Markable<WebCore::PlatformLayerIdentifier> m_rootContentsLayerID;
    Markable<WebCore::PlatformLayerIdentifier> m_documentOverlayRootLayerID;
    RetainPtr<WKFindOverlayLayer> m_containerLayer;
    std::unique_ptr<FindOverlaySurface> m_dimmingSurface;
    Vector<RetainPtr<CALayer>> m_dimmingLayers;
    std::unique_ptr<FindOverlayTilePlane> m_mainPlane;
    std::unique_ptr<FindOverlayTilePlane> m_incomingMainPlane;
    Vector<std::unique_ptr<FindOverlayTilePlane>> m_rootPlanes;
    Vector<std::unique_ptr<FindOverlayTilePlane>> m_incomingRootPlanes;
    HashMap<WebCore::FrameIdentifier, RootMotion> m_rootMotions;
    RunLoop::Timer m_rootMotionTimer;
    RunLoop::Timer m_rasterResultsTimer;
    std::unique_ptr<FindOverlayUpdateInputs> m_lastUpdateInputs;
    FindOverlayRasterGeneration m_rasterGeneration;
    unsigned m_rasterJobsInFlight { 0 };
    Vector<FindOverlayRasterResult> m_heldRasterResults;
    Statistics m_statistics;
    mutable uint64_t m_layerQueriesUnderLock { 0 };
    Vector<CompletionHandler<void(Statistics&&)>> m_statisticsCompletionHandlers;
    HashSet<WebCore::FrameIdentifier> m_rootsThatSentMatchRectsSinceHide;
    bool m_isShown { false };
    bool m_hasPendingShow { false };
    bool m_hasPendingFadeOut { false };
    bool m_hasScheduledUpdate { false };
    bool m_hasScheduledRasterResultsUpdate { false };
    bool m_isPaintingDimmingSurface { false };
    bool m_tileSurfacesAreVolatile { false };
    bool m_holdsRasterResultsForTesting { false };
};

} // namespace WebKit

#endif // PLATFORM(MAC)
