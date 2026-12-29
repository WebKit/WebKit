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

#if ENABLE(WEBDRIVER_BIDI)

#include "WebDriverBidiBackendDispatchers.h"
#include "WebDriverBidiFrontendDispatchers.h"
#include <WebCore/FetchOptionsDestination.h>
#include <WebCore/FrameIdentifier.h>
#include <WebCore/ProcessQualified.h>
#include <WebCore/ResourceLoaderIdentifier.h>
#include <WebCore/ResourceRequest.h>
#include <WebCore/ResourceResponse.h>
#include <wtf/HashMap.h>
#include <wtf/HashSet.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/UniqueRef.h>
#include <wtf/WallTime.h>
#include <wtf/WeakHashMap.h>
#include <wtf/WeakPtr.h>

namespace WebCore {
class NetworkLoadMetrics;
class ResourceError;
}

namespace WebKit {

class WebAutomationSession;
class WebFrameProxy;
class WebPageProxy;

class BidiNetworkAgent final : public Inspector::BidiNetworkBackendDispatcherHandler {
    WTF_MAKE_TZONE_ALLOCATED(BidiNetworkAgent);
public:
    BidiNetworkAgent(WebAutomationSession&, Inspector::BackendDispatcher&);
    ~BidiNetworkAgent() override;

    void didCreatePage(WebPageProxy&);
    void sessionWillEnd();

    // Loads of frames controlled by automation, as the WebContent process that makes them reports them, while a
    // subscription includes a network event. A load is identified by the process that started it and its identifier
    // there, which is also how network interception identifies it.
    // https://w3c.github.io/webdriver-bidi/#module-network
    void requestWillBeSent(WebFrameProxy&, WebCore::ScopedResourceLoaderIdentifier, const WebCore::ResourceRequest&, const WebCore::ResourceResponse& redirectResponse, std::optional<uint64_t> bodySize, WebCore::FetchOptionsDestination, const String& initiatorType, WallTime);
    // The rest of a load is reported whatever has happened to its frame since it was sent, since only a load that
    // was sent from a frame controlled by the session is known.
    void responseReceived(WebCore::ScopedResourceLoaderIdentifier, const WebCore::ResourceResponse&, WallTime);
    void loadFinished(WebCore::ScopedResourceLoaderIdentifier, const WebCore::NetworkLoadMetrics&, WallTime);
    void loadFailed(WebCore::ScopedResourceLoaderIdentifier, const WebCore::ResourceError&, WallTime);

    // Loads that will never be reported as complete: those of a closing page or of a process that has exited, and all
    // of them once no subscription includes a network event, since processes then stop reporting loads.
    void willClosePage(const WebPageProxy&);
    void webProcessDidTerminate(WebCore::ProcessIdentifier);
    void forgetRequests();

    // Inspector::BidiNetworkBackendDispatcherHandler methods.
    Inspector::CommandResult<void> setCacheBehavior(Inspector::Protocol::BidiNetwork::CacheBehavior, RefPtr<JSON::Array>&& optionalContexts) override;

private:
    // What the network events of a request need to know about it, from when it is sent until it completes.
    // Redirects keep the request, and its BiDi request id.
    struct RequestState {
        WTF_MAKE_STRUCT_TZONE_ALLOCATED(RequestState);

        String requestID;
        unsigned redirectCount { 0 };
        WebCore::ResourceRequest request;
        WallTime requestTime;
        std::optional<uint64_t> bodySize;
        WebCore::FetchOptionsDestination destination { WebCore::FetchOptionsDestination::EmptyString };
        String initiatorType;
        WebCore::FrameIdentifier frameID;
        WeakPtr<WebPageProxy> page;
        // The response of the current request, once it is received.
        std::optional<WebCore::ResourceResponse> response;
    };

    // Where a request's events go: the browsing context that made the request, if any, and the browsing
    // contexts whose subscriptions the events match.
    struct EventTarget {
        Inspector::Nullable<String> context;
        HashSet<String> subscriptionScope;
        String userContext;
    };
    EventTarget eventTargetForRequest(const RequestState&) const;

    Ref<Inspector::Protocol::BidiNetwork::RequestData> buildRequestData(const RequestState&, const WebCore::NetworkLoadMetrics* = nullptr) const;
    void emitBeforeRequestSent(const RequestState&);
    // Reports the response of a request that is redirected, before the redirected request is reported.
    void didRedirect(RequestState&, const WebCore::ResourceResponse& redirectResponse, WallTime);
    static Ref<Inspector::Protocol::BidiNetwork::ResponseData> buildResponseData(const WebCore::ResourceResponse&, const WebCore::NetworkLoadMetrics*);
    void emitResponseStarted(const RequestState&, const WebCore::ResourceResponse&, WallTime);
    void emitResponseCompleted(const RequestState&, const WebCore::ResourceResponse&, const WebCore::NetworkLoadMetrics*, WallTime);

    Inspector::Protocol::BidiNetwork::CacheBehavior cacheBehaviorForPage(const WebPageProxy&) const;
    void updateCacheBehavior(WebPageProxy&);

    WeakPtr<WebAutomationSession> m_session;
    const Ref<Inspector::BidiNetworkBackendDispatcher> m_networkDomainDispatcher;

    // As in the spec, the map only has the browsing contexts whose cache behavior differs from the default one.
    WeakHashMap<WebPageProxy, Inspector::Protocol::BidiNetwork::CacheBehavior> m_cacheBehaviorsForBrowsingContexts;
    Inspector::Protocol::BidiNetwork::CacheBehavior m_defaultCacheBehavior { Inspector::Protocol::BidiNetwork::CacheBehavior::Default };

    HashMap<WebCore::ScopedResourceLoaderIdentifier, UniqueRef<RequestState>> m_requests;
};

} // namespace WebKit

#endif // ENABLE(WEBDRIVER_BIDI)
