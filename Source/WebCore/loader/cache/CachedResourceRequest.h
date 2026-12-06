/*
 * Copyright (C) 2012 Google, Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY GOOGLE INC. ``AS IS'' AND ANY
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

#pragma once

#include <WebCore/CachedResource.h>
#include <WebCore/ContentSecurityPolicy.h>
#include <WebCore/Element.h>
#include <WebCore/ResourceLoadPriority.h>
#include <WebCore/ResourceLoaderOptions.h>
#include <WebCore/ResourceRequest.h>
#include <WebCore/SecurityOrigin.h>
#include <WebCore/ServiceWorkerIdentifier.h>
#include <wtf/RefPtr.h>
#include <wtf/text/AtomString.h>

namespace WebCore {

struct ContentRuleListResults;
class Document;
class FrameLoader;
class Page;
struct ServiceWorkerRegistrationData;
enum class CachePolicy : uint8_t;
enum class ReferrerPolicy : uint8_t;

bool isRequestCrossOrigin(SecurityOrigin*, const URL& requestURL, const ResourceLoaderOptions&);

class CachedResourceRequest {
public:
    CachedResourceRequest(ResourceRequest&&, const ResourceLoaderOptions&, std::optional<ResourceLoadPriority> = std::nullopt, RefPtr<StringImpl>&& charset = nullptr);

    ResourceRequest&& releaseResourceRequest() { return WTF::move(m_resourceRequest); }
    const ResourceRequest& resourceRequest() const LIFETIME_BOUND { return m_resourceRequest; }
    ResourceRequest& resourceRequest() LIFETIME_BOUND { return m_resourceRequest; }

    const RefPtr<StringImpl>& charset() const LIFETIME_BOUND { return m_charset; }
    void setCharset(StringImpl* charset) { m_charset = charset; }

    const ResourceLoaderOptions& options() const LIFETIME_BOUND { return m_options; }
    void setOptions(const ResourceLoaderOptions& options) { m_options = options; }

    const std::optional<ResourceLoadPriority>& internalPriority() const LIFETIME_BOUND { return m_internalPriority; }
    void setInternalPriority(std::optional<ResourceLoadPriority>&& priority) { m_internalPriority = WTF::move(priority); }

    RequestPriority priority() const { return m_options.priority; }

    void setInitiator(Element&);
    void setInitiatorType(AtomStringImpl*);
    const RefPtr<AtomStringImpl>& initiatorType() const;

    bool allowsCaching() const { return m_options.cachingPolicy == CachingPolicy::AllowCaching || m_options.cachingPolicy == CachingPolicy::AllowCachingMainResourcePrefetch; }
    void setCachingPolicy(CachingPolicy policy) { m_options.cachingPolicy = policy;  }

    // Whether this request should impact request counting and delay window.onload.
    bool ignoreForRequestCount() const { return m_ignoreForRequestCount; }
    void setIgnoreForRequestCount(bool ignoreForRequestCount) { m_ignoreForRequestCount = ignoreForRequestCount; }

    NODELETE void setDestinationIfNotSet(FetchOptions::Destination);

    void updateForAccessControl(Document&);

    NODELETE void updateReferrerPolicy(ReferrerPolicy);
    void updateReferrerAndOriginHeaders(FrameLoader&);
    void updateUserAgentHeader(FrameLoader&);
    void upgradeInsecureRequestIfNeeded(Document&, ContentSecurityPolicy::AlwaysUpgradeRequest = ContentSecurityPolicy::AlwaysUpgradeRequest::No);
    void setAcceptHeaderIfNone(CachedResource::Type);
    void updateAccordingCacheMode();
    void updateAcceptEncodingHeader();
    NODELETE void updateCacheModeIfNeeded(CachePolicy);

    NODELETE void disableCachingIfNeeded();

    void removeFragmentIdentifierIfNeeded();
#if ENABLE(CONTENT_EXTENSIONS)
    void applyResults(ContentRuleListResults&&, Page*);
#endif
    bool isLinkPreload() const { return m_isLinkPreload; }
    void setIsLinkPreload() { m_isLinkPreload = true; }

    void setOrigin(Ref<SecurityOrigin>&& origin) { m_origin = WTF::move(origin); }
    RefPtr<SecurityOrigin> releaseOrigin() { return WTF::move(m_origin); }
    const SecurityOrigin* origin() const LIFETIME_BOUND { return m_origin.get(); }
    SecurityOrigin* origin() LIFETIME_BOUND { return m_origin.get(); }

    bool hasFragmentIdentifier() const { return !isEmpty(m_fragmentIdentifier); }
    const RefPtr<StringImpl>& fragmentIdentifier() const LIFETIME_BOUND { return m_fragmentIdentifier; }
    RefPtr<StringImpl>&& releaseFragmentIdentifier() { return WTF::move(m_fragmentIdentifier); }
    void clearFragmentIdentifier() { m_fragmentIdentifier = nullptr; }

    static RefPtr<StringImpl> splitFragmentIdentifierFromRequestURL(ResourceRequest&);
    static RefPtr<StringImpl> acceptHeaderValueFromType(CachedResource::Type, bool usingSecureProtocol);

    NODELETE void setClientIdentifierIfNeeded(ScriptExecutionContextIdentifier);
    NODELETE void setSelectedServiceWorkerRegistrationIdentifierIfNeeded(ServiceWorkerRegistrationIdentifier);
    NODELETE void setNavigationServiceWorkerRegistrationData(const std::optional<ServiceWorkerRegistrationData>&);

private:
    ResourceRequest m_resourceRequest;
    RefPtr<StringImpl> m_charset;
    ResourceLoaderOptions m_options;
    std::optional<ResourceLoadPriority> m_internalPriority;
    RefPtr<Element> m_initiatorElement;
    RefPtr<AtomStringImpl> m_initiatorType;
    RefPtr<SecurityOrigin> m_origin;
    RefPtr<StringImpl> m_fragmentIdentifier;
    bool m_isLinkPreload { false };
    bool m_ignoreForRequestCount { false };
};

void upgradeInsecureResourceRequestIfNeeded(ResourceRequest&, Document&, ContentSecurityPolicy::AlwaysUpgradeRequest = ContentSecurityPolicy::AlwaysUpgradeRequest::No);

} // namespace WebCore
