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
#include <wtf/text/StringBuilder.h>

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
        return makeUnexpected(pages.error().toProtocolString());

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
static String destinationString(WebCore::FetchOptionsDestination destination)
{
    using Destination = WebCore::FetchOptionsDestination;
    switch (destination) {
    case Destination::EmptyString:
    case Destination::CompressionDictionary:
        return emptyString();
    case Destination::Audio:
        return "audio"_s;
    case Destination::Audioworklet:
        return "audioworklet"_s;
    case Destination::Document:
        return "document"_s;
    case Destination::Embed:
        return "embed"_s;
    case Destination::Environmentmap:
        return "environmentmap"_s;
    case Destination::Font:
        return "font"_s;
    case Destination::Iframe:
        return "iframe"_s;
    case Destination::Image:
        return "image"_s;
    case Destination::Json:
        return "json"_s;
    case Destination::Manifest:
        return "manifest"_s;
    case Destination::Model:
        return "model"_s;
    case Destination::Object:
        return "object"_s;
    case Destination::Paintworklet:
        return "paintworklet"_s;
    case Destination::Report:
        return "report"_s;
    case Destination::Script:
        return "script"_s;
    case Destination::Serviceworker:
        return "serviceworker"_s;
    case Destination::Sharedworker:
        return "sharedworker"_s;
    case Destination::Speculationrules:
        return "speculationrules"_s;
    case Destination::Style:
        return "style"_s;
    case Destination::Text:
        return "text"_s;
    case Destination::Track:
        return "track"_s;
    case Destination::Video:
        return "video"_s;
    case Destination::Worker:
        return "worker"_s;
    case Destination::Xslt:
        return "xslt"_s;
    }
    ASSERT_NOT_REACHED();
    return emptyString();
}

// https://w3c.github.io/resource-timing/#dom-performanceresourcetiming-initiatortype
// WebCore's initiator type of the load's cached resource, when it has one. Navigations of top-level browsing contexts
// have no initiator type, and those of child browsing contexts have "iframe".
static String initiatorTypeString(WebCore::FetchOptionsDestination destination, const String& initiatorType)
{
    using Destination = WebCore::FetchOptionsDestination;
    if (destination == Destination::Document)
        return nullString();
    if (destination == Destination::Iframe)
        return "iframe"_s;
    if (initiatorType.isEmpty())
        return "other"_s;
    return initiatorType;
}

static double millisecondsSinceEpoch(WallTime time)
{
    // Protocol timestamps are integral milliseconds since the epoch (js-uint in the spec).
    return std::trunc(time.secondsSinceEpoch().milliseconds());
}

static double millisecondsSinceEpoch(MonotonicTime time)
{
    if (time.secondsSinceEpoch() <= 0_s)
        return 0;
    return millisecondsSinceEpoch(time.approximate<WallTime>());
}

static int clampToInt(uint64_t value)
{
    return static_cast<int>(std::min<uint64_t>(value, std::numeric_limits<int>::max()));
}

static Ref<JSON::ArrayOf<Inspector::Protocol::BidiNetwork::Header>> protocolHeaders(const WebCore::HTTPHeaderMap& headerFields)
{
    namespace NetworkProtocol = Inspector::Protocol::BidiNetwork;

    auto headers = JSON::ArrayOf<NetworkProtocol::Header>::create();
    for (auto& header : headerFields) {
        headers->addItem(NetworkProtocol::Header::create()
            .setName(header.key)
            .setValue(NetworkProtocol::BytesValue::create()
                .setType(NetworkProtocol::BytesValueType::String)
                .setValue(header.value)
                .release())
            .release());
    }
    return headers;
}

static Ref<Inspector::Protocol::BidiNetwork::FetchTimingInfo> fetchTimingInfo(WallTime requestTime, unsigned redirectCount, const WebCore::NetworkLoadMetrics* metrics)
{
    // https://w3c.github.io/webdriver-bidi/#type-network-FetchTimingInfo
    // Times are reported in milliseconds since the epoch, with a time origin of 0, because the WebContent process
    // doesn't report the time origin of the global that made the request, and some requests, such as those of
    // navigations, have no such global. A time of 0 is unknown. Without metrics, only the request time is known.
    auto requestTimeInMilliseconds = millisecondsSinceEpoch(requestTime);
    if (!metrics) {
        return Inspector::Protocol::BidiNetwork::FetchTimingInfo::create()
            .setTimeOrigin(0)
            .setRequestTime(requestTimeInMilliseconds)
            .setRedirectStart(0)
            .setRedirectEnd(0)
            .setFetchStart(requestTimeInMilliseconds)
            .setDnsStart(0)
            .setDnsEnd(0)
            .setConnectStart(0)
            .setConnectEnd(0)
            .setTlsStart(0)
            .setRequestStart(0)
            .setResponseStart(0)
            .setResponseEnd(0)
            .release();
    }

    auto fetchStart = millisecondsSinceEpoch(metrics->fetchStart);
    if (!fetchStart)
        fetchStart = requestTimeInMilliseconds;
    // Ports set redirectStart to the fetch start of the first request even when there was no redirect, so only
    // report redirect times for a request that was redirected, as PerformanceResourceTiming does.
    auto redirectStart = redirectCount ? millisecondsSinceEpoch(metrics->redirectStart) : 0;
    return Inspector::Protocol::BidiNetwork::FetchTimingInfo::create()
        .setTimeOrigin(0)
        .setRequestTime(requestTimeInMilliseconds)
        .setRedirectStart(redirectStart)
        .setRedirectEnd(redirectStart ? fetchStart : 0)
        .setFetchStart(fetchStart)
        .setDnsStart(millisecondsSinceEpoch(metrics->domainLookupStart))
        .setDnsEnd(millisecondsSinceEpoch(metrics->domainLookupEnd))
        .setConnectStart(millisecondsSinceEpoch(metrics->connectStart))
        .setConnectEnd(millisecondsSinceEpoch(metrics->connectEnd))
        .setTlsStart(millisecondsSinceEpoch(metrics->secureConnectionStart))
        .setRequestStart(millisecondsSinceEpoch(metrics->requestStart))
        .setResponseStart(millisecondsSinceEpoch(metrics->responseStart))
        .setResponseEnd(millisecondsSinceEpoch(metrics->responseEnd))
        .release();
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

Ref<Inspector::Protocol::BidiNetwork::RequestData> BidiNetworkAgent::buildRequestData(const RequestState& state, const WebCore::NetworkLoadMetrics* metrics) const
{
    // https://w3c.github.io/webdriver-bidi/#get-the-request-data
    namespace NetworkProtocol = Inspector::Protocol::BidiNetwork;

    // The request line, then each header line, then the blank line that ends the headers.
    size_t headersSize = state.request.httpMethod().length() + 1 + String { state.request.url().string() }.length() + " HTTP/1.1\r\n"_s.length() + 2;
    for (auto& header : state.request.httpHeaderFields())
        headersSize += header.key.length() + 2 + header.value.length() + 2;

    // FIXME: Report the cookies sent with the request (webkit.org/b/336212). The network process adds the Cookie
    // header after the WebContent process reports the request.
    auto cookies = JSON::ArrayOf<NetworkProtocol::Cookie>::create();

    auto requestData = NetworkProtocol::RequestData::create()
        .setRequest(state.requestID)
        .setUrl(state.request.url().string())
        .setMethod(state.request.httpMethod())
        .setHeaders(protocolHeaders(state.request.httpHeaderFields()))
        .setCookies(WTF::move(cookies))
        .setHeadersSize(clampToInt(headersSize))
        .setBodySizeIsNull()
        .setDestination(destinationString(state.destination))
        .setInitiatorTypeIsNull()
        .setTimings(fetchTimingInfo(state.requestTime, state.redirectCount, metrics))
        .release();

    if (state.bodySize)
        requestData->setBodySize(clampToInt(*state.bodySize));

    if (auto initiatorType = initiatorTypeString(state.destination, state.initiatorType); !initiatorType.isNull())
        requestData->setInitiatorType(initiatorType);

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
        processor.networkDomainNotifier().beforeRequestSent(WTF::move(target.context), false, Inspector::NullTag { }, state.redirectCount, buildRequestData(state), millisecondsSinceEpoch(state.requestTime), target.userContext, nullptr);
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
        std::nullopt,
    })).iterator->value.get();
    emitBeforeRequestSent(state);
}

static String protocolForResponse(const WebCore::ResourceResponse& response, const WebCore::NetworkLoadMetrics* metrics)
{
    // https://w3c.github.io/webdriver-bidi/#get-the-response-data
    // The ALPN id of the connection ("http/1.1", "h2"), which NetworkLoadMetrics has on every port, in the completion
    // metrics and in the metrics that come with the response. Completion metrics without one (memory cache hits,
    // synchronous loads, disk cache entries) fall back to the response's, so that network.responseStarted and
    // network.responseCompleted agree. Without one, the HTTP version of the status line for HTTP/0.9 to HTTP/1.1,
    // and the URL's scheme otherwise.
    if (metrics && !metrics->protocol.isEmpty())
        return metrics->protocol;
    if (auto* responseMetrics = response.deprecatedNetworkLoadMetricsOrNull(); responseMetrics && !responseMetrics->protocol.isEmpty())
        return responseMetrics->protocol;
    auto& httpVersion = response.httpVersion();
    if (httpVersion == "HTTP/0.9"_s)
        return "http/0.9"_s;
    if (httpVersion == "HTTP/1.0"_s)
        return "http/1.0"_s;
    if (httpVersion == "HTTP/1.1"_s)
        return "http/1.1"_s;
    return response.url().protocol().convertToASCIILowercase();
}

static bool isFromCache(const WebCore::ResourceResponse& response, const WebCore::NetworkLoadMetrics* metrics)
{
    if (metrics && metrics->fromCache)
        return true;

    switch (response.source()) {
    // A response that the server validated (304) came over the network, so only "local" responses count.
    case WebCore::ResourceResponse::Source::DiskCache:
    case WebCore::ResourceResponse::Source::MemoryCache:
    case WebCore::ResourceResponse::Source::DOMCache:
        return true;
    default:
        return false;
    }
}

static Ref<JSON::ArrayOf<Inspector::Protocol::BidiNetwork::Header>> responseHeaders(const WebCore::ResourceResponse& response)
{
    // FIXME: These are the headers that the network process lets the WebContent process see, without Set-Cookie and,
    // for CORS, opaque and redirect responses, without the headers that aren't safelisted. The full headers would
    // have to come from the network process (webkit.org/b/336565).
    return protocolHeaders(response.httpHeaderFields());
}

static String unquotedAuthParamValue(StringView value)
{
    auto trimmed = value.trim(isASCIIWhitespace<char16_t>);
    if (trimmed.length() < 2 || trimmed[0] != '"' || trimmed[trimmed.length() - 1] != '"')
        return trimmed.toString();

    StringBuilder builder;
    for (unsigned i = 1; i < trimmed.length() - 1; ++i) {
        if (trimmed[i] == '\\' && i + 1 < trimmed.length() - 1)
            ++i;
        builder.append(trimmed[i]);
    }
    return builder.toString();
}

// Splits a header value at the commas that aren't inside a quoted string.
static Vector<String> splitAtUnquotedCommas(const String& value)
{
    Vector<String> parts;
    StringBuilder current;
    bool inQuotedString = false;
    for (unsigned i = 0; i < value.length(); ++i) {
        auto character = value[i];
        if (inQuotedString && character == '\\' && i + 1 < value.length()) {
            current.append(character, value[++i]);
            continue;
        }
        if (character == '"')
            inQuotedString = !inQuotedString;
        if (character == ',' && !inQuotedString) {
            parts.append(current.toString());
            current.clear();
            continue;
        }
        current.append(character);
    }
    parts.append(current.toString());
    return parts;
}

static Ref<JSON::ArrayOf<Inspector::Protocol::BidiNetwork::AuthChallenge>> authChallenges(const WebCore::ResourceResponse& response)
{
    // https://w3c.github.io/webdriver-bidi/#extract-challenges
    // The header has one or more challenges, each an auth-scheme optionally followed by a space and a token68 or a
    // comma-separated list of auth-params (RFC 9110, section 11.6.1). Challenges are also separated by commas.
    namespace NetworkProtocol = Inspector::Protocol::BidiNetwork;

    auto challenges = JSON::ArrayOf<NetworkProtocol::AuthChallenge>::create();
    auto headerName = response.httpStatusCode() == 407 ? "Proxy-Authenticate"_s : "WWW-Authenticate"_s;
    auto headerValue = response.httpHeaderFields().get(StringView { headerName });
    if (headerValue.isEmpty())
        return challenges;

    String scheme;
    String realm;
    auto appendChallenge = [&] {
        if (!scheme.isEmpty()) {
            challenges->addItem(NetworkProtocol::AuthChallenge::create()
                .setScheme(scheme)
                .setRealm(realm.isNull() ? emptyString() : realm)
                .release());
        }
        scheme = { };
        realm = { };
    };
    auto handleAuthParam = [&](StringView authParam) {
        auto equalsIndex = authParam.find('=');
        if (equalsIndex == notFound)
            return;
        if (equalLettersIgnoringASCIICase(authParam.left(equalsIndex).trim(isASCIIWhitespace<char16_t>), "realm"_s))
            realm = unquotedAuthParamValue(authParam.substring(equalsIndex + 1));
    };

    for (auto& part : splitAtUnquotedCommas(headerValue)) {
        auto element = StringView(part).trim(isASCIIWhitespace<char16_t>);
        if (element.isEmpty())
            continue;

        // An element that starts with a token that isn't an auth-param name starts a new challenge. Any other
        // element is one more auth-param of the current challenge.
        // An auth-param may have whitespace around its '=' (BWS in RFC 9110).
        auto spaceIndex = element.find(isASCIIWhitespace<char16_t>);
        auto firstToken = spaceIndex == notFound ? element : element.left(spaceIndex);
        auto rest = spaceIndex == notFound ? StringView { } : element.substring(spaceIndex).trim(isASCIIWhitespace<char16_t>);
        if (firstToken.find('=') != notFound || rest.startsWith('=')) {
            handleAuthParam(element);
            continue;
        }

        appendChallenge();
        scheme = firstToken.toString();
        if (spaceIndex != notFound)
            handleAuthParam(element.substring(spaceIndex + 1));
    }
    appendChallenge();

    return challenges;
}

Ref<Inspector::Protocol::BidiNetwork::ResponseData> BidiNetworkAgent::buildResponseData(const WebCore::ResourceResponse& response, const WebCore::NetworkLoadMetrics* metrics)
{
    // https://w3c.github.io/webdriver-bidi/#get-the-response-data
    namespace NetworkProtocol = Inspector::Protocol::BidiNetwork;

    constexpr auto unknownSize = std::numeric_limits<uint64_t>::max();
    std::optional<uint64_t> headersSize;
    std::optional<uint64_t> bodySize;
    uint64_t decodedBodySize = 0;
    if (metrics) {
        if (RefPtr additionalMetrics = metrics->additionalNetworkLoadMetricsForWebInspector; additionalMetrics && additionalMetrics->responseHeaderBytesReceived != unknownSize)
            headersSize = additionalMetrics->responseHeaderBytesReceived;
        if (metrics->responseBodyBytesReceived != unknownSize)
            bodySize = metrics->responseBodyBytesReceived;
        if (metrics->responseBodyDecodedSize != unknownSize)
            decodedBodySize = metrics->responseBodyDecodedSize;
    }

    // bytesReceived only counts what came over the network, so a response from a cache has none.
    bool fromCache = isFromCache(response, metrics);
    uint64_t bytesReceived = fromCache ? 0 : headersSize.value_or(0) + bodySize.value_or(0);

    auto responseData = NetworkProtocol::ResponseData::create()
        .setUrl(response.url().string())
        .setProtocol(protocolForResponse(response, metrics))
        .setStatus(response.httpStatusCode())
        .setStatusText(response.httpStatusText())
        .setFromCache(fromCache)
        .setHeaders(responseHeaders(response))
        .setMimeType(response.mimeType())
        .setBytesReceived(clampToInt(bytesReceived))
        .setHeadersSizeIsNull()
        .setBodySizeIsNull()
        .setContent(NetworkProtocol::ResponseContent::create()
            .setSize(clampToInt(decodedBodySize))
            .release())
        .release();

    if (headersSize)
        responseData->setHeadersSize(clampToInt(*headersSize));
    if (bodySize)
        responseData->setBodySize(clampToInt(*bodySize));

    // Only 401 and 407 responses have authChallenges, and the WPT tests check that other responses don't.
    if (auto status = response.httpStatusCode(); status == 401 || status == 407)
        responseData->setAuthChallenges(authChallenges(response));

    return responseData;
}

void BidiNetworkAgent::emitResponseStarted(const RequestState& state, const WebCore::ResourceResponse& response, WallTime timestamp)
{
    // https://w3c.github.io/webdriver-bidi/#event-network-responseStarted
    RefPtr session = m_session;
    if (!session)
        return;

    auto target = eventTargetForRequest(state);
    auto& processor = session->bidiProcessor();
    processor.emitEventIfEnabled(BidiEventNames::Network::ResponseStarted, target.subscriptionScope, [&] {
        // FIXME: Report the navigation that a navigation request belongs to (webkit.org/b/336213).
        processor.networkDomainNotifier().responseStarted(WTF::move(target.context), false, Inspector::NullTag { }, state.redirectCount, buildRequestData(state), millisecondsSinceEpoch(timestamp), target.userContext, buildResponseData(response, nullptr));
    });
}

void BidiNetworkAgent::emitResponseCompleted(const RequestState& state, const WebCore::ResourceResponse& response, const WebCore::NetworkLoadMetrics* metrics, WallTime timestamp)
{
    // https://w3c.github.io/webdriver-bidi/#event-network-responseCompleted
    RefPtr session = m_session;
    if (!session)
        return;

    auto target = eventTargetForRequest(state);
    auto& processor = session->bidiProcessor();
    processor.emitEventIfEnabled(BidiEventNames::Network::ResponseCompleted, target.subscriptionScope, [&] {
        processor.networkDomainNotifier().responseCompleted(WTF::move(target.context), false, Inspector::NullTag { }, state.redirectCount, buildRequestData(state, metrics), millisecondsSinceEpoch(timestamp), target.userContext, buildResponseData(response, metrics));
    });
}

static String errorTextForError(const WebCore::ResourceError& error)
{
    if (!error.localizedDescription().isEmpty())
        return error.localizedDescription();

    switch (error.type()) {
    case WebCore::ResourceError::Type::Cancellation:
        return "The request was cancelled"_s;
    case WebCore::ResourceError::Type::Timeout:
        return "The request timed out"_s;
    case WebCore::ResourceError::Type::AccessControl:
        return "The request was blocked by access control checks"_s;
    default:
        return "The request failed"_s;
    }
}

void BidiNetworkAgent::didRedirect(RequestState& state, const WebCore::ResourceResponse& redirectResponse, WallTime timestamp)
{
    // https://w3c.github.io/webdriver-bidi/#event-network-responseCompleted
    // HTTP-redirect fetch runs the response started and response completed steps for the redirect response, then
    // the new request is sent with the same request id and a redirect count one higher.
    emitResponseStarted(state, redirectResponse, timestamp);
    emitResponseCompleted(state, redirectResponse, nullptr, timestamp);
    state.response = std::nullopt;
}

void BidiNetworkAgent::responseReceived(WebCore::ScopedResourceLoaderIdentifier loaderIdentifier, const WebCore::ResourceResponse& response, WallTime timestamp)
{
    auto iterator = m_requests.find(loaderIdentifier);
    if (iterator == m_requests.end())
        return;

    auto& state = iterator->value.get();
    state.response = response;
    emitResponseStarted(state, response, timestamp);
}

void BidiNetworkAgent::loadFinished(WebCore::ScopedResourceLoaderIdentifier loaderIdentifier, const WebCore::NetworkLoadMetrics& metrics, WallTime timestamp)
{
    auto iterator = m_requests.find(loaderIdentifier);
    if (iterator == m_requests.end())
        return;
    auto ownedState = m_requests.take(iterator);
    auto& state = *ownedState;

    // The response isn't known when the WebContent process didn't report it because events were disabled when it
    // arrived, such as after an unsubscribe and a new subscribe within one round trip, and network.responseCompleted
    // needs it.
    if (!state.response)
        return;

    // These are the metrics of the completed load. They are empty for memory cache hits, data: URLs and synchronous
    // loads, whose unknown times and sizes are reported as 0 and null.
    emitResponseCompleted(state, *state.response, &metrics, timestamp);
}

void BidiNetworkAgent::loadFailed(WebCore::ScopedResourceLoaderIdentifier loaderIdentifier, const WebCore::ResourceError& error, WallTime timestamp)
{
    auto iterator = m_requests.find(loaderIdentifier);
    if (iterator == m_requests.end())
        return;
    auto ownedState = m_requests.take(iterator);
    auto& state = *ownedState;

    // https://w3c.github.io/webdriver-bidi/#event-network-fetchError
    RefPtr session = m_session;
    if (!session)
        return;

    auto target = eventTargetForRequest(state);
    auto& processor = session->bidiProcessor();
    processor.emitEventIfEnabled(BidiEventNames::Network::FetchError, target.subscriptionScope, [&] {
        // FIXME: Report the navigation that a navigation request belongs to (webkit.org/b/336213).
        processor.networkDomainNotifier().fetchError(WTF::move(target.context), false, Inspector::NullTag { }, state.redirectCount, buildRequestData(state), millisecondsSinceEpoch(timestamp), target.userContext, errorTextForError(error));
    });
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
