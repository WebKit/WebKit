/*
 * Copyright (C) 2026 Justin Haygood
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
#include <WebCore/Color.h>
#include <WebCore/CoordinatedBackingStoreProxy.h>
#include <WebCore/CoordinatedTileBuffer.h>
#include <WebCore/Damage.h>
#include <WebCore/GLContext.h>
#include <WebCore/PlatformDisplay.h>
#include <WebCore/SkiaCompositingLayer.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
#include <skia/core/SkColor.h>
#include <skia/core/SkPixmap.h>
#include <skia/core/SkSurface.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END

namespace TestWebKitAPI {
using namespace WebCore;

// The view is 800x600. The scrolled contents are 3000 long in one direction, in five tiles of 600,
// of which only the first two have been painted: everything past 1200 has nothing to show. A small
// green box placed in the tree tells where a frame put the layers around it.
class SkiaCompositingLayerScrollHoldTest : public testing::Test {
public:
    void SetUp() override
    {
        auto* glContext = PlatformDisplay::sharedDisplay().skiaGLContext();
        ASSERT_NE(glContext, nullptr);
        m_scopedGLContextCurrent.emplace(*glContext);

        m_surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(800, 600));
        ASSERT_TRUE(m_surface);

        m_root = createLayer({ 800, 600 });
    }

    void TearDown() override
    {
        // Tile textures are released with the layers, so they go before the context is released.
        m_root = nullptr;
        m_scopedGLContextCurrent = std::nullopt;
    }

protected:
    static Ref<SkiaCompositingLayer> createLayer(const FloatSize& size, const FloatPoint& position = { })
    {
        auto layer = SkiaCompositingLayer::create();
        layer->setSize(size);
        layer->setPosition(position);
        layer->setAnchorPoint({ 0, 0, 0 });
        return layer;
    }

    static Ref<SkiaCompositingLayer> createBox(const FloatPoint& position)
    {
        auto box = createLayer({ 40, 40 }, position);
        box->setContentsSolidColor(Color::green);
        box->setContentsRect({ 0, 0, 40, 40 });
        return box;
    }

    static void setChildren(SkiaCompositingLayer& parent, std::initializer_list<Ref<SkiaCompositingLayer>> children)
    {
        parent.setChildren(Vector<Ref<SkiaCompositingLayer>>(children));
    }

    static Ref<SkiaCompositingLayer> createContents(const IntSize& size)
    {
        auto contents = createLayer(size);
        contents->setUseBackingStore(true);

        const bool isVertical = size.height() > size.width();
        Vector<uint32_t> tilesToCreate { 1, 2, 3, 4, 5 };
        Vector<CoordinatedBackingStoreProxy::Update::TileUpdate> tilesToUpdate;
        for (int i = 0; i < 2; ++i) {
            IntRect tileRect = isVertical ? IntRect(0, i * 600, size.width(), 600) : IntRect(i * 600, 0, 600, size.height());
            Ref buffer = CoordinatedUnacceleratedTileBuffer::create(tileRect.size(), CoordinatedTileBuffer::NoFlags, 0, CoordinatedTileBuffer::IsInScrollDirection::No, std::nullopt);
            EXPECT_EQ(buffer->beginPainting(), CoordinatedTileBuffer::BeginPaintingResult::Started);
            buffer->completePainting();
            tilesToUpdate.append({ static_cast<uint32_t>(i + 1), tileRect, IntRect({ }, tileRect.size()), { tileRect }, WTF::move(buffer) });
        }
        contents->updateBackingStore(CoordinatedBackingStoreProxy::Update(WTF::move(tilesToCreate), { }, { }, { }), 1);
        contents->updateBackingStore(CoordinatedBackingStoreProxy::Update({ }, WTF::move(tilesToUpdate), { }, { }), 1);
        contents->processPendingTileUpdatesIncludingPreRendered([] {
            return false;
        });
        return contents;
    }

    // A frame scrolls by the position of its layer.
    static Ref<SkiaCompositingLayer> createFrameScroller(const FloatPoint& scrollPosition)
    {
        auto scroller = createLayer({ }, { -scrollPosition.x(), -scrollPosition.y() });
        scroller->setScrollRole({ true, false, false, std::nullopt, nullptr });
        return scroller;
    }

    // A scrollable box scrolls by its bounds origin.
    static Ref<SkiaCompositingLayer> createOverflowScroller(const FloatPoint& scrollPosition, float width = 800)
    {
        auto scroller = createLayer({ width, 600 });
        scroller->setMasksToBounds(true);
        scroller->setBoundsOrigin(scrollPosition);
        scroller->setScrollRole({ true, true, false, std::nullopt, nullptr });
        return scroller;
    }

    void composeFrame()
    {
        m_root->holdScrollingToPaintedArea();
        m_surface->getCanvas()->clear(SK_ColorTRANSPARENT);
        std::optional<Damage> frameDamage;
        m_root->paint(*m_surface->getCanvas(), frameDamage);
    }

    bool isBoxDrawnAt(int x, int y)
    {
        SkPixmap pixmap;
        return m_surface->peekPixels(&pixmap) && pixmap.getColor(x + 20, y + 20) == SK_ColorGREEN;
    }

    SkiaCompositingLayer& root() { return *m_root; }

private:
    std::optional<GLContext::ScopedGLContextCurrent> m_scopedGLContextCurrent;
    sk_sp<SkSurface> m_surface;
    RefPtr<SkiaCompositingLayer> m_root;
};

TEST_F(SkiaCompositingLayerScrollHoldTest, ScrollingWithinThePaintedTilesIsNotHeld)
{
    auto scroller = createFrameScroller({ 0, 300 });
    auto contents = createContents({ 800, 3000 });
    setChildren(contents, { createBox({ 0, 700 }) });
    setChildren(scroller, { contents });
    setChildren(root(), { scroller });
    composeFrame();

    EXPECT_TRUE(isBoxDrawnAt(0, 400));
}

// Asked for 1500, a frame would show 1500 to 2100, none of it painted. It is held at 600, the
// furthest position with painted tiles all over the view.
TEST_F(SkiaCompositingLayerScrollHoldTest, FrameIsHeldWithinThePaintedTiles)
{
    auto scroller = createFrameScroller({ 0, 1500 });
    auto contents = createContents({ 800, 3000 });
    setChildren(contents, { createBox({ 0, 700 }) });
    setChildren(scroller, { contents });
    setChildren(root(), { scroller });
    composeFrame();

    EXPECT_TRUE(isBoxDrawnAt(0, 100));
}

// The view is wider than it is tall, so sideways the furthest position with no gap is 1200 - 800.
TEST_F(SkiaCompositingLayerScrollHoldTest, FrameIsHeldHorizontally)
{
    auto scroller = createFrameScroller({ 1500, 0 });
    auto contents = createContents({ 3000, 600 });
    setChildren(contents, { createBox({ 700, 0 }) });
    setChildren(scroller, { contents });
    setChildren(root(), { scroller });
    composeFrame();

    EXPECT_TRUE(isBoxDrawnAt(300, 0));
}

TEST_F(SkiaCompositingLayerScrollHoldTest, OverflowScrollerIsHeldWithinThePaintedTiles)
{
    auto scroller = createOverflowScroller({ 0, 1500 });
    auto contents = createContents({ 800, 3000 });
    setChildren(contents, { createBox({ 0, 700 }) });
    setChildren(scroller, { contents });
    setChildren(root(), { scroller });
    composeFrame();

    EXPECT_TRUE(isBoxDrawnAt(0, 100));
}

// The scrolling thread moved the fixed box along with the position it asked for, so holding the
// frame back must not move the box on screen.
TEST_F(SkiaCompositingLayerScrollHoldTest, FixedBoxStaysInPlaceWhileTheFrameIsHeld)
{
    auto scroller = createFrameScroller({ 0, 1500 });
    auto fixedBox = createBox({ 0, 1510 });
    fixedBox->setScrollRole({ false, false, true, std::nullopt, nullptr });
    setChildren(scroller, { createContents({ 800, 3000 }), fixedBox });
    setChildren(root(), { scroller });
    composeFrame();

    EXPECT_TRUE(isBoxDrawnAt(0, 10));
}

// A sticky box that is not stuck moves with the contents, so it is held back with them.
TEST_F(SkiaCompositingLayerScrollHoldTest, StickyBoxThatIsNotStuckIsHeldWithTheContents)
{
    auto scroller = createFrameScroller({ 0, 1500 });
    auto stickyBox = createBox({ 0, 700 });
    stickyBox->setScrollRole({ false, false, true, FloatSize { }, nullptr });
    setChildren(scroller, { createContents({ 800, 3000 }), stickyBox });
    setChildren(root(), { scroller });
    composeFrame();

    EXPECT_TRUE(isBoxDrawnAt(0, 100));
}

// A layer that repeats a scroller's offset elsewhere in the tree is held as far as that scroller,
// also when it comes first. The scroller is narrow, so that its tiles do not paint over the box.
TEST_F(SkiaCompositingLayerScrollHoldTest, FollowerIsHeldAsFarAsItsScroller)
{
    auto scroller = createOverflowScroller({ 0, 1500 }, 400);
    setChildren(scroller, { createContents({ 400, 3000 }) });

    auto follower = createLayer({ 800, 600 });
    follower->setBoundsOrigin({ 0, 1500 });
    follower->setScrollRole({ false, true, false, std::nullopt, scroller.get() });
    setChildren(follower, { createBox({ 500, 700 }) });

    setChildren(root(), { follower, scroller });
    composeFrame();

    EXPECT_TRUE(isBoxDrawnAt(500, 100));
}

} // namespace TestWebKitAPI
