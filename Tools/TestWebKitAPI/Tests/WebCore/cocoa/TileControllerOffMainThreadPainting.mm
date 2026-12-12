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

#import "config.h"

#if USE(CA)

#import "Helpers/Test.h"
#import "Helpers/Utilities.h"
#import <IOSurface/IOSurfaceRef.h>
#import <QuartzCore/QuartzCore.h>
#import <WebCore/Color.h>
#import <WebCore/GraphicsContext.h>
#import <WebCore/GraphicsLayer.h>
#import <WebCore/GraphicsLayerClient.h>
#import <WebCore/TiledBacking.h>
#import <wtf/Borrow.h>
#import <wtf/Condition.h>
#import <wtf/Lock.h>
#import <wtf/ThreadSafeRefCounted.h>
#import <wtf/ThreadSafeWeakPtr.h>

namespace TestWebKitAPI {
using namespace WebCore;

struct TilePaintRecord : ThreadSafeRefCounted<TilePaintRecord> {
    void waitWhileBlocked()
    {
        Locker locker { lock };
        while (shouldBlockPaints)
            condition.wait(lock);
    }

    void setShouldBlockPaints(bool value)
    {
        Locker locker { lock };
        shouldBlockPaints = value;
        condition.notifyAll();
    }

    std::atomic<unsigned> paintCount { 0 };
    std::atomic<unsigned> mainThreadPaintCount { 0 };
    Lock lock;
    Condition condition;
    bool shouldBlockPaints { false };
};

class OffMainThreadTiledBackingClient final : public TiledBackingClient, public ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr<OffMainThreadTiledBackingClient> {
public:
    static Ref<OffMainThreadTiledBackingClient> create(TilePaintRecord& record) { return adoptRef(*new OffMainThreadTiledBackingClient(record)); }

    WTF_ABSTRACT_THREAD_SAFE_REF_COUNTED_AND_CAN_MAKE_WEAK_PTR_IMPL;

    std::optional<FloatRect> paintedRect;

private:
    explicit OffMainThreadTiledBackingClient(TilePaintRecord& record)
        : m_record(record)
    {
    }

    TilePainter createTilePainter(TiledBacking&, const FloatRect& tileRect) final
    {
        if (paintedRect && !tileRect.intersects(*paintedRect))
            return { };
        return [record = m_record.copyRef(), tileRect](GraphicsContext& context) {
            record->waitWhileBlocked();
            if (isMainThread())
                ++record->mainThreadPaintCount;
            ++record->paintCount;
            context.fillRect(tileRect, Color::red);
        };
    }

    void willRepaintTile(TiledBacking&, TileGridIdentifier, TileIndex, const FloatRect&, const FloatRect&) final { }
    void willRemoveTile(TiledBacking&, TileGridIdentifier, TileIndex) final { }
    void willRepaintAllTiles(TiledBacking&, TileGridIdentifier) final { }
    void willRevalidateTiles(TiledBacking&, TileGridIdentifier, TileRevalidationType) final { }
    void didRevalidateTiles(TiledBacking&, TileGridIdentifier, TileRevalidationType, const HashSet<TileIndex>&) final { }
    void didAddGrid(TiledBacking&, TileGridIdentifier) final { }
    void willRemoveGrid(TiledBacking&, TileGridIdentifier) final { }
    void coverageRectDidChange(TiledBacking&, const FloatRect&) final { }
    void willRepaintTilesAfterScaleFactorChange(TiledBacking&, TileGridIdentifier) final { }
    void didRepaintTilesAfterScaleFactorChange(TiledBacking&, TileGridIdentifier) final { }
#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
    std::optional<DynamicContentScalingDisplayList> dynamicContentScalingDisplayListForTile(TiledBacking&, TileGridIdentifier, TileIndex) final { return std::nullopt; }
#endif

    const Ref<TilePaintRecord> m_record;
};

class OffMainThreadLayerClient final : public GraphicsLayerClient {
public:
    void paintContents(const GraphicsLayer&, GraphicsContext&, const FloatRect&, OptionSet<GraphicsLayerPaintBehavior>) final { ++paintContentsCount; }
    float deviceScaleFactor() const final { return 2; }
    std::optional<float> customContentsScale(const GraphicsLayer&) const final { return 2 * pageScale; }
    bool shouldTemporarilyRetainTileCohorts(const GraphicsLayer*) const final { return false; }

    Ref<TilePaintRecord> record { adoptRef(*new TilePaintRecord) };
    Ref<OffMainThreadTiledBackingClient> tiledBackingClient { OffMainThreadTiledBackingClient::create(record) };
    unsigned paintContentsCount { 0 };
    float pageScale { 1 };
};

static constexpr FloatRect layerRect { 0, 0, 2048, 2048 };

static void flush(GraphicsLayer& layer)
{
    [CATransaction begin];
    layer.flushCompositingState(layerRect);
    [CATransaction commit];
}

static Ref<GraphicsLayer> makeLayer(OffMainThreadLayerClient& client)
{
    Ref layer { GraphicsLayer::create(nullptr, client, GraphicsLayer::Type::TiledBacking) };
    layer->setDrawsContent(true);
    layer->setAllowsBackingStoreDetaching(false);
    layer->setSize(layerRect.size());
    layer->setIsInWindow(true);
    CheckedPtr tiledBacking { layer->tiledBacking() };
    tiledBacking->setClient(client.tiledBackingClient.ptr());
    tiledBacking->setPaintsTilesOffMainThread(true);
    tiledBacking->setTileSizeUpdateDelayDisabledForTesting(true);
    flush(layer);
    return layer;
}

static void addTileLayers(CALayer *layer, NSMutableArray<CALayer *> *tiles)
{
    for (CALayer *sublayer in layer.sublayers) {
        if ([sublayer.name hasPrefix:@"tile at "])
            [tiles addObject:sublayer];
        else
            addTileLayers(sublayer, tiles);
    }
}

static RetainPtr<NSArray<CALayer *>> tileLayers(GraphicsLayer& layer)
{
    RetainPtr tiles { adoptNS([[NSMutableArray alloc] init]) };
    addTileLayers(protect(layer.platformLayer()), tiles);
    return tiles;
}

static bool hasPaintedContents(CALayer *tile)
{
    return !!tile.contents;
}

static bool everyTileIsPainted(GraphicsLayer& layer)
{
    auto tiles { tileLayers(layer) };
    if (![tiles count])
        return false;
    for (CALayer *tile in tiles.get()) {
        if (!hasPaintedContents(tile))
            return false;
    }
    return true;
}

static bool waitForIdleTiles(GraphicsLayer& layer)
{
    return Util::waitFor([layer = Ref { layer }] {
        flush(layer);
        auto statistics { protect(layer->tiledBacking())->tilePaintingStatisticsForTesting() };
        return !statistics.paintsInFlight && !statistics.tilesWaitingForPaint && !statistics.tilesReadyToShow && !statistics.hasPendingGridSwap;
    });
}

TEST(TileController, PaintsTilesOffMainThread)
{
    OffMainThreadLayerClient client;
    Ref layer { makeLayer(client) };

    EXPECT_TRUE(waitForIdleTiles(layer));
    EXPECT_TRUE(everyTileIsPainted(layer));
    EXPECT_EQ(client.record->paintCount, 16u);
    EXPECT_EQ(client.record->mainThreadPaintCount, 0u);
    EXPECT_EQ(client.paintContentsCount, 0u);

    auto tiles { tileLayers(layer) };
    for (CALayer *tile in tiles.get()) {
        RetainPtr surface { (__bridge IOSurfaceRef)tile.contents };
        EXPECT_EQ(IOSurfaceGetWidth(surface), 1024u);
        EXPECT_EQ(IOSurfaceGetHeight(surface), 1024u);
        EXPECT_FALSE([tile needsDisplay]);
    }
    EXPECT_EQ(protect(layer->tiledBacking())->tilePaintingStatisticsForTesting().tilesWithContents, 16u);
}

TEST(TileController, KeepsContentsUntilRepaintIsShown)
{
    OffMainThreadLayerClient client;
    Ref layer { makeLayer(client) };
    EXPECT_TRUE(waitForIdleTiles(layer));

    RetainPtr<CALayer> tile;
    auto tiles { tileLayers(layer) };
    for (CALayer *candidate in tiles.get()) {
        if ([candidate.name isEqualToString:@"tile at 0,0"])
            tile = candidate;
    }
    ASSERT_TRUE(tile);
    RetainPtr<id> oldContents { [tile contents] };

    client.record->setShouldBlockPaints(true);
    layer->setNeedsDisplayInRect({ 10, 10, 20, 20 });
    unsigned paintCount { client.record->paintCount };
    EXPECT_TRUE(Util::waitFor([layer] {
        flush(layer);
        return protect(layer->tiledBacking())->tilePaintingStatisticsForTesting().paintsInFlight == 1;
    }));
    flush(layer);
    EXPECT_EQ([tile contents], oldContents.get());

    client.record->setShouldBlockPaints(false);
    EXPECT_TRUE(waitForIdleTiles(layer));
    EXPECT_NE([tile contents], oldContents.get());
    EXPECT_TRUE(hasPaintedContents(tile));
    EXPECT_EQ(client.record->paintCount, paintCount + 1);
}

TEST(TileController, EmptyPaintersLeaveTilesWithoutContents)
{
    OffMainThreadLayerClient client;
    // Crosses the edge between the first two tiles. The tiles are 512 points wide.
    client.tiledBackingClient->paintedRect = FloatRect { 500, 10, 24, 20 };
    Ref layer { makeLayer(client) };

    // The tiles with an empty painter take none of the paints, so no tile waits once the two paints are done.
    CheckedPtr tiledBacking { layer->tiledBacking() };
    EXPECT_TRUE(Util::waitFor([&client, tiledBacking] {
        return client.record->paintCount == 2 && !tiledBacking->tilePaintingStatisticsForTesting().paintsInFlight;
    }));
    EXPECT_EQ(tiledBacking->tilePaintingStatisticsForTesting().tilesWaitingForPaint, 0u);

    EXPECT_TRUE(waitForIdleTiles(layer));
    EXPECT_EQ(client.record->paintCount, 2u);
    auto tiles { tileLayers(layer) };
    EXPECT_GT([tiles count], 2u);
    unsigned paintedTileCount { 0 };
    for (CALayer *tile in tiles.get()) {
        if (hasPaintedContents(tile)) {
            ++paintedTileCount;
            continue;
        }
        EXPECT_FALSE(tile.contents);
    }
    EXPECT_EQ(paintedTileCount, 2u);
}

TEST(TileController, ScaleChangeSwapsGridsInOneFlush)
{
    OffMainThreadLayerClient client;
    Ref layer { makeLayer(client) };
    EXPECT_TRUE(waitForIdleTiles(layer));
    RetainPtr platformLayer { layer->platformLayer() };
    RetainPtr oldContainers { adoptNS([[NSArray alloc] initWithArray:[platformLayer sublayers]]) };

    CheckedPtr tiledBacking { layer->tiledBacking() };
    client.record->setShouldBlockPaints(true);
    client.pageScale = 0.5;
    layer->noteDeviceOrPageScaleFactorChangedIncludingDescendants();
    flush(layer);
    EXPECT_TRUE([[platformLayer sublayers] isEqualToArray:oldContainers]);
    EXPECT_TRUE(tiledBacking->tilePaintingStatisticsForTesting().hasPendingGridSwap);

    static constexpr unsigned maximumPaintsInFlight { 2 };
    EXPECT_TRUE(Util::waitFor([layer, tiledBacking] {
        flush(layer);
        return tiledBacking->tilePaintingStatisticsForTesting().paintsInFlight == maximumPaintsInFlight;
    }));
    flush(layer);
    EXPECT_TRUE([[platformLayer sublayers] isEqualToArray:oldContainers]);

    client.record->setShouldBlockPaints(false);
    bool didShowUnpaintedTile { false };
    EXPECT_TRUE(Util::waitFor([&didShowUnpaintedTile, layer, tiledBacking, platformLayer, oldContainers] {
        flush(layer);
        if (![[platformLayer sublayers] isEqualToArray:oldContainers] && !everyTileIsPainted(layer))
            didShowUnpaintedTile = true;
        return !tiledBacking->tilePaintingStatisticsForTesting().hasPendingGridSwap;
    }));
    EXPECT_FALSE(didShowUnpaintedTile);
    EXPECT_FALSE([[platformLayer sublayers] isEqualToArray:oldContainers]);
    EXPECT_TRUE(everyTileIsPainted(layer));
    EXPECT_EQ([tileLayers(layer) count], 4u);
}

TEST(TileController, UnparentedContentsAreVolatile)
{
    OffMainThreadLayerClient client;
    Ref layer { makeLayer(client) };
    EXPECT_TRUE(waitForIdleTiles(layer));

    Vector<RetainPtr<IOSurfaceRef>> surfaces;
    auto tiles { tileLayers(layer) };
    for (CALayer *tile in tiles.get())
        surfaces.append((__bridge IOSurfaceRef)tile.contents);
    ASSERT_EQ(surfaces.size(), 16u);

    layer->setIsInWindow(false);
    EXPECT_TRUE(Util::waitFor([&surfaces] {
        return std::ranges::all_of(surfaces, [](auto& surface) {
            uint32_t state { kIOSurfacePurgeableNonVolatile };
            IOSurfaceSetPurgeable(surface, kIOSurfacePurgeableKeepCurrent, &state);
            return state != kIOSurfacePurgeableNonVolatile;
        });
    }));

    for (auto& surface : borrow(surfaces))
        IOSurfaceSetPurgeable(surface, kIOSurfacePurgeableEmpty, nullptr);
    unsigned paintCount { client.record->paintCount };
    layer->setIsInWindow(true);
    EXPECT_TRUE(waitForIdleTiles(layer));
    EXPECT_EQ(client.record->paintCount, paintCount + 16);
    EXPECT_TRUE(everyTileIsPainted(layer));
}

} // namespace TestWebKitAPI

#endif // USE(CA)
