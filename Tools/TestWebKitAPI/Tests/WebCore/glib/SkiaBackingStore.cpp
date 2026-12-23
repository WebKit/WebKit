/*
 * Copyright (C) 2026 Igalia S.L.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above
 *    copyright notice, this list of conditions and the following
 *    disclaimer in the documentation and/or other materials provided
 *    with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"

#include "Helpers/Test.h"
#include <WebCore/BitmapTexture.h>
#include <WebCore/CoordinatedBackingStoreProxy.h>
#include <WebCore/CoordinatedTileBuffer.h>
#include <WebCore/Damage.h>
#include <WebCore/GLContext.h>
#include <WebCore/PlatformDisplay.h>
#include <WebCore/SkiaBackingStore.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
#include <skia/core/SkCanvas.h>
#include <skia/core/SkRegion.h>
#include <skia/core/SkSurface.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END

namespace TestWebKitAPI {
using namespace WebCore;

// A buffer whose pixels are allocated, so applying it gives the tile a texture, and with it an image.
static Ref<CoordinatedTileBuffer> createTileBufferWithContents(const IntSize& size)
{
    Ref buffer = CoordinatedUnacceleratedTileBuffer::create(size, CoordinatedTileBuffer::NoFlags, 0, CoordinatedTileBuffer::IsInScrollDirection::No, std::nullopt);
    EXPECT_EQ(buffer->beginPainting(), CoordinatedTileBuffer::BeginPaintingResult::Started);
    buffer->completePainting();
    return buffer;
}

// Creates one tile for each of tileRects, given in tile (scaled) coordinates, and applies a painted
// update only to the tiles whose index is in paintedTiles. The others exist but have no image yet.
static void createTiles(SkiaBackingStore& backingStore, const FloatSize& size, float scale, const Vector<IntRect>& tileRects, const Vector<size_t>& paintedTiles)
{
    Vector<uint32_t> tilesToCreate;
    for (size_t i = 0; i < tileRects.size(); ++i)
        tilesToCreate.append(i + 1);
    backingStore.update(size, scale, CoordinatedBackingStoreProxy::Update(WTF::move(tilesToCreate), { }, { }, { }));

    Vector<CoordinatedBackingStoreProxy::Update::TileUpdate> tilesToUpdate;
    for (auto index : paintedTiles) {
        const auto& tileRect = tileRects[index];
        tilesToUpdate.append({ static_cast<uint32_t>(index + 1), tileRect, IntRect({ }, tileRect.size()), { tileRect }, createTileBufferWithContents(tileRect.size()) });
    }
    backingStore.update(size, scale, CoordinatedBackingStoreProxy::Update({ }, WTF::move(tilesToUpdate), { }, { }));

    std::optional<Damage> damage;
    backingStore.processPendingTileUpdates(SkiaBackingStore::ProcessHiddenTiles::Yes, damage);
}

class SkiaBackingStoreTest : public testing::Test {
public:
    void SetUp() override
    {
        auto* glContext = PlatformDisplay::sharedDisplay().skiaGLContext();
        ASSERT_NE(glContext, nullptr);
        m_scopedGLContextCurrent.emplace(*glContext);

        m_surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(800, 600));
        ASSERT_TRUE(m_surface);
    }

    void TearDown() override
    {
        // Tile textures are released with the backing store, so it goes before the context is released.
        m_backingStore = nullptr;
        m_scopedGLContextCurrent = std::nullopt;
    }

protected:
    SkCanvas& canvas() { return *m_surface->getCanvas(); }
    SkiaBackingStore& backingStore() { return *m_backingStore; }

private:
    std::optional<GLContext::ScopedGLContextCurrent> m_scopedGLContextCurrent;
    sk_sp<SkSurface> m_surface;
    std::unique_ptr<SkiaBackingStore> m_backingStore { makeUnique<SkiaBackingStore>() };
};

TEST_F(SkiaBackingStoreTest, UncoveredAreaIsEmptyWhenAllVisibleTilesArePainted)
{
    createTiles(backingStore(), { 400, 600 }, 1, { { 0, 0, 400, 300 }, { 0, 300, 400, 300 } }, { 0, 1 });

    EXPECT_TRUE(backingStore().uncoveredArea(canvas(), SkMatrix::I()).isEmpty());
}

TEST_F(SkiaBackingStoreTest, UncoveredAreaIsTheVisibleTileWithoutImage)
{
    createTiles(backingStore(), { 400, 600 }, 1, { { 0, 0, 400, 300 }, { 0, 300, 400, 300 } }, { 0 });

    auto uncovered = backingStore().uncoveredArea(canvas(), SkMatrix::I());
    EXPECT_TRUE(uncovered.isRect());
    EXPECT_EQ(uncovered.getBounds(), SkIRect::MakeXYWH(0, 300, 400, 300));
}

// Only the visible part counts: a missing pre-rendered tile outside the clip leaves no uncovered area.
TEST_F(SkiaBackingStoreTest, UncoveredAreaIgnoresTilesOutsideTheClip)
{
    createTiles(backingStore(), { 400, 1800 }, 1, { { 0, 0, 400, 600 }, { 0, 600, 400, 600 }, { 0, 1200, 400, 600 } }, { 0, 1 });

    EXPECT_TRUE(backingStore().uncoveredArea(canvas(), SkMatrix::I()).isEmpty());
}

// A clip that only touches the layer edge, like a repaint of a scrollbar next to the layer, grows into the
// layer by the outset. The painted tile under that strip has to be subtracted even though it is outside the
// clip itself.
TEST_F(SkiaBackingStoreTest, UncoveredAreaIsEmptyForAClipTouchingTheLayerEdge)
{
    createTiles(backingStore(), { 400, 600 }, 1, { { 0, 0, 400, 300 }, { 0, 300, 400, 300 } }, { 0, 1 });

    SkAutoCanvasRestore autoRestore(&canvas(), true);
    canvas().clipRect(SkRect::MakeXYWH(400, 0, 15, 600));
    EXPECT_TRUE(backingStore().uncoveredArea(canvas(), SkMatrix::I()).isEmpty());
}

// The backing store tiles the layer size rounded up to device pixels, so the uncovered area must not go past it.
TEST_F(SkiaBackingStoreTest, UncoveredAreaIsEmptyForAFractionalLayerSize)
{
    createTiles(backingStore(), { 400.5, 600.5 }, 1, { { 0, 0, 401, 300 }, { 0, 300, 401, 301 } }, { 0, 1 });

    EXPECT_TRUE(backingStore().uncoveredArea(canvas(), SkMatrix::I()).isEmpty());
}

// At a fractional scale the tile edges are fractional in layer coordinates (256 / 1.25 = 204.8), so
// rounding them there would leave gaps between neighbour tiles.
TEST_F(SkiaBackingStoreTest, UncoveredAreaIsEmptyAtAFractionalScale)
{
    // 400x600 at 1.25 is 500x750 in tile coordinates.
    createTiles(backingStore(), { 400, 600 }, 1.25, {
        { 0, 0, 256, 256 }, { 256, 0, 244, 256 },
        { 0, 256, 256, 256 }, { 256, 256, 244, 256 },
        { 0, 512, 256, 238 }, { 256, 512, 244, 238 } }, { 0, 1, 2, 3, 4, 5 });

    EXPECT_TRUE(backingStore().uncoveredArea(canvas(), SkMatrix::I()).isEmpty());
}

// The uncovered area is in tile coordinates, so the caller has to scale it back to draw it.
TEST_F(SkiaBackingStoreTest, UncoveredAreaIsInTileCoordinates)
{
    // 400x600 at 2 is 800x1200 in tile coordinates.
    createTiles(backingStore(), { 400, 600 }, 2, { { 0, 0, 800, 600 }, { 0, 600, 800, 600 } }, { 0 });

    auto uncovered = backingStore().uncoveredArea(canvas(), SkMatrix::I());
    EXPECT_TRUE(uncovered.isRect());
    EXPECT_EQ(uncovered.getBounds(), SkIRect::MakeXYWH(0, 600, 800, 600));
}

// The layer transform is applied before reading the clip: a layer moved down only shows its top part.
TEST_F(SkiaBackingStoreTest, UncoveredAreaFollowsTheLayerTransform)
{
    createTiles(backingStore(), { 400, 600 }, 1, { { 0, 0, 400, 300 }, { 0, 300, 400, 300 } }, { 1 });

    // Moved 300 down, only rows 0 to 300 of the layer are within the 600 tall canvas.
    auto uncovered = backingStore().uncoveredArea(canvas(), SkMatrix::Translate(0, 300));
    EXPECT_TRUE(uncovered.isRect());
    EXPECT_EQ(uncovered.getBounds(), SkIRect::MakeXYWH(0, 0, 400, 300));
}

} // namespace TestWebKitAPI
