/*
 * Copyright (C) 2010-2020 Apple Inc. All rights reserved.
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

#include "BackendResourceDataStore.h"
#include "Connection.h"
#include "MessageReceiver.h"
#include "RemoteSnapshotIdentifier.h"
#include <WebCore/DebuggerPauseSessionIdentifier.h>
#include <WebCore/FrameIdentifier.h>
#include <WebCore/HTTPHeaderMap.h>
#include <WebCore/InspectorBackendClient.h>
#include <WebCore/ResourceLoaderIdentifier.h>
#include <utility>
#include <wtf/HashMap.h>
#include <wtf/HashSet.h>
#include <wtf/Noncopyable.h>
#include <wtf/ThreadSafeRefCounted.h>
#include <wtf/text/AtomString.h>
#include <wtf/text/WTFString.h>

namespace WebCore {
class LocalFrame;
class Node;
struct Cookie;
}

namespace Inspector {
class EmulationManager;
struct EmulationOverrides;
struct FrameResourceData;
struct SearchMatch;
struct SearchResult;
}

namespace WebKit {

class FrameNetworkAgentProxy;
class PageAgentProxy;
class WebPage;

// IPC::Connection::Client publicly derives CanMakeThreadSafeCheckedPtr, which is the
// checked-pointer capability this class exposes. The base must be public so the
// CheckedRef<WebInspectorBackend> member in EmulationManager can reach
// increment/decrementCheckedPtrCount(); private inheritance hides them and fails to compile.
class WebInspectorBackend : public ThreadSafeRefCounted<WebInspectorBackend>, public IPC::Connection::Client {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(WebInspectorBackend);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(WebInspectorBackend);
public:
    static Ref<WebInspectorBackend> create(WebPage&);
    ~WebInspectorBackend();

    void ref() const final { ThreadSafeRefCounted::ref(); }
    void deref() const final { ThreadSafeRefCounted::deref(); }

    NODELETE WebPage* page() const;

    void updateDockingAvailability();

    // Implemented in generated WebInspectorBackendMessageReceiver.cpp
    void didReceiveMessage(IPC::Connection&, IPC::Decoder&) override;

    // IPC::Connection::Client
    void didClose(IPC::Connection&) override { close(); }
    void didReceiveInvalidMessage(IPC::Connection&, IPC::MessageName, const Vector<uint32_t>& indicesOfObjectsFailingDecoding) override { close(); }

    void show(CompletionHandler<void(bool success)>&&);
    void close();

    void canAttachWindow(bool& result);

    void showConsole();
    void showResources();

    void showMainResourceForFrame(WebCore::FrameIdentifier);

    void setAttached(bool attached) { m_attached = attached; }

    void evaluateScriptForTest(const String& script);

    void startPageProfiling();
    void stopPageProfiling();

    void startElementSelection();
    void stopElementSelection();
    void elementSelectionChanged(bool);
    bool isElementSelectionActive() const { return m_isElementSelectionActive; }
    void timelineRecordingChanged(bool);
    void takeTimelineScreenshot(const WebCore::IntRect&, double timestamp, CompletionHandler<void()>&&);
    void showPaintRectsChanged(bool);
    void pageTargetEmulatedMediaChanged(const String&);

    void setDeveloperPreferenceOverride(WebCore::InspectorBackendClient::DeveloperPreference, std::optional<bool>);
#if ENABLE(INSPECTOR_NETWORK_THROTTLING)
    void setEmulatedConditions(std::optional<uint64_t> bandwidthBytesPerSecond, Seconds latency);
#endif

    void enableNetworkInstrumentation();
    void disableNetworkInstrumentation();
    void getResponseBody(WebCore::ResourceLoaderIdentifier, CompletionHandler<void(std::expected<std::pair<String, bool>, String>&&)>&&);
    void getSerializedCertificate(WebCore::ResourceLoaderIdentifier, CompletionHandler<void(std::expected<String, String>&&)>&&);
    void loadResource(WebCore::FrameIdentifier, RefPtr<StringImpl>&& url, CompletionHandler<void(std::expected<std::tuple<String, String, int>, String>&&)>&&);
    void resolveWebSocket(uint64_t channelID, RefPtr<StringImpl>&& objectGroup, CompletionHandler<void(std::expected<String, String>&&)>&&);

    void setExtraHTTPHeaders(WebCore::HTTPHeaderMap&&);
    void setResourceCachingDisabled(bool);
    void setClearResourceDataOnNavigate(bool);

    void enablePageInstrumentation();
    void disablePageInstrumentation();

    void suspendForDebugger(WebCore::DebuggerPauseSessionIdentifier);
    void resumeFromDebugger(WebCore::DebuggerPauseSessionIdentifier);
    void getFrameResourceData(Vector<WebCore::FrameIdentifier>&& frameIDs, CompletionHandler<void(Vector<std::pair<WebCore::FrameIdentifier, Inspector::FrameResourceData>>&&)>&&);
    void getFrameCookies(Vector<WebCore::FrameIdentifier>&& frameIDs, CompletionHandler<void(Vector<WebCore::Cookie>&&)>&&);
    void getFrameResourceContent(WebCore::FrameIdentifier, RefPtr<StringImpl>&& url, CompletionHandler<void(String&& content, bool base64Encoded, String&& errorString)>&&);

    void searchInRequest(WebCore::ResourceLoaderIdentifier, RefPtr<StringImpl>&& query, bool caseSensitive, bool isRegex, CompletionHandler<void(Vector<Inspector::SearchMatch>&&, String&& errorString)>&&);
    void searchInFrameResource(WebCore::FrameIdentifier, RefPtr<StringImpl>&& url, RefPtr<StringImpl>&& query, bool caseSensitive, bool isRegex, CompletionHandler<void(Vector<Inspector::SearchMatch>&&, String&& errorString)>&&);
    void searchInFramesAndRequests(Vector<WebCore::FrameIdentifier>&& frameIDs, RefPtr<StringImpl>&& query, bool caseSensitive, bool isRegex, CompletionHandler<void(Vector<Inspector::SearchResult>&&)>&&);

    void snapshotNode(std::optional<WebCore::FrameIdentifier>, int nodeId, CompletionHandler<void(std::expected<String, String>&&)>&&);
    void snapshotNodeToRemoteSnapshot(std::optional<WebCore::FrameIdentifier>, int nodeId, RemoteSnapshotIdentifier, CompletionHandler<void(std::expected<void, String>&&)>&&);

    // Fan the paint-rects toggle and the bootstrap script out to every per-frame PageAgentProxy this process hosts.
    void setShowPaintRects(bool);
    void setBootstrapScript(const String&);

    void setSettingOverride(const String& setting, std::optional<bool>);

    // Apply the typed emulation overrides forwarded from the UIProcess InspectorBackendSyncState.
    // Only emulatedMedia is materialized today; it is applied through the EmulationManager so a
    // process joining under Site Isolation inherits the config.
    void setEmulationOverrides(Inspector::EmulationOverrides&&);

    Inspector::EmulationManager& emulationManager() LIFETIME_BOUND { return m_emulationManager.get(); }

    // Set up / tear down every per-frame instrumentation agent for a frame. Callers
    // don't need to know which agents are frame-scoped; each helper no-ops unless its
    // domain is enabled.
    void ensureInstrumentationForFrame(WebCore::LocalFrame&);
    void removeInstrumentationForFrame(WebCore::LocalFrame&);
    void removeInstrumentationForDestroyedFrame(WebCore::LocalFrame&);

    void setFrontendConnection(IPC::Connection::Handle&&);

    void disconnectFromPage();

private:
    friend class WebInspectorBackendClient;

    explicit WebInspectorBackend(WebPage&);

    bool canAttachWindow();

    // Called from WebInspectorBackendClient
    void openLocalInspectorFrontend();
    void closeFrontendConnection();
#if ENABLE(GPU_PROCESS)
    // Clamping scales a large node down, so that its bitmap stays within the image buffer limits.
    enum class ShouldClampSize : bool { No, Yes };
    static void recordNodeToRemoteSnapshot(WebPage&, WebCore::LocalFrame& rootFrame, WebCore::Node&, RemoteSnapshotIdentifier, ShouldClampSize, CompletionHandler<void(std::expected<void, String>&&)>&&);
#endif

    void bringToFront();

    void whenFrontendConnectionEstablished(Function<void(IPC::Connection&)>&&);

    void ensureNetworkInstrumentationForFrame(WebCore::LocalFrame&);
    void ensurePageInstrumentationForFrame(WebCore::LocalFrame&);

    void updateRemoteInstrumentation();
    void tearDownInstrumentation();

    WeakPtr<WebPage> m_page;

    // Owned eagerly (created in the ctor): the backend's lifetime is the manager's lifetime, and the
    // manager reaches the page back through this backend.
    const Ref<Inspector::EmulationManager> m_emulationManager;

    RefPtr<IPC::Connection> m_frontendConnection;
    Vector<Function<void(IPC::Connection&)>> m_frontendConnectionActions;

    bool m_attached { false };
    bool m_previousCanAttach { false };
    bool m_isElementSelectionActive { false };

    // Must outlive m_frameNetworkAgentProxies below: each proxy holds a reference to
    // m_extraRequestHeaders and reads it in willSendRequest.
    WebCore::HTTPHeaderMap m_extraRequestHeaders;
    bool m_resourceCachingDisabled { false };

    HashMap<WebCore::FrameIdentifier, std::unique_ptr<FrameNetworkAgentProxy>> m_frameNetworkAgentProxies;
    const UniqueRef<BackendResourceDataStore> m_resourceDataStore;
    bool m_networkInstrumentationEnabled { false };

    HashMap<WebCore::FrameIdentifier, std::unique_ptr<PageAgentProxy>> m_framePageAgentProxies;
    bool m_pageInstrumentationEnabled { false };
    bool m_hasRemoteInstrumentationConnection { false };

    // Latest paint-rects toggle and bootstrap script for this process, remembered so a proxy created later by
    // ensurePageInstrumentationForFrame starts in the correct state (the UIProcess replays state
    // only on the first (process, page) registration).
    bool m_showPaintRects { false };
    String m_bootstrapScript;
    HashSet<String> m_overriddenSettings;
};

} // namespace WebKit
