/*
    Copyright (C) 1998 Lars Knoll (knoll@mpi-hd.mpg.de)
    Copyright (C) 2001 Dirk Mueller (mueller@kde.org)
    Copyright (C) 2002 Waldo Bastian (bastian@kde.org)
    Copyright (C) 2004-2025 Apple Inc. All rights reserved.
    Copyright (C) 2009 Torch Mobile Inc. http://www.torchmobile.com/

    This library is free software; you can redistribute it and/or
    modify it under the terms of the GNU Library General Public
    License as published by the Free Software Foundation; either
    version 2 of the License, or (at your option) any later version.

    This library is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
    Library General Public License for more details.

    You should have received a copy of the GNU Library General Public License
    along with this library; see the file COPYING.LIB.  If not, write to
    the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
    Boston, MA 02110-1301, USA.

    This class provides all functionality needed for loading images, style sheets and html
    pages from the web. It has a memory cache for these objects.
*/

#include "config.h"
#include "CachedResourceLoader.h"

#include "CachePolicy.h"
#include "CachedCSSStyleSheet.h"
#include "CachedFont.h"
#include "CachedImage.h"
#include "CachedRawResource.h"
#include "CachedResourceRequest.h"
#include "CachedSVGDocument.h"
#include "CachedSVGFont.h"
#include "CachedScript.h"
#include "CachedTextTrack.h"
#include "CachedXSLStyleSheet.h"
#include "Chrome.h"
#include "ChromeClient.h"
#include "ContentExtensionError.h"
#include "ContentExtensionRule.h"
#include "ContentRuleListBlockedLoadInfo.h"
#include "ContentRuleListResults.h"
#include "ContentSecurityPolicy.h"
#include "CookieJar.h"
#include "CrossOriginAccessControl.h"
#include "CrossOriginEmbedderPolicy.h"
#include "CrossOriginMode.h"
#include "CrossOriginOpenerPolicy.h"
#include "CustomHeaderFields.h"
#include "DNS.h"
#include "DateComponents.h"
#include "DocumentInlines.h"
#include "DocumentIsolationPolicy.h"
#include "DocumentLoader.h"
#include "DocumentPage.h"
#include "DocumentQuirks.h"
#include "DocumentResourceLoader.h"
#include "DocumentSecurityOrigin.h"
#include "FrameDestructionObserverInlines.h"
#include "FrameInlines.h"
#include "FrameLoadRequest.h"
#include "FrameLoader.h"
#include "HTMLElement.h"
#include "HTMLFrameOwnerElement.h"
#include "HTTPHeaderField.h"
#include "InspectorInstrumentation.h"
#include "IntegrityPolicy.h"
#include "LegacySchemeRegistry.h"
#include "LoaderStrategy.h"
#include "LocalDOMWindow.h"
#include "LocalFrame.h"
#include "LocalFrameLoaderClient.h"
#include "LocalizedStrings.h"
#include "Logging.h"
#include "MemoryCache.h"
#include "OriginAccessPatterns.h"
#include "Page.h"
#include "PingLoader.h"
#include "PlatformStrategies.h"
#include "RemoteFrame.h"
#include "RenderElement.h"
#include "ResourceLoadInfo.h"
#include "ResourceTiming.h"
#include "SVGElementTypeHelpers.h"
#include "ScriptController.h"
#include "ScriptExecutionContext.h"
#include "SecurityOrigin.h"
#include "SecurityPolicy.h"
#include "ServiceWorker.h"
#include "Settings.h"
#include "StyleSheetContents.h"
#include "SubresourceIntegrity.h"
#include "SubresourceLoader.h"
#include "UserContentController.h"
#include "UserStyleSheet.h"
#include <pal/SessionID.h>
#include <wtf/Borrow.h>
#include <wtf/RuntimeApplicationChecks.h>
#include <wtf/Scope.h>
#include <wtf/text/CString.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/TextStream.h>
#include <wtf/text/WTFString.h>
#include "LocalFrameInlines.h"

#if ENABLE(APPLICATION_MANIFEST)
#include "CachedApplicationManifest.h"
#endif

#if PLATFORM(IOS_FAMILY)
#import <pal/system/ios/Device.h>
#endif

#undef CACHEDRESOURCELOADER_RELEASE_LOG
#define PAGE_ID(frame) (frame.pageID() ? frame.pageID()->toUInt64() : 0)
#define FRAME_ID(frame) (frame.frameID().toUInt64())
#define CACHEDRESOURCELOADER_RELEASE_LOG(fmt, ...) RELEASE_LOG(Network, "%p - CachedResourceLoader::" fmt, this, ##__VA_ARGS__)
#define CACHEDRESOURCELOADER_RELEASE_LOG_WITH_FRAME(fmt, frame, ...) RELEASE_LOG(Network, "%p - [pageID=%" PRIu64 ", frameID=%" PRIu64 "] CachedResourceLoader::" fmt, this, PAGE_ID(frame), FRAME_ID(frame), ##__VA_ARGS__)

namespace WebCore {

// Timeout for link preloads to be used after window.onload
static const Seconds unusedPreloadTimeout { 3_s };

template<typename T>
static inline ResourceErrorOr<Ref<T>> castCachedResourceTo(ResourceErrorOr<Ref<CachedResource>>&& cachedResource)
{
    if (cachedResource)
        return downcast<T>(WTF::move(cachedResource.value()));
    return makeUnexpected(cachedResource.error());
}

static ScriptTrackingPrivacyProtectionsEnabled requiresScriptTrackingPrivacyProtections(const Document* document, const ResourceRequest& request)
{
    if (!document) [[unlikely]]
        return ScriptTrackingPrivacyProtectionsEnabled::No;

    RefPtr page = document->page();
    if (!page) [[unlikely]]
        return ScriptTrackingPrivacyProtectionsEnabled::No;

    return page->requiresScriptTrackingPrivacyProtections(request.url()) ? ScriptTrackingPrivacyProtectionsEnabled::Yes : ScriptTrackingPrivacyProtectionsEnabled::No;
}

static Ref<CachedResource> createResource(CachedResource::Type type, CachedResourceRequest&& request, PAL::SessionID sessionID, const CookieJar* cookieJar, const Settings& settings, const Document* document)
{
    switch (type) {
    case CachedResource::Type::ImageResource:
        return adoptRef(*new CachedImage(WTF::move(request), sessionID, cookieJar));
    case CachedResource::Type::CSSStyleSheet:
        return adoptRef(*new CachedCSSStyleSheet(WTF::move(request), sessionID, cookieJar));
    case CachedResource::Type::Text:
    case CachedResource::Type::JSON:
    case CachedResource::Type::Script:
        return adoptRef(*new CachedScript(WTF::move(request), sessionID, cookieJar, requiresScriptTrackingPrivacyProtections(document, request.resourceRequest())));
    case CachedResource::Type::SVGDocumentResource:
        return adoptRef(*new CachedSVGDocument(WTF::move(request), sessionID, cookieJar, settings));
    case CachedResource::Type::SVGFontResource:
        return adoptRef(*new CachedSVGFont(WTF::move(request), sessionID, cookieJar, settings));
    case CachedResource::Type::FontResource:
        return adoptRef(*new CachedFont(WTF::move(request), sessionID, cookieJar));
    case CachedResource::Type::Beacon:
    case CachedResource::Type::Ping:
    case CachedResource::Type::MediaResource:
#if ENABLE(MODEL_ELEMENT)
    case CachedResource::Type::EnvironmentMapResource:
    case CachedResource::Type::ModelResource:
#endif
    case CachedResource::Type::RawResource:
    case CachedResource::Type::Icon:
    case CachedResource::Type::MainResource:
        return adoptRef(*new CachedRawResource(WTF::move(request), type, sessionID, cookieJar));
#if ENABLE(XSLT)
    case CachedResource::Type::XSLStyleSheet:
        return adoptRef(*new CachedXSLStyleSheet(WTF::move(request), sessionID, cookieJar));
#endif
    case CachedResource::Type::LinkPrefetch:
        return adoptRef(*new CachedResource(WTF::move(request), CachedResource::Type::LinkPrefetch, sessionID, cookieJar));
#if ENABLE(VIDEO)
    case CachedResource::Type::TextTrackResource:
        return adoptRef(*new CachedTextTrack(WTF::move(request), sessionID, cookieJar));
#endif
#if ENABLE(APPLICATION_MANIFEST)
    case CachedResource::Type::ApplicationManifest:
        return adoptRef(*new CachedApplicationManifest(WTF::move(request), sessionID, cookieJar));
#endif
    }
    RELEASE_ASSERT_NOT_REACHED();
}

static Ref<CachedResource> createResource(CachedResourceRequest&& request, CachedResource& resource, const Document* document)
{
    switch (resource.type()) {
    case CachedResource::Type::ImageResource:
        return adoptRef(*new CachedImage(WTF::move(request), resource.sessionID(), resource.cookieJar()));
    case CachedResource::Type::CSSStyleSheet:
        return adoptRef(*new CachedCSSStyleSheet(WTF::move(request), resource.sessionID(), resource.cookieJar()));
    case CachedResource::Type::Text:
    case CachedResource::Type::JSON:
    case CachedResource::Type::Script:
        return adoptRef(*new CachedScript(WTF::move(request), resource.sessionID(), resource.cookieJar(), requiresScriptTrackingPrivacyProtections(document, request.resourceRequest())));
    case CachedResource::Type::SVGDocumentResource:
        return adoptRef(*new CachedSVGDocument(WTF::move(request), downcast<CachedSVGDocument>(resource)));
    case CachedResource::Type::SVGFontResource:
        return adoptRef(*new CachedSVGFont(WTF::move(request), downcast<CachedSVGFont>(resource)));
    case CachedResource::Type::FontResource:
        return adoptRef(*new CachedFont(WTF::move(request), resource.sessionID(), resource.cookieJar()));
    case CachedResource::Type::Beacon:
    case CachedResource::Type::Ping:
    case CachedResource::Type::MediaResource:
    case CachedResource::Type::RawResource:
    case CachedResource::Type::Icon:
    case CachedResource::Type::MainResource:
#if ENABLE(MODEL_ELEMENT)
    case CachedResource::Type::EnvironmentMapResource:
    case CachedResource::Type::ModelResource:
#endif
        return adoptRef(*new CachedRawResource(WTF::move(request), resource.type(), resource.sessionID(), resource.cookieJar()));
#if ENABLE(XSLT)
    case CachedResource::Type::XSLStyleSheet:
        return adoptRef(*new CachedXSLStyleSheet(WTF::move(request), resource.sessionID(), resource.cookieJar()));
#endif
    case CachedResource::Type::LinkPrefetch:
        return adoptRef(*new CachedResource(WTF::move(request), CachedResource::Type::LinkPrefetch, resource.sessionID(), resource.cookieJar()));
#if ENABLE(VIDEO)
    case CachedResource::Type::TextTrackResource:
        return adoptRef(*new CachedTextTrack(WTF::move(request), resource.sessionID(), resource.cookieJar()));
#endif
#if ENABLE(APPLICATION_MANIFEST)
    case CachedResource::Type::ApplicationManifest:
        return adoptRef(*new CachedApplicationManifest(WTF::move(request), resource.sessionID(), resource.cookieJar()));
#endif
    }
    RELEASE_ASSERT_NOT_REACHED();
}

CachedResourceLoader::CachedResourceLoader(DocumentLoader* documentLoader)
    : m_documentLoader(documentLoader)
    , m_unusedPreloadsTimer(*this, &CachedResourceLoader::warnUnusedPreloads)
    , m_garbageCollectDocumentResourcesTimer(*this, &CachedResourceLoader::garbageCollectDocumentResources)
    , m_keepaliveRequestTracker(KeepaliveRequestTracker::create())
{
}

CachedResourceLoader::~CachedResourceLoader()
{
    m_documentLoader = nullptr;
    m_document = nullptr;

    clearPreloads(ClearPreloadsMode::ClearAllPreloads);

    // Make sure no requests still point to this CachedResourceLoader
    ASSERT(m_requestCount == 0);
    m_unusedPreloadsTimer.stop();
}

CachedResource* CachedResourceLoader::cachedResource(const String& resourceURL) const
{
    ASSERT(!resourceURL.isNull());
    RefPtr document = m_document;
    ASSERT(document);
    return document ? cachedResource(MemoryCache::removeFragmentIdentifierIfNeeded(document->encodingParseURL(resourceURL))) : nullptr;
}

CachedResource* CachedResourceLoader::cachedResource(const URL& url) const
{
    ASSERT(!MemoryCache::shouldRemoveFragmentIdentifier(url));
    return m_documentResources.get(url.string()).get();
}

URL CachedResourceLoader::urlWithRequestedFragmentIdentifier(const CachedResource& resource) const
{
    URL url = resource.url();
    if (auto fragmentIdentifier = m_documentResourceFragmentIdentifiers.get(url.string()); !fragmentIdentifier.isNull())
        url.setFragmentIdentifier(fragmentIdentifier);
    return url;
}

NODELETE LocalFrame* CachedResourceLoader::frame() const
{
    return m_documentLoader ? m_documentLoader->frame() : nullptr;
}

ResourceErrorOr<RefPtr<CachedImage>> CachedResourceLoader::requestImage(CachedResourceRequest&& request, ImageLoading imageLoading)
{
    if (RefPtr frame = this->frame()) {
        if (frame->loader().pageDismissalEventBeingDispatched() != FrameLoader::PageDismissalType::None) {
            bool isRequestUpgradable { false };
            if (RefPtr document = frame->document()) {
                isRequestUpgradable = MixedContentChecker::shouldUpgradeInsecureContent(*frame, MixedContentChecker::IsUpgradable::Yes, request.resourceRequest().url(), request.options().destination, request.options().initiator, request.resourceRequest().targetAddressSpace());
                request.upgradeInsecureRequestIfNeeded(*document, isRequestUpgradable ? ContentSecurityPolicy::AlwaysUpgradeRequest::Yes : ContentSecurityPolicy::AlwaysUpgradeRequest::No);
            }
            URL requestURL = request.resourceRequest().url();
            if (requestURL.isValid() && canRequest(CachedResource::Type::ImageResource, requestURL, request.options(), ForPreload::No, isRequestUpgradable ? MixedContentChecker::IsUpgradable::Yes : MixedContentChecker::IsUpgradable::No, request.isLinkPreload(), request.resourceRequest().targetAddressSpace()))
                PingLoader::loadImage(*frame, WTF::move(requestURL));
            return { nullptr };
        }
    }

    if (imageLoading == ImageLoading::Immediate)
        imageLoading = clientDefersImage(request.resourceRequest().url());
    auto result = castCachedResourceTo<CachedImage>(requestResource(CachedResource::Type::ImageResource, WTF::move(request), ForPreload::No, imageLoading));
    if (!result)
        return makeUnexpected(result.error());
    return RefPtr { WTF::move(result.value()) };
}

ResourceErrorOr<Ref<CachedFont>> CachedResourceLoader::requestFont(CachedResourceRequest&& request, bool isSVG)
{
    if (isSVG)
        return castCachedResourceTo<CachedFont>(requestResource(CachedResource::Type::SVGFontResource, WTF::move(request)));
    return castCachedResourceTo<CachedFont>(requestResource(CachedResource::Type::FontResource, WTF::move(request)));
}

#if ENABLE(VIDEO)
ResourceErrorOr<Ref<CachedTextTrack>> CachedResourceLoader::requestTextTrack(CachedResourceRequest&& request)
{
    return castCachedResourceTo<CachedTextTrack>(requestResource(CachedResource::Type::TextTrackResource, WTF::move(request)));
}
#endif

ResourceErrorOr<Ref<CachedCSSStyleSheet>> CachedResourceLoader::requestCSSStyleSheet(CachedResourceRequest&& request)
{
    return castCachedResourceTo<CachedCSSStyleSheet>(requestResource(CachedResource::Type::CSSStyleSheet, WTF::move(request)));
}

CachedResourceHandle<CachedCSSStyleSheet> CachedResourceLoader::requestUserCSSStyleSheet(Page& page, CachedResourceRequest&& request)
{
    request.setDestinationIfNotSet(FetchOptions::Destination::Style);

    ASSERT(document());
    if (RefPtr document = this->document())
        request.resourceRequest().setShouldBlockThirdPartyStorage(document->shouldBlockThirdPartyStorage());

    Ref memoryCache = MemoryCache::singleton();
    if (request.allowsCaching()) {
        if (RefPtr existing = memoryCache->resourceForRequest(request.resourceRequest(), page.sessionID())) {
            if (auto* cssStyleSheet = dynamicDowncast<CachedCSSStyleSheet>(*existing))
                return *cssStyleSheet;
            memoryCache->remove(*existing);
        }
    }

    request.removeFragmentIdentifierIfNeeded();

    RefPtr userSheet = adoptRef(*new CachedCSSStyleSheet(WTF::move(request), page.sessionID(), protect(page.cookieJar()).ptr()));

    if (userSheet->allowsCaching())
        memoryCache->add(*userSheet);

    userSheet->load(*this);
    return userSheet;
}

ResourceErrorOr<Ref<CachedScript>> CachedResourceLoader::requestScript(CachedResourceRequest&& request)
{
    auto type = CachedResource::Type::Script;
    switch (request.options().destination) {
    case FetchOptionsDestination::Json:
        type = CachedResource::Type::JSON;
        break;
    case FetchOptionsDestination::Text:
        type = CachedResource::Type::Text;
        break;
    default:
        break;
    }
    return castCachedResourceTo<CachedScript>(requestResource(type, WTF::move(request)));
}

#if ENABLE(XSLT)
ResourceErrorOr<Ref<CachedXSLStyleSheet>> CachedResourceLoader::requestXSLStyleSheet(CachedResourceRequest&& request)
{
    return castCachedResourceTo<CachedXSLStyleSheet>(requestResource(CachedResource::Type::XSLStyleSheet, WTF::move(request)));
}
#endif

ResourceErrorOr<Ref<CachedSVGDocument>> CachedResourceLoader::requestSVGDocument(CachedResourceRequest&& request)
{
    return castCachedResourceTo<CachedSVGDocument>(requestResource(CachedResource::Type::SVGDocumentResource, WTF::move(request)));
}

ResourceErrorOr<Ref<CachedResource>> CachedResourceLoader::requestLinkResource(CachedResource::Type type, CachedResourceRequest&& request)
{
    ASSERT(frame());
    ASSERT(type == CachedResource::Type::LinkPrefetch);
    return requestResource(type, WTF::move(request));
}

ResourceErrorOr<Ref<CachedRawResource>> CachedResourceLoader::requestMedia(CachedResourceRequest&& request)
{
    auto resourceType = CachedResource::Type::MediaResource;
    switch (request.options().destination) {
    case FetchOptions::Destination::Audio:
    case FetchOptions::Destination::Video:
        break;
    case FetchOptions::Destination::Environmentmap:
#if ENABLE(MODEL_ELEMENT)
        resourceType = CachedResource::Type::EnvironmentMapResource;
        break;
#endif
    case FetchOptions::Destination::Model:
#if ENABLE(MODEL_ELEMENT)
        resourceType = CachedResource::Type::ModelResource;
        break;
#endif
    default:
        ASSERT_NOT_REACHED();
    }

    return castCachedResourceTo<CachedRawResource>(requestResource(resourceType, WTF::move(request)));
}

ResourceErrorOr<Ref<CachedRawResource>> CachedResourceLoader::requestIcon(CachedResourceRequest&& request)
{
    return castCachedResourceTo<CachedRawResource>(requestResource(CachedResource::Type::Icon, WTF::move(request)));
}

ResourceErrorOr<Ref<CachedRawResource>> CachedResourceLoader::requestRawResource(CachedResourceRequest&& request)
{
    return castCachedResourceTo<CachedRawResource>(requestResource(CachedResource::Type::RawResource, WTF::move(request)));
}

ResourceErrorOr<Ref<CachedRawResource>> CachedResourceLoader::requestBeaconResource(CachedResourceRequest&& request)
{
    ASSERT(request.options().destination == FetchOptions::Destination::EmptyString);
    return castCachedResourceTo<CachedRawResource>(requestResource(CachedResource::Type::Beacon, WTF::move(request)));
}

ResourceErrorOr<Ref<CachedRawResource>> CachedResourceLoader::requestPingResource(CachedResourceRequest&& request)
{
    ASSERT(request.options().destination == FetchOptions::Destination::EmptyString || request.options().destination == FetchOptions::Destination::Report);
    return castCachedResourceTo<CachedRawResource>(requestResource(CachedResource::Type::Ping, WTF::move(request)));
}

ResourceErrorOr<Ref<CachedRawResource>> CachedResourceLoader::requestMainResource(CachedResourceRequest&& request)
{
    return castCachedResourceTo<CachedRawResource>(requestResource(CachedResource::Type::MainResource, WTF::move(request)));
}

#if ENABLE(APPLICATION_MANIFEST)
ResourceErrorOr<Ref<CachedApplicationManifest>> CachedResourceLoader::requestApplicationManifest(CachedResourceRequest&& request)
{
    return castCachedResourceTo<CachedApplicationManifest>(requestResource(CachedResource::Type::ApplicationManifest, WTF::move(request)));
}
#endif // ENABLE(APPLICATION_MANIFEST)

#if ENABLE(MODEL_ELEMENT)
ResourceErrorOr<Ref<CachedRawResource>> CachedResourceLoader::requestEnvironmentMapResource(CachedResourceRequest&& request)
{
    return castCachedResourceTo<CachedRawResource>(requestResource(CachedResource::Type::EnvironmentMapResource, WTF::move(request)));
}

ResourceErrorOr<Ref<CachedRawResource>> CachedResourceLoader::requestModelResource(CachedResourceRequest&& request)
{
    return castCachedResourceTo<CachedRawResource>(requestResource(CachedResource::Type::ModelResource, WTF::move(request)));
}
#endif

NODELETE static MixedContentChecker::IsUpgradable isUpgradableTypeFromResourceType(CachedResource::Type type)
{
    // https://www.w3.org/TR/mixed-content/#category-upgradeable
    // Editor’s Draft, 23 February 2023
    // 3.1. Upgradeable Content
    if (type == CachedResource::Type::ImageResource
#if ENABLE(MODEL_ELEMENT)
        || type == CachedResource::Type::EnvironmentMapResource
        || type == CachedResource::Type::ModelResource
#endif
        || type == CachedResource::Type::MediaResource)
        return MixedContentChecker::IsUpgradable::Yes;

    return MixedContentChecker::IsUpgradable::No;
}

bool CachedResourceLoader::checkInsecureContent(CachedResource::Type type, const URL& url, MixedContentChecker::IsUpgradable isRequestUpgradable, IPAddressSpace targetAddressSpace) const
{
    if (!canRequestInContentDispositionAttachmentSandbox(type, url))
        return false;

    switch (type) {
    case CachedResource::Type::JSON:
    case CachedResource::Type::Text:
    case CachedResource::Type::Script:
#if ENABLE(XSLT)
    case CachedResource::Type::XSLStyleSheet:
#endif
    case CachedResource::Type::SVGDocumentResource:
    case CachedResource::Type::CSSStyleSheet:
#if ENABLE(VIDEO)
    case CachedResource::Type::TextTrackResource:
#endif
#if ENABLE(MODEL_ELEMENT)
    case CachedResource::Type::EnvironmentMapResource:
    case CachedResource::Type::ModelResource:
#endif
    case CachedResource::Type::MediaResource:
    case CachedResource::Type::RawResource:
    case CachedResource::Type::Icon:
    case CachedResource::Type::ImageResource:
    case CachedResource::Type::SVGFontResource:
    case CachedResource::Type::Beacon:
    case CachedResource::Type::Ping:
    case CachedResource::Type::FontResource: {
        if (RefPtr frame = this->frame()) {
            if (MixedContentChecker::shouldBlockRequest(*frame, url, isRequestUpgradable, targetAddressSpace))
                return false;
        }
        break;
    }
    case CachedResource::Type::MainResource:
    case CachedResource::Type::LinkPrefetch:
        // Prefetch cannot affect the current document.
#if ENABLE(APPLICATION_MANIFEST)
    case CachedResource::Type::ApplicationManifest:
#endif
        break;
    }
    return true;
}

bool CachedResourceLoader::allowedByContentSecurityPolicy(CachedResource::Type type, const URL& url, const ResourceLoaderOptions& options, ContentSecurityPolicy::RedirectResponseReceived redirectResponseReceived, const URL& preRedirectURL, bool shouldReportViolationAsConsoleMessage) const
{
    if (options.contentSecurityPolicyImposition == ContentSecurityPolicyImposition::SkipPolicyCheck)
        return true;

    RefPtr document = m_document;
    ASSERT(document);
    if (!document)
        return true;

    ASSERT(document->contentSecurityPolicy());
    CheckedPtr contentSecurityPolicy = document->contentSecurityPolicy();
    if (!contentSecurityPolicy)
        return true;

    contentSecurityPolicy->setIsReportingToConsoleEnabled(shouldReportViolationAsConsoleMessage);
    contentSecurityPolicy->setIsReportingEnabled(shouldReportViolationAsConsoleMessage);
    auto scope = makeScopeExit([&] {
        contentSecurityPolicy->setIsReportingToConsoleEnabled(true);
        contentSecurityPolicy->setIsReportingEnabled(true);
    });

    // Only object-src governs object/embed elements, regardless of resource type (CSP3 §6.1.9).
    if (options.loadedFromPluginElement == LoadedFromPluginElement::Yes)
        return contentSecurityPolicy->allowObjectFromSource(url, document->currentParserSourcePosition(), redirectResponseReceived, preRedirectURL);

    // Compression dictionaries are governed by connect-src.
    if (options.destination == FetchOptions::Destination::CompressionDictionary)
        return contentSecurityPolicy->allowConnectToSource(url, document->currentParserSourcePosition(), redirectResponseReceived, preRedirectURL);

    switch (type) {
    case CachedResource::Type::JSON:
    case CachedResource::Type::Text:
        if (!contentSecurityPolicy->allowConnectToSource(url, document->currentParserSourcePosition(), redirectResponseReceived, preRedirectURL))
            return false;
        break;
#if ENABLE(XSLT)
    case CachedResource::Type::XSLStyleSheet:
#endif
    case CachedResource::Type::Script:
        if (!contentSecurityPolicy->allowScriptFromSource(url, document->currentParserSourcePosition(), redirectResponseReceived, preRedirectURL, options.integrity, options.nonce))
            return false;
        break;
    case CachedResource::Type::CSSStyleSheet:
        if (!contentSecurityPolicy->allowStyleFromSource(url, document->currentParserSourcePosition(), redirectResponseReceived, preRedirectURL, options.nonce))
            return false;
        break;
    case CachedResource::Type::SVGDocumentResource:
    case CachedResource::Type::Icon:
    case CachedResource::Type::ImageResource:
        if (!contentSecurityPolicy->allowImageFromSource(url, document->currentParserSourcePosition(), redirectResponseReceived, preRedirectURL))
            return false;
        break;
    case CachedResource::Type::LinkPrefetch:
        if (!contentSecurityPolicy->allowPrefetchFromSource(url, document->currentParserSourcePosition(), redirectResponseReceived, preRedirectURL))
            return false;
        break;
    case CachedResource::Type::SVGFontResource:
    case CachedResource::Type::FontResource:
        if (!contentSecurityPolicy->allowFontFromSource(url, document->currentParserSourcePosition(), redirectResponseReceived, preRedirectURL))
            return false;
        break;
    case CachedResource::Type::MediaResource:
#if ENABLE(VIDEO)
    case CachedResource::Type::TextTrackResource:
#endif
        if (!contentSecurityPolicy->allowMediaFromSource(url, document->currentParserSourcePosition(), redirectResponseReceived, preRedirectURL))
            return false;
        break;
    case CachedResource::Type::Beacon:
    case CachedResource::Type::Ping:
    case CachedResource::Type::RawResource:
    case CachedResource::Type::MainResource:
#if ENABLE(MODEL_ELEMENT)
    case CachedResource::Type::EnvironmentMapResource:
    case CachedResource::Type::ModelResource:
#endif
        return true;
#if ENABLE(APPLICATION_MANIFEST)
    case CachedResource::Type::ApplicationManifest:
        if (!contentSecurityPolicy->allowManifestFromSource(url, document->currentParserSourcePosition(), redirectResponseReceived, preRedirectURL))
            return false;
        break;
#endif
    default:
        ASSERT_NOT_REACHED();
    }

    return true;
}

static inline bool isSameOriginDataURL(const URL& url, const ResourceLoaderOptions& options)
{
    // FIXME: Remove same-origin data URL flag since it was removed from fetch spec (https://github.com/whatwg/fetch/issues/381).
    return url.protocolIsData() && options.sameOriginDataURLFlag == SameOriginDataURLFlag::Set;
}

// Security checks defined in https://fetch.spec.whatwg.org/#main-fetch.
bool CachedResourceLoader::canRequest(CachedResource::Type type, const URL& url, const ResourceLoaderOptions& options, ForPreload forPreload, MixedContentChecker::IsUpgradable isRequestUpgradable, bool isLinkPreload, IPAddressSpace targetAddressSpace)
{
    if (RefPtr document = m_document) {
        if (!protect(document->securityOrigin())->canDisplay(url, OriginAccessPatternsForWebProcess::singleton())) {
            if (forPreload == ForPreload::No)
                FrameLoader::reportLocalLoadFailed(protect(frame()).get(), url.stringCenterEllipsizedToLength());
            LOG(ResourceLoading, "CachedResourceLoader::requestResource URL was not allowed by SecurityOrigin::canDisplay");
            return false;
        }

        if (options.mode == FetchOptions::Mode::SameOrigin && !protect(document->securityOrigin())->canRequest(url, OriginAccessPatternsForWebProcess::singleton()) && !isSameOriginDataURL(url, options)) {
            printAccessDeniedMessage(url);
            return false;
        }

        if (options.mode == FetchOptions::Mode::NoCors && !protect(document->securityOrigin())->canRequest(url, OriginAccessPatternsForWebProcess::singleton()) && options.redirect != FetchOptions::Redirect::Follow && type != CachedResource::Type::Ping) {
            ASSERT(type != CachedResource::Type::MainResource);
            if (RefPtr frame = this->frame()) {
                if (RefPtr frameDocument = frame->document())
                    frameDocument->addConsoleMessage(MessageSource::Security, MessageLevel::Error, "No-Cors mode requires follow redirect mode"_s);
            }
            return false;
        }

        bool shouldReportViolationAsConsoleMessage = forPreload == ForPreload::No || isLinkPreload;
        if (!allowedByContentSecurityPolicy(type, url, options, ContentSecurityPolicy::RedirectResponseReceived::No, { }, shouldReportViolationAsConsoleMessage))
            return false;

        if (shouldRequestBeBlockedByIntegrityPolicy(*document, options, url))
            return false;
    }

    // SVG Images have unique security rules that prevent all subresource requests except for data urls.
    if (type != CachedResource::Type::MainResource && frame()) {
        if (RefPtr page = frame()->page()) {
            if (page->chrome().client().isSVGImageChromeClient() && !url.protocolIsData())
                return false;
        }
    }

    // Last of all, check for insecure content. We do this last so that when folks block insecure content with a CSP policy, they don't get a warning.
    // They'll still get a warning in the console about CSP blocking the load.

    // FIXME: Should we consider whether the request is for preload here?
    if (!checkInsecureContent(type, url, isRequestUpgradable, targetAddressSpace))
        return false;

    return true;
}

// FIXME: Should we find a way to know whether the redirection is for a preload request like we do for CachedResourceLoader::canRequest?
bool CachedResourceLoader::canRequestAfterRedirection(CachedResource::Type type, const URL& url, const ResourceLoaderOptions& options, const URL& preRedirectURL, IPAddressSpace targetAddressSpace) const
{
    if (RefPtr document = m_document) {
        if (!protect(document->securityOrigin())->canDisplay(url, OriginAccessPatternsForWebProcess::singleton())) {
            FrameLoader::reportLocalLoadFailed(protect(frame()).get(), url.stringCenterEllipsizedToLength());
            LOG(ResourceLoading, "CachedResourceLoader::canRequestAfterRedirection URL was not allowed by SecurityOrigin::canDisplay");
            CACHEDRESOURCELOADER_RELEASE_LOG("canRequestAfterRedirection: URL was not allowed by SecurityOrigin::canDisplay");
            return false;
        }

        // FIXME: According to https://fetch.spec.whatwg.org/#http-redirect-fetch, we should check that the URL is HTTP(s) except if in navigation mode.
        // But we currently allow at least data URLs to be loaded.

        if (options.mode == FetchOptions::Mode::SameOrigin && !protect(document->securityOrigin())->canRequest(url, OriginAccessPatternsForWebProcess::singleton())) {
            CACHEDRESOURCELOADER_RELEASE_LOG("canRequestAfterRedirection: URL was not allowed by SecurityOrigin::canRequest");
            printAccessDeniedMessage(url);
            return false;
        }

        if (!allowedByContentSecurityPolicy(type, url, options, ContentSecurityPolicy::RedirectResponseReceived::Yes, preRedirectURL)) {
            CACHEDRESOURCELOADER_RELEASE_LOG("canRequestAfterRedirection: URL was not allowed by content policy");
            return false;
        }
    }

    // Last of all, check for insecure content. We do this last so that when folks block insecure content with a CSP policy, they don't get a warning.
    // They'll still get a warning in the console about CSP blocking the load.
    if (!checkInsecureContent(type, url, MixedContentChecker::IsUpgradable::No, targetAddressSpace)) {
        CACHEDRESOURCELOADER_RELEASE_LOG("canRequestAfterRedirection: URL was not allowed because content is insecure");
        return false;
    }

    return true;
}

// Created by binding generator.
String convertEnumerationToString(FetchOptions::Destination);
String convertEnumerationToString(FetchOptions::Mode);

const String& convertEnumerationToString(FetchMetadataSite enumerationValue)
{
    static NeverDestroyed<const String> none(MAKE_STATIC_STRING_IMPL("none"));
    static NeverDestroyed<const String> sameOrigin(MAKE_STATIC_STRING_IMPL("same-origin"));
    static NeverDestroyed<const String> sameSite(MAKE_STATIC_STRING_IMPL("same-site"));
    static NeverDestroyed<const String> crossSite(MAKE_STATIC_STRING_IMPL("cross-site"));

    switch (enumerationValue) {
    case FetchMetadataSite::None:
        return none;
    case FetchMetadataSite::SameOrigin:
        return sameOrigin;
    case FetchMetadataSite::SameSite:
        return sameSite;
    case FetchMetadataSite::CrossSite:
        return crossSite;
    }

    ASSERT_NOT_REACHED();
    return emptyString();
}

static void updateRequestFetchMetadataHeaders(ResourceRequest& request, const ResourceLoaderOptions& options, FetchMetadataSite site)
{
    // Implementing step 13 of https://fetch.spec.whatwg.org/#http-network-or-cache-fetch as of 22 Feb 2022
    // https://w3c.github.io/webappsec-fetch-metadata/#fetch-integration
    Ref requestOrigin = SecurityOrigin::create(request.url());
    if (!requestOrigin->isPotentiallyTrustworthy())
        return;

    String destinationString;
    // The Fetch IDL documents this as "" while FetchMetadata expects "empty".
    if (options.destination == FetchOptions::Destination::EmptyString || options.loadedFromFetch == LoadedFromFetch::Yes)
        destinationString = "empty"_s;
    else
        destinationString = convertEnumerationToString(options.destination);

    request.setHTTPHeaderField(HTTPHeaderName::SecFetchDest, WTF::move(destinationString));
    request.setHTTPHeaderField(HTTPHeaderName::SecFetchMode, convertEnumerationToString(options.mode));
    request.setHTTPHeaderField(HTTPHeaderName::SecFetchSite, convertEnumerationToString(site));
}

static FetchMetadataSite computeFetchMetadataSiteInternal(const ResourceRequest& request, CachedResource::Type type, FetchOptions::Mode mode, const SecurityOrigin* originalOrigin, const LocalFrame* frame, FetchMetadataSite originalSite, bool isDirectlyUserInitiatedRequest)
{
    ASSERT(frame || originalOrigin);

    // This is true when a user causes a request, such as entering a URL.
    if (mode == FetchOptions::Mode::Navigate && type == CachedResource::Type::MainResource && isDirectlyUserInitiatedRequest)
        return FetchMetadataSite::None;

    Ref contextOrigin = originalOrigin ? *originalOrigin : protect(frame->document())->securityOrigin();
    if (type == CachedResource::Type::MainResource && frame && frame->loader().activeDocumentLoader()) {
        if (auto& request = frame->loader().activeDocumentLoader()->triggeringAction().requester())
            contextOrigin = request->securityOrigin;
    }

    // If this is a redirect we start with the old value.
    // The value can never get more "secure" so a full redirect
    // chain only degrades towards cross-site.
    Ref requestOrigin = SecurityOrigin::create(request.url());
    if ((originalSite == FetchMetadataSite::SameOrigin || originalSite == FetchMetadataSite::None) && contextOrigin->isSameOriginAs(requestOrigin))
        return FetchMetadataSite::SameOrigin;
    if (originalSite != FetchMetadataSite::CrossSite && contextOrigin->isSameSiteAs(requestOrigin))
        return FetchMetadataSite::SameSite;
    return FetchMetadataSite::CrossSite;
}

FetchMetadataSite CachedResourceLoader::computeFetchMetadataSite(const ResourceRequest& request, CachedResource::Type type, FetchOptions::Mode mode, const LocalFrame& frame, bool isDirectlyUserInitiatedRequest, const DocumentLoader* documentLoader)
{
    auto site = computeFetchMetadataSiteInternal(request, type, mode, nullptr, &frame, FetchMetadataSite::SameOrigin, isDirectlyUserInitiatedRequest);

    // When a main resource load continues in a new process after a server redirect caused a process
    // swap, the redirect history is lost. Account for the pre-redirect URL to correctly degrade
    // the Sec-Fetch-Site value.
    if (type == CachedResource::Type::MainResource && documentLoader
        && documentLoader->isContinuingLoadAfterProvisionalLoadStarted()
        && documentLoader->originalURL() != request.url()) {
        ResourceRequest originalRequest { URL { documentLoader->originalURL() } };
        auto originalSite = computeFetchMetadataSiteInternal(originalRequest, type, mode, nullptr, &frame, FetchMetadataSite::SameOrigin, isDirectlyUserInitiatedRequest);
        Ref originalOrigin = SecurityOrigin::create(documentLoader->originalURL());
        site = computeFetchMetadataSiteAfterRedirection(request, type, mode, originalOrigin.get(), originalSite, isDirectlyUserInitiatedRequest);
    }

    return site;
}

FetchMetadataSite CachedResourceLoader::computeFetchMetadataSiteAfterRedirection(const ResourceRequest& request, CachedResource::Type type, FetchOptions::Mode mode, const SecurityOrigin& originalOrigin, FetchMetadataSite originalSite, bool isDirectlyUserInitiatedRequest)
{
    return computeFetchMetadataSiteInternal(request, type, mode, &originalOrigin, nullptr, originalSite, isDirectlyUserInitiatedRequest);
}

static bool shouldPerformHTTPSUpgrade(const URL& originalURL, const URL& newURL, const LocalFrame& frame, CachedResource::Type type, bool isHTTPSByDefaultEnabled, OptionSet<AdvancedPrivacyProtections> advancedPrivacyProtections, HTTPSByDefaultMode httpsByDefaultMode)
{
    if (!frame.isMainFrame() || type != CachedResource::Type::MainResource)
        return false;

    bool isSameSiteNavigation = (originalURL.isEmpty() || RegistrableDomain(newURL) == RegistrableDomain(originalURL));
    const bool isSameSiteBypassEnabled =
        isSameSiteNavigation
        && (advancedPrivacyProtections.contains(AdvancedPrivacyProtections::HTTPSOnlyExplicitlyBypassedForDomain) || frame.loader().shouldNavigateWithHTTP(isSameSiteNavigation) || originalURL.protocolIs("http"_s));

    if (RefPtr document = frame.document(); document && document->quirks().shouldNotAutoUpgradeToHTTPSNavigation(newURL))
        return false;

    return (isHTTPSByDefaultEnabled || httpsByDefaultMode != HTTPSByDefaultMode::Disabled)
        && newURL.protocolIs("http"_s)
        && !isSameSiteBypassEnabled
        && !frame.loader().isHTTPFallbackInProgressOrUpgradeDisabled();
}

bool CachedResourceLoader::updateRequestAfterRedirection(CachedResource::Type type, ResourceRequest& request, const ResourceLoaderOptions& options, FetchMetadataSite site, const URL& preRedirectURL, const URL& lastRedirectURL)
{
    ASSERT(m_documentLoader);
    if (!m_documentLoader)
        return true;

    if (RefPtr document = m_documentLoader->cachedResourceLoader().document()) {
        bool alwaysUpgradeMixedContent = document->frame() ? MixedContentChecker::shouldUpgradeInsecureContent(Ref { *document->frame() }, isUpgradableTypeFromResourceType(type), request.url(), options.destination, options.initiator, request.targetAddressSpace()) : false;
        upgradeInsecureResourceRequestIfNeeded(request, *document, alwaysUpgradeMixedContent ? ContentSecurityPolicy::AlwaysUpgradeRequest::Yes : ContentSecurityPolicy::AlwaysUpgradeRequest::No);
    }

    RefPtr frame = m_documentLoader->frame();
    if (frame) {
        RefPtr page = frame->page();
        bool isHTTPSByDefaultEnabled = page ? page->settings().httpsByDefault() : false;
        if (shouldPerformHTTPSUpgrade(lastRedirectURL, request.url(), *frame, type, isHTTPSByDefaultEnabled, m_documentLoader->advancedPrivacyProtections(), m_documentLoader->httpsByDefaultMode())) {
            auto portsForUpgradingInsecureScheme = page ? std::optional { page->portsForUpgradingInsecureSchemeForTesting() } : std::nullopt;
            auto upgradePort = (portsForUpgradingInsecureScheme && request.url().port() == portsForUpgradingInsecureScheme->first) ? std::optional { portsForUpgradingInsecureScheme->second } : std::nullopt;
            request.upgradeInsecureRequestIfNeeded(ShouldUpgradeLocalhostAndIPAddress::No, upgradePort);
        }
    }

    // FIXME: We might want to align the checks done here with the ones done in CachedResourceLoader::requestResource, content extensions blocking in particular.

    Ref requestOrigin = SecurityOrigin::create(request.url());
    Ref preRedirectOrigin = SecurityOrigin::create(preRedirectURL);

    // https://datatracker.ietf.org/doc/html/draft-ietf-httpbis-rfc6265bis#section-5.2
    // Any cross-site redirect makes a request not same-site.
    if (!requestOrigin->isSameSiteAs(preRedirectOrigin))
        request.setIsSameSite(false);

    if (frame) {
        RefPtr frameDocument = frame->document();
        if (!frameDocument || !frameDocument->quirks().shouldDisableFetchMetadata()) {
            // In the case of a protocol downgrade we strip all FetchMetadata headers.
            // Otherwise we add or update FetchMetadata.
            if (!requestOrigin->isPotentiallyTrustworthy()) {
                request.removeHTTPHeaderField(HTTPHeaderName::SecFetchDest);
                request.removeHTTPHeaderField(HTTPHeaderName::SecFetchMode);
                request.removeHTTPHeaderField(HTTPHeaderName::SecFetchSite);
            } else
                updateRequestFetchMetadataHeaders(request, options, site);
        }
    }

    return canRequestAfterRedirection(type, request.url(), options, preRedirectURL, request.targetAddressSpace());
}

bool CachedResourceLoader::canRequestInContentDispositionAttachmentSandbox(CachedResource::Type type, const URL& url) const
{
    RefPtr<Document> document;

    // FIXME: Do we want to expand this to all resource types that the mixed content checker would consider active content?
    switch (type) {
    case CachedResource::Type::MainResource: {
        RefPtr frame = this->frame();
        if (!frame)
            return true;

        RefPtr parentFrame = frame->tree().parent();
        if (!parentFrame)
            parentFrame = protect(frame->loader().client())->provisionalParentFrame();
        if (!parentFrame)
            return true;

        if (RefPtr localParentFrame = dynamicDowncast<LocalFrame>(*parentFrame)) {
            document = localParentFrame->document();
            break;
        }

        if (!is<RemoteFrame>(*parentFrame))
            return true;
        auto securityPolicy = parentFrame->frameDocumentSecurityPolicy();
        return !securityPolicy || !securityPolicy->isContentDispositionAttachmentSandboxed;
    }
    case CachedResource::Type::CSSStyleSheet:
        document = m_document.get();
        break;
    default:
        return true;
    }

    ASSERT(document);
    if (!document)
        return true;

    if (!document->shouldEnforceContentDispositionAttachmentSandbox() || protect(document->securityOrigin())->canRequest(url, OriginAccessPatternsForWebProcess::singleton()))
        return true;

    auto message = makeString("Unsafe attempt to load URL "_s, url.stringCenterEllipsizedToLength(), " from document with Content-Disposition: attachment at URL "_s, document->url().stringCenterEllipsizedToLength(), '.');
    document->addConsoleMessage(MessageSource::Security, MessageLevel::Error, message);
    return false;
}

bool CachedResourceLoader::shouldContinueAfterNotifyingLoadedFromMemoryCache(const CachedResourceRequest& request, CachedResource& resource, ResourceError& error)
{
    if (!frame() || resource.status() != CachedResource::Cached)
        return true;

    URL url = resource.url();
    if (auto& fragmentIdentifier = request.fragmentIdentifier(); !fragmentIdentifier.isNull())
        url.setFragmentIdentifier(fragmentIdentifier);

    ResourceRequest newRequest = ResourceRequest(WTF::move(url));
    newRequest.setRequester(request.resourceRequest().requester());
    newRequest.setInitiatorIdentifier(request.resourceRequest().initiatorIdentifier());
    if (auto inspectorInitiatorNodeIdentifier = request.resourceRequest().inspectorInitiatorNodeIdentifier())
        newRequest.setInspectorInitiatorNodeIdentifier(*inspectorInitiatorNodeIdentifier);
    if (request.resourceRequest().hiddenFromInspector())
        newRequest.setHiddenFromInspector(true);
    protect(frame()->loader())->loadedResourceFromMemoryCache(resource, newRequest, error);

    // FIXME <http://webkit.org/b/113251>: If the delegate modifies the request's
    // URL, it is no longer appropriate to use this CachedResource.
    return !newRequest.isNull();
}

void CachedResourceLoader::notifyInspectorOfFragmentIdentifier(CachedResource& resource, const String& fragmentIdentifier)
{
    if (!InspectorInstrumentation::hasFrontends()) [[likely]]
        return;
    if (!resource.shouldSendResourceLoadCallbacks())
        return;

    URL url = resource.url();
    url.setFragmentIdentifier(fragmentIdentifier);

    if (resource.status() == CachedResource::Cached) {
        RefPtr frame = this->frame();
        RefPtr documentLoader = m_documentLoader;
        if (frame && documentLoader && documentLoader->haveToldClientAboutLoad(resource.url().string()))
            InspectorInstrumentation::didLoadResourceFromMemoryCache(*frame, documentLoader.get(), &resource, url);
        return;
    }

    if (!resource.isLoading() || !resource.loader())
        return;

    resource.whenLoaded([weakThis = WeakPtr { *this }, protectedResource = Ref { resource }, url = WTF::move(url)] {
        RefPtr protectedThis = weakThis;
        if (!protectedThis || protectedResource->errorOccurred() || protectedResource->loadFailedOrCanceled() || protectedResource->response().isNull())
            return;

        RefPtr frame = protectedThis->frame();
        RefPtr documentLoader = protectedThis->m_documentLoader;
        if (!frame || !documentLoader || frame->loader().documentLoader() != documentLoader)
            return;

        InspectorInstrumentation::didLoadResourceFromMemoryCache(*frame, documentLoader.get(), protectedResource.ptr(), url);
    });
}

static bool isCompatibleWithCrossOriginIsolation(const Document* document, const ResourceLoaderOptions& options)
{
    if (!document)
        return options.crossOriginEmbedderPolicy && isCompatibleWithCrossOriginIsolation(options.crossOriginEmbedderPolicy->value);
    auto embedderPolicyValue = options.crossOriginEmbedderPolicy.value_or(document->crossOriginEmbedderPolicy()).value;
    return isCompatibleWithCrossOriginIsolation(embedderPolicyValue, document->documentIsolationPolicy().value);
}

bool CachedResourceLoader::shouldUpdateCachedResourceWithCurrentRequest(const CachedResource& resource, const CachedResourceRequest& request)
{
    // Responses the memory cache doesn't keep, redirects and any not received yet, were only checked against the policies of the context that started the load.
    if (request.options().mode == FetchOptions::Mode::NoCors && (resource.response().isNull() || resource.hasRedirections())
        && resource.clientIsCompatibleWithCrossOriginIsolation() != isCompatibleWithCrossOriginIsolation(protect(document()).get(), request.options()))
        return true;

    // WebKit is not supporting CORS for fonts (https://bugs.webkit.org/show_bug.cgi?id=86817), no need to update the resource before reusing it.
    if (resource.type() == CachedResource::Type::FontResource)
        return false;

    if (resource.type() == CachedResource::Type::SVGFontResource)
        return false;

#if ENABLE(XSLT)
    // Load is same-origin, we do not check for CORS.
    if (resource.type() == CachedResource::Type::XSLStyleSheet)
        return false;
#endif

    // FIXME: We should enable resource reuse for these resource types
    switch (resource.type()) {
    case CachedResource::Type::SVGDocumentResource:
        return false;
    case CachedResource::Type::MainResource:
        return false;
    case CachedResource::Type::LinkPrefetch:
        return false;
    default:
        break;
    }

    if (resource.options().cachingPolicy == CachingPolicy::AllowCachingMainResourcePrefetch)
        return false;

    if (resource.options().mode != request.options().mode || !serializedOriginsMatch(protect(request.origin()), protect(resource.origin())))
        return true;

    if (resource.options().redirect != request.options().redirect && resource.hasRedirections())
        return true;

    return false;
}

NODELETE static inline bool isResourceSuitableForDirectReuse(const CachedResource& resource)
{
    // FIXME: For being loaded requests, the response tainting may not be correctly computed if the fetch mode is not the same.
    // Even if the fetch mode is the same, we are not sure that the resource can be reused (Vary: Origin header for instance).
    // We should find a way to improve this.
    if (resource.status() != CachedResource::Cached)
        return false;

    // If the cached resource has not followed redirections, it is incomplete and we should not use it.
    // Let's make sure the memory cache has no such resource.
    ASSERT(resource.response().type() != ResourceResponse::Type::Opaqueredirect);

    // The memory cache only keeps a load's final response, so the checks of its redirect responses can't be done again for this request.
    if (resource.hasRedirections())
        return false;

    // FIXME: Implement reuse of cached raw resources.
    if ((resource.type() == CachedResource::Type::RawResource || resource.type() == CachedResource::Type::MediaResource) && resource.options().cachingPolicy != CachingPolicy::AllowCachingMainResourcePrefetch)
        return false;

    if (resource.type() == CachedResource::Type::Beacon || resource.type() == CachedResource::Type::Ping)
        return false;

    return true;
}

NODELETE static bool requiresCORP(const Document& document)
{
    auto& embedderPolicy = document.crossOriginEmbedderPolicy();
    auto& documentIsolationPolicy = document.documentIsolationPolicy();
    return isCompatibleWithCrossOriginIsolation(embedderPolicy.value, documentIsolationPolicy.value) || isCompatibleWithCrossOriginIsolation(embedderPolicy.reportOnlyValue, documentIsolationPolicy.reportOnlyValue);
}

Ref<CachedResource> CachedResourceLoader::updateCachedResourceWithCurrentRequest(const CachedResource& resource, CachedResourceRequest&& request, PAL::SessionID sessionID, const CookieJar& cookieJar, const Settings& settings)
{
    if (!isResourceSuitableForDirectReuse(resource)) {
        request.setCachingPolicy(CachingPolicy::DisallowCaching);
        return loadResource(resource.type(), sessionID, WTF::move(request), cookieJar, settings, MayAddToMemoryCache::Yes);
    }

    // TODO: we're using the caching policy as a flag to signal that this is a prefetch match. We'd be better off with an explicit prefetch match flag.
    if (resource.options().cachingPolicy == CachingPolicy::AllowCachingMainResourcePrefetch)
        request.setCachingPolicy(CachingPolicy::AllowCachingMainResourcePrefetch);
    Ref resourceHandle = createResource(resource.type(), WTF::move(request), sessionID, &cookieJar, settings, protect(document()).get());
    resourceHandle->loadFrom(resource);
    return resourceHandle;
}

void CachedResourceLoader::prepareFetch(CachedResource::Type type, CachedResourceRequest& request)
{
    // Implementing step 1.1 to 1.6 of https://fetch.spec.whatwg.org/#concept-fetch.
    if (RefPtr document = this->document()) {
        if (!request.origin())
            request.setOrigin(document->securityOrigin());
        request.setClientIdentifierIfNeeded(document->identifier());
        if (auto* activeServiceWorker = document->activeServiceWorker())
            request.setSelectedServiceWorkerRegistrationIdentifierIfNeeded(activeServiceWorker->registrationIdentifier());
    }

    request.setAcceptHeaderIfNone(type);

    // Accept-Language value is handled in underlying port-specific code.
    // FIXME: Decide whether to support client hints
}

// https://fetch.spec.whatwg.org/#main-fetch, step 12.
static ResourceResponse::Tainting responseTainting(const CachedResourceRequest& request, const SecurityOrigin& origin)
{
    auto& url = request.resourceRequest().url();
    if (origin.canRequest(url, OriginAccessPatternsForWebProcess::singleton()) || url.protocolIsData() || request.options().mode == FetchOptions::Mode::Navigate)
        return ResourceResponse::Tainting::Basic;
    return request.options().mode == FetchOptions::Mode::Cors ? ResourceResponse::Tainting::Cors : ResourceResponse::Tainting::Opaque;
}

static bool shouldReuseExistingFetchMetadata(const LocalFrame& frame, const ResourceRequest& request, CachedResource::Type type, FetchOptions::Mode mode)
{
    if (mode != FetchOptions::Mode::Navigate || type != CachedResource::Type::MainResource)
        return false;

    RefPtr loader = frame.loader().activeDocumentLoader();
    if (loader && loader->triggeringAction().type() != NavigationType::FormResubmitted)
        return false;

    if (!request.hasHTTPHeaderField(HTTPHeaderName::SecFetchSite))
        return false;

    ASSERT(request.hasHTTPHeaderField(HTTPHeaderName::SecFetchDest));
    ASSERT(request.hasHTTPHeaderField(HTTPHeaderName::SecFetchMode));

    return true;
}

static bool shouldUpdateFetchMetadata(const LocalFrame& frame, const ResourceRequest& request, CachedResource::Type type, FetchOptions::Mode mode)
{
    return frame.document()
        && !protect(frame.document())->quirks().shouldDisableFetchMetadata()
        && !shouldReuseExistingFetchMetadata(frame, request, type, mode);
}

// https://fetch.spec.whatwg.org/#cross-origin-embedder-policy-allows-credentials
// https://wicg.github.io/document-isolation-policy/#document-isolation-policy-allows-credentials
static bool crossOriginEmbedderPolicyAllowsCredentials(const Document& document, const CachedResourceRequest& request)
{
    if (request.options().mode != FetchOptions::Mode::NoCors)
        return true;
    auto embedderPolicyValue = request.options().crossOriginEmbedderPolicy.value_or(document.crossOriginEmbedderPolicy()).value;
    if (!isCredentialless(embedderPolicyValue, document.documentIsolationPolicy().value))
        return true;
    return request.origin() && protect(request.origin())->canRequest(request.resourceRequest().url(), OriginAccessPatternsForWebProcess::singleton());
}

void CachedResourceLoader::prepareHTTPNetworkOrCacheFetch(FrameLoader& frameLoader, CachedResource::Type type, CachedResourceRequest& request)
{
    // https://fetch.spec.whatwg.org/#http-network-or-cache-fetch
    //
    // This implements the parts of step 8 that happen before the request is handed to the network layer. Comments that
    // begin with a step number quote the spec; "[...]" marks text left out.

    // 8.1. If request's traversable for user prompts is "no-traversable" and request's redirect mode is "error", then
    //      set httpFetchParams to fetchParams and httpRequest to request.
    // 8.2. Otherwise: [...] Set httpRequest to a clone of request.
    //
    // `request` is used as httpRequest.

    // 8.3. Let includeCredentials be true if one of
    //       - request's credentials mode is "include"
    //       - request's credentials mode is "same-origin" and request's response tainting is "basic"
    //      is true; otherwise false.
    // 8.4. If Cross-Origin-Embedder-Policy allows credentials with request returns false, then set includeCredentials
    //      to false.
    //
    // includeCredentials only ever restricts the stored credentials policy the caller chose.
    RefPtr origin = request.origin();
    auto tainting = origin ? responseTainting(request, *origin) : ResourceResponse::Tainting::Basic;
    if (origin && request.options().storedCredentialsPolicy == StoredCredentialsPolicy::Use) {
        if (storedCredentialsPolicyForCredentialsMode(request.options().credentials, tainting) == StoredCredentialsPolicy::DoNotUse) {
            auto options = request.options();
            options.storedCredentialsPolicy = StoredCredentialsPolicy::DoNotUse;
            request.setOptions(options);
            request.resourceRequest().setAllowCookies(false);
        }
    }

    // The network process decides step 8.4 again for each redirect. Deciding here too keeps the memory cache from using
    // a response to a request with credentials.
    if (RefPtr document = this->document(); document && !crossOriginEmbedderPolicyAllowsCredentials(*document, request))
        request.resourceRequest().setAllowCookies(false);

    // 8.5. Let contentLength be httpRequest's body's length, if httpRequest's body is non-null; otherwise null.
    // [...]
    // 8.9. If contentLengthHeaderValue is non-null, then append (`Content-Length`, contentLengthHeaderValue) to
    //      httpRequest's header list.
    //
    // The network layer adds `Content-Length`.

    // 8.10. If contentLength is non-null and httpRequest's keepalive is true, then: [...]
    //
    // KeepaliveRequestTracker enforces the keepalive limit.

    // 8.11. If httpRequest's referrer is a URL, then: [...] Append (`Referer`, referrerValue) to httpRequest's header
    //       list.
    // 8.12. Append a request `Origin` header for httpRequest.
    //
    // From https://fetch.spec.whatwg.org/#append-a-request-origin-header:
    //
    // 3. If request's response tainting is "cors" or request's mode is either "websocket" or "webtransport", then
    //    append (`Origin`, serializedOrigin) to request's header list.
    if (origin && tainting == ResourceResponse::Tainting::Cors && request.resourceRequest().httpOrigin().isEmpty())
        request.resourceRequest().setHTTPOrigin(origin->toString());

    // FIXME: We should reconcile handling of MainResource with other resources.
    if (type != CachedResource::Type::MainResource && request.options().cachingPolicy != CachingPolicy::AllowCachingMainResourcePrefetch)
        request.updateReferrerAndOriginHeaders(frameLoader);

    // 8.13. Append the Fetch metadata headers for httpRequest.
    //
    // FetchMetadata depends on PSL to determine same-site relationships and without this
    // ability it is best to not set any FetchMetadata headers as sites generally expect
    // all of them or none.
    Ref frame = frameLoader.frame();
    if (shouldUpdateFetchMetadata(frame, request.resourceRequest(), type, request.options().mode)) {
        auto site = computeFetchMetadataSite(request.resourceRequest(), type, request.options().mode, frame, frame->isMainFrame() && m_documentLoader && m_documentLoader->isRequestFromClientOrUserInput(), protect(m_documentLoader));
        updateRequestFetchMetadataHeaders(request.resourceRequest(), request.options(), site);
    }

    // 8.14. If httpRequest's initiator is "prefetch", then set a structured field value given (`Sec-Purpose`, the
    //       token prefetch) in httpRequest's header list.
    //
    // CachedResource sets `Sec-Purpose` for link prefetches.

    // 8.15. If httpRequest's header list does not contain `User-Agent`, then user agents should: [...] Append
    //       (`User-Agent`, userAgent) to httpRequest's header list.
    request.updateUserAgentHeader(frameLoader);

    // 8.16. If httpRequest's cache mode is "default" and httpRequest's header list contains `If-Modified-Since`,
    //       `If-None-Match`, `If-Unmodified-Since`, `If-Match`, or `If-Range`, then set httpRequest's cache mode to
    //       "no-store".
    // 8.17. If httpRequest's cache mode is "no-cache", httpRequest's prevent no-cache cache-control header modification
    //       flag is unset, and httpRequest's header list does not contain `Cache-Control`, then append
    //       (`Cache-Control`, `max-age=0`) to httpRequest's header list.
    // 8.18. If httpRequest's cache mode is "no-store" or "reload", then: [...] append (`Pragma`, `no-cache`) [...]
    //       append (`Cache-Control`, `no-cache`) to httpRequest's header list.
    if (frame->loader().loadType() == FrameLoadType::ReloadFromOrigin)
        request.updateCacheModeIfNeeded(cachePolicy(type, request.resourceRequest().url()));
    request.updateAccordingCacheMode();

    // 8.19. If httpRequest's header list contains `Range`, then append (`Accept-Encoding`, `identity`) to httpRequest's
    //       header list.
    request.updateAcceptEncodingHeader();

    // 8.20. Modify httpRequest's header list per HTTP. [...]
    // 8.21. If includeCredentials is true, then: [...] Append a request `Cookie` header for httpRequest. [...]
    // 8.22. If there's a proxy-authentication entry, use it as appropriate.
    // 8.23. Run the WebDriver BiDi before request sent steps with request.
    // 8.24. Set httpCache to the result of determining the HTTP cache partition, given httpRequest.
    // [...]
    //
    // The network layer does these, using the stored credentials policy and allowCookies set for step 8.3.
}

NODELETE static FetchOptions::Destination destinationForType(CachedResource::Type type, LocalFrame& frame)
{
    switch (type) {
    case CachedResource::Type::MainResource:
        return frame.isMainFrame() ? FetchOptions::Destination::Document : FetchOptions::Destination::Iframe;
    case CachedResource::Type::SVGDocumentResource:
        return FetchOptions::Destination::Document;
    case CachedResource::Type::ImageResource:
    case CachedResource::Type::Icon:
        return FetchOptions::Destination::Image;
    case CachedResource::Type::CSSStyleSheet:
        return FetchOptions::Destination::Style;
    case CachedResource::Type::JSON:
        return FetchOptions::Destination::Json;
    case CachedResource::Type::Text:
        return FetchOptions::Destination::Text;
    case CachedResource::Type::Script:
        return FetchOptions::Destination::Script;
    case CachedResource::Type::FontResource:
    case CachedResource::Type::SVGFontResource:
        return FetchOptions::Destination::Font;
#if ENABLE(XSLT)
    case CachedResource::Type::XSLStyleSheet:
        return FetchOptions::Destination::Xslt;
#endif
#if ENABLE(VIDEO)
    case CachedResource::Type::TextTrackResource:
        return FetchOptions::Destination::Track;
#endif
#if ENABLE(APPLICATION_MANIFEST)
    case CachedResource::Type::ApplicationManifest:
        return FetchOptions::Destination::Manifest;
#endif
    case CachedResource::Type::Beacon:
    case CachedResource::Type::Ping:
    case CachedResource::Type::LinkPrefetch:
    case CachedResource::Type::RawResource:
    case CachedResource::Type::MediaResource:
#if ENABLE(MODEL_ELEMENT)
    case CachedResource::Type::EnvironmentMapResource:
    case CachedResource::Type::ModelResource:
#endif
        // The caller is responsible for setting the appropriate destination.
        return FetchOptions::Destination::EmptyString;
    }
    ASSERT_NOT_REACHED();
    return FetchOptions::Destination::EmptyString;
}

NODELETE static bool computeMayAddToMemoryCache(const CachedResourceRequest& newRequest, const CachedResource* existingResource)
{
    return !existingResource || !existingResource->isPreloaded() || newRequest.options().serviceWorkersMode != ServiceWorkersMode::None || existingResource->options().serviceWorkersMode == ServiceWorkersMode::None;
}

#if ENABLE(CONTENT_EXTENSIONS)
static Vector<String> blockingContentRuleListIdentifiers(const ContentRuleListResults& results)
{
    Vector<String> identifiers;
    for (auto& pair : borrow(results.results)) {
        if (pair.second.blockedLoad)
            identifiers.append(pair.first);
    }
    return identifiers;
}
#endif

ResourceErrorOr<Ref<CachedResource>> CachedResourceLoader::requestResource(CachedResource::Type type, CachedResourceRequest&& request, ForPreload forPreload, ImageLoading imageLoading)
{
    URL url = request.resourceRequest().url();
    RefPtr framePtr = this->frame();
    if (!framePtr) {
        CACHEDRESOURCELOADER_RELEASE_LOG("requestResource: failed because no frame");
        return makeUnexpected(ResourceError { errorDomainWebKitInternal, 0, url, "Invalid loader state"_s });
    }
    Ref frame = framePtr.releaseNonNull();

    RefPtr pagePtr = frame->page();
    if (!pagePtr) {
        CACHEDRESOURCELOADER_RELEASE_LOG("requestResource: failed because no page");
        return makeUnexpected(ResourceError { errorDomainWebKitInternal, 0, url, "Invalid loader state"_s });
    }
    Ref page = pagePtr.releaseNonNull();

    if (!url.isValid()) {
        CACHEDRESOURCELOADER_RELEASE_LOG_WITH_FRAME("requestResource: URL is invalid", frame.get());
        return makeUnexpected(ResourceError { errorDomainWebKitInternal, 0, url, "URL is invalid"_s });
    }

    LOG(ResourceLoading, "CachedResourceLoader::requestResource '%.255s', charset '%s', priority=%d, forPreload=%u", url.stringCenterEllipsizedToLength(), request.charset(), request.internalPriority() ? static_cast<int>(request.internalPriority().value()) : -1, forPreload == ForPreload::Yes);

    request.setDestinationIfNotSet(destinationForType(type, frame));

    // The loader checks integrity metadata against the fully read body (step 23 of https://fetch.spec.whatwg.org/#main-fetch).
    if (!request.options().integrity.isEmpty() && request.options().dataBufferingPolicy == DataBufferingPolicy::DoNotBufferData) {
        auto options = request.options();
        options.dataBufferingPolicy = DataBufferingPolicy::BufferData;
        request.setOptions(options);
    }

    // Entry point to https://fetch.spec.whatwg.org/#main-fetch.
    std::unique_ptr<ResourceRequest> originalRequest;
    if (CachedResource::shouldUsePingLoad(type) || request.options().destination == FetchOptions::Destination::EmptyString) {
        originalRequest = makeUnique<ResourceRequest>(request.resourceRequest());
        originalRequest->clearHTTPReferrer();
        originalRequest->clearHTTPOrigin();
    }

    prepareFetch(type, request);

    if (request.options().destination == FetchOptions::Destination::Document || request.options().destination == FetchOptions::Destination::Iframe) {
        // FIXME: Identify HSTS cases and avoid adding the header. <https://bugs.webkit.org/show_bug.cgi?id=157885>
        if (!url.protocolIs("https"_s))
            request.resourceRequest().setHTTPHeaderField(HTTPHeaderName::UpgradeInsecureRequests, "1"_s);
    }

    bool isRequestUpgradable { false };
    RefPtr document = m_document;
    if (document) {
        isRequestUpgradable = MixedContentChecker::shouldUpgradeInsecureContent(frame, isUpgradableTypeFromResourceType(type), url, request.options().destination, request.options().initiator, request.resourceRequest().targetAddressSpace());
        request.upgradeInsecureRequestIfNeeded(*document, isRequestUpgradable ? ContentSecurityPolicy::AlwaysUpgradeRequest::Yes : ContentSecurityPolicy::AlwaysUpgradeRequest::No);
        url = request.resourceRequest().url();
    }

    URL committedDocumentURL { frame->document() ? protect(frame->document())->url() : URL { } };
    if (RefPtr documentLoader = m_documentLoader) {
        if (shouldPerformHTTPSUpgrade(committedDocumentURL, request.resourceRequest().url(), frame, type, page->settings().httpsByDefault(), documentLoader->advancedPrivacyProtections(), documentLoader->httpsByDefaultMode())) {
            auto portsForUpgradingInsecureScheme = page->portsForUpgradingInsecureSchemeForTesting();
            auto upgradePort = (portsForUpgradingInsecureScheme && request.resourceRequest().url().port() == portsForUpgradingInsecureScheme->first) ? std::optional { portsForUpgradingInsecureScheme->second } : std::nullopt;
            request.resourceRequest().upgradeInsecureRequestIfNeeded(ShouldUpgradeLocalhostAndIPAddress::No, upgradePort);
            url = request.resourceRequest().url();
        }
    }

    // We are passing url as well as request, as request url may contain a fragment identifier.
    if (!canRequest(type, url, request.options(), forPreload, isRequestUpgradable ? MixedContentChecker::IsUpgradable::Yes : MixedContentChecker::IsUpgradable::No, request.isLinkPreload(), request.resourceRequest().targetAddressSpace())) {
        CACHEDRESOURCELOADER_RELEASE_LOG_WITH_FRAME("requestResource: Not allowed to request resource", frame.get());
        return makeUnexpected(ResourceError { errorDomainWebKitInternal, 0, url, "Not allowed to request resource"_s, ResourceError::Type::AccessControl });
    }

    if (!ResourceLoader::isPortAllowed(url)) {
        if (forPreload == ForPreload::No)
            FrameLoader::reportBlockedLoadFailed(frame, url);
        CACHEDRESOURCELOADER_RELEASE_LOG_WITH_FRAME("CachedResourceLoader::requestResource URL has a blocked port", frame.get());
        return makeUnexpected(frame->loader().blockedError(request.resourceRequest()));
    }

    if (isIPAddressDisallowed(url)) {
        FrameLoader::reportBlockedLoadFailed(frame, url);
        CACHEDRESOURCELOADER_RELEASE_LOG_WITH_FRAME("CachedResourceLoader::requestResource URL has a disallowed address", frame.get());
        return makeUnexpected(frame->loader().blockedError(request.resourceRequest()));
    }

    request.updateReferrerPolicy(document ? document->referrerPolicy() : ReferrerPolicy::Default);

    if (InspectorInstrumentation::willIntercept(frame.ptr(), request.resourceRequest()))
        request.setCachingPolicy(CachingPolicy::DisallowCaching);

    if (RefPtr documentLoader = m_documentLoader) {
        bool madeHTTPS { request.resourceRequest().wasSchemeOptimisticallyUpgraded() };
#if ENABLE(CONTENT_EXTENSIONS)
        const auto& resourceRequest = request.resourceRequest();
        RefPtr userContentProvider = frame->userContentProvider();
        if (request.options().shouldEnableContentExtensionsCheck == ShouldEnableContentExtensionsCheck::Yes && userContentProvider) {
            RegistrableDomain originalDomain { resourceRequest.url() };
            const URL& redirectFromURL = (documentLoader->isContinuingLoadAfterNavigationPolicyDecision() && documentLoader->originalRequest().url() != resourceRequest.url()) ? documentLoader->originalRequest().url() : URL { };
            auto resourceType = ContentExtensions::toResourceType(type, request.resourceRequest().requester(), frame->isMainFrame());

            // CachedResourceRequest splits the fragment off the request URL, but content rule lists match against it.
            URL urlToMatch = resourceRequest.url();
            if (request.hasFragmentIdentifier())
                urlToMatch.setFragmentIdentifier(request.fragmentIdentifier());

            auto results = userContentProvider->processContentRuleListsForLoad(page, urlToMatch, resourceType, *documentLoader, redirectFromURL);
            madeHTTPS = results.summary.madeHTTPS;
            bool shouldBlock = results.shouldBlock();
            Vector<String> blockingIdentifiers = shouldBlock ? blockingContentRuleListIdentifiers(results) : Vector<String> { };
            std::optional<String> consoleMessage;
            if (shouldBlock && document)
                consoleMessage = ContentExtensions::customTrackerBlockingMessageForConsole(results, resourceRequest.url());
            request.applyResults(WTF::move(results), page.ptr());
            if (shouldBlock) {
                CACHEDRESOURCELOADER_RELEASE_LOG_WITH_FRAME("requestResource: Resource blocked by content blocker", frame.get());
                page->chrome().client().contentRuleListDidBlockLoad({ frame->frameID(), resourceRequest.url(), resourceRequest.httpMethod(), resourceType, WTF::move(blockingIdentifiers) });
                if (type == CachedResource::Type::MainResource) {
                    auto resource = createResource(type, WTF::move(request), page->sessionID(), protect(page->cookieJar()).ptr(), page->settings(), document.get());
                    resource->error(CachedResource::Status::LoadError);
                    resource->setResourceError(ResourceError(ContentExtensions::WebKitContentBlockerDomain, 0, resourceRequest.url(), WEB_UI_STRING("The URL was blocked by a content blocker", "WebKitErrorBlockedByContentBlocker description")));
                    return WTF::move(resource);
                }
                if (document && consoleMessage)
                    document->addConsoleMessage(MessageSource::ContentBlocker, MessageLevel::Info, WTF::move(*consoleMessage));
                return makeUnexpected(ResourceError { errorDomainWebKitInternal, 0, url, "Resource blocked by content blocker"_s, ResourceError::Type::AccessControl });
            }
            if (type == CachedResource::Type::MainResource && RegistrableDomain { resourceRequest.url() } != originalDomain) {
                FrameLoadRequest frameLoadRequest(frame, ResourceRequest(URL { resourceRequest.url() }));
                frameLoadRequest.setIsContentRuleListRedirect(true);
                frame->loader().load(WTF::move(frameLoadRequest));
                return makeUnexpected(ResourceError { errorDomainWebKitInternal, 0, url, "Loading in a new process"_s, ResourceError::Type::Cancellation });
            }
        }
#endif
        // FIXME: Propagate a better error code
        bool isHTTPSOnlyActive = (m_documentLoader->httpsByDefaultMode() == HTTPSByDefaultMode::UpgradeWithUserMediatedFallback || m_documentLoader->httpsByDefaultMode() == HTTPSByDefaultMode::UpgradeAndNoFallback)
            && !m_documentLoader->advancedPrivacyProtections().contains(AdvancedPrivacyProtections::HTTPSOnlyExplicitlyBypassedForDomain)
            && !frame->loader().isHTTPFallbackInProgressOrUpgradeDisabled()
            && !(committedDocumentURL.protocolIs("http"_s) && request.resourceRequest().isSameSite());
        if (!madeHTTPS && !LegacySchemeRegistry::shouldTreatURLSchemeAsSecure(request.resourceRequest().url().protocol()) && type == CachedResource::Type::MainResource && isHTTPSOnlyActive)
            return makeUnexpected(platformStrategies()->loaderStrategy()->httpNavigationWithHTTPSOnlyError(request.resourceRequest()));

        if (madeHTTPS
            && type == CachedResource::Type::MainResource
            && m_documentLoader->isLoadingMainResource()) {
            // This is to make sure the correct 'new' URL shows in the location bar.
            protect(m_documentLoader->frameLoader()->client())->dispatchDidChangeProvisionalURL();
        }
        url = request.resourceRequest().url(); // The content extension could have changed it from http to https.
        url = MemoryCache::removeFragmentIdentifierIfNeeded(url); // Might need to remove fragment identifier again.

        if (!m_documentLoader->customHeaderFields().isEmpty()) {
            bool sameOriginRequest = false;
            Ref requestedOrigin = SecurityOrigin::create(url);
            if (type == CachedResource::Type::MainResource) {
                if (frame->isMainFrame())
                    sameOriginRequest = true;
                else if (RefPtr topDocument = page->localTopDocument())
                    sameOriginRequest = protect(topDocument->securityOrigin())->isSameSchemeHostPort(requestedOrigin.get());
            } else if (document) {
                sameOriginRequest = protect(document->topOrigin())->isSameSchemeHostPort(requestedOrigin.get())
                    && protect(document->securityOrigin())->isSameSchemeHostPort(requestedOrigin.get());
            }
            for (auto& fields : m_documentLoader->customHeaderFields()) {
                if (sameOriginRequest || fields.thirdPartyDomainsMatch(url)) {
                    for (auto& field : borrow(fields.fields))
                        request.resourceRequest().setHTTPHeaderField(field.name(), field.value());
                }
            }
        }
    }

    ResourceLoadTiming loadTiming;
    loadTiming.markStartTime();
    InitiatorContext initiatorContext = request.options().initiatorContext;

    if (request.resourceRequest().url().protocolIsInHTTPFamily())
        prepareHTTPNetworkOrCacheFetch(frame->loader(), type, request);
    request.disableCachingIfNeeded();

    Ref memoryCache = MemoryCache::singleton();
    if (request.allowsCaching() && memoryCache->disabled()) {
        m_documentResources.remove(url.string());
        m_documentResourceFragmentIdentifiers.remove(url.string());
    }

    // See if we can use an existing resource from the cache.
    RefPtr<CachedResource> resource;
    CheckedPtr<ContentSecurityPolicy> contentSecurityPolicy;
    if (document) {
        request.resourceRequest().setShouldBlockThirdPartyStorage(document->shouldBlockThirdPartyStorage());
        request.resourceRequest().setFirstPartyForCookies(document->firstPartyForCookies());
        contentSecurityPolicy = document->contentSecurityPolicy();
    }

    if (request.allowsCaching())
        resource = memoryCache->resourceForRequest(request.resourceRequest(), page->sessionID());

    if (resource && request.isLinkPreload() && !resource->isLinkPreload())
        resource->setLinkPreload();

    Ref cookieJar = page->cookieJar();

    FrameLoader::addSameSiteInfoToRequestIfNeeded(request.resourceRequest(), document.get());

    bool ignoreForRequestCount = request.ignoreForRequestCount();
    String fragmentIdentifier = request.fragmentIdentifier();
    bool hiddenFromInspector = request.resourceRequest().hiddenFromInspector();
    auto mayAddToMemoryCache = computeMayAddToMemoryCache(request, resource.get()) ? MayAddToMemoryCache::Yes : MayAddToMemoryCache::No;
    RevalidationPolicy policy = determineRevalidationPolicy(type, request, resource.get(), forPreload, imageLoading);
    switch (policy) {
    case Reload:
        if (mayAddToMemoryCache == MayAddToMemoryCache::Yes)
            memoryCache->remove(*resource);
        [[fallthrough]];
    case Load:
        if (resource && mayAddToMemoryCache == MayAddToMemoryCache::Yes)
            memoryCache->remove(*resource);
        resource = loadResource(type, page->sessionID(), WTF::move(request), cookieJar, page->settings(), mayAddToMemoryCache);
        break;
    case Revalidate:
        resource = revalidateResource(WTF::move(request), *resource);
        break;
    case Use:
        ASSERT(resource);
        if (request.options().mode == FetchOptions::Mode::Navigate && !frame->isMainFrame()) {
            RefPtr parentFrame = frame->parent();
            if (!parentFrame) {
                if (RefPtr frameBeingReplaced = frame->frameBeingReplaced())
                    parentFrame = frameBeingReplaced->parent();
            }

            auto parentSecurityPolicy = parentFrame ? parentFrame->frameDocumentSecurityPolicy() : std::nullopt;
            RefPtr parentOrigin = parentFrame ? parentFrame->frameDocumentSecurityOrigin() : nullptr;
            if (parentSecurityPolicy && parentOrigin) {
                auto coep = parentSecurityPolicy->crossOriginEmbedderPolicy.value;
                if (auto error = validateCrossOriginResourcePolicy(coep, DocumentIsolationPolicyValue::None, *parentOrigin, request.resourceRequest().url(), resource->response(), IPAddressSpace::Public, ForNavigation::Yes, OriginAccessPatternsForWebProcess::singleton()))
                    return makeUnexpected(WTF::move(*error));
            }
        }
        bool shouldUpdate = shouldUpdateCachedResourceWithCurrentRequest(*resource, request);
        // Per the Fetch specification, the "cross-origin resource policy check" should only occur in the HTTP Fetch case (https://fetch.spec.whatwg.org/#concept-http-fetch).
        // However, per https://fetch.spec.whatwg.org/#main-fetch, if the request URL's protocol is "data:", then we should perform a scheme fetch which would end up
        // returning a response WITHOUT performing an HTTP fetch (and thus no CORP check).
        // If the request loads the resource again below, that load does the check.
        if (request.options().mode == FetchOptions::Mode::NoCors && !url.protocolIsData() && (!shouldUpdate || isResourceSuitableForDirectReuse(*resource))) {
            std::optional<ResourceError> error;
            if (document && requiresCORP(*document)) {
                CORPViolationReportContext reportContext { *document, document->url(), request.options().destination, request.resourceRequest().url() };
                // The specification doesn't fetch again for an image the document already uses, or a preload it consumes, with the same mode and origin, so neither reports again.
                bool alreadyReported = !shouldUpdate && m_documentResources.get(resource->url().string()).get() == resource.get()
                    && (resource->type() == CachedResource::Type::ImageResource || (resource->isPreloaded() && resource->preloadResult() == CachedResource::PreloadResult::PreloadNotReferenced));
                // FIXME: Report the violations of a worker's loads to the worker.
                bool shouldReport = initiatorContext == InitiatorContext::Document && !alreadyReported;
                error = performCrossOriginResourcePolicyCheck(document->crossOriginEmbedderPolicy(), document->documentIsolationPolicy(), *protect(request.origin()), request.resourceRequest().url(), resource->response(), document->ipAddressSpace(), ForNavigation::No, OriginAccessPatternsForWebProcess::singleton(), shouldReport ? &reportContext : nullptr);
            } else
                error = performCrossOriginResourcePolicyCheck({ }, { }, *protect(request.origin()), request.resourceRequest().url(), resource->response(), IPAddressSpace::Public, ForNavigation::No, OriginAccessPatternsForWebProcess::singleton(), nullptr);
            if (error)
                return makeUnexpected(WTF::move(*error));
        }
        if (request.options().mode == FetchOptions::Mode::NoCors) {
            if (auto error = validateRangeRequestedFlag(request.resourceRequest(), resource->response()))
                return makeUnexpected(WTF::move(*error));
        }
        if (shouldUpdate) {
            resource = updateCachedResourceWithCurrentRequest(*resource, WTF::move(request), page->sessionID(), cookieJar, page->settings());
            if (resource->status() != CachedResource::Status::Cached)
                policy = Load;
        } else {
            ResourceError error;
            if (!shouldContinueAfterNotifyingLoadedFromMemoryCache(request, *resource, error))
                return makeUnexpected(WTF::move(error));
            loadTiming.markEndTime();

            memoryCache->resourceAccessed(*resource);

            if (document && !resource->isLoading()) {
                Box<NetworkLoadMetrics> metrics;
                RefPtr documentLoader = document->loader();
                // Use the actual network load metrics if this is the first time loading this resource and it was loaded
                // for this document because it may have been speculatively preloaded.
                if (auto metricsFromResource = resource->takeNetworkLoadMetrics(); metricsFromResource && documentLoader && metricsFromResource->redirectStart >= documentLoader->timing().timeOrigin())
                    metrics = WTF::move(metricsFromResource);
                auto resourceTiming = ResourceTiming::fromMemoryCache(url, request.initiatorType(), loadTiming, resource->response(), metrics ? *metrics : NetworkLoadMetrics::emptyMetrics(), *request.origin());
                if (initiatorContext == InitiatorContext::Worker)
                    downcast<CachedRawResource>(resource.get())->finishedTimingForWorkerLoad(WTF::move(resourceTiming));
                else {
                    ASSERT(initiatorContext == InitiatorContext::Document);
                    m_resourceTimingInfo.storeResourceTimingInitiatorInformation(*resource, request.initiatorType(), frame.ptr());
                    m_resourceTimingInfo.addResourceTiming(*resource.get(), *document, WTF::move(resourceTiming));
                }
            }

            if (forPreload == ForPreload::No)
                resource->setLoadPriority(request.internalPriority(), request.priority());
        }
        break;
    }
    ASSERT(resource);
    resource->setOriginalRequest(WTF::move(originalRequest));

    if ((type == CachedResource::Type::Script || type == CachedResource::Type::JSON || type == CachedResource::Type::Text) && contentSecurityPolicy) {
        auto hashes = contentSecurityPolicy->hashesToReport();
        if (!hashes.isEmpty())
            resource->setIsHashReportingNeeded();
    }

    if (RefPtr subresourceLoader = resource->loader(); forPreload == ForPreload::No && subresourceLoader && resource->ignoreForRequestCount()) {
        subresourceLoader->clearRequestCountTracker();
        resource->setIgnoreForRequestCount(false);
        subresourceLoader->resetRequestCountTracker(*this, *resource);
        ignoreForRequestCount = false;
    }

    if ((policy != Use || resource->stillNeedsLoad()) && imageLoading == ImageLoading::Immediate) {
        resource->load(*this);

        // We don't support immediate loads, but we do support immediate failure.
        if (resource->errorOccurred()) {
            if (resource->allowsCaching() && resource->inCache())
                memoryCache->remove(*resource);

            auto resourceError = resource->resourceError();
            // Synchronous cancellations are likely due to access control.
            if (resourceError.isNull() || resourceError.isCancellation())
                return makeUnexpected(ResourceError { String(), 0, url, String(), ResourceError::Type::AccessControl });
            return makeUnexpected(resourceError);
        }
    } else if (policy == Use && !ignoreForRequestCount && resource->isLoading() && resource->loader()) {
        ++m_requestCount;
        resource->whenLoaded([weakThis = WeakPtr { *this }] {
            RefPtr protectedThis = weakThis;
            if (!protectedThis)
                return;
            if (--protectedThis->m_requestCount)
                return;
            if (RefPtr frame = protectedThis->frame())
                frame->loader().checkCompleted();
        });
    }

    if (document && !document->loadEventFinished() && !resource->resourceRequest().url().protocolIsData())
        m_validatedURLs.add(resource->resourceRequest().url());

    ASSERT(resource->url() == url.string());
    bool isNewDocumentResource = m_documentResources.set(resource->url().string(), CachedResourceHandle { *resource }).isNewEntry;
    if (!fragmentIdentifier.isEmpty()) {
        bool isFirstFragmentIdentifier = m_documentResourceFragmentIdentifiers.add(resource->url().string(), fragmentIdentifier).isNewEntry;
        if (isFirstFragmentIdentifier && !isNewDocumentResource && policy == Use && !hiddenFromInspector)
            notifyInspectorOfFragmentIdentifier(*resource, fragmentIdentifier);
    }
    frame->loader().client().didLoadFromRegistrableDomain(RegistrableDomain(resource->resourceRequest().url()));
    return resource.releaseNonNull();
}

void CachedResourceLoader::documentDidFinishLoadEvent()
{
    m_validatedURLs.clear();

    // If m_preloads is not empty here, it's full of link preloads,
    // as speculative preloads were cleared at DCL.
    if (!m_preloads.isEmpty() && !m_unusedPreloadsTimer.isActive())
        m_unusedPreloadsTimer.startOneShot(unusedPreloadTimeout);
}

void CachedResourceLoader::stopUnusedPreloadsTimer()
{
    m_unusedPreloadsTimer.stop();
}

Ref<CachedResource> CachedResourceLoader::revalidateResource(CachedResourceRequest&& request, CachedResource& resource)
{
    ASSERT(resource.inCache());
    Ref memoryCache = MemoryCache::singleton();
    ASSERT(!memoryCache->disabled());
    ASSERT(resource.canUseCacheValidator());
    ASSERT(!resource.resourceToRevalidate());
    ASSERT(resource.allowsCaching());

    RefPtr document = this->document();
    Ref newResource = createResource(WTF::move(request), resource, document.get());
    newResource->setClientIsCompatibleWithCrossOriginIsolation(isCompatibleWithCrossOriginIsolation(document.get(), newResource->options()));

    LOG(ResourceLoading, "Resource %p created to revalidate %p", newResource.ptr(), &resource);
    newResource->setResourceToRevalidate(&resource);

    memoryCache->remove(resource);
    memoryCache->add(newResource);

    m_resourceTimingInfo.storeResourceTimingInitiatorInformation(newResource, newResource->initiatorType(), protect(frame()).get());

    return newResource;
}

Ref<CachedResource> CachedResourceLoader::loadResource(CachedResource::Type type, PAL::SessionID sessionID, CachedResourceRequest&& request, const CookieJar& cookieJar, const Settings& settings, MayAddToMemoryCache mayAddToMemoryCache)
{
    Ref memoryCache = MemoryCache::singleton();
    ASSERT(!request.allowsCaching() || mayAddToMemoryCache == MayAddToMemoryCache::No || !memoryCache->resourceForRequest(request.resourceRequest(), sessionID)
        || request.resourceRequest().cachePolicy() == ResourceRequestCachePolicy::DoNotUseAnyCache || request.resourceRequest().cachePolicy() == ResourceRequestCachePolicy::ReloadIgnoringCacheData || request.resourceRequest().cachePolicy() == ResourceRequestCachePolicy::RefreshAnyCacheData);

    LOG_WITH_STREAM(ResourceLoading, stream << "Loading CachedResource for '"_s << request.resourceRequest().url().stringCenterEllipsizedToLength() << "'."_s);

    RefPtr document = this->document();
    Ref resource = createResource(type, WTF::move(request), sessionID, &cookieJar, settings, document.get());
    resource->setClientIsCompatibleWithCrossOriginIsolation(isCompatibleWithCrossOriginIsolation(document.get(), resource->options()));

    if (resource->allowsCaching() && mayAddToMemoryCache == MayAddToMemoryCache::Yes)
        memoryCache->add(resource);

    m_resourceTimingInfo.storeResourceTimingInitiatorInformation(resource, resource->initiatorType(), protect(frame()).get());

    return resource;
}

NODELETE static inline bool mustReloadFromServiceWorkerOptions(const ResourceLoaderOptions& options, const ResourceLoaderOptions& cachedOptions)
{
    if (cachedOptions.cachingPolicy == CachingPolicy::AllowCachingMainResourcePrefetch)
        return false;

    // FIXME: We should validate/specify this behavior.
    if (options.serviceWorkerRegistrationIdentifier != cachedOptions.serviceWorkerRegistrationIdentifier)
        return true;

    if (options.serviceWorkersMode == cachedOptions.serviceWorkersMode)
        return false;

    return cachedOptions.mode == FetchOptions::Mode::Navigate || cachedOptions.destination == FetchOptions::Destination::Worker || cachedOptions.destination == FetchOptions::Destination::Sharedworker;
}

CachedResourceLoader::RevalidationPolicy CachedResourceLoader::determineRevalidationPolicy(CachedResource::Type type, CachedResourceRequest& cachedResourceRequest, CachedResource* existingResource, ForPreload forPreload, ImageLoading imageLoading) const
{
    auto& request = cachedResourceRequest.resourceRequest();

    if (!existingResource)
        return Load;

    if (type == CachedResource::Type::MainResource && platformStrategies()->loaderStrategy()->hasExistingNetworkLoadToResume()) {
        LOG(ResourceLoading, "CachedResourceLoader::determineRevalidationPolicy reloading because the navigation continues a network load from another process.");
        return Reload;
    }

    if (request.cachePolicy() == ResourceRequestCachePolicy::DoNotUseAnyCache || request.cachePolicy() == ResourceRequestCachePolicy::ReloadIgnoringCacheData)
        return Load;

    if (request.cachePolicy() == ResourceRequestCachePolicy::RefreshAnyCacheData)
        return Reload;

    // A navigation served from a prefetch stays in this process, so a document with a Document-Isolation-Policy can only use a
    // prefetch once its response shows the same policy (see DocumentPrefetcher::canServeNavigations()).
    if (type == CachedResource::Type::MainResource && existingResource->options().cachingPolicy == CachingPolicy::AllowCachingMainResourcePrefetch && existingResource->response().isNull()) {
        if (RefPtr document = frame() ? frame()->document() : nullptr; document && document->documentIsolationPolicy().value != DocumentIsolationPolicyValue::None)
            return Reload;
    }

    if (mustReloadFromServiceWorkerOptions(cachedResourceRequest.options(), existingResource->options())) {
        LOG(ResourceLoading, "CachedResourceLoader::determineRevalidationPolicy reloading because selected service worker may differ");
        return Reload;
    }

    if (existingResource->isPreloaded() && existingResource->errorOccurred()) {
        CACHEDRESOURCELOADER_RELEASE_LOG("determineRevalidationPolicy: reloading because a preload failed");
        return Reload;
    }

    // We already have a preload going for this URL.
    if (forPreload == ForPreload::Yes && existingResource->isPreloaded())
        return Use;

    // If the same URL has been loaded as a different type, we need to reload.
    if (existingResource->type() != type && existingResource->options().cachingPolicy != CachingPolicy::AllowCachingMainResourcePrefetch) {
        LOG(ResourceLoading, "CachedResourceLoader::determineRevalidationPolicy reloading due to type mismatch.");
        return Reload;
    }

    if (!existingResource->varyHeaderValuesMatch(request))
        return Reload;

    // A resource is only checked against the integrity metadata of the request that loaded it, so reusing it
    // for a request with other metadata needs its bytes to match that metadata too.
    if (auto& integrity = cachedResourceRequest.options().integrity; !integrity.isEmpty() && integrity != existingResource->options().integrity) {
        if (existingResource->isLoading() || !matchIntegrityMetadataWithoutReportingHashes(*existingResource, integrity)) {
            LOG(ResourceLoading, "CachedResourceLoader::determineRevalidationPolicy reloading due to integrity metadata mismatch.");
            return Reload;
        }
    }

    RefPtr textDecoder = existingResource->textResourceDecoder();
    if (textDecoder && textDecoder->charsetWouldChangeEncoding(cachedResourceRequest.charset())) {
        if (!existingResource->hasUnknownEncoding())
            return Reload;
        existingResource->setHasUnknownEncoding(false);
        existingResource->setEncoding(cachedResourceRequest.charset());
    }

    // FIXME: We should use the same cache policy for all resource types. The raw resource policy is overly strict
    //        while the normal subresource policy is too loose.
    if (existingResource->isMainOrMediaOrIconOrRawResource() && frame()) {
        bool strictPolicyDisabled = frame()->loader().isStrictRawResourceValidationPolicyDisabledForTesting();
        bool canReuseRawResource = strictPolicyDisabled || downcast<CachedRawResource>(*existingResource).canReuse(request);
        if (!canReuseRawResource)
            return Reload;
    }

    // Conditional requests should have failed canReuse check.
    ASSERT(!request.isConditional());

    // Do not load from cache if images are not enabled. The load for this image will be blocked in CachedImage::load.
    if (imageLoading == ImageLoading::DeferredUntilVisible)
        return Reload;

    // Don't reload resources while pasting or if cache mode allows stale resources.
    if (m_allowStaleResources || cachedResourceRequest.options().cache == FetchOptions::Cache::ForceCache || cachedResourceRequest.options().cache == FetchOptions::Cache::OnlyIfCached)
        return Use;

    ASSERT(cachedResourceRequest.options().cache == FetchOptions::Cache::Default || cachedResourceRequest.options().cache == FetchOptions::Cache::NoCache);

    // Always use preloads.
    if (existingResource->isPreloaded())
        return Use;

    // We can find resources that are being validated from cache only when validation is just successfully completing.
    if (existingResource->validationCompleting())
        return Use;
    ASSERT(!existingResource->validationInProgress());

    if (RefPtr cachedImage = dynamicDowncast<CachedImage>(*existingResource); cachedImage && cachedImage->canSkipRevalidation(*this, cachedResourceRequest))
        return Use;

    auto cachePolicy = this->cachePolicy(type, request.url());

    // Validate the redirect chain.
    bool cachePolicyIsHistoryBuffer = cachePolicy == CachePolicy::HistoryBuffer || existingResource->options().cachingPolicy == CachingPolicy::AllowCachingMainResourcePrefetch;
    if (!existingResource->redirectChainAllowsReuse(cachePolicyIsHistoryBuffer ? ReuseExpiredRedirection : DoNotReuseExpiredRedirection)) {
        LOG(ResourceLoading, "CachedResourceLoader::determineRevalidationPolicy reloading due to not cached or expired redirections.");
        return Reload;
    }

    // CachePolicy::HistoryBuffer uses the cache except if this is a main resource with "cache-control: no-store".
    if (cachePolicyIsHistoryBuffer) {
        // FIXME: Ignoring "cache-control: no-cache" for sub-resources on history navigation but not the main
        // resource is inconsistent. We should probably harmonize this.
        if (!existingResource->response().cacheControlContainsNoStore() || type != CachedResource::Type::MainResource)
            return Use;
    }

    // Don't reuse resources with Cache-control: no-store.
    if (existingResource->response().cacheControlContainsNoStore() && existingResource->options().cachingPolicy != CachingPolicy::AllowCachingMainResourcePrefetch) {
        LOG(ResourceLoading, "CachedResourceLoader::determineRevalidationPolicy reloading due to Cache-control: no-store.");
        return Reload;
    }

    // If credentials were sent with the previous request and won't be
    // with this one, or vice versa, re-fetch the resource.
    //
    // This helps with the case where the server sends back
    // "Access-Control-Allow-Origin: *" all the time, but some of the
    // client's requests are made without CORS and some with.
    if (existingResource->resourceRequest().allowCookies() != request.allowCookies() || existingResource->options().credentials != cachedResourceRequest.options().credentials) {
        LOG(ResourceLoading, "CachedResourceLoader::determineRevalidationPolicy reloading due to difference in credentials settings.");
        return Reload;
    }

    // During the initial load, avoid loading the same resource multiple times for a single document, even if the cache policies would tell us to.
    if (document() && !document()->loadEventFinished() && m_validatedURLs.contains(existingResource->url()))
        return Use;

    // CachePolicy::Reload always reloads
    if (cachePolicy == CachePolicy::Reload) {
        LOG(ResourceLoading, "CachedResourceLoader::determineRevalidationPolicy reloading due to CachePolicyReload.");
        return Reload;
    }
    
    // We'll try to reload the resource if it failed last time.
    if (existingResource->errorOccurred()) {
        LOG(ResourceLoading, "CachedResourceLoader::determineRevalidationPolicye reloading due to resource being in the error state");
        return Reload;
    }

    if (existingResource->isLoading()) {
        // Do not use cached main resources that are still loading because sharing
        // loading CachedResources in this case causes issues with regards to cancellation.
        // If one of the DocumentLoader clients decides to cancel the load, then the load
        // would be cancelled for all other DocumentLoaders as well.
        if (type == CachedResource::Type::MainResource)
            return Reload;
        // For cached subresources that are still loading we ignore the cache policy.
        return Use;
    }

    auto revalidationDecision = existingResource->makeRevalidationDecision(cachePolicy);

    // Check if the cache headers requires us to revalidate (cache expiration for example).
    if (revalidationDecision != CachedResource::RevalidationDecision::No && existingResource->options().cachingPolicy != CachingPolicy::AllowCachingMainResourcePrefetch) {
        // See if the resource has usable ETag or Last-modified headers.
        if (existingResource->canUseCacheValidator()) {
            // Revalidating will mean exposing headers to the service worker, let's reload given the service worker already handled it.
            if (cachedResourceRequest.options().serviceWorkerRegistrationIdentifier)
                return Reload;
            // Do not revalidate responses with the COOP header since they may cause a process-swap
            // and we could not make the swap work if the server responded with a 304.
            if (cachedResourceRequest.options().mode == FetchOptions::Mode::Navigate
                && obtainCrossOriginOpenerPolicy(existingResource->response(), CredentiallessSupport::No).value != CrossOriginOpenerPolicyValue::UnsafeNone) {
                return Reload;
            }
            // The same goes for navigations that may move to or from a process for documents with a Document-Isolation-Policy.
            if (cachedResourceRequest.options().mode == FetchOptions::Mode::Navigate && frame()
                && frame()->settings().documentIsolationPolicyEnabled() && frame()->settings().siteIsolationEnabled()
                && (ScriptExecutionContext::crossOriginMode() == CrossOriginMode::Isolated || obtainDocumentIsolationPolicy(existingResource->response(), IsSecureContext::Yes, credentiallessSupport(frame()->settings().values())).value != DocumentIsolationPolicyValue::None)) {
                return Reload;
            }
            return Revalidate;
        }

        // No, must reload.
        LOG(ResourceLoading, "CachedResourceLoader::determineRevalidationPolicy reloading due to missing cache validators.");
        return Reload;
    }

    // FIXME: We should be able to USE the data here, but cannot currently due to a bug
    // concerning redirect and URL fragments. https://bugs.webkit.org/show_bug.cgi?id=258934
    if (cachedResourceRequest.hasFragmentIdentifier() && existingResource->hasRedirections())
        return Load;

    return Use;
}

void CachedResourceLoader::printAccessDeniedMessage(const URL& url) const
{
    if (url.isNull())
        return;

    RefPtr frame = this->frame();
    if (!frame)
        return;

    String message;
    RefPtr document = m_document;
    if (!document || document->url().isNull())
        message = makeString("Unsafe attempt to load URL "_s, url.stringCenterEllipsizedToLength(), '.');
    else
        message = makeString("Unsafe attempt to load URL "_s, url.stringCenterEllipsizedToLength(), " from origin "_s, protect(document->securityOrigin())->toString(), ". Domains, protocols and ports must match.\n"_s);

    if (RefPtr frameDocument = frame->document())
        frameDocument->addConsoleMessage(MessageSource::Security, MessageLevel::Error, message);
}

void CachedResourceLoader::setAutoLoadImages(bool enable)
{
    if (enable == m_autoLoadImages)
        return;

    m_autoLoadImages = enable;

    if (!m_autoLoadImages)
        return;

    reloadImagesIfNotDeferred();
}

void CachedResourceLoader::setImagesEnabled(bool enable)
{
    if (enable == m_imagesEnabled)
        return;

    m_imagesEnabled = enable;

    if (!m_imagesEnabled)
        return;

    reloadImagesIfNotDeferred();
}

ImageLoading CachedResourceLoader::clientDefersImage(const URL&) const
{
    return m_imagesEnabled ? ImageLoading::Immediate : ImageLoading::DeferredUntilVisible;
}

bool CachedResourceLoader::shouldPerformImageLoad(const URL& url) const
{
    return m_autoLoadImages || url.protocolIsData();
}

bool CachedResourceLoader::shouldDeferImageLoad(const URL& url) const
{
    return clientDefersImage(url) == ImageLoading::DeferredUntilVisible || !shouldPerformImageLoad(url);
}

void CachedResourceLoader::reloadImagesIfNotDeferred()
{
    Vector<Ref<CachedImage>> imagesToLoad;
    for (auto& resource : borrow(m_documentResources).values()) {
        RefPtr image = dynamicDowncast<CachedImage>(*resource);
        if (image && protect(resource)->stillNeedsLoad() && clientDefersImage(protect(resource)->url()) == ImageLoading::Immediate)
            imagesToLoad.append(image.releaseNonNull());
    }
    for (auto& image : borrow(imagesToLoad))
        image->load(*this);
}

CachePolicy CachedResourceLoader::cachePolicy(CachedResource::Type type, const URL& url) const
{
    RefPtr frame = this->frame();
    if (!frame)
        return CachePolicy::Verify;

    if (type != CachedResource::Type::MainResource)
        return frame->loader().subresourceCachePolicy(url);

    if (auto* page = frame->page()) {
        if (page->isResourceCachingDisabledByDeveloperTools())
            return CachePolicy::Reload;
    }

    switch (frame->loader().loadType()) {
    case FrameLoadType::ReloadFromOrigin:
    case FrameLoadType::Reload:
        return CachePolicy::Reload;
    case FrameLoadType::Back:
    case FrameLoadType::Forward:
    case FrameLoadType::IndexedBackForward:
        // Do not revalidate cached main resource on back/forward navigation.
        return CachePolicy::HistoryBuffer;
    default:
        return CachePolicy::Verify;
    }
}

void CachedResourceLoader::clearDocumentLoader()
{
    m_documentLoader = nullptr;
}

void CachedResourceLoader::loadDone(LoadCompletionType type, bool shouldPerformPostLoadActions)
{
    RefPtr protectedDocumentLoader { m_documentLoader.get() };
    RefPtr protectedDocument { m_document.get() };

    ASSERT(shouldPerformPostLoadActions || type == LoadCompletionType::Cancel);

    if (RefPtr frame = this->frame())
        frame->loader().loadDone(type);

    if (shouldPerformPostLoadActions)
        performPostLoadActions();

    if (!m_garbageCollectDocumentResourcesTimer.isActive())
        m_garbageCollectDocumentResourcesTimer.startOneShot(0_s);
}

// Garbage collecting m_documentResources is a workaround for the
// CachedResourceHandles on the RHS being strong references. Ideally this
// would be a weak map, however CachedResourceHandles perform additional
// bookkeeping on CachedResources, so instead pseudo-GC them -- when the
// reference count reaches 1, m_documentResources is the only reference, so
// remove it from the map.
void CachedResourceLoader::garbageCollectDocumentResources()
{
    [[maybe_unused]] auto documentResourceCountBefore = m_documentResources.size();

    m_documentResources.removeIf([&](auto& resourceEntry) {
        Ref resource = *resourceEntry.value;

        // A refcount of 2 is guaranteed by the m_documentResources ref and `resource` variable ref.
        // If the resource is in the memory cache then the cache is also holding a ref, making the ref-count 3.
        bool resourceHasExternalUsers = resource->refCount() > (resource->inCache() ? 3u : 2u);
        if (!resourceHasExternalUsers && !resource->loader() && !resource->isPreloaded()) {
            m_resourceTimingInfo.removeResourceTiming(resource);
            m_documentResourceFragmentIdentifiers.remove(resourceEntry.key);
            return true;
        }
        return false;
    });

    LOG_WITH_STREAM(ResourceLoading, stream << "CachedResourceLoader " << this << " garbageCollectDocumentResources - deleting " << (documentResourceCountBefore - m_documentResources.size()) << " resources");
}

void CachedResourceLoader::performPostLoadActions()
{
    platformStrategies()->loaderStrategy()->servePendingRequests();
}

void CachedResourceLoader::incrementRequestCount(const CachedResource& resource)
{
    if (resource.ignoreForRequestCount())
        return;

    ++m_requestCount;
}

void CachedResourceLoader::decrementRequestCount(const CachedResource& resource)
{
    if (resource.ignoreForRequestCount())
        return;

    --m_requestCount;
    ASSERT(m_requestCount > -1);
}

void CachedResourceLoader::scheduleRenderingUpdateForImage(CachedImage& cachedImage)
{
    RefPtr page = m_document ? m_document->page() : nullptr;
    if (!page)
        return;

    m_imagesNeedingRenderingUpdate.add(cachedImage);
    page->scheduleRenderingUpdate(RenderingUpdateStep::Images);
}

void CachedResourceLoader::updateRenderingOfImages()
{
    for (Ref cachedImage : copyToVectorOf<Ref<CachedImage>>(std::exchange(m_imagesNeedingRenderingUpdate, { })))
        protect(cachedImage->image())->updateRendering();
}

ResourceErrorOr<Ref<CachedResource>> CachedResourceLoader::preload(CachedResource::Type type, CachedResourceRequest&& request)
{
    if (InspectorInstrumentation::willIntercept(protect(frame()).get(), request.resourceRequest()))
        return makeUnexpected(ResourceError { errorDomainWebKitInternal, 0, request.resourceRequest().url(), "Inspector intercept"_s });

    RefPtr document = m_document;
    ASSERT(document);
    if (request.charset().isEmpty() && document && (type == CachedResource::Type::Script || type == CachedResource::Type::JSON || type == CachedResource::Type::Text || type == CachedResource::Type::CSSStyleSheet))
        request.setCharset(document->charset());

    auto resource = requestResource(type, WTF::move(request), ForPreload::Yes);
    if (resource && !m_preloads.contains(resource.value())) {
        auto& resourceValue = resource.value();
        // Fonts need special treatment since just creating the resource doesn't trigger a load.
        if (RefPtr cachedFont = dynamicDowncast<CachedFont>(resourceValue.get()))
            cachedFont->beginLoadIfNeeded(*this);
        resourceValue->setIsPreloaded(true);

        m_preloads.add(resourceValue);
    }
    return resource;
}

void CachedResourceLoader::warnUnusedPreloads()
{
    if (m_preloads.isEmpty())
        return;

    RefPtr document = this->document();
    if (!document)
        return;

    for (const auto& resource : m_preloads) {
        if (resource->isLinkPreload() && resource->preloadResult() == CachedResource::PreloadResult::PreloadNotReferenced) {
            document->addConsoleMessage(MessageSource::Network, MessageLevel::Warning,
                makeString("The resource "_s, protect(resource->url().string()),
                " was preloaded using link preload but not used within a few seconds from the window's load event. Please make sure it wasn't preloaded for nothing."_s));
        }
    }
}

bool CachedResourceLoader::isPreloaded(const String& urlString) const
{
    RefPtr document = m_document;
    ASSERT(document);
    if (!document)
        return false;

    const URL& url = document->encodingParseURL(urlString);

    if (m_preloads.isEmpty())
        return false;

    for (auto& resource : m_preloads) {
        if (resource->url() == url)
            return true;
    }
    return false;
}

void CachedResourceLoader::clearPreloads(ClearPreloadsMode mode)
{
    if (m_preloads.isEmpty())
        return;

    auto preloads = std::exchange(m_preloads, { });
    for (auto& resource : preloads) {
        if (mode == ClearPreloadsMode::ClearSpeculativePreloads && resource->isLinkPreload()) {
            m_preloads.add(resource);
            continue;
        }
        resource->setIsPreloaded(false);
        if (resource->preloadResult() == CachedResource::PreloadResult::PreloadNotReferenced)
            MemoryCache::singleton().remove(resource);
    }
}

Vector<CachedResourceHandle<CachedResource>> CachedResourceLoader::visibleResourcesToPrioritize()
{
    if (!document())
        return { };

    Vector<CachedResourceHandle<CachedResource>> toPrioritize;

    for (auto& resource : borrow(m_documentResources).values()) {
        RefPtr cachedImage = dynamicDowncast<CachedImage>(*resource);
        if (!cachedImage)
            continue;
        if (!cachedImage->isLoading())
            continue;
        if (!cachedImage->url().protocolIsInHTTPFamily())
            continue;
        if (!cachedImage->loader())
            continue;
        if (!cachedImage->isVisibleInViewport(*protect(document())))
            continue;
        toPrioritize.append(WTF::move(cachedImage));
    }

    return toPrioritize;
}

const ResourceLoaderOptions& CachedResourceLoader::defaultCachedResourceOptions()
{
    static NeverDestroyed<ResourceLoaderOptions> options(
        SendCallbackPolicy::SendCallbacks,
        ContentSniffingPolicy::SniffContent,
        DataBufferingPolicy::BufferData,
        StoredCredentialsPolicy::Use,
        ClientCredentialPolicy::MayAskClientForCredentials,
        FetchOptions::Credentials::Include,
        SecurityCheckPolicy::DoSecurityCheck,
        FetchOptions::Mode::NoCors,
        CertificateInfoPolicy::DoNotIncludeCertificateInfo,
        ContentSecurityPolicyImposition::DoPolicyCheck,
        DefersLoadingPolicy::AllowDefersLoading,
        CachingPolicy::AllowCaching);
    return options;
}

}

#undef PAGE_ID
#undef FRAME_ID
#undef CACHEDRESOURCELOADER_RELEASE_LOG
#undef CACHEDRESOURCELOADER_RELEASE_LOG_WITH_FRAME
