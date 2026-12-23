/*
 * Copyright (C) 2010-2012 Nokia Corporation and/or its subsidiary(-ies)
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#pragma once

#if USE(COORDINATED_GRAPHICS)
#include "FloatPoint.h"
#include "IntPoint.h"
#include "IntPointHash.h"
#include "IntRect.h"
#include "LayoutUnit.h"
#include <wtf/Assertions.h>
#include <wtf/HashMap.h>
#include <wtf/Lock.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/ThreadSafeRefCounted.h>

namespace WebCore {
class CoordinatedAnimatedBackingStoreClient;
class CoordinatedPlatformLayer;
class CoordinatedTileBuffer;
class GraphicsLayer;

class CoordinatedBackingStoreProxy final : public ThreadSafeRefCounted<CoordinatedBackingStoreProxy> {
    WTF_MAKE_TZONE_ALLOCATED(CoordinatedBackingStoreProxy);
public:
    static Ref<CoordinatedBackingStoreProxy> create();
    ~CoordinatedBackingStoreProxy();

    static constexpr int s_defaultCPUTileSize = 256;

    void setAffectedByTransformAnimation(bool);
    CoordinatedAnimatedBackingStoreClient* animatedBackingStoreClient() const { return m_animatedBackingStoreClient.get(); }

    void invalidate(CoordinatedPlatformLayer&, std::optional<uint64_t> renderingUpdateID = std::nullopt);

    class Update {
        WTF_MAKE_NONCOPYABLE(Update);
    public:
        struct TileUpdate {
            uint32_t tileID { 0 };
            IntRect tileRect;
            IntRect dirtyRect;
#if USE(SKIA)
            Vector<IntRect, 1> damageRects;
#endif
            Ref<CoordinatedTileBuffer> buffer;
        };

#if USE(TEXTURE_MAPPER)
        Update() = default;
#else
        Update(Vector<uint32_t>&&, Vector<TileUpdate>&&, Vector<uint32_t>&&, HashMap<uint32_t, bool>&&);
#endif
        Update(Update&&) = default;
        Update& operator=(Update&&) = default;
        ~Update();

        Vector<uint32_t>& tilesToCreate() LIFETIME_BOUND { return m_tilesToCreate; }
        Vector<TileUpdate>& tilesToUpdate() LIFETIME_BOUND { return m_tilesToUpdate; }
        Vector<uint32_t>& tilesToRemove() LIFETIME_BOUND { return m_tilesToRemove; }
        HashMap<uint32_t, bool>& tilesToUpdateVisibility() LIFETIME_BOUND { return m_tilesToUpdateVisibility; }

#if USE(TEXTURE_MAPPER)
        void appendUpdate(Vector<uint32_t>&&, Vector<TileUpdate>&&, Vector<uint32_t>&&, HashMap<uint32_t, bool>&&);
        void waitUntilPaintingFinished();
        bool isEmpty() const { return m_tilesToCreate.isEmpty() && m_tilesToUpdate.isEmpty() && m_tilesToRemove.isEmpty() && m_tilesToUpdateVisibility.isEmpty(); }
#else
        void merge(Update&&);
#endif

    private:
        Vector<uint32_t> m_tilesToCreate;
        Vector<TileUpdate> m_tilesToUpdate;
        Vector<uint32_t> m_tilesToRemove;
        HashMap<uint32_t, bool> m_tilesToUpdateVisibility;
    };

    static IntSize scaledContentsSize(const FloatSize& unscaledSize, float contentsScale)
    {
        // Ignore anything smaller than the layout precision, so that floating-point noise is not rounded up to an extra pixel.
        static constexpr float tolerance = 1.0f / kFixedPointDenominator;
        return expandedIntSize(unscaledSize.scaled(contentsScale) - FloatSize { tolerance, tolerance });
    }

#if USE(TEXTURE_MAPPER)
    enum class UpdateResult : uint8_t {
        BuffersChanged = 1 << 0,
        TilesChanged = 1 << 1,
        TilesPending = 1 << 2
    };
    OptionSet<UpdateResult> updateIfNeeded(const IntRect& unscaledVisibleRect, const FloatSize& unscaledSize, const FloatRect& unscaledViewportRect, float contentsScale, bool contentsOpaque, bool shouldCreateAndDestroyTiles, const Vector<IntRect, 1>&, CoordinatedPlatformLayer&);
    Update takePendingUpdate();
#else
    std::optional<Update> updateIfNeeded(const IntRect& unscaledVisibleRect, const IntRect& unscaledCoverageRect, const FloatSize& unscaledSize, const FloatRect& unscaledViewportRect, float contentsScale, bool contentsOpaque, const IntSize& scrollDirection, bool shouldCreateAndDestroyTiles, const Vector<IntRect, 1>&, CoordinatedPlatformLayer&);
#endif

    void waitUntilPaintingFinished();

private:
    struct Tile {
        Tile() = default;
        Tile(uint32_t id, IntRect&&);
        Tile(const Tile&) = delete;
        Tile& operator=(const Tile&) = delete;
        Tile(Tile&&) = default;
        Tile& operator=(Tile&&) = default;
        ~Tile();

        void resize(const IntSize& size)
        {
            rect.setSize(size);
            markDirty();
        }

        void addDirtyRect(const IntRect& dirty)
        {
            auto tileDirtyRect = intersection(dirty, rect);
            ASSERT(!tileDirtyRect.isEmpty());
            dirtyRect.unite(tileDirtyRect);
#if USE(SKIA)
            damageRects.append(tileDirtyRect);
#endif
        }

        void markDirty()
        {
            dirtyRect = rect;
#if USE(SKIA)
            damageRects = { dirtyRect };
#endif
        }

        bool isDirty() const
        {
            return !dirtyRect.isEmpty();
        }

        void markClean()
        {
            dirtyRect = { };
#if USE(SKIA)
            damageRects.clear();
#endif
        }

#if USE(SKIA)
        void setPriority(unsigned newDistance, bool newIsInScrollDirection)
        {
            if (distance == newDistance && isInScrollDirection == newIsInScrollDirection)
                return;

            distance = newDistance;
            isInScrollDirection = newIsInScrollDirection;
            priorityChanged = true;
        }

        void cancelActiveBuffers(CoordinatedPlatformLayer&, std::optional<uint64_t> renderingUpdateID);
#endif

        uint32_t id { 0 };
        IntRect rect;
        IntRect dirtyRect;
#if USE(SKIA)
        Vector<IntRect, 1> damageRects;
        unsigned distance { std::numeric_limits<unsigned>::max() };
        bool isInScrollDirection { false };
        bool isVisible { false };
        bool priorityChanged { false };
        Vector<Ref<CoordinatedTileBuffer>, 1> activeBuffers;
#endif
    };

    CoordinatedBackingStoreProxy() = default;

    void invalidateRegion(const Vector<IntRect, 1>&);
#if USE(TEXTURE_MAPPER)
    void createOrDestroyTiles(CoordinatedPlatformLayer&, const IntRect& unscaledVisibleRect, const IntRect& unscaledContentsRect, const IntSize& unscaledViewportSize, float contentsScale, int maxTextureSize, Vector<uint32_t>& tilesToCreate, Vector<uint32_t>& tilesToRemove);
    std::pair<IntRect, IntRect> computeCoverAndKeepRect() const;
    void adjustForContentsRect(IntRect&) const;
#else
    void createOrDestroyTiles(CoordinatedPlatformLayer&, const IntRect& unscaledVisibleRect, const IntRect& unscaledCoverageRect, const FloatSize& unscaledSize, const IntSize& unscaledViewportSize, float contentsScale, const IntSize& scrollDirection, int maxTextureSize, Vector<uint32_t>& tilesToCreate, Vector<uint32_t>& tilesToRemove);
#endif
    IntSize computeTileSize(const IntSize& viewportSize, int maxTextureSize) const;

    IntRect mapToContents(const IntRect&) const;
    IntRect mapFromContents(const IntRect&) const;
    IntRect tileRectForPosition(const IntPoint&) const;
    IntPoint tilePositionForPoint(const IntPoint&) const;
    void forEachTilePositionInRect(const IntRect&, NOESCAPE const Function<void(IntPoint&&)>&);

    float m_contentsScale { 1 };
    IntSize m_tileSize;
#if USE(TEXTURE_MAPPER)
    float m_coverAreaMultiplier { 2 };
#else
    IntSize m_scrollDirection;
#endif
#if USE(CAIRO)
    bool m_pendingTileCreation { false };
#endif
    IntRect m_contentsRect;
    IntRect m_visibleRect;
    IntRect m_coverRect;
    IntRect m_keepRect;
    HashMap<IntPoint, Tile> m_tiles;
    RefPtr<CoordinatedAnimatedBackingStoreClient> m_animatedBackingStoreClient;
#if USE(TEXTURE_MAPPER)
    struct {
        Lock lock;
        Update pending WTF_GUARDED_BY_LOCK(lock);
    } m_update;
#endif
};

} // namespace WebCore

#endif // USE(COORDINATED_GRAPHICS)
