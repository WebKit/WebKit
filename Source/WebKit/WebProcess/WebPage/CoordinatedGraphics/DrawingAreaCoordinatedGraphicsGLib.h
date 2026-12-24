/*
 * Copyright (C) 2011 Apple Inc. All rights reserved.
 * Copyright (C) 2013 Nokia Corporation and/or its subsidiary(-ies).
 * Copyright (C) 2019 Igalia S.L.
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

#include "DrawingArea.h"
#include <WebCore/Region.h>
#include <wtf/RunLoop.h>

namespace WebCore {
class GraphicsContext;
}

namespace WebKit {
class FrameRenderer;
struct RenderProcessInfo;

class DrawingAreaCoordinatedGraphics final : public DrawingArea {
public:
    static Ref<DrawingAreaCoordinatedGraphics> create(WebPage& webPage, const WebPageCreationParameters& parameters)
    {
        return adoptRef(*new DrawingAreaCoordinatedGraphics(webPage, parameters));
    }

    virtual ~DrawingAreaCoordinatedGraphics();

    void fillGLInformation(RenderProcessInfo&&, CompletionHandler<void(RenderProcessInfo&&)>&&);

#if ENABLE(IPC_TESTING_API)
    uint64_t surfaceIDForTesting() const;
#endif

private:
    DrawingAreaCoordinatedGraphics(WebPage&, const WebPageCreationParameters&);

    // DrawingArea
    void setNeedsDisplay() override;
    void setNeedsDisplayInRect(const WebCore::IntRect&) override;
    void scroll(const WebCore::IntRect& scrollRect, const WebCore::IntSize& scrollDelta) override;
    void updateRenderingWithForcedRepaint() override;
    void updateRenderingWithForcedRepaintAsync(WebPage&, CompletionHandler<void()>&&) override;

    void setLayerTreeStateIsFrozen(bool) override;
    bool layerTreeStateIsFrozen() const override { return m_layerTreeStateIsFrozen; }

    void updatePreferences(const WebPreferencesStore&) override;
    void sendEnterAcceleratedCompositingModeIfNeeded() override;

    bool enterAcceleratedCompositingModeIfNeeded() override;
    void backgroundColorDidChange() override;

    void releaseMemory(WTF::Critical) override;

#if PLATFORM(WPE) && ENABLE(WPE_PLATFORM) && (USE(GBM)|| OS(ANDROID))
    void preferredBufferFormatsDidChange() override;
#endif

    bool shouldUseTiledBackingForFrameView(const WebCore::LocalFrameView&) const override;

    void adoptLayersFromDrawingArea(DrawingArea&) override;

    bool supportsAsyncScrolling() const override;
    void registerScrollingTree() override;
    void unregisterScrollingTree() override;

    WebCore::GraphicsLayerFactory* graphicsLayerFactory() override;
    void setRootCompositingLayer(WebCore::Frame&, WebCore::GraphicsLayer*) override;
    void triggerRenderingUpdate() override;

    RefPtr<WebCore::DisplayRefreshMonitor> createDisplayRefreshMonitor(WebCore::PlatformDisplayID) override;

    void activityStateDidChange(OptionSet<WebCore::ActivityState>, ActivityStateChangeID, CompletionHandler<void()>&&) override;
    void attachViewOverlayGraphicsLayer(WebCore::FrameIdentifier, WebCore::GraphicsLayer*) override;

    // IPC message handlers.
    void updateGeometry(const WebCore::IntSize&, CompletionHandler<void()>&&) override;
    void setDeviceScaleFactor(float, CompletionHandler<void()>&&) override;
    void dispatchAfterEnsuringDrawing(IPC::AsyncReplyID) override;
    Vector<IPC::AsyncReplyID> takePendingPresentationCallbacks() override;
    void dispatchPresentationCallbacks(Vector<IPC::AsyncReplyID>&&) override;

#if ENABLE(DAMAGE_TESTING)
    void resetDamageHistoryForTesting() override;
    void foreachRegionInDamageHistoryForTesting(NOESCAPE const Function<void(const WebCore::Region&)>&) const override;
    bool hasPendingRenderingUpdatesForTesting() const override;
#endif

#if PLATFORM(GTK)
    void didDiscardBackingStore() override;
    void adjustTransientZoom(double scale, WebCore::FloatPoint origin) override;
    void commitTransientZoom(double scale, WebCore::FloatPoint origin, CompletionHandler<void()>&&) override;
#endif

    void suspendPainting();
    void resumePainting();

    // Whether we're currently processing an UpdateGeometry message.
    bool m_inUpdateGeometry { false };

    // True after sending the 'enter compositing' messages
    bool m_compositingAccordingToProxyMessages { false };

    // When true, we maintain the layer tree in its current state by not leaving accelerated compositing mode
    // and not scheduling layer flushes.
    bool m_layerTreeStateIsFrozen { false };

    // Whether painting is suspended. We'll still keep track of the dirty region but we
    // won't paint until painting has resumed again.
    bool m_isPaintingSuspended { false };

    std::unique_ptr<FrameRenderer> m_renderer;

    bool m_supportsAsyncScrolling { true };

#if PLATFORM(GTK)
    bool m_transientZoom { false };
    WebCore::FloatPoint m_transientZoomInitialOrigin;
#endif

    Vector<IPC::AsyncReplyID> m_pendingAfterDrawCallbackIDs;
};

} // namespace WebKit

SPECIALIZE_TYPE_TRAITS_DRAWING_AREA(DrawingAreaCoordinatedGraphics, DrawingAreaType::CoordinatedGraphics)
