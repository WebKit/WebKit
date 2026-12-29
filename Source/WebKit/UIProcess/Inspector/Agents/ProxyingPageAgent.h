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

#pragma once

#include "InspectorBackendSyncState.h"
#include "InstrumentedFrameRecord.h"
#include "MessageReceiver.h"
#include "Untrusted.h"
#include "WebPageInspectorAgentBase.h"
#include <JavaScriptCore/InspectorBackendDispatchers.h>
#include <JavaScriptCore/InspectorFrontendDispatchers.h>
#include <WebCore/FrameIdentifier.h>
#include <WebCore/InspectorResourceUtilities.h>
#include <WebCore/PageIdentifier.h>
#include <WebCore/ProcessIdentifier.h>
#include <WebCore/SecurityOriginData.h>
#include <optional>
#include <wtf/CheckedPtr.h>
#include <wtf/HashMap.h>
#include <wtf/RefCounted.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/URL.h>
#include <wtf/text/WTFString.h>

namespace WebKit {
class ProvisionalFrameProxy;
class ProvisionalPageProxy;
class WebFrameProxy;
class WebProcessProxy;
}

namespace Inspector {

class ProxyingPageAgent final : public RefCounted<ProxyingPageAgent>, public WebKit::InspectorAgentBase, public PageBackendDispatcherHandler, public IPC::MessageReceiver, public CanMakeCheckedPtr<ProxyingPageAgent> {
    WTF_MAKE_NONCOPYABLE(ProxyingPageAgent);
    WTF_MAKE_TZONE_ALLOCATED(ProxyingPageAgent);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(ProxyingPageAgent);
public:
    OVERRIDE_ABSTRACT_CAN_MAKE_CHECKEDPTR(CanMakeCheckedPtr);

    ProxyingPageAgent(WebKit::WebPageAgentContext&);
    ~ProxyingPageAgent();

    // RefCounted
    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

    // InspectorAgentBase
    void didCreateFrontendAndBackend() override;
    void willDestroyFrontendAndBackend(DisconnectReason) override;

    bool isEnabled() const { return m_enabled; }
    const Inspector::EmulationOverrides& emulationOverrides() const { return m_syncState.overrides(); }
    // Page-target writers: a page-target Page.setEmulatedMedia, relayed from the main-frame process, which already
    // applied it, so it is sent to every other instrumented process. Web Inspector sets emulated media with this agent's
    // own setEmulatedMedia() once there are frame targets (and replays the Print Styles toggle then), so only other
    // page-target clients use this path.
    void pageTargetEmulatedMediaChanged(const String&, WebCore::ProcessIdentifier relayingProcess);

    // Each frame in the page's attached frame tree holds a registration for its document, and one for its provisional
    // frame if it has one. Registering does nothing while the agent is disabled.
    void registerFrame(WebKit::WebFrameProxy&);
    void registerProvisionalFrame(const WebKit::ProvisionalFrameProxy&);
    // A provisional page's registration is its main frame's provisional frame registration.
    void registerProvisionalPage(const WebKit::ProvisionalPageProxy&);
    void unregisterProvisionalPage(const WebKit::ProvisionalPageProxy&);
    // Returns whether the frame held that registration. WebContent is not told when the registration's key is closedPage,
    // a WebPage that was closed.
    bool unregisterFrame(WebCore::FrameIdentifier, IsProvisionalFrame, std::optional<InstrumentedFrameRecord::Key> closedPage = std::nullopt);
    // The provisional frame's registration replaces the frame's old one.
    void didCommitProvisionalFrame(WebCore::FrameIdentifier);
    Vector<WebCore::FrameIdentifier> registeredFrameIDs() const { return m_frameRecord.frameIDs(); }

    void processDidTerminate(WebKit::WebProcessProxy&);

    // Unlike the WebContent-process frameDetached IPC, which also fires on a process swap, a WebFrameProxy is destroyed
    // only when the frame is removed. Nothing is sent for a frame outside the attached frame tree, such as a frame of a
    // document in the back/forward cache.
    void frameDestroyed(WebCore::FrameIdentifier);

    void frameCreated(WebKit::WebFrameProxy&);
    void provisionalFrameCreated(WebKit::WebFrameProxy&, WebCore::ProcessIdentifier);

    // Retires the protocol ID the frame had in the process it left (the hosting process is part of the ID).
    void frameSwappedOutOfProcess(WebCore::FrameIdentifier, WebCore::ProcessIdentifier oldProcessID);

    // The document request of a discarded provisional load may have made the frontend create a frame under the protocol ID
    // the frame has in that process, and nothing will commit under it now. Sent only while the Page agent is enabled, like any Page event.
    void provisionalFrameDiscarded(WebCore::FrameIdentifier, WebCore::ProcessIdentifier);

    // PageBackendDispatcherHandler
    CommandResult<void> enable() final;
    CommandResult<void> disable() final;
    CommandResult<void> reload(std::optional<bool>&& ignoreCache, std::optional<bool>&& revalidateAllResources) final;
    void overrideUserAgent(const String&, Ref<OverrideUserAgentCallback>&&) final;
    CommandResult<void> overrideSetting(Protocol::Page::Setting, std::optional<bool>&& value) final;
    void overrideUserPreference(Protocol::Page::UserPreferenceName, std::optional<Protocol::Page::UserPreferenceValue>&&, Ref<OverrideUserPreferenceCallback>&&) final;
    CommandResult<Ref<JSON::ArrayOf<Protocol::Page::Cookie>>> getCookies() final;
    CommandResult<void> setCookie(Ref<JSON::Object>&&, std::optional<bool>&& shouldPartition) final;
    CommandResult<void> deleteCookie(const String& cookieName, const String& url) final;
    void getResourceTree(Ref<GetResourceTreeCallback>&&) final;
    void getResourceContent(const Protocol::Network::FrameId&, const String& url, Ref<GetResourceContentCallback>&&) final;
    CommandResult<void> setBootstrapScript(const String& source) final;
    void searchInResource(const Protocol::Network::FrameId&, const String& url, const String& query, std::optional<bool>&& caseSensitive, std::optional<bool>&& isRegex, const Protocol::Network::RequestId&, Ref<SearchInResourceCallback>&&) final;
    void searchInResources(const String&, std::optional<bool>&& caseSensitive, std::optional<bool>&& isRegex, Ref<SearchInResourcesCallback>&&) final;
    CommandResult<void> setShowRulers(bool) final;
    CommandResult<void> setShowPaintRects(bool) final;
    CommandResult<void> setEmulatedMedia(const String&) final;
    void snapshotNode(Protocol::DOM::NodeId, const String& targetId, Ref<SnapshotNodeCallback>&&) final;
    void snapshotRect(int x, int y, int width, int height, Protocol::Page::CoordinateSystem, std::optional<double>&& scale, std::optional<Protocol::GenericTypes::ImageFormat>&&, std::optional<int>&& quality, Ref<SnapshotRectCallback>&&) final;
#if ENABLE(WEB_ARCHIVE) && USE(CF)
    void archive(Ref<ArchiveCallback>&&) final;
#endif
#if !PLATFORM(COCOA)
    CommandResult<void> setScreenSizeOverride(std::optional<int>&& width, std::optional<int>&& height) final;
#endif

private:
    // IPC::MessageReceiver
    void didReceiveMessage(IPC::Connection&, IPC::Decoder&) override;

    // Reference counted per (process, page): one message receiver and one Enable/Disable message per key.
    void enableInstrumentationForProcess(WebKit::WebProcessProxy&, WebCore::PageIdentifier);
    void disableInstrumentationForProcess(WebKit::WebProcessProxy&, WebCore::PageIdentifier, WebKit::ShouldNotifyWebProcess);

    // IPC message handlers from WebProcess PageAgentProxy
    void frameNavigated(IPC::Connection&, WebCore::FrameIdentifier, IPC::Untrusted<URL>&&, const String& mimeType, IPC::Untrusted<WebCore::SecurityOriginData>&&, std::optional<WebCore::FrameIdentifier> parentFrameID, const String& name, const String& loaderId);
    void domContentEventFired(double timestamp, WebCore::FrameIdentifier);
    void loadEventFired(double timestamp, WebCore::FrameIdentifier);
    void frameDetached(WebCore::FrameIdentifier);
    void navigatedWithinDocument(IPC::Connection&, WebCore::FrameIdentifier, IPC::Untrusted<URL>&&, IPC::Untrusted<URL>&& baseURL);

    void removeAllRegisteredReceivers();

    // Store the override, then send it to every instrumented process except skippedProcess.
    void applyEmulatedMedia(const String&, std::optional<WebCore::ProcessIdentifier> skippedProcess);

    // Use this, not WebPageProxy::forEachWebContentProcess(): that misses registered processes the page has swapped out of, and
    // includes processes holding only a remote page that were never registered, so state sent there outlives disable().
    void forEachInstrumentedProcess(NOESCAPE const Function<void(WebKit::WebProcessProxy&, WebCore::PageIdentifier)>&);

    Ref<Protocol::Page::FrameResourceTree> buildFrameTree(const WebKit::WebFrameProxy&, const String* parentProtocolId, const HashMap<WebCore::FrameIdentifier, FrameResourceData>& resourcesByFrame) const;

    const UniqueRef<PageFrontendDispatcher> m_frontendDispatcher;
    const Ref<PageBackendDispatcher> m_backendDispatcher;
    WeakRef<WebKit::WebPageProxy> m_inspectedPage;

    bool m_enabled { false };
    HashMap<std::pair<WebCore::ProcessIdentifier, WebCore::PageIdentifier>, unsigned> m_instrumentedProcessPageCounts;
    InstrumentedFrameRecord m_frameRecord;

    // Latest paint-rects toggle, bootstrap script and setting overrides, sent to every instrumented process and replayed
    // to any process that registers later (e.g. a cross-origin navigation spawns a new one).
    bool m_showPaintRects { false };
    String m_bootstrapScript;
    HashMap<String, bool> m_settingOverrides;

    // The page's emulation overrides: sent to every instrumented process, and to each process that registers later.
    InspectorBackendSyncState m_syncState;

    // The main-frame process that relayed a page-target override since the last disable(). It can hold a value this
    // replica does not (a relayed media type other than "", "screen" or "print" is stored as a clear), so
    // setEmulatedMedia() sends it the stored overrides even when they did not change, if it still hosts the main frame.
    std::optional<WebCore::ProcessIdentifier> m_mainFrameProcessWithEmulatedMedia;

    // Pin each instrumented WebProcessProxy alive while we hold an IPC message
    // receiver registration on it. Without this, the process can be destructed
    // before ~ProxyingPageAgent runs, leaving the receiver registered against a
    // map that has already gone away. The receiver's m_messageReceiverMapCount
    // then stays nonzero and ~MessageReceiver fires its debug ASSERT.
    HashMap<WebCore::ProcessIdentifier, Ref<WebKit::WebProcessProxy>> m_pinnedInstrumentedProcesses;

    // Per-frame committed document info, cached from the cross-process frameNavigated
    // events. buildFrameTree() prefers this over the inspectedPage's WebFrameProxy state
    // when it matches the frame's current process, and clears stale entries on process swap.
    // See webkit.org/b/308896.
    struct CachedFrameDocumentInfo {
        WebCore::ProcessIdentifier processID;
        URL url;
        String mimeType;
        WebCore::SecurityOriginData securityOrigin;
        String loaderId;
    };
    HashMap<WebCore::FrameIdentifier, CachedFrameDocumentInfo> m_cachedFrameDocumentInfo;
};

} // namespace Inspector
