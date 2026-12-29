/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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

#include "config.h"
#include "InspectorResourceUtilities.h"

#include "CachedCSSStyleSheet.h"
#include "CachedResourceLoader.h"
#include "CachedScript.h"
#include "CertificateInfo.h"
#include "CertificateSummary.h"
#include "Cookie.h"
#include "CookieJar.h"
#include "DocumentInlines.h"
#include "DocumentLoader.h"
#include "DocumentPage.h"
#include "DocumentResourceLoader.h"
#include "FetchOptions.h"
#include "FormData.h"
#include "FrameLoader.h"
#include "HTTPHeaderMap.h"
#include "InspectorDOMAgent.h"
#include "InspectorResourceType.h"
#include "InspectorThreadableLoaderClient.h"
#include "InstrumentingAgents.h"
#include "JSExecState.h"
#include "LocalFrame.h"
#include "LocalFrameInlines.h"
#include "MIMETypeRegistry.h"
#include "MemoryCache.h"
#include "NetworkLoadMetrics.h"
#include "Page.h"
#include "RegistrableDomain.h"
#include "ResourceLoader.h"
#include "ResourceLoaderOptions.h"
#include "ResourceRequest.h"
#include "ScriptExecutionContext.h"
#include "ScriptableDocumentParser.h"
#include "SecurityOrigin.h"
#include "SharedBuffer.h"
#include "ThreadableLoader.h"
#include <JavaScriptCore/AsyncStackTrace.h>
#include <JavaScriptCore/ContentSearchUtilities.h>
#include <JavaScriptCore/InspectorProtocolObjects.h>
#include <JavaScriptCore/ScriptCallStack.h>
#include <JavaScriptCore/ScriptCallStackFactory.h>
#include <limits>
#include <ranges>
#include <wtf/Borrow.h>
#include <wtf/MainThread.h>
#include <wtf/RefPtr.h>
#include <wtf/StdLibExtras.h>
#include <wtf/URL.h>

namespace Inspector::ResourceUtilities {

using namespace WebCore;

Inspector::Protocol::Page::ResourceType resourceTypeToProtocol(Inspector::ResourceType resourceType)
{
    switch (resourceType) {
    case ResourceType::Document:
        return Inspector::Protocol::Page::ResourceType::Document;
    case ResourceType::Image:
        return Inspector::Protocol::Page::ResourceType::Image;
    case ResourceType::Font:
        return Inspector::Protocol::Page::ResourceType::Font;
    case ResourceType::StyleSheet:
        return Inspector::Protocol::Page::ResourceType::StyleSheet;
    case ResourceType::Script:
        return Inspector::Protocol::Page::ResourceType::Script;
    case ResourceType::XHR:
        return Inspector::Protocol::Page::ResourceType::XHR;
    case ResourceType::Fetch:
        return Inspector::Protocol::Page::ResourceType::Fetch;
    case ResourceType::Ping:
        return Inspector::Protocol::Page::ResourceType::Ping;
    case ResourceType::Beacon:
        return Inspector::Protocol::Page::ResourceType::Beacon;
    case ResourceType::WebSocket:
        return Inspector::Protocol::Page::ResourceType::WebSocket;
    case ResourceType::EventSource:
        return Inspector::Protocol::Page::ResourceType::EventSource;
    case ResourceType::Other:
        return Inspector::Protocol::Page::ResourceType::Other;
#if ENABLE(APPLICATION_MANIFEST)
    case ResourceType::ApplicationManifest:
        break;
#endif
    }
    return Inspector::Protocol::Page::ResourceType::Other;
}

NODELETE static Inspector::Protocol::Network::ReferrerPolicy referrerPolicyToProtocol(ReferrerPolicy referrerPolicy)
{
    switch (referrerPolicy) {
    case ReferrerPolicy::EmptyString:
        return Inspector::Protocol::Network::ReferrerPolicy::EmptyString;
    case ReferrerPolicy::NoReferrer:
        return Inspector::Protocol::Network::ReferrerPolicy::NoReferrer;
    case ReferrerPolicy::NoReferrerWhenDowngrade:
        return Inspector::Protocol::Network::ReferrerPolicy::NoReferrerWhenDowngrade;
    case ReferrerPolicy::SameOrigin:
        return Inspector::Protocol::Network::ReferrerPolicy::SameOrigin;
    case ReferrerPolicy::Origin:
        return Inspector::Protocol::Network::ReferrerPolicy::Origin;
    case ReferrerPolicy::StrictOrigin:
        return Inspector::Protocol::Network::ReferrerPolicy::StrictOrigin;
    case ReferrerPolicy::OriginWhenCrossOrigin:
        return Inspector::Protocol::Network::ReferrerPolicy::OriginWhenCrossOrigin;
    case ReferrerPolicy::StrictOriginWhenCrossOrigin:
        return Inspector::Protocol::Network::ReferrerPolicy::StrictOriginWhenCrossOrigin;
    case ReferrerPolicy::UnsafeUrl:
        return Inspector::Protocol::Network::ReferrerPolicy::UnsafeUrl;
    }

    ASSERT_NOT_REACHED();
    return Inspector::Protocol::Network::ReferrerPolicy::EmptyString;
}

[[nodiscard]] static bool decodeBuffer(std::span<const uint8_t> buffer, const String& textEncodingName, String* result)
{
    if (buffer.data()) {
        PAL::TextEncoding encoding(textEncodingName);
        if (!encoding.isValid())
            encoding = PAL::WindowsLatin1Encoding();
        *result = encoding.decode(buffer);
        return true;
    }
    return false;
}

static bool dataContent(std::span<const uint8_t> data, const String& textEncodingName, bool withBase64Encode, String* result)
{
    if (withBase64Encode) {
        *result = base64EncodeToString(data);
        return true;
    }

    return decodeBuffer(data, textEncodingName, result);
}

bool sharedBufferContent(RefPtr<FragmentedSharedBuffer>&& bufferMoveIn, const String& textEncodingName, bool withBase64Encode, String* result)
{
    const RefPtr buffer = WTF::move(bufferMoveIn);
    return dataContent(buffer ? buffer->makeContiguous()->span() : std::span<const uint8_t> { }, textEncodingName, withBase64Encode, result);
}

Vector<CachedResource*> cachedResourcesForFrame(LocalFrame* frame)
{
    Vector<CachedResource*> result;

    for (auto& cachedResourceHandle : protect(frame->document())->cachedResourceLoader().allCachedResources().values()) {
        RefPtr cachedResource = cachedResourceHandle;
        if (cachedResource->resourceRequest().hiddenFromInspector())
            continue;

        switch (cachedResource->type()) {
        case CachedResource::Type::ImageResource:
            // Skip images that were not auto loaded (images disabled in the user agent).
        case CachedResource::Type::SVGFontResource:
        case CachedResource::Type::FontResource:
            // Skip fonts that were referenced in CSS but never used/downloaded.
            if (cachedResource->stillNeedsLoad())
                continue;
            break;
        default:
            // All other CachedResource types download immediately.
            break;
        }

        result.append(cachedResource);
    }

    return result;
}

static Vector<URL> allResourcesURLsForFrame(LocalFrame& frame)
{
    Vector<URL> result;

    result.append(protect(frame.loader().documentLoader())->url());

    for (RefPtr cachedResource : cachedResourcesForFrame(&frame))
        result.append(cachedResource->url());

    return result;
}

void collectRawCookiesForFrame(LocalFrame& frame, ListHashSet<Cookie>& cookies, SubresourceSites subresourceSites)
{
    RefPtr document = frame.document();
    if (!document || !document->page())
        return;

    // The origin, not the URL, so about:blank and srcdoc frames get the site they inherit from their parent.
    RegistrableDomain frameSite { document->securityOrigin().data() };
    if (frameSite.isEmpty())
        frameSite = RegistrableDomain { document->url() };

    for (auto& url : allResourcesURLsForFrame(frame)) {
        // Mirrors NetworkConnectionToWebProcess::validateCookieAccess, which under Site Isolation refuses (and logs) a
        // lookup for a site this process doesn't host and skips the check for a URL without a site.
        if (subresourceSites == SubresourceSites::FrameSiteOnly && !frameSite.isEmpty()) {
            RegistrableDomain urlSite { url };
            if (!urlSite.isEmpty() && urlSite != frameSite)
                continue;
        }

        Vector<Cookie> rawCookiesForURLInDocument;
        if (!protect(document->page()->cookieJar())->getRawCookies(*document, url, rawCookiesForURLInDocument))
            continue;

        for (auto& rawCookieForURLInDocument : borrow(rawCookiesForURLInDocument))
            cookies.add(rawCookieForURLInDocument);
    }
}

bool mainResourceContent(LocalFrame* frame, bool withBase64Encode, String* result)
{
    RefPtr<FragmentedSharedBuffer> buffer = protect(frame->loader().documentLoader())->mainResourceData();
    if (!buffer)
        return false;
    return dataContent(buffer->makeContiguous()->span(), protect(frame->document())->encoding(), withBase64Encode, result);
}

void resourceContent(Inspector::Protocol::ErrorString& errorString, LocalFrame* frame, const URL& url, String* result, bool* base64Encoded)
{
    RefPtr<DocumentLoader> loader = assertDocumentLoader(errorString, frame);
    if (!loader)
        return;

    RefPtr<FragmentedSharedBuffer> buffer;
    bool success = false;
    if (equalIgnoringFragmentIdentifier(url, loader->url())) {
        *base64Encoded = false;
        success = mainResourceContent(frame, *base64Encoded, result);
    }

    if (!success) {
        if (RefPtr resource = cachedResource(frame, url))
            success = cachedResourceContent(*resource, result, base64Encoded);
    }

    if (!success)
        errorString = "Missing resource for given url"_s;
}

Ref<JSON::ArrayOf<Inspector::Protocol::Page::FrameResource>> buildResourceObjectsForFrame(LocalFrame& frame)
{
    auto resources = JSON::ArrayOf<Inspector::Protocol::Page::FrameResource>::create();
    for (auto& resource : buildResourceDataForFrame(frame))
        resources->addItem(buildResourceObject(resource));
    return resources;
}

Vector<Inspector::FrameResource> buildResourceDataForFrame(LocalFrame& frame)
{
    Vector<Inspector::FrameResource> resources;
    Ref cachedResourceLoader = protect(frame.document())->cachedResourceLoader();
    for (RefPtr cachedResource : cachedResourcesForFrame(&frame)) {
        Inspector::FrameResource resource;
        resource.url = cachedResourceLoader->urlWithRequestedFragmentIdentifier(*cachedResource).string();
        resource.type = inspectorResourceType(*cachedResource);
        resource.mimeType = cachedResource->response().mimeType();
        if (cachedResource->wasCanceled())
            resource.canceled = true;
        else if (cachedResource->status() == CachedResource::LoadError || cachedResource->status() == CachedResource::DecodeError)
            resource.failed = true;
        resource.sourceMapURL = sourceMapURLForResource(cachedResource.get());
        resource.targetId = cachedResource->resourceRequest().initiatorIdentifier();
        resources.append(WTF::move(resource));
    }
    return resources;
}

Ref<Inspector::Protocol::Page::FrameResource> buildResourceObject(const Inspector::FrameResource& resource)
{
    auto resourceObject = Inspector::Protocol::Page::FrameResource::create()
        .setUrl(resource.url)
        .setType(resourceTypeToProtocol(resource.type))
        .setMimeType(resource.mimeType)
        .release();
    if (resource.canceled)
        resourceObject->setCanceled(true);
    else if (resource.failed)
        resourceObject->setFailed(true);
    if (!resource.sourceMapURL.isEmpty())
        resourceObject->setSourceMapURL(resource.sourceMapURL);
    if (!resource.targetId.isEmpty())
        resourceObject->setTargetId(resource.targetId);
    return resourceObject;
}

String sourceMapURLForResource(CachedResource* cachedResource)
{
    if (!cachedResource)
        return String();

    // Scripts are handled in a separate path.
    if (cachedResource->type() != CachedResource::Type::CSSStyleSheet)
        return String();

    String sourceMapHeader = cachedResource->response().httpHeaderField(HTTPHeaderName::SourceMap);
    if (!sourceMapHeader.isEmpty())
        return sourceMapHeader;

    sourceMapHeader = cachedResource->response().httpHeaderField(HTTPHeaderName::XSourceMap);
    if (!sourceMapHeader.isEmpty())
        return sourceMapHeader;

    String content;
    bool base64Encoded;
    if (cachedResourceContent(*cachedResource, &content, &base64Encoded) && !base64Encoded)
        return ContentSearchUtilities::findStylesheetSourceMapURL(content.impl());

    return String();
}

RefPtr<CachedResource> cachedResource(const LocalFrame* frame, const URL& url)
{
    if (url.isNull())
        return nullptr;

    RefPtr cachedResource = protect(protect(frame->document())->cachedResourceLoader())->cachedResource(MemoryCache::removeFragmentIdentifierIfNeeded(url));
    if (!cachedResource) {
        RefPtr page = frame->page();
        if (!page)
            return nullptr;

        ResourceRequest request(URL { url });
        if (RefPtr document = frame->document()) {
            request.setShouldBlockThirdPartyStorage(document->shouldBlockThirdPartyStorage());
            request.setFirstPartyForCookies(document->firstPartyForCookies());
        }
        cachedResource = MemoryCache::singleton().resourceForRequest(request, page->sessionID());
    }

    return cachedResource;
}

Inspector::ResourceType inspectorResourceType(CachedResource::Type type)
{
    switch (type) {
    case CachedResource::Type::ImageResource:
        return ResourceType::Image;
    case CachedResource::Type::SVGFontResource:
    case CachedResource::Type::FontResource:
        return ResourceType::Font;
#if ENABLE(XSLT)
    case CachedResource::Type::XSLStyleSheet:
#endif
    case CachedResource::Type::CSSStyleSheet:
        return ResourceType::StyleSheet;
    case CachedResource::Type::JSON: // FIXME: Add ResourceType::JSON.
    case CachedResource::Type::Text:
    case CachedResource::Type::Script:
        return ResourceType::Script;
    case CachedResource::Type::MainResource:
    case CachedResource::Type::MainResourcePrefetch:
        return ResourceType::Document;
    case CachedResource::Type::Beacon:
        return ResourceType::Beacon;
#if ENABLE(APPLICATION_MANIFEST)
    case CachedResource::Type::ApplicationManifest:
        return ResourceType::ApplicationManifest;
#endif
    case CachedResource::Type::Ping:
        return ResourceType::Ping;
    case CachedResource::Type::MediaResource:
    case CachedResource::Type::Icon:
    case CachedResource::Type::RawResource:
    default:
        return ResourceType::Other;
    }
}

ResourceType inspectorResourceType(const CachedResource& cachedResource)
{
    if (cachedResource.type() == CachedResource::Type::MainResource && MIMETypeRegistry::isSupportedImageMIMEType(cachedResource.mimeType()))
        return ResourceType::Image;

    if (cachedResource.type() == CachedResource::Type::RawResource) {
        switch (cachedResource.resourceRequest().requester()) {
        case ResourceRequestRequester::Fetch:
            return ResourceType::Fetch;
        case ResourceRequestRequester::Main:
            return ResourceType::Document;
        case ResourceRequestRequester::EventSource:
            return ResourceType::EventSource;
        default:
            return ResourceType::XHR;
        }
    }

    return inspectorResourceType(cachedResource.type());
}

Inspector::Protocol::Page::ResourceType cachedResourceTypeToProtocol(const CachedResource& cachedResource)
{
    return resourceTypeToProtocol(inspectorResourceType(cachedResource));
}

LocalFrame* findFrameWithSecurityOrigin(Page& page, const String& originRawString)
{
    // FIXME: this frame tree traversal needs to be redesigned for Site Isolation.
    for (SUPPRESS_UNCOUNTED_LOCAL auto* frame = &page.mainFrame(); frame; frame = frame->tree().traverseNext()) {
        SUPPRESS_UNCOUNTED_LOCAL auto* localFrame = dynamicDowncast<LocalFrame>(frame);
        if (!localFrame)
            continue;
        if (protect(protect(localFrame->document())->securityOrigin())->toRawString() == originRawString)
            return localFrame;
    }
    return nullptr;
}

DocumentLoader* assertDocumentLoader(Inspector::Protocol::ErrorString& errorString, LocalFrame* frame)
{
    FrameLoader& frameLoader = frame->loader();
    SUPPRESS_UNCOUNTED_LOCAL auto* documentLoader = frameLoader.documentLoader();
    if (!documentLoader)
        errorString = "Missing document loader for given frame"_s;
    return documentLoader;
}

bool shouldTreatAsText(const String& mimeType)
{
    return startsWithLettersIgnoringASCIICase(mimeType, "text/"_s)
        || MIMETypeRegistry::isSupportedJavaScriptMIMEType(mimeType)
        || MIMETypeRegistry::isSupportedJSONMIMEType(mimeType)
        || MIMETypeRegistry::isXMLMIMEType(mimeType)
        || MIMETypeRegistry::isTextMediaPlaylistMIMEType(mimeType);
}

Ref<TextResourceDecoder> createTextDecoder(const String& mimeType, const String& textEncodingName)
{
    if (!textEncodingName.isEmpty())
        return TextResourceDecoder::create(TextResourceDecoder::ContentType::PlainText, textEncodingName);

    if (MIMETypeRegistry::isTextMIMEType(mimeType))
        return TextResourceDecoder::create(TextResourceDecoder::contentTypeForMIMEType(mimeType), PAL::UTF8Encoding());

    if (MIMETypeRegistry::isXMLMIMEType(mimeType)) {
        Ref decoder = TextResourceDecoder::create(TextResourceDecoder::ContentType::XML);
        decoder->useLenientXMLDecoding();
        return decoder;
    }

    return TextResourceDecoder::create(TextResourceDecoder::ContentType::PlainText, PAL::UTF8Encoding());
}

std::optional<String> textContentForCachedResource(CachedResource& cachedResource)
{
    if (!shouldTreatAsText(cachedResource.mimeType()))
        return std::nullopt;

    String result;
    bool base64Encoded;
    if (cachedResourceContent(cachedResource, &result, &base64Encoded)) {
        ASSERT(!base64Encoded);
        return result;
    }

    return std::nullopt;
}

bool cachedResourceContent(CachedResource& resource, String* result, bool* base64Encoded)
{
    ASSERT(result);
    ASSERT(base64Encoded);

    if (!resource.encodedSize()) {
        *base64Encoded = false;
        *result = String();
        return true;
    }

    switch (resource.type()) {
    case CachedResource::Type::CSSStyleSheet:
        *base64Encoded = false;

        if (auto sheetText = downcast<CachedCSSStyleSheet>(resource).sheetText()) {
            *result = WTF::move(*sheetText);
            return true;
        }

        *result = nullString();
        return false;
    case CachedResource::Type::JSON:
    case CachedResource::Type::Text:
    case CachedResource::Type::Script:
        *base64Encoded = false;
        *result = downcast<CachedScript>(resource).script().toString();
        return true;
    default:
        RefPtr buffer = resource.resourceBuffer();
        if (!buffer)
            return false;

        if (shouldTreatAsText(resource.mimeType())) {
            auto decoder = createTextDecoder(resource.mimeType(), resource.response().textEncodingName());
            *base64Encoded = false;
            *result = decoder->decodeAndFlush(buffer->makeContiguous()->span());
            return true;
        }

        *base64Encoded = true;
        *result = base64EncodeToString(buffer->makeContiguous()->span());
        return true;
    }
}

void loadResource(ScriptExecutionContext& context, const String& urlString, LoadResourceCompletionHandler&& completionHandler)
{
    // Backs Network.loadResource: load a URL in a document's context on behalf of the inspector,
    // bypassing cross-origin checks (e.g. to fetch a source map).
    URL url = context.encodingParseURL(urlString);
    ResourceRequest request(WTF::move(url));
    request.setHTTPMethod("GET"_s);
    request.setHiddenFromInspector(true);

    ThreadableLoaderOptions options;
    options.sendLoadCallbacks = SendCallbackPolicy::SendCallbacks; // So InspectorNetworkAgent's willSendRequest/loadingFinished hooks still fire for this hidden request, letting it track and untrack it.
    options.defersLoadingPolicy = DefersLoadingPolicy::DisallowDefersLoading; // So the request is never deferred.
    options.mode = FetchOptions::Mode::NoCors;
    options.credentials = FetchOptions::Credentials::SameOrigin;
    options.contentSecurityPolicyEnforcement = ContentSecurityPolicyEnforcement::DoNotEnforce;

    Ref client = InspectorThreadableLoaderClient::create(WTF::move(completionHandler));
    RefPtr loader = ThreadableLoader::create(context, client.get(), WTF::move(request), options);
    if (!loader) {
        client->failWithMessage("Could not load requested resource."_s);
        return;
    }

    // If the load already finished synchronously the client has disposed itself; only retain the
    // loader while the load is still in flight.
    if (client->isActive())
        client->setLoader(WTF::move(loader));
}

Ref<Inspector::Protocol::Network::Headers> buildObjectForHeaders(const HTTPHeaderMap& headers)
{
    auto headersValue = Inspector::Protocol::Network::Headers::create().release();
    auto headersObject = headersValue->asObject();
    for (const auto& header : headers)
        headersObject->setString(header.key.impl(), header.value.impl());
    return headersValue;
}

NODELETE static Inspector::Protocol::Network::Metrics::Priority toProtocol(NetworkLoadPriority priority)
{
    switch (priority) {
    case NetworkLoadPriority::Low:
        return Inspector::Protocol::Network::Metrics::Priority::Low;
    case NetworkLoadPriority::Medium:
        return Inspector::Protocol::Network::Metrics::Priority::Medium;
    case NetworkLoadPriority::High:
        return Inspector::Protocol::Network::Metrics::Priority::High;
    case NetworkLoadPriority::Unknown:
        break;
    }

    ASSERT_NOT_REACHED();
    return Inspector::Protocol::Network::Metrics::Priority::Medium;
}

Ref<Inspector::Protocol::Network::Metrics> buildObjectForMetrics(const NetworkLoadMetrics& networkLoadMetrics)
{
    auto metrics = Inspector::Protocol::Network::Metrics::create().release();

    if (!networkLoadMetrics.protocol.isNull())
        metrics->setProtocol(networkLoadMetrics.protocol);

    // The additional metrics are only captured while an inspector is attached
    // (InspectorInstrumentation::firstFrontendCreated enables it in the NetworkProcess).
    if (RefPtr additionalMetrics = networkLoadMetrics.additionalNetworkLoadMetricsForWebInspector) {
        if (additionalMetrics->priority != NetworkLoadPriority::Unknown)
            metrics->setPriority(toProtocol(additionalMetrics->priority));
        if (!additionalMetrics->remoteAddress.isNull())
            metrics->setRemoteAddress(additionalMetrics->remoteAddress);
        if (!additionalMetrics->connectionIdentifier.isNull())
            metrics->setConnectionIdentifier(additionalMetrics->connectionIdentifier);
        if (!additionalMetrics->requestHeaders.isEmpty())
            metrics->setRequestHeaders(buildObjectForHeaders(additionalMetrics->requestHeaders));
        if (additionalMetrics->requestHeaderBytesSent != std::numeric_limits<uint64_t>::max())
            metrics->setRequestHeaderBytesSent(additionalMetrics->requestHeaderBytesSent);
        if (additionalMetrics->requestBodyBytesSent != std::numeric_limits<uint64_t>::max())
            metrics->setRequestBodyBytesSent(additionalMetrics->requestBodyBytesSent);
        if (additionalMetrics->responseHeaderBytesReceived != std::numeric_limits<uint64_t>::max())
            metrics->setResponseHeaderBytesReceived(additionalMetrics->responseHeaderBytesReceived);
        metrics->setIsProxyConnection(additionalMetrics->isProxyConnection);
    }

    if (networkLoadMetrics.responseBodyBytesReceived != std::numeric_limits<uint64_t>::max())
        metrics->setResponseBodyBytesReceived(networkLoadMetrics.responseBodyBytesReceived);
    if (networkLoadMetrics.responseBodyDecodedSize != std::numeric_limits<uint64_t>::max())
        metrics->setResponseBodyDecodedSize(networkLoadMetrics.responseBodyDecodedSize);

    auto connectionPayload = Inspector::Protocol::Security::Connection::create().release();

    if (RefPtr additionalMetrics = networkLoadMetrics.additionalNetworkLoadMetricsForWebInspector) {
        if (!additionalMetrics->tlsProtocol.isEmpty())
            connectionPayload->setProtocol(additionalMetrics->tlsProtocol);
        if (!additionalMetrics->tlsCipher.isEmpty())
            connectionPayload->setCipher(additionalMetrics->tlsCipher);
    }

    metrics->setSecurityConnection(WTF::move(connectionPayload));

    return metrics;
}

Ref<Inspector::Protocol::Network::ResourceTiming> buildObjectForTiming(const NetworkLoadMetrics& timing, MonotonicTime loadStartTime, NOESCAPE const Function<double(MonotonicTime)>& monotonicToProtocolSeconds)
{
    auto millisecondsSinceFetchStart = [&](const MonotonicTime& time) {
        if (!time)
            return 0.0;
        return (time - timing.fetchStart).milliseconds();
    };

    return Inspector::Protocol::Network::ResourceTiming::create()
        .setStartTime(monotonicToProtocolSeconds(loadStartTime))
        .setRedirectStart(monotonicToProtocolSeconds(timing.redirectStart))
        .setRedirectEnd(monotonicToProtocolSeconds(timing.fetchStart))
        .setFetchStart(monotonicToProtocolSeconds(timing.fetchStart))
        .setDomainLookupStart(millisecondsSinceFetchStart(timing.domainLookupStart))
        .setDomainLookupEnd(millisecondsSinceFetchStart(timing.domainLookupEnd))
        .setConnectStart(millisecondsSinceFetchStart(timing.connectStart))
        .setConnectEnd(millisecondsSinceFetchStart(timing.connectEnd))
        .setSecureConnectionStart(millisecondsSinceFetchStart(timing.secureConnectionStart))
        .setRequestStart(millisecondsSinceFetchStart(timing.requestStart))
        .setResponseStart(millisecondsSinceFetchStart(timing.responseStart))
        .setResponseEnd(millisecondsSinceFetchStart(timing.responseEnd))
        .release();
}

Ref<Inspector::Protocol::Security::Security> buildObjectForSecurity(const CertificateInfo& certificateInfo)
{
    auto securityPayload = Inspector::Protocol::Security::Security::create()
        .release();

    if (auto certificateSummaryInfo = certificateInfo.summary()) {
        auto certificatePayload = Inspector::Protocol::Security::Certificate::create()
            .release();

        certificatePayload->setSubject(certificateSummaryInfo.value().subject);

        if (auto validFrom = certificateSummaryInfo.value().validFrom)
            certificatePayload->setValidFrom(validFrom.seconds());

        if (auto validUntil = certificateSummaryInfo.value().validUntil)
            certificatePayload->setValidUntil(validUntil.seconds());

        auto dnsNamesPayload = JSON::ArrayOf<String>::create();
        for (auto& dnsName : borrow(certificateSummaryInfo.value().dnsNames))
            dnsNamesPayload->addItem(dnsName.impl());
        if (dnsNamesPayload->length())
            certificatePayload->setDnsNames(WTF::move(dnsNamesPayload));

        auto ipAddressesPayload = JSON::ArrayOf<String>::create();
        for (auto& ipAddress : borrow(certificateSummaryInfo.value().ipAddresses))
            ipAddressesPayload->addItem(ipAddress.impl());
        if (ipAddressesPayload->length())
            certificatePayload->setIpAddresses(WTF::move(ipAddressesPayload));

        securityPayload->setCertificate(WTF::move(certificatePayload));
    }

    return securityPayload;
}

static Vector<InitiatorCallFrame> copyCallFrames(const ScriptCallStack& callStack)
{
    Vector<InitiatorCallFrame> callFrames(ReserveCapacityTag { }, callStack.size());
    for (size_t i = 0; i < callStack.size(); ++i) {
        auto& frame = callStack.at(i);
        callFrames.append({ frame.functionName(), frame.sourceURL(), frame.sourceID(), frame.lineNumber(), frame.columnNumber() });
    }
    return callFrames;
}

// Mirror of AsyncStackTrace::buildInspectorObject, producing the plain, serializable form of the
// async parent chain. Stops at InitiatorData::maxStackTraceLevels so the producer never builds a
// chain the IPC decoder would reject.
static void appendAsyncStackTraceLevels(const AsyncStackTrace* asyncStackTrace, Vector<InitiatorStackTraceLevel>& levels)
{
    for (RefPtr<const AsyncStackTrace> level = asyncStackTrace; level; level = level->parentStackTrace()) {
        bool truncated = level->truncated();
        bool topCallFrameIsBoundary = level->topCallFrameIsBoundary();

        // Skip async stack traces that only contain the boundary frame.
        if (topCallFrameIsBoundary && !truncated && level->size() == 1)
            continue;

        if (levels.size() >= InitiatorData::maxStackTraceLevels)
            return;

        Vector<InitiatorCallFrame> callFrames(ReserveCapacityTag { }, level->size());
        for (size_t i = 0; i < level->size(); ++i) {
            auto& frame = level->at(i);
            callFrames.append({ frame.functionName(), frame.sourceURL(), frame.sourceID(), frame.lineNumber(), frame.columnNumber() });
        }

        levels.append({ WTF::move(callFrames), truncated, topCallFrameIsBoundary });
    }
}

InitiatorData copyInitiatorData(Document* document, const ResourceRequest* resourceRequest, const InstrumentingAgents& instrumentingAgents)
{
    InitiatorData data;

    // FIXME: <https://webkit.org/b/324596> Worker support. The JS stack below can only be read on
    // the main thread, so a load started from a worker is reported as unattributed.
    if (!isMainThread())
        return data;

    Ref<ScriptCallStack> stackTrace = createScriptCallStack(JSExecState::currentState());
    if (stackTrace->size() > 0) {
        data.type = InitiatorType::Script;
        // topCallFrameIsBoundary stays false for the synchronous top level; only the async parent
        // levels mark it, matching ScriptCallStack::buildInspectorObject.
        data.stackTrace.append({ copyCallFrames(stackTrace), stackTrace->truncated(), false });
        appendAsyncStackTraceLevels(protect(stackTrace->parentStackTrace()).get(), data.stackTrace);
    } else if (document && document->scriptableDocumentParser()) {
        data.type = InitiatorType::Parser;
        data.parserURL = document->url().string();
        data.parserLineNumber = protect(document->scriptableDocumentParser())->textPosition().m_line.oneBasedInt();
    }

    // Loaders store the result of InspectorInstrumentation::identifierForNode() unchecked, so only trust it
    // if an agent that could have issued it exists. The initiator node is in the loading document, so picking
    // the agent the way that function does tells which id space the id is in.
    if (resourceRequest) {
        if (document ? InspectorDOMAgent::pageDOMAgentForNode(instrumentingAgents, *document) : instrumentingAgents.persistentDOMAgent())
            data.nodeId = resourceRequest->inspectorInitiatorNodeIdentifier();
        else if (instrumentingAgents.persistentFrameDOMAgent()) {
            data.nodeId = resourceRequest->inspectorInitiatorNodeIdentifier();
            data.nodeIdIsFromFrameTarget = true;
        }
    }

    return data;
}

NODELETE static Inspector::Protocol::Network::Initiator::Type toProtocol(InitiatorType type)
{
    switch (type) {
    case InitiatorType::Parser:
        return Inspector::Protocol::Network::Initiator::Type::Parser;
    case InitiatorType::Script:
        return Inspector::Protocol::Network::Initiator::Type::Script;
    case InitiatorType::Other:
        return Inspector::Protocol::Network::Initiator::Type::Other;
    }

    ASSERT_NOT_REACHED();
    return Inspector::Protocol::Network::Initiator::Type::Other;
}

// Reconstructs Protocol::Console::StackTrace and its async parent chain, mirroring both
// ScriptCallStack::buildInspectorObject (level 0) and AsyncStackTrace::buildInspectorObject (the
// parent levels). Walks from the deepest level back to level 0, since a level's protocol object can
// only be attached once its parent's has been built.
static Ref<Inspector::Protocol::Console::StackTrace> buildStackTraceObject(const Vector<InitiatorStackTraceLevel>& levels)
{
    ASSERT(!levels.isEmpty());

    RefPtr<Inspector::Protocol::Console::StackTrace> parentStackTraceObject;
    for (auto& level : borrow(levels).get() | std::views::reverse) {
        auto callFrames = JSON::ArrayOf<Inspector::Protocol::Console::CallFrame>::create();
        for (auto& frame : borrow(level.callFrames)) {
            callFrames->addItem(Inspector::Protocol::Console::CallFrame::create()
                .setFunctionName(frame.functionName)
                .setUrl(frame.sourceURL)
                .setScriptId(String::number(frame.sourceID))
                .setLineNumber(frame.lineNumber)
                .setColumnNumber(frame.columnNumber)
                .release());
        }

        auto stackTraceObject = Inspector::Protocol::Console::StackTrace::create()
            .setCallFrames(WTF::move(callFrames))
            .release();
        if (level.truncated)
            stackTraceObject->setTruncated(true);
        if (level.topCallFrameIsBoundary)
            stackTraceObject->setTopCallFrameIsBoundary(true);
        if (parentStackTraceObject)
            stackTraceObject->setParentStackTrace(parentStackTraceObject.releaseNonNull());

        parentStackTraceObject = WTF::move(stackTraceObject);
    }

    return parentStackTraceObject.releaseNonNull();
}

Ref<Inspector::Protocol::Network::Initiator> buildInitiatorObject(const InitiatorData& data, const String& frameTargetId)
{
    auto initiatorObject = Inspector::Protocol::Network::Initiator::create()
        .setType(toProtocol(data.type))
        .release();

    switch (data.type) {
    case InitiatorType::Script:
        if (!data.stackTrace.isEmpty())
            initiatorObject->setStackTrace(buildStackTraceObject(data.stackTrace));
        break;
    case InitiatorType::Parser:
        initiatorObject->setUrl(data.parserURL);
        if (data.parserLineNumber)
            initiatorObject->setLineNumber(*data.parserLineNumber);
        break;
    case InitiatorType::Other:
        break;
    }

    if (data.nodeId) {
        if (!data.nodeIdIsFromFrameTarget)
            initiatorObject->setNodeId(*data.nodeId);
        else if (!frameTargetId.isEmpty()) {
            initiatorObject->setNodeId(*data.nodeId);
            initiatorObject->setNodeTargetId(frameTargetId);
        }
    }

    return initiatorObject;
}

RequestExtras copyRequestExtras(const ResourceRequest& request, const ResourceLoader* resourceLoader)
{
    RequestExtras requestExtras;

    if (RefPtr body = request.httpBody(); body && !body->isEmpty()) {
        // FIXME: <https://webkit.org/b/326621> Cap the size of postData.
        // flatten() omits files, so a non-empty body can yield no bytes. Keep postData non-null for it.
        auto bytes = body->flatten();
        requestExtras.postData = bytes.isEmpty() ? emptyString() : String::fromUTF8WithLatin1Fallback(borrow(bytes)->span());
    }

    if (resourceLoader) {
        requestExtras.referrerPolicy = resourceLoader->options().referrerPolicy;
        requestExtras.integrity = resourceLoader->options().integrity;
    }

    return requestExtras;
}

Ref<Inspector::Protocol::Network::Request> buildObjectForResourceRequest(const ResourceRequest& request, const RequestExtras& requestExtras)
{
    auto requestObject = Inspector::Protocol::Network::Request::create()
        .setUrl(request.url().string())
        .setMethod(request.httpMethod())
        .setHeaders(buildObjectForHeaders(request.httpHeaderFields()))
        .release();

    if (!requestExtras.postData.isNull())
        requestObject->setPostData(requestExtras.postData);

    if (requestExtras.referrerPolicy)
        requestObject->setReferrerPolicy(referrerPolicyToProtocol(*requestExtras.referrerPolicy));

    if (!requestExtras.integrity.isEmpty())
        requestObject->setIntegrity(requestExtras.integrity);

    return requestObject;
}

} // namespace Inspector::ResourceUtilities
