/*
 * Copyright (C) 2007-2024 Apple Inc. All rights reserved.
 * Copyright (C) 2011 Google Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/FloatQuad.h>
#include <WebCore/FrameIdentifier.h>
#include <optional>
#include <wtf/CompletionHandler.h>
#include <wtf/Forward.h>
#include <wtf/Seconds.h>

namespace Inspector {
class FrontendChannel;
}

namespace WebCore {

class FloatRect;
class IntRect;
class LocalFrame;
class Node;
class Page;
class PageInspectorController;

enum class InspectorBackendClientDeveloperPreference : uint8_t {
    PrivateClickMeasurementDebugModeEnabled,
    ITPDebugModeEnabled,
    MockCaptureDevicesEnabled,
    NeedsSiteSpecificQuirks,
};

class InspectorBackendClient {
public:
    virtual ~InspectorBackendClient() = default;

    virtual void inspectedPageDestroyed() = 0;
    virtual void frontendCountChanged(unsigned) { }

    virtual Inspector::FrontendChannel* openLocalFrontend(PageInspectorController*) = 0;
    virtual void bringFrontendToFront() = 0;
    virtual void didResizeMainFrame(LocalFrame*) { }

    virtual void highlight() = 0;
    virtual void hideHighlight() = 0;

    // Frame-scoped highlight overlays under Site Isolation; default to the page-wide versions.
    virtual void highlightFrame(LocalFrame&) { highlight(); }
    virtual void hideHighlightForFrame(LocalFrame&) { hideHighlight(); }

    virtual void setFrameHighlightsNeedDisplay() { }

    virtual void showInspectorIndication() { }
    virtual void hideInspectorIndication() { }

    virtual bool overridesShowPaintRects() const { return false; }
    virtual void setShowPaintRects(bool) { }
    // Under Site Isolation the client owns the page's Page.setEmulatedMedia override, so every process
    // hosting a frame of the page reads a single copy and InspectorPageAgent keeps none of its own.
    // setEmulatedMedia() stores the override and, with EmulatedMediaRelay::Yes, sends it to the other
    // processes. An empty string clears it.
    enum class EmulatedMediaRelay : bool { No, Yes };
    virtual bool ownsEmulatedMedia() const { return false; }
    virtual String emulatedMedia() const { return { }; }
    virtual void setEmulatedMedia(const String&, EmulatedMediaRelay) { }
    virtual void showPaintRect(const FloatRect&) { }
    // Frame-aware variant: draw the paint rect scoped to a specific local root frame (Site Isolation
    // per-frame overlays). Defaults to the frame-less version for clients that don't distinguish frames.
    virtual void showPaintRect(LocalFrame&, const FloatRect& rect) { showPaintRect(rect); }
    // Tear down any per-frame paint-rect overlay owned by a local root frame that is going away, so
    // it isn't retained past the frame's lifetime. No-op for clients without per-frame overlays.
    virtual void willDestroyFrameOverlays(LocalFrame&) { }
    // Called from ~LocalFrame while the frame's InstrumentingAgents are still alive, so a client can
    // release state registered on them.
    virtual void inspectedFrameDestroyed(LocalFrame&) { }

    virtual void frameDebuggerDidPause(FrameIdentifier) { }
    virtual void frameDebuggerDidContinue(FrameIdentifier) { }
    virtual void debuggerDidPause() { }
    virtual unsigned paintRectCount() const { return 0; }
    virtual Vector<FloatQuad> highlightQuadsForLocalRootForTesting(LocalFrame&) const { return { }; }
    virtual void didSetSearchingForNode(bool) { }
    virtual void elementSelectionChanged(bool) { }
    virtual void timelineRecordingChanged(bool) { }
    // Takes a Timeline screenshot that includes frames in other processes, and sends the record to
    // the frontend on behalf of the page. The completion handler runs once the screenshot is done.
    virtual void takeTimelineScreenshot(const IntRect&, double /* timestamp */, CompletionHandler<void()>&& completionHandler) { completionHandler(); }
    // Takes a console.screenshot() image that includes frames in other processes: of the rect, in the main frame's document
    // coordinates, or of the main frame's viewport without one. The image goes to the frontend on behalf of the frame, under
    // the identifier of the console message. The returned scope discards the image.
    virtual bool canTakeConsoleScreenshot() const { return false; }
    virtual CompletionHandlerCallingScope takeConsoleScreenshot(FrameIdentifier, const String& /* identifier */, const std::optional<IntRect>&) { return { }; }
    // The same for the image of a node that contains frames of other processes. Records the node before returning.
    virtual CompletionHandlerCallingScope takeConsoleScreenshotOfNode(FrameIdentifier, const String& /* identifier */, Node&) { return { }; }

    using DeveloperPreference = InspectorBackendClientDeveloperPreference;
    virtual void setDeveloperPreferenceOverride(DeveloperPreference, std::optional<bool>) { }

#if ENABLE(INSPECTOR_NETWORK_THROTTLING)
    virtual bool setEmulatedConditions(std::optional<uint64_t> /* bandwidthBytesPerSecond */, Seconds /* latency */) { return false; }
#endif
};

} // namespace WebCore
