/*
 * Copyright (C) 2011 Google Inc. All rights reserved.
 * Copyright (C) 2016-2025 Apple Inc. All rights reserved.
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
 *
 */

#include "config.h"
#include "LinkLoader.h"

#include "CSSStyleSheet.h"
#include "CachedCSSStyleSheet.h"
#include "CachedRawResource.h"
#include "GCAllocation.h"
#include "CachedResourceLoader.h"
#include "CachedResourceRequest.h"
#include "ContainerNode.h"
#include "CrossOriginAccessControl.h"
#include "DefaultResourceLoadPriority.h"
#include "DocumentLoader.h"
#include "DocumentPage.h"
#include "DocumentResourceLoader.h"
#include "FetchRequestDestination.h"
#include "FrameDestructionObserverInlines.h"
#include "FrameLoader.h"
#include "HTMLSrcsetParser.h"
#include "JSFetchRequestDestination.h"
#include "LinkHeader.h"
#include "LinkPreloadResourceClients.h"
#include "LinkRelAttribute.h"
#include "LoaderStrategy.h"
#include "LocalFrame.h"
#include "LocalFrameLoaderClient.h"
#include "LocalFrameView.h"
#include "MIMETypeRegistry.h"
#include "MediaQueryEvaluator.h"
#include "MediaQueryParser.h"
#include "NodeRenderStyle.h"
#include "PlatformStrategies.h"
#include "RenderElement.h"
#include "ResourceError.h"
#include "Settings.h"
#include "SizesAttributeParser.h"
#include "StyleResolver.h"
#include "UserContentProvider.h"
#include <JavaScriptCore/ConsoleTypes.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

Ref<LinkLoader> LinkLoader::create(LinkLoaderClient& client)
{
    return adoptRef(*new LinkLoader(client));
}

LinkLoader::LinkLoader(LinkLoaderClient& client)
    : m_client(client)
{
}

LinkLoader::~LinkLoader()
{
    // Owned by a node (HTMLLinkElement), so this can run at sweep, where removeClient() must wait until after
    // the sweep (phase3-spec §7.2 W + F). The client entry becomes null when this loader's weak factory goes.
    if (isInGCDestructor())
        CachedResource::removeClientsDestroyedByGCAfterSweep(m_cachedLinkResource.get());
    else if (RefPtr cachedLinkResource = m_cachedLinkResource)
        cachedLinkResource->removeClient(*this);
    if (isInGCDestructor()) {
        // The preload clients are refcounted and hold this loader weakly; they drop their resources after the sweep.
        if (m_preloadResourceClient || m_compressionDictionaryLoadResourceClient) {
            deferUntilAfterSweep([preloadClient = WTF::move(m_preloadResourceClient), compressionDictionaryClient = WTF::move(m_compressionDictionaryLoadResourceClient)] {
                if (preloadClient)
                    preloadClient->clear();
                if (compressionDictionaryClient)
                    compressionDictionaryClient->clear();
            });
        }
        return;
    }
    if (RefPtr client = m_preloadResourceClient)
        client->clear();
    if (RefPtr client = m_compressionDictionaryLoadResourceClient)
        client->clear();
}

void LinkLoader::triggerEvents(const CachedResource& resource)
{
    RefPtr client = m_client.get();
    if (!client)
        return;

    if (resource.errorOccurred()) {
        client->linkLoadingErrored();
        return;
    }

    client->linkLoaded();
}

void LinkLoader::triggerError()
{
    if (RefPtr client = m_client.get())
        client->linkLoadingErrored();
}

void LinkLoader::notifyFinished(CachedResource& resource, const NetworkLoadMetrics&, LoadWillContinueInAnotherProcess)
{
    ASSERT_UNUSED(resource, m_cachedLinkResource.get() == &resource);

    RefPtr cachedLinkResource = m_cachedLinkResource;
    triggerEvents(*cachedLinkResource);

    cachedLinkResource->removeClient(*this);
    m_cachedLinkResource = nullptr;
}

void LinkLoader::loadLinksFromHeader(const String& headerValue, const URL& baseURL, Document& document, MediaAttributeCheck mediaAttributeCheck)
{
    if (headerValue.isEmpty())
        return;
    LinkHeaderSet headerSet(headerValue);
    for (auto& header : headerSet) {
        if (!header.valid() || header.url().isEmpty() || header.rel().isEmpty())
            continue;
        if ((mediaAttributeCheck == MediaAttributeCheck::MediaAttributeNotEmpty && !header.isViewportDependent())
            || (mediaAttributeCheck == MediaAttributeCheck::MediaAttributeEmpty && header.isViewportDependent())) {
                continue;
        }

        LinkRelAttribute relAttribute(document, header.rel());
        URL url(baseURL, header.url());
        // Sanity check to avoid re-entrancy here.
        if (equalIgnoringFragmentIdentifier(url, baseURL))
            continue;

        auto fetchPriority = parseEnumerationFromString<RequestPriority>(header.fetchPriority()).value_or(RequestPriority::Auto);
        LinkLoadParameters params { relAttribute, url, header.as(), header.media(), header.mimeType(), header.crossOrigin(), header.imageSrcSet(), header.imageSizes(), header.nonce(), { },
            parseReferrerPolicy(header.referrerPolicy(), ReferrerPolicySource::ReferrerPolicyAttribute).value_or(ReferrerPolicy::EmptyString), fetchPriority };

        preconnectIfNeeded(params, document);
        preloadIfNeeded(params, document, nullptr);
    }
}

void LinkLoader::loadCompressionDictionariesFromHeader(const String& headerValue, const URL& baseURL, Document& document)
{
    if (headerValue.isEmpty())
        return;
    LinkHeaderSet headerSet(headerValue);
    for (auto& header : headerSet) {
        if (!header.valid() || header.url().isEmpty() || header.rel().isEmpty())
            continue;

        LinkRelAttribute relAttribute(document, header.rel());
        if (!relAttribute.isCompressionDictionary)
            continue;

        URL url(baseURL, header.url());
        // Sanity check to avoid re-entrancy here.
        if (equalIgnoringFragmentIdentifier(url, baseURL))
            continue;

        auto fetchPriority = parseEnumerationFromString<RequestPriority>(header.fetchPriority()).value_or(RequestPriority::Auto);
        LinkLoadParameters params { relAttribute, url, header.as(), header.media(), header.mimeType(), header.crossOrigin(), header.imageSrcSet(), header.imageSizes(), header.nonce(), { },
            parseReferrerPolicy(header.referrerPolicy(), ReferrerPolicySource::ReferrerPolicyAttribute).value_or(ReferrerPolicy::EmptyString), fetchPriority };

        loadCompressionDictionaryIfNeeded(params, document, nullptr);
    }
}

std::optional<CachedResource::Type> LinkLoader::resourceTypeFromAsAttribute(const String& as, Document& document, ShouldLog shouldLogError, IsModulePreload isModulePreload)
{
    if (equalLettersIgnoringASCIICase(as, "fetch"_s))
        return CachedResource::Type::RawResource;
    // `as` is an enumerated attribute, so its keywords are matched ASCII case-insensitively.
    auto destination = parseEnumerationFromString<FetchRequestDestination>(as.convertToASCIILowercase());
    if (!destination) {
        if (shouldLogError == ShouldLog::Yes)
            document.addConsoleMessage(MessageSource::Network, MessageLevel::Error, "<link rel=preload> must have a valid `as` value"_s);
        return std::nullopt;
    }
    switch (*destination) {
    case FetchRequestDestination::EmptyString:
        if (shouldLogError == ShouldLog::Yes)
            document.addConsoleMessage(MessageSource::Network, MessageLevel::Error, "<link rel=preload> cannot have the empty string as `as` value"_s);
        return std::nullopt;
    case FetchRequestDestination::Audio:
        if (document.settings().mediaPreloadingEnabled())
            return CachedResource::Type::MediaResource;
        return std::nullopt;
    case FetchRequestDestination::Audioworklet:
        return CachedResource::Type::Script;
    case FetchRequestDestination::Document:
        return std::nullopt;
    case FetchRequestDestination::CompressionDictionary:
        return std::nullopt;
    case FetchRequestDestination::Embed:
        return std::nullopt;
    case FetchRequestDestination::Environmentmap:
        return std::nullopt;
    case FetchRequestDestination::Font:
        return CachedResource::Type::FontResource;
    case FetchRequestDestination::Image:
        return CachedResource::Type::ImageResource;
    case FetchRequestDestination::Iframe:
        return std::nullopt;
    case FetchRequestDestination::Json:
        if (isModulePreload == IsModulePreload::Yes)
            return CachedResource::Type::JSON;
        if (shouldLogError == ShouldLog::Yes)
            document.addConsoleMessage(MessageSource::Network, MessageLevel::Error, "<link rel=preload> does not support `json` as `as` value"_s);
        return std::nullopt;
    case FetchRequestDestination::Manifest:
        return std::nullopt;
    case FetchRequestDestination::Model:
        return std::nullopt;
    case FetchRequestDestination::Object:
        return std::nullopt;
    case FetchRequestDestination::Paintworklet:
        return CachedResource::Type::Script;
    case FetchRequestDestination::Report:
        return std::nullopt;
    case FetchRequestDestination::Script:
        return CachedResource::Type::Script;
    case FetchRequestDestination::Serviceworker:
        return CachedResource::Type::Script;
    case FetchRequestDestination::Sharedworker:
        return CachedResource::Type::Script;
    case FetchRequestDestination::Speculationrules:
        return CachedResource::Type::Script;
    case FetchRequestDestination::Style:
        return CachedResource::Type::CSSStyleSheet;
    case FetchRequestDestination::Text:
        if (isModulePreload == IsModulePreload::Yes)
            return CachedResource::Type::Text;
        if (shouldLogError == ShouldLog::Yes)
            document.addConsoleMessage(MessageSource::Network, MessageLevel::Error, "<link rel=preload> does not support `text` as `as` value"_s);
        return std::nullopt;
    case FetchRequestDestination::Track:
#if ENABLE(VIDEO)
        return CachedResource::Type::TextTrackResource;
#else
        return std::nullopt;
#endif
    case FetchRequestDestination::Video:
        if (document.settings().mediaPreloadingEnabled())
            return CachedResource::Type::MediaResource;
        return std::nullopt;
    case FetchRequestDestination::Worker:
        return CachedResource::Type::Script;
    case FetchRequestDestination::Xslt:
        return std::nullopt;
    }
    return std::nullopt;
}

static RefPtr<LinkPreloadResourceClient> createLinkPreloadResourceClient(CachedResource& resource, LinkLoader& loader, Document& document)
{
    switch (resource.type()) {
    case CachedResource::Type::ImageResource:
        return LinkPreloadImageResourceClient::create(loader, downcast<CachedImage>(resource));
    case CachedResource::Type::JSON:
    case CachedResource::Type::Text:
    case CachedResource::Type::Script:
        return LinkPreloadDefaultResourceClient::create(loader, downcast<CachedScript>(resource));
    case CachedResource::Type::CSSStyleSheet:
        return LinkPreloadStyleResourceClient::create(loader, downcast<CachedCSSStyleSheet>(resource));
    case CachedResource::Type::FontResource:
        return LinkPreloadFontResourceClient::create(loader, downcast<CachedFont>(resource));
#if ENABLE(VIDEO)
    case CachedResource::Type::TextTrackResource:
        return LinkPreloadDefaultResourceClient::create(loader, downcast<CachedTextTrack>(resource));
#endif
    case CachedResource::Type::MediaResource:
        ASSERT_UNUSED(document, document.settings().mediaPreloadingEnabled());
        [[fallthrough]];
    case CachedResource::Type::RawResource:
        return LinkPreloadRawResourceClient::create(loader, downcast<CachedRawResource>(resource));
    case CachedResource::Type::MainResource:
    case CachedResource::Type::Icon:
    case CachedResource::Type::SVGFontResource:
    case CachedResource::Type::SVGDocumentResource:
#if ENABLE(XSLT)
    case CachedResource::Type::XSLStyleSheet:
#endif
    case CachedResource::Type::Beacon:
    case CachedResource::Type::Ping:
    case CachedResource::Type::LinkPrefetch:
#if ENABLE(APPLICATION_MANIFEST)
    case CachedResource::Type::ApplicationManifest:
#endif
#if ENABLE(MODEL_ELEMENT)
    case CachedResource::Type::EnvironmentMapResource:
    case CachedResource::Type::ModelResource:
#endif
        // None of these values is currently supported as an `as` value.
        ASSERT_NOT_REACHED();
    }
    return nullptr;
}

bool LinkLoader::isSupportedType(CachedResource::Type resourceType, const String& mimeType, Document& document)
{
    if (mimeType.isEmpty())
        return true;
    switch (resourceType) {
    case CachedResource::Type::ImageResource:
        return MIMETypeRegistry::isSupportedImageVideoOrSVGMIMEType(mimeType);
    case CachedResource::Type::JSON:
        return MIMETypeRegistry::isSupportedJSONMIMEType(mimeType);
    case CachedResource::Type::Script:
        return MIMETypeRegistry::isSupportedJavaScriptMIMEType(mimeType);
    case CachedResource::Type::Text:
        return true;
    case CachedResource::Type::CSSStyleSheet:
        return MIMETypeRegistry::isSupportedStyleSheetMIMEType(mimeType);
    case CachedResource::Type::FontResource:
        return MIMETypeRegistry::isSupportedFontMIMEType(mimeType);
    case CachedResource::Type::MediaResource:
        if (!document.settings().mediaPreloadingEnabled())
            ASSERT_NOT_REACHED();
        return MIMETypeRegistry::isSupportedMediaMIMEType(mimeType);
#if ENABLE(VIDEO)
    case CachedResource::Type::TextTrackResource:
        return MIMETypeRegistry::isSupportedTextTrackMIMEType(mimeType);
#endif
    case CachedResource::Type::RawResource:
#if ENABLE(APPLICATION_MANIFEST)
    case CachedResource::Type::ApplicationManifest:
#endif
        return true;
    default:
        ASSERT_NOT_REACHED();
    }
    return false;
}

void LinkLoader::preconnectIfNeeded(const LinkLoadParameters& params, Document& document)
{
    if (!params.relAttribute.isLinkPreconnect || !params.href.isValid() || !params.href.protocolIsInHTTPFamily() || !document.frame())
        return;

    ResourceRequest request { URL { params.href } };
#if ENABLE(CONTENT_EXTENSIONS)
    RefPtr page = document.page();
    RefPtr documentLoader = document.loader();
    RefPtr frame = document.frame();
    RefPtr userContentProvider = frame ? frame->userContentProvider() : nullptr;
    if (page && documentLoader && userContentProvider) {
        auto results = userContentProvider->processContentRuleListsForLoad(*page, params.href, ContentExtensions::ResourceType::Ping, *documentLoader);
        if (results.shouldBlock())
            return;
        ContentExtensions::applyResultsToRequest(WTF::move(results), page.get(), request);
    }
#endif

    ASSERT(document.settings().linkPreconnectEnabled());
    StoredCredentialsPolicy storageCredentialsPolicy = StoredCredentialsPolicy::Use;
    if (equalLettersIgnoringASCIICase(params.crossOrigin, "anonymous"_s) && !protect(document.securityOrigin())->isSameOriginDomain(SecurityOrigin::create(params.href)))
        storageCredentialsPolicy = StoredCredentialsPolicy::DoNotUse;
    ASSERT(document.frame()->loader().networkingContext());
    platformStrategies()->loaderStrategy()->preconnectTo(protect(document.frame()->loader()), WTF::move(request), storageCredentialsPolicy, LoaderStrategy::ShouldPreconnectAsFirstParty::No, [weakDocument = WeakPtr { document }, href = params.href](ResourceError error) {
        RefPtr document = weakDocument.get();
        if (!document)
            return;

        if (!error.isNull())
            document->addConsoleMessage(MessageSource::Network, MessageLevel::Error, makeString("Failed to preconnect to "_s, href.string(), ". Error: "_s, error.localizedDescription()));
        else
            document->addConsoleMessage(MessageSource::Network, MessageLevel::Info, makeString("Successfully preconnected to "_s, href.string()));
    });
}

RefPtr<LinkPreloadResourceClient> LinkLoader::preloadIfNeeded(const LinkLoadParameters& params, Document& document, LinkLoader* loader)
{
    std::optional<CachedResource::Type> type;
    if (!document.loader())
        return nullptr;

    if (params.relAttribute.isLinkModulePreload) {
        type = LinkLoader::resourceTypeFromAsAttribute(params.as, document, ShouldLog::No, IsModulePreload::Yes);
        if (!type)
            type = CachedResource::Type::Script;
        if (type && type != CachedResource::Type::Script && type != CachedResource::Type::JSON && type != CachedResource::Type::Text) {
            if (loader)
                loader->triggerError();
            return nullptr;
        }
    } else if (params.relAttribute.isLinkPreload) {
        ASSERT(document.settings().linkPreloadEnabled());
        type = LinkLoader::resourceTypeFromAsAttribute(params.as, document, ShouldLog::Yes);
    }

    if (!type)
        return nullptr;

    URL url;
    if (type == CachedResource::Type::ImageResource && !params.imageSrcSet.isEmpty()) {
        auto sourceSize = SizesAttributeParser(params.imageSizes, document).effectiveSize();
        auto candidate = bestFitSourceForImageAttributes(document.deviceScaleFactor(), params.href.string(), params.imageSrcSet, sourceSize);
        url = document.encodingParseURL(URL({ }, candidate.string.toString()).string());
    } else
        url = document.encodingParseURL(params.href.string());

    if (!url.isValid()) {
        if (params.relAttribute.isLinkModulePreload)
            document.addConsoleMessage(MessageSource::Network, MessageLevel::Error, "<link rel=modulepreload> has an invalid `href` value"_s);
        else if (params.imageSrcSet.isEmpty())
            document.addConsoleMessage(MessageSource::Network, MessageLevel::Error, "<link rel=preload> has an invalid `href` value"_s);
        else
            document.addConsoleMessage(MessageSource::Network, MessageLevel::Error, "<link rel=preload> has an invalid `imagesrcset` value"_s);
        return nullptr;
    }
    auto queries = MQ::MediaQueryParser::parse(params.media, document.cssParserContext());
    if (!MQ::MediaQueryEvaluator { screenAtom(), document }.evaluate(queries))
        return nullptr;
    if (!isSupportedType(type.value(), params.mimeType, document))
        return nullptr;

    auto options = CachedResourceLoader::defaultCachedResourceOptions();
    options.referrerPolicy = params.referrerPolicy;
    options.priority = params.fetchPriority;
    options.nonce = params.nonce;
    options.integrity = params.integrity;

    auto linkRequest = [&]() {
        if (params.relAttribute.isLinkModulePreload) {
            options.mode = FetchOptions::Mode::Cors;
            options.credentials = equalLettersIgnoringASCIICase(params.crossOrigin, "use-credentials"_s) ? FetchOptions::Credentials::Include : FetchOptions::Credentials::SameOrigin;
            CachedResourceRequest cachedRequest { ResourceRequest { WTF::move(url) }, WTF::move(options) };
            Ref securityOrigin = document.securityOrigin();
            cachedRequest.setOrigin(securityOrigin.get());
            updateRequestForAccessControl(cachedRequest.resourceRequest(), securityOrigin.get(), options.storedCredentialsPolicy);
            return cachedRequest;
        }
        return createPotentialAccessControlRequest(WTF::move(url), WTF::move(options), document, params.crossOrigin);
    }();
    linkRequest.setInternalPriority(DefaultResourceLoadPriority::forResourceType(type.value()));
    linkRequest.setInitiatorType("link"_s);
    linkRequest.setIgnoreForRequestCount(true);
    linkRequest.setIsLinkPreload();

    RefPtr<CachedResource> cachedLinkResource;
    if (auto result = protect(document.cachedResourceLoader())->preload(type.value(), WTF::move(linkRequest)))
        cachedLinkResource = WTF::move(result.value());

    if (cachedLinkResource && cachedLinkResource->type() != *type)
        return nullptr;

    if (cachedLinkResource && loader)
        return createLinkPreloadResourceClient(*cachedLinkResource, *loader, document);

    if (loader)
        loader->triggerError();
    return nullptr;
}

void LinkLoader::prefetchIfNeeded(const LinkLoadParameters& params, Document& document)
{
    if (!params.href.isValid() || !document.frame())
        return;

    ASSERT(document.settings().linkPrefetchEnabled());
    std::optional<ResourceLoadPriority> priority;
    CachedResource::Type type = CachedResource::Type::LinkPrefetch;

    if (RefPtr resource = std::exchange(m_cachedLinkResource, nullptr))
        resource->removeClient(*this);

    // FIXME: Add further prefetch restrictions/limitations:
    // - third-party iframes cannot trigger prefetches
    // - Number of prefetches of a given page is limited (to 1 maybe?)
    ResourceLoaderOptions options = CachedResourceLoader::defaultCachedResourceOptions();
    options.contentSecurityPolicyImposition = ContentSecurityPolicyImposition::DoPolicyCheck;
    options.certificateInfoPolicy = CertificateInfoPolicy::IncludeCertificateInfo;
    options.credentials = FetchOptions::Credentials::SameOrigin;
    options.redirect = FetchOptions::Redirect::Manual;
    options.mode = FetchOptions::Mode::Navigate;
    options.serviceWorkersMode = ServiceWorkersMode::None;
    options.cachingPolicy = CachingPolicy::DisallowCaching;
    options.referrerPolicy = params.referrerPolicy;
    options.nonce = params.nonce;
    if (auto result = protect(document.cachedResourceLoader())->requestLinkResource(type, CachedResourceRequest(ResourceRequest { document.encodingParseURL(params.href.string()) }, options, priority)))
        m_cachedLinkResource = WTF::move(result.value());
    else
        m_cachedLinkResource = nullptr;
    if (RefPtr cachedLinkResource = m_cachedLinkResource)
        cachedLinkResource->addClient(*this);
}

void LinkLoader::cancelLoad()
{
    if (RefPtr client = m_preloadResourceClient)
        client->clear();
    if (RefPtr client = m_compressionDictionaryLoadResourceClient)
        client->clear();
}

void LinkLoader::loadLink(const LinkLoadParameters& params, Document& document)
{
    if (params.relAttribute.isDNSPrefetch) {
        if (RefPtr frame = document.frame())
            frame->loader().prefetchDNSIfNeeded(params.href);
    } else if (params.relAttribute.isLinkPreconnect)
        preconnectIfNeeded(params, document);
    else if (params.relAttribute.isLinkPrefetch) {
        prefetchIfNeeded(params, document);
        return;
    }

    if (RefPtr client = m_client.get(); client && client->shouldLoadLink()) {
        auto resourceClient = preloadIfNeeded(params, document, this);
        if (RefPtr client = m_preloadResourceClient)
            client->clear();
        if (resourceClient)
            m_preloadResourceClient = WTF::move(resourceClient);
    }
}

// https://whatpr.org/html/11620/links.html#load-a-compression-dictionary
RefPtr<LinkPreloadResourceClient> LinkLoader::loadCompressionDictionaryIfNeeded(const LinkLoadParameters& params, Document& document, LinkLoader* loader)
{
    if (!document.loader())
        return nullptr;

    URL url = document.encodingParseURL(params.href.string());
    if (!url.isValid()) {
        document.addConsoleMessage(MessageSource::Network, MessageLevel::Error, "rel=compression-dictionary has an invalid URL"_s);
        return nullptr;
    }

    auto options = CachedResourceLoader::defaultCachedResourceOptions();
    options.referrerPolicy = params.referrerPolicy;
    options.priority = params.fetchPriority;
    options.nonce = params.nonce;
    options.destination = FetchOptions::Destination::CompressionDictionary;

    // No CORS is coerced to Anonymous, so this is always a CORS fetch.
    auto crossOrigin = params.crossOrigin.isNull() ? String { "anonymous"_s } : params.crossOrigin;
    auto linkRequest = createPotentialAccessControlRequest(ResourceRequest { WTF::move(url) }, WTF::move(options), document, crossOrigin);
    linkRequest.setInternalPriority(DefaultResourceLoadPriority::forResourceType(CachedResource::Type::RawResource));
    linkRequest.setInitiatorType("link"_s);
    linkRequest.setIgnoreForRequestCount(true);

    RefPtr<CachedResource> cachedLinkResource;
    if (auto result = protect(document.cachedResourceLoader())->requestRawResource(WTF::move(linkRequest)))
        cachedLinkResource = WTF::move(result.value());

    if (cachedLinkResource && loader)
        return createLinkPreloadResourceClient(*cachedLinkResource, *loader, document);

    if (loader)
        loader->triggerError();
    return nullptr;
}

void LinkLoader::loadCompressionDictionaryLink(const LinkLoadParameters& params, Document& document)
{
    RefPtr client = m_client.get();
    if (!client || !client->shouldLoadLink())
        return;

    document.queueCompressionDictionaryLoad([protectedThis = Ref { *this }, params, weakDocument = WeakPtr { document }] {
        RefPtr document = weakDocument.get();
        if (!document)
            return;
        auto resourceClient = loadCompressionDictionaryIfNeeded(params, *document, protectedThis.ptr());
        if (RefPtr existingClient = protectedThis->m_compressionDictionaryLoadResourceClient)
            existingClient->clear();
        if (resourceClient)
            protectedThis->m_compressionDictionaryLoadResourceClient = WTF::move(resourceClient);
    });
}

}
