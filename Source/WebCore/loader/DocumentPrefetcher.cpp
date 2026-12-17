/*
 * Copyright (C) 2025 Shopify Inc. All rights reserved.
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
#include "DocumentPrefetcher.h"

#include "CachedRawResource.h"
#include "CachedResourceClient.h"
#include "CachedResourceLoader.h"
#include "CachedResourceRequest.h"
#include "CrossOriginEmbedderPolicy.h"
#include "Document.h"
#include "DocumentIsolationPolicy.h"
#include "DocumentLoader.h"
#include "DocumentResourceLoader.h"
#include "DocumentSettingsValues.h"
#include "Frame.h"
#include "FrameLoader.h"
#include "LocalFrame.h"
#include "LocalFrameInlines.h"
#include "MemoryCache.h"
#include "OriginAccessPatterns.h"
#include "ReferrerPolicy.h"
#include "ResourceRequest.h"
#include "SecurityOrigin.h"
#include "SecurityPolicy.h"
#include "Settings.h"

#include <wtf/Borrow.h>

namespace WebCore {

DocumentPrefetcher::DocumentPrefetcher(LocalFrame& frame)
    : m_frame(frame)
{
}

DocumentPrefetcher::~DocumentPrefetcher()
{
    clear();
}

void DocumentPrefetcher::clear()
{
    for (auto& [url, data] : borrow(m_prefetchedData)) {
        RefPtr resource = data.resource;
        if (!resource)
            continue;
        if (resource->hasClient(*this))
            resource->removeClient(*this);
        MemoryCache::singleton().remove(*resource);
    }
    m_prefetchedData.clear();
}

static bool isPassingSecurityChecks(const URL& url, Document& document)
{
    Ref documentOrigin = document.securityOrigin();
    Ref urlOrigin = SecurityOrigin::create(url);
    if (!documentOrigin->isSameOriginAs(urlOrigin)) {
        document.addConsoleMessage(MessageSource::Security, MessageLevel::Error,
            "Prefetch request denied: not same origin as document"_s);
        return false;
    }

    if (!SecurityOrigin::isSecure(url)) {
        document.addConsoleMessage(MessageSource::Security, MessageLevel::Error,
            "Prefetch request denied: URL must be secure (HTTPS)"_s);
        return false;
    }

    return true;
}

static ResourceRequest makePrefetchRequest(URL&& url, const Vector<String>& tags, std::optional<ReferrerPolicy> referrerPolicy, const URL& referrerURL, const Document& document)
{
    if (!referrerPolicy)
        referrerPolicy = document.referrerPolicy();

    String referrer = SecurityPolicy::generateReferrerHeader(*referrerPolicy, url, referrerURL, OriginAccessPatternsForWebProcess::singleton());

    ResourceRequest request { WTF::move(url) };
    request.setInternalPriority(ResourceLoadPriority::VeryLow);

    // https://html.spec.whatwg.org/multipage/speculative-loading.html#the-sec-speculation-tags-header
    if (!tags.isEmpty()) {
        StringBuilder builder;
        for (size_t i = 0; i < tags.size(); ++i) {
            if (i > 0)
                builder.append(", "_s);
            if (tags[i] == nullAtom())
                builder.append("null"_s);
            else
                builder.append(borrow(tags)[i]);
        }
        request.setHTTPHeaderField(HTTPHeaderName::SecSpeculationTags, builder.toString());
    }
    request.setHTTPHeaderField(HTTPHeaderName::SecPurpose, "prefetch"_s);

    if (!referrer.isEmpty())
        request.setHTTPReferrer(WTF::move(referrer));

    return request;
}

void DocumentPrefetcher::prefetch(const URL& url, const Vector<String>& tags, std::optional<ReferrerPolicy> referrerPolicy, bool lowPriority, std::optional<NoVarySearch> noVarySearch)
{
    RefPtr document = m_frame ? m_frame->document() : nullptr;
    if (!document)
        return;

    if (!url.isValid())
        return;

    if (m_prefetchedData.contains(url))
        return;

    if (!isPassingSecurityChecks(url, *document))
        return;

    // TODO: This needs to be specified.
    if (url.hasFragmentIdentifier() && equalIgnoringFragmentIdentifier(url, document->url()))
        return;

    ResourceRequest request = makePrefetchRequest(URL { url }, tags, referrerPolicy, protect(m_frame->loader())->outgoingReferrerURL(), *document);

    ResourceLoaderOptions prefetchOptions(
        SendCallbackPolicy::SendCallbacks,
        ContentSniffingPolicy::SniffContent,
        DataBufferingPolicy::BufferData,
        StoredCredentialsPolicy::Use,
        ClientCredentialPolicy::MayAskClientForCredentials,
        FetchOptions::Credentials::Include,
        SecurityCheckPolicy::DoSecurityCheck,
        FetchOptions::Mode::Navigate,
        CertificateInfoPolicy::IncludeCertificateInfo,
        ContentSecurityPolicyImposition::DoPolicyCheck,
        DefersLoadingPolicy::AllowDefersLoading,
        CachingPolicy::AllowCachingMainResourcePrefetch
    );
    prefetchOptions.destination = FetchOptions::Destination::Document;
    CachedResourceRequest prefetchRequest(WTF::move(request), prefetchOptions);
    if (lowPriority)
        prefetchRequest.setInternalPriority(ResourceLoadPriority::Low);

    auto resourceErrorOr = protect(document->cachedResourceLoader())->requestMainResourcePrefetch(WTF::move(prefetchRequest));

    if (!resourceErrorOr)
        return;
    auto& prefetchedResource = resourceErrorOr.value();
    m_prefetchedData.set(url, PrefetchedResourceData { CachedResourceHandle { prefetchedResource.get() }, { }, noVarySearch });
    prefetchedResource->addClient(*this);
}

void DocumentPrefetcher::redirectReceived(CachedResource& resource, ResourceRequest&& request, const ResourceResponse&, CompletionHandler<void(ResourceRequest&&)>&& completionHandler)
{
    RefPtr document = m_frame ? m_frame->document() : nullptr;
    if (document && isPassingSecurityChecks(request.url(), *document))
        return completionHandler(WTF::move(request));

    // If a navigation has joined this in-flight prefetch, abandon the prefetch but let the navigation decide whether to follow the redirect.
    if (resource.numberOfClients() > 1) {
        m_prefetchedData.removeIf([&](auto& entry) {
            return entry.value.resource.get() == &resource;
        });
        if (resource.hasClient(*this))
            resource.removeClient(*this);
        MemoryCache::singleton().remove(resource);
        return completionHandler(WTF::move(request));
    }

    completionHandler({ });
}

bool DocumentPrefetcher::canServeNavigations(const ResourceResponse& response) const
{
    if (!response.isSuccessful())
        return false;
    // A navigation served from a prefetch stays in this process, so its Document-Isolation-Policy has to match this document's.
    RefPtr document = m_frame ? m_frame->document() : nullptr;
    if (!document || !document->settings().documentIsolationPolicyEnabled() || !document->settings().siteIsolationEnabled())
        return true;
    auto documentIsolationPolicy = obtainDocumentIsolationPolicy(response, document->isSecureContext() ? IsSecureContext::Yes : IsSecureContext::No, credentiallessSupport(document->settingsValues()));
    return documentIsolationPolicy.value == document->documentIsolationPolicy().value;
}

void DocumentPrefetcher::responseReceived(const CachedResource& resource, const ResourceResponse& response, CompletionHandler<void()>&& completionHandler)
{
    // Remove unsuccessful prefetches from the memory cache as soon as the
    // response headers arrive, rather than waiting for notifyFinished.
    // This prevents navigations from finding and reusing a 503 (or other
    // error) response that is still in the cache while the body loads.
    // We only remove from the memory cache here (not the client registration),
    // since the load is still in progress. Full cleanup happens in notifyFinished.
    if (!canServeNavigations(response))
        MemoryCache::singleton().remove(const_cast<CachedResource&>(resource));
    if (completionHandler)
        completionHandler();
}

void DocumentPrefetcher::notifyFinished(CachedResource& resource, const NetworkLoadMetrics& metrics, LoadWillContinueInAnotherProcess)
{
    URL resourceURL = resource.url();
    {
        Borrow prefetchedData { m_prefetchedData };
        auto it = prefetchedData->find(resourceURL);
        if (it != prefetchedData->end())
            it->value.metrics = Box<NetworkLoadMetrics>::create(metrics);
    }

    if (!canServeNavigations(resource.response())) {
        if (resource.hasClient(*this))
            resource.removeClient(*this);
        m_prefetchedData.remove(resourceURL);
        MemoryCache::singleton().remove(resource);
    }
    // For successful responses, keep the client registration so the resource
    // stays "live" in the memory cache and is not prematurely evicted. The
    // client is removed later when the prefetch is consumed or cancelled.
}

void DocumentPrefetcher::removePrefetch(const URL& url)
{
    if (url.isNull())
        return;

    auto data = m_prefetchedData.takeOptional(url);
    if (!data)
        return;

    if (CachedResourceHandle<CachedRawResource>& resourceHandle = data->resource) {
        RefPtr resource = resourceHandle;
        if (resource->hasClient(*this))
            resource->removeClient(*this);
        MemoryCache::singleton().remove(*resource);
    }
}

bool DocumentPrefetcher::wasPrefetched(const URL& url) const
{
    if (url.isNull())
        return false;
    return m_prefetchedData.contains(url);
}

Box<NetworkLoadMetrics> DocumentPrefetcher::takePrefetchedResourceMetrics(const URL& url)
{
    if (url.isNull())
        return { };

    auto it = m_prefetchedData.find(url);
    if (it != m_prefetchedData.end() && it->value.metrics) {
        auto metrics = WTF::move(it->value.metrics);
        if (CachedResourceHandle<CachedRawResource>& resourceHandle = it->value.resource) {
            RefPtr resource = resourceHandle;
            if (resource->hasClient(*this))
                resource->removeClient(*this);
            MemoryCache::singleton().remove(*resource);
        }
        m_prefetchedData.remove(it);
        return metrics;
    }
    return { };
}

void DocumentPrefetcher::clearPrefetchedResourcesExcept(const URL& url)
{
    m_prefetchedData.removeIf([&](auto& entry) {
        if (entry.key != url) {
            if (CachedResourceHandle<CachedRawResource>& resourceHandle = entry.value.resource) {
                RefPtr resource = resourceHandle;
                if (resource->hasClient(*this))
                    resource->removeClient(*this);
                MemoryCache::singleton().remove(*resource);
            }
            return true;
        }
        return false;
    });
}

// https://wicg.github.io/nav-speculation/prefetch.html#clear-prefetch-cache
void DocumentPrefetcher::clearPrefetchedResourcesForOrigin(const SecurityOrigin& origin)
{
    m_prefetchedData.removeIf([&](auto& entry) {
        Ref urlOrigin = SecurityOrigin::create(entry.key);
        if (origin.isSameOriginAs(urlOrigin)) {
            if (CachedResourceHandle<CachedRawResource>& resourceHandle = entry.value.resource) {
                RefPtr resource = resourceHandle;
                if (resource->hasClient(*this))
                    resource->removeClient(*this);
                MemoryCache::singleton().remove(*resource);
            }
            return true;
        }
        return false;
    });
}

RefPtr<CachedRawResource> DocumentPrefetcher::prefetchedDocumentMatchingURL(const URL& url)
{
    for (auto value : m_prefetchedData.values()) {
        if (CachedResourceHandle<CachedRawResource>& resourceHandle = value.resource) {
            RefPtr resource = resourceHandle;
            std::optional<NoVarySearch> noVarySearch = value.noVarySearchHint;
            if (!resource->inCache())
                continue;
            if (!resource->response().isNull() && !canServeNavigations(resource->response()))
                continue;
            if (resource->response().httpHeaderFields().contains(HTTPHeaderName::NoVarySearch))
                noVarySearch = parseNoVarySearch(resource->response().httpHeaderField(HTTPHeaderName::NoVarySearch)).value_or(NoVarySearch { });
            if (!noVarySearch) {
                if (resource->url() == url)
                    return resourceHandle;
            } else {
                if (areEquivalent(*noVarySearch, url, resource->url()))
                    return resourceHandle;
            }
        }
    }
    return nullptr;
}

} // namespace WebCore
