/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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

#import "ScriptTrackingPrivacyFilter.h"
#import "WebKitSharedExportMacros.h"
#import <wtf/CompletionHandler.h>
#import <wtf/ContinuousApproximateTime.h>
#import <wtf/Function.h>
#import <wtf/HashSet.h>
#import <wtf/MonotonicTime.h>
#import <wtf/Ref.h>
#import <wtf/RetainPtr.h>
#import <wtf/RunLoop.h>
#import <wtf/Vector.h>
#import <wtf/WeakHashSet.h>
#import <wtf/text/WTFString.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>

#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)
#import <WebCore/DocumentURLMutationData.h>
#import <WebCore/LinkDecorationFilteringData.h>
#import <WebCore/OrganizationStorageAccessPromptQuirk.h>
#import <WebCore/QuirkTable.h>
#endif

OBJC_CLASS NSError;
OBJC_CLASS WPHighValueFraudTargetDomainsList;
OBJC_CLASS WKWebPrivacyNotificationListener;
OBJC_CLASS NSURLSession;

namespace WebCore {
class ResourceRequest;
enum class IsKnownCrossSiteTracker : bool;
};

namespace WebKit {

#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)

WEBKIT_SHARED_EXPORT void configureForAdvancedPrivacyProtections(NSURLSession *);
bool isKnownTrackerAddressOrDomain(StringView host);
WEBKIT_SHARED_EXPORT WebCore::IsKnownCrossSiteTracker isRequestToKnownCrossSiteTracker(const WebCore::ResourceRequest&);
WEBKIT_SHARED_EXPORT Vector<WebCore::DocumentURLMutationData> parseDocumentURLMutationData(StringView json);

class ListDataObserver : public RefCountedAndCanMakeWeakPtr<ListDataObserver> {
public:
    static Ref<ListDataObserver> create(Function<void()>&& callback)
    {
        return adoptRef(*new ListDataObserver(WTF::move(callback)));
    }

    void invokeCallback() { m_callback(); }

private:
    explicit ListDataObserver(Function<void()>&& callback)
        : m_callback { WTF::move(callback) }
    {
    }

    Function<void()> m_callback;
};

class ListDataControllerBase : public RefCountedAndCanMakeWeakPtr<ListDataControllerBase> {
public:
    virtual ~ListDataControllerBase() = default;

    WEBKIT_SHARED_EXPORT Ref<ListDataObserver> observeUpdates(Function<void()>&&);
    WEBKIT_SHARED_EXPORT void initializeIfNeeded();

protected:
    virtual bool hasCachedListData() const = 0;
    virtual void didUpdateCachedListData() { }
    virtual void updateList(CompletionHandler<void()>&&) = 0;
    virtual unsigned resourceTypeValue() const = 0;

    const RetainPtr<WKWebPrivacyNotificationListener> m_notificationListener;
    WeakHashSet<ListDataObserver> m_observers;
    bool m_wasInitialized { false };
};

template<typename DerivedType, typename BackingDataType>
class ListDataController : public ListDataControllerBase {
public:
    static DerivedType& sharedSingleton()
    {
        static MainRunLoopNeverDestroyed<DerivedType> sharedInstance;
        return sharedInstance.get();
    }

    void setCachedListDataForTesting(BackingDataType&& data)
    {
        m_wasInitialized = true;
        setCachedListData(WTF::move(data));
        m_observers.forEach([](ListDataObserver& observer) {
            observer.invokeCallback();
        });
    }

    const BackingDataType& cachedListData() const LIFETIME_BOUND { return m_cachedListData; }

protected:
    friend class NeverDestroyed<DerivedType, MainRunLoopAccessTraits>;

    void setCachedListData(BackingDataType&& data)
    {
        m_cachedListData = WTF::move(data);
        didUpdateCachedListData();
    }

    bool hasCachedListData() const final { return !m_cachedListData.isEmpty(); }

    BackingDataType m_cachedListData;
};

class WEBKIT_SHARED_EXPORT LinkDecorationFilteringController : public ListDataController<LinkDecorationFilteringController, Vector<WebCore::LinkDecorationFilteringData>> {
public:
    void updateList(CompletionHandler<void()>&&) final;

private:
    void didUpdateCachedListData() final { m_cachedListData.shrinkToFit(); }
    unsigned resourceTypeValue() const final;
};

class WEBKIT_SHARED_EXPORT DocumentURLMutationController : public ListDataController<DocumentURLMutationController, Vector<WebCore::DocumentURLMutationData>> {
public:
    void updateList(CompletionHandler<void()>&&) final;

private:
    void didUpdateCachedListData() final { m_cachedListData.shrinkToFit(); }
    unsigned resourceTypeValue() const final;
};

class WEBKIT_SHARED_EXPORT AllowedLinkDecorationFilteringController : public ListDataController<AllowedLinkDecorationFilteringController, Vector<WebCore::LinkDecorationFilteringData>> {
public:
    void updateList(CompletionHandler<void()>&&) final;

private:
    void didUpdateCachedListData() final { m_cachedListData.shrinkToFit(); }
    unsigned resourceTypeValue() const final;
};

class WEBKIT_SHARED_EXPORT StorageAccessPromptQuirkController : public ListDataController<StorageAccessPromptQuirkController, Vector<WebCore::OrganizationStorageAccessPromptQuirk>> {
private:
    void updateList(CompletionHandler<void()>&&) final;
    void didUpdateCachedListData() final;
    unsigned resourceTypeValue() const final;
};

class WEBKIT_SHARED_EXPORT StorageAccessUserAgentStringQuirkController : public ListDataController<StorageAccessUserAgentStringQuirkController, HashMap<WebCore::RegistrableDomain, String>> {
private:
    void updateList(CompletionHandler<void()>&&) final;
    unsigned resourceTypeValue() const final;
};

class WEBKIT_SHARED_EXPORT ScriptTrackingPrivacyController : public ListDataController<ScriptTrackingPrivacyController, ScriptTrackingPrivacyRules> {
private:
    void updateList(CompletionHandler<void()>&&) final;
    void didUpdateCachedListData() final;
    unsigned resourceTypeValue() const final;
};

class QuirkTableController : public ListDataController<QuirkTableController, WebCore::QuirkTable> {
private:
    void updateList(CompletionHandler<void()>&&) final;
    void didUpdateCachedListData() final;
    unsigned resourceTypeValue() const final;
};

class HighValueFraudTargetDomainsController {
public:
    WEBKIT_SHARED_EXPORT static HighValueFraudTargetDomainsController& singleton();

    WEBKIT_SHARED_EXPORT bool contains(const WebCore::RegistrableDomain&) const;
    WEBKIT_SHARED_EXPORT void setDomainsForTesting(HashSet<WebCore::RegistrableDomain>&&);

private:
    friend class NeverDestroyed<HighValueFraudTargetDomainsController, MainRunLoopAccessTraits>;
    HighValueFraudTargetDomainsController();
    void scheduleNextUpdate(ContinuousApproximateTime);
    void update();
    void didReceiveEmptyList();
    void scheduleRetryAfterFailure(NSError *);

    const RetainPtr<WKWebPrivacyNotificationListener> m_notificationListener;
    RetainPtr<WPHighValueFraudTargetDomainsList> m_webPrivacyDomainsList;
    HashSet<WebCore::RegistrableDomain> m_domains;
    ContinuousApproximateTime m_nextScheduledUpdateTime;
    RunLoop::Timer m_retryTimer;
    Seconds m_nextRetryDelay;
    std::optional<MonotonicTime> m_initialRequestStartTime;
    unsigned m_initialRequestCount { 0 };
    bool m_didReceiveInitialData { false };
    bool m_hasInjectedDomainsForTesting { false };
};

class WEBKIT_SHARED_EXPORT ConsistentPrivacyQuirkController : public ListDataController<ConsistentPrivacyQuirkController, ScriptTrackingPrivacyRules> {
private:
    void updateList(CompletionHandler<void()>&&) final;
    void didUpdateCachedListData() final;
    unsigned resourceTypeValue() const final;
};

#endif // ENABLE(ADVANCED_PRIVACY_PROTECTIONS)

} // namespace WebKit
