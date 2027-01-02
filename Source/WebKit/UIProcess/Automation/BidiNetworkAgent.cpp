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

#include "config.h"
#include "BidiNetworkAgent.h"

#if ENABLE(WEBDRIVER_BIDI)

#include "BidiBrowserAgent.h"
#include "BidiEventNames.h"
#include "WebAutomationSession.h"
#include "WebAutomationSessionMacros.h"
#include "WebDriverBidiProcessor.h"
#include "WebFrameProxy.h"
#include "WebPageProxy.h"
#include <WebCore/NetworkLoadMetrics.h>
#include <WebCore/ResourceError.h>
#include <WebCore/ResourceResponse.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebKit {

using namespace Inspector;
using CacheBehavior = Inspector::Protocol::BidiNetwork::CacheBehavior;

WTF_MAKE_TZONE_ALLOCATED_IMPL(BidiNetworkAgent);
WTF_MAKE_STRUCT_TZONE_ALLOCATED_IMPL(BidiNetworkAgent::RequestState);

BidiNetworkAgent::BidiNetworkAgent(WebAutomationSession& session, BackendDispatcher& backendDispatcher)
    : m_session(session)
    , m_networkDomainDispatcher(BidiNetworkBackendDispatcher::create(backendDispatcher, this))
{
}

BidiNetworkAgent::~BidiNetworkAgent() = default;

void BidiNetworkAgent::didCreatePage(WebPageProxy& page)
{
    updateCacheBehavior(page);
}

void BidiNetworkAgent::sessionWillEnd()
{
    // https://w3c.github.io/webdriver-bidi/#cleanup-remote-end-state
    m_defaultCacheBehavior = CacheBehavior::Default;
    m_cacheBehaviorsForBrowsingContexts.clear();
    m_requests.clear();

    if (RefPtr session = m_session) {
        for (Ref page : session->pagesControlledByAutomation())
            updateCacheBehavior(page);
    }
}

CacheBehavior BidiNetworkAgent::cacheBehaviorForPage(const WebPageProxy& page) const
{
    // https://w3c.github.io/webdriver-bidi/#navigable-cache-behavior
    return m_cacheBehaviorsForBrowsingContexts.getOptional(page).value_or(m_defaultCacheBehavior);
}

void BidiNetworkAgent::updateCacheBehavior(WebPageProxy& page)
{
    // Bypassing uses the same mechanism as Web Inspector's "Disable Caches": every load in the page's frames
    // ignores the memory cache and the HTTP cache, and the page doesn't go into the back/forward cache.
    page.setResourceCachingDisabledByAutomation(cacheBehaviorForPage(page) == CacheBehavior::Bypass);
}

CommandResult<void> BidiNetworkAgent::setCacheBehavior(CacheBehavior cacheBehavior, RefPtr<JSON::Array>&& optionalContextsMoveIn)
{
    const RefPtr optionalContexts = WTF::move(optionalContextsMoveIn);
    // https://w3c.github.io/webdriver-bidi/#command-network-setCacheBehavior
    RefPtr session = m_session;
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    if (!optionalContexts) {
        m_defaultCacheBehavior = cacheBehavior;
        m_cacheBehaviorsForBrowsingContexts.clear();
        for (Ref page : session->pagesControlledByAutomation())
            updateCacheBehavior(page);
        return { };
    }

    auto pages = session->pagesForTopLevelBrowsingContexts(*optionalContexts);
    if (!pages)
        return makeUnexpected(pages.error().toProtocolString().releaseImpl());

    for (Ref page : *pages) {
        if (cacheBehavior == m_defaultCacheBehavior)
            m_cacheBehaviorsForBrowsingContexts.remove(page.get());
        else
            m_cacheBehaviorsForBrowsingContexts.set(page.get(), cacheBehavior);
        updateCacheBehavior(page);
    }
    return { };
}

// MARK: Network events.

// https://fetch.spec.whatwg.org/#concept-request-destination
static RefPtr<StringImpl> destinationString(WebCore::FetchOptionsDestination destination)
{
    using Destination = WebCore::FetchOptionsDestination;
    switch (destination) {
    case Destination::EmptyString:
    case Destination::CompressionDictionary:
        return StringImpl::emptySingleton();
    case Destination::Audio:
        return "audio"_si;
    case Destination::Audioworklet:
        return "audioworklet"_si;
    case Destination::Document:
        return "document"_si;
    case Destination::Embed:
        return "embed"_si;
    case Destination::Environmentmap:
        return "environmentmap"_si;
    case Destination::Font:
        return "font"_si;
    case Destination::Iframe:
        return "iframe"_si;
    case Destination::Image:
        return "image"_si;
    case Destination::Json:
        return "json"_si;
    case Destination::Manifest:
        return "manifest"_si;
    case Destination::Model:
        return "model"_si;
    case Destination::Object:
        return "object"_si;
    case Destination::Paintworklet:
        return "paintworklet"_si;
    case Destination::Report:
        return "report"_si;
    case Destination::Script:
        return "script"_si;
    case Destination::Serviceworker:
        return "serviceworker"_si;
    case Destination::Sharedworker:
        return "sharedworker"_si;
    case Destination::Speculationrules:
        return "speculationrules"_si;
    case Destination::Style:
        return "style"_si;
    case Destination::Text:
        return "text"_si;
    case Destination::Track:
        return "track"_si;
    case Destination::Video:
        return "video"_si;
    case Destination::Worker:
        return "worker"_si;
    case Destination::Xslt:
        return "xslt"_si;
    }
    ASSERT_NOT_REACHED();
    return StringImpl::emptySingleton();
}

// https://w3c.github.io/resource-timing/#dom-performanceresourcetiming-initiatortype
// WebCore's initiator type of the load's cached resource, when it has one. Navigations of top-level browsing contexts
// have no initiator type, and those of child browsing contexts have "iframe".
static RefPtr<StringImpl> initiatorTypeString(WebCore::FetchOptionsDestination destination, const String& initiatorType)
{
    using Destination = WebCore::FetchOptionsDestination;
    if (destination == Destination::Document)
        return nullptr;
    if (destination == Destination::Iframe)
        return "iframe"_si;
    if (initiatorType.isEmpty())
        return "other"_si;
    return initiatorType.impl();
}

static double millisecondsSinceEpoch(WallTime time)
{
    // Protocol timestamps are integral milliseconds since the epoch (js-uint in the spec).
    return std::trunc(time.secondsSinceEpoch().milliseconds());
}

BidiNetworkAgent::EventTarget BidiNetworkAgent::eventTargetForRequest(const RequestState& state) const
{
    EventTarget target { Inspector::NullTag { }, { }, { } };

    RefPtr session = m_session;
    RefPtr page = state.page;
    if (!session || !page)
        return target;

    target.userContext = session->bidiProcessor().browserAgent().userContextForPage(*page);

    RefPtr frame = WebFrameProxy::webFrame(state.frameID);
    if (frame && frame->page() == page.get()) {
        target.context = session->effectiveHandleForWebFrameProxy(*frame);
        target.subscriptionScope = session->bidiSubscriptionScopeForFrame(*frame);
        return target;
    }

    // The frame is gone, but its loads still belong to the page's top-level browsing context for subscriptions.
    if (RefPtr mainFrame = page->mainFrame())
        target.subscriptionScope = session->bidiSubscriptionScopeForFrame(*mainFrame);
    return target;
}

Ref<Inspector::Protocol::BidiNetwork::RequestData> BidiNetworkAgent::buildRequestData(const RequestState& state) const
{
    // https://w3c.github.io/webdriver-bidi/#get-the-request-data
    namespace NetworkProtocol = Inspector::Protocol::BidiNetwork;

    auto headers = JSON::ArrayOf<NetworkProtocol::Header>::create();
    // The request line, then each header line, then the blank line that ends the headers.
    size_t headersSize = state.request.httpMethod().length() + 1 + String { state.request.url().string() }.length() + " HTTP/1.1\r\n"_s.length() + 2;
    for (auto& header : state.request.httpHeaderFields()) {
        headersSize += header.key.length() + 2 + header.value.length() + 2;
        headers->addItem(NetworkProtocol::Header::create()
            .setName(header.key.impl())
            .setValue(NetworkProtocol::BytesValue::create()
                .setType(NetworkProtocol::BytesValueType::String)
                .setValue(header.value.impl())
                .release())
            .release());
    }

    // FIXME: Report the cookies sent with the request (webkit.org/b/336212). The network process adds the Cookie
    // header after the WebContent process reports the request.
    auto cookies = JSON::ArrayOf<NetworkProtocol::Cookie>::create();

    // https://w3c.github.io/webdriver-bidi/#type-network-FetchTimingInfo
    // Times are reported in milliseconds since the epoch, with a time origin of 0, because the WebContent process
    // doesn't report the time origin of the global that made the request, and some requests, such as those of
    // navigations, have no such global. A time of 0 is unknown.
    auto requestTime = millisecondsSinceEpoch(state.requestTime);
    auto timings = NetworkProtocol::FetchTimingInfo::create()
        .setTimeOrigin(0)
        .setRequestTime(requestTime)
        .setRedirectStart(0)
        .setRedirectEnd(0)
        .setFetchStart(requestTime)
        .setDnsStart(0)
        .setDnsEnd(0)
        .setConnectStart(0)
        .setConnectEnd(0)
        .setTlsStart(0)
        .setRequestStart(0)
        .setResponseStart(0)
        .setResponseEnd(0)
        .release();

    auto requestData = NetworkProtocol::RequestData::create()
        .setRequest(state.requestID.impl())
        .setUrl(state.request.url().string())
        .setMethod(state.request.httpMethod().impl())
        .setHeaders(WTF::move(headers))
        .setCookies(WTF::move(cookies))
        .setHeadersSize(static_cast<int>(headersSize))
        .setBodySizeIsNull()
        .setDestination(destinationString(state.destination))
        .setInitiatorTypeIsNull()
        .setTimings(WTF::move(timings))
        .release();

    if (state.bodySize)
        requestData->setBodySize(static_cast<int>(std::min<uint64_t>(*state.bodySize, std::numeric_limits<int>::max())));

    if (RefPtr initiatorType = initiatorTypeString(state.destination, state.initiatorType))
        requestData->setInitiatorType(WTF::move(initiatorType));

    return requestData;
}

void BidiNetworkAgent::emitBeforeRequestSent(const RequestState& state)
{
    // https://w3c.github.io/webdriver-bidi/#event-network-beforeRequestSent
    RefPtr session = m_session;
    if (!session)
        return;

    auto target = eventTargetForRequest(state);
    auto& processor = session->bidiProcessor();
    processor.emitEventIfEnabled(BidiEventNames::Network::BeforeRequestSent, target.subscriptionScope, [&] {
        // FIXME: Report the navigation that a navigation request belongs to (webkit.org/b/336213).
        processor.networkDomainNotifier().beforeRequestSent(WTF::move(target.context), false, Inspector::NullTag { }, state.redirectCount, buildRequestData(state), millisecondsSinceEpoch(state.requestTime), WTF::move(target.userContext), nullptr);
    });
}

void BidiNetworkAgent::requestWillBeSent(WebFrameProxy& frame, WebCore::ScopedResourceLoaderIdentifier loaderIdentifier, const WebCore::ResourceRequest& request, const WebCore::ResourceResponse& redirectResponse, std::optional<uint64_t> bodySize, WebCore::FetchOptionsDestination destination, const String& initiatorType, WallTime timestamp)
{
    RefPtr page = frame.page();
    if (!page)
        return;

    auto iterator = m_requests.find(loaderIdentifier);
    if (iterator != m_requests.end()) {
        // A load asks again before it is sent when it is redirected. The redirected request keeps the request id.
        // https://w3c.github.io/webdriver-bidi/#update-the-request-data
        if (redirectResponse.isNull())
            return;

        auto& state = iterator->value.get();
        didRedirect(state, redirectResponse, timestamp);
        ++state.redirectCount;
        state.request = request;
        state.requestTime = timestamp;
        state.bodySize = bodySize;
        emitBeforeRequestSent(state);
        return;
    }

    // FIXME: <https://webkit.org/b/336023> A load that moves to another process while it's in flight, such as a main resource
    // whose response has a Cross-Origin-Opener-Policy, gets a new loader identifier there, so it's reported as a second request.
    auto& state = m_requests.add(loaderIdentifier, makeUniqueRef<RequestState>(RequestState {
        loaderIdentifier.toString(),
        0,
        request,
        timestamp,
        bodySize,
        destination,
        initiatorType,
        frame.frameID(),
        page.get(),
    })).iterator->value.get();
    emitBeforeRequestSent(state);
}

void BidiNetworkAgent::didRedirect(RequestState&, const WebCore::ResourceResponse&, WallTime)
{
    // FIXME: Emit network.responseStarted and network.responseCompleted for the redirect response (webkit.org/b/288100).
}

void BidiNetworkAgent::responseReceived(WebCore::ScopedResourceLoaderIdentifier, const WebCore::ResourceResponse&, WallTime)
{
    // FIXME: Emit network.responseStarted (webkit.org/b/288100).
}

void BidiNetworkAgent::loadFinished(WebCore::ScopedResourceLoaderIdentifier loaderIdentifier, const WebCore::NetworkLoadMetrics&, WallTime)
{
    // FIXME: Emit network.responseCompleted (webkit.org/b/288099).
    m_requests.remove(loaderIdentifier);
}

void BidiNetworkAgent::loadFailed(WebCore::ScopedResourceLoaderIdentifier loaderIdentifier, const WebCore::ResourceError&, WallTime)
{
    // FIXME: Emit network.fetchError (webkit.org/b/288098).
    m_requests.remove(loaderIdentifier);
}

void BidiNetworkAgent::willClosePage(const WebPageProxy& page)
{
    m_requests.removeIf([&](auto& entry) {
        RefPtr requestPage = entry.value->page;
        return !requestPage || requestPage.get() == &page;
    });
}

void BidiNetworkAgent::webProcessDidTerminate(WebCore::ProcessIdentifier processIdentifier)
{
    m_requests.removeIf([&](auto& entry) {
        return entry.key.processIdentifier() == processIdentifier;
    });
}

void BidiNetworkAgent::forgetRequests()
{
    m_requests.clear();
}

} // namespace WebKit

#endif // ENABLE(WEBDRIVER_BIDI)
