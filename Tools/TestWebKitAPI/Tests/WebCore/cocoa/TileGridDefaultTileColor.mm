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
#import <QuartzCore/QuartzCore.h>
#import <WebCore/Color.h>
#import <WebCore/GraphicsContext.h>
#import <WebCore/GraphicsLayer.h>
#import <WebCore/GraphicsLayerClient.h>
#import <WebCore/TiledBacking.h>
#import <wtf/Condition.h>
#import <wtf/Lock.h>
#import <wtf/ThreadSafeRefCounted.h>
#import <wtf/ThreadSafeWeakPtr.h>

namespace TestWebKitAPI {
using namespace WebCore;

struct HeldTilePaints : ThreadSafeRefCounted<HeldTilePaints> {
    void waitWhileHeld()
    {
        Locker locker { lock };
        while (isHeld)
            condition.wait(lock);
    }

    void setIsHeld(bool value)
    {
        Locker locker { lock };
        isHeld = value;
        condition.notifyAll();
    }

    Lock lock;
    Condition condition;
    bool isHeld { false };
};

class DefaultTileColorTiledBackingClient final : public TiledBackingClient, public ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr<DefaultTileColorTiledBackingClient> {
public:
    static Ref<DefaultTileColorTiledBackingClient> create() { return adoptRef(*new DefaultTileColorTiledBackingClient); }

    WTF_ABSTRACT_THREAD_SAFE_REF_COUNTED_AND_CAN_MAKE_WEAK_PTR_IMPL;

    const Ref<HeldTilePaints> heldTilePaints { adoptRef(*new HeldTilePaints) };
    std::optional<FloatRect> paintedRect;

private:
    DefaultTileColorTiledBackingClient() = default;

    TilePainter createTilePainter(TiledBacking&, const FloatRect& tileRect) final
    {
        if (paintedRect && !tileRect.intersects(*paintedRect))
            return { };
        return [heldTilePaints = heldTilePaints.copyRef(), tileRect](GraphicsContext& context) {
            heldTilePaints->waitWhileHeld();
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
};

class DefaultTileColorLayerClient final : public GraphicsLayerClient {
public:
    float deviceScaleFactor() const final { return 2; }
    bool shouldTemporarilyRetainTileCohorts(const GraphicsLayer*) const final { return false; }

    const Ref<DefaultTileColorTiledBackingClient> tiledBackingClient { DefaultTileColorTiledBackingClient::create() };
};

static constexpr FloatRect layerRect { 0, 0, 2048, 2048 };
static constexpr SRGBA<uint8_t> defaultTileColor { 26, 26, 26, 64 };

static void flush(GraphicsLayer& layer)
{
    [CATransaction begin];
    layer.flushCompositingState(layerRect);
    [CATransaction commit];
}

static Ref<GraphicsLayer> makeLayer(DefaultTileColorLayerClient& client)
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
    tiledBacking->setDefaultTileColor(Color { defaultTileColor });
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

static bool showsDefaultTileColor(CALayer *tile)
{
    return !tile.contents && tile.backgroundColor && CGColorEqualToColor(tile.backgroundColor, cachedCGColor(Color { defaultTileColor }));
}

static bool showsBackgroundColor(CALayer *tile)
{
    return tile.backgroundColor && CGColorGetAlpha(tile.backgroundColor);
}

static bool waitForIdleTiles(GraphicsLayer& layer)
{
    return Util::waitFor([layer = Ref { layer }] {
        flush(layer);
        auto statistics { protect(layer->tiledBacking())->tilePaintingStatisticsForTesting() };
        return !statistics.paintsInFlight && !statistics.tilesWaitingForPaint && !statistics.tilesReadyToShow && !statistics.hasPendingGridSwap;
    });
}

TEST(TileGrid, NewTilesShowDefaultTileColor)
{
    DefaultTileColorLayerClient client;
    client.tiledBackingClient->heldTilePaints->setIsHeld(true);
    Ref layer { makeLayer(client) };

    auto tiles { tileLayers(layer) };
    EXPECT_GT([tiles count], 0u);
    for (CALayer *tile in tiles.get())
        EXPECT_TRUE(showsDefaultTileColor(tile));

    client.tiledBackingClient->heldTilePaints->setIsHeld(false);
    EXPECT_TRUE(waitForIdleTiles(layer));
}

TEST(TileGrid, PaintedTilesDoNotShowDefaultTileColor)
{
    DefaultTileColorLayerClient client;
    Ref layer { makeLayer(client) };

    EXPECT_TRUE(waitForIdleTiles(layer));
    auto tiles { tileLayers(layer) };
    EXPECT_GT([tiles count], 0u);
    for (CALayer *tile in tiles.get()) {
        EXPECT_TRUE(hasPaintedContents(tile));
        EXPECT_FALSE(showsBackgroundColor(tile));
    }
}

TEST(TileGrid, TilesThatBecomeEmptyShowDefaultTileColor)
{
    DefaultTileColorLayerClient client;
    Ref layer { makeLayer(client) };
    EXPECT_TRUE(waitForIdleTiles(layer));

    client.tiledBackingClient->paintedRect = FloatRect { 10, 10, 20, 20 };
    layer->setNeedsDisplay();
    EXPECT_TRUE(waitForIdleTiles(layer));

    auto tiles { tileLayers(layer) };
    EXPECT_GT([tiles count], 1u);
    for (CALayer *tile in tiles.get()) {
        if ([tile.name isEqualToString:@"tile at 0,0"]) {
            EXPECT_TRUE(hasPaintedContents(tile));
            EXPECT_FALSE(showsBackgroundColor(tile));
            continue;
        }
        EXPECT_TRUE(showsDefaultTileColor(tile));
    }
}

} // namespace TestWebKitAPI

#endif // USE(CA)
