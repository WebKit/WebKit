/*
 * Copyright (C) 2026 Igalia S.L.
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

#include "Helpers/Test.h"
#include <WebCore/Color.h>
#include <WebCore/CoordinatedPlatformLayer.h>
#include <WebCore/Damage.h>
#include <WebCore/SkiaCompositingLayer.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
#include <skia/core/SkColor.h>
#include <skia/core/SkPixmap.h>
#include <skia/core/SkSurface.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END
#include <wtf/MainThread.h>
#include <wtf/WorkQueue.h>

namespace TestWebKitAPI {
using namespace WebCore;

class ScrollingPositionScene {
public:
    ScrollingPositionScene()
        : m_compositingQueue(WorkQueue::create("ScrollingPositionScene"_s))
        , m_layer(CoordinatedPlatformLayer::create())
    {
        assertIsMainThread();
        {
            Locker locker { m_layer->lock() };
            m_layer->setSize({ 40, 40 });
            m_layer->setAnchorPoint({ 0, 0, 0 });
        }
        m_layer->setContentsColor(Color::green);
        m_layer->setContentsRect({ 0, 0, 40, 40 });
        commitRenderingUpdate();

        m_compositingQueue->dispatchSync([this] {
            m_surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(800, 600));
            m_root = SkiaCompositingLayer::create();
            m_root->setSize({ 800, 600 });
            m_layer->flushCompositingState({ CompositionReason::RenderingUpdate }, m_renderingUpdateID);
            m_root->setChildren({ Ref { m_layer->ensureTarget() } });
        });
    }

    ~ScrollingPositionScene()
    {
        m_compositingQueue->dispatchSync([this] {
            m_layer->invalidateTarget();
            m_root = nullptr;
            m_surface = nullptr;
        });
    }

    void setMainPosition(const FloatPoint& position)
    {
        assertIsMainThread();
        Locker locker { m_layer->lock() };
        m_layer->setPosition(position);
    }

    void commitScrollingPosition(const FloatPoint& position)
    {
        m_layer->setPositionForScrolling(position);
        m_layer->commitPendingScrollingPosition();
    }

    void setMainBoundsOrigin(const FloatPoint& origin)
    {
        assertIsMainThread();
        Locker locker { m_layer->lock() };
        m_layer->setBoundsOrigin(origin);
    }

    void commitScrollingBoundsOrigin(const FloatPoint& origin)
    {
        m_layer->setBoundsOriginForScrolling(origin);
        m_layer->commitPendingScrollingPosition();
    }

    uint64_t commitRenderingUpdate()
    {
        assertIsMainThread();
        m_layer->commitPendingRenderingUpdateProperties(++m_renderingUpdateID);
        return m_renderingUpdateID;
    }

    // Commits the pending changes in a new rendering update when composing for one.
    void compose(OptionSet<CompositionReason> reasons)
    {
        if (reasons.contains(CompositionReason::RenderingUpdate))
            commitRenderingUpdate();
        composeRenderingUpdate(reasons, m_renderingUpdateID);
    }

    // Composes up to an already committed rendering update.
    void composeRenderingUpdate(OptionSet<CompositionReason> reasons, uint64_t renderingUpdateID)
    {
        std::optional<uint64_t> composedRenderingUpdateID;
        if (reasons.contains(CompositionReason::RenderingUpdate))
            composedRenderingUpdateID = renderingUpdateID;
        m_compositingQueue->dispatchSync([&] {
            m_layer->flushCompositingState(reasons, composedRenderingUpdateID);
            m_layer->flushScrollingPositionChanges(reasons);
        });
    }

    bool isLayerDrawnAt(int y)
    {
        bool drawn = false;
        m_compositingQueue->dispatchSync([&] {
            m_surface->getCanvas()->clear(SK_ColorTRANSPARENT);
            std::optional<Damage> frameDamage;
            m_root->paint(*m_surface->getCanvas(), frameDamage);
            SkPixmap pixmap;
            if (m_surface->peekPixels(&pixmap))
                drawn = pixmap.getColor(20, y + 20) == SK_ColorGREEN;
        });
        return drawn;
    }

private:
    Ref<WorkQueue> m_compositingQueue;
    Ref<CoordinatedPlatformLayer> m_layer;
    RefPtr<SkiaCompositingLayer> m_root;
    sk_sp<SkSurface> m_surface;
    uint64_t m_renderingUpdateID { 0 };
};

TEST(CoordinatedPlatformLayerScrollingPosition, ScrollingPositionCommittedAfterTheMainPositionWins)
{
    WTF::initializeMainThread();

    ScrollingPositionScene scene;
    scene.setMainPosition({ 0, 100 });
    scene.commitScrollingPosition({ 0, 400 });
    scene.compose({ CompositionReason::RenderingUpdate });

    EXPECT_TRUE(scene.isLayerDrawnAt(400));
    EXPECT_FALSE(scene.isLayerDrawnAt(100));
}

TEST(CoordinatedPlatformLayerScrollingPosition, ScrollingPositionAlreadyComposedWinsOverAnOlderMainPosition)
{
    WTF::initializeMainThread();

    ScrollingPositionScene scene;
    scene.setMainPosition({ 0, 100 });
    scene.commitScrollingPosition({ 0, 400 });
    scene.compose({ CompositionReason::AsyncScrolling });
    EXPECT_TRUE(scene.isLayerDrawnAt(400));

    scene.commitScrollingPosition({ 0, 400 });
    scene.compose({ CompositionReason::RenderingUpdate });

    EXPECT_TRUE(scene.isLayerDrawnAt(400));
    EXPECT_FALSE(scene.isLayerDrawnAt(100));
}

TEST(CoordinatedPlatformLayerScrollingPosition, MainPositionSetAfterTheScrollingPositionWins)
{
    WTF::initializeMainThread();

    ScrollingPositionScene scene;
    scene.commitScrollingPosition({ 0, 400 });
    scene.compose({ CompositionReason::AsyncScrolling });
    EXPECT_TRUE(scene.isLayerDrawnAt(400));

    scene.setMainPosition({ 0, 100 });
    scene.compose({ CompositionReason::RenderingUpdate });

    EXPECT_TRUE(scene.isLayerDrawnAt(100));
    EXPECT_FALSE(scene.isLayerDrawnAt(400));
}

TEST(CoordinatedPlatformLayerScrollingPosition, MainPositionSetAfterACommittedScrollingPositionWinsInACombinedComposition)
{
    WTF::initializeMainThread();

    // The scrolling position is committed, but not composed before the main position is set.
    ScrollingPositionScene scene;
    scene.commitScrollingPosition({ 0, 400 });
    scene.setMainPosition({ 0, 100 });
    scene.compose({ CompositionReason::RenderingUpdate, CompositionReason::AsyncScrolling });

    EXPECT_TRUE(scene.isLayerDrawnAt(100));
    EXPECT_FALSE(scene.isLayerDrawnAt(400));

    // The superseded scrolling position must not be applied by a later composition.
    scene.compose({ CompositionReason::AsyncScrolling });

    EXPECT_TRUE(scene.isLayerDrawnAt(100));
    EXPECT_FALSE(scene.isLayerDrawnAt(400));
}

TEST(CoordinatedPlatformLayerScrollingPosition, ScrollingPositionCommittedAgainAfterBeingSupersededWins)
{
    WTF::initializeMainThread();

    ScrollingPositionScene scene;
    scene.commitScrollingPosition({ 0, 400 });
    scene.compose({ CompositionReason::AsyncScrolling });
    EXPECT_TRUE(scene.isLayerDrawnAt(400));

    scene.setMainPosition({ 0, 100 });
    scene.compose({ CompositionReason::RenderingUpdate });
    EXPECT_TRUE(scene.isLayerDrawnAt(100));

    // Same value as the last scrolling position, but it's newer than the main one.
    scene.commitScrollingPosition({ 0, 400 });
    scene.compose({ CompositionReason::AsyncScrolling });

    EXPECT_TRUE(scene.isLayerDrawnAt(400));
    EXPECT_FALSE(scene.isLayerDrawnAt(100));
}

// The layer contents are drawn at position - boundsOrigin, so a position of 500
// and a bounds origin of 100 draws the layer at 400.

TEST(CoordinatedPlatformLayerScrollingPosition, ScrollingBoundsOriginCommittedAfterTheMainBoundsOriginWins)
{
    WTF::initializeMainThread();

    ScrollingPositionScene scene;
    scene.setMainPosition({ 0, 500 });
    scene.setMainBoundsOrigin({ 0, 400 });
    scene.commitScrollingBoundsOrigin({ 0, 100 });
    scene.compose({ CompositionReason::RenderingUpdate });

    EXPECT_TRUE(scene.isLayerDrawnAt(400));
    EXPECT_FALSE(scene.isLayerDrawnAt(100));
}

TEST(CoordinatedPlatformLayerScrollingPosition, MainBoundsOriginSetAfterTheScrollingBoundsOriginWins)
{
    WTF::initializeMainThread();

    ScrollingPositionScene scene;
    scene.setMainPosition({ 0, 500 });
    scene.compose({ CompositionReason::RenderingUpdate });

    scene.commitScrollingBoundsOrigin({ 0, 100 });
    scene.compose({ CompositionReason::AsyncScrolling });
    EXPECT_TRUE(scene.isLayerDrawnAt(400));

    scene.setMainBoundsOrigin({ 0, 400 });
    scene.compose({ CompositionReason::RenderingUpdate });

    EXPECT_TRUE(scene.isLayerDrawnAt(100));
    EXPECT_FALSE(scene.isLayerDrawnAt(400));
}

TEST(CoordinatedPlatformLayerScrollingPosition, MainBoundsOriginSetAfterACommittedScrollingBoundsOriginWinsInACombinedComposition)
{
    WTF::initializeMainThread();

    ScrollingPositionScene scene;
    scene.setMainPosition({ 0, 500 });
    scene.compose({ CompositionReason::RenderingUpdate });

    scene.commitScrollingBoundsOrigin({ 0, 100 });
    scene.setMainBoundsOrigin({ 0, 400 });
    scene.compose({ CompositionReason::RenderingUpdate, CompositionReason::AsyncScrolling });

    EXPECT_TRUE(scene.isLayerDrawnAt(100));
    EXPECT_FALSE(scene.isLayerDrawnAt(400));

    scene.compose({ CompositionReason::AsyncScrolling });

    EXPECT_TRUE(scene.isLayerDrawnAt(100));
    EXPECT_FALSE(scene.isLayerDrawnAt(400));
}

TEST(CoordinatedPlatformLayerScrollingPosition, ScrollingBoundsOriginCommittedAgainAfterBeingSupersededWins)
{
    WTF::initializeMainThread();

    ScrollingPositionScene scene;
    scene.setMainPosition({ 0, 500 });
    scene.compose({ CompositionReason::RenderingUpdate });

    scene.commitScrollingBoundsOrigin({ 0, 100 });
    scene.compose({ CompositionReason::AsyncScrolling });
    EXPECT_TRUE(scene.isLayerDrawnAt(400));

    scene.setMainBoundsOrigin({ 0, 400 });
    scene.compose({ CompositionReason::RenderingUpdate });
    EXPECT_TRUE(scene.isLayerDrawnAt(100));

    scene.commitScrollingBoundsOrigin({ 0, 100 });
    scene.compose({ CompositionReason::AsyncScrolling });

    EXPECT_TRUE(scene.isLayerDrawnAt(400));
    EXPECT_FALSE(scene.isLayerDrawnAt(100));
}

// Each pending rendering update is resolved against the scrolling position with the main position it committed.
TEST(CoordinatedPlatformLayerScrollingPosition, ScrollingPositionCommittedBetweenTwoPendingRenderingUpdates)
{
    WTF::initializeMainThread();

    ScrollingPositionScene scene;
    scene.setMainPosition({ 0, 100 });
    auto firstRenderingUpdateID = scene.commitRenderingUpdate();
    scene.commitScrollingPosition({ 0, 400 });
    scene.setMainPosition({ 0, 200 });
    auto secondRenderingUpdateID = scene.commitRenderingUpdate();

    scene.composeRenderingUpdate({ CompositionReason::RenderingUpdate }, firstRenderingUpdateID);
    EXPECT_TRUE(scene.isLayerDrawnAt(400));

    scene.composeRenderingUpdate({ CompositionReason::RenderingUpdate }, secondRenderingUpdateID);
    EXPECT_TRUE(scene.isLayerDrawnAt(200));
    EXPECT_FALSE(scene.isLayerDrawnAt(400));
}

TEST(CoordinatedPlatformLayerScrollingPosition, ScrollingPositionCommittedBetweenTwoRenderingUpdatesComposedTogether)
{
    WTF::initializeMainThread();

    ScrollingPositionScene scene;
    scene.setMainPosition({ 0, 100 });
    scene.commitRenderingUpdate();
    scene.commitScrollingPosition({ 0, 400 });
    scene.setMainPosition({ 0, 200 });
    auto secondRenderingUpdateID = scene.commitRenderingUpdate();

    scene.composeRenderingUpdate({ CompositionReason::RenderingUpdate, CompositionReason::AsyncScrolling }, secondRenderingUpdateID);
    EXPECT_TRUE(scene.isLayerDrawnAt(200));
    EXPECT_FALSE(scene.isLayerDrawnAt(400));
}

TEST(CoordinatedPlatformLayerScrollingPosition, ScrollingPositionCommittedAfterTwoPendingRenderingUpdatesWins)
{
    WTF::initializeMainThread();

    ScrollingPositionScene scene;
    scene.setMainPosition({ 0, 100 });
    auto firstRenderingUpdateID = scene.commitRenderingUpdate();
    scene.setMainPosition({ 0, 200 });
    auto secondRenderingUpdateID = scene.commitRenderingUpdate();
    scene.commitScrollingPosition({ 0, 400 });

    scene.composeRenderingUpdate({ CompositionReason::RenderingUpdate }, firstRenderingUpdateID);
    EXPECT_TRUE(scene.isLayerDrawnAt(400));

    scene.composeRenderingUpdate({ CompositionReason::RenderingUpdate }, secondRenderingUpdateID);
    EXPECT_TRUE(scene.isLayerDrawnAt(400));
}

} // namespace TestWebKitAPI
