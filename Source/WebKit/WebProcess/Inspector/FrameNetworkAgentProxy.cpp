/*
 * Copyright (C) 2011 Google Inc. All rights reserved.
 * Copyright (C) 2015-2026 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "FrameNetworkAgentProxy.h"

#include "NetworkInterceptionSink.h"
#include "ProxyingNetworkAgentMessages.h"
#include "WebFrame.h"
#include "WebPage.h"
#include "WebProcess.h"
#include <JavaScriptCore/ContentSearchUtilities.h>
#include <WebCore/CachedResource.h>
#include <WebCore/Document.h>
#include <WebCore/DocumentInlines.h>
#include <WebCore/DocumentLoader.h>
#include <WebCore/FrameDestructionObserverInlines.h>
#include <WebCore/FrameLoader.h>
#include <WebCore/HTTPHeaderMap.h>
#include <WebCore/HTTPStatusCodes.h>
#include <WebCore/InspectorIdentifierRegistry.h>
#include <WebCore/InspectorResourceType.h>
#include <WebCore/InspectorResourceUtilities.h>
#include <WebCore/InstrumentingAgents.h>
#include <WebCore/LoaderStrategy.h>
#include <WebCore/LocalFrameInlines.h>
#include <WebCore/NetworkInterception.h>
#include <WebCore/NetworkLoadMetrics.h>
#include <WebCore/Page.h>
#include <WebCore/PageInspectorController.h>
#include <WebCore/PlatformStrategies.h>
#include <WebCore/ProcessIdentifier.h>
#include <WebCore/ProcessQualified.h>
#include <WebCore/ResourceLoadTiming.h>
#include <WebCore/ResourceLoader.h>
#include <WebCore/ResourceRequest.h>
#include <WebCore/SharedBuffer.h>
#include <WebCore/WebSocketFrame.h>
#include <optional>
#include <wtf/CompletionHandler.h>
#include <wtf/Function.h>
#include <wtf/MainThread.h>
#include <wtf/MonotonicTime.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/URL.h>
#include <wtf/WallTime.h>
#include <wtf/text/Base64.h>

namespace WebKit {

using namespace Inspector;
using namespace WebCore;

WTF_MAKE_TZONE_ALLOCATED_IMPL(FrameNetworkAgentProxy);

static ScopedResourceLoaderIdentifier qualifyResourceID(ResourceLoaderIdentifier resourceID)
{
    return { resourceID, Process::identifier() };
}

FrameNetworkAgentProxy::FrameNetworkAgentProxy(WebAgentContext& context, WebPage& page, FrameIdentifier frameID, BackendResourceDataStore& store, const HTTPHeaderMap& extraRequestHeaders)
    : NetworkAgentInstrumentation(context)
    , m_page(page)
    , m_frameID(frameID)
    , m_resourcesData(store)
    , m_extraRequestHeaders(extraRequestHeaders)
{
}

FrameNetworkAgentProxy::~FrameNetworkAgentProxy()
{
    std::ignore = disable();
}

void FrameNetworkAgentProxy::didCreateFrontendAndBackend()
{
}

void FrameNetworkAgentProxy::willDestroyFrontendAndBackend(DisconnectReason)
{
    std::ignore = disable();
}

CommandResult<void> FrameNetworkAgentProxy::enable()
{
    m_enabled = true;

    Ref agents = m_instrumentingAgents.get();
    if (agents->enabledNetworkProxy() == this)
        return { };

    agents->setEnabledNetworkProxy(this);
    return { };
}

CommandResult<void> FrameNetworkAgentProxy::disable()
{
    if (!m_enabled)
        return { };

    m_enabled = false;
    m_continuedRequestIdentifiers.clear();

    Ref agents = m_instrumentingAgents.get();
    agents->setEnabledNetworkProxy(nullptr);
    return { };
}

// The loaderId for a resource's DocumentLoader. The registry memoizes one string per loader, so
// this network path and PageAgentProxy::frameNavigated report the identical id for a navigation.
static String loaderIdForLoader(WebPage& page, DocumentLoader* loader)
{
    RefPtr corePage = page.corePage();
    if (!corePage)
        return { };
    Ref registry = corePage->inspectorController().identifierRegistry();
    RefPtr protectedLoader = loader;
    return registry->loaderId(protectedLoader.get());
}

static std::optional<FrameIdentifier> frameIdentifier(DocumentLoader* loader)
{
    if (!loader || !loader->frame())
        return std::nullopt;
    return loader->frame()->frameID();
}

static ResourceType resourceTypeForRequest(const ResourceRequest& request, DocumentLoader* loader, const CachedResource* cachedResource)
{
    RefPtr protectedLoader = loader;

    if (request.requester() == ResourceRequestRequester::XHR)
        return ResourceType::XHR;
    if (request.requester() == ResourceRequestRequester::Fetch)
        return ResourceType::Fetch;

    if (protectedLoader && equalIgnoringFragmentIdentifier(request.url(), protectedLoader->url()) && !protectedLoader->isCommitted())
        return ResourceType::Document;

    if (protectedLoader) {
        for (auto& linkIcon : protectedLoader->linkIcons()) {
            if (equalIgnoringFragmentIdentifier(request.url(), linkIcon.url))
                return ResourceType::Image;
        }
    }

    if (cachedResource)
        return ResourceUtilities::inspectorResourceType(*cachedResource);

    if (RefPtr frame = protectedLoader ? protectedLoader->frame() : nullptr) {
        if (RefPtr resource = ResourceUtilities::cachedResource(frame.get(), request.url()))
            return ResourceUtilities::inspectorResourceType(*resource);
    }

    return ResourceType::Other;
}

void FrameNetworkAgentProxy::willSendRequest(ResourceLoaderIdentifier resourceID, DocumentLoader* loader, ResourceRequest& request, const ResourceResponse& redirectResponse, const CachedResource* cachedResource, ResourceLoader* resourceLoader)
{
    // A redirect hop can lose the hidden bit, so a load stays hidden by identifier.
    if (request.hiddenFromInspector() || m_hiddenRequestIdentifiers.contains(resourceID)) {
        m_hiddenRequestIdentifiers.add(resourceID);
        return;
    }

    if (!loader || !loader->frame() || !loader->frame()->document())
        return;

    // Apply the inspector's extra request headers to the mutable outgoing request, like the legacy
    // InspectorNetworkAgent::willSendRequest.
    for (auto& header : m_extraRequestHeaders)
        request.setHTTPHeaderField(header.key, header.value);

    RefPtr protectedLoader = loader;
    Ref page = m_page;
    auto loaderId = loaderIdForLoader(page, protectedLoader.get());
    auto frameID = frameIdentifier(protectedLoader.get());
    auto resourceType = resourceTypeForRequest(request, protectedLoader.get(), cachedResource);
    if (!frameID)
        return;

    m_resourcesData->resourceCreated(resourceID, *frameID, loaderId, resourceType);

    auto timestamp = MonotonicTime::now().secondsSinceEpoch().value();
    auto walltime = WallTime::now().secondsSinceEpoch().value();
    String documentURL = protectedLoader->url().string();
    // Like InspectorNetworkAgent::willSendRequest, the first request of a document load that a redirect moved
    // from another process has the redirect response and continued requestId of that process.
    ResourceResponse redirectResponseFromPreviousProcess;
    if (resourceType == ResourceType::Document && redirectResponse.isNull()) {
        redirectResponseFromPreviousProcess = protectedLoader->takeRedirectResponseFromPreviousProcessForInspector();
        auto continuedRequestId = protectedLoader->takeContinuedRequestIdFromPreviousProcessForInspector();
        if (!redirectResponseFromPreviousProcess.isNull() && !continuedRequestId.isEmpty())
            m_continuedRequestIdentifiers.add(resourceID, WTF::move(continuedRequestId));
    }
    auto& effectiveRedirectResponse = redirectResponseFromPreviousProcess.isNull() ? redirectResponse : redirectResponseFromPreviousProcess;
    std::optional<ResourceResponse> optionalRedirectResponse;
    if (!effectiveRedirectResponse.isNull())
        optionalRedirectResponse = effectiveRedirectResponse;

    // Copy the initiator here, while the script that triggered this load is still on the stack.
    RefPtr frame = protectedLoader->frame();
    RefPtr document = frame->document();
    Ref instrumentingAgents = m_instrumentingAgents.get();
    auto initiator = ResourceUtilities::copyInitiatorData(document.get(), &request, instrumentingAgents);

    protect(WebProcess::singleton().parentProcessConnection())->send(
        Messages::ProxyingNetworkAgent::RequestWillBeSent(
            qualifyResourceID(resourceID), *frameID, loaderId, request.initiatorIdentifier(), documentURL, request,
            ResourceUtilities::copyRequestExtras(request, resourceLoader), WTF::move(optionalRedirectResponse), resourceType, timestamp, walltime, WTF::move(initiator)),
        page->identifier());
}

void FrameNetworkAgentProxy::willSendRequestOfType(ResourceLoaderIdentifier resourceID, DocumentLoader* loader, ResourceRequest& request, Inspector::UncachedLoadType)
{
    if (request.hiddenFromInspector() || m_hiddenRequestIdentifiers.contains(resourceID)) {
        m_hiddenRequestIdentifiers.add(resourceID);
        return;
    }

    if (!loader || !loader->frame() || !loader->frame()->document())
        return;

    // Apply the inspector's extra request headers here too, so Ping/Beacon loads carry them like
    // the legacy path (InspectorNetworkAgent funnels both willSendRequest paths through one core).
    for (auto& header : m_extraRequestHeaders)
        request.setHTTPHeaderField(header.key, header.value);

    RefPtr protectedLoader = loader;
    Ref page = m_page;
    auto loaderId = loaderIdForLoader(page, protectedLoader.get());
    auto frameID = frameIdentifier(protectedLoader.get());
    if (!frameID)
        return;

    // FIXME: Map from UncachedLoadType to a more specific ResourceType.
    // https://webkit.org/b/312828
    m_resourcesData->resourceCreated(resourceID, *frameID, loaderId, ResourceType::Other);

    auto timestamp = MonotonicTime::now().secondsSinceEpoch().value();
    auto walltime = WallTime::now().secondsSinceEpoch().value();
    String documentURL = protectedLoader->url().string();

    RefPtr frame = protectedLoader->frame();
    RefPtr document = frame->document();
    Ref instrumentingAgents = m_instrumentingAgents.get();
    auto initiator = ResourceUtilities::copyInitiatorData(document.get(), &request, instrumentingAgents);

    protect(WebProcess::singleton().parentProcessConnection())->send(
        Messages::ProxyingNetworkAgent::RequestWillBeSent(
            qualifyResourceID(resourceID), *frameID, loaderId, request.initiatorIdentifier(), documentURL, request,
            ResourceUtilities::copyRequestExtras(request, nullptr), std::nullopt, ResourceType::Other, timestamp, walltime, WTF::move(initiator)),
        page->identifier());
}

void FrameNetworkAgentProxy::didReceiveResponse(ResourceLoaderIdentifier resourceID, DocumentLoader* loader, const ResourceResponse& response, ResourceLoader* resourceLoader)
{
    if (m_hiddenRequestIdentifiers.contains(resourceID))
        return;

    if (!loader || !loader->frame() || !loader->frame()->document())
        return;

    RefPtr protectedLoader = loader;
    Ref page = m_page;
    auto loaderId = loaderIdForLoader(page, protectedLoader.get());
    auto frameID = frameIdentifier(protectedLoader.get());
    if (!frameID)
        return;

    auto timestamp = MonotonicTime::now().secondsSinceEpoch().value();

    // Look up the ResourceType cached from willSendRequest, falling back to Other.
    auto* resourceData = m_resourcesData->data(resourceID);
    auto resourceType = resourceData ? resourceData->type() : ResourceType::Other;

    // FIXME: <webkit.org/b/216125> 304 Not Modified responses for XHR/Fetch do not have all their information from the cache.
    struct PreviousLoadResponseFields {
        String mimeType;
        int httpStatusCode;
        String httpStatusText;
    };
    std::optional<PreviousLoadResponseFields> previousLoadResponseFields;
    if (response.httpStatusCode() == httpStatus304NotModified && (resourceType == ResourceType::XHR || resourceType == ResourceType::Fetch)) {
        RefPtr frame = protectedLoader->frame();
        RefPtr cachedResource = ResourceUtilities::cachedResource(frame.get(), response.url());
        if (!cachedResource || !cachedResource->encodedSize()) {
            if (auto* previousResourceData = m_resourcesData->dataForURL(response.url().string()); previousResourceData && previousResourceData->hasContent()) {
                previousLoadResponseFields = PreviousLoadResponseFields { previousResourceData->mimeType(), previousResourceData->httpStatusCode(), previousResourceData->httpStatusText() };

                // Copy the content first because making room for it can evict `previousResourceData`.
                String content = previousResourceData->content();
                m_resourcesData->setResourceContent(resourceID, content, previousResourceData->base64Encoded());
            }
        }
    }

    m_resourcesData->responseReceived(resourceID, response, resourceType);

    // The rest of the phase breakdown travels inside the response's own NetworkLoadMetrics; only the
    // start time has to be sent explicitly, since it lives on the ResourceLoader.
    std::optional<MonotonicTime> resourceLoadStartTime;
    if (resourceLoader)
        resourceLoadStartTime = resourceLoader->loadTiming().startTime();

    // The NetworkProcess strips headers this process must not see (Set-Cookie, and for CORS responses
    // everything outside the safelist) before forwarding the response. Like the legacy
    // InspectorNetworkAgent::didReceiveResponse, report the unfiltered response the NetworkProcess
    // recorded for the inspector instead. It is recorded because enabling network instrumentation in
    // this process turned on setCaptureExtraNetworkLoadMetricsEnabled.
    std::optional<ResourceResponse> responseToSend;
    if (platformStrategies()->loaderStrategy()->havePerformedSecurityChecks(response)) {
        ASSERT(isMainRunLoop());
        if (auto networkResponse = platformStrategies()->loaderStrategy()->responseFromResourceLoadIdentifier(resourceID); !networkResponse.isNull())
            responseToSend = WTF::move(networkResponse);
    }

    if (previousLoadResponseFields) {
        if (!responseToSend)
            responseToSend = response;
        responseToSend->setMimeType(WTF::move(previousLoadResponseFields->mimeType));
        responseToSend->setHTTPStatusCode(previousLoadResponseFields->httpStatusCode);
        responseToSend->setHTTPStatusText(WTF::move(previousLoadResponseFields->httpStatusText));
        responseToSend->setSource(ResourceResponse::Source::DiskCache);
    }

    protect(WebProcess::singleton().parentProcessConnection())->send(
        Messages::ProxyingNetworkAgent::ResponseReceived(
            qualifyResourceID(resourceID), *frameID, loaderId, responseToSend ? *responseToSend : response, resourceType, timestamp, resourceLoadStartTime),
        page->identifier());
}

void FrameNetworkAgentProxy::didReceiveData(ResourceLoaderIdentifier resourceID, const SharedBuffer* data, int dataLength, int encodedDataLength)
{
    if (m_hiddenRequestIdentifiers.contains(resourceID))
        return;

    if (data)
        m_resourcesData->maybeAddResourceData(resourceID, *data);

    auto timestamp = MonotonicTime::now().secondsSinceEpoch().value();

    protect(WebProcess::singleton().parentProcessConnection())->send(
        Messages::ProxyingNetworkAgent::DataReceived(qualifyResourceID(resourceID), dataLength, encodedDataLength, timestamp),
        protect(m_page)->identifier());
}

void FrameNetworkAgentProxy::didFinishLoading(ResourceLoaderIdentifier resourceID, DocumentLoader* loader, const NetworkLoadMetrics& networkLoadMetrics, ResourceLoader*)
{
    m_continuedRequestIdentifiers.remove(resourceID);

    if (m_hiddenRequestIdentifiers.remove(resourceID))
        return;

    m_resourcesData->loadingFinished(resourceID);

    if (!loader || !loader->frame() || !loader->frame()->document())
        return;

    RefPtr protectedLoader = loader;
    RefPtr frame = protectedLoader->frame();
    RefPtr document = frame->document();
    if (RefPtr frameLoader = protectedLoader->frameLoader()) {
        auto* resourceData = m_resourcesData->data(resourceID);
        if (resourceData && resourceData->type() == ResourceType::Document) {
            if (RefPtr documentLoader = frameLoader->documentLoader())
                m_resourcesData->addResourceSharedBuffer(resourceID, documentLoader->mainResourceData(), document->encoding());
        }
    }

    // A memory cache hit synthesizes the loader callbacks with a null buffer
    // (FrameLoader::loadedResourceFromMemoryCache), so no body ever reached didReceiveData. The
    // store keeps no CachedResource references, so copy the body out here, while the cache entry
    // that served this load is still alive. The resource is found by URL because this path has no
    // ResourceLoader to ask for it.
    if (auto* resourceData = m_resourcesData->data(resourceID); resourceData && resourceData->receivedNoContent()) {
        if (RefPtr cachedResource = ResourceUtilities::cachedResource(frame.get(), URL { resourceData->url().impl() })) {
            String content;
            bool base64Encoded;
            if (ResourceUtilities::cachedResourceContent(*cachedResource, &content, &base64Encoded))
                m_resourcesData->setResourceContent(resourceID, content, base64Encoded);
        }
    }

    Ref page = m_page;
    // The Network domain's sourceMapURL is CSS-only by design; scripts flow through
    // the Debugger domain. Mirror ResourceUtilities::sourceMapURLForResource: prefer the
    // SourceMap/X-SourceMap response header (captured at response time), then fall back to
    // a "/*# sourceMappingURL=... */" comment in the decoded stylesheet text.
    String sourceMapURL;
    if (auto* resourceData = m_resourcesData->data(resourceID); resourceData && resourceData->type() == ResourceType::StyleSheet) {
        sourceMapURL = resourceData->sourceMapURL();
        if (sourceMapURL.isEmpty() && resourceData->hasContent() && !resourceData->base64Encoded())
            sourceMapURL = ContentSearchUtilities::findStylesheetSourceMapURL(resourceData->content().impl());
    }

    // The metrics handed to this hook are usually incomplete in WebKit2: the load's real timing and
    // byte counts are only known in the NetworkProcess. The inspector-only fields (priority, remote
    // address, TLS, byte counts) are populated because enabling network instrumentation in this
    // process turned on setCaptureExtraNetworkLoadMetricsEnabled.
    //
    // Frame network instrumentation always runs on the main run loop, so the synchronous fetch below
    // can be issued from here directly.
    //
    // The fetch is destructive -- takeNetworkLoadInformationMetrics removes the entry -- so it is
    // safe only while nothing else wants the same resource's metrics. The agent that would collide
    // is PageNetworkAgent: it makes the same call, and this frame's InstrumentingAgents falls back
    // to the page's, so both would receive this hook. It does not enable itself under Site
    // Isolation, which is what keeps it out of the way.
    ASSERT(isMainRunLoop());
    auto completeMetrics = networkLoadMetrics.isComplete() ? networkLoadMetrics : platformStrategies()->loaderStrategy()->networkMetricsFromResourceLoadIdentifier(resourceID);

    // responseEnd is when the load actually completed; now() would charge the bookkeeping above to
    // the resource's load time.
    auto responseEnd = completeMetrics.responseEnd ? completeMetrics.responseEnd : networkLoadMetrics.responseEnd;
    auto timestamp = (responseEnd ? responseEnd : MonotonicTime::now()).secondsSinceEpoch().value();

    protect(WebProcess::singleton().parentProcessConnection())->send(
        Messages::ProxyingNetworkAgent::LoadingFinished(qualifyResourceID(resourceID), timestamp, sourceMapURL, WTF::move(completeMetrics)),
        page->identifier());
}

void FrameNetworkAgentProxy::didFailLoading(ResourceLoaderIdentifier resourceID, DocumentLoader* loader, const ResourceError& error, LoadWillContinueInAnotherProcess loadWillContinueInAnotherProcess)
{
    protect(m_page)->networkInterceptionSink().removeInspectorPause(resourceID);
    m_continuedRequestIdentifiers.remove(resourceID);

    if (m_hiddenRequestIdentifiers.remove(resourceID))
        return;

    m_resourcesData->loadingFailed(resourceID);

    // Like InspectorNetworkAgent::didFailLoading, the load does not fail: the other process reports the rest of it.
    if (loadWillContinueInAnotherProcess == LoadWillContinueInAnotherProcess::Yes)
        return;

    if (!loader || !loader->frame() || !loader->frame()->document())
        return;

    auto timestamp = MonotonicTime::now().secondsSinceEpoch().value();

    protect(WebProcess::singleton().parentProcessConnection())->send(
        Messages::ProxyingNetworkAgent::LoadingFailed(qualifyResourceID(resourceID), timestamp, error.localizedDescription(), error.isCancellation()),
        protect(m_page)->identifier());
}

void FrameNetworkAgentProxy::didLoadResourceFromMemoryCache(DocumentLoader* loader, CachedResource& cachedResource, const URL& url)
{
    if (!loader || !loader->frame() || !loader->frame()->document())
        return;

    RefPtr protectedLoader = loader;
    Ref page = m_page;
    auto resourceID = ResourceLoaderIdentifier::generate();
    auto loaderId = loaderIdForLoader(page, protectedLoader.get());
    auto frameID = frameIdentifier(protectedLoader.get());
    auto resourceType = ResourceUtilities::inspectorResourceType(cachedResource);
    if (!frameID)
        return;

    m_resourcesData->resourceCreated(resourceID, *frameID, loaderId, resourceType);

    // Copy content from the CachedResource now, since the store does not hold
    // CachedResource references and memory-cached resources don't go through
    // didReceiveData.
    String content;
    bool base64Encoded;
    if (ResourceUtilities::cachedResourceContent(cachedResource, &content, &base64Encoded))
        m_resourcesData->setResourceContent(resourceID, content, base64Encoded);

    // Compute the CSS sourceMappingURL and body size directly from the CachedResource (we hold
    // it here, unlike the network path), so the UIProcess can build the Network.CachedResource
    // protocol object. sourceMapURLForResource is CSS-only, matching the legacy Network agent.
    auto sourceMapURL = ResourceUtilities::sourceMapURLForResource(&cachedResource);
    auto bodySize = cachedResource.encodedSize();

    auto timestamp = MonotonicTime::now().secondsSinceEpoch().value();
    String documentURL = protectedLoader->url().string();

    RefPtr frame = protectedLoader->frame();
    RefPtr document = frame->document();
    Ref instrumentingAgents = m_instrumentingAgents.get();
    auto initiator = ResourceUtilities::copyInitiatorData(document.get(), &cachedResource.resourceRequest(), instrumentingAgents);

    protect(WebProcess::singleton().parentProcessConnection())->send(
        Messages::ProxyingNetworkAgent::RequestServedFromMemoryCache(
            qualifyResourceID(resourceID), *frameID, loaderId, documentURL, url,
            cachedResource.response(), resourceType, sourceMapURL, bodySize, timestamp, WTF::move(initiator)),
        page->identifier());
}

void FrameNetworkAgentProxy::didReceiveScriptResponse(ResourceLoaderIdentifier resourceID)
{
    // This must run before didReceiveResponse() sends the resource type to the UI process. SubresourceLoader ensures that by notifying
    // the cached resource's clients (Worker::didReceiveResponse) before ResourceLoader::didReceiveResponse reaches instrumentation.
    m_resourcesData->setResourceType(resourceID, ResourceType::Script);
}

void FrameNetworkAgentProxy::didReceiveThreadableLoaderResponse(ResourceLoaderIdentifier, DocumentThreadableLoader&)
{
}

void FrameNetworkAgentProxy::willDestroyCachedResource(CachedResource&)
{
}

void FrameNetworkAgentProxy::setInitialScriptContent(ResourceLoaderIdentifier resourceID, const String& sourceString)
{
    m_resourcesData->setResourceContent(resourceID, sourceString);
}

void FrameNetworkAgentProxy::mainFrameNavigated(DocumentLoader& loader)
{
    if (m_resourcesData->clearResourceDataOnNavigate())
        m_resourcesData->clear(loaderIdForLoader(protect(m_page), &loader));
}

// Must match the requestId that ProxyingNetworkAgent reports for this load's events.
String FrameNetworkAgentProxy::requestIdentifier(ResourceLoaderIdentifier resourceID) const
{
    if (auto requestId = m_continuedRequestIdentifiers.get(resourceID); !requestId.isEmpty())
        return requestId;
    return IdentifierRegistry::protocolRequestId(Process::identifier(), resourceID);
}

// WebSocket hooks. Each forwards to ProxyingNetworkAgent keyed by this process and the channel's progress
// identifier; the agent mints the "websocket-<process>.<channel>" requestId from the pair. Unlike the
// InspectorNetworkAgent path, these use raw monotonic seconds, like the load events above, so that sockets
// from every process share one epoch with the rest of the waterfall.

static double currentMonotonicSeconds()
{
    return MonotonicTime::now().secondsSinceEpoch().value();
}

static String webSocketPayloadData(const WebSocketFrame& frame)
{
    if (frame.opCode == WebSocketFrame::OpCodeText)
        return String::fromUTF8WithLatin1Fallback(frame.payload);
    return base64EncodeToString(frame.payload);
}

void FrameNetworkAgentProxy::didCreateWebSocket(WebSocketChannelIdentifier identifier, const URL& requestURL)
{
    Ref page = m_page;

    // The socket belongs to the document committed in this proxy's frame, so report that document's loader.
    String loaderId;
    if (RefPtr webFrame = WebProcess::singleton().webFrame(m_frameID)) {
        if (RefPtr localFrame = webFrame->coreLocalFrame()) {
            RefPtr documentLoader = localFrame->loader().documentLoader();
            loaderId = loaderIdForLoader(page, documentLoader.get());
        }
    }

    protect(WebProcess::singleton().parentProcessConnection())->send(
        Messages::ProxyingNetworkAgent::WebSocketCreated(Process::identifier(), identifier.toUInt64(), m_frameID, loaderId, requestURL.string()),
        page->identifier());
}

void FrameNetworkAgentProxy::willSendWebSocketHandshakeRequest(WebSocketChannelIdentifier, ResourceRequest& request)
{
    // Like InspectorNetworkAgent::willSendWebSocketHandshakeRequest, the inspector's extra headers
    // apply to the opening handshake.
    for (auto& header : m_extraRequestHeaders)
        request.setHTTPHeaderField(header.key, header.value);
}

void FrameNetworkAgentProxy::didSendWebSocketHandshakeRequest(WebSocketChannelIdentifier identifier, const ResourceRequest& request)
{
    Ref page = m_page;

    auto walltime = WallTime::now().secondsSinceEpoch().value();
    protect(WebProcess::singleton().parentProcessConnection())->send(
        Messages::ProxyingNetworkAgent::WebSocketWillSendHandshakeRequest(Process::identifier(), identifier.toUInt64(), currentMonotonicSeconds(), walltime, request.httpHeaderFields()),
        page->identifier());
}

void FrameNetworkAgentProxy::didReceiveWebSocketHandshakeResponse(WebSocketChannelIdentifier identifier, const ResourceResponse& response)
{
    Ref page = m_page;

    protect(WebProcess::singleton().parentProcessConnection())->send(
        Messages::ProxyingNetworkAgent::WebSocketHandshakeResponseReceived(Process::identifier(), identifier.toUInt64(), currentMonotonicSeconds(), response.httpStatusCode(), response.httpStatusText(), response.httpHeaderFields()),
        page->identifier());
}

void FrameNetworkAgentProxy::didCloseWebSocket(WebSocketChannelIdentifier identifier)
{
    Ref page = m_page;

    protect(WebProcess::singleton().parentProcessConnection())->send(
        Messages::ProxyingNetworkAgent::WebSocketClosed(Process::identifier(), identifier.toUInt64(), currentMonotonicSeconds()),
        page->identifier());
}

void FrameNetworkAgentProxy::didReceiveWebSocketFrame(WebSocketChannelIdentifier identifier, const WebSocketFrame& frame)
{
    Ref page = m_page;

    protect(WebProcess::singleton().parentProcessConnection())->send(
        Messages::ProxyingNetworkAgent::WebSocketFrameReceived(Process::identifier(), identifier.toUInt64(), currentMonotonicSeconds(), frame.opCode, frame.masked, webSocketPayloadData(frame), frame.payload.size()),
        page->identifier());
}

void FrameNetworkAgentProxy::didSendWebSocketFrame(WebSocketChannelIdentifier identifier, const WebSocketFrame& frame)
{
    Ref page = m_page;

    protect(WebProcess::singleton().parentProcessConnection())->send(
        Messages::ProxyingNetworkAgent::WebSocketFrameSent(Process::identifier(), identifier.toUInt64(), currentMonotonicSeconds(), frame.opCode, frame.masked, webSocketPayloadData(frame), frame.payload.size()),
        page->identifier());
}

void FrameNetworkAgentProxy::didReceiveWebSocketFrameError(WebSocketChannelIdentifier identifier, const String& errorMessage)
{
    Ref page = m_page;

    protect(WebProcess::singleton().parentProcessConnection())->send(
        Messages::ProxyingNetworkAgent::WebSocketFrameError(Process::identifier(), identifier.toUInt64(), currentMonotonicSeconds(), errorMessage),
        page->identifier());
}

// Under Site Isolation, Web Inspector's interception patterns live in the page's interception
// authority in the UI process (WebPageProxy::setNetworkInterceptPatterns), which pushes them to
// every process hosting a frame of the page. A load in this process that an Inspector-owned
// pattern matches pauses in the page's NetworkInterceptionSink and is reported to
// ProxyingNetworkAgent, which resolves it from the Network.intercept* commands.

bool FrameNetworkAgentProxy::willIntercept(const ResourceRequest& request)
{
    if (!m_enabled)
        return false;

    Ref page = m_page;

    auto& sink = page->networkInterceptionSink();
    return sink.matches(request.url(), NetworkInterceptionPhase::BeforeRequestSent, NetworkInterceptOwner::Inspector)
        || sink.matches(request.url(), NetworkInterceptionPhase::ResponseStarted, NetworkInterceptOwner::Inspector);
}

bool FrameNetworkAgentProxy::shouldInterceptRequest(const ResourceLoader& loader)
{
    if (!m_enabled)
        return false;

    Ref page = m_page;

    if (loader.options().serviceWorkerRegistrationIdentifier)
        return false;

    return page->networkInterceptionSink().matches(loader.url(), NetworkInterceptionPhase::BeforeRequestSent, NetworkInterceptOwner::Inspector);
}

bool FrameNetworkAgentProxy::shouldInterceptResponse(const ResourceResponse& response)
{
    if (!m_enabled)
        return false;

    Ref page = m_page;

    return page->networkInterceptionSink().matches(response.url(), NetworkInterceptionPhase::ResponseStarted, NetworkInterceptOwner::Inspector);
}

void FrameNetworkAgentProxy::interceptRequest(ResourceLoader& loader, Function<void(const ResourceRequest&)>&& handler)
{
    auto identifier = loader.identifier();
    if (!identifier) {
        handler(loader.request());
        return;
    }

    Ref page = m_page;

    // Keep the request to report before the continuation moves into the sink.
    ResourceRequest request = loader.request();
    // The sink takes the continuation only if it pauses the load. A load that is already paused
    // goes on, like in the single-process agent.
    if (!page->networkInterceptionSink().pauseRequestForInspector(loader, WTF::move(handler))) {
        handler(request);
        return;
    }

    protect(WebProcess::singleton().parentProcessConnection())->send(
        Messages::ProxyingNetworkAgent::RequestIntercepted(qualifyResourceID(*identifier), request),
        page->identifier());
}

void FrameNetworkAgentProxy::interceptResponse(const ResourceResponse& response, ResourceLoaderIdentifier identifier, CompletionHandler<void(const ResourceResponse&, RefPtr<FragmentedSharedBuffer>)>&& handler)
{
    Ref page = m_page;

    // The sink takes the continuation only if it pauses the response.
    if (!page->networkInterceptionSink().pauseResponseForInspector(identifier, response, WTF::move(handler))) {
        ASSERT_NOT_REACHED();
        handler(response, nullptr);
        return;
    }

    protect(WebProcess::singleton().parentProcessConnection())->send(
        Messages::ProxyingNetworkAgent::ResponseIntercepted(qualifyResourceID(identifier), response),
        page->identifier());
}

} // namespace WebKit
