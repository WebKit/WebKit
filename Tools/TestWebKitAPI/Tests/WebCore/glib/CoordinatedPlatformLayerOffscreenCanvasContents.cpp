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
#include <WebCore/CoordinatedPlatformLayer.h>
#include <WebCore/CoordinatedPlatformLayerBufferSkiaImage.h>
#include <WebCore/Damage.h>
#include <WebCore/SkiaCompositingLayer.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
#include <skia/core/SkCanvas.h>
#include <skia/core/SkImage.h>
#include <skia/core/SkSurface.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END
#include <wtf/MainThread.h>
#include <wtf/WorkQueue.h>

namespace TestWebKitAPI {
using namespace WebCore;

struct MainThreadInitializer {
    MainThreadInitializer() { WTF::initializeMainThread(); }
};

// A canvas layer at (100, 100) whose 80x80 contents rect shows 40x40 buffers scaled by 2. Buffers are
// set from a thread other than the main one, as the thread of a transferred OffscreenCanvas does.
class CanvasContentsScene : private MainThreadInitializer {
public:
    CanvasContentsScene()
        : m_compositingQueue(WorkQueue::create("CanvasContentsScene"_s))
        , m_producerQueue(WorkQueue::create("CanvasContentsSceneProducer"_s))
        , m_layer(CoordinatedPlatformLayer::create())
    {
        m_layer->setDamagePropagationEnabled(true);
        {
            Locker locker { m_layer->lock() };
            m_layer->setSize({ 80, 80 });
            m_layer->setPosition({ 100, 100 });
            m_layer->setAnchorPoint({ 0, 0, 0 });
        }
        m_layer->setContentsRect({ 0, 0, 80, 80 });
        commitRenderingUpdate();

        m_compositingQueue->dispatchSync([this] {
            m_surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(800, 600));
            m_root = SkiaCompositingLayer::create();
            m_root->setDamagePropagationEnabled(true);
            m_root->setSize({ 800, 600 });
            m_root->setChildren({ Ref { m_layer->ensureTarget() } });
        });
        compose({ CompositionReason::RenderingUpdate });
        paint();
    }

    ~CanvasContentsScene()
    {
        m_compositingQueue->dispatchSync([this] {
            m_layer->invalidateTarget();
            m_root = nullptr;
            m_surface = nullptr;
        });
    }

    // Returns the buffer of the frame, to compare it with shownBuffer().
    CoordinatedPlatformLayerBuffer* setCanvasFrame(const IntSize& size, std::optional<IntRect> dirtyRect)
    {
        CoordinatedPlatformLayerBuffer* frame = nullptr;
        m_producerQueue->dispatchSync([&] {
            auto buffer = makeBuffer(size);
            frame = buffer.ptr();
            m_layer->setOffscreenCanvasContentsBuffer(WTF::move(buffer), m_lastFrame.increment(), dirtyRect);
        });
        return frame;
    }

    void skipCanvasFrame()
    {
        m_lastFrame.increment();
    }

    // Shows a first 40x40 canvas frame and paints it, so that later frames are compared with it.
    CoordinatedPlatformLayerBuffer* showFirstCanvasFrame()
    {
        auto* frame = setCanvasFrame({ 40, 40 }, std::nullopt);
        commitCanvasBufferSize();
        compose({ CompositionReason::RenderingUpdate });
        paint();
        return frame;
    }

    // Like display() of the canvas delegate in the layer flush after the canvas took the size of the pending frame.
    void commitCanvasBufferSize()
    {
        assertIsMainThread();
        m_layer->commitOffscreenCanvasBufferSize();
        commitRenderingUpdate();
    }

    // A rendering update with a change unrelated to the canvas contents.
    uint64_t commitUnrelatedRenderingUpdate()
    {
        assertIsMainThread();
        m_hasDebugBorder = !m_hasDebugBorder;
        m_layer->setDebugBorder(Color { Color::red }, m_hasDebugBorder ? 1 : 0);
        return commitRenderingUpdate();
    }

    uint64_t commitRenderingUpdate()
    {
        assertIsMainThread();
        m_layer->commitPendingRenderingUpdateProperties(++m_renderingUpdateID);
        return m_renderingUpdateID;
    }

    void setContentsRect(const IntRect& rect)
    {
        assertIsMainThread();
        m_layer->setContentsRect(rect);
        commitRenderingUpdate();
        compose({ CompositionReason::RenderingUpdate });
        paint();
    }

    void discardCanvasFrame()
    {
        m_layer->discardOffscreenCanvasContentsBuffer();
    }

    void compose(OptionSet<CompositionReason> reasons)
    {
        compose(reasons, m_renderingUpdateID);
    }

    // Like the compositor, the rendering update ID is only given to compositions for a rendering update.
    void compose(OptionSet<CompositionReason> reasons, uint64_t renderingUpdateID)
    {
        std::optional<uint64_t> composedRenderingUpdateID;
        if (reasons.contains(CompositionReason::RenderingUpdate))
            composedRenderingUpdateID = renderingUpdateID;
        m_compositingQueue->dispatchSync([&] {
            m_layer->flushCompositingState(reasons, composedRenderingUpdateID);
        });
    }

    // Returns the bounds of the damage of the frame.
    IntRect paint()
    {
        IntRect bounds;
        m_compositingQueue->dispatchSync([&] {
            std::optional<Damage> frameDamage = Damage(IntSize { 800, 600 });
            m_root->paint(*m_surface->getCanvas(), frameDamage);
            if (frameDamage)
                bounds = frameDamage->bounds();
        });
        return bounds;
    }

    // The buffer that the compositor shows on the layer.
    CoordinatedPlatformLayerBuffer* shownBuffer()
    {
        CoordinatedPlatformLayerBuffer* buffer = nullptr;
        m_compositingQueue->dispatchSync([&] {
            buffer = m_layer->ensureTarget().contentsBuffer();
        });
        return buffer;
    }

private:
    static Ref<CoordinatedPlatformLayerBuffer> makeBuffer(const IntSize& size)
    {
        auto surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(size.width(), size.height()));
        surface->getCanvas()->clear(SK_ColorGREEN);
        return CoordinatedPlatformLayerBufferSkiaImage::create(surface->makeImageSnapshot(), CoordinatedPlatformLayerBuffer::AlphaMode::Premultiplied, CoordinatedPlatformLayerBuffer::Rotation::None);
    }

    Ref<WorkQueue> m_compositingQueue;
    Ref<WorkQueue> m_producerQueue;
    Ref<CoordinatedPlatformLayer> m_layer;
    RefPtr<SkiaCompositingLayer> m_root;
    sk_sp<SkSurface> m_surface;
    PlaceholderFrameIdentifier m_lastFrame;
    uint64_t m_renderingUpdateID { 0 };
    bool m_hasDebugBorder { false };
};

TEST(CoordinatedPlatformLayerOffscreenCanvasContents, CanvasFrameDamagesTheWholeLayer)
{
    CanvasContentsScene scene;
    auto* frame = scene.setCanvasFrame({ 40, 40 }, std::nullopt);
    scene.compose({ CompositionReason::OffscreenCanvas });
    EXPECT_EQ(scene.paint(), IntRect(100, 100, 80, 80));
    EXPECT_EQ(scene.shownBuffer(), frame);
}

TEST(CoordinatedPlatformLayerOffscreenCanvasContents, CanvasFrameComesWithARenderingUpdate)
{
    CanvasContentsScene scene;
    auto* frame = scene.setCanvasFrame({ 40, 40 }, std::nullopt);
    scene.compose({ CompositionReason::RenderingUpdate });
    EXPECT_EQ(scene.paint(), IntRect(100, 100, 80, 80));
    EXPECT_EQ(scene.shownBuffer(), frame);
}

TEST(CoordinatedPlatformLayerOffscreenCanvasContents, CanvasFramesAreNotTakenByOtherCompositions)
{
    CanvasContentsScene scene;
    scene.showFirstCanvasFrame();

    auto* frame = scene.setCanvasFrame({ 40, 40 }, std::nullopt);
    scene.compose({ CompositionReason::Animation });
    EXPECT_TRUE(scene.paint().isEmpty());
    scene.compose({ CompositionReason::AsyncScrolling });
    EXPECT_TRUE(scene.paint().isEmpty());

    scene.compose({ CompositionReason::OffscreenCanvas });
    EXPECT_EQ(scene.paint(), IntRect(100, 100, 80, 80));
    EXPECT_EQ(scene.shownBuffer(), frame);
}

TEST(CoordinatedPlatformLayerOffscreenCanvasContents, LastCanvasFrameIsShown)
{
    CanvasContentsScene scene;
    scene.showFirstCanvasFrame();

    scene.setCanvasFrame({ 40, 40 }, std::nullopt);
    auto* lastFrame = scene.setCanvasFrame({ 40, 40 }, std::nullopt);
    scene.compose({ CompositionReason::OffscreenCanvas });
    EXPECT_EQ(scene.paint(), IntRect(100, 100, 80, 80));
    EXPECT_EQ(scene.shownBuffer(), lastFrame);
}

TEST(CoordinatedPlatformLayerOffscreenCanvasContents, DiscardedCanvasFrameIsNotShown)
{
    CanvasContentsScene scene;
    auto* firstFrame = scene.showFirstCanvasFrame();

    scene.setCanvasFrame({ 40, 40 }, std::nullopt);
    scene.discardCanvasFrame();
    scene.compose({ CompositionReason::OffscreenCanvas });
    EXPECT_TRUE(scene.paint().isEmpty());
    EXPECT_EQ(scene.shownBuffer(), firstFrame);
}

TEST(CoordinatedPlatformLayerOffscreenCanvasContents, CanvasFrameOfAnotherSizeWaitsForTheRenderingUpdateWithThatSize)
{
    CanvasContentsScene scene;
    auto* firstFrame = scene.showFirstCanvasFrame();

    // With the contents rect of the previous size, the frame would show at the wrong scale.
    auto* frame = scene.setCanvasFrame({ 20, 20 }, std::nullopt);
    scene.compose({ CompositionReason::OffscreenCanvas });
    EXPECT_TRUE(scene.paint().isEmpty());
    EXPECT_EQ(scene.shownBuffer(), firstFrame);

    scene.commitCanvasBufferSize();
    scene.compose({ CompositionReason::RenderingUpdate });
    EXPECT_EQ(scene.paint(), IntRect(100, 100, 80, 80));
    EXPECT_EQ(scene.shownBuffer(), frame);

    // Then frames of that size come right away again.
    frame = scene.setCanvasFrame({ 20, 20 }, std::nullopt);
    scene.compose({ CompositionReason::OffscreenCanvas });
    EXPECT_EQ(scene.paint(), IntRect(100, 100, 80, 80));
    EXPECT_EQ(scene.shownBuffer(), frame);
}

TEST(CoordinatedPlatformLayerOffscreenCanvasContents, CanvasFrameDamagesItsDirtyRect)
{
    CanvasContentsScene scene;
    scene.showFirstCanvasFrame();

    // Inflated by a texel for the filtering, scaled by 2 into the contents rect, moved to the layer position.
    scene.setCanvasFrame({ 40, 40 }, IntRect { 10, 10, 5, 5 });
    scene.compose({ CompositionReason::OffscreenCanvas });
    EXPECT_EQ(scene.paint(), IntRect(118, 118, 14, 14));
}

TEST(CoordinatedPlatformLayerOffscreenCanvasContents, CanvasFrameDamageCoversTheFilteringOfLargeScales)
{
    CanvasContentsScene scene;
    scene.setCanvasFrame({ 20, 20 }, std::nullopt);
    scene.commitCanvasBufferSize();
    scene.compose({ CompositionReason::RenderingUpdate });
    scene.paint();

    // Scaled by 4, so the texel around the rect covers 4 pixels on each side.
    scene.setCanvasFrame({ 20, 20 }, IntRect { 5, 5, 2, 2 });
    scene.compose({ CompositionReason::OffscreenCanvas });
    EXPECT_EQ(scene.paint(), IntRect(116, 116, 16, 16));
}

TEST(CoordinatedPlatformLayerOffscreenCanvasContents, CanvasFrameWithoutChangesDamagesNothing)
{
    CanvasContentsScene scene;
    auto* firstFrame = scene.showFirstCanvasFrame();

    auto* frame = scene.setCanvasFrame({ 40, 40 }, IntRect { });
    scene.compose({ CompositionReason::OffscreenCanvas });
    EXPECT_TRUE(scene.paint().isEmpty());
    EXPECT_NE(scene.shownBuffer(), firstFrame);
    EXPECT_EQ(scene.shownBuffer(), frame);
}

TEST(CoordinatedPlatformLayerOffscreenCanvasContents, CanvasFramesNotComposedYetAccumulateDamage)
{
    CanvasContentsScene scene;
    scene.showFirstCanvasFrame();

    scene.setCanvasFrame({ 40, 40 }, IntRect { 0, 0, 5, 5 });
    scene.setCanvasFrame({ 40, 40 }, IntRect { 10, 10, 5, 5 });
    scene.compose({ CompositionReason::OffscreenCanvas });
    EXPECT_EQ(scene.paint(), IntRect(100, 100, 32, 32));
}

TEST(CoordinatedPlatformLayerOffscreenCanvasContents, CanvasFrameAfterADiscardedOneDamagesTheWholeLayer)
{
    CanvasContentsScene scene;
    scene.showFirstCanvasFrame();

    // The rect of the next frame only describes the change from the discarded one.
    scene.setCanvasFrame({ 40, 40 }, IntRect { 0, 0, 5, 5 });
    scene.discardCanvasFrame();
    scene.setCanvasFrame({ 40, 40 }, IntRect { 10, 10, 5, 5 });
    scene.compose({ CompositionReason::OffscreenCanvas });
    EXPECT_EQ(scene.paint(), IntRect(100, 100, 80, 80));
}

TEST(CoordinatedPlatformLayerOffscreenCanvasContents, CanvasFrameAfterAMissedOneDamagesTheWholeLayer)
{
    CanvasContentsScene scene;
    scene.showFirstCanvasFrame();

    // The rect of the next frame only describes the change from the missed one.
    scene.skipCanvasFrame();
    scene.setCanvasFrame({ 40, 40 }, IntRect { 10, 10, 5, 5 });
    scene.compose({ CompositionReason::OffscreenCanvas });
    EXPECT_EQ(scene.paint(), IntRect(100, 100, 80, 80));
}

TEST(CoordinatedPlatformLayerOffscreenCanvasContents, CanvasFrameAfterADiscardWithoutPendingFrameDamagesTheWholeLayer)
{
    CanvasContentsScene scene;
    scene.showFirstCanvasFrame();

    // Like a new contents display delegate for the layer, whose canvas has no frame on it yet.
    scene.discardCanvasFrame();
    scene.setCanvasFrame({ 40, 40 }, IntRect { 10, 10, 5, 5 });
    scene.compose({ CompositionReason::OffscreenCanvas });
    EXPECT_EQ(scene.paint(), IntRect(100, 100, 80, 80));
}

TEST(CoordinatedPlatformLayerOffscreenCanvasContents, CanvasFrameOfAnotherSizeDamagesTheWholeLayer)
{
    CanvasContentsScene scene;
    scene.showFirstCanvasFrame();

    scene.setCanvasFrame({ 20, 20 }, IntRect { 0, 0, 5, 5 });
    scene.commitCanvasBufferSize();
    scene.compose({ CompositionReason::RenderingUpdate });
    EXPECT_EQ(scene.paint(), IntRect(100, 100, 80, 80));

    // Pending frames of different sizes cannot combine their rects either.
    scene.setCanvasFrame({ 40, 40 }, IntRect { 0, 0, 5, 5 });
    scene.setCanvasFrame({ 20, 20 }, IntRect { 0, 0, 5, 5 });
    scene.compose({ CompositionReason::OffscreenCanvas });
    EXPECT_EQ(scene.paint(), IntRect(100, 100, 80, 80));
}

TEST(CoordinatedPlatformLayerOffscreenCanvasContents, CanvasFrameDamageFollowsTheContentsRect)
{
    CanvasContentsScene scene;
    scene.setContentsRect({ 10, 20, 40, 40 });
    scene.showFirstCanvasFrame();

    // Inflated by a texel, not scaled, moved by the contents rect and to the layer position.
    scene.setCanvasFrame({ 40, 40 }, IntRect { 10, 10, 5, 5 });
    scene.compose({ CompositionReason::OffscreenCanvas });
    EXPECT_EQ(scene.paint(), IntRect(119, 129, 7, 7));
}

TEST(CoordinatedPlatformLayerOffscreenCanvasContents, CanvasFrameOfAnotherSizeWaitsForItsPendingRenderingUpdate)
{
    CanvasContentsScene scene;
    auto* firstFrame = scene.showFirstCanvasFrame();

    auto* frame = scene.setCanvasFrame({ 20, 20 }, std::nullopt);
    auto firstRenderingUpdateID = scene.commitUnrelatedRenderingUpdate();
    scene.commitCanvasBufferSize();

    // The previous rendering update still has the contents rect of the previous size.
    scene.compose({ CompositionReason::RenderingUpdate }, firstRenderingUpdateID);
    EXPECT_EQ(scene.shownBuffer(), firstFrame);

    scene.compose({ CompositionReason::RenderingUpdate });
    EXPECT_EQ(scene.shownBuffer(), frame);
}

TEST(CoordinatedPlatformLayerOffscreenCanvasContents, CanvasFrameOfAnotherSizeIsShownWhenItsRenderingUpdateIsComposedWithThePreviousOne)
{
    CanvasContentsScene scene;
    scene.showFirstCanvasFrame();

    auto* frame = scene.setCanvasFrame({ 20, 20 }, std::nullopt);
    scene.commitUnrelatedRenderingUpdate();
    scene.commitCanvasBufferSize();

    scene.compose({ CompositionReason::RenderingUpdate });
    EXPECT_EQ(scene.shownBuffer(), frame);
}

} // namespace TestWebKitAPI
