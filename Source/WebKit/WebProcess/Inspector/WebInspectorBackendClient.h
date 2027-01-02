/*
 * Copyright (C) 2010, 2015 Apple Inc. All rights reserved.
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

#include <WebCore/InspectorBackendClient.h>
#include <WebCore/PageOverlay.h>
#include <wtf/HashSet.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakHashMap.h>

namespace WebCore {
class GraphicsContext;
class GraphicsLayer;
class IntRect;
class LocalFrame;
class Node;
class PageOverlay;
}

namespace WebKit {

class WebPage;
class RepaintIndicatorLayerClient;

class WebInspectorBackendClient : public WebCore::InspectorBackendClient, private WebCore::PageOverlayClient {
    WTF_MAKE_TZONE_ALLOCATED(WebInspectorBackendClient);
friend class RepaintIndicatorLayerClient;
public:
    WebInspectorBackendClient(WebPage*);
    virtual ~WebInspectorBackendClient();

private:
    // WebCore::InspectorBackendClient
    void inspectedPageDestroyed() override;
    void frontendCountChanged(unsigned) override;

    Inspector::FrontendChannel* openLocalFrontend(WebCore::PageInspectorController*) override;
    void bringFrontendToFront() override;
    void didResizeMainFrame(WebCore::LocalFrame*) override;

    void highlight() override;
    void hideHighlight() override;
    void highlightFrame(WebCore::LocalFrame&) override;
    void hideHighlightForFrame(WebCore::LocalFrame&) override;
    void setFrameHighlightsNeedDisplay() override;

#if PLATFORM(IOS_FAMILY)
    void showInspectorIndication() override;
    void hideInspectorIndication() override;

    void didSetSearchingForNode(bool) override;
#endif

    void elementSelectionChanged(bool) override;
    void timelineRecordingChanged(bool) override;
    void takeTimelineScreenshot(const WebCore::IntRect&, double timestamp, CompletionHandler<void()>&&) override;
#if PLATFORM(COCOA)
    bool canTakeConsoleScreenshot() const override;
    CompletionHandlerCallingScope takeConsoleScreenshot(WebCore::FrameIdentifier, const String& identifier, const std::optional<WebCore::IntRect>&) override;
#if ENABLE(GPU_PROCESS)
    CompletionHandlerCallingScope takeConsoleScreenshotOfNode(WebCore::FrameIdentifier, const String& identifier, WebCore::Node&) override;
#endif
#endif

    bool overridesShowPaintRects() const override { return true; }
    void setShowPaintRects(bool) override;
    bool ownsEmulatedMedia() const override;
    String emulatedMedia() const override;
    void setEmulatedMedia(const String&, EmulatedMediaRelay) override;
    void showPaintRect(const WebCore::FloatRect&) override;
    void showPaintRect(WebCore::LocalFrame&, const WebCore::FloatRect&) override;
    void willDestroyFrameOverlays(WebCore::LocalFrame&) override;

    void frameDebuggerDidPause(WebCore::FrameIdentifier) override;
    void frameDebuggerDidContinue(WebCore::FrameIdentifier) override;
    void debuggerDidPause() override;
    void inspectedFrameDestroyed(WebCore::LocalFrame&) override;
    unsigned paintRectCount() const override;
    Vector<WebCore::FloatQuad> highlightQuadsForLocalRootForTesting(WebCore::LocalFrame&) const override;

    void setDeveloperPreferenceOverride(WebCore::InspectorBackendClient::DeveloperPreference, std::optional<bool>) final;
#if ENABLE(INSPECTOR_NETWORK_THROTTLING)
    bool setEmulatedConditions(std::optional<uint64_t> bandwidthBytesPerSecond, Seconds latency) final;
#endif

    // PageOverlayClient
    void willMoveToPage(WebCore::PageOverlay&, WebCore::Page*) override;
    void didMoveToPage(WebCore::PageOverlay&, WebCore::Page*) override;
    void drawRect(WebCore::PageOverlay&, WebCore::GraphicsContext&, const WebCore::IntRect&) override;
    bool mouseEvent(WebCore::PageOverlay&, const WebCore::PlatformMouseEvent&) override;

    // The frame identifying the owning bucket comes from the layer client that fired (each bucket
    // has its own), so there is no scan over frames.
    void animationEndedForLayer(WebCore::LocalFrame*, const WebCore::GraphicsLayer*);

    WeakPtr<WebPage> m_page;

    WeakPtr<WebCore::PageOverlay> m_pageHighlightOverlay;

    // Frame highlight overlays, keyed by the frame that holds the state; each is hosted by that frame's
    // local root. Separate lifetimes from m_paintRectOverlays.
    WeakHashMap<WebCore::LocalFrame, RefPtr<WebCore::PageOverlay>> m_frameHighlightOverlays;

    RefPtr<WebCore::PageOverlay> ensureHighlightOverlayForFrame(WebCore::LocalFrame&);
    void releaseFrameOverlayContainerIfUnused(WebCore::LocalFrame& rootFrame);
    WebCore::LocalFrame* frameForHighlightOverlay(const WebCore::PageOverlay&) const;

    // Paint-rect overlays are per local root frame: under Site Isolation one process can host several
    // local roots, each with its own compositing tree, so each needs its own Document overlay.
    struct PaintRectOverlayForFrame {
        RefPtr<WebCore::PageOverlay> overlay;
        std::unique_ptr<RepaintIndicatorLayerClient> layerClient;
        HashSet<Ref<WebCore::GraphicsLayer>> layers;
    };
    PaintRectOverlayForFrame& ensurePaintRectOverlayForFrame(WebCore::LocalFrame&) LIFETIME_BOUND;

    WeakHashMap<WebCore::LocalFrame, PaintRectOverlayForFrame> m_paintRectOverlays;
};

} // namespace WebKit
