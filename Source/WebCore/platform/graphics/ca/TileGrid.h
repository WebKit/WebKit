/*
 * Copyright (C) 2011-2025 Apple Inc. All rights reserved.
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

#include "IntPointHash.h"
#include "IntRect.h"
#include "PlatformCALayerClient.h"
#include "TileGridIdentifier.h"
#include "TilePaintQueue.h"
#include "Timer.h"
#include <wtf/CheckedPtr.h>
#include <wtf/Deque.h>
#include <wtf/HashCountedSet.h>
#include <wtf/HashMap.h>
#include <wtf/Ref.h>
#include <wtf/TZoneMalloc.h>

#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
#include "DynamicContentScalingDisplayList.h"
#endif

#if USE(CG)
typedef struct CGContext *CGContextRef;
#endif

namespace WebCore {

class GraphicsContext;
class PlatformCALayer;
class TileController;

using TileIndex = IntPoint;

enum class IsInLayerTree : bool { No, Yes };

class TileGrid final : public PlatformCALayerClient, public CanMakeCheckedPtr<TileGrid> {
    WTF_MAKE_TZONE_ALLOCATED(TileGrid);
    WTF_MAKE_NONCOPYABLE(TileGrid);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(TileGrid);
public:
    explicit TileGrid(TileController&);
    ~TileGrid();

    TileGridIdentifier identifier() const { return m_identifier; }

#if USE(CA)
    PlatformCALayer& containerLayer() LIFETIME_BOUND { return m_containerLayer; }
#endif

    void setIsZoomedOutTileGrid(bool);

    void setScale(float);
    float scale() const { return m_scale; }
    float deviceScaleFactor() const { return m_deviceScaleFactor; }

    void setNeedsDisplay();
    void setNeedsDisplayInRect(const IntRect&);
    void dropTilesInRect(const IntRect&);

#if HAVE(SUPPORT_HDR_DISPLAY)
    bool setNeedsDisplayIfEDRHeadroomExceeds(float);
#endif

    void updateTileLayerProperties();
    void defaultTileColorDidChange();

    Vector<TilePaintRequest> startTilePaints(unsigned maximumCount);
    TilePaintOutcome didPaintTile(TilePaintResult&&);
    void didNotPaintTile(const TilePaintRequest&);
    void swapTileContents();
    bool hasVisibleTilesWaitingForPaint() const;
    bool hasPaintedContents() const;
    void addTilePaintingStatistics(TilePaintingStatistics&, IsInLayerTree) const;

    bool prepopulateRect(const FloatRect&);

    enum ValidationPolicyFlag : uint8_t {
        PruneSecondaryTiles = 1 << 0,
        UnparentAllTiles    = 1 << 1
    };
    void revalidateTiles(OptionSet<ValidationPolicyFlag> = { });

    bool tilesWouldChangeForCoverageRect(const FloatRect&) const;

    NODELETE IntRect tileCoverageRect() const;
    IntRect extent() const;
    
    IntSize tileSize() const { return m_tileSize; }
    FloatRect rectForTile(TileIndex) const;

    double retainedTileBackingStoreMemory() const;
    unsigned blankPixelCount() const;

#if USE(CG)
    void drawTileMapContents(CGContextRef, CGRect layerBounds) const;
#endif

#if PLATFORM(IOS_FAMILY)
    unsigned numberOfUnparentedTiles() const { return m_cohortList.size(); }
    void removeUnparentedTilesNow();
#endif

    using TileCohort = unsigned;
    static constexpr TileCohort visibleTileCohort = std::numeric_limits<TileCohort>::max();

    struct TileInfo {
        RefPtr<PlatformCALayer> layer;
        TileCohort cohort { visibleTileCohort };
        bool hasStaleContent { false };
        // Used only when the tiles are painted off the main thread.
        std::unique_ptr<IOSurface> contents;
        std::unique_ptr<IOSurface> readyContents;
        TileContentsGeneration contentsGeneration;
        std::optional<TileContentsGeneration> shownGeneration;
        std::optional<TileContentsGeneration> readyGeneration;
        std::optional<TileContentsGeneration> paintingGeneration;

        std::optional<TileContentsGeneration> paintedGeneration() const { return readyGeneration ? readyGeneration : shownGeneration; }
        bool isWaitingForPaint() const { return paintedGeneration() != contentsGeneration; }
    };

private:
    void setTileNeedsDisplayInRect(const TileIndex&, TileInfo&, const IntRect& repaintRectInTileCoords, const IntRect& coverageRectInTileCoords);
    void setTileNeedsPaint(TileInfo&);
    void invalidateTileContents(TileInfo&, const IntRect& tileRect, const IntRect& coverageRectInTileCoords);
    void updateTileContents(TileInfo&);
    void releaseTileContents(TileInfo&);
    void didUnparentTile(TileInfo&);
    void didReparentTile(TileInfo&);
    bool tileRectIntersectsVisibleRect(const IntRect& tileRect) const;
    bool tileNeedsPaint(const TileInfo&, const IntRect& tileRect) const;

    IntRect rectForTileIndex(const TileIndex&) const;
    bool getTileIndexRangeForRect(const IntRect&, TileIndex& topLeft, TileIndex& bottomRight) const;

    enum class CoverageType { PrimaryTiles, SecondaryTiles };
    IntRect ensureTilesForRect(const FloatRect&, HashSet<TileIndex>& tilesNeedingDisplay, CoverageType);

    struct TileCohortInfo {
        TileCohort cohort;
        MonotonicTime creationTime;
        TileCohortInfo(TileCohort inCohort, MonotonicTime inTime)
            : cohort(inCohort)
            , creationTime(inTime)
        { }

        Seconds timeUntilExpiration();
    };

    void removeAllTiles();
    void removeAllSecondaryTiles();
    void removeTilesInCohort(TileCohort);

    void scheduleCohortRemoval();
    void cohortRemovalTimerFired();
    NODELETE TileCohort nextTileCohort() const;
    void startedNewCohort(TileCohort);
    NODELETE TileCohort newestTileCohort() const;
    NODELETE TileCohort oldestTileCohort() const;

    void removeTiles(const Vector<TileIndex>& toRemove);

    // PlatformCALayerClient
    PlatformLayerIdentifier platformCALayerIdentifier() const override;
    void platformCALayerPaintContents(PlatformCALayer*, GraphicsContext&, const FloatRect&, OptionSet<GraphicsLayerPaintBehavior>) override;
    bool platformCALayerShowDebugBorders() const override;
    bool platformCALayerShowRepaintCounter(PlatformCALayer*) const override;
    int platformCALayerRepaintCount(PlatformCALayer*) const override;
    int platformCALayerIncrementRepaintCount(PlatformCALayer*) override;
    bool platformCALayerContentsOpaque() const override;
    bool platformCALayerDrawsContent() const override { return true; }
    bool platformCALayerDelegatesDisplay(PlatformCALayer*) const override;
    void platformCALayerLayerDisplay(PlatformCALayer*) override { }
    float platformCALayerDeviceScaleFactor() const override;
    bool isUsingDisplayListDrawing(PlatformCALayer*) const override;
#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
    std::optional<DynamicContentScalingDisplayList> platformCALayerDynamicContentScalingDisplayList(const PlatformCALayer*) const override;
#endif
    OptionSet<ContentsFormat> screenContentsFormats() const override;

    TileGridIdentifier m_identifier;
    const CheckedRef<TileController> m_controller;
#if USE(CA)
    const Ref<PlatformCALayer> m_containerLayer;
#endif

    HashMap<TileIndex, TileInfo> m_tiles;

    IntRect m_primaryTileCoverageRect;
    Vector<FloatRect> m_secondaryTileCoverageRects;

    Deque<TileCohortInfo> m_cohortList;

    Timer m_cohortRemovalTimer;

    HashCountedSet<PlatformCALayer*> m_tileRepaintCounts;
    
    IntSize m_tileSize;

    float m_scale { 1 };
    float m_deviceScaleFactor { 1 };
    std::optional<float> m_scaleAtLastRevalidation;
};

}
