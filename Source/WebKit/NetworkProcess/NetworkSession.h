/*
 * Copyright (C) 2015-2021 Apple Inc. All rights reserved.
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

#include "AppPrivacyReport.h"
#include "DataTaskIdentifier.h"
#include "NavigatingToAppBoundDomain.h"
#include "NetworkNotificationManager.h"
#include "NetworkResourceLoadIdentifier.h"
#include "NetworkStorageSession.h"
#include "PrefetchCache.h"
#include "PrivateClickMeasurementManagerInterface.h"
#include "ResourceLoadInfo.h"
#include "SandboxExtension.h"
#include "ServiceWorkerSoftUpdateLoader.h"
#include "WebPageProxyIdentifier.h"
#include "WebResourceLoadStatisticsStore.h"
#include <WebCore/BlobRegistryImpl.h>
#include <WebCore/ClientOrigin.h>
#include <WebCore/DNS.h>
#include <WebCore/FetchIdentifier.h>
#include <WebCore/NavigationIdentifier.h>
#include <WebCore/PageIdentifier.h>
#include <WebCore/PrivateClickMeasurement.h>
#include <WebCore/RegistrableDomain.h>
#include <WebCore/ResourceResponse.h>
#include <WebCore/SWServerDelegate.h>
#include <WebCore/StoredCredentialsPolicy.h>
#include <pal/SessionID.h>
#include <wtf/CheckedPtr.h>
#include <wtf/Deque.h>
#include <wtf/HashSet.h>
#include <wtf/LazyUniqueRef.h>
#include <wtf/Ref.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/Seconds.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/ThreadSafeWeakHashSet.h>
#include <wtf/UniqueRef.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/WTFString.h>

namespace WebCore {
class CertificateInfo;
enum class IPAddressSpace : uint8_t;
class ResourceMonitorThrottlerHolder;
class ResourceRequest;
class ResourceError;
class SWServer;
class SecurityOriginData;
enum class AdvancedPrivacyProtections : uint16_t;
enum class IncludeHttpOnlyCookies : bool;
enum class PermissionState : uint8_t;
enum class ShouldSample : bool;
enum class IsInitiatedByWorker : bool;
struct ClientOrigin;
}

namespace WTF {
enum class Critical : bool;
}

namespace WebKit {
class BackgroundFetchStoreImpl;
class NetworkBroadcastChannelRegistry;
class NetworkDataTask;
class NetworkLoadScheduler;
class NetworkProcess;
class NetworkConnectionToWebProcess;
class NetworkResourceLoader;
struct NetworkResourceLoadParameters;
class NetworkSocketChannel;
class NetworkStorageManager;
class ServiceWorkerFetchTask;
class WebPageNetworkParameters;
class WebResourceLoadStatisticsStore;
class WebSharedWorkerServer;
class WebSocketTask;
class WebSWOriginStore;
class WebSWServerConnection;
struct BackgroundFetchState;
struct NetworkSessionCreationParameters;

enum class WebsiteDataType : uint32_t;

namespace CacheStorage {
class Engine;
}

namespace NetworkCache {
class Cache;
}

class NetworkSession : public WebCore::SWServerDelegate, public CanMakeCheckedPtr<NetworkSession> {
    WTF_MAKE_TZONE_ALLOCATED(NetworkSession);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(NetworkSession);
public:
    static std::unique_ptr<NetworkSession> create(const NetworkSessionCreationParameters&);
    virtual ~NetworkSession();

    virtual void invalidateAndCancel();
    bool isInvalidated() const { return m_isInvalidated; }
    virtual bool shouldLogCookieInformation() const { return false; }
    virtual Vector<WebCore::SecurityOriginData> hostNamesWithAlternativeServices() const { return { }; }
    virtual void deleteAlternativeServicesForHostNames(const Vector<String>&) { }
    virtual void clearAlternativeServices(WallTime) { }
    virtual HashSet<WebCore::SecurityOriginData> originsWithCredentials() { return { }; }
    virtual void removeCredentialsForOrigins(const Vector<WebCore::SecurityOriginData>&) { }
    virtual void clearCredentials(WallTime) { }
    void loadImageForDecoding(WebCore::ResourceRequest&&, WebPageProxyIdentifier, size_t, CompletionHandler<void(std::expected<Ref<WebCore::FragmentedSharedBuffer>, WebCore::ResourceError>&&)>&&);

    // CanMakeCheckedPtr.
    uint32_t checkedPtrCount() const final { return CanMakeCheckedPtr::checkedPtrCount(); }
    uint32_t checkedPtrCountWithoutThreadCheck() const final { return CanMakeCheckedPtr::checkedPtrCountWithoutThreadCheck(); }
    void incrementCheckedPtrCount() const final { CanMakeCheckedPtr::incrementCheckedPtrCount(); }
    void decrementCheckedPtrCount() const final { CanMakeCheckedPtr::decrementCheckedPtrCount(); }
    void setDidBeginCheckedPtrDeletion() final { CanMakeCheckedPtr::setDidBeginCheckedPtrDeletion(); }

    PAL::SessionID sessionID() const { return m_sessionID; }
    NODELETE NetworkStorageSession* networkStorageSession() const;

    void registerNetworkDataTask(NetworkDataTask&);
    void unregisterNetworkDataTask(NetworkDataTask&);

    void destroyPrivateClickMeasurementStore(CompletionHandler<void()>&&);

    WebResourceLoadStatisticsStore* resourceLoadStatistics() const LIFETIME_BOUND { return m_resourceLoadStatistics.get(); }
    void setTrackingPreventionEnabled(bool);
    NODELETE bool isTrackingPreventionEnabled() const;
    static WebCore::IsKnownCrossSiteTracker isRequestToKnownCrossSiteTracker(const WebCore::ResourceRequest&);
    static WebCore::IsKnownCrossSiteTracker isResourceFromKnownCrossSiteTracker(const URL& firstParty, const URL& resource);
    void deleteAndRestrictWebsiteDataForRegistrableDomains(OptionSet<WebsiteDataType>, RegistrableDomainsToDeleteOrRestrictWebsiteDataFor&&, CompletionHandler<void(HashSet<WebCore::RegistrableDomain>&&)>&&);
    void registrableDomainsWithWebsiteData(OptionSet<WebsiteDataType>, CompletionHandler<void(HashSet<WebCore::RegistrableDomain>&&)>&&);
    bool enableResourceLoadStatisticsLogTestingEvent() const { return m_enableResourceLoadStatisticsLogTestingEvent; }
    void setResourceLoadStatisticsLogTestingEvent(bool log) { m_enableResourceLoadStatisticsLogTestingEvent = log; }
    virtual bool hasIsolatedSession(const WebCore::RegistrableDomain&) const { return false; }
    virtual void clearIsolatedSessions() { }
    NODELETE void setShouldDowngradeReferrerForTesting(bool);
    NODELETE bool shouldDowngradeReferrer() const;
    void setThirdPartyCookieBlockingMode(WebCore::ThirdPartyCookieBlockingMode);
    WebCore::ThirdPartyCookieBlockingMode thirdPartyCookieBlockingMode() const { return m_thirdPartyCookieBlockingMode; }
    void setShouldEnbleSameSiteStrictEnforcement(WebCore::SameSiteStrictEnforcementEnabled);
    void setExemptAllowlistedCookiesFromITP(bool);
    void setScriptWrittenStorageRemovalEnabled(bool, CompletionHandler<void()>&&);
    void setFirstPartyHostCNAMEDomain(String&& firstPartyHost, WebCore::RegistrableDomain&& cnameDomain);
    std::optional<WebCore::RegistrableDomain> firstPartyHostCNAMEDomain(const String& firstPartyHost);
    void setFirstPartyHostIPAddress(const String& firstPartyHost, const String& addressString);
    std::optional<WebCore::IPAddress> firstPartyHostIPAddress(const String& firstPartyHost);
    void setThirdPartyCNAMEDomainForTesting(WebCore::RegistrableDomain&& domain) { m_thirdPartyCNAMEDomainForTesting = WTF::move(domain); };
    std::optional<WebCore::RegistrableDomain> thirdPartyCNAMEDomainForTesting() const { return m_thirdPartyCNAMEDomainForTesting; }
    void setResolvedCNAMEChainForTesting(String&& host, Vector<String>&& chain);
    std::optional<Vector<String>> resolvedCNAMEChainForTesting(const String& host) const;
    void resetFirstPartyDNSData();
    void destroyResourceLoadStatistics(CompletionHandler<void()>&&);

    void requestLocalNetworkAccessPermission(WebPageProxyIdentifier, const WebCore::ClientOrigin&, WebCore::IPAddressSpace, CompletionHandler<void(WebCore::PermissionState)>&&);

    WebCore::IPAddressSpace classifyConnectionAddressSpace(const std::optional<WebCore::IPAddress>&, const URL&) const;

#if ENABLE(APP_BOUND_DOMAINS)
    virtual bool hasAppBoundSession() const { return false; }
    virtual void clearAppBoundSession() { }
#endif

    void storePrivateClickMeasurement(WebCore::PrivateClickMeasurement&&);
    virtual void donateToSKAdNetwork(WebCore::PrivateClickMeasurement&&) { }
    virtual void notifyAdAttributionKitOfSessionTermination() { }
    void handlePrivateClickMeasurementConversion(WebCore::PCM::AttributionTriggerData&&, const URL& requestURL, const WebCore::ResourceRequest& redirectRequest, String&& attributedBundleIdentifier);
    void simulatePrivateClickMeasurementConversion(int priority, int triggerData, const URL& sourceURL, const URL& destinationURL);
    void dumpPrivateClickMeasurement(CompletionHandler<void(String&&)>&&);
    void clearPrivateClickMeasurement(CompletionHandler<void()>&&);
    void clearPrivateClickMeasurementForRegistrableDomain(WebCore::RegistrableDomain&&, CompletionHandler<void()>&&);
    void setPrivateClickMeasurementOverrideTimerForTesting(bool value);
    void markAttributedPrivateClickMeasurementsAsExpiredForTesting(CompletionHandler<void()>&&);
    void setPrivateClickMeasurementTokenPublicKeyURLForTesting(URL&&);
    void setPrivateClickMeasurementTokenSignatureURLForTesting(URL&&);
    void setPrivateClickMeasurementAttributionReportURLsForTesting(URL&& sourceURL, URL&& destinationURL);
    void markPrivateClickMeasurementsAsExpiredForTesting();
    NODELETE void setPrivateClickMeasurementEphemeralMeasurementForTesting(bool);
    void setPCMFraudPreventionValuesForTesting(String&& unlinkableToken, String&& secretToken, String&& signature, String&& keyID);
    void firePrivateClickMeasurementTimerImmediatelyForTesting();
    void allowTLSCertificateChainForLocalPCMTesting(const WebCore::CertificateInfo&);
    void setPrivateClickMeasurementAppBundleIDForTesting(String&&);

    void addKeptAliveLoad(Ref<NetworkResourceLoader>&&);
    void removeKeptAliveLoad(NetworkResourceLoader&);

    struct PendingNavigationRedirect {
        ResourceLoadInfo resourceLoadInfo;
        WebCore::ResourceResponse redirectResponse;
    };
    void setPendingNavigationRedirect(WebPageProxyIdentifier, WebCore::NavigationIdentifier, PendingNavigationRedirect&&);
    std::optional<PendingNavigationRedirect> takePendingNavigationRedirect(WebPageProxyIdentifier, WebCore::NavigationIdentifier);
    void clearPendingNavigationRedirect(WebPageProxyIdentifier, WebCore::NavigationIdentifier, NetworkResourceLoadIdentifier);

    void addLoaderAwaitingWebProcessTransfer(Ref<NetworkResourceLoader>&&);
    void setParkedLoaderDestinationAndResolvePendingClaims(NetworkResourceLoadIdentifier, WebCore::ProcessIdentifier destinationWebProcess);
    void removeLoaderWaitingWebProcessTransfer(NetworkResourceLoadIdentifier);
    size_t loadersAwaitingWebProcessTransferCount() const { return m_loadersAwaitingWebProcessTransfer.size(); }

    enum class LoaderAwaitingWebProcessTransferOutcome : uint8_t {
        Success, // loader returned in claim.loader
        NotFound, // no parked loader for this identifier (legitimate fallthrough to fresh load)
        Pending, // parked loader exists, destination not yet known from UIProcess (caller should queue)
        WrongCaller, // parked loader exists, destination known, caller is not it (call site MESSAGE_CHECKs)
    };
    struct LoaderAwaitingWebProcessTransferClaim {
        RefPtr<NetworkResourceLoader> loader;
        LoaderAwaitingWebProcessTransferOutcome outcome { LoaderAwaitingWebProcessTransferOutcome::NotFound };
    };
    LoaderAwaitingWebProcessTransferClaim takeLoaderAwaitingWebProcessTransfer(NetworkResourceLoadIdentifier, WebCore::ProcessIdentifier callerWebProcess);

    // Unchecked take for the trusted in-NetworkProcess Enhanced Security return-to-sender path, where a
    // declined process swap resumes the load in the original process. There is no untrusted caller to
    // validate here (and the declined loader never had a destination recorded), so this bypasses the
    // ownership check used by the ScheduleResourceLoad IPC path above.
    RefPtr<NetworkResourceLoader> takeParkedLoaderForOriginalProcess(NetworkResourceLoadIdentifier);

    // Returns false if the per-identifier pending-claim queue is full (caller should MESSAGE_CHECK kill).
    bool queuePendingLoaderClaim(NetworkResourceLoadIdentifier, WeakPtr<NetworkConnectionToWebProcess>, NetworkResourceLoadParameters&&);

#if ENABLE(IPC_TESTING_API)
    // Insert a synthetic parked entry without a real NetworkResourceLoader. Returns false if an entry
    // for `identifier` is already parked. Used by tests to deterministically drive the bind-to-claimant
    // ownership check in takeLoaderAwaitingWebProcessTransfer.
    bool addSyntheticLoaderAwaitingWebProcessTransferForTesting(NetworkResourceLoadIdentifier, std::optional<WebCore::ProcessIdentifier> destination);
    void removeSyntheticLoaderAwaitingWebProcessTransferForTesting(NetworkResourceLoadIdentifier);
#endif

    NetworkCache::Cache* cache() LIFETIME_BOUND { return m_cache.get(); }

    NODELETE PrefetchCache& prefetchCache() LIFETIME_BOUND;
    void clearPrefetchCache() { m_prefetchCache->clear(); }

    virtual RefPtr<WebSocketTask> createWebSocketTask(WebPageProxyIdentifier, std::optional<WebCore::FrameIdentifier>, std::optional<WebCore::PageIdentifier>, NetworkSocketChannel&, const WebCore::ResourceRequest&, const String& protocol, const WebCore::ClientOrigin&, bool hadMainFrameMainResourcePrivateRelayed, bool allowPrivacyProxy, OptionSet<WebCore::AdvancedPrivacyProtections>, WebCore::StoredCredentialsPolicy, WebCore::IsInitiatedByWorker);
    virtual void removeWebSocketTask(WebSocketTask&) { }
    virtual void addWebSocketTask(WebSocketTask&) { }

    WebCore::BlobRegistryImpl& blobRegistry() LIFETIME_BOUND { return m_blobRegistry; }
    NetworkBroadcastChannelRegistry& broadcastChannelRegistry() LIFETIME_BOUND { return m_broadcastChannelRegistry; }

    unsigned testSpeedMultiplier() const { return m_testSpeedMultiplier; }
    bool allowsServerPreconnect() const { return m_allowsServerPreconnect; }
    bool shouldRunServiceWorkersOnMainThreadForTesting() const { return m_shouldRunServiceWorkersOnMainThreadForTesting; }
    std::optional<unsigned> overrideServiceWorkerRegistrationCountTestingValue() const { return m_overrideServiceWorkerRegistrationCountTestingValue; }
    bool isStaleWhileRevalidateEnabled() const { return m_isStaleWhileRevalidateEnabled; }
    bool qualifiedServerTrustDebugEnabledForTesting() const { return m_qualifiedServerTrustDebugEnabledForTesting; }

    void lowMemoryHandler(WTF::Critical);

    void removeSoftUpdateLoader(ServiceWorkerSoftUpdateLoader* loader) { m_softUpdateLoaders.remove(loader); }
    void addNavigationPreloaderTask(ServiceWorkerFetchTask&);
    NODELETE ServiceWorkerFetchTask* navigationPreloaderTaskFromFetchIdentifier(WebCore::FetchIdentifier);
    void removeNavigationPreloaderTask(ServiceWorkerFetchTask&);

    WebCore::SWServer* swServer() LIFETIME_BOUND { return m_swServer.get(); }
    WebCore::SWServer& ensureSWServer() LIFETIME_BOUND;
    void registerSWServerConnection(WebSWServerConnection&);
    void unregisterSWServerConnection(WebSWServerConnection&);

    NODELETE bool hasServiceWorkerDatabasePath() const;
    bool remoteWorkerProcessTerminationDelayEnabled() const { return valueOrDefault(m_serviceWorkerInfo).processTerminationDelayEnabled; }

    void getAllBackgroundFetchIdentifiers(CompletionHandler<void(Vector<String>&&)>&&);
    void getBackgroundFetchState(const String&, CompletionHandler<void(std::optional<BackgroundFetchState>&&)>&&);
    void abortBackgroundFetch(const String&, CompletionHandler<void()>&&);
    void pauseBackgroundFetch(const String&, CompletionHandler<void()>&&);
    void resumeBackgroundFetch(const String&, CompletionHandler<void()>&&);
    void clickBackgroundFetch(const String&, CompletionHandler<void()>&&);

    WebSharedWorkerServer* sharedWorkerServer() LIFETIME_BOUND { return const_cast<WebSharedWorkerServer*>(m_sharedWorkerServer.getIfExists()); }
    WebSharedWorkerServer& ensureSharedWorkerServer() LIFETIME_BOUND { return const_cast<WebSharedWorkerServer&>(m_sharedWorkerServer.get(*this)); }

    NetworkStorageManager& storageManager() LIFETIME_BOUND { return m_storageManager.get(); }
    void clearCacheEngine();

    NetworkLoadScheduler& networkLoadScheduler() LIFETIME_BOUND;

    PCM::ManagerInterface& privateClickMeasurement() LIFETIME_BOUND { return m_privateClickMeasurement.get(); }
    void setPrivateClickMeasurementDebugMode(bool);
    bool privateClickMeasurementDebugModeEnabled() const { return m_privateClickMeasurementDebugModeEnabled; }
    void setPrivateClickMeasurementPrivateRelayEnforcement(bool);
    bool privateClickMeasurementPrivateRelayEnforcementEnabled() const { return m_privateClickMeasurementPrivateRelayEnforcementEnabled; }

    NODELETE void setShouldSendPrivateTokenIPCForTesting(bool);
    bool shouldSendPrivateTokenIPCForTesting() const { return m_shouldSendPrivateTokenIPCForTesting; }
#if ENABLE(OPT_IN_PARTITIONED_COOKIES)
    void setOptInCookiePartitioningEnabled(bool);
#endif

#if PLATFORM(COCOA)
    AppPrivacyReportTestingData& appPrivacyReportTestingData() LIFETIME_BOUND { return m_appPrivacyReportTestingData; }
#endif

    virtual void removeNetworkWebsiteData(std::optional<WallTime>, std::optional<HashSet<WebCore::RegistrableDomain>>&&, CompletionHandler<void()>&& completionHandler) { completionHandler(); }

    virtual void dataTaskWithRequest(WebPageProxyIdentifier, WebCore::ResourceRequest&&, const std::optional<WebCore::SecurityOriginData>& topOrigin, CompletionHandler<void(DataTaskIdentifier)>&&) { }
    virtual void cancelDataTask(DataTaskIdentifier) { }
    virtual void addWebPageNetworkParameters(WebPageProxyIdentifier, WebPageNetworkParameters&&) { }
    virtual void removeWebPageNetworkParameters(WebPageProxyIdentifier) { }
    virtual size_t countNonDefaultSessionSets() const { return 0; }

    NODELETE String attributedBundleIdentifierFromPageIdentifier(WebPageProxyIdentifier) const;

#if ENABLE(NETWORK_ISSUE_REPORTING)
    void reportNetworkIssue(WebPageProxyIdentifier, const URL&);
#endif

#if ENABLE(WEB_PUSH_NOTIFICATIONS)
    NetworkNotificationManager& notificationManager() LIFETIME_BOUND { return m_notificationManager.get(); }
#endif

    const Vector<WebCore::SecurityOriginData>& mockPushSubscriptionOriginsForTesting() const LIFETIME_BOUND { return m_mockPushSubscriptionOriginsForTesting; }

#if ENABLE(INSPECTOR_NETWORK_THROTTLING)
    std::pair<std::optional<uint64_t> /* bandwidthBytesPerSecond */, Seconds /* latency */> emulatedConditions() const { return { m_emulatedBandwidthBytesPerSecond, m_emulatedLatency }; }
    void setEmulatedConditions(std::optional<uint64_t> bandwidthBytesPerSecond, Seconds latency);
#endif

#if PLATFORM(COCOA)
    virtual void clearProxyConfigData() { }
    virtual void setProxyConfigData(const Vector<std::pair<Vector<uint8_t>, std::optional<WTF::UUID>>>&) { };
#endif

    virtual bool canPrefetchDNS() const { return true; }
    virtual bool hasCompressionDictionarySupport() const { return false; }

    void setInspectionForServiceWorkersAllowed(bool);
    void setPersistedDomains(HashSet<WebCore::RegistrableDomain>&&);

    void recordHTTPSConnectionTiming(const WebCore::NetworkLoadMetrics&);
    double currentHTTPSConnectionAverageTiming() const { return m_recentHTTPSConnectionTiming.currentMovingAverage; }

    virtual bool isNetworkSessionCocoa() const { return false; }

#if ENABLE(DECLARATIVE_WEB_PUSH)
    bool isDeclarativeWebPushEnabled() const { return m_isDeclarativeWebPushEnabled; }
#endif

#if ENABLE(CONTENT_EXTENSIONS)
    WebCore::ResourceMonitorThrottlerHolder& resourceMonitorThrottler() LIFETIME_BOUND;

    void clearResourceMonitorThrottlerData(CompletionHandler<void()>&&);
#endif

#if HAVE(WEBCONTENTRESTRICTIONS_PATH_SPI)
    String webContentRestrictionsConfigurationFile() const { return m_webContentRestrictionsConfigurationFile; }
#endif

    std::optional<WTF::UUID> dataStoreIdentifier() const { return m_dataStoreIdentifier; }

protected:
    NetworkSession(const NetworkSessionCreationParameters&);

    void forwardResourceLoadStatisticsSettings();
    NODELETE WebSWOriginStore* swOriginStore() const LIFETIME_BOUND;

    // SWServerDelegate
    void softUpdate(WebCore::ServiceWorkerJobData&&, bool shouldRefreshCache, WebCore::ResourceRequest&&, CompletionHandler<void(WebCore::WorkerFetchResult&&)>&&) final;
    void createContextConnection(const WebCore::Site&, std::optional<WebCore::ProcessIdentifier>, std::optional<WebCore::ScriptExecutionContextIdentifier>, WebCore::CrossOriginEmbedderPolicyValue, CompletionHandler<void()>&&) final;
    void appBoundDomains(CompletionHandler<void(HashSet<WebCore::RegistrableDomain>&&)>&&) final;
    void addAllowedFirstPartyForCookies(WebCore::ProcessIdentifier, std::optional<WebCore::ProcessIdentifier>, WebCore::RegistrableDomain&&) final;
    RefPtr<WebCore::SWRegistrationStore> createRegistrationStore(WebCore::SWServer&) final;
    void requestBackgroundFetchPermission(const WebCore::ClientOrigin&, CompletionHandler<void(bool)>&&) final;
    RefPtr<WebCore::BackgroundFetchRecordLoader> createBackgroundFetchRecordLoader(WebCore::BackgroundFetchRecordLoaderClient&, const WebCore::BackgroundFetchRequest&, size_t responseDataSize, const WebCore::ClientOrigin&) final;
    Ref<WebCore::BackgroundFetchStore> createBackgroundFetchStore() final;

    BackgroundFetchStoreImpl& ensureBackgroundFetchStore() LIFETIME_BOUND;

    PAL::SessionID m_sessionID;
    ThreadSafeWeakHashSet<NetworkDataTask> m_dataTaskSet;
    String m_resourceLoadStatisticsDirectory;
    RefPtr<WebResourceLoadStatisticsStore> m_resourceLoadStatistics;
    ShouldIncludeLocalhost m_shouldIncludeLocalhostInResourceLoadStatistics { ShouldIncludeLocalhost::Yes };
    EnableResourceLoadStatisticsDebugMode m_enableResourceLoadStatisticsDebugMode { EnableResourceLoadStatisticsDebugMode::No };
    WebCore::RegistrableDomain m_resourceLoadStatisticsManualPrevalentResource;
    bool m_enableResourceLoadStatisticsLogTestingEvent;
    bool m_downgradeReferrer { true };
    WebCore::ThirdPartyCookieBlockingMode m_thirdPartyCookieBlockingMode { WebCore::ThirdPartyCookieBlockingMode::All };
    WebCore::SameSiteStrictEnforcementEnabled m_sameSiteStrictEnforcementEnabled { WebCore::SameSiteStrictEnforcementEnabled::No };
    WebCore::FirstPartyWebsiteDataRemovalMode m_firstPartyWebsiteDataRemovalMode { WebCore::FirstPartyWebsiteDataRemovalMode::AllButCookies };
    bool m_scriptWrittenStorageRemovalEnabled { true };
    WebCore::RegistrableDomain m_standaloneApplicationDomain;
    HashSet<WebCore::RegistrableDomain> m_persistedDomains;
    HashMap<String, WebCore::RegistrableDomain> m_firstPartyHostCNAMEDomains;
    HashMap<String, WebCore::IPAddress> m_firstPartyHostIPAddresses;
    std::optional<WebCore::RegistrableDomain> m_thirdPartyCNAMEDomainForTesting;
    HashMap<String, Vector<String>> m_resolvedCNAMEChainsForTesting;
    bool m_isStaleWhileRevalidateEnabled { false };
    const Ref<PCM::ManagerInterface> m_privateClickMeasurement;
    bool m_privateClickMeasurementDebugModeEnabled { false };
    bool m_privateClickMeasurementPrivateRelayEnforcementEnabled { false };
    std::optional<WebCore::PrivateClickMeasurement> m_ephemeralMeasurement;
    bool m_isRunningEphemeralMeasurementTest { false };

    HashSet<Ref<NetworkResourceLoader>> m_keptAliveLoads;

    class CachedNetworkResourceLoader : public RefCountedAndCanMakeWeakPtr<CachedNetworkResourceLoader> {
        WTF_MAKE_TZONE_ALLOCATED(CachedNetworkResourceLoader);
    public:
        static Ref<CachedNetworkResourceLoader> create(Ref<NetworkResourceLoader>&&);
#if ENABLE(IPC_TESTING_API)
        static Ref<CachedNetworkResourceLoader> createForTesting();
#endif
        ~CachedNetworkResourceLoader();
        RefPtr<NetworkResourceLoader> takeLoader();

        std::optional<WebCore::ProcessIdentifier> destinationWebProcess() const { return m_destinationWebProcess; }
        void setDestinationWebProcess(WebCore::ProcessIdentifier destination) { m_destinationWebProcess = destination; }

        struct PendingClaim;
        // Cap the number of pending claims to prevent the WebContent process from
        // allocating many claims in the NetworkProcess. This limit on claims covers
        // claims from all processes.
        static constexpr size_t maxPendingClaims = 4;
        bool addPendingClaim(WeakPtr<NetworkConnectionToWebProcess>, NetworkResourceLoadParameters&&);
        Vector<std::unique_ptr<PendingClaim>> takePendingClaims();

    private:
        explicit CachedNetworkResourceLoader(Ref<NetworkResourceLoader>&&);
#if ENABLE(IPC_TESTING_API)
        CachedNetworkResourceLoader();
#endif
        void expirationTimerFired();

        WebCore::Timer m_expirationTimer;
        RefPtr<NetworkResourceLoader> m_loader;
        std::optional<WebCore::ProcessIdentifier> m_destinationWebProcess;
        Vector<std::unique_ptr<PendingClaim>> m_pendingClaims;
    };
    HashMap<NetworkResourceLoadIdentifier, Ref<CachedNetworkResourceLoader>> m_loadersAwaitingWebProcessTransfer;

    using PendingNavigationRedirectKey = std::pair<WebPageProxyIdentifier, WebCore::NavigationIdentifier>;
    class CachedPendingNavigationRedirect;
    HashMap<PendingNavigationRedirectKey, std::unique_ptr<CachedPendingNavigationRedirect>> m_pendingNavigationRedirects;

    const UniqueRef<PrefetchCache> m_prefetchCache;

    bool m_isInvalidated { false };
    RefPtr<NetworkCache::Cache> m_cache;
    const RefPtr<NetworkLoadScheduler> m_networkLoadScheduler;
    WebCore::BlobRegistryImpl m_blobRegistry;
    const Ref<NetworkBroadcastChannelRegistry> m_broadcastChannelRegistry;
    unsigned m_testSpeedMultiplier { 1 };
    bool m_allowsServerPreconnect { true };
    bool m_shouldRunServiceWorkersOnMainThreadForTesting { false };
    bool m_shouldSendPrivateTokenIPCForTesting { false };
    const bool m_qualifiedServerTrustDebugEnabledForTesting { false };
    std::optional<unsigned> m_overrideServiceWorkerRegistrationCountTestingValue;
    HashSet<Ref<ServiceWorkerSoftUpdateLoader>> m_softUpdateLoaders;
    HashMap<WebCore::FetchIdentifier, WeakRef<ServiceWorkerFetchTask>> m_navigationPreloaders;

    struct ServiceWorkerInfo {
        String databasePath;
        bool processTerminationDelayEnabled { true };
    };
    std::optional<ServiceWorkerInfo> m_serviceWorkerInfo;
    RefPtr<WebCore::SWServer> m_swServer;
    const RefPtr<BackgroundFetchStoreImpl> m_backgroundFetchStore;
    bool m_inspectionForServiceWorkersAllowed { true };
    const LazyUniqueRef<NetworkSession, WebSharedWorkerServer> m_sharedWorkerServer;

    struct RecentHTTPSConnectionTiming {
        static constexpr unsigned maxEntries { 25 };
        Deque<Seconds, maxEntries> recentConnectionTimings;
        double currentMovingAverage { 0 };
    } m_recentHTTPSConnectionTiming;

    const Ref<NetworkStorageManager> m_storageManager;
    String m_cacheStorageDirectory;

#if PLATFORM(COCOA)
    AppPrivacyReportTestingData m_appPrivacyReportTestingData;
#endif

    HashMap<WebPageProxyIdentifier, String> m_attributedBundleIdentifierFromPageIdentifiers;

    void setIPAddressSpaceOverridesForTesting(const String&);

    struct IPAddressSpaceOverrideForTesting {
        WebCore::IPAddress address;
        uint16_t port;
        WebCore::IPAddressSpace space;
    };
    Vector<IPAddressSpaceOverrideForTesting> m_ipAddressSpaceOverridesForTesting;

    Vector<WebCore::SecurityOriginData> m_mockPushSubscriptionOriginsForTesting;
#if ENABLE(WEB_PUSH_NOTIFICATIONS)
    const Ref<NetworkNotificationManager> m_notificationManager;
#endif
#if ENABLE(INSPECTOR_NETWORK_THROTTLING)
    std::optional<uint64_t> m_emulatedBandwidthBytesPerSecond;
    Seconds m_emulatedLatency;
#endif
#if ENABLE(DECLARATIVE_WEB_PUSH)
    bool m_isDeclarativeWebPushEnabled { false };
#endif
#if ENABLE(CONTENT_EXTENSIONS)
    const RefPtr<WebCore::ResourceMonitorThrottlerHolder> m_resourceMonitorThrottler;
    String m_resourceMonitorThrottlerDirectory;
#endif
#if HAVE(WEBCONTENTRESTRICTIONS_PATH_SPI)
    String m_webContentRestrictionsConfigurationFile;
#endif
    Markable<WTF::UUID> m_dataStoreIdentifier;
};

} // namespace WebKit
