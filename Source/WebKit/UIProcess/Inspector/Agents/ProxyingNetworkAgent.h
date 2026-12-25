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

#include "InstrumentedFrameRecord.h"
#include "MessageReceiver.h"
#include "Untrusted.h"
#include "WebPageInspectorAgentBase.h"
#include <JavaScriptCore/InspectorBackendDispatchers.h>
#include <JavaScriptCore/InspectorFrontendDispatchers.h>
#include <WebCore/FrameIdentifier.h>
#include <WebCore/HTTPHeaderMap.h>
#include <WebCore/InspectorResourceType.h>
#include <WebCore/InspectorResourceUtilities.h>
#include <WebCore/NavigationIdentifier.h>
#include <WebCore/NetworkInterception.h>
#include <WebCore/PageIdentifier.h>
#include <WebCore/ProcessIdentifier.h>
#include <WebCore/ResourceLoaderIdentifier.h>
#include <WebCore/ResourceRequest.h>
#include <WebCore/ResourceResponse.h>
#include <optional>
#include <wtf/CheckedPtr.h>
#include <wtf/CompletionHandler.h>
#include <wtf/Forward.h>
#include <wtf/HashMap.h>
#include <wtf/JSONValues.h>
#include <wtf/MonotonicTime.h>
#include <wtf/RefCounted.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/text/StringHash.h>

namespace WebCore {
class NetworkLoadMetrics;
}

namespace WebKit {
class ProvisionalFrameProxy;
class ProvisionalPageProxy;
class WebFrameProxy;
class WebProcessProxy;
}

namespace Inspector {

using ResourceID = WebCore::ScopedResourceLoaderIdentifier;
using FrameID = WebCore::FrameIdentifier;

class ProxyingNetworkAgent : public RefCounted<ProxyingNetworkAgent>, public WebKit::InspectorAgentBase, public NetworkBackendDispatcherHandler, public IPC::MessageReceiver, public CanMakeCheckedPtr<ProxyingNetworkAgent> {
    WTF_MAKE_TZONE_ALLOCATED(ProxyingNetworkAgent);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(ProxyingNetworkAgent);
    WTF_MAKE_NONCOPYABLE(ProxyingNetworkAgent);
public:
    OVERRIDE_ABSTRACT_CAN_MAKE_CHECKEDPTR(CanMakeCheckedPtr);

    ProxyingNetworkAgent(WebKit::WebPageAgentContext&);
    ~ProxyingNetworkAgent() override;

    // RefCounted
    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

    // InspectorAgentBase
    void didCreateFrontendAndBackend() final;
    void willDestroyFrontendAndBackend(DisconnectReason) final;

    bool isEnabled() const { return m_enabled; }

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

    // Returns the requestId of the load that redirectingProcessID performs for this navigation, and lets
    // targetProcessID, and no other process, continue it once.
    String continuedRequestIdentifierForRedirect(WebCore::NavigationIdentifier, std::optional<WebCore::ProcessIdentifier> redirectingProcessID, WebCore::ProcessIdentifier targetProcessID);
    // A load handed to a process fails when that process can no longer report it.
    void didDiscardProvisionalLoad(WebCore::NavigationIdentifier, WebCore::ProcessIdentifier);
    void willDestroyFrame(WebCore::FrameIdentifier);

    void processDidTerminate(WebKit::WebProcessProxy&);

    // NetworkBackendDispatcherHandler
    CommandResult<void> enable() final;
    CommandResult<void> disable() final;
    CommandResult<void> setExtraHTTPHeaders(Ref<JSON::Object>&&) final;
    void getResponseBody(const Protocol::Network::RequestId&, Ref<GetResponseBodyCallback>&&) final;
    CommandResult<void> setResourceCachingDisabled(bool) final;
    CommandResult<void> setClearResourceDataOnNavigate(bool) final;
    void loadResource(const Protocol::Network::FrameId&, const String& url, Ref<LoadResourceCallback>&&) final;
    void getSerializedCertificate(const Protocol::Network::RequestId&, Ref<GetSerializedCertificateCallback>&&) final;
    void resolveWebSocket(const Protocol::Network::RequestId&, const String& objectGroup, Ref<ResolveWebSocketCallback>&&) final;
    void setInterceptionEnabled(bool, Ref<SetInterceptionEnabledCallback>&&) final;
    void addInterception(const String& url, Protocol::Network::NetworkStage, std::optional<bool>&& caseSensitive, std::optional<bool>&& isRegex, Ref<AddInterceptionCallback>&&) final;
    void removeInterception(const String& url, Protocol::Network::NetworkStage, std::optional<bool>&& caseSensitive, std::optional<bool>&& isRegex, Ref<RemoveInterceptionCallback>&&) final;
    CommandResult<void> interceptContinue(const Protocol::Network::RequestId&, Protocol::Network::NetworkStage) final;
    CommandResult<void> interceptWithRequest(const Protocol::Network::RequestId&, const String& url, const String& method, RefPtr<JSON::Object>&& headers, const String& postData) final;
    CommandResult<void> interceptWithResponse(const Protocol::Network::RequestId&, const String& content, bool base64Encoded, const String& mimeType, std::optional<int>&& status, const String& statusText, RefPtr<JSON::Object>&& headers) final;
    CommandResult<void> interceptRequestWithResponse(const Protocol::Network::RequestId&, const String& content, bool base64Encoded, const String& mimeType, int status, const String& statusText, Ref<JSON::Object>&& headers) final;
    CommandResult<void> interceptRequestWithError(const Protocol::Network::RequestId&, Protocol::Network::ResourceErrorType) final;
#if ENABLE(INSPECTOR_NETWORK_THROTTLING)
    CommandResult<void> setEmulatedConditions(std::optional<int>&& bandwidth, std::optional<int>&& latency) final;
#endif

private:
    // Reference counted per (process, page): one message receiver and one Enable/Disable message per key.
    void enableInstrumentationForProcess(WebKit::WebProcessProxy&, WebCore::PageIdentifier);
    void disableInstrumentationForProcess(WebKit::WebProcessProxy&, WebCore::PageIdentifier, WebKit::ShouldNotifyWebProcess);
    void didRemoveLastRegistrationForProcess(WebCore::ProcessIdentifier);

    // Unlike WebPageProxy::forEachWebContentProcess(), this includes a registered provisional page, so use it to
    // send state that enableInstrumentationForProcess() replays.
    void forEachInstrumentedProcess(NOESCAPE const Function<void(WebKit::WebProcessProxy&, WebCore::PageIdentifier)>&);

    // IPC::MessageReceiver
    void didReceiveMessage(IPC::Connection&, IPC::Decoder&) override;

    // IPC message handlers from WebProcess FrameNetworkAgentProxy
    void requestWillBeSent(IPC::Connection&, ResourceID, FrameID, const String& loaderId, const String& targetID, const String& documentURL, const WebCore::ResourceRequest&, const RequestExtras&, std::optional<WebCore::ResourceResponse>&&, ResourceType, double timestamp, double walltime, InitiatorData&&);
    void responseReceived(IPC::Connection&, ResourceID, FrameID, const String& loaderId, const WebCore::ResourceResponse&, ResourceType, double timestamp, std::optional<MonotonicTime> resourceLoadStartTime);
    void dataReceived(IPC::Connection&, ResourceID, int dataLength, int encodedDataLength, double timestamp);
    void loadingFinished(IPC::Connection&, ResourceID, double timestamp, const String& sourceMapURL, WebCore::NetworkLoadMetrics&&);
    void loadingFailed(IPC::Connection&, ResourceID, double timestamp, const String& errorText, bool canceled);
    void requestServedFromMemoryCache(IPC::Connection&, ResourceID, FrameID, const String& loaderId, const String& documentURL, IPC::Untrusted<URL>&&, const WebCore::ResourceResponse&, ResourceType, const String& sourceMapURL, uint64_t bodySize, double timestamp, InitiatorData&&);
    void requestIntercepted(IPC::Connection&, ResourceID, const WebCore::ResourceRequest&);
    void responseIntercepted(IPC::Connection&, ResourceID, const WebCore::ResourceResponse&);

    void updateInterceptPatterns(CompletionHandler<void()>&& = [] { });
    CommandResult<void> resolveInterception(const Protocol::Network::RequestId&, NetworkInterceptionPhase, NetworkInterceptionResolution&&);
    void continuePendingInterceptions();

    void webSocketCreated(IPC::Connection&, WebCore::ProcessIdentifier, uint64_t channelID, FrameID, const String& loaderId, const String& requestURL);
    void webSocketWillSendHandshakeRequest(IPC::Connection&, WebCore::ProcessIdentifier, uint64_t channelID, double timestamp, double walltime, const WebCore::HTTPHeaderMap&);
    void webSocketHandshakeResponseReceived(IPC::Connection&, WebCore::ProcessIdentifier, uint64_t channelID, double timestamp, int statusCode, const String& statusText, const WebCore::HTTPHeaderMap&);
    void webSocketFrameReceived(IPC::Connection&, WebCore::ProcessIdentifier, uint64_t channelID, double timestamp, int opcode, bool mask, const String& payloadData, uint64_t payloadLength);
    void webSocketFrameSent(IPC::Connection&, WebCore::ProcessIdentifier, uint64_t channelID, double timestamp, int opcode, bool mask, const String& payloadData, uint64_t payloadLength);
    void webSocketFrameError(IPC::Connection&, WebCore::ProcessIdentifier, uint64_t channelID, double timestamp, const String& errorMessage);
    void webSocketClosed(IPC::Connection&, WebCore::ProcessIdentifier, uint64_t channelID, double timestamp);

    using WebSocketKey = std::pair<WebCore::ProcessIdentifier, uint64_t>;
    struct OpenWebSocket {
        WebCore::FrameIdentifier frameID;
        bool didSendHandshakeRequest { false };
    };
    void closeWebSocketsMatching(NOESCAPE const Function<bool(const WebSocketKey&, const OpenWebSocket&)>&);
    void closeWebSocketsForFrame(WebCore::ProcessIdentifier, WebCore::FrameIdentifier);
    void closeWebSocketsForProcess(WebCore::ProcessIdentifier);

    // A redirected load handed to a process that has not reported it yet.
    struct RequestIdHandoff {
        String requestId;
        WebCore::ProcessIdentifier processID;
        WebCore::FrameIdentifier frameID;
    };
    void failRequestIdHandoffsMatching(NOESCAPE const Function<bool(const String& loaderId, const RequestIdHandoff&)>&);

    void removeAllRegisteredReceivers();

    String requestIdForResource(ResourceID) const;
    std::optional<ResourceID> resourceForRequestId(const Protocol::Network::RequestId&) const;

    const UniqueRef<NetworkFrontendDispatcher> m_frontendDispatcher;
    const Ref<NetworkBackendDispatcher> m_backendDispatcher;
    WeakRef<WebKit::WebPageProxy> m_inspectedPage;

    bool m_enabled { false };
    HashMap<std::pair<WebCore::ProcessIdentifier, WebCore::PageIdentifier>, unsigned> m_instrumentedProcessPageCounts;
    InstrumentedFrameRecord m_frameRecord;

    WebCore::HTTPHeaderMap m_extraRequestHeaders;
    bool m_resourceCachingDisabled { false };
    bool m_clearResourceDataOnNavigate { true };

    // Web Inspector's interception state. The page's interception authority holds the patterns
    // only while interception is enabled (WebPageProxy::setNetworkInterceptPatterns).
    bool m_interceptionEnabled { false };
    Vector<InterceptPattern> m_interceptPatterns;
    // Loads paused for Web Inspector, by protocol request id, each waiting in the process that
    // started it.
    HashMap<String, ResourceID> m_pendingInterceptRequests;
    HashMap<String, ResourceID> m_pendingInterceptResponses;

    HashMap<WebSocketKey, OpenWebSocket> m_openWebSockets;

    // A redirect can make a document load continue in another process, where its ResourceLoader has another
    // identifier. Like InspectorNetworkAgent, report the whole load under the requestId of its first request.
    struct DocumentLoad {
        String loaderId;
        String requestId;
        WebCore::FrameIdentifier frameID;
    };
    HashMap<ResourceID, DocumentLoad> m_activeDocumentLoads;
    // By loaderId.
    HashMap<String, RequestIdHandoff> m_pendingRequestIdHandoffs;
    // Maps a continued requestId to the ResourceID of the process that currently owns the load, for commands
    // routed by requestId (getResponseBody, getSerializedCertificate).
    HashMap<String, ResourceID> m_resourcesForContinuedDocumentRequestIds;

    // Pin each instrumented WebProcessProxy alive while we hold an IPC message
    // receiver registration on it. Without this, the process can be destructed
    // before ~ProxyingNetworkAgent runs, leaving the receiver registered against
    // a map that has already gone away. The receiver's m_messageReceiverMapCount
    // then stays nonzero and ~MessageReceiver fires its debug ASSERT.
    HashMap<WebCore::ProcessIdentifier, Ref<WebKit::WebProcessProxy>> m_pinnedInstrumentedProcesses;
};

} // namespace Inspector
