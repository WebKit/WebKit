/*
 * Copyright (C) 2011-2014 Apple Inc. All rights reserved.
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

#if USE(CG)

#include "TileGrid.h"

#include "GraphicsContext.h"
#include "GraphicsLayerClient.h"
#include "IOSurface.h"
#include "ImageBufferBackend.h"
#include "Logging.h"
#include "PlatformCALayer.h"
#include "TileController.h"
#include "TransformationMatrix.h"
#include <wtf/MainThread.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/CString.h>
#include <wtf/text/TextStream.h>

#if PLATFORM(IOS_FAMILY)
#include "TileControllerMemoryHandlerIOS.h"
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(TileGrid);

#if !LOG_DISABLED

static TextStream& operator<<(TextStream& ts, TileGrid::ValidationPolicyFlag flag)
{
    switch (flag) {
    case TileGrid::ValidationPolicyFlag::PruneSecondaryTiles: ts << "prune secondary"_s; break;
    case TileGrid::ValidationPolicyFlag::UnparentAllTiles: ts << "unparent all"_s; break;
    }
    return ts;
}

#endif

TileGrid::TileGrid(TileController& controller)
    : m_identifier(TileGridIdentifier::generate())
    , m_controller(controller)
    , m_containerLayer(controller.rootLayer()->createCompatibleLayer(PlatformCALayer::LayerType::LayerTypeLayer, nullptr))
    , m_cohortRemovalTimer(*this, &TileGrid::cohortRemovalTimerFired)
    , m_tileSize(kDefaultTileSize, kDefaultTileSize)
{
    m_containerLayer.get().setName(TileController::tileGridContainerLayerName());
    m_containerLayer.get().setContentsScale(controller.deviceScaleFactor());
    m_deviceScaleFactor = controller.deviceScaleFactor();
}

TileGrid::~TileGrid()
{
    RELEASE_ASSERT(isMainThread());

    for (auto& tile : m_tiles.values())
        protect(tile.layer)->setOwner(nullptr);
}

FloatRect TileGrid::rectForTile(TileIndex tileIndex) const
{
    return rectForTileIndex(tileIndex);
}

void TileGrid::setIsZoomedOutTileGrid(bool isZoomedOutGrid)
{
    if (isZoomedOutGrid)
        m_containerLayer.get().setName(TileController::zoomedOutTileGridContainerLayerName());
    else
        m_containerLayer.get().setName(TileController::tileGridContainerLayerName());
}

void TileGrid::setScale(float scale)
{
    m_scale = scale;

    TransformationMatrix transform;
    transform.scale(1 / m_scale);
    m_containerLayer->setTransform(transform);

    m_controller->setNeedsRevalidateTiles();

    m_deviceScaleFactor = m_controller->deviceScaleFactor();
    m_containerLayer->setContentsScale(m_deviceScaleFactor);

    for (auto& tile : m_tiles.values())
        protect(tile.layer)->setContentsScale(m_controller->deviceScaleFactor());

    m_controller->willRepaintAllTiles(*this);
}

#if HAVE(SUPPORT_HDR_DISPLAY)
bool TileGrid::setNeedsDisplayIfEDRHeadroomExceeds(float headroom)
{
    bool changed = false;
    for (auto& entry : m_tiles)
        changed |= protect(entry.value.layer)->setNeedsDisplayIfEDRHeadroomExceeds(headroom);
    return changed;
}
#endif

void TileGrid::setNeedsDisplay()
{
    for (auto& entry : m_tiles) {
        TileIndex tileIndex = entry.key;
        TileInfo& tileInfo = entry.value;
        IntRect tileRect = rectForTileIndex(tileIndex);
        if (m_controller->paintsTilesOffMainThread()) {
            invalidateTileContents(tileInfo, tileRect, m_primaryTileCoverageRect);
            continue;
        }

        RefPtr layer = tileInfo.layer;
        if (tileRect.intersects(m_primaryTileCoverageRect) && layer->superlayer()) {
            layer->setNeedsDisplay();
            m_controller->willRepaintTile(*this, tileIndex, tileRect, tileRect);
        } else
            tileInfo.hasStaleContent = true;
    }
}

void TileGrid::setNeedsDisplayInRect(const IntRect& rect)
{
    if (m_tiles.isEmpty())
        return;

    FloatRect scaledRect(rect);
    scaledRect.scale(m_scale);
    IntRect repaintRectInTileCoords(enclosingIntRectPreservingEmptyRects(scaledRect));

    IntSize tileSize = m_tileSize;

    // For small invalidations, lookup the covered tiles.
    if (repaintRectInTileCoords.height() < 2 * tileSize.height() && repaintRectInTileCoords.width() < 2 * tileSize.width()) {
        TileIndex topLeft;
        TileIndex bottomRight;
        if (getTileIndexRangeForRect(repaintRectInTileCoords, topLeft, bottomRight)) {
            for (int y = topLeft.y(); y <= bottomRight.y(); ++y) {
                for (int x = topLeft.x(); x <= bottomRight.x(); ++x) {
                    TileIndex tileIndex(x, y);
                    auto it = m_tiles.find(tileIndex);
                    if (it != m_tiles.end())
                        setTileNeedsDisplayInRect(tileIndex, it->value, repaintRectInTileCoords, m_primaryTileCoverageRect);
                }
            }
        }
        return;
    }

    for (auto& entry : m_tiles)
        setTileNeedsDisplayInRect(entry.key, entry.value, repaintRectInTileCoords, m_primaryTileCoverageRect);
}

void TileGrid::dropTilesInRect(const IntRect& rect)
{
    if (m_tiles.isEmpty())
        return;

    FloatRect scaledRect(rect);
    scaledRect.scale(m_scale);
    IntRect dropRectInTileCoords(enclosingIntRectPreservingEmptyRects(scaledRect));

    Vector<TileIndex> tilesToRemove;

    for (auto& index : m_tiles.keys()) {
        if (rectForTileIndex(index).intersects(dropRectInTileCoords))
            tilesToRemove.append(index);
    }

    removeTiles(tilesToRemove);
}

void TileGrid::setTileNeedsDisplayInRect(const TileIndex& tileIndex, TileInfo& tileInfo, const IntRect& repaintRectInTileCoords, const IntRect& coverageRectInTileCoords)
{
    RefPtr tileLayer = tileInfo.layer.get();

    IntRect tileRect = rectForTileIndex(tileIndex);
    FloatRect tileRepaintRect = tileRect;
    tileRepaintRect.intersect(repaintRectInTileCoords);
    if (tileRepaintRect.isEmpty())
        return;

    if (m_controller->paintsTilesOffMainThread()) {
        // Each paint fills a new buffer, so the whole tile is painted again.
        invalidateTileContents(tileInfo, tileRect, coverageRectInTileCoords);
        return;
    }

    auto tileLocalRepaintRect = tileRepaintRect;
    tileLocalRepaintRect.moveBy(-tileRect.location());
    
    // We could test for intersection with the visible rect. This would reduce painting yet more,
    // but may make scrolling stale tiles into view more frequent.
    if (tileRect.intersects(coverageRectInTileCoords) && tileLayer->superlayer()) {
        tileLayer->setNeedsDisplayInRect(tileLocalRepaintRect);
        m_controller->willRepaintTile(*this, tileIndex, tileRect, tileRepaintRect);

        if (m_controller->rootLayer()->owner()->platformCALayerShowRepaintCounter(0)) {
            FloatRect indicatorRect(0, 0, 52, 27);
            tileLayer->setNeedsDisplayInRect(indicatorRect);
        }
    } else
        tileInfo.hasStaleContent = true;
}

void TileGrid::updateTileLayerProperties()
{
    bool acceleratesDrawing = m_controller->acceleratesDrawing();
    auto contentsFormat = m_controller->contentsFormat();
    bool opaque = m_controller->tilesAreOpaque();
    Color tileDebugBorderColor = m_controller->tileDebugBorderColor();
    float tileDebugBorderWidth = m_controller->tileDebugBorderWidth();
#if HAVE(SUPPORT_HDR_DISPLAY)
    bool tonemappingEnabled = m_controller->tonemappingEnabled();
#endif
    for (auto& tileInfo : m_tiles.values()) {
        RefPtr layer = tileInfo.layer;
        layer->setAcceleratesDrawing(acceleratesDrawing);
        layer->setContentsFormat(contentsFormat);
        layer->setOpaque(opaque);
        layer->setBorderColor(tileDebugBorderColor);
        layer->setBorderWidth(tileDebugBorderWidth);
#if HAVE(SUPPORT_HDR_DISPLAY)
        layer->setTonemappingEnabled(tonemappingEnabled);
#endif
    }
}

void TileGrid::defaultTileColorDidChange()
{
    // A tile painted on the main thread has painted contents from the commit that creates it.
    if (!m_controller->paintsTilesOffMainThread())
        return;

    for (auto& tileInfo : m_tiles.values()) {
        if (!tileInfo.contents)
            updateTileContents(tileInfo);
    }
}

bool TileGrid::tilesWouldChangeForCoverageRect(const FloatRect& coverageRect) const
{
    if (coverageRect.isEmpty())
        return false;

    FloatRect scaledRect(coverageRect);
    scaledRect.scale(m_scale);
    IntRect currentCoverageRectInTileCoords(enclosingIntRectPreservingEmptyRects(scaledRect));

    IntRect tileCoverageRect;
    TileIndex topLeft;
    TileIndex bottomRight;
    if (getTileIndexRangeForRect(currentCoverageRectInTileCoords, topLeft, bottomRight)) {
        tileCoverageRect = rectForTileIndex(topLeft);
        tileCoverageRect.unite(rectForTileIndex(bottomRight));
    }

    return tileCoverageRect != m_primaryTileCoverageRect;
}

bool TileGrid::prepopulateRect(const FloatRect& rect)
{
    LOG_WITH_STREAM(Tiling, stream << "TileGrid " << this << " prepopulateRect: " << rect);

    IntRect enclosingCoverageRect = enclosingIntRectPreservingEmptyRects(rect);
    if (m_primaryTileCoverageRect.contains(enclosingCoverageRect))
        return false;

    m_secondaryTileCoverageRects.append(enclosingCoverageRect);
    return true;
}

IntRect TileGrid::rectForTileIndex(const TileIndex& tileIndex) const
{
    // FIXME: calculating the scaled size here should match with the rest of calculated sizes where we use the combination of
    // enclosingIntRect, expandedIntSize (floor vs ceil).
    // However enclosing this size could reveal gap on root layer's background. see RenderView::backgroundRect()
    IntSize tileSize = m_tileSize;
    IntRect rect(tileIndex.x() * tileSize.width(), tileIndex.y() * tileSize.height(), tileSize.width(), tileSize.height());
    IntRect scaledBounds(m_controller->bounds());
    scaledBounds.scale(m_scale);
    rect.intersect(scaledBounds);
    return rect;
}

bool TileGrid::getTileIndexRangeForRect(const IntRect& rect, TileIndex& topLeft, TileIndex& bottomRight) const
{
    IntRect clampedRect = m_controller->bounds();
    clampedRect.scale(m_scale);
    clampedRect.intersect(rect);
    
    if (clampedRect.isEmpty())
        return false;

    auto tileSize = m_tileSize;
    if (clampedRect.x() >= 0)
        topLeft.setX(clampedRect.x() / tileSize.width());
    else
        topLeft.setX(floorf((float)clampedRect.x() / tileSize.width()));

    if (clampedRect.y() >= 0)
        topLeft.setY(clampedRect.y() / tileSize.height());
    else
        topLeft.setY(floorf((float)clampedRect.y() / tileSize.height()));

    int bottomXRatio = ceil((float)clampedRect.maxX() / tileSize.width());
    bottomRight.setX(std::max(bottomXRatio - 1, 0));

    int bottomYRatio = ceil((float)clampedRect.maxY() / tileSize.height());
    bottomRight.setY(std::max(bottomYRatio - 1, 0));
    
    return true;
}

unsigned TileGrid::blankPixelCount() const
{
    PlatformLayerList tiles(m_tiles.size());
    for (auto& tile : m_tiles.values()) {
        SUPPRESS_FORWARD_DECL_ARG if (auto layer = protect(tile.layer)->platformLayer())
            tiles.append(layer);
    }
    return TileController::blankPixelCountForTiles(tiles, m_controller->visibleRect(), IntPoint(0, 0));
}

void TileGrid::removeTiles(const Vector<TileIndex>& toRemove)
{
    for (size_t i = 0; i < toRemove.size(); ++i) {
        auto tileIndex = toRemove[i];
        TileInfo tileInfo = m_tiles.take(tileIndex);
        protect(tileInfo.layer)->removeFromSuperlayer();
        m_tileRepaintCounts.removeAll(tileInfo.layer.get());
        m_controller->willRemoveTile(*this, tileIndex);
    }
}

void TileGrid::removeAllTiles()
{
    auto tilesToRemove = copyToVector(m_tiles.keys());
    removeTiles(tilesToRemove);
}

void TileGrid::removeAllSecondaryTiles()
{
    Vector<TileIndex> tilesToRemove;

    for (auto& entry : m_tiles) {
        const TileInfo& tileInfo = entry.value;
        if (tileInfo.cohort == visibleTileCohort)
            continue;
        tilesToRemove.append(entry.key);
    }

    removeTiles(tilesToRemove);
}

void TileGrid::removeTilesInCohort(TileCohort cohort)
{
    ASSERT(cohort != visibleTileCohort);
    Vector<TileIndex> tilesToRemove;

    for (auto& entry : m_tiles) {
        const TileInfo& tileInfo = entry.value;
        if (tileInfo.cohort != cohort)
            continue;
        tilesToRemove.append(entry.key);
    }

    removeTiles(tilesToRemove);
}

void TileGrid::revalidateTiles(OptionSet<ValidationPolicyFlag> validationPolicy)
{
    FloatRect coverageRect = m_controller->coverageRect();
    IntRect bounds = m_controller->bounds();

    FloatRect scaledRect(coverageRect);
    scaledRect.scale(m_scale);
    IntRect coverageRectInTileCoords(enclosingIntRectPreservingEmptyRects(scaledRect));

    TileCohort currCohort = nextTileCohort();
    unsigned tilesInCohort = 0;

    Seconds minimumRevalidationTimerDuration = Seconds::infinity();
    bool needsDelayedTileRevalidation = false;

    auto tileSize = m_controller->computeTileSize();

    LOG_WITH_STREAM(Tiling, stream << "TileGrid " << this << " " << identifier() << " (controller " << &m_controller << ") revalidateTiles: bounds " << bounds << " coverageRect" << coverageRect << " old tile size " << m_tileSize << " new tile size " << tileSize << " validation " << validationPolicy);

    auto revalidationType = [&]() {
        if (tileSize != m_tileSize)
            return TileRevalidationType::Full;

        if (!m_scaleAtLastRevalidation || *m_scaleAtLastRevalidation != m_scale)
            return TileRevalidationType::Full;

        return TileRevalidationType::Partial;
    }();

    m_controller->willRevalidateTiles(*this, revalidationType);

    if (tileSize != m_tileSize) {
        removeAllTiles();
        m_tileSize = tileSize;
    }

    m_scaleAtLastRevalidation = m_scale;

    // Move tiles newly outside the coverage rect into the cohort map.
    for (auto& entry : m_tiles) {
        TileInfo& tileInfo = entry.value;
        TileIndex tileIndex = entry.key;

        RefPtr tileLayer = tileInfo.layer.get();
        IntRect tileRect = rectForTileIndex(tileIndex);

        if (tileRect.intersects(coverageRectInTileCoords)) {
            tileInfo.cohort = visibleTileCohort;
            if (tileInfo.hasStaleContent) {
                // FIXME: store a dirty region per layer?
                tileLayer->setNeedsDisplay();
                m_controller->willRepaintTile(*this, tileIndex, tileRect, tileRect);
                tileInfo.hasStaleContent = false;
            }
        } else {
            // Add to the currentCohort if not already in one.
            if (tileInfo.cohort == visibleTileCohort) {
                tileInfo.cohort = currCohort;
                ++tilesInCohort;
                m_controller->willRemoveTile(*this, tileIndex);
                tileLayer->removeFromSuperlayer();
                didUnparentTile(tileInfo);
            } else if (m_controller->shouldAggressivelyRetainTiles() && tileLayer->superlayer()) {
                // Aggressive tile retention means we'll never remove cohorts, but we need to make sure they're unparented.
                // We can't immediately unparent cohorts comprised of secondary tiles that never touch the primary coverage rect,
                // because that would defeat the usefulness of prepopulateRect(); instead, age prepopulated tiles out as if they were being removed.
                for (auto& cohort : m_cohortList) {
                    if (cohort.cohort != tileInfo.cohort)
                        continue;
                    Seconds timeUntilCohortExpires = cohort.timeUntilExpiration();
                    if (timeUntilCohortExpires > 0_s) {
                        minimumRevalidationTimerDuration = std::min(minimumRevalidationTimerDuration, timeUntilCohortExpires);
                        needsDelayedTileRevalidation = true;
                    } else {
                        m_controller->willRemoveTile(*this, tileIndex);
                        tileLayer->removeFromSuperlayer();
                        didUnparentTile(tileInfo);
                    }
                    break;
                }
            }
        }
    }

    if (needsDelayedTileRevalidation)
        m_controller->scheduleTileRevalidation(minimumRevalidationTimerDuration);

    if (!m_controller->shouldAggressivelyRetainTiles()) {
        if (m_controller->shouldTemporarilyRetainTileCohorts())
            scheduleCohortRemoval();
        else if (tilesInCohort) {
            removeTilesInCohort(currCohort);
            tilesInCohort = 0;
        }
    }

    if (tilesInCohort)
        startedNewCohort(currCohort);

    if (validationPolicy & PruneSecondaryTiles) {
        removeAllSecondaryTiles();
        m_cohortList.clear();
    }

    if (validationPolicy & UnparentAllTiles) {
        for (auto& entry : m_tiles) {
            m_controller->willRemoveTile(*this, entry.key);
            protect(entry.value.layer)->removeFromSuperlayer();
            didUnparentTile(entry.value);
        }
    }

    auto boundsAtLastRevalidate = m_controller->boundsAtLastRevalidate();
    if (boundsAtLastRevalidate != bounds) {
        // If there are margin tiles and the bounds have grown taller or wider, then the tiles that used to
        // be bottom or right margin tiles need to be invalidated.
        if (m_controller->hasMargins()) {
            if (bounds.width() > boundsAtLastRevalidate.width() || bounds.height() > boundsAtLastRevalidate.height()) {
                IntRect boundsWithoutMargin = m_controller->boundsWithoutMargin();
                IntRect oldBoundsWithoutMargin = m_controller->boundsAtLastRevalidateWithoutMargin();

                if (bounds.height() > boundsAtLastRevalidate.height()) {
                    IntRect formerBottomMarginRect = IntRect(oldBoundsWithoutMargin.x(), oldBoundsWithoutMargin.height(),
                        oldBoundsWithoutMargin.width(), boundsWithoutMargin.height() - oldBoundsWithoutMargin.height());
                    setNeedsDisplayInRect(formerBottomMarginRect);
                }

                if (bounds.width() > boundsAtLastRevalidate.width()) {
                    IntRect formerRightMarginRect = IntRect(oldBoundsWithoutMargin.width(), oldBoundsWithoutMargin.y(),
                        boundsWithoutMargin.width() - oldBoundsWithoutMargin.width(), oldBoundsWithoutMargin.height());
                    setNeedsDisplayInRect(formerRightMarginRect);
                }
            }
        }

        FloatRect scaledBounds(bounds);
        scaledBounds.scale(m_scale);
        IntRect boundsInTileCoords(enclosingIntRectPreservingEmptyRects(scaledBounds));

        TileIndex topLeftForBounds;
        TileIndex bottomRightForBounds;
        if (getTileIndexRangeForRect(boundsInTileCoords, topLeftForBounds, bottomRightForBounds)) {
            Vector<TileIndex> tilesToRemove;
            for (auto& index : m_tiles.keys()) {
                if (index.y() < topLeftForBounds.y() || index.y() > bottomRightForBounds.y() || index.x() < topLeftForBounds.x() || index.x() > bottomRightForBounds.x())
                    tilesToRemove.append(index);
            }
            removeTiles(tilesToRemove);
        }
    }

    // Ensure primary tile coverage tiles.
    HashSet<TileIndex> tilesNeedingDisplay;
    m_primaryTileCoverageRect = ensureTilesForRect(coverageRect, tilesNeedingDisplay, CoverageType::PrimaryTiles);

    // Ensure secondary tiles (requested via prepopulateRect).
    if (!(validationPolicy & PruneSecondaryTiles)) {
        for (auto& secondaryCoverageRect : m_secondaryTileCoverageRects) {
            FloatRect secondaryRectInLayerCoordinates(secondaryCoverageRect);
            secondaryRectInLayerCoordinates.scale(1 / m_scale);
            ensureTilesForRect(secondaryRectInLayerCoordinates, tilesNeedingDisplay, CoverageType::SecondaryTiles);
        }
        m_secondaryTileCoverageRects.clear();
    }

    if (m_controller->paintsTilesOffMainThread() && std::ranges::any_of(m_tiles.values(), [](auto& tileInfo) { return tileInfo.isWaitingForPaint() && !tileInfo.paintingGeneration; }))
        m_controller->setNeedsTilePaintScheduling();

    m_controller->didRevalidateTiles(*this, revalidationType, tilesNeedingDisplay);
}

TileGrid::TileCohort TileGrid::nextTileCohort() const
{
    if (!m_cohortList.isEmpty())
        return m_cohortList.last().cohort + 1;

    return 1;
}

void TileGrid::startedNewCohort(TileCohort cohort)
{
    m_cohortList.append(TileCohortInfo(cohort, MonotonicTime::now()));
#if PLATFORM(IOS_FAMILY)
    if (!m_controller->isInWindow())
        tileControllerMemoryHandler().tileControllerGainedUnparentedTiles(m_controller.ptr());
#endif
}

TileGrid::TileCohort TileGrid::newestTileCohort() const
{
    return m_cohortList.isEmpty() ? 0 : m_cohortList.last().cohort;
}

TileGrid::TileCohort TileGrid::oldestTileCohort() const
{
    return m_cohortList.isEmpty() ? 0 : m_cohortList.first().cohort;
}

void TileGrid::scheduleCohortRemoval()
{
    const Seconds cohortRemovalTimerSeconds { 1_s };

    // Start the timer, or reschedule the timer from now if it's already active.
    if (!m_cohortRemovalTimer.isActive())
        m_cohortRemovalTimer.startRepeating(cohortRemovalTimerSeconds);
}

Seconds TileGrid::TileCohortInfo::timeUntilExpiration()
{
    Seconds cohortLifeTimeSeconds = 2_s;
    MonotonicTime timeThreshold = MonotonicTime::now() - cohortLifeTimeSeconds;
    return creationTime - timeThreshold;
}

void TileGrid::cohortRemovalTimerFired()
{
    if (m_cohortList.isEmpty()) {
        m_cohortRemovalTimer.stop();
        return;
    }

    while (!m_cohortList.isEmpty() && m_cohortList.first().timeUntilExpiration() < 0_s) {
        TileCohortInfo firstCohort = m_cohortList.takeFirst();
        removeTilesInCohort(firstCohort.cohort);
    }

    m_controller->updateTileCoverageMap();
}

IntRect TileGrid::ensureTilesForRect(const FloatRect& rect, HashSet<TileIndex>& tilesNeedingDisplay, CoverageType newTileType)
{
    if (!m_controller->isInWindow())
        return IntRect();

    FloatRect scaledRect(rect);
    scaledRect.scale(m_scale);
    IntRect rectInTileCoords(enclosingIntRectPreservingEmptyRects(scaledRect));

    TileIndex topLeft;
    TileIndex bottomRight;
    if (!getTileIndexRangeForRect(rectInTileCoords, topLeft, bottomRight))
        return IntRect();

    TileCohort currCohort = nextTileCohort();
    unsigned tilesInCohort = 0;

    IntRect coverageRect;

    for (int y = topLeft.y(); y <= bottomRight.y(); ++y) {
        for (int x = topLeft.x(); x <= bottomRight.x(); ++x) {
            TileIndex tileIndex(x, y);

            IntRect tileRect = rectForTileIndex(tileIndex);

            HashMap<TileIndex, TileInfo>::iterator it;
            constexpr size_t kMaxTileCountPerGrid = 6 * 1024;
            if (m_tiles.size() >= kMaxTileCountPerGrid) [[unlikely]] {
                it = m_tiles.find(tileIndex);
                if (it == m_tiles.end())
                    continue;
            } else
                it = m_tiles.add(tileIndex, TileInfo()).iterator;
            TileInfo& tileInfo = it->value;

            coverageRect.unite(tileRect);

            bool shouldChangeTileLayerFrame = false;

            if (!tileInfo.layer) {
                tileInfo.layer = m_controller->createTileLayer(tileRect, *this);
                ASSERT(!m_tileRepaintCounts.contains(tileInfo.layer.get()));
                if (m_controller->paintsTilesOffMainThread())
                    updateTileContents(tileInfo);
            } else {
                // We already have a layer for this tile. Ensure that its size is correct.
                RefPtr layer = tileInfo.layer;
                FloatSize tileLayerSize(layer->bounds().size());
                shouldChangeTileLayerFrame = tileLayerSize != FloatSize(tileRect.size());

                if (shouldChangeTileLayerFrame) {
                    layer->setBounds(FloatRect(FloatPoint(), tileRect.size()));
                    layer->setPosition(tileRect.location());
                    if (m_controller->paintsTilesOffMainThread()) {
                        releaseTileContents(tileInfo);
                        setTileNeedsPaint(tileInfo);
                    } else
                        layer->setNeedsDisplay();
                }
            }

            if (newTileType == CoverageType::SecondaryTiles && !tileRect.intersects(m_primaryTileCoverageRect)) {
                tileInfo.cohort = currCohort;
                ++tilesInCohort;
            }

            Ref layer = *tileInfo.layer;
            if (m_controller->paintsTilesOffMainThread() ? tileInfo.isWaitingForPaint() : layer->needsDisplay())
                tilesNeedingDisplay.add(tileIndex);

            if (!layer->superlayer()) {
                m_containerLayer.get().appendSublayer(layer);
                didReparentTile(tileInfo);
            }
        }
    }

    if (tilesInCohort)
        startedNewCohort(currCohort);

    return coverageRect;
}

void TileGrid::setTileNeedsPaint(TileInfo& tileInfo)
{
    tileInfo.contentsGeneration.increment();
    m_controller->setNeedsTilePaintScheduling();
}

// A tile outside the coverage is not painted until the tile comes back, so the tile drops its contents instead of keeping them until the repaint.
void TileGrid::invalidateTileContents(TileInfo& tileInfo, const IntRect& tileRect, const IntRect& coverageRectInTileCoords)
{
    if (!tileRect.intersects(coverageRectInTileCoords) || !protect(tileInfo.layer)->superlayer())
        releaseTileContents(tileInfo);
    setTileNeedsPaint(tileInfo);
}

void TileGrid::updateTileContents(TileInfo& tileInfo)
{
    Ref layer { *tileInfo.layer };
    if (!tileInfo.contents) {
        layer->clearContents();
        layer->setBackgroundColor(m_controller->defaultTileColor());
        return;
    }
    layer->setContents(protect(tileInfo.contents->surface()));
    layer->setBackgroundColor({ });
}

void TileGrid::releaseTileContents(TileInfo& tileInfo)
{
    tileInfo.contents = nullptr;
    tileInfo.readyContents = nullptr;
    tileInfo.shownGeneration = std::nullopt;
    tileInfo.readyGeneration = std::nullopt;
    updateTileContents(tileInfo);
}

void TileGrid::didUnparentTile(TileInfo& tileInfo)
{
    if (!m_controller->paintsTilesOffMainThread())
        return;

    if (tileInfo.contents)
        tileInfo.contents->setVolatile(true);
    tileInfo.readyContents = nullptr;
    tileInfo.readyGeneration = std::nullopt;
}

void TileGrid::didReparentTile(TileInfo& tileInfo)
{
    if (!m_controller->paintsTilesOffMainThread() || !tileInfo.contents)
        return;

    if (tileInfo.contents->setVolatile(false) == SetNonVolatileResult::Empty)
        releaseTileContents(tileInfo);
}

bool TileGrid::tileRectIntersectsVisibleRect(const IntRect& tileRect) const
{
    FloatRect visibleRectInTileCoordinates { m_controller->visibleRect() };
    visibleRectInTileCoordinates.scale(m_scale);
    return FloatRect { tileRect }.intersects(visibleRectInTileCoordinates);
}

bool TileGrid::tileNeedsPaint(const TileInfo& tileInfo, const IntRect& tileRect) const
{
    return tileInfo.isWaitingForPaint() && protect(tileInfo.layer)->superlayer() == m_containerLayer.ptr() && tileRect.intersects(m_primaryTileCoverageRect);
}

Vector<TilePaintRequest> TileGrid::startTilePaints(unsigned maximumCount)
{
    struct Candidate {
        TileIndex tileIndex;
        IntRect tileRect;
        std::pair<bool, float> priority;
    };
    FloatRect visibleRectInTileCoordinates { m_controller->visibleRect() };
    visibleRectInTileCoordinates.scale(m_scale);
    Vector<Candidate> candidates;
    for (auto& [tileIndex, tileInfo] : m_tiles) {
        IntRect tileRect { rectForTileIndex(tileIndex) };
        if (tileInfo.paintingGeneration || !tileNeedsPaint(tileInfo, tileRect))
            continue;
        float horizontalDistance { std::max({ visibleRectInTileCoordinates.x() - tileRect.maxX(), tileRect.x() - visibleRectInTileCoordinates.maxX(), 0.f }) };
        float verticalDistance { std::max({ visibleRectInTileCoordinates.y() - tileRect.maxY(), tileRect.y() - visibleRectInTileCoordinates.maxY(), 0.f }) };
        candidates.append({ tileIndex, tileRect, { !tileRectIntersectsVisibleRect(tileRect), horizontalDistance * horizontalDistance + verticalDistance * verticalDistance } });
    }
    size_t count { std::min<size_t>(candidates.size(), maximumCount) };
    std::ranges::partial_sort(candidates, std::next(candidates.begin(), count), { }, &Candidate::priority);

    Vector<TilePaintRequest> requests;
    for (auto& candidate : candidates.span().first(count)) {
        auto& tileInfo { m_tiles.find(candidate.tileIndex)->value };
        tileInfo.paintingGeneration = tileInfo.contentsGeneration;
        requests.append({ m_identifier, candidate.tileIndex, tileInfo.contentsGeneration, candidate.tileRect, m_scale, m_deviceScaleFactor });
    }
    return requests;
}

// A paint of an older generation with the same geometry is still shown until the current paint is shown.
TilePaintOutcome TileGrid::didPaintTile(TilePaintResult&& result)
{
    auto& request { result.request };
    auto iterator { m_tiles.find(request.tileIndex) };
    if (iterator == m_tiles.end())
        return TilePaintOutcome::Dropped;

    auto& tileInfo { iterator->value };
    if (tileInfo.paintingGeneration == request.generation)
        tileInfo.paintingGeneration = std::nullopt;

    IntRect tileRect { rectForTileIndex(request.tileIndex) };
    if (tileRect != request.tileRect || m_scale != request.tilingScale || m_deviceScaleFactor != request.deviceScaleFactor)
        return TilePaintOutcome::Dropped;
    if (protect(tileInfo.layer)->superlayer() != m_containerLayer.ptr())
        return TilePaintOutcome::Dropped;
    if (auto paintedGeneration = tileInfo.paintedGeneration(); paintedGeneration && *paintedGeneration >= request.generation)
        return TilePaintOutcome::Dropped;

    tileInfo.readyContents = WTF::move(result.surface);
    tileInfo.readyGeneration = request.generation;
    return tileRectIntersectsVisibleRect(tileRect) ? TilePaintOutcome::ReadyAndVisible : TilePaintOutcome::Ready;
}

void TileGrid::didNotPaintTile(const TilePaintRequest& request)
{
    auto iterator { m_tiles.find(request.tileIndex) };
    if (iterator == m_tiles.end())
        return;

    auto& tileInfo { iterator->value };
    tileInfo.paintingGeneration = std::nullopt;
    tileInfo.readyContents = nullptr;
    tileInfo.readyGeneration = request.generation;
}

void TileGrid::swapTileContents()
{
    for (auto& tileInfo : m_tiles.values()) {
        if (!tileInfo.readyGeneration)
            continue;
        tileInfo.contents = std::exchange(tileInfo.readyContents, nullptr);
        tileInfo.shownGeneration = std::exchange(tileInfo.readyGeneration, std::nullopt);
        updateTileContents(tileInfo);
    }
}

bool TileGrid::hasVisibleTilesWaitingForPaint() const
{
    for (auto& [tileIndex, tileInfo] : m_tiles) {
        if (!tileInfo.isWaitingForPaint() || protect(tileInfo.layer)->superlayer() != m_containerLayer.ptr())
            continue;
        if (tileRectIntersectsVisibleRect(rectForTileIndex(tileIndex)))
            return true;
    }
    return false;
}

bool TileGrid::hasPaintedContents() const
{
    return std::ranges::any_of(m_tiles.values(), [](auto& tileInfo) {
        return tileInfo.contents || tileInfo.readyContents;
    });
}

void TileGrid::addTilePaintingStatistics(TilePaintingStatistics& statistics, IsInLayerTree isInLayerTree) const
{
    for (auto& [tileIndex, tileInfo] : m_tiles) {
        if (tileNeedsPaint(tileInfo, rectForTileIndex(tileIndex)))
            ++statistics.tilesWaitingForPaint;
        if (tileInfo.readyGeneration)
            ++statistics.tilesReadyToShow;
        if (isInLayerTree == IsInLayerTree::No)
            continue;
        if (protect(tileInfo.layer)->superlayer())
            ++statistics.tileLayerCount;
        if (tileInfo.contents) {
            ++statistics.tilesWithContents;
            statistics.contentsBytes += tileInfo.contents->totalBytes();
        }
    }
}

bool TileGrid::platformCALayerDelegatesDisplay(PlatformCALayer*) const
{
    return m_controller->paintsTilesOffMainThread();
}

IntRect TileGrid::extent() const
{
    TileIndex topLeft;
    TileIndex bottomRight;
    if (getTileIndexRangeForRect(m_primaryTileCoverageRect, topLeft, bottomRight)) {
        // Return index of top, left tile and the number of tiles across and down.
        return IntRect(topLeft.x(), topLeft.y(), bottomRight.x() - topLeft.x() + 1, bottomRight.y() - topLeft.y() + 1);
    }

    return IntRect();
}

double TileGrid::retainedTileBackingStoreMemory() const
{
    double totalBytes = 0;
    if (m_controller->paintsTilesOffMainThread()) {
        for (auto& tileInfo : m_tiles.values()) {
            if (tileInfo.contents)
                totalBytes += tileInfo.contents->totalBytes();
            if (tileInfo.readyContents)
                totalBytes += tileInfo.readyContents->totalBytes();
        }
        return totalBytes;
    }

    for (auto& tileInfo : m_tiles.values()) {
        RefPtr layer = tileInfo.layer;
        if (layer->superlayer()) {
            FloatRect bounds = layer->bounds();
            double contentsScale = layer->contentsScale();
            totalBytes += 4 * bounds.width() * contentsScale * bounds.height() * contentsScale;
        }
    }
    return totalBytes;
}

// Return the rect in layer coords, not tile coords.
IntRect TileGrid::tileCoverageRect() const
{
    IntRect coverageRectInLayerCoords(m_primaryTileCoverageRect);
    coverageRectInLayerCoords.scale(1 / m_scale);
    return coverageRectInLayerCoords;
}

void TileGrid::drawTileMapContents(CGContextRef context, CGRect layerBounds) const
{
    CGContextSetRGBFillColor(context, 0.3, 0.3, 0.3, 1);
    CGContextFillRect(context, layerBounds);

    CGFloat scaleFactor = layerBounds.size.width / m_controller->bounds().width();

    CGFloat contextScale = scaleFactor / m_scale;
    CGContextScaleCTM(context, contextScale, contextScale);
    
    for (auto& tileInfo : m_tiles.values()) {
        RefPtr tileLayer = tileInfo.layer.get();

        CGFloat red = 1;
        CGFloat green = 1;
        CGFloat blue = 1;
        CGFloat alpha = 1;
        if (tileInfo.hasStaleContent) {
            red = 0.25;
            green = 0.125;
            blue = 0;
        } else if (m_controller->shouldAggressivelyRetainTiles() && tileInfo.cohort != visibleTileCohort) {
            red = 0.8;
            green = 0.8;
            blue = 0.8;
        }

        TileCohort newestCohort = newestTileCohort();
        TileCohort oldestCohort = oldestTileCohort();

        if (!m_controller->shouldAggressivelyRetainTiles() && tileInfo.cohort != visibleTileCohort && newestCohort > oldestCohort)
            alpha = 1 - (static_cast<float>((newestCohort - tileInfo.cohort)) / (newestCohort - oldestCohort));

        CGContextSetRGBFillColor(context, red, green, blue, alpha);

        if (tileLayer->superlayer()) {
            CGContextSetLineWidth(context, 0.5 / contextScale);
            CGContextSetRGBStrokeColor(context, 0, 0, 0, 1);
        } else {
            CGContextSetLineWidth(context, 1 / contextScale);
            CGContextSetRGBStrokeColor(context, 0.2, 0.1, 0.9, 1);
        }

        CGRect frame = CGRectMake(tileLayer->position().x(), tileLayer->position().y(), tileLayer->bounds().size().width(), tileLayer->bounds().size().height());
        CGContextFillRect(context, frame);
        CGContextStrokeRect(context, frame);

        CGContextSetRGBFillColor(context, 0, 0, 0, 0.5);

        CGContextSaveGState(context);

        auto repaintCount = m_tileRepaintCounts.count(tileLayer);
        std::array<char8_t, lengthOfIntegerAsString(std::numeric_limits<decltype(repaintCount)>::max())> repaintCountCharacters;
        writeIntegerToBuffer(repaintCount, std::span<char8_t> { repaintCountCharacters });
        tileLayer->drawTextAtPoint(context, frame.origin.x + 64, frame.origin.y + 192, CGSizeMake(3, -3), 58, repaintCountCharacters);

        CGContextRestoreGState(context);
    }
}

PlatformLayerIdentifier TileGrid::platformCALayerIdentifier() const
{
    return m_controller->layerIdentifier();
}

void TileGrid::platformCALayerPaintContents(PlatformCALayer* platformCALayer, GraphicsContext& context, const FloatRect&, OptionSet<GraphicsLayerPaintBehavior> layerPaintBehavior)
{
    ASSERT(!m_controller->paintsTilesOffMainThread());
#if PLATFORM(IOS_FAMILY)
    if (pthread_main_np())
        WebThreadLock();
#endif

    if (!layerPaintBehavior.contains(GraphicsLayerPaintBehavior::ForceSynchronousImageDecode)) {
        if (!platformCALayerRepaintCount(platformCALayer))
            layerPaintBehavior.add(GraphicsLayerPaintBehavior::DefaultAsynchronousImageDecode);
    }

    {
        GraphicsContextStateSaver stateSaver(context);

        FloatPoint3D layerOrigin = platformCALayer->position();
        context.translate(-layerOrigin.x(), -layerOrigin.y());
        context.scale(m_scale);

        PlatformCALayer::RepaintRectList dirtyRects = PlatformCALayer::collectRectsToPaint(context, platformCALayer);
        PlatformCALayer::drawLayerContents(context, m_controller->rootLayer().ptr(), dirtyRects, layerPaintBehavior);
    }

    int repaintCount = platformCALayerIncrementRepaintCount(platformCALayer);
    if (m_controller->rootLayer()->owner()->platformCALayerShowRepaintCounter(0))
        PlatformCALayer::drawRepaintIndicator(context, platformCALayer, repaintCount, m_controller->tileDebugBorderColor());

    if (m_controller->scrollingPerformanceTestingEnabled()) {
        FloatRect visiblePart(platformCALayer->position().x(), platformCALayer->position().y(), platformCALayer->bounds().size().width(), platformCALayer->bounds().size().height());
        visiblePart.intersect(m_controller->visibleRect());

        if (repaintCount == 1 && !visiblePart.isEmpty())
            m_controller->logFilledVisibleFreshTile(blankPixelCount());
    }
}

float TileGrid::platformCALayerDeviceScaleFactor() const
{
    if (auto* layerOwner = m_controller->rootLayer()->owner())
        return layerOwner->platformCALayerDeviceScaleFactor();
    return 1.0f;
}

bool TileGrid::platformCALayerShowDebugBorders() const
{
    if (auto* layerOwner = m_controller->rootLayer()->owner())
        return layerOwner->platformCALayerShowDebugBorders();
    return false;
}

bool TileGrid::platformCALayerShowRepaintCounter(PlatformCALayer*) const
{
    if (auto* layerOwner = m_controller->rootLayer()->owner())
        return layerOwner->platformCALayerShowRepaintCounter(nullptr);
    return false;
}

bool TileGrid::isUsingDisplayListDrawing(PlatformCALayer*) const
{
    if (auto* layerOwner = m_controller->rootLayer()->owner())
        return layerOwner->isUsingDisplayListDrawing(nullptr);
    return false;
}

OptionSet<ContentsFormat> TileGrid::screenContentsFormats() const
{
    if (auto* layerOwner = m_controller->rootLayer()->owner())
        return layerOwner->screenContentsFormats();
    return { };
}

#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
std::optional<DynamicContentScalingDisplayList> TileGrid::platformCALayerDynamicContentScalingDisplayList(const PlatformCALayer* layer) const
{
    for (auto& [tileIndex, tileInfo] : m_tiles) {
        if (tileInfo.layer == layer)
            return m_controller->dynamicContentScalingDisplayListForTile(*this, tileIndex);
    }
    return std::nullopt;
}
#endif

bool TileGrid::platformCALayerContentsOpaque() const
{
    return m_controller->tilesAreOpaque();
}

int TileGrid::platformCALayerRepaintCount(PlatformCALayer* platformCALayer) const
{
    return m_tileRepaintCounts.count(platformCALayer);
}

int TileGrid::platformCALayerIncrementRepaintCount(PlatformCALayer* platformCALayer)
{
    return m_tileRepaintCounts.add(platformCALayer).iterator->value;
}

#if PLATFORM(IOS_FAMILY)
void TileGrid::removeUnparentedTilesNow()
{
    while (!m_cohortList.isEmpty())
        removeTilesInCohort(m_cohortList.takeFirst().cohort);
}
#endif

} // namespace WebCore

#endif
