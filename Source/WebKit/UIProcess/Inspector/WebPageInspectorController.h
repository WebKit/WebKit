/*
 * Copyright (C) 2018 Apple Inc. All rights reserved.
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

#include "InspectorTargetProxy.h"
#include "ProvisionalPageProxy.h"
#include "RemoteSnapshotIdentifier.h"
#include "UIProcess/WebFrameProxy.h"
#include <JavaScriptCore/InspectorAgentRegistry.h>
#include <JavaScriptCore/InspectorTargetAgent.h>
#include <WebCore/DebuggerPauseSessionIdentifier.h>
#include <WebCore/EmulationOverrides.h>
#include <WebCore/FrameIdentifier.h>
#include <WebCore/PageIdentifier.h>
#include <WebCore/ProcessIdentifier.h>
#include <wtf/CheckedRef.h>
#include <wtf/CompletionHandler.h>
#include <wtf/Forward.h>
#include <wtf/Noncopyable.h>
#include <wtf/RetainPtr.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/text/WTFString.h>

#if PLATFORM(MAC)
#include <WebCore/InspectorOverlay.h>
#endif

#if PLATFORM(COCOA)
typedef struct CGImage* CGImageRef;
#endif

namespace Inspector {
class BackendDispatcher;
class FrontendChannel;
class FrontendRouter;
class ProxyingNetworkAgent;
class ProxyingPageAgent;
}

namespace WebKit {

class BrowsingContextGroup;
class DebuggerPauseCoordinator;
class InspectorBrowserAgent;
class ProvisionalPageProxy;
enum class ProvisionalLoadIsReplaced : bool;
enum class ShouldNotifyWebProcess : bool;
struct WebPageAgentContext;

class WebPageInspectorController {
    WTF_MAKE_TZONE_ALLOCATED(WebPageInspectorController);
    WTF_MAKE_NONCOPYABLE(WebPageInspectorController);
public:
    WebPageInspectorController(WebPageProxy&);
    ~WebPageInspectorController();

    void init();
    void pageClosed();

    bool hasLocalFrontend() const;
    bool hasFrontends() const;

    void frameDidPauseForDebugger(WebProcessProxy&, WebCore::FrameIdentifier);
    void frameDidContinueForDebugger(WebProcessProxy&, WebCore::FrameIdentifier);
    static void pageWasAddedToProcess(BrowsingContextGroup&, WebProcessProxy&, WebCore::PageIdentifier);
    void frameDidChangeProcess(WebCore::FrameIdentifier, WebCore::ProcessIdentifier newProcessID);
    void mainFrameDidStartProvisionalLoad();
    void mainFrameDidCommitLoad();
    void mainFrameProvisionalLoadDidEnd(ProvisionalLoadIsReplaced);
    bool isMainFrameNavigating() const { return m_isMainFrameNavigating; }
    void processDidTerminate(WebProcessProxy&);

    void connectFrontend(Inspector::FrontendChannel&, bool isAutomaticInspection = false, bool immediatelyPause = false);
    void disconnectFrontend(Inspector::FrontendChannel&);
    void disconnectAllFrontends();

    void dispatchMessageFromFrontend(const String& message);

#if ENABLE(REMOTE_INSPECTOR)
    void setIndicating(bool);
#endif

    void sendMessageToInspectorFrontend(const String& targetId, const String& message);

    bool shouldPauseLoadingForPage(const ProvisionalPageProxy&) const;
    void setContinueLoadingCallbackForPage(const ProvisionalPageProxy&, WTF::Function<void()>&&);
    bool shouldPauseLoadingForFrame(const ProvisionalFrameProxy&) const;
    void setContinueLoadingCallbackForFrame(const ProvisionalFrameProxy&, WTF::Function<void()>&&);

    void didCreateProvisionalPage(ProvisionalPageProxy&, WebCore::FrameIdentifier mainFrameID, WebProcessProxy& mainFrameProcess);
    void willDestroyProvisionalPage(const ProvisionalPageProxy&, WebCore::FrameIdentifier mainFrameID, WebCore::ProcessIdentifier mainFrameProcessID);
    void didCommitProvisionalPage(std::optional<WebCore::FrameIdentifier> oldMainFrameID, WebCore::ProcessIdentifier oldProcessID, WebCore::PageIdentifier oldWebPageID, WebCore::PageIdentifier newWebPageID, ShouldNotifyWebProcess);
    void didCreateFrame(WebFrameProxy&);
    void willDestroyFrame(const WebFrameProxy&);
    void didCreateProvisionalFrame(ProvisionalFrameProxy&);
    void willDestroyProvisionalFrame(const ProvisionalFrameProxy&);
    void didCommitProvisionalFrame(WebFrameProxy&, WebCore::ProcessIdentifier oldProcessID, WebCore::ProcessIdentifier newProcessID);
    // Each Vector holds the roots of the subtrees; the hooks cover every frame in them.
    void framesWillDetachForBackForwardCache(const Vector<Ref<WebFrameProxy>>&);
    void framesDidAttachFromBackForwardCache(const Vector<Ref<WebFrameProxy>>&);

    NODELETE InspectorBrowserAgent* enabledBrowserAgent() const;
    void setEnabledBrowserAgent(InspectorBrowserAgent*);

    void browserExtensionsEnabled(HashMap<String, String>&&);
    void browserExtensionsDisabled(HashSet<String>&&);

    bool isNetworkInstrumentationEnabled() const;
    bool isPageInstrumentationEnabled() const;
    Inspector::EmulationOverrides emulationOverrides() const;

    void setShowPaintRects(bool);
    // Owned by the UI process under Site Isolation, so it survives main-frame process swaps.
    void setShowRulers(bool);
    bool showRulers() const { return m_showRulers; }
    void pageTargetEmulatedMediaChanged(const String&, WebCore::ProcessIdentifier relayingProcess);

    void timelineRecordingChanged(bool active);
    void takeTimelineScreenshot(const WebCore::IntRect&, double timestamp, CompletionHandler<void()>&&);
#if PLATFORM(COCOA)
    void takeConsoleScreenshot(WebCore::FrameIdentifier, WebCore::ProcessIdentifier, String&& identifier, std::optional<WebCore::IntRect>&&);
#if ENABLE(GPU_PROCESS)
    void takeConsoleScreenshotOfNode(WebCore::FrameIdentifier, WebCore::ProcessIdentifier, String&& identifier, WebCore::FrameIdentifier rootFrameID, RemoteSnapshotIdentifier);
#endif
    void discardConsoleScreenshot(WebCore::ProcessIdentifier, const String& identifier);
#endif

    void disconnectFrameTargetForTesting(WebCore::FrameIdentifier);

    void debuggerPauseSessionDidChange(WebCore::DebuggerPauseSessionIdentifier, bool isPaused, const Vector<String>& stoppingTargetIDs);
#if PLATFORM(MAC)
    struct FrameHighlight {
        WebCore::ProcessIdentifier processID;
        UniqueRef<WebCore::InspectorOverlayHighlight> highlight;
    };
    using FrameHighlights = HashMap<WebCore::FrameIdentifier, FrameHighlight>;
    void setFrameHighlight(WebCore::FrameIdentifier, WebCore::ProcessIdentifier, WebCore::InspectorOverlayHighlight&&);
    void clearFrameHighlight(WebCore::FrameIdentifier);
    const FrameHighlights& frameHighlights() const LIFETIME_BOUND { return m_frameHighlights; }
    Vector<std::reference_wrapper<const WebCore::InspectorOverlayHighlight>> frameHighlightsForDrawing() const LIFETIME_BOUND;
    WebCore::InspectorOverlay::PageGeometry frameHighlightPageGeometry() const;

    // The page geometry the view last drew frame highlights against, so it can tell when to redraw, and tests can check it.
    const std::optional<WebCore::InspectorOverlay::PageGeometry>& drawnFrameHighlightPageGeometry() const LIFETIME_BOUND { return m_drawnFrameHighlightPageGeometry; }
    void setDrawnFrameHighlightPageGeometry(std::optional<WebCore::InspectorOverlay::PageGeometry>&& pageGeometry) { m_drawnFrameHighlightPageGeometry = WTF::move(pageGeometry); }
#endif

private:
    void browsingContextGroupPageWasAddedToProcess(WebProcessProxy&, WebCore::PageIdentifier);

    NODELETE WebPageAgentContext webPageAgentContext();
    void createLazyAgents();

    void addTarget(std::unique_ptr<InspectorTargetProxy>&&);
    void removeTarget(const String& targetId);

    bool shouldManageFrameTargets() const;

    static Vector<Ref<WebFrameProxy>> framesInSubtrees(const Vector<Ref<WebFrameProxy>>&);
    bool isInAttachedFrameTree(const WebFrameProxy&) const;
    void attachFrame(WebFrameProxy&);
    void detachFrame(WebFrameProxy&);

    void finishTimelineScreenshot();
    void sendTimelineScreenshotRecord(double timestamp, const String& imageData);
#if PLATFORM(COCOA)
    // The image of a console message that a frame's console keeps, so that a later frontend can get it.
    struct ConsoleScreenshot {
        String targetID;
        String identifier;
        std::optional<String> imageData; // Without a value while being taken. A null string if it could not be taken.
    };
    void addConsoleScreenshot(WebCore::FrameIdentifier, WebCore::ProcessIdentifier, const String& identifier);
    void encodeConsoleScreenshot(WebCore::ProcessIdentifier, const String& identifier, RetainPtr<CGImageRef>&&);
    void didTakeConsoleScreenshot(WebCore::ProcessIdentifier, const String& identifier, const String& imageData);
    void sendConsoleScreenshot(const ConsoleScreenshot&);
    void discardConsoleScreenshotsForTarget(const String& targetId);
#endif
#if PLATFORM(MAC)
    void clearFrameHighlightNotFromProcess(WebCore::FrameIdentifier, WebCore::ProcessIdentifier);
    void clearAllFrameHighlights();
    void frameHighlightsDidChange();
    void updateMainFrameRulerBars();
#endif

    const Ref<Inspector::FrontendRouter> m_frontendRouter;
    const Ref<Inspector::BackendDispatcher> m_backendDispatcher;
    Inspector::AgentRegistry m_agents;

    WeakRef<WebPageProxy> m_inspectedPage;

    CheckedPtr<Inspector::InspectorTargetAgent> m_targetAgent;
    HashMap<String, std::unique_ptr<InspectorTargetProxy>> m_targets;

    CheckedPtr<InspectorBrowserAgent> m_enabledBrowserAgent;
    const RefPtr<Inspector::ProxyingNetworkAgent> m_networkAgent;
    const RefPtr<Inspector::ProxyingPageAgent> m_pageAgent;

    bool m_didCreateLazyAgents { false };
    std::unique_ptr<DebuggerPauseCoordinator> m_debuggerPauseCoordinator;
    bool m_isMainFrameNavigating { false };

    bool m_isTimelineRecording { false };
#if PLATFORM(COCOA)
    uint64_t m_timelineScreenshotID { 0 };
    HashMap<WebCore::ProcessIdentifier, Vector<ConsoleScreenshot>> m_consoleScreenshots;
#endif
    CompletionHandler<void()> m_timelineScreenshotCompletionHandler;
    bool m_showRulers { false };
#if PLATFORM(MAC)
    FrameHighlights m_frameHighlights;
    std::optional<WebCore::InspectorOverlay::PageGeometry> m_drawnFrameHighlightPageGeometry;
    bool m_mainFrameRulerBarsSuppressed { false };
#endif
};

} // namespace WebKit
