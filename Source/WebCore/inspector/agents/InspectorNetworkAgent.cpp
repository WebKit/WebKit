/*
 * Copyright (C) 2011 Google Inc. All rights reserved.
 * Copyright (C) 2015-2025 Apple Inc. All rights reserved.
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
#include "InspectorNetworkAgent.h"

#include "CachedCSSStyleSheet.h"
#include "CachedRawResource.h"
#include "CachedResource.h"
#include "CachedResourceRequestInitiatorTypes.h"
#include "CachedScript.h"
#include "CertificateInfo.h"
#include "CookieJar.h"
#include "DocumentInlines.h"
#include "DocumentLoader.h"
#include "DocumentThreadableLoader.h"
#include "DocumentView.h"
#include "FormData.h"
#include "FrameInspectorController.h"
#include "FrameLoader.h"
#include "HTTPHeaderMap.h"
#include "HTTPHeaderNames.h"
#include "HTTPParsers.h"
#include "InspectorDOMAgent.h"
#include "InspectorNetworkIntercept.h"
#include "InspectorResourceType.h"
#include "InspectorResourceUtilities.h"
#include "InspectorTimelineAgent.h"
#include "InstrumentingAgents.h"
#include "JSDOMWindowCustom.h"
#include "JSWebSocket.h"
#include "LoaderStrategy.h"
#include "LocalFrame.h"
#include "MIMETypeRegistry.h"
#include "MemoryCache.h"
#include "Page.h"
#include "PageInspectorController.h"
#include "PlatformStrategies.h"
#include "ProgressTracker.h"
#include "RenderObjectInlines.h"
#include "ResourceError.h"
#include "ResourceLoader.h"
#include "ResourceRequest.h"
#include "ResourceResponse.h"
#include "ScriptableDocumentParser.h"
#include "SubresourceLoader.h"
#include "TextResourceDecoder.h"
#include "ThreadableLoaderClient.h"
#include "ThreadableWebSocketChannel.h"
#include "WebConsoleAgent.h"
#include "WebCorePersistentCoders.h"
#include "WebInjectedScriptManager.h"
#include "WebSocket.h"
#include "WebSocketFrame.h"
#include <JavaScriptCore/IdentifiersFactory.h>
#include <JavaScriptCore/InjectedScript.h>
#include <JavaScriptCore/InjectedScriptManager.h>
#include <JavaScriptCore/InspectorProtocolObjects.h>
#include <JavaScriptCore/JSCInlines.h>
#include <WebCore/HTTPStatusCodes.h>
#include <tuple>
#include <wtf/JSONValues.h>
#include <wtf/Lock.h>
#include <wtf/RefPtr.h>
#include <wtf/Stopwatch.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/URL.h>
#include <wtf/persistence/PersistentEncoder.h>
#include <wtf/text/Base64.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/WTFString.h>

typedef Inspector::NetworkBackendDispatcherHandler::LoadResourceCallback LoadResourceCallback;

namespace WebCore {

using namespace Inspector;

WTF_MAKE_TZONE_ALLOCATED_IMPL(InspectorNetworkAgent);

namespace {

Ref<Inspector::Protocol::Network::WebSocketFrame> buildWebSocketMessage(const WebSocketFrame& frame)
{
    return Inspector::Protocol::Network::WebSocketFrame::create()
        .setOpcode(frame.opCode)
        .setMask(frame.masked)
        .setPayloadData(frame.opCode == WebSocketFrame::OpCodeText ? String::fromUTF8WithLatin1Fallback(frame.payload) : base64EncodeToString(frame.payload))
        .setPayloadLength(frame.payload.size())
        .release();
}

} // namespace

InspectorNetworkAgent::InspectorNetworkAgent(WebAgentContext& context, const NetworkResourcesData::Settings& networkResourcesDataSettings)
    : Inspector::NetworkAgentInstrumentation(context)
    , m_frontendDispatcher(makeUniqueRef<Inspector::NetworkFrontendDispatcher>(context.frontendRouter))
    , m_backendDispatcher(Inspector::NetworkBackendDispatcher::create(protect(context.backendDispatcher), this))
    , m_injectedScriptManager(context.injectedScriptManager)
    , m_resourcesData(makeUniqueRef<NetworkResourcesData>(networkResourcesDataSettings))
{
}

InspectorNetworkAgent::~InspectorNetworkAgent() = default;

void InspectorNetworkAgent::didCreateFrontendAndBackend()
{
}

void InspectorNetworkAgent::willDestroyFrontendAndBackend(Inspector::DisconnectReason)
{
    std::ignore = disable();
}

Ref<Inspector::Protocol::Network::ResourceTiming> InspectorNetworkAgent::buildObjectForTiming(const NetworkLoadMetrics& timing, ResourceLoader& resourceLoader)
{
    return ResourceUtilities::buildObjectForTiming(timing, resourceLoader.loadTiming().startTime(), [&](MonotonicTime time) {
        return protect(environment())->executionStopwatch().elapsedTimeSince(time).seconds();
    });
}

static Ref<Inspector::Protocol::Network::Request> buildObjectForResourceRequest(const ResourceRequest& request, ResourceLoader* resourceLoader)
{
    return ResourceUtilities::buildObjectForResourceRequest(request, ResourceUtilities::copyRequestExtras(request, resourceLoader));
}

// The web process only receives a sanitized response, so ask the network process for the one it received.
static std::optional<ResourceResponse> unsanitizedResponse(ResourceLoaderIdentifier identifier, const ResourceResponse& sanitizedResponse)
{
    if (!platformStrategies()->loaderStrategy()->havePerformedSecurityChecks(sanitizedResponse))
        return std::nullopt;

    std::optional<ResourceResponse> realResponse;
    callOnMainThreadAndWait([&] {
        // We do not need to isolate response since it comes straight from IPC, but we might want to isolate it for extra safety.
        auto response = platformStrategies()->loaderStrategy()->responseFromResourceLoadIdentifier(identifier);
        if (!response.isNull())
            realResponse = WTF::move(response);
    });
    return realResponse;
}

NODELETE static Inspector::Protocol::Network::Response::Source responseSource(ResourceResponse::Source source)
{
    switch (source) {
    case ResourceResponse::Source::DOMCache:
    case ResourceResponse::Source::LegacyApplicationCachePlaceholder:
    case ResourceResponse::Source::Unknown:
        return Inspector::Protocol::Network::Response::Source::Unknown;
    case ResourceResponse::Source::Network:
        return Inspector::Protocol::Network::Response::Source::Network;
    case ResourceResponse::Source::MemoryCache:
    case ResourceResponse::Source::MemoryCacheAfterValidation:
        return Inspector::Protocol::Network::Response::Source::MemoryCache;
    case ResourceResponse::Source::DiskCache:
    case ResourceResponse::Source::DiskCacheAfterValidation:
        return Inspector::Protocol::Network::Response::Source::DiskCache;
    case ResourceResponse::Source::ServiceWorker:
        return Inspector::Protocol::Network::Response::Source::ServiceWorker;
    case ResourceResponse::Source::InspectorOverride:
        return Inspector::Protocol::Network::Response::Source::InspectorOverride;
    }

    ASSERT_NOT_REACHED();
    return Inspector::Protocol::Network::Response::Source::Unknown;
}

RefPtr<Inspector::Protocol::Network::Response> InspectorNetworkAgent::buildObjectForResourceResponse(const ResourceResponse& response, ResourceLoader* resourceLoader)
{
    if (response.isNull())
        return nullptr;

    auto responseObject = Inspector::Protocol::Network::Response::create()
        .setUrl(response.url().string())
        .setStatus(response.httpStatusCode())
        .setStatusText(response.httpStatusText())
        .setHeaders(ResourceUtilities::buildObjectForHeaders(response.httpHeaderFields()))
        .setMimeType(response.mimeType())
        .setSource(responseSource(response.source()))
        .release();

    if (resourceLoader) {
        auto* metrics = response.deprecatedNetworkLoadMetricsOrNull();
        responseObject->setTiming(buildObjectForTiming(metrics ? *metrics : NetworkLoadMetrics::emptyMetrics(), *resourceLoader));
    }

    if (auto& certificateInfo = response.certificateInfo())
        responseObject->setSecurity(ResourceUtilities::buildObjectForSecurity(*certificateInfo));

    return responseObject;
}

Ref<Inspector::Protocol::Network::CachedResource> InspectorNetworkAgent::buildObjectForCachedResource(CachedResource* cachedResource, const URL& url)
{
    auto resourceObject = Inspector::Protocol::Network::CachedResource::create()
        .setUrl(url.string())
        .setType(ResourceUtilities::cachedResourceTypeToProtocol(*cachedResource))
        .setBodySize(cachedResource->encodedSize())
        .release();

    if (auto resourceResponse = buildObjectForResourceResponse(cachedResource->response(), protect(cachedResource->loader())))
        resourceObject->setResponse(resourceResponse.releaseNonNull());

    String sourceMappingURL = ResourceUtilities::sourceMapURLForResource(cachedResource);
    if (!sourceMappingURL.isEmpty())
        resourceObject->setSourceMapURL(sourceMappingURL);

    return resourceObject;
}

double InspectorNetworkAgent::timestamp()
{
    return protect(protect(environment())->executionStopwatch())->elapsedTime().seconds();
}

String InspectorNetworkAgent::requestIdentifier(ResourceLoaderIdentifier identifier) const
{
    auto iterator = m_documentRequestIdentifiers.find(identifier);
    if (iterator != m_documentRequestIdentifiers.end())
        return iterator->value;
    return IdentifiersFactory::requestId(identifier.toUInt64());
}

void InspectorNetworkAgent::willSendRequest(ResourceLoaderIdentifier identifier, DocumentLoader* loader, ResourceRequest& request, const ResourceResponse& redirectResponse, Inspector::ResourceType type, ResourceLoader* resourceLoader)
{
    // A redirect hop's request is rebuilt by the network layer without the hidden bit.
    if (request.hiddenFromInspector() || m_hiddenRequestIdentifiers.contains(identifier)) {
        m_hiddenRequestIdentifiers.add(identifier);
        return;
    }

    double sendTimestamp = timestamp();
    WallTime walltime = WallTime::now();

    auto frameId = frameIdentifier(loader);
    auto loaderId = loaderIdentifier(loader);
    // A redirect can make a navigation continue in another process, where its ResourceLoader has a different
    // identifier. The loader identifier stays the same, so use it to keep one request identifier for the whole
    // load. A process that takes over a load after its response reports a new request, as it has no redirect.
    if (type == ResourceType::Document && !platformStrategies()->loaderStrategy()->hasExistingNetworkLoadToResume())
        m_documentRequestIdentifiers.set(identifier, loaderId);
    auto requestId = requestIdentifier(identifier);
    String targetId = request.initiatorIdentifier();


    m_resourcesData->resourceCreated(requestId.impl(), loaderId.impl(), type);

    for (auto& entry : m_extraRequestHeaders)
        request.setHTTPHeaderField(entry.key, entry.value);

    auto protocolResourceType = ResourceUtilities::resourceTypeToProtocol(type);

    RefPtr document = loader && loader->frame() ? loader->frame()->document() : nullptr;
    auto initiatorObject = buildInitiatorObject(document, &request);

    String url = loader ? loader->url().string() : request.url().string();
    std::optional<Inspector::Protocol::Page::ResourceType> typePayload;
    if (type != ResourceType::Other)
        typePayload = protocolResourceType;
    auto& effectiveRedirectResponse = loader && type == ResourceType::Document && redirectResponse.isNull() ? loader->redirectResponseFromPreviousProcessForInspector() : redirectResponse;
    auto realRedirectResponse = redirectResponse.isNull() ? std::nullopt : unsanitizedResponse(identifier, redirectResponse);
    m_frontendDispatcher->requestWillBeSent(requestId, frameId, loaderId, url, buildObjectForResourceRequest(request, resourceLoader), sendTimestamp, walltime.secondsSinceEpoch().seconds(), WTF::move(initiatorObject), buildObjectForResourceResponse(realRedirectResponse ? *realRedirectResponse : effectiveRedirectResponse, nullptr), WTF::move(typePayload), targetId);
}

static ResourceType resourceTypeForCachedResource(const CachedResource* resource)
{
    if (resource)
        return ResourceUtilities::inspectorResourceType(*resource);

    return ResourceType::Other;
}

NODELETE static ResourceType resourceTypeForLoadType(UncachedLoadType loadType)
{
    switch (loadType) {
    case UncachedLoadType::Ping:
        return ResourceType::Ping;
    case UncachedLoadType::Beacon:
        return ResourceType::Beacon;
    }

    ASSERT_NOT_REACHED();
    return ResourceType::Other;
}

void InspectorNetworkAgent::willSendRequest(ResourceLoaderIdentifier identifier, DocumentLoader* loader, ResourceRequest& request, const ResourceResponse& redirectResponse, const CachedResource* cachedResource, ResourceLoader* resourceLoader)
{
    Inspector::ResourceType type = ResourceType::Other;
    if (m_loadingXHRSynchronously || request.requester() == ResourceRequestRequester::XHR)
        type = ResourceType::XHR;
    else if (request.requester() == ResourceRequestRequester::Fetch)
        type = ResourceType::Fetch;
    else if (loader && equalIgnoringFragmentIdentifier(request.url(), loader->url()) && !loader->isCommitted())
        type = ResourceType::Document;
    else if (loader) {
        for (auto& linkIcon : loader->linkIcons()) {
            if (equalIgnoringFragmentIdentifier(request.url(), linkIcon.url)) {
                type = ResourceType::Image;
                break;
            }
        }
    }
    if (type == ResourceType::Other) {
        RefPtr<const CachedResource> updatedCachedResource;
        if (!cachedResource && loader)
            updatedCachedResource = ResourceUtilities::cachedResource(protect(loader->frame()), request.url());
        else
            updatedCachedResource = cachedResource;
        type = resourceTypeForCachedResource(updatedCachedResource);
    }
    willSendRequest(identifier, loader, request, redirectResponse, type, resourceLoader);
}

void InspectorNetworkAgent::willSendRequestOfType(ResourceLoaderIdentifier identifier, DocumentLoader* loader, ResourceRequest& request, UncachedLoadType loadType)
{
    willSendRequest(identifier, loader, request, ResourceResponse(), resourceTypeForLoadType(loadType), nullptr);
}

void InspectorNetworkAgent::didReceiveResponse(ResourceLoaderIdentifier identifier, DocumentLoader* loader, const ResourceResponse& response, ResourceLoader* resourceLoader)
{
    if (m_hiddenRequestIdentifiers.contains(identifier))
        return;

    String requestId = requestIdentifier(identifier);

    auto realResponse = unsanitizedResponse(identifier, response);

    auto resourceResponse = buildObjectForResourceResponse(realResponse ? *realResponse : response, resourceLoader);
    ASSERT(resourceResponse);

    bool isNotModified = response.httpStatusCode() == httpStatus304NotModified;

    RefPtr<CachedResource> cachedResource;
    if (auto* subresourceLoader = dynamicDowncast<SubresourceLoader>(resourceLoader); subresourceLoader && !isNotModified)
        cachedResource = subresourceLoader->cachedResource();
    if (!cachedResource && loader)
        cachedResource = ResourceUtilities::cachedResource(protect(loader->frame()), response.url());

    if (cachedResource) {
        // Use mime type from cached resource in case the one in response is empty.
        if (resourceResponse && response.mimeType().isEmpty())
            resourceResponse->setString("mimeType"_s, cachedResource->response().mimeType().impl());
        m_resourcesData->addCachedResource(requestId.impl(), cachedResource);
    }

    Inspector::ResourceType type = m_resourcesData->resourceType(requestId.impl());
    Inspector::ResourceType newType = cachedResource ? ResourceUtilities::inspectorResourceType(*cachedResource) : type;

    // FIXME: ResourceType::XHR is returned for CachedResource::Type::RawResource, it should be ResourceType::Other unless it truly is an XHR.
    // 'Raw' is used for loading worker scripts, and those should stay as 'Script' and not change to 'XHR' type.
    if (type != newType && newType != ResourceType::XHR && newType != ResourceType::Other)
        type = newType;
    
    // FIXME: <webkit.org/b/216125> 304 Not Modified responses for XHR/Fetch do not have all their information from the cache.
    if (isNotModified && (type == ResourceType::XHR || type == ResourceType::Fetch) && (!cachedResource || !cachedResource->encodedSize())) {
        if (auto previousResourceData = m_resourcesData->dataForURL(protect(response.url().string())); previousResourceData && previousResourceData->hasContent()) {
            // Take a reference to the content: making room for it can evict previousResourceData and clear its content.
            m_resourcesData->setResourceContent(requestId.impl(), RefPtr { previousResourceData->content() }, previousResourceData->base64Encoded());

            resourceResponse->setString("mimeType"_s, previousResourceData->mimeType());

            resourceResponse->setInteger("status"_s, previousResourceData->httpStatusCode());
            resourceResponse->setString("statusText"_s, previousResourceData->httpStatusText());

            resourceResponse->setString("source"_s, Inspector::Protocol::Helpers::getEnumConstantValue(Inspector::Protocol::Network::Response::Source::DiskCache).impl());
        }
    }

    Inspector::Protocol::Network::FrameId frameId = frameIdentifier(loader);
    Inspector::Protocol::Network::LoaderId loaderId = loaderIdentifier(loader);

    m_resourcesData->responseReceived(requestId.impl(), frameId.impl(), response, type, shouldForceBufferingNetworkResourceData());

    m_frontendDispatcher->responseReceived(requestId, frameId, loaderId, timestamp(), ResourceUtilities::resourceTypeToProtocol(type), resourceResponse.releaseNonNull());

    // If we revalidated the resource and got Not modified, send content length following didReceiveResponse
    // as there will be no calls to didReceiveData from the network stack.
    if (isNotModified && cachedResource && cachedResource->encodedSize())
        didReceiveData(identifier, nullptr, cachedResource->encodedSize(), 0);
}

void InspectorNetworkAgent::didReceiveData(ResourceLoaderIdentifier identifier, const SharedBuffer* data, int expectedDataLength, int encodedDataLength)
{
    if (m_hiddenRequestIdentifiers.contains(identifier))
        return;

    String requestId = requestIdentifier(identifier);

    if (data) {
        NetworkResourcesData::ResourceData const* resourceData = m_resourcesData->maybeAddResourceData(requestId.impl(), *data);

        // For a synchronous XHR, if we didn't add data then we can apply it here as base64 encoded content.
        // Often the data is text and we would have a decoder, but for non-text we won't have a decoder.
        // Sync XHRs may not have a cached resource, while non-sync XHRs usually transfer data over on completion.
        if (m_loadingXHRSynchronously && resourceData && !resourceData->hasBufferedData() && !resourceData->cachedResource())
            m_resourcesData->setResourceContent(requestId.impl(), base64EncodeToString(data->span()).get(), true);
    }

    m_frontendDispatcher->dataReceived(requestId, timestamp(), expectedDataLength, encodedDataLength);
}

void InspectorNetworkAgent::didFinishLoading(ResourceLoaderIdentifier identifier, DocumentLoader* loader, const NetworkLoadMetrics& networkLoadMetrics, ResourceLoader*)
{
    if (m_hiddenRequestIdentifiers.remove(identifier))
        return;

    double elapsedFinishTime;
    if (networkLoadMetrics.responseEnd)
        elapsedFinishTime = protect(environment())->executionStopwatch().elapsedTimeSince(networkLoadMetrics.responseEnd).seconds();
    else
        elapsedFinishTime = timestamp();

    String requestId = requestIdentifier(identifier);
    if (loader && loader->frameLoader() && m_resourcesData->resourceType(requestId.impl()) == ResourceType::Document)
        m_resourcesData->addResourceSharedBuffer(requestId.impl(), protect(loader->frameLoader()->documentLoader())->mainResourceData(), StringImpl::createOrNull(protect(loader->frame()->document())->encoding()));

    m_resourcesData->loadingFinished(requestId.impl());

    String sourceMappingURL;
    NetworkResourcesData::ResourceData const* resourceData = m_resourcesData->data(requestId.impl());
    if (resourceData && resourceData->cachedResource())
        sourceMappingURL = ResourceUtilities::sourceMapURLForResource(protect(resourceData->cachedResource()));

    std::optional<NetworkLoadMetrics> realMetrics;
    if (platformStrategies()->loaderStrategy()->shouldPerformSecurityChecks() && !networkLoadMetrics.isComplete()) {
        callOnMainThreadAndWait([&] {
            realMetrics = platformStrategies()->loaderStrategy()->networkMetricsFromResourceLoadIdentifier(identifier).isolatedCopy();
        });
    }
    auto metrics = ResourceUtilities::buildObjectForMetrics(realMetrics ? *realMetrics : networkLoadMetrics);

    m_frontendDispatcher->loadingFinished(requestId, elapsedFinishTime, sourceMappingURL, WTF::move(metrics));
    m_documentRequestIdentifiers.remove(identifier);
}

void InspectorNetworkAgent::didFailLoading(ResourceLoaderIdentifier identifier, DocumentLoader* loader, const ResourceError& error, LoadWillContinueInAnotherProcess loadWillContinueInAnotherProcess)
{
    if (m_hiddenRequestIdentifiers.remove(identifier))
        return;

    String requestId = requestIdentifier(identifier);
    m_documentRequestIdentifiers.remove(identifier);
    m_resourcesData->loadingFailed(requestId.impl());

    if (loadWillContinueInAnotherProcess == LoadWillContinueInAnotherProcess::Yes)
        return;

    if (loader && m_resourcesData->resourceType(requestId.impl()) == ResourceType::Document) {
        RefPtr frame = loader->frame();
        if (frame && frame->loader().documentLoader() && frame->document()) {
            m_resourcesData->addResourceSharedBuffer(requestId.impl(),
                protect(frame->loader().documentLoader())->mainResourceData(),
                StringImpl::createOrNull(protect(frame->document())->encoding()));
        }
    }

    m_frontendDispatcher->loadingFailed(requestId, timestamp(), error.localizedDescription(), error.isCancellation());
}

void InspectorNetworkAgent::didLoadResourceFromMemoryCache(DocumentLoader* loader, CachedResource& resource, const URL& url)
{
    ASSERT(loader);
    if (!loader)
        return;

    auto identifier = ResourceLoaderIdentifier::generate();
    String requestId = IdentifiersFactory::requestId(identifier.toUInt64());
    Inspector::Protocol::Network::LoaderId loaderId = loaderIdentifier(loader);
    Inspector::Protocol::Network::FrameId frameId = frameIdentifier(loader);

    m_resourcesData->resourceCreated(requestId.impl(), loaderId.impl(), resource);

    auto initiatorObject = buildInitiatorObject(protect(loader->frame() ? loader->frame()->document() : nullptr), &protect(resource)->resourceRequest());

    // FIXME: It would be ideal to generate the Network.Response with the MemoryCache source
    // instead of whatever ResourceResponse::Source the CachedResources's response has.
    // The frontend already knows for certain that this was served from the memory cache.

    m_frontendDispatcher->requestServedFromMemoryCache(requestId, frameId, loaderId, loader->url().string(), timestamp(), WTF::move(initiatorObject), buildObjectForCachedResource(&resource, url));
}

void InspectorNetworkAgent::setInitialScriptContent(ResourceLoaderIdentifier identifier, const String& sourceString)
{
    m_resourcesData->setResourceContent(IdentifiersFactory::requestId(identifier.toUInt64()).get(), sourceString.impl());
}

void InspectorNetworkAgent::didReceiveScriptResponse(ResourceLoaderIdentifier identifier)
{
    m_resourcesData->setResourceType(IdentifiersFactory::requestId(identifier.toUInt64()).get(), ResourceType::Script);
}

void InspectorNetworkAgent::didReceiveThreadableLoaderResponse(ResourceLoaderIdentifier identifier, DocumentThreadableLoader& documentThreadableLoader)
{
    String initiatorType = documentThreadableLoader.options().initiatorType;
    if (initiatorType == cachedResourceRequestInitiatorTypes().fetch)
        m_resourcesData->setResourceType(IdentifiersFactory::requestId(identifier.toUInt64()).get(), ResourceType::Fetch);
    else if (initiatorType == cachedResourceRequestInitiatorTypes().xmlhttprequest)
        m_resourcesData->setResourceType(IdentifiersFactory::requestId(identifier.toUInt64()).get(), ResourceType::XHR);
}

void InspectorNetworkAgent::willLoadXHRSynchronously()
{
    m_loadingXHRSynchronously = true;
}

void InspectorNetworkAgent::didLoadXHRSynchronously()
{
    m_loadingXHRSynchronously = false;
}

void InspectorNetworkAgent::willDestroyCachedResource(CachedResource& cachedResource)
{
    auto requestIds = m_resourcesData->removeCachedResource(&cachedResource);
    if (!requestIds.size())
        return;

    String content;
    bool base64Encoded;
    if (!ResourceUtilities::cachedResourceContent(cachedResource, &content, &base64Encoded))
        return;

    for (auto& id : requestIds)
        m_resourcesData->setResourceContent(id, content.impl(), base64Encoded);
}

void InspectorNetworkAgent::willRecalculateStyle()
{
    m_isRecalculatingStyle = true;
}

void InspectorNetworkAgent::didRecalculateStyle()
{
    m_isRecalculatingStyle = false;
    m_styleRecalculationInitiator = nullptr;
}

void InspectorNetworkAgent::didScheduleStyleRecalculation(Document& document)
{
    if (!m_styleRecalculationInitiator)
        m_styleRecalculationInitiator = buildInitiatorObject(&document);
}

Ref<Inspector::Protocol::Network::Initiator> InspectorNetworkAgent::buildInitiatorObject(Document* document, const ResourceRequest* resourceRequest)
{
    Ref instrumentingAgents = m_instrumentingAgents.get();
    auto data = ResourceUtilities::copyInitiatorData(document, resourceRequest, instrumentingAgents);

    // A load triggered by style resolution has no script or parser on the stack by the time it
    // starts, so fall back to the initiator captured when the recalculation was scheduled.
    if (!data.isAttributed() && m_isRecalculatingStyle && m_styleRecalculationInitiator)
        return *m_styleRecalculationInitiator;

    return ResourceUtilities::buildInitiatorObject(data);
}

void InspectorNetworkAgent::didCreateWebSocket(WebSocketChannelIdentifier identifier, const URL& requestURL)
{
    // FIXME: Send the creating document's frameId and loaderId here, as FrameNetworkAgentProxy does, once the frontend files a non-Site-Isolation socket under its real frame instead of the main frame. https://bugs.webkit.org/show_bug.cgi?id=332480
    m_frontendDispatcher->webSocketCreated(IdentifiersFactory::requestId(identifier.toUInt64()), requestURL.string(), { }, { });
}

void InspectorNetworkAgent::willSendWebSocketHandshakeRequest(WebSocketChannelIdentifier, ResourceRequest& request)
{
    for (auto& entry : m_extraRequestHeaders)
        request.setHTTPHeaderField(entry.key, entry.value);
}

void InspectorNetworkAgent::didSendWebSocketHandshakeRequest(WebSocketChannelIdentifier identifier, const ResourceRequest& request)
{
    auto requestObject = Inspector::Protocol::Network::WebSocketRequest::create()
        .setHeaders(ResourceUtilities::buildObjectForHeaders(request.httpHeaderFields()))
        .release();
    m_frontendDispatcher->webSocketWillSendHandshakeRequest(IdentifiersFactory::requestId(identifier.toUInt64()), timestamp(), WallTime::now().secondsSinceEpoch().seconds(), WTF::move(requestObject));
}

void InspectorNetworkAgent::didReceiveWebSocketHandshakeResponse(WebSocketChannelIdentifier identifier, const ResourceResponse& response)
{
    auto responseObject = Inspector::Protocol::Network::WebSocketResponse::create()
        .setStatus(response.httpStatusCode())
        .setStatusText(response.httpStatusText())
        .setHeaders(ResourceUtilities::buildObjectForHeaders(response.httpHeaderFields()))
        .release();
    m_frontendDispatcher->webSocketHandshakeResponseReceived(IdentifiersFactory::requestId(identifier.toUInt64()), timestamp(), WTF::move(responseObject));
}

void InspectorNetworkAgent::didCloseWebSocket(WebSocketChannelIdentifier identifier)
{
    m_frontendDispatcher->webSocketClosed(IdentifiersFactory::requestId(identifier.toUInt64()), timestamp());
}

void InspectorNetworkAgent::didReceiveWebSocketFrame(WebSocketChannelIdentifier identifier, const WebSocketFrame& frame)
{
    m_frontendDispatcher->webSocketFrameReceived(IdentifiersFactory::requestId(identifier.toUInt64()), timestamp(), buildWebSocketMessage(frame));
}
void InspectorNetworkAgent::didSendWebSocketFrame(WebSocketChannelIdentifier identifier, const WebSocketFrame& frame)
{
    m_frontendDispatcher->webSocketFrameSent(IdentifiersFactory::requestId(identifier.toUInt64()), timestamp(), buildWebSocketMessage(frame));
}

void InspectorNetworkAgent::didReceiveWebSocketFrameError(WebSocketChannelIdentifier identifier, const String& errorMessage)
{
    m_frontendDispatcher->webSocketFrameError(IdentifiersFactory::requestId(identifier.toUInt64()), timestamp(), errorMessage);
}

Inspector::Protocol::ErrorStringOr<void> InspectorNetworkAgent::enable()
{
    m_enabled = true;
    Ref { m_instrumentingAgents.get() }->setEnabledNetworkAgent(this);

    {
        Locker locker { WebSocket::allActiveWebSocketsLock() };

        for (Ref webSocket : activeWebSockets()) {
            RefPtr document = dynamicDowncast<Document>(webSocket->scriptExecutionContext());
            if (!document)
                continue;

            RefPtr channel = webSocket->channel();

            auto identifier = channel->progressIdentifier();
            didCreateWebSocket(identifier, webSocket->url());

            auto cookieRequestHeaderFieldValue = [weakDocument = WeakPtr<Document, WeakPtrImplWithEventTargetData> { document }](const URL& url) -> String {
                RefPtr protectedDocument = weakDocument;
                if (!protectedDocument)
                    return { };
                RefPtr page = protectedDocument->page();
                if (!page)
                    return { };
                return protect(page->cookieJar())->cookieRequestHeaderFieldValue(*protectedDocument, url);
            };
            didSendWebSocketHandshakeRequest(identifier, channel->clientHandshakeRequest(WTF::move(cookieRequestHeaderFieldValue)));

            if (channel->isConnected())
                didReceiveWebSocketHandshakeResponse(identifier, channel->serverHandshakeResponse());

            if (webSocket->readyState() == WebSocket::CLOSED)
                didCloseWebSocket(identifier);
        }
    }

    return { };
}

Inspector::Protocol::ErrorStringOr<void> InspectorNetworkAgent::disable()
{
    m_enabled = false;
    m_interceptionEnabled = false;
    m_intercepts.clear();
    Ref { m_instrumentingAgents.get() }->setEnabledNetworkAgent(nullptr);
    m_resourcesData->clear();
    m_extraRequestHeaders.clear();
    m_documentRequestIdentifiers.clear();

    continuePendingRequests();
    continuePendingResponses();

    std::ignore = setResourceCachingDisabled(false);

#if ENABLE(INSPECTOR_NETWORK_THROTTLING)
    setEmulatedConditions(std::nullopt, std::nullopt);
#endif

    return { };
}

NODELETE static NetworkStage networkStageFromProtocol(Inspector::Protocol::Network::NetworkStage stage)
{
    switch (stage) {
    case Inspector::Protocol::Network::NetworkStage::Request:
        return NetworkStage::Request;
    case Inspector::Protocol::Network::NetworkStage::Response:
        return NetworkStage::Response;
    default:
        RELEASE_ASSERT_NOT_REACHED();
        return NetworkStage::Request;
    }
}

bool InspectorNetworkAgent::shouldIntercept(const URL& url, Inspector::Protocol::Network::NetworkStage networkStage)
{
    String urlString = url.stringWithoutFragmentIdentifier();
    if (urlString.isEmpty())
        return false;

    for (auto& intercept : m_intercepts) {
        if (intercept.matches(urlString, networkStageFromProtocol(networkStage)))
            return true;
    }

    return false;
}

void InspectorNetworkAgent::continuePendingRequests()
{
    for (auto& pendingRequest : m_pendingInterceptRequests.values())
        pendingRequest->continueWithOriginalRequest();
    m_pendingInterceptRequests.clear();
}

void InspectorNetworkAgent::continuePendingResponses()
{
    for (auto& pendingInterceptResponse : m_pendingInterceptResponses.values())
        pendingInterceptResponse->respondWithOriginalResponse();
    m_pendingInterceptResponses.clear();
}

Inspector::Protocol::ErrorStringOr<void> InspectorNetworkAgent::setExtraHTTPHeaders(Ref<JSON::Object>&& headersMoveIn)
{
    const Ref headers = WTF::move(headersMoveIn);
    m_extraRequestHeaders.clear();

    for (auto& entry : headers.get()) {
        String stringValue = protect(entry.value)->asString();
        if (!stringValue.isNull())
            m_extraRequestHeaders.set(entry.key.get(), stringValue);
    }

    return { };
}

void InspectorNetworkAgent::getResponseBody(const Inspector::Protocol::Network::RequestId& requestId, Ref<GetResponseBodyCallback>&& callbackMoveIn)
{
    const Ref callback = WTF::move(callbackMoveIn);
    NetworkResourcesData::ResourceData const* resourceData = m_resourcesData->data(requestId.impl());
    if (!resourceData) {
        callback->sendFailure("Missing resource for given requestId"_s);
        return;
    }

    if (resourceData->hasContent()) {
        callback->sendSuccess(resourceData->content(), resourceData->base64Encoded());
        return;
    }

    if (resourceData->isContentEvicted()) {
        callback->sendFailure("Resource content was evicted from inspector cache"_s);
        return;
    }

    if (resourceData->buffer() && resourceData->textEncodingName()) {
        String body;
        if (ResourceUtilities::sharedBufferContent(resourceData->buffer(), resourceData->textEncodingName(), false, &body)) {
            callback->sendSuccess(body, false);
            return;
        }
    }

    if (resourceData->cachedResource()) {
        String body;
        bool base64Encoded;
        if (ResourceUtilities::cachedResourceContent(protect(*resourceData->cachedResource()), &body, &base64Encoded)) {
            callback->sendSuccess(body, base64Encoded);
            return;
        }
    }

    callback->sendFailure("Missing content of resource for given requestId"_s);
}

Inspector::Protocol::ErrorStringOr<void> InspectorNetworkAgent::setResourceCachingDisabled(bool disabled)
{
    setResourceCachingDisabledInternal(disabled);

    return { };
}

Inspector::Protocol::ErrorStringOr<void> InspectorNetworkAgent::setClearResourceDataOnNavigate(bool clearResourceDataOnNavigate)
{
    m_clearResourceDataOnNavigate = clearResourceDataOnNavigate;

    return { };
}

void InspectorNetworkAgent::loadResource(const Inspector::Protocol::Network::FrameId& frameId, const String& urlString, Ref<LoadResourceCallback>&& callbackMoveIn)
{
    Ref callback = WTF::move(callbackMoveIn);
    Inspector::Protocol::ErrorString errorString;
    RefPtr context = scriptExecutionContext(errorString, frameId);
    if (!context) {
        callback->sendFailure(errorString);
        return;
    }

    ResourceUtilities::loadResource(*context, urlString, [callback = WTF::move(callback)](std::expected<std::tuple<String, String, int>, String>&& result) mutable {
        if (result) {
            auto& [content, mimeType, status] = result.value();
            callback->sendSuccess(content, mimeType, status);
        } else
            callback->sendFailure(result.error());
    });
}

void InspectorNetworkAgent::getSerializedCertificate(const Inspector::Protocol::Network::RequestId& requestId, Ref<GetSerializedCertificateCallback>&& callbackMoveIn)
{
    const Ref callback = WTF::move(callbackMoveIn);
    auto* resourceData = m_resourcesData->data(requestId.impl());
    if (!resourceData) {
        callback->sendFailure("Missing resource for given requestId"_s);
        return;
    }

    auto& certificate = resourceData->certificateInfo();
    if (!certificate || certificate.value().isEmpty()) {
        callback->sendFailure("Missing certificate of resource for given requestId"_s);
        return;
    }

    WTF::Persistence::Encoder encoder;
    WTF::Persistence::Coder<WebCore::CertificateInfo>::encodeForPersistence(encoder, certificate.value());
    callback->sendSuccess(base64EncodeToString(encoder.span()));
}

RefPtr<WebSocket> InspectorNetworkAgent::webSocketForRequestId(const Inspector::Protocol::Network::RequestId& requestId)
{
    Locker locker { WebSocket::allActiveWebSocketsLock() };

    for (Ref webSocket : activeWebSockets()) {
        if (equal(IdentifiersFactory::requestId(webSocket->channel()->progressIdentifier().toUInt64()).get(), requestId.impl()))
            return webSocket;
    }

    return nullptr;
}

static JSC::JSValue webSocketAsScriptValue(JSC::JSGlobalObject& state, WebSocket& webSocket)
{
    JSC::JSLockHolder lock(&state);
    return toJS(&state, deprecatedGlobalObjectForPrototype(&state), webSocket);
}

void InspectorNetworkAgent::resolveWebSocket(const Inspector::Protocol::Network::RequestId& requestId, const String& objectGroup, Ref<ResolveWebSocketCallback>&& callbackMoveIn)
{
    const Ref callback = WTF::move(callbackMoveIn);
    RefPtr webSocket = webSocketForRequestId(requestId);
    if (!webSocket) {
        callback->sendFailure("Missing web socket for given requestId"_s);
        return;
    }

    // FIXME: <https://webkit.org/b/168475> Web Inspector: Correctly display iframe's and worker's WebSockets
    RefPtr document = dynamicDowncast<Document>(webSocket->scriptExecutionContext());
    if (!document) {
        callback->sendFailure("Not supported"_s);
        return;
    }

    RefPtr frame = document->frame();
    if (!frame) {
        callback->sendFailure("Missing frame of web socket for given requestId"_s);
        return;
    }

    auto& globalObject = mainWorldGlobalObject(*frame);
    auto injectedScript = m_injectedScriptManager->injectedScriptFor(&globalObject);
    ASSERT(!injectedScript.hasNoValue());

    auto object = injectedScript.wrapObject(webSocketAsScriptValue(globalObject, *webSocket), objectGroup.impl());
    if (!object) {
        callback->sendFailure("Internal error: unable to cast WebSocket"_s);
        return;
    }

    callback->sendSuccess(object.releaseNonNull());
}

} // namespace WebCore

namespace Inspector::ResourceUtilities {

Inspector::Protocol::ErrorStringOr<Ref<Inspector::Protocol::Runtime::RemoteObject>> resolveWebSocketInFrame(WebCore::Page& page, uint64_t channelID, const String& objectGroup)
{
    RefPtr<WebCore::WebSocket> webSocket;
    RefPtr<WebCore::Document> document;
    {
        Locker locker { WebCore::WebSocket::allActiveWebSocketsLock() };
        for (CheckedPtr activeWebSocket : WebCore::WebSocket::allActiveWebSockets()) {
            RefPtr activeDocument = dynamicDowncast<WebCore::Document>(activeWebSocket->scriptExecutionContext());
            if (!activeDocument || activeDocument->page() != &page)
                continue;

            RefPtr channel = activeWebSocket->channel();
            if (!channel || channel->progressIdentifier().toUInt64() != channelID)
                continue;

            webSocket = activeWebSocket.get();
            document = WTF::move(activeDocument);
            break;
        }
    }
    if (!webSocket)
        return makeUnexpected("Missing web socket for given requestId"_s);

    RefPtr frame = document->frame();
    if (!frame)
        return makeUnexpected("Missing frame of web socket for given requestId"_s);

    auto& globalObject = WebCore::mainWorldGlobalObject(*frame);
    // The main frame's console context belongs to the page target, so a main-frame socket is wrapped
    // by the page's injected script. Any other frame's socket is wrapped by that frame's own.
    // FIXME: Keep this main-frame check in sync with the one in WI.RemoteObject.resolveWebSocket (RemoteObject.js): injected script object ids restart at 1 in each injected script manager. Remove both when the page target goes away, or have the reply say which target's injected script wrapped the object. https://bugs.webkit.org/show_bug.cgi?id=332480
    auto& injectedScriptManager = frame->isMainFrame() ? page.inspectorController().injectedScriptManager() : frame->inspectorController().injectedScriptManager();
    auto injectedScript = injectedScriptManager.injectedScriptFor(&globalObject);
    if (injectedScript.hasNoValue())
        return makeUnexpected("Missing injected script for frame of web socket"_s);

    auto object = injectedScript.wrapObject(WebCore::webSocketAsScriptValue(globalObject, *webSocket), objectGroup.impl());
    if (!object)
        return makeUnexpected("Internal error: unable to cast WebSocket"_s);

    return object.releaseNonNull();
}

} // namespace Inspector::ResourceUtilities

namespace WebCore {

void InspectorNetworkAgent::setInterceptionEnabled(bool enabled, Ref<SetInterceptionEnabledCallback>&& callbackMoveIn)
{
    const Ref callback = WTF::move(callbackMoveIn);
    if (m_interceptionEnabled == enabled) {
        callback->sendFailure(m_interceptionEnabled ? "Interception already enabled"_s : "Interception already disabled"_s);
        return;
    }

    m_interceptionEnabled = enabled;

    if (!m_interceptionEnabled) {
        continuePendingRequests();
        continuePendingResponses();
    }

    callback->sendSuccess();
}

void InspectorNetworkAgent::addInterception(const String& url, Inspector::Protocol::Network::NetworkStage networkStage, std::optional<bool>&& caseSensitive, std::optional<bool>&& isRegex, Ref<AddInterceptionCallback>&& callbackMoveIn)
{
    const Ref callback = WTF::move(callbackMoveIn);
    Intercept intercept;
    intercept.url = url;
    if (caseSensitive)
        intercept.caseSensitive = *caseSensitive;
    if (isRegex)
        intercept.isRegex = *isRegex;
    intercept.networkStage = networkStageFromProtocol(networkStage);

    if (!m_intercepts.appendIfNotContains(intercept)) {
        callback->sendFailure("Intercept for given url, given isRegex, and given stage already exists"_s);
        return;
    }

    callback->sendSuccess();
}

void InspectorNetworkAgent::removeInterception(const String& url, Inspector::Protocol::Network::NetworkStage networkStage, std::optional<bool>&& caseSensitive, std::optional<bool>&& isRegex, Ref<RemoveInterceptionCallback>&& callbackMoveIn)
{
    const Ref callback = WTF::move(callbackMoveIn);
    Intercept intercept;
    intercept.url = url;
    if (caseSensitive)
        intercept.caseSensitive = *caseSensitive;
    if (isRegex)
        intercept.isRegex = *isRegex;
    intercept.networkStage = networkStageFromProtocol(networkStage);

    if (!m_intercepts.removeAll(intercept)) {
        callback->sendFailure("Missing intercept for given url, given isRegex, and given stage"_s);
        return;
    }

    callback->sendSuccess();
}

bool InspectorNetworkAgent::willIntercept(const ResourceRequest& request)
{
    if (!m_interceptionEnabled)
        return false;

    return shouldIntercept(request.url(), Inspector::Protocol::Network::NetworkStage::Request)
        || shouldIntercept(request.url(), Inspector::Protocol::Network::NetworkStage::Response);
}

bool InspectorNetworkAgent::shouldInterceptRequest(const ResourceLoader& loader)
{
    if (!m_interceptionEnabled)
        return false;

    if (loader.options().serviceWorkerRegistrationIdentifier)
        return false;

    return shouldIntercept(loader.url(), Inspector::Protocol::Network::NetworkStage::Request);
}

bool InspectorNetworkAgent::shouldInterceptResponse(const ResourceResponse& response)
{
    if (!m_interceptionEnabled)
        return false;

    return shouldIntercept(response.url(), Inspector::Protocol::Network::NetworkStage::Response);
}

void InspectorNetworkAgent::interceptRequest(ResourceLoader& loader, Function<void(const ResourceRequest&)>&& handler)
{
    ASSERT(m_enabled);
    ASSERT(m_interceptionEnabled);

    String requestId = requestIdentifier(*loader.identifier());
    if (m_pendingInterceptRequests.contains(requestId)) {
        handler(loader.request());
        return;
    }
    m_pendingInterceptRequests.set(requestId, makeUnique<PendingInterceptRequest>(&loader, WTF::move(handler)));
    m_frontendDispatcher->requestIntercepted(requestId, buildObjectForResourceRequest(loader.request(), &loader));
}

void InspectorNetworkAgent::interceptResponse(const ResourceResponse& response, ResourceLoaderIdentifier identifier, CompletionHandler<void(const ResourceResponse&, RefPtr<FragmentedSharedBuffer>)>&& handler)
{
    ASSERT(m_enabled);
    ASSERT(m_interceptionEnabled);

    String requestId = requestIdentifier(identifier);
    if (m_pendingInterceptResponses.contains(requestId)) {
        ASSERT_NOT_REACHED();
        handler(response, nullptr);
        return;
    }

    m_pendingInterceptResponses.set(requestId, makeUnique<PendingInterceptResponse>(response, WTF::move(handler)));

    auto resourceResponse = buildObjectForResourceResponse(response, nullptr);
    if (!resourceResponse)
        return;

    m_frontendDispatcher->responseIntercepted(requestId, resourceResponse.releaseNonNull());
}

Inspector::Protocol::ErrorStringOr<void> InspectorNetworkAgent::interceptContinue(const Inspector::Protocol::Network::RequestId& requestId, Inspector::Protocol::Network::NetworkStage networkStage)
{
    switch (networkStage) {
    case Inspector::Protocol::Network::NetworkStage::Request:
        if (auto pendingInterceptRequest = m_pendingInterceptRequests.take(requestId)) {
            pendingInterceptRequest->continueWithOriginalRequest();
            return { };
        }
        return makeUnexpected("Missing pending intercept request for given requestId"_s);

    case Inspector::Protocol::Network::NetworkStage::Response:
        if (auto pendingInterceptResponse = m_pendingInterceptResponses.take(requestId)) {
            pendingInterceptResponse->respondWithOriginalResponse();
            return { };
        }
        return makeUnexpected("Missing pending intercept response for given requestId"_s);
    }

    ASSERT_NOT_REACHED();
    return { };
}

Inspector::Protocol::ErrorStringOr<void> InspectorNetworkAgent::interceptWithRequest(const Inspector::Protocol::Network::RequestId& requestId, const String& url, const String& method, RefPtr<JSON::Object>&& headers, const String& postData)
{
    auto pendingRequest = m_pendingInterceptRequests.take(requestId);
    if (!pendingRequest)
        return makeUnexpected("Missing pending intercept request for given requestId"_s);

    Ref loader = *pendingRequest->m_loader;
    if (loader->reachedTerminalState())
        return makeUnexpected("Unable to intercept request, it has already been processed"_s);

    ResourceRequest request = loader->request();
    if (!url.isNull())
        request.setURL(URL({ }, url.impl()));
    if (!method.isNull())
        request.setHTTPMethod(method);
    if (headers) {
        HTTPHeaderMap explicitHeaders;
        for (auto& [key, value] : *headers) {
            String headerValue = protect(value)->asString();
            if (!headerValue.isNull())
                explicitHeaders.add(key.get(), headerValue);
        }
        request.setHTTPHeaderFields(WTF::move(explicitHeaders));
    }
    if (!postData.isNull()) {
        auto buffer = base64Decode(postData);
        if (!buffer)
            return makeUnexpected("Unable to decode given postData"_s);

        request.setHTTPBody(FormData::create(WTF::move(*buffer)));
    }
    // FIXME: figure out how to identify when a request has been overridden when we add this to the frontend.
    pendingRequest->continueWithRequest(request);

    return { };
}

Inspector::Protocol::ErrorStringOr<void> InspectorNetworkAgent::interceptWithResponse(const Inspector::Protocol::Network::RequestId& requestId, const String& content, bool base64Encoded, const String& mimeType, std::optional<int>&& status, const String& statusText, RefPtr<JSON::Object>&& headersMoveIn)
{
    const RefPtr headers = WTF::move(headersMoveIn);
    auto pendingInterceptResponse = m_pendingInterceptResponses.take(requestId);
    if (!pendingInterceptResponse)
        return makeUnexpected("Missing pending intercept response for given requestId"_s);

    ResourceResponse overrideResponse(pendingInterceptResponse->originalResponse());
    overrideResponse.setSource(ResourceResponse::Source::InspectorOverride);

    if (status)
        overrideResponse.setHTTPStatusCode(*status);
    if (!statusText.isNull())
        overrideResponse.setHTTPStatusText(String { statusText });
    if (!mimeType.isNull()) {
        overrideResponse.setMimeType(extractMIMETypeFromMediaType(mimeType));
        if (auto charset = extractCharsetFromMediaType(mimeType); !charset.isEmpty())
            overrideResponse.setTextEncodingName(charset.toString());
    }
    if (headers) {
        HTTPHeaderMap explicitHeaders;
        for (auto& header : *headers) {
            String headerValue = protect(header.value)->asString();
            if (!headerValue.isNull())
                explicitHeaders.add(header.key.get(), headerValue);
        }
        overrideResponse.setHTTPHeaderFields(WTF::move(explicitHeaders));
        overrideResponse.setHTTPHeaderField(HTTPHeaderName::ContentType, mimeType.isNull() ? overrideResponse.mimeType() : mimeType);
    }

    RefPtr<FragmentedSharedBuffer> overrideData;
    if (base64Encoded) {
        auto buffer = base64Decode(content);
        if (!buffer)
            return makeUnexpected("Unable to decode given content"_s);

        overrideData = SharedBuffer::create(WTF::move(*buffer));
    } else
        overrideData = SharedBuffer::create(utf8Bytes(content));

    pendingInterceptResponse->respond(overrideResponse, overrideData);

    return { };
}

Inspector::Protocol::ErrorStringOr<void> InspectorNetworkAgent::interceptRequestWithResponse(const Inspector::Protocol::Network::RequestId& requestId, const String& content, bool base64Encoded, const String& mimeType, int status, const String& statusText, Ref<JSON::Object>&& headersMoveIn)
{
    const Ref headers = WTF::move(headersMoveIn);
    auto pendingRequest = m_pendingInterceptRequests.take(requestId);
    if (!pendingRequest)
        return makeUnexpected("Missing pending intercept request for given requestId"_s);

    // Loader will be retained in the didReceiveResponse lambda below.
    RefPtr<ResourceLoader> loader = pendingRequest->m_loader.get();
    if (loader->reachedTerminalState())
        return makeUnexpected("Unable to fulfill request, it has already been processed"_s);

    RefPtr<SharedBuffer> data;
    if (base64Encoded) {
        auto buffer = base64Decode(content);
        if (!buffer)
            return makeUnexpected("Unable to decode given content"_s);

        data = SharedBuffer::create(WTF::move(*buffer));
    } else
        data = SharedBuffer::create(utf8Bytes(content));

    // Mimic data URL load behavior - report didReceiveResponse & didFinishLoading.
    auto response = ResourceResponse::responseForMIMEType(URL { protect(pendingRequest->m_loader)->url() }, mimeType, data->size(), String());
    response.setSource(ResourceResponse::Source::InspectorOverride);
    response.setHTTPStatusCode(status);
    response.setHTTPStatusText(String { statusText });
    HTTPHeaderMap explicitHeaders;
    for (auto& header : headers.get()) {
        String headerValue = protect(header.value)->asString();
        if (!headerValue.isNull())
            explicitHeaders.add(header.key.get(), headerValue);
    }
    response.setHTTPHeaderFields(WTF::move(explicitHeaders));
    response.setHTTPHeaderField(HTTPHeaderName::ContentType, mimeType);
    loader->didReceiveResponse(WTF::move(response), [loader, buffer = data.releaseNonNull()]() {
        if (loader->reachedTerminalState())
            return;

        if (buffer->size())
            loader->didReceiveData(buffer, buffer->size(), DataPayloadWholeResource);
        loader->didFinishLoading(NetworkLoadMetrics());
    });

    return { };
}

NODELETE static ResourceError::Type toResourceErrorType(Inspector::Protocol::Network::ResourceErrorType protocolResourceErrorType)
{
    switch (protocolResourceErrorType) {
    case Inspector::Protocol::Network::ResourceErrorType::General:
        return ResourceError::Type::General;

    case Inspector::Protocol::Network::ResourceErrorType::AccessControl:
        return ResourceError::Type::AccessControl;

    case Inspector::Protocol::Network::ResourceErrorType::Cancellation:
        return ResourceError::Type::Cancellation;

    case Inspector::Protocol::Network::ResourceErrorType::Timeout:
        return ResourceError::Type::Timeout;
    }

    ASSERT_NOT_REACHED();
    return ResourceError::Type::Null;
}

Inspector::Protocol::ErrorStringOr<void> InspectorNetworkAgent::interceptRequestWithError(const Inspector::Protocol::Network::RequestId& requestId, Inspector::Protocol::Network::ResourceErrorType errorType)
{
    auto pendingRequest = m_pendingInterceptRequests.take(requestId);
    if (!pendingRequest)
        return makeUnexpected("Missing pending intercept request for given requestId"_s);

    Ref loader = *pendingRequest->m_loader;
    if (loader->reachedTerminalState())
        return makeUnexpected("Unable to abort request, it has already been processed"_s);

    addConsoleMessage(makeUnique<Inspector::ConsoleMessage>(MessageSource::Network, MessageType::Log, MessageLevel::Info, makeString("Web Inspector blocked "_s, protect(loader->url().string()), " from loading"_s).releaseImpl(), loader->identifier() ? loader->identifier()->toUInt64() : 0));

    loader->didFail(ResourceError(InspectorNetworkAgent::errorDomain(), 0, loader->url(), "Blocked by Web Inspector"_s, toResourceErrorType(errorType)));
    return { };
}

#if ENABLE(INSPECTOR_NETWORK_THROTTLING)

Inspector::Protocol::ErrorStringOr<void> InspectorNetworkAgent::setEmulatedConditions(std::optional<int>&& bandwidth, std::optional<int>&& latency)
{
    if (bandwidth && *bandwidth < 0)
        return makeUnexpected("bandwidth cannot be negative"_s);

    if (latency && *latency < 0)
        return makeUnexpected("latency cannot be negative"_s);

    std::optional<uint64_t> bandwidthBytesPerSecond;
    if (bandwidth)
        bandwidthBytesPerSecond = *bandwidth;

    if (setEmulatedConditionsInternal(bandwidthBytesPerSecond, Seconds::fromMilliseconds(latency.value_or(0))))
        return { };

    return makeUnexpected("Not supported"_s);
}

#endif // ENABLE(INSPECTOR_NETWORK_THROTTLING)

static Ref<Inspector::Protocol::Page::SearchResult> buildObjectForSearchResult(const Inspector::Protocol::Network::RequestId& requestId, const Inspector::Protocol::Network::FrameId& frameId, const String& url, int matchesCount)
{
    auto searchResult = Inspector::Protocol::Page::SearchResult::create()
        .setUrl(url)
        .setFrameId(frameId)
        .setMatchesCount(matchesCount)
        .release();
    searchResult->setRequestId(requestId);
    return searchResult;
}

static std::optional<String> textContentForResourceData(const NetworkResourcesData::ResourceData& resourceData)
{
    if (resourceData.hasContent() && !resourceData.base64Encoded())
        return resourceData.content();

    if (resourceData.cachedResource())
        return ResourceUtilities::textContentForCachedResource(protect(*resourceData.cachedResource()));

    return std::nullopt;
}

void InspectorNetworkAgent::searchOtherRequests(const JSC::Yarr::RegularExpression& regex, Ref<JSON::ArrayOf<Inspector::Protocol::Page::SearchResult>>& result, const HashSet<String>& alreadySearchedURLs)
{
    Vector<NetworkResourcesData::ResourceData*> resources = m_resourcesData->resources();
    for (auto* resourceData : resources) {
        if (!resourceData->url())
            continue;
        // Skip resources already reported by the page agent's cached-resource search to avoid duplicate results.
        if (alreadySearchedURLs.contains(resourceData->url()))
            continue;
        if (auto textContent = textContentForResourceData(*resourceData)) {
            int matchesCount = ContentSearchUtilities::countRegularExpressionMatches(regex, textContent->impl());
            if (matchesCount)
                result->addItem(buildObjectForSearchResult(resourceData->requestId(), resourceData->frameId(), resourceData->url(), matchesCount));
        }
    }
}

void InspectorNetworkAgent::searchInRequest(Inspector::Protocol::ErrorString& errorString, const Inspector::Protocol::Network::RequestId& requestId, const String& query, bool caseSensitive, bool isRegex, RefPtr<JSON::ArrayOf<Inspector::Protocol::GenericTypes::SearchMatch>>& results)
{
    NetworkResourcesData::ResourceData const* resourceData = m_resourcesData->data(requestId.impl());
    if (!resourceData) {
        errorString = "Missing resource for given requestId"_s;
        return;
    }

    if (!resourceData->hasContent()) {
        errorString = "Missing content of resource for given requestId"_s;
        return;
    }

    results = ContentSearchUtilities::searchInTextByLines(protect(resourceData->content()), query.impl(), caseSensitive, isRegex);
}

void InspectorNetworkAgent::mainFrameNavigated(DocumentLoader& loader)
{
    if (m_clearResourceDataOnNavigate)
        m_resourcesData->clear(loaderIdentifier(&loader).releaseImpl());
}

} // namespace WebCore
