/*
    Copyright (C) 1998 Lars Knoll (knoll@mpi-hd.mpg.de)
    Copyright (C) 2001 Dirk Mueller <mueller@kde.org>
    Copyright (C) 2004, 2005, 2006, 2007, 2008, 2009, 2010, 2011 Apple Inc. All rights reserved.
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

#pragma once

#include <WebCore/CachedRawResource.h>
#include <WebCore/CachedResource.h>
#include <WebCore/CachedResourceHandle.h>
#include <WebCore/CachedResourceRequest.h>
#include <WebCore/ContentSecurityPolicy.h>
#include <WebCore/Document.h>
#include <WebCore/KeepaliveRequestTracker.h>
#include <WebCore/MixedContentChecker.h>
#include <WebCore/ResourceTimingInformation.h>
#include <WebCore/Timer.h>
#include <optional>
#include <wtf/CheckedPtr.h>
#include <wtf/HashMap.h>
#include <wtf/OrderedHashSet.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/RobinHoodHashSet.h>
#include <wtf/WeakHashSet.h>
#include <wtf/text/StringHash.h>

namespace WebCore {

#if ENABLE(APPLICATION_MANIFEST)
class CachedApplicationManifest;
#endif
class CachedCSSStyleSheet;
class CachedSVGDocument;
class CachedFont;
class CachedImage;
class CachedRawResource;
class CachedScript;
#if ENABLE(VIDEO)
class CachedTextTrack;
#endif
class CachedXSLStyleSheet;
class Document;
class DocumentLoader;
class ImageLoader;
class LocalFrame;
class Page;
class Settings;

template <typename T>
using ResourceErrorOr = std::expected<T, ResourceError>;

enum class CachePolicy : uint8_t;
enum class ImageLoading : uint8_t { Immediate, DeferredUntilVisible };
enum class FetchMetadataSite : uint8_t { None, SameOrigin, SameSite, CrossSite };

const String& convertEnumerationToString(FetchMetadataSite);

// The CachedResourceLoader provides a per-context interface to the MemoryCache
// and enforces a bunch of security checks and rules for resource revalidation.
// Its lifetime is roughly per-DocumentLoader, in that it is generally created
// in the DocumentLoader constructor and loses its ability to generate network
// requests when the DocumentLoader is destroyed. Documents also hold a 
// RefPtr<CachedResourceLoader> for their lifetime (and will create one if they
// are initialized without a Frame), so a Document can keep a CachedResourceLoader
// alive past detach if scripts still reference the Document.
class CachedResourceLoader : public RefCountedAndCanMakeWeakPtr<CachedResourceLoader> {
    WTF_MAKE_NONCOPYABLE(CachedResourceLoader); WTF_DEPRECATED_MAKE_FAST_ALLOCATED_WITH_HEAP_IDENTIFIER(CachedResourceLoader, Loader);
friend class ImageLoader;
friend class ResourceCacheValidationSuppressor;

public:
    static Ref<CachedResourceLoader> create(DocumentLoader* documentLoader) { return adoptRef(*new CachedResourceLoader(documentLoader)); }
    WEBCORE_EXPORT ~CachedResourceLoader();

    ResourceErrorOr<RefPtr<CachedImage>> requestImage(CachedResourceRequest&&, ImageLoading = ImageLoading::Immediate);
    ResourceErrorOr<Ref<CachedCSSStyleSheet>> requestCSSStyleSheet(CachedResourceRequest&&);
    CachedResourceHandle<CachedCSSStyleSheet> requestUserCSSStyleSheet(Page&, CachedResourceRequest&&);
    ResourceErrorOr<Ref<CachedScript>> requestScript(CachedResourceRequest&&);
    ResourceErrorOr<Ref<CachedFont>> requestFont(CachedResourceRequest&&, bool isSVG);
    ResourceErrorOr<Ref<CachedRawResource>> requestMedia(CachedResourceRequest&&);
    ResourceErrorOr<Ref<CachedRawResource>> requestIcon(CachedResourceRequest&&);
    ResourceErrorOr<Ref<CachedRawResource>> requestBeaconResource(CachedResourceRequest&&);
    ResourceErrorOr<Ref<CachedRawResource>> requestPingResource(CachedResourceRequest&&);
    ResourceErrorOr<Ref<CachedRawResource>> requestMainResource(CachedResourceRequest&&);
    ResourceErrorOr<Ref<CachedRawResource>> requestMainResourcePrefetch(CachedResourceRequest&&);
    ResourceErrorOr<Ref<CachedSVGDocument>> requestSVGDocument(CachedResourceRequest&&);
#if ENABLE(XSLT)
    ResourceErrorOr<Ref<CachedXSLStyleSheet>> requestXSLStyleSheet(CachedResourceRequest&&);
#endif
    ResourceErrorOr<Ref<CachedResource>> requestLinkResource(CachedResource::Type, CachedResourceRequest&&);
#if ENABLE(VIDEO)
    ResourceErrorOr<Ref<CachedTextTrack>> requestTextTrack(CachedResourceRequest&&);
#endif
#if ENABLE(APPLICATION_MANIFEST)
    ResourceErrorOr<Ref<CachedApplicationManifest>> requestApplicationManifest(CachedResourceRequest&&);
#endif
#if ENABLE(MODEL_ELEMENT)
    ResourceErrorOr<Ref<CachedRawResource>> requestEnvironmentMapResource(CachedResourceRequest&&);
    ResourceErrorOr<Ref<CachedRawResource>> requestModelResource(CachedResourceRequest&&);
#endif

    // Called to load Web Worker main script, Service Worker main script, importScripts(), XHR,
    // EventSource, Fetch, and App Cache.
    ResourceErrorOr<Ref<CachedRawResource>> requestRawResource(CachedResourceRequest&&);

    // Logs an access denied message to the console for the specified URL.
    void printAccessDeniedMessage(const URL& url) const;

    WEBCORE_EXPORT CachedResource* cachedResource(const String& url) const;
    CachedResource* cachedResource(const URL& url) const;

    typedef HashMap<String, CachedResourceHandle<CachedResource>> DocumentResourceMap;
    const DocumentResourceMap& allCachedResources() const LIFETIME_BOUND { return m_documentResources; }

    URL urlWithRequestedFragmentIdentifier(const CachedResource&) const;

    void scheduleRenderingUpdateForImage(CachedImage&);
    void updateRenderingOfImages();

    bool autoLoadImages() const { return m_autoLoadImages; }
    void setAutoLoadImages(bool);

    bool imagesEnabled() const { return m_imagesEnabled; }
    void setImagesEnabled(bool);

    bool shouldDeferImageLoad(const URL&) const;
    bool shouldPerformImageLoad(const URL&) const;
    
    CachePolicy cachePolicy(CachedResource::Type, const URL&) const;
    
    NODELETE LocalFrame* frame() const; // Can be null
    Document* document() const { return m_document.get(); } // Can be null
    void setDocument(Document* document) { m_document = document; }
    NODELETE void clearDocumentLoader();
    void loadDone(LoadCompletionType, bool shouldPerformPostLoadActions = true);

    WEBCORE_EXPORT void garbageCollectDocumentResources();

    NODELETE void incrementRequestCount(const CachedResource&);
    NODELETE void decrementRequestCount(const CachedResource&);
    int requestCount() const { return m_requestCount; }

    WEBCORE_EXPORT bool isPreloaded(const String& urlString) const;
    enum class ClearPreloadsMode { ClearSpeculativePreloads, ClearAllPreloads };
    void clearPreloads(ClearPreloadsMode);
    ResourceErrorOr<Ref<CachedResource>> preload(CachedResource::Type, CachedResourceRequest&&);
    void warnUnusedPreloads();
    void stopUnusedPreloadsTimer();

    bool updateRequestAfterRedirection(CachedResource::Type, ResourceRequest&, const ResourceLoaderOptions&, FetchMetadataSite, const URL& preRedirectURL, const URL& lastRedirectURL);
    bool allowedByContentSecurityPolicy(CachedResource::Type, const URL&, const ResourceLoaderOptions&, ContentSecurityPolicy::RedirectResponseReceived, const URL& preRedirectURL = URL(), bool shouldReportViolationAsConsoleMessage = true) const;

    NODELETE static const ResourceLoaderOptions& defaultCachedResourceOptions();

    void documentDidFinishLoadEvent();

    ResourceTimingInformation& resourceTimingInformation() LIFETIME_BOUND { return m_resourceTimingInfo; }

    KeepaliveRequestTracker& keepaliveRequestTracker() LIFETIME_BOUND { return m_keepaliveRequestTracker.get(); }

    Vector<CachedResourceHandle<CachedResource>> visibleResourcesToPrioritize();

    static FetchMetadataSite computeFetchMetadataSite(const ResourceRequest&, CachedResource::Type, FetchOptions::Mode, const LocalFrame&, bool isDirectlyUserInitiatedRequest, const DocumentLoader* = nullptr);
    static FetchMetadataSite computeFetchMetadataSiteAfterRedirection(const ResourceRequest&, CachedResource::Type, FetchOptions::Mode, const SecurityOrigin& originalOrigin, FetchMetadataSite originalSite, bool isDirectlyUserInitiatedRequest);

private:
    explicit CachedResourceLoader(DocumentLoader*);

    enum class ForPreload : bool { No, Yes };

    ResourceErrorOr<Ref<CachedResource>> requestResource(CachedResource::Type, CachedResourceRequest&&, ForPreload = ForPreload::No, ImageLoading = ImageLoading::Immediate);
    Ref<CachedResource> revalidateResource(CachedResourceRequest&&, CachedResource&);

    enum class MayAddToMemoryCache : bool { No, Yes };
    Ref<CachedResource> loadResource(CachedResource::Type, PAL::SessionID, CachedResourceRequest&&, const CookieJar&, const Settings&, MayAddToMemoryCache);

    void prepareFetch(CachedResource::Type, CachedResourceRequest&);
    void prepareHTTPNetworkOrCacheFetch(FrameLoader&, CachedResource::Type, CachedResourceRequest&);

    bool canRequest(CachedResource::Type, const URL&, const ResourceLoaderOptions&, ForPreload, MixedContentChecker::IsUpgradable, bool isLinkPreload, IPAddressSpace targetAddressSpace);

    enum RevalidationPolicy { Use, Revalidate, Reload, Load };
    RevalidationPolicy determineRevalidationPolicy(CachedResource::Type, CachedResourceRequest&, CachedResource* existingResource, ForPreload, ImageLoading) const;

    bool shouldUpdateCachedResourceWithCurrentRequest(const CachedResource&, const CachedResourceRequest&);
    Ref<CachedResource> updateCachedResourceWithCurrentRequest(const CachedResource&, CachedResourceRequest&&, PAL::SessionID, const CookieJar&, const Settings&);

    bool shouldContinueAfterNotifyingLoadedFromMemoryCache(const CachedResourceRequest&, CachedResource&, ResourceError&);
    void notifyInspectorOfFragmentIdentifier(CachedResource&, const String& fragmentIdentifier, std::optional<int> inspectorInitiatorNodeIdentifier);
    bool checkInsecureContent(CachedResource::Type, const URL&, MixedContentChecker::IsUpgradable, IPAddressSpace targetAddressSpace) const;

    void performPostLoadActions();

    NODELETE ImageLoading clientDefersImage(const URL&) const;
    void reloadImagesIfNotDeferred();

    bool canRequestAfterRedirection(CachedResource::Type, const URL&, const ResourceLoaderOptions&, const URL& preRedirectURL, IPAddressSpace targetAddressSpace) const;
    bool canRequestInContentDispositionAttachmentSandbox(CachedResource::Type, const URL&) const;

    MemoryCompactRobinHoodHashSet<URL> m_validatedURLs;
    WeakHashSet<CachedImage> m_imagesNeedingRenderingUpdate;
    mutable DocumentResourceMap m_documentResources;
    HashMap<String, String> m_documentResourceFragmentIdentifiers;
    WeakPtr<Document, WeakPtrImplWithEventTargetData> m_document;
    SingleThreadWeakPtr<DocumentLoader> m_documentLoader;

    int m_requestCount { 0 };

    OrderedHashSet<Ref<CachedResource>> m_preloads;
    Timer m_unusedPreloadsTimer;

    Timer m_garbageCollectDocumentResourcesTimer;

    ResourceTimingInformation m_resourceTimingInfo;
    const Ref<KeepaliveRequestTracker> m_keepaliveRequestTracker;

    bool m_autoLoadImages { true };
    bool m_imagesEnabled { true };
    bool m_allowStaleResources { false };
};

class ResourceCacheValidationSuppressor {
    WTF_MAKE_NONCOPYABLE(ResourceCacheValidationSuppressor);
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED_WITH_HEAP_IDENTIFIER(ResourceCacheValidationSuppressor, Loader);
public:
    ResourceCacheValidationSuppressor(CachedResourceLoader& loader)
        : m_loader(loader)
        , m_previousState(loader.m_allowStaleResources)
    {
        m_loader->m_allowStaleResources = true;
    }
    ~ResourceCacheValidationSuppressor()
    {
        m_loader->m_allowStaleResources = m_previousState;
    }
private:
    WeakRef<CachedResourceLoader> m_loader;
    bool m_previousState;
};

} // namespace WebCore
