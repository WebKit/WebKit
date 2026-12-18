/*
 * Copyright (C) 2019 Apple Inc. All rights reserved.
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

#pragma once

#include <WebCore/BackForwardFrameItemIdentifier.h>
#include <WebCore/BackForwardItemIdentifier.h>
#include <WebCore/ProcessIdentifier.h>
#include <WebCore/SecurityOriginData.h>
#include <wtf/CheckedRef.h>
#include <wtf/Forward.h>
#include <wtf/HashSet.h>
#include <wtf/Ref.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/RunLoop.h>
#include <wtf/SwiftBridging.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/URL.h>
#include <wtf/Vector.h>

namespace API {
class WebsitePolicies;
}

namespace WebKit {

class FrameProcess;
class SuspendedPageProxy;
class WebBackForwardCache;
class WebFrameProxy;
class WebProcessProxy;

class WebBackForwardCacheEntry : public RefCountedAndCanMakeWeakPtr<WebBackForwardCacheEntry> {
    WTF_MAKE_TZONE_ALLOCATED(WebBackForwardCacheEntry);
public:
    static Ref<WebBackForwardCacheEntry> create(WebBackForwardCache&, WebCore::BackForwardItemIdentifier, WebCore::BackForwardFrameItemIdentifier, WebCore::ProcessIdentifier, RefPtr<SuspendedPageProxy>&&);
    ~WebBackForwardCacheEntry();

    NODELETE WebBackForwardCache* backForwardCache() const;

    SuspendedPageProxy* suspendedPage() const LIFETIME_BOUND { return m_suspendedPage.get(); }
    void setSuspendedPage(Ref<SuspendedPageProxy>&&);
    void clearSuspendedPage();
    Ref<SuspendedPageProxy> takeSuspendedPage();
    WebCore::ProcessIdentifier processIdentifier() const { return m_processIdentifier; }
    std::optional<WebCore::BackForwardFrameItemIdentifier> backForwardFrameItemID() const { return m_backForwardFrameItemID; }
    RefPtr<WebProcessProxy> process() const;

    // Subframes of the cached main frame that were detached from
    // m_mainFrame->m_childFrames on suspension. These are reattached on
    // restore so walkers of the live frame tree never observe cached-page
    // state while this entry is alive.
    bool hasCachedChildren() const { return !m_cachedChildren.isEmpty(); }
    void setCachedChildren(Vector<Ref<WebFrameProxy>>&&);

    const std::optional<std::pair<URL, WebCore::SecurityOriginData>>& mainFrameURLAndOrigin() const LIFETIME_BOUND { return m_mainFrameURLAndOrigin; }
    void setMainFrameURLAndOrigin(URL&& url, WebCore::SecurityOriginData&& origin) { m_mainFrameURLAndOrigin = { { WTF::move(url), WTF::move(origin) } }; }

    bool isCachedInPlace() const { return !!m_mainFrameProcess; }
    FrameProcess* mainFrameProcess() const { return m_mainFrameProcess.get(); }
    void setMainFrameProcess(FrameProcess&);

    API::WebsitePolicies* websitePolicies() const LIFETIME_BOUND { return m_websitePolicies.get(); }
    void setWebsitePolicies(RefPtr<API::WebsitePolicies>&&);

    bool contentExtensionsDisabledByReload() const { return m_contentExtensionsDisabledByReload; }
    void setContentExtensionsDisabledByReload(bool disabled) { m_contentExtensionsDisabledByReload = disabled; }

    std::pair<Vector<Ref<WebFrameProxy>>, Vector<Ref<WebProcessProxy>>> takeForRestoration();

    bool referencesIframeProcess(WebCore::ProcessIdentifier) const;
    HashSet<Ref<WebProcessProxy>> iframeProcesses() const;

private:
    WebBackForwardCacheEntry(WebBackForwardCache&, WebCore::BackForwardItemIdentifier, WebCore::BackForwardFrameItemIdentifier, WebCore::ProcessIdentifier, RefPtr<SuspendedPageProxy>&&);

    HashSet<Ref<WebProcessProxy>> allProcesses() const;

    void expirationTimerFired();
    void markAsTakenForRestoration();

    WeakPtr<WebBackForwardCache> m_backForwardCache;
    WebCore::ProcessIdentifier m_processIdentifier;
    Markable<WebCore::BackForwardItemIdentifier> m_backForwardItemID;
    Markable<WebCore::BackForwardFrameItemIdentifier> m_backForwardFrameItemID;
    RefPtr<SuspendedPageProxy> m_suspendedPage;
    RefPtr<FrameProcess> m_mainFrameProcess;
    Vector<Ref<WebFrameProxy>> m_cachedChildren;
    std::optional<std::pair<URL, WebCore::SecurityOriginData>> m_mainFrameURLAndOrigin;
    RunLoop::Timer m_expirationTimer;
    RefPtr<API::WebsitePolicies> m_websitePolicies;
    bool m_contentExtensionsDisabledByReload { false };
} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(refWebBackForwardCacheEntry, derefWebBackForwardCacheEntry);

} // namespace WebKit

#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
inline void refWebBackForwardCacheEntry(WebKit::WebBackForwardCacheEntry* WTF_NONNULL obj)
{
    obj->ref();
}

inline void derefWebBackForwardCacheEntry(WebKit::WebBackForwardCacheEntry* WTF_NONNULL obj)
{
    obj->deref();
}
#endif
