/*
 * Copyright (C) 2012-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2018 Sony Interactive Entertainment Inc.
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
#include "NetworkProcess.h"

#include "ArgumentCoders.h"
#include "Attachment.h"
#include "AuthenticationManager.h"
#include "AuxiliaryProcessMessages.h"
#include "BackgroundFetchState.h"
#include "DidFilterKnownLinkDecoration.h"
#include "Download.h"
#include "DownloadProxyMessages.h"
#include "FormDataReference.h"
#include "ITPThirdPartyData.h"
#if ENABLE(LEGACY_CUSTOM_PROTOCOL_MANAGER)
#include "LegacyCustomProtocolManager.h"
#endif
#include "LoadedWebArchive.h"
#include "Logging.h"
#include "NetworkConnectionToWebProcess.h"
#include "NetworkContentRuleListManagerMessages.h"
#include "NetworkLoad.h"
#include "NetworkLoadScheduler.h"
#include "NetworkOriginAccessPatterns.h"
#include "NetworkProcessConnectionParameters.h"
#include "NetworkProcessCreationParameters.h"
#include "NetworkProcessPlatformStrategies.h"
#include "NetworkProcessProxyMessages.h"
#include "NetworkResourceLoader.h"
#include "NetworkScriptSourceProfiler.h"
#include "NetworkSession.h"
#include "NetworkSessionCreationParameters.h"
#include "NetworkStorageManager.h"
#include "NetworkStorageSession.h"
#include "PreconnectTask.h"
#include "PrivateClickMeasurementPersistentStore.h"
#include "ProcessAssertion.h"
#include "RTCDataChannelRemoteManagerProxy.h"
#include "RemoteWorkerType.h"
#include "ResourceLoadStatisticsStore.h"
#include "ShouldGrandfatherStatistics.h"
#include "StorageAccessStatus.h"
#include "WebCookieManager.h"
#include "WebPageProxyMessages.h"
#include "WebProcessPoolMessages.h"
#include "WebPushMessage.h"
#include "WebResourceLoadStatisticsStore.h"
#include "WebSharedWorkerServer.h"
#include "WebsiteDataFetchOption.h"
#include "WebsiteDataStore.h"
#include "WebsiteDataStoreParameters.h"
#include "WebsiteDataType.h"
#include <WebCore/ClientOrigin.h>
#include <WebCore/ContentFilterUnblockHandler.h>
#include <WebCore/CookieJar.h>
#include <WebCore/CrossOriginPreflightResultCache.h>
#include <WebCore/DNS.h>
#include <WebCore/DeprecatedGlobalSettings.h>
#include <WebCore/DiagnosticLoggingClient.h>
#include <WebCore/HTTPCookieAcceptPolicy.h>
#include <WebCore/LegacySchemeRegistry.h>
#include <WebCore/LogInitialization.h>
#include <WebCore/MIMETypeRegistry.h>
#include <WebCore/NetworkStateNotifier.h>
#include <WebCore/NotificationData.h>
#include <WebCore/NotificationResources.h>
#include <WebCore/RegistrableDomain.h>
#include <WebCore/ResourceRequest.h>
#include <WebCore/SQLiteDatabase.h>
#include <WebCore/SWServer.h>
#include <WebCore/SecurityOrigin.h>
#include <WebCore/SecurityOriginData.h>
#include <WebCore/SecurityPolicy.h>
#include <WebCore/StorageAccessQuirks.h>
#include <WebCore/UserContentURLPattern.h>
#include <algorithm>
#include <wtf/Borrow.h>
#include <wtf/CallbackAggregator.h>
#include <wtf/CryptographicallyRandomNumber.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/OptionSet.h>
#include <wtf/ProcessPrivilege.h>
#include <wtf/RunLoop.h>
#include <wtf/RuntimeApplicationChecks.h>
#include <wtf/SafeStrerror.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/UUID.h>
#include <wtf/UniqueRef.h>
#include <wtf/WTFProcess.h>
#include <wtf/text/AtomString.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/TextStream.h>

#if ENABLE(SEC_ITEM_SHIM)
#include "SecItemShim.h"
#endif

#include "NetworkCache.h"
#include "NetworkCacheCoders.h"

#if PLATFORM(COCOA)
#include "CookieStorageUtilsCF.h"
#include "LaunchServicesDatabaseObserver.h"
#include "NetworkSessionCocoa.h"
#include "PathsBlockedForSandboxExtensions.h"
#include <wtf/cocoa/AuditToken.h>
#include <wtf/cocoa/Entitlements.h>
#include <wtf/spi/darwin/SandboxSPI.h>
#endif

#if USE(SOUP)
#include "NetworkSessionSoup.h"
#include <WebCore/SoupNetworkSession.h>
#endif

#if USE(CURL)
#include <WebCore/CurlContext.h>
#endif

#if HAVE(WEBCONTENTRESTRICTIONS)
#include <WebCore/MockParentalControlsURLFilter.h>
#include <WebCore/ParentalControlsURLFilter.h>
#endif

#if HAVE(ENHANCED_SECURITY_LINKS)
#include "EnhancedSecurityLinkUtilities.h"
#endif

#if HAVE(SECURITY_OVERRIDES)
#include "SecurityOverridesObserver.h"
#endif

namespace WebKit {
using namespace WebCore;

static void callExitSoon(IPC::Connection*)
{
    // If the connection has been closed and we haven't responded in the main thread for 10 seconds
    // the process will exit forcibly.
    auto watchdogDelay = 10_s;

    WorkQueue::create("com.apple.WebKit.NetworkProcess.WatchDogQueue"_s)->dispatchAfter(watchdogDelay, [] {
        // We use _exit here since the watchdog callback is called from another thread and we don't want
        // global destructors or atexit handlers to be called from this thread while the main thread is busy
        // doing its thing.
        RELEASE_LOG_ERROR(IPC, "Exiting process early due to unacknowledged closed-connection");
        terminateProcess(EXIT_FAILURE);
    });
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(NetworkProcess);

SUPPRESS_NODELETE NetworkProcess& NetworkProcess::singleton()
{
    static NeverDestroyed<Ref<NetworkProcess>> networkProcess = adoptRef(*new NetworkProcess);
    return networkProcess.get().get();
}

NetworkProcess::NetworkProcess()
    : m_downloadManager(*this)
#if HAVE(LSDATABASECONTEXT)
    , m_launchServicesDatabaseObserver(LaunchServicesDatabaseObserver::create())
#endif
#if ENABLE(CONTENT_EXTENSIONS)
    , m_networkContentRuleListManager(*this)
#endif
#if USE(RUNNINGBOARD)
    , m_webSQLiteDatabaseTracker(WebSQLiteDatabaseTracker::create([weakThis = WeakPtr { *this }](bool isHoldingLockedFiles) {
        if (RefPtr protectedThis = weakThis.get())
            protectedThis->setIsHoldingLockedFiles(isHoldingLockedFiles);
    }))
#endif
{
    NetworkProcessPlatformStrategies::initialize();

    addSupplementWithoutRefCountedCheck<AuthenticationManager>();
    addSupplementWithoutRefCountedCheck<WebCookieManager>();
#if ENABLE(LEGACY_CUSTOM_PROTOCOL_MANAGER)
    addSupplementWithoutRefCountedCheck<LegacyCustomProtocolManager>();
#endif

    NetworkStateNotifier::singleton().addListener([weakThis = WeakPtr { *this }](bool isOnLine) {
        if (!weakThis)
            return;
        for (Ref webProcessConnection : borrow(weakThis->m_webProcessConnections).values())
            webProcessConnection->setOnLineState(isOnLine);
    });
#if PLATFORM(MAC)
    NetworkStateNotifier::singleton().setProxyChangeListener([weakThis = WeakPtr { *this }] {
        if (RefPtr protectedThis = weakThis)
            protectedThis->systemProxySettingsChanged();
    });
#endif
}

NetworkProcess::~NetworkProcess() = default;

// https://fetch.spec.whatwg.org/#get-the-available-deferred-fetch-quota
static constexpr uint64_t maximumDeferredFetchQuota = 640 * 1024;
static constexpr uint64_t deferredFetchQuotaReservedForMinimal = 128 * 1024;
static constexpr uint64_t normalDeferredFetchQuotaPool = maximumDeferredFetchQuota - deferredFetchQuotaReservedForMinimal;
static constexpr uint64_t normalDeferredFetchReservation = 64 * 1024;
static constexpr uint64_t minimalDeferredFetchReservation = 8 * 1024;
static constexpr uint64_t perRequestOriginDeferredFetchQuota = 64 * 1024;

std::pair<std::optional<WebCore::DeferredFetchIdentifier>, uint64_t> NetworkProcess::reserveDeferredFetchQuota(WebPageProxyIdentifier pageIdentifier, FrameIdentifier controlFrameIdentifier, const SecurityOriginData& reportingOrigin, uint64_t maximumQuota, bool isTopLevelControlFrame, uint64_t requestedBytes)
{
    if (!maximumQuota)
        return { std::nullopt, 0 };

    auto& page = m_deferredFetchQuotas.ensure(pageIdentifier, [] {
        return DeferredFetchPageQuota { };
    }).iterator->value;

    // FIXME: The spec reserves a container's quota when the container navigates, and frees
    // it on a same-origin or away navigation. We reserve on the first fetchLater() call from
    // a control frame instead, so a container that never calls fetchLater() does not consume
    // its parent's quota.
    auto controlFrameIterator = page.controlFrames.find(controlFrameIdentifier);
    if (controlFrameIterator == page.controlFrames.end()) {
        // The control frame has no reservation yet, so take one from the pool its policy
        // entitles it to. A container that cannot be given its full reservation gets
        // nothing, which is also what caps the minimal pool at sixteen containers.
        DeferredFetchControlFrameQuota reservation;
        reservation.isTopLevel = isTopLevelControlFrame;
        if (isTopLevelControlFrame) {
            reservation.reservedBytes = std::min(maximumQuota, normalDeferredFetchQuotaPool);
            if (maximumQuota > normalDeferredFetchQuotaPool) {
                // deferred-fetch-minimal is disallowed, so nothing needs setting aside for
                // containers and the whole 640 KiB is available here.
                reservation.reservedBytes = std::min(maximumQuota, maximumDeferredFetchQuota - page.minimalPoolBytesReserved);
            }
        } else if (maximumQuota >= normalDeferredFetchReservation) {
            if (page.normalPoolBytesReserved + normalDeferredFetchReservation > normalDeferredFetchQuotaPool)
                return { std::nullopt, 0 };
            reservation.reservedBytes = normalDeferredFetchReservation;
            page.normalPoolBytesReserved += normalDeferredFetchReservation;
        } else {
            if (page.minimalPoolBytesReserved + minimalDeferredFetchReservation > deferredFetchQuotaReservedForMinimal)
                return { std::nullopt, 0 };
            reservation.reservedBytes = minimalDeferredFetchReservation;
            reservation.isMinimal = true;
            page.minimalPoolBytesReserved += minimalDeferredFetchReservation;
        }
        controlFrameIterator = page.controlFrames.add(controlFrameIdentifier, WTF::move(reservation)).iterator;
    }

    auto& controlFrame = controlFrameIterator->value;
    // The top-level control frame draws from whatever the containers have not reserved.
    auto reservedBytes = controlFrame.reservedBytes;
    if (isTopLevelControlFrame) {
        reservedBytes = reservedBytes > page.normalPoolBytesReserved ? reservedBytes - page.normalPoolBytesReserved : 0;
        reservedBytes = std::min(reservedBytes, maximumQuota);
    }

    auto originBytesUsed = controlFrame.bytesUsedByOrigin.get(reportingOrigin);
    auto availableForOrigin = originBytesUsed >= perRequestOriginDeferredFetchQuota ? 0 : perRequestOriginDeferredFetchQuota - originBytesUsed;
    auto availableInReservation = controlFrame.totalBytesUsed >= reservedBytes ? 0 : reservedBytes - controlFrame.totalBytesUsed;
    auto availableBytes = std::min(availableForOrigin, availableInReservation);
    if (requestedBytes > availableBytes) {
        releaseDeferredFetchControlFrameIfUnused(pageIdentifier, controlFrameIdentifier);
        return { std::nullopt, availableBytes };
    }

    auto identifier = WebCore::DeferredFetchIdentifier::generate();
    controlFrame.bytesUsedByOrigin.add(reportingOrigin, 0).iterator->value += requestedBytes;
    controlFrame.totalBytesUsed += requestedBytes;
    m_deferredFetchQuotaReservations.add(identifier, DeferredFetchQuotaReservation { pageIdentifier, controlFrameIdentifier, reportingOrigin, requestedBytes });
    return { identifier, availableBytes };
}

void NetworkProcess::releaseDeferredFetchControlFrameIfUnused(WebPageProxyIdentifier pageIdentifier, FrameIdentifier controlFrameIdentifier)
{
    auto pageIterator = m_deferredFetchQuotas.find(pageIdentifier);
    if (pageIterator == m_deferredFetchQuotas.end())
        return;

    auto& page = pageIterator->value;
    auto controlFrameIterator = page.controlFrames.find(controlFrameIdentifier);
    if (controlFrameIterator == page.controlFrames.end() || controlFrameIterator->value.totalBytesUsed)
        return;

    // Only a container took its reservation from one of the pools. The top-level control
    // frame draws from what the containers have left, so it has nothing to give back.
    auto& controlFrame = controlFrameIterator->value;
    if (controlFrame.isMinimal) {
        RELEASE_ASSERT(page.minimalPoolBytesReserved >= controlFrame.reservedBytes);
        page.minimalPoolBytesReserved -= controlFrame.reservedBytes;
    } else if (!controlFrame.isTopLevel) {
        RELEASE_ASSERT(page.normalPoolBytesReserved >= controlFrame.reservedBytes);
        page.normalPoolBytesReserved -= controlFrame.reservedBytes;
    }
    page.controlFrames.remove(controlFrameIterator);

    if (page.controlFrames.isEmpty())
        m_deferredFetchQuotas.remove(pageIterator);
}

void NetworkProcess::releaseDeferredFetchQuota(WebCore::DeferredFetchIdentifier identifier)
{
    auto takenReservation = m_deferredFetchQuotaReservations.takeOptional(identifier);
    if (!takenReservation)
        return;
    auto reservation = WTF::move(*takenReservation);

    {
        Borrow deferredFetchQuotas { m_deferredFetchQuotas };
        auto pageIterator = deferredFetchQuotas->find(reservation.pageIdentifier);
        if (pageIterator == deferredFetchQuotas->end())
            return;

        Borrow controlFrames { pageIterator->value.controlFrames };
        auto controlFrameIterator = controlFrames->find(reservation.controlFrameIdentifier);
        if (controlFrameIterator == controlFrames->end())
            return;

        auto& controlFrame = controlFrameIterator->value;
        auto originIterator = controlFrame.bytesUsedByOrigin.find(reservation.reportingOrigin);
        if (originIterator != controlFrame.bytesUsedByOrigin.end()) {
            RELEASE_ASSERT(originIterator->value >= reservation.bytes);
            originIterator->value -= reservation.bytes;
            if (!originIterator->value)
                controlFrame.bytesUsedByOrigin.remove(originIterator);
        }
        RELEASE_ASSERT(controlFrame.totalBytesUsed >= reservation.bytes);
        controlFrame.totalBytesUsed -= reservation.bytes;
    }

    releaseDeferredFetchControlFrameIfUnused(reservation.pageIdentifier, reservation.controlFrameIdentifier);
}

AuthenticationManager& NetworkProcess::authenticationManager() LIFETIME_BOUND
{
    return *supplement<AuthenticationManager>();
}

DownloadManager& NetworkProcess::downloadManager() LIFETIME_BOUND
{
    return m_downloadManager;
}

void NetworkProcess::removeNetworkConnectionToWebProcess(NetworkConnectionToWebProcess& connection)
{
    RELEASE_LOG(Process, "%p - NetworkProcess::removeNetworkConnectionToWebProcess: Removing process %" PRIu64, this, connection.webProcessIdentifier().toUInt64());
    ASSERT(m_webProcessConnections.contains(connection.webProcessIdentifier()));
    m_webProcessConnections.remove(connection.webProcessIdentifier());
    m_allowedFirstPartiesForCookies.remove(connection.webProcessIdentifier());
    m_allowedWebPageProxyIdentifiers.remove(connection.webProcessIdentifier());
    m_authorizedDownloads.removeIf([webProcessIdentifier = connection.webProcessIdentifier()] (auto& entry) {
        return entry.value == webProcessIdentifier;
    });
    auto completionHandlers = m_webProcessConnectionCloseHandlers.take(connection.webProcessIdentifier());
    for (auto& completionHandler : borrow(completionHandlers))
        completionHandler();
}

bool NetworkProcess::shouldTerminate()
{
    // Network process keeps session cookies and credentials, so it should never terminate (as long as UI process connection is alive).
    return false;
}

bool NetworkProcess::dispatchMessage(IPC::Connection& connection, IPC::Decoder& decoder)
{
#if ENABLE(CONTENT_EXTENSIONS)
    if (decoder.messageReceiverName() == Messages::NetworkContentRuleListManager::messageReceiverName()) {
        protect(networkContentRuleListManager())->didReceiveMessage(connection, decoder);
        return true;
    }
#endif
    return false;
}

void NetworkProcess::stopRunLoopIfNecessary()
{
    if (m_didSyncCookiesForClose && m_closingStorageManagers.isEmpty())
        stopRunLoop();
}

void NetworkProcess::didClose(IPC::Connection&)
{
    ASSERT(RunLoop::isMain());

    auto callbackAggregator = CallbackAggregator::create([protectedThis = Ref { *this }] {
        ASSERT(RunLoop::isMain());
        protectedThis->m_didSyncCookiesForClose = true;
        protectedThis->stopRunLoopIfNecessary();
    });

    forEachNetworkSession([protectedThis = Ref { *this }, callbackAggregator = WTF::move(callbackAggregator)](auto& session) {
        protectedThis->platformFlushCookies(session.sessionID(), [callbackAggregator] { });
        session.storageManager().syncLocalStorage([callbackAggregator] { });
        session.notifyAdAttributionKitOfSessionTermination();
    });

#if PLATFORM(COCOA)
    if (m_mediaStreamingActivitityToken != NOTIFY_TOKEN_INVALID)
        notify_cancel(m_mediaStreamingActivitityToken);
#endif
}

void NetworkProcess::didCreateDownload()
{
    disableTermination();
}

void NetworkProcess::didDestroyDownload()
{
    enableTermination();
}

IPC::Connection* NetworkProcess::downloadProxyConnection()
{
    return parentProcessConnection();
}

AuthenticationManager& NetworkProcess::downloadsAuthenticationManager()
{
    return authenticationManager();
}

void NetworkProcess::lowMemoryHandler(Critical critical)
{
    if (m_suppressMemoryPressureHandler)
        return;

    WTF::releaseFastMallocFreeMemory();

    forEachNetworkSession([critical](auto& session) {
        session.lowMemoryHandler(critical);
    });
}

void NetworkProcess::initializeNetworkProcess(NetworkProcessCreationParameters&& parameters, CompletionHandler<void()>&& completionHandler)
{
    CompletionHandlerCallingScope callCompletionHandler(WTF::move(completionHandler));

    applyProcessCreationParameters(WTF::move(parameters.auxiliaryProcessParameters));
    SecurityFlags::Storage::update(WTF::move(parameters.securityFlags));
#if HAVE(SEC_KEY_PROXY)
    WTF::setProcessPrivileges({ ProcessPrivilege::CanAccessRawCookies });
#else
    WTF::setProcessPrivileges({ ProcessPrivilege::CanAccessRawCookies, ProcessPrivilege::CanAccessCredentials });
#endif
    WebCore::SQLiteDatabase::useFastMalloc();
    NetworkStorageSession::permitProcessToUseCookieAPI(true);
    platformInitializeNetworkProcess(parameters);

    WTF::Thread::setCurrentThreadIsUserInitiated();

    m_suppressMemoryPressureHandler = parameters.shouldSuppressMemoryPressureHandler;
    if (!m_suppressMemoryPressureHandler) {
        auto& memoryPressureHandler = MemoryPressureHandler::singleton();
        memoryPressureHandler.setLowMemoryHandler([weakThis = WeakPtr { *this }] (Critical critical, Synchronous) {
            if (RefPtr process = weakThis.get())
                process->lowMemoryHandler(critical);
        });
        memoryPressureHandler.install();
    }

    setCacheModel(parameters.cacheModel);

    setPrivateClickMeasurementEnabled(parameters.enablePrivateClickMeasurement);
#if HAVE(ENHANCED_SECURITY_LINKS)
    setIsEnhancedSecurityLinksEnabled(parameters.enableEnhancedSecurityLinks);
#endif
    m_ftpEnabled = parameters.ftpEnabled;

    for (auto& [processIdentifier, paths] : borrow(parameters.allowedFilePaths))
        allowFilesAccessFromWebProcess(processIdentifier, paths, [] { });

    for (auto& supplement : borrow(m_supplements).values())
        supplement->initialize(parameters);

    for (auto& scheme : borrow(parameters.urlSchemesRegisteredAsSecure))
        registerURLSchemeAsSecure(scheme);

    for (auto& scheme : borrow(parameters.urlSchemesRegisteredAsBypassingContentSecurityPolicy))
        registerURLSchemeAsBypassingContentSecurityPolicy(scheme);

    for (auto& scheme : borrow(parameters.urlSchemesRegisteredAsLocal))
        registerURLSchemeAsLocal(scheme);

#if ENABLE(ALL_LEGACY_REGISTERED_SPECIAL_URL_SCHEMES)
    for (auto& scheme : borrow(parameters.urlSchemesRegisteredAsNoAccess))
        registerURLSchemeAsNoAccess(scheme);
#endif
    
    for (auto&& websiteDataStoreParameters : borrow(parameters.websiteDataStoreParameters))
        addWebsiteDataStore(WTF::move(websiteDataStoreParameters));

    m_localhostAliasesForTesting = WTF::move(parameters.localhostAliasesForTesting);

    updateStorageAccessPromptQuirks(WTF::move(parameters.storageAccessPromptQuirksData));

    if (parameters.defaultRequestTimeoutInterval)
        setDefaultRequestTimeoutInterval(*parameters.defaultRequestTimeoutInterval);

#if HAVE(SECURITY_OVERRIDES)
    if (parameters.enableSecurityOverrides)
        m_securityOverridesObserver = makeUnique<SecurityOverridesObserver>(*this);
    else {
        RELEASE_LOG(Process, "Setting sandbox state flag to block Security Overrides access");
        if (auto auditTokenForSelf = WTF::auditTokenForSelf()) {
            if (!sandbox_enable_state_flag("BlockSecurityOverrides", *auditTokenForSelf)) {
                RELEASE_LOG_ERROR(Process, "Unable to set sandbox state flag to block Security Overrides");
                CRASH_WITH_INFO();
            }
        } else {
            RELEASE_LOG_ERROR(Process, "Unable to get audit token to block Security Overrides access");
            CRASH_WITH_INFO();
        }
    }
#endif

    RELEASE_LOG(Process, "%p - NetworkProcess::initializeNetworkProcess: Presenting processPID=%d", this, legacyPresentingApplicationPID());
}

const IPC::MessageTable& NetworkProcess::messageTable() const
{
    return IPC::networkProcessMessageTable();
}

void NetworkProcess::initializeConnection(IPC::Connection* connection)
{
    AuxiliaryProcess::initializeConnection(connection);

    // We give a chance for didClose() to get called on the main thread but forcefully call _exit() after a delay
    // in case the main thread is unresponsive or didClose() takes too long.
    connection->setDidCloseOnConnectionWorkQueueCallback(callExitSoon);

    for (auto& supplement : borrow(m_supplements).values())
        supplement->initializeConnection(connection);

#if HAVE(LSDATABASECONTEXT)
    m_launchServicesDatabaseObserver->initializeConnection(connection);
#endif
}

void NetworkProcess::createNetworkConnectionToWebProcess(ProcessIdentifier identifier, PAL::SessionID sessionID, NetworkProcessConnectionParameters&& parameters, CompletionHandler<void(std::optional<IPC::Connection::Handle>&&, HTTPCookieAcceptPolicy)>&& completionHandler)
{
    RELEASE_LOG(Process, "%p - NetworkProcess::createNetworkConnectionToWebProcess: Create connection for web process core identifier %" PRIu64, this, identifier.toUInt64());
    auto connectionIdentifiers = IPC::Connection::createConnectionIdentifierPair();
    if (!connectionIdentifiers) {
        completionHandler({ }, HTTPCookieAcceptPolicy::Never);
        return;
    }

    auto& allowedFirstParties = m_allowedFirstPartiesForCookies.ensure(identifier, [&] {
        return AllowedFirstParties { parameters.loadedWebArchive, { }, { } };
    }).iterator->value;
    if (parameters.loadedWebArchive == LoadedWebArchive::Yes)
        allowedFirstParties.loadedWebArchive = LoadedWebArchive::Yes;
    for (auto& site : parameters.allowedFirstPartiesForCookies) {
        allowedFirstParties.domains.add(site.domain());
        allowedFirstParties.sites.add(site);
    }

    auto newConnection = NetworkConnectionToWebProcess::create(identifier, sessionID, WTF::move(parameters), WTF::move(connectionIdentifiers->server));
    Ref connection = newConnection;

    ASSERT(!m_webProcessConnections.contains(identifier));
    m_webProcessConnections.add(identifier, WTF::move(newConnection));

    for (auto& path : m_pendingAllowedFilePathsByProcess.take(identifier))
        connection->allowAccessToFile(path);

    CheckedPtr storage = storageSession(sessionID);

    RELEASE_LOG(Process, "%p - NetworkProcess::createNetworkConnectionToWebProcess: Finished creating connection for web process core identifier %" PRIu64 ", notifying the UI process", this, identifier.toUInt64());

    completionHandler(WTF::move(connectionIdentifiers->client), storage ? storage->cookieAcceptPolicy() : HTTPCookieAcceptPolicy::Never);

    RELEASE_LOG(Process, "%p - NetworkProcess::createNetworkConnectionToWebProcess: Handed off connect for web process core identifier %" PRIu64 " to the UI process", this, identifier.toUInt64());

    connection->setOnLineState(NetworkStateNotifier::singleton().onLine());

#if ENABLE(IPC_TESTING_API)
    if (parameters.ignoreInvalidMessageForTesting)
        connection->connection().setIgnoreInvalidMessageForTesting();
#endif

    m_pagesWithRelaxedThirdPartyCookieBlocking.addAll(parameters.pagesWithRelaxedThirdPartyCookieBlocking);

    for (auto pageID : borrow(parameters.allowedWebPageProxyIdentifiers))
        addAllowedWebPageProxyIdentifier(identifier, pageID, [] { });

    // Apply CORS-disabling patterns supplied by the UIProcess at connection-creation time. This covers the case
    // where _corsDisablingPatterns was set on a WebPageProxy before the NetworkProcess was launched, so no
    // SetCORSDisablingPatternsForPage IPC could reach this process.
    for (auto& [pageIdentifier, patterns] : borrow(parameters.corsDisablingPatternsPerPage))
        setCORSDisablingPatternsForPage(identifier, pageIdentifier, WTF::move(patterns));

    if (CheckedPtr session = networkSession(sessionID)) {
        std::optional<HashSet<WebCore::RegistrableDomain>> allowedSites = HashSet<WebCore::RegistrableDomain> { };
        {
            Borrow allowedFirstPartiesForCookies { m_allowedFirstPartiesForCookies };
            auto iter = allowedFirstPartiesForCookies->find(identifier);
            if (iter != allowedFirstPartiesForCookies->end()) {
                if (iter->value.loadedWebArchive == LoadedWebArchive::Yes)
                    allowedSites = std::nullopt; // All sites.
                else
                    allowedSites = iter->value.domains;
            }
        }
        session->storageManager().startReceivingMessageFromConnection(connection->connection(), WTF::move(allowedSites), connection->sharedPreferencesForWebProcessValue());
    }
}

void NetworkProcess::sharedPreferencesForWebProcessDidChange(WebCore::ProcessIdentifier identifier, SharedPreferencesForWebProcess&& sharedPreferences, CompletionHandler<void()>&& completionHandler)
{
    if (RefPtr connection = m_webProcessConnections.get(identifier))
        connection->updateSharedPreferencesForWebProcess(WTF::move(sharedPreferences));
    completionHandler();
}

void NetworkProcess::securityFlagsDidChange(SecurityFlags::Storage&& securityFlags)
{
    SecurityFlags::Storage::update(WTF::move(securityFlags));
}

void NetworkProcess::isSecurityFlagEnabledForTesting(const String& flagName, CompletionHandler<void(std::optional<bool>)>&& completionHandler)
{
    completionHandler(securityFlags().isFlagEnabledNamedForTesting(flagName));
}

#if HAVE(SECURITY_OVERRIDES) && defined(ENGINEERING_BUILD) && ENGINEERING_BUILD
void NetworkProcess::setSecurityOverridesForTesting(std::optional<HashMap<String, String>>&& overrides, CompletionHandler<void()>&& completionHandler)
{
    assertIsMainRunLoop();

    if (CheckedPtr observer = m_securityOverridesObserver)
        observer->setOverridesForTesting(WTF::move(overrides));
    completionHandler();
}
#endif

void NetworkProcess::addAllowedFirstPartyForCookies(WebCore::ProcessIdentifier processIdentifier, WebCore::Site&& firstPartyForCookies, LoadedWebArchive loadedWebArchive, CompletionHandler<void()>&& completionHandler)
{
    // Record every site that has a real scheme. Site::isEmpty() is not the test to use here: it reports the
    // registrable domain, which RegistrableDomain sets to "nullOrigin" for any empty host, so it is true for a
    // file: or custom-scheme first party as well as for an opaque one. Site::protocol() is empty only for the
    // invalidProtocol sentinel an opaque origin collapses to, which is the one case worth dropping.
    if (!firstPartyForCookies.protocol().isEmpty()) {
        m_allowedFirstPartiesForCookies.ensure(processIdentifier, [] {
            return AllowedFirstParties { };
        }).iterator->value.sites.add(firstPartyForCookies);
    }

    addAllowedFirstPartyDomainForCookies(processIdentifier, WebCore::RegistrableDomain { firstPartyForCookies.domain() }, loadedWebArchive, WTF::move(completionHandler));
}

void NetworkProcess::addAllowedFirstPartyDomainForCookies(WebCore::ProcessIdentifier processIdentifier, WebCore::RegistrableDomain&& firstPartyForCookies, LoadedWebArchive loadedWebArchive, CompletionHandler<void()>&& completionHandler)
{
    if (firstPartyForCookies.string().isNull())
        return completionHandler();

    auto& allowedFirstParties = m_allowedFirstPartiesForCookies.ensure(processIdentifier, [] {
        return AllowedFirstParties { };
    }).iterator->value;
    auto& currentLoadedWebArchive = allowedFirstParties.loadedWebArchive;
    auto& currentDomains = allowedFirstParties.domains;

    auto updateConnectionAllowedSitesForStorage = [&](auto& allowedSites) {
        RefPtr webProcessConnection = m_webProcessConnections.get(processIdentifier);
        if (!webProcessConnection)
            return;
        forEachNetworkSession([connection = webProcessConnection->connection().uniqueID(), allowedSites](auto& session) mutable {
            auto allowedSitesCopy { allowedSites };
            session.storageManager().updateAllowedSitesForConnection(connection, WTF::move(allowedSitesCopy));
        });
    };
    auto addResult = currentDomains.add(WTF::move(firstPartyForCookies));
    if (currentLoadedWebArchive == LoadedWebArchive::No && loadedWebArchive == LoadedWebArchive::Yes) {
        currentLoadedWebArchive = LoadedWebArchive::Yes;
        updateConnectionAllowedSitesForStorage(std::nullopt); // All sites.
    } else if (currentLoadedWebArchive == LoadedWebArchive::No && addResult.isNewEntry)
        updateConnectionAllowedSitesForStorage(currentDomains);

    completionHandler();
}

bool NetworkProcess::allowsFirstPartyForCookies(WebCore::ProcessIdentifier processIdentifier, const URL& firstParty)
{
    return allowsFirstPartyForCookies(processIdentifier, RegistrableDomain { firstParty });
}

// This returns false only if the web process is not permitted to use the domain, which is a security violation.
// An empty domain (such as about:blank) is permitted, but cookie use with it is disallowed.
bool NetworkProcess::allowsFirstPartyForCookies(WebCore::ProcessIdentifier processIdentifier, const RegistrableDomain& firstPartyDomain)
{
    if (firstPartyDomain.isEmpty())
        return true;

    Borrow allowedFirstPartiesForCookies { m_allowedFirstPartiesForCookies };
    auto iterator = allowedFirstPartiesForCookies->find(processIdentifier);
    if (iterator == allowedFirstPartiesForCookies->end()) {
        ASSERT_NOT_REACHED();
        return false;
    }

    if (iterator->value.loadedWebArchive == LoadedWebArchive::Yes)
        return true;

    auto& set = iterator->value.domains;
    return set.contains(firstPartyDomain);
}

bool NetworkProcess::hostsDomain(WebCore::ProcessIdentifier processIdentifier, const RegistrableDomain& domain) const
{
    RefPtr connection = webProcessConnection(processIdentifier);
    return connection && connection->hostsDomain(domain);
}

// Dropped when the connection does not exist yet: NetworkProcessConnectionParameters carries the current value.
void NetworkProcess::setHostedDomains(WebCore::ProcessIdentifier processIdentifier, std::optional<HashSet<WebCore::RegistrableDomain>>&& domains)
{
    if (RefPtr connection = webProcessConnection(processIdentifier))
        connection->setHostedDomains(WTF::move(domains));
}

std::optional<size_t> NetworkProcess::allowedFirstPartyDomainCountForLogging(WebCore::ProcessIdentifier processIdentifier) const
{
    auto iterator = m_allowedFirstPartiesForCookies.find(processIdentifier);
    if (iterator == m_allowedFirstPartiesForCookies.end())
        return std::nullopt;
    return iterator->value.domains.size();
}

bool NetworkProcess::allowsFirstPartySite(WebCore::ProcessIdentifier processIdentifier, const WebCore::Site& site) const
{
    Borrow allowedFirstPartiesForCookies { m_allowedFirstPartiesForCookies };
    auto iterator = allowedFirstPartiesForCookies->find(processIdentifier);
    if (iterator == allowedFirstPartiesForCookies->end())
        return false;

    if (iterator->value.loadedWebArchive == LoadedWebArchive::Yes)
        return true;

    auto& sites = iterator->value.sites;
    if (sites.contains(site))
        return true;

    // The web content process may upgrade an http navigation to https (HTTPS-by-default, content
    // blocker make-https) after the UI process recorded the http site of the navigation request.
    return site.protocol() == "https"_s && sites.contains(WebCore::Site { String { "http"_s }, WebCore::RegistrableDomain { site.domain() } });
}

void NetworkProcess::addAllowedWebPageProxyIdentifier(WebCore::ProcessIdentifier processIdentifier, WebPageProxyIdentifier pageID, CompletionHandler<void()>&& completionHandler)
{
    m_allowedWebPageProxyIdentifiers.ensure(processIdentifier, [] {
        return HashSet<WebPageProxyIdentifier> { };
    }).iterator->value.add(pageID);
    completionHandler();
}

bool NetworkProcess::allowsWebPageProxyIdentifier(WebCore::ProcessIdentifier processIdentifier, std::optional<WebPageProxyIdentifier> pageID) const
{
    // A null identifier carries no page context (several endpoints accept std::optional<WebPageProxyIdentifier>), so
    // there is nothing to validate; let it through and let the endpoint handle the absent page itself.
    if (!pageID)
        return true;
    auto iterator = m_allowedWebPageProxyIdentifiers.find(processIdentifier);
    if (iterator == m_allowedWebPageProxyIdentifiers.end())
        return false;
    return iterator->value.contains(*pageID);
}

void NetworkProcess::authorizeDownloadForWebProcess(WebCore::ProcessIdentifier processIdentifier, DownloadID downloadID, CompletionHandler<void()>&& completionHandler)
{
    m_authorizedDownloads.set(downloadID, processIdentifier);
    completionHandler();
}

std::optional<WebCore::ProcessIdentifier> NetworkProcess::authorizedProcessForDownload(DownloadID downloadID) const
{
    auto iterator = m_authorizedDownloads.find(downloadID);
    if (iterator == m_authorizedDownloads.end())
        return std::nullopt;
    return iterator->value;
}

void NetworkProcess::removeAuthorizedDownload(DownloadID downloadID)
{
    m_authorizedDownloads.remove(downloadID);
}

#if PLATFORM(COCOA)
static void addPathsBlockedForSandboxExtensions(const WebsiteDataStoreParameters& parameters)
{
    String cacheDirectory = FileSystem::parentPath(parameters.networkSessionParameters.networkCacheDirectory.impl());
    String websiteDataDirectory = FileSystem::parentPath(parameters.networkSessionParameters.indexedDBDirectory.impl());
#if PLATFORM(MAC)
    std::optional<String> optionalHomeDirectory = FileSystem::homeDirectory();
    RELEASE_ASSERT(optionalHomeDirectory);
    String homeDirectory = *optionalHomeDirectory;
    String homeRelativeHTTPStoragesDirectory = makeString(homeDirectory, "/Library/HTTPStorages"_s);
    String homeRelativeKeychainDirectory = makeString(homeDirectory, "/Library/Keychains"_s);
#else
    String homeDirectory = "/var/mobile"_s;
    String containerCachesDirectory = parameters.containerCachesDirectory;
#endif
    String homeRelativePreferencesDirectory = makeString(homeDirectory, "/Library/Preferences"_s);

    Vector<String> subPathsBlocked = {
        "/Library/Keychains"_s,
        "/Library/Preferences"_s,
        "/private/var/db"_s,
        cacheDirectory,
#if PLATFORM(MAC)
        homeRelativeHTTPStoragesDirectory,
        homeRelativeKeychainDirectory,
#else
        "/private/var/Managed Preferences"_s,
        "/private/var/MobileAsset"_s,
        "/private/var/preferences"_s,
#endif
        homeRelativePreferencesDirectory,
        parameters.cookieStoragePath,
        websiteDataDirectory
    };
    addSubPathsBlockedForSandboxExtension(WTF::move(subPathsBlocked));

    Vector<String> pathsBlocked = {
#if PLATFORM(MAC)
        "/private/etc/services"_s,
        "/private/etc/hosts"_s,
#endif
    };
    addPathsBlockedForSandboxExtension(WTF::move(pathsBlocked));
}
#endif // PLATFORM(COCOA)

void NetworkProcess::addStorageSession(PAL::SessionID sessionID, const WebsiteDataStoreParameters& parameters)
{
    CheckedPtr networkStorageSession = m_networkStorageSessions.ensure(sessionID, [&] -> std::unique_ptr<NetworkStorageSession> {
        if (parameters.networkSessionParameters.shouldUseTestingNetworkSession)
            return newTestingSession(sessionID);

#if PLATFORM(COCOA)
        RetainPtr<CFHTTPCookieStorageRef> uiProcessCookieStorage;
        if (!sessionID.isEphemeral() && !parameters.uiProcessCookieStorageIdentifier.isEmpty()) {
            SandboxExtension::consumePermanently(parameters.cookieStoragePathExtensionHandle);
            if (sessionID != PAL::SessionID::defaultSessionID())
                uiProcessCookieStorage = cookieStorageFromIdentifyingData(parameters.uiProcessCookieStorageIdentifier);
        }

        auto identifierBase = makeString(uiProcessBundleIdentifier(), '.', sessionID.toUInt64());
        RetainPtr<CFURLStorageSessionRef> storageSession;
        auto cfIdentifier = makeString(identifierBase, ".PrivateBrowsing."_s, WTF::UUID::createVersion4()).createCFString();
        if (sessionID.isEphemeral())
            storageSession = WebCore::createPrivateStorageSession(cfIdentifier.get(), std::nullopt, NetworkStorageSession::ShouldDisableCFURLCache::Yes);
        else if (sessionID != PAL::SessionID::defaultSessionID())
            storageSession = NetworkStorageSession::createCFStorageSessionForIdentifier(cfIdentifier.get(), NetworkStorageSession::ShouldDisableCFURLCache::Yes);

        if (NetworkStorageSession::processMayUseCookieAPI()) {
            ASSERT(hasProcessPrivilege(ProcessPrivilege::CanAccessRawCookies));
            if (!uiProcessCookieStorage && storageSession)
                uiProcessCookieStorage = adoptCF(_CFURLStorageSessionCopyCookieStorage(kCFAllocatorDefault, storageSession.get()));
        }

        addPathsBlockedForSandboxExtensions(parameters);

        return makeUnique<NetworkStorageSession>(sessionID, WTF::move(storageSession), WTF::move(uiProcessCookieStorage));
#elif USE(CURL)
        if (!parameters.networkSessionParameters.alternativeServiceDirectory.isEmpty())
            SandboxExtension::consumePermanently(parameters.networkSessionParameters.alternativeServiceDirectoryExtensionHandle);

        return makeUnique<NetworkStorageSession>(sessionID, parameters.networkSessionParameters.alternativeServiceDirectory);
#elif USE(SOUP)
        return makeUnique<NetworkStorageSession>(sessionID);
#endif
    }).iterator->value.get();
    networkStorageSession->setCookiesVersion(parameters.networkSessionParameters.cookiesVersion);
}

void NetworkProcess::addWebsiteDataStore(WebsiteDataStoreParameters&& parameters)
{
    auto sessionID = parameters.networkSessionParameters.sessionID;
#if PLATFORM(IOS_FAMILY)
    if (auto& handle = parameters.cookieStorageDirectoryExtensionHandle)
        SandboxExtension::consumePermanently(*handle);
    if (auto& handle = parameters.containerCachesDirectoryExtensionHandle)
        SandboxExtension::consumePermanently(*handle);
    if (auto& handle = parameters.parentBundleDirectoryExtensionHandle)
        SandboxExtension::consumePermanently(*handle);
    if (auto& handle = parameters.tempDirectoryExtensionHandle)
        grantAccessToContainerTempDirectory(*handle);
    if (auto& handle = parameters.tempDirectoryRootExtensionHandle)
        SandboxExtension::consumePermanently(*handle);
#endif

    addStorageSession(sessionID, parameters);

#if ENABLE(DECLARATIVE_WEB_PUSH)
    parameters.networkSessionParameters.webPushDaemonConnectionConfiguration.declarativeWebPushEnabled = parameters.networkSessionParameters.isDeclarativeWebPushEnabled;
#endif
#if ENABLE(WEB_PUSH_NOTIFICATIONS)
    parameters.networkSessionParameters.webPushDaemonConnectionConfiguration.builtInNotificationsEnabled = parameters.networkSessionParameters.isBuiltInNotificationsEnabled;
#endif

    auto& session = m_networkSessions.ensure(sessionID, [&]() {
        return NetworkSession::create(parameters.networkSessionParameters);
    }).iterator->value;

    if (m_isSuspended)
        session->storageManager().suspend([] { });
}

void NetworkProcess::forEachNetworkSession(NOESCAPE const Function<void(NetworkSession&)>& functor)
{
    for (auto& session : borrow(m_networkSessions).values())
        functor(*session);
}

std::unique_ptr<NetworkStorageSession> NetworkProcess::newTestingSession(PAL::SessionID sessionID)
{
#if PLATFORM(COCOA)
    // Session name should be short enough for shared memory region name to be under the limit, otherwise sandbox rules won't work (see <rdar://problem/13642852>).
    auto session = WebCore::createPrivateStorageSession(makeString("WebKit Test-"_s, getCurrentProcessID()).createCFString().get(), std::nullopt, NetworkStorageSession::ShouldDisableCFURLCache::Yes);
    RetainPtr<CFHTTPCookieStorageRef> cookieStorage;
    if (NetworkStorageSession::processMayUseCookieAPI()) {
        ASSERT(hasProcessPrivilege(ProcessPrivilege::CanAccessRawCookies));
        if (session)
            cookieStorage = adoptCF(_CFURLStorageSessionCopyCookieStorage(kCFAllocatorDefault, session.get()));
    }
    return makeUnique<NetworkStorageSession>(sessionID, WTF::move(session), WTF::move(cookieStorage));
#elif USE(CURL) || USE(SOUP)
    return makeUnique<NetworkStorageSession>(sessionID);
#endif
}

void NetworkProcess::cookieAcceptPolicyChanged(HTTPCookieAcceptPolicy newPolicy)
{
    for (Ref connection : borrow(m_webProcessConnections).values())
        connection->cookieAcceptPolicyChanged(newPolicy);
}

NetworkStorageSession* NetworkProcess::storageSession(PAL::SessionID sessionID) const
{
    return m_networkStorageSessions.get(sessionID);
}

void NetworkProcess::forEachNetworkStorageSession(NOESCAPE const Function<void(NetworkStorageSession&)>& functor)
{
    for (auto& storageSession : borrow(m_networkStorageSessions).values())
        functor(*storageSession);
}

NetworkSession* NetworkProcess::networkSession(PAL::SessionID sessionID) const
{
    RELEASE_ASSERT(RunLoop::isMain());
    return m_networkSessions.get(sessionID);
}

void NetworkProcess::setSession(PAL::SessionID sessionID, std::unique_ptr<NetworkSession>&& session)
{
    RELEASE_ASSERT(RunLoop::isMain());
    m_networkSessions.set(sessionID, WTF::move(session));
}

void NetworkProcess::destroySession(PAL::SessionID sessionID, CompletionHandler<void()>&& completionHandler)
{
    RELEASE_ASSERT(RunLoop::isMain());

    if (auto session = m_networkSessions.take(sessionID)) {
        auto dataStoreIdentifier = session->dataStoreIdentifier();
        UNUSED_PARAM(dataStoreIdentifier);
        RELEASE_LOG(Storage, "%p - NetworkProcess::destroySession sessionID=%" PRIu64 " identifier=%" PUBLIC_LOG_STRING, this, sessionID.toUInt64(), dataStoreIdentifier ? dataStoreIdentifier->toString() : "null"_si);
        session->invalidateAndCancel();
        Ref storageManager = session->storageManager();
        m_closingStorageManagers.add(storageManager.copyRef());
        storageManager->close([this, protectedThis = Ref { *this }, storageManager, completionHandler = std::exchange(completionHandler, { })]() mutable {
            m_closingStorageManagers.remove(storageManager);
            completionHandler();
            stopRunLoopIfNecessary();
        });
    }
    m_networkStorageSessions.remove(sessionID);
    m_sessionsControlledByAutomation.remove(sessionID);
    if (completionHandler)
        completionHandler();
}

void NetworkProcess::ensureSessionWithDataStoreIdentifierRemoved(WTF::UUID identifier, CompletionHandler<void()>&& completionHandler)
{
    RELEASE_LOG(Storage, "%p - NetworkProcess::ensureSessionWithDataStoreIdentifierRemoved identifier=%" PUBLIC_LOG_STRING, this, identifier.toString());
    for (auto& session : borrow(m_networkSessions).values()) {
        if (session->dataStoreIdentifier() == identifier)
            RELEASE_LOG_ERROR(Storage, "NetworkProcess::ensureSessionWithDataStoreIdentifierRemoved session still exists for identifier %" PUBLIC_LOG_STRING, identifier.toString());
    }

    completionHandler();
}

void NetworkProcess::registrableDomainsWithLastAccessedTime(PAL::SessionID sessionID, CompletionHandler<void(std::optional<HashMap<RegistrableDomain, WallTime>>&&)>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics()) {
            resourceLoadStatistics->registrableDomainsWithLastAccessedTime(WTF::move(completionHandler));
            return;
        }
    }
    completionHandler(std::nullopt);
}

void NetworkProcess::diskCacheOriginAccessTimes(PAL::SessionID sessionID, CompletionHandler<void(HashMap<WebCore::RegistrableDomain, WallTime>&&)>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr cache = session->cache()) {
            cache->fetchOriginAccessTimes(WTF::move(completionHandler));
            return;
        }
    }
    completionHandler({ });
}

void NetworkProcess::getAllPushSubscriptionOrigins(PAL::SessionID sessionID, CompletionHandler<void(Vector<WebCore::SecurityOriginData>&&)>&& completionHandler)
{
    CheckedPtr session = networkSession(sessionID);
    if (session && !session->mockPushSubscriptionOriginsForTesting().isEmpty()) {
        completionHandler(Vector { session->mockPushSubscriptionOriginsForTesting() });
        return;
    }

#if ENABLE(WEB_PUSH_NOTIFICATIONS)
    if (session) {
        session->notificationManager().getAllPushSubscriptionOrigins(WTF::move(completionHandler));
        return;
    }
#endif
    completionHandler({ });
}

void NetworkProcess::registrableDomainsExemptFromWebsiteDataDeletion(PAL::SessionID sessionID, CompletionHandler<void(HashSet<RegistrableDomain>)>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics()) {
            resourceLoadStatistics->registrableDomainsExemptFromWebsiteDataDeletion(WTF::move(completionHandler));
            return;
        }
    }
    completionHandler({ });
}

void NetworkProcess::dumpResourceLoadStatistics(PAL::SessionID sessionID, CompletionHandler<void(String&&)>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->dumpResourceLoadStatistics(WTF::move(completionHandler));
        else
            completionHandler({ });
    } else {
        ASSERT_NOT_REACHED();
        completionHandler({ });
    }
}

void NetworkProcess::updatePrevalentDomainsToBlockCookiesFor(PAL::SessionID sessionID, const Vector<RegistrableDomain>& domainsToBlock, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr networkStorageSession = storageSession(sessionID))
        networkStorageSession->setPrevalentDomainsToBlockAndDeleteCookiesFor(domainsToBlock);
    completionHandler();
}

void NetworkProcess::isGrandfathered(PAL::SessionID sessionID, RegistrableDomain&& domain, CompletionHandler<void(bool)>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->isGrandfathered(WTF::move(domain), WTF::move(completionHandler));
        else
            completionHandler(false);
    } else {
        ASSERT_NOT_REACHED();
        completionHandler(false);
    }
}

void NetworkProcess::isPrevalentResource(PAL::SessionID sessionID, RegistrableDomain&& domain, CompletionHandler<void(bool)>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->isPrevalentResource(WTF::move(domain), WTF::move(completionHandler));
        else
            completionHandler(false);
    } else {
        ASSERT_NOT_REACHED();
        completionHandler(false);
    }
}

void NetworkProcess::isVeryPrevalentResource(PAL::SessionID sessionID, RegistrableDomain&& domain, CompletionHandler<void(bool)>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->isVeryPrevalentResource(WTF::move(domain), WTF::move(completionHandler));
        else
            completionHandler(false);
    } else {
        ASSERT_NOT_REACHED();
        completionHandler(false);
    }
}

void NetworkProcess::setGrandfathered(PAL::SessionID sessionID, RegistrableDomain&& domain, bool isGrandfathered, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->setGrandfathered(WTF::move(domain), isGrandfathered, WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::setPrevalentResource(PAL::SessionID sessionID, RegistrableDomain&& domain, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->setPrevalentResource(WTF::move(domain), WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::setPrevalentResourceForDebugMode(PAL::SessionID sessionID, RegistrableDomain&& domain, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->setPrevalentResourceForDebugMode(WTF::move(domain), WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::setVeryPrevalentResource(PAL::SessionID sessionID, RegistrableDomain&& domain, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->setVeryPrevalentResource(WTF::move(domain), WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::clearPrevalentResource(PAL::SessionID sessionID, RegistrableDomain&& domain, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->clearPrevalentResource(WTF::move(domain), WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::scheduleCookieBlockingUpdate(PAL::SessionID sessionID, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->scheduleCookieBlockingUpdate(WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::scheduleClearInMemoryAndPersistent(PAL::SessionID sessionID, std::optional<WallTime> modifiedSince, ShouldGrandfatherStatistics shouldGrandfather, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        session->clearIsolatedSessions();
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics()) {
            if (modifiedSince)
                resourceLoadStatistics->scheduleClearInMemoryAndPersistent(modifiedSince.value(), shouldGrandfather, WTF::move(completionHandler));
            else
                resourceLoadStatistics->scheduleClearInMemoryAndPersistent(shouldGrandfather, WTF::move(completionHandler));
        } else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::getResourceLoadStatisticsDataSummary(PAL::SessionID sessionID, CompletionHandler<void(Vector<ITPThirdPartyData>&&)>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->aggregatedThirdPartyData(WTF::move(completionHandler));
        else
            completionHandler({ });
    } else {
        ASSERT_NOT_REACHED();
        completionHandler({ });
    }
}

void NetworkProcess::resetParametersToDefaultValues(PAL::SessionID sessionID, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        session->resetFirstPartyDNSData();
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->resetParametersToDefaultValues(WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::scheduleStatisticsAndDataRecordsProcessing(PAL::SessionID sessionID, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->scheduleStatisticsAndDataRecordsProcessing(WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::statisticsDatabaseHasAllTables(PAL::SessionID sessionID, CompletionHandler<void(bool)>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->statisticsDatabaseHasAllTables(WTF::move(completionHandler));
        else
            completionHandler(false);
    } else {
        ASSERT_NOT_REACHED();
        completionHandler(false);
    }
}

void NetworkProcess::setResourceLoadStatisticsTimeAdvanceForTesting(PAL::SessionID sessionID, Seconds time, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            return resourceLoadStatistics->setTimeAdvanceForTesting(time, WTF::move(completionHandler));
    }
    completionHandler();
}

void NetworkProcess::setIsRunningResourceLoadStatisticsTest(PAL::SessionID sessionID, bool value, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->setIsRunningTest(value, WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::setSubframeUnderTopFrameDomain(PAL::SessionID sessionID, RegistrableDomain&& subFrameDomain, RegistrableDomain&& topFrameDomain, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->setSubframeUnderTopFrameDomain(WTF::move(subFrameDomain), WTF::move(topFrameDomain), WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::isRegisteredAsRedirectingTo(PAL::SessionID sessionID, RegistrableDomain&& domainRedirectedFrom, RegistrableDomain&& domainRedirectedTo, CompletionHandler<void(bool)>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->isRegisteredAsRedirectingTo(WTF::move(domainRedirectedFrom), WTF::move(domainRedirectedTo), WTF::move(completionHandler));
        else
            completionHandler(false);
    } else {
        ASSERT_NOT_REACHED();
        completionHandler(false);
    }
}

void NetworkProcess::isRegisteredAsSubFrameUnder(PAL::SessionID sessionID, RegistrableDomain&& subFrameDomain, RegistrableDomain&& topFrameDomain, CompletionHandler<void(bool)>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->isRegisteredAsSubFrameUnder(WTF::move(subFrameDomain), WTF::move(topFrameDomain), WTF::move(completionHandler));
        else
            completionHandler(false);
    } else {
        ASSERT_NOT_REACHED();
        completionHandler(false);
    }
}

void NetworkProcess::setSubresourceUnderTopFrameDomain(PAL::SessionID sessionID, RegistrableDomain&& subresourceDomain, RegistrableDomain&& topFrameDomain, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->setSubresourceUnderTopFrameDomain(WTF::move(subresourceDomain), WTF::move(topFrameDomain), WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::setSubresourceUniqueRedirectTo(PAL::SessionID sessionID, RegistrableDomain&& subresourceDomain, RegistrableDomain&& domainRedirectedTo, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->setSubresourceUniqueRedirectTo(WTF::move(subresourceDomain), WTF::move(domainRedirectedTo), WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::setSubresourceUniqueRedirectFrom(PAL::SessionID sessionID, RegistrableDomain&& subresourceDomain, RegistrableDomain&& domainRedirectedFrom, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->setSubresourceUniqueRedirectFrom(WTF::move(subresourceDomain), WTF::move(domainRedirectedFrom), WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::isRegisteredAsSubresourceUnder(PAL::SessionID sessionID, RegistrableDomain&& subresourceDomain, RegistrableDomain&& topFrameDomain, CompletionHandler<void(bool)>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->isRegisteredAsSubresourceUnder(WTF::move(subresourceDomain), WTF::move(topFrameDomain), WTF::move(completionHandler));
        else
            completionHandler(false);
    } else {
        ASSERT_NOT_REACHED();
        completionHandler(false);
    }
}

void NetworkProcess::setTopFrameUniqueRedirectTo(PAL::SessionID sessionID, RegistrableDomain&& topFrameDomain, RegistrableDomain&& domainRedirectedTo, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->setTopFrameUniqueRedirectTo(WTF::move(topFrameDomain), WTF::move(domainRedirectedTo), WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::setTopFrameUniqueRedirectFrom(PAL::SessionID sessionID, RegistrableDomain&& topFrameDomain, RegistrableDomain&& domainRedirectedFrom, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->setTopFrameUniqueRedirectFrom(WTF::move(topFrameDomain), WTF::move(domainRedirectedFrom), WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}
    
    
void NetworkProcess::setLastSeen(PAL::SessionID sessionID, RegistrableDomain&& domain, Seconds seconds, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->setLastSeen(WTF::move(domain), seconds, WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::domainIDExistsInDatabase(PAL::SessionID sessionID, int domainID, CompletionHandler<void(bool)>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->domainIDExistsInDatabase(domainID, WTF::move(completionHandler));
        else
            completionHandler(false);
    } else {
        ASSERT_NOT_REACHED();
        completionHandler(false);
    }
}

void NetworkProcess::mergeStatisticForTesting(PAL::SessionID sessionID, RegistrableDomain&& domain, RegistrableDomain&& topFrameDomain1, RegistrableDomain&& topFrameDomain2, Seconds lastSeen, bool hadUserInteraction, Seconds mostRecentUserInteraction, bool isGrandfathered, bool isPrevalent, bool isVeryPrevalent, uint64_t dataRecordsRemoved, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->mergeStatisticForTesting(WTF::move(domain), WTF::move(topFrameDomain1), WTF::move(topFrameDomain2), lastSeen, hadUserInteraction, mostRecentUserInteraction, isGrandfathered, isPrevalent, isVeryPrevalent, unsigned(dataRecordsRemoved), WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::insertExpiredStatisticForTesting(PAL::SessionID sessionID, RegistrableDomain&& domain, uint64_t numberOfOperatingDaysPassed, bool hadUserInteraction, bool isScheduledForAllButCookieDataRemoval, bool isPrevalent, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->insertExpiredStatisticForTesting(WTF::move(domain), unsigned(numberOfOperatingDaysPassed), hadUserInteraction, isScheduledForAllButCookieDataRemoval, isPrevalent, WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::getAllStorageAccessEntries(PAL::SessionID sessionID, CompletionHandler<void(Vector<String>&& domains)>&& completionHandler)
{
    if (CheckedPtr networkStorageSession = storageSession(sessionID))
        completionHandler(networkStorageSession->getAllStorageAccessEntries());
    else {
        ASSERT_NOT_REACHED();
        completionHandler({ });
    }
}

void NetworkProcess::logFrameNavigation(PAL::SessionID sessionID, RegistrableDomain&& targetDomain, RegistrableDomain&& topFrameDomain, RegistrableDomain&& sourceDomain, bool isRedirect, bool isMainFrame, Seconds delayAfterMainFrameDocumentLoad, bool wasPotentiallyInitiatedByUser)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->logFrameNavigation(WTF::move(targetDomain), WTF::move(topFrameDomain), WTF::move(sourceDomain), isRedirect, isMainFrame, delayAfterMainFrameDocumentLoad, wasPotentiallyInitiatedByUser);
    } else
        ASSERT_NOT_REACHED();
}

void NetworkProcess::logUserInteraction(PAL::SessionID sessionID, RegistrableDomain&& domain, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->logUserInteraction(WTF::move(domain), WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::hadUserInteraction(PAL::SessionID sessionID, RegistrableDomain&& domain, CompletionHandler<void(bool)>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->hasHadUserInteraction(WTF::move(domain), WTF::move(completionHandler));
        else
            completionHandler(false);
    } else {
        ASSERT_NOT_REACHED();
        completionHandler(false);
    }
}

void NetworkProcess::isRelationshipOnlyInDatabaseOnce(PAL::SessionID sessionID, RegistrableDomain&& subDomain, RegistrableDomain&& topDomain, CompletionHandler<void(bool)>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->isRelationshipOnlyInDatabaseOnce(WTF::move(subDomain), WTF::move(topDomain), WTF::move(completionHandler));
        else
            completionHandler(false);
    } else {
        ASSERT_NOT_REACHED();
        completionHandler(false);
    }
}

void NetworkProcess::clearUserInteraction(PAL::SessionID sessionID, RegistrableDomain&& domain, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->clearUserInteraction(WTF::move(domain), WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::hasLocalStorageOrCookies(PAL::SessionID sessionID, const RegistrableDomain& domain, CompletionHandler<void(bool)>&& completionHandler)
{
    CheckedPtr session = networkSession(sessionID);
    CheckedPtr networkStorageSession = storageSession(sessionID);

    if (!session || !networkStorageSession)
        return completionHandler(false);

    networkStorageSession->hasCookies(domain, [session = WeakPtr { *session }, domain, completionHandler = WTF::move(completionHandler)](bool hasCookies) mutable {
        if (hasCookies)
            return completionHandler(true);

        if (session) {
            protect(session->storageManager())->fetchData({ WebsiteDataType::LocalStorage }, NetworkStorageManager::ShouldComputeSize::No, [domain, completionHandler = WTF::move(completionHandler)](auto entries) mutable {
                completionHandler(std::ranges::any_of(entries, [&domain](auto& entry) {
                    return domain.matches(entry.origin);
                }));
            });
        }
    });
}

void NetworkProcess::hasLocalStorage(PAL::SessionID sessionID, const RegistrableDomain& domain, CompletionHandler<void(bool)>&& completionHandler)
{
    CheckedPtr session = networkSession(sessionID);
    if (!session)
        return completionHandler(false);

    auto types = OptionSet<WebsiteDataType> { WebsiteDataType::LocalStorage };
    session->storageManager().fetchData(types, NetworkStorageManager::ShouldComputeSize::No, [domain, completionHandler = WTF::move(completionHandler)](auto entries) mutable {
        completionHandler(std::ranges::any_of(entries, [&domain](auto& entry) {
            return domain.matches(entry.origin);
        }));
    });
}

void NetworkProcess::setCacheMaxAgeCapForPrevalentResources(PAL::SessionID sessionID, Seconds seconds, CompletionHandler<void()>&& completionHandler)
{
    if (auto* networkStorageSession = storageSession(sessionID))
        networkStorageSession->setCacheMaxAgeCapForPrevalentResources(Seconds { seconds });
    else
        ASSERT_NOT_REACHED();
    completionHandler();
}

void NetworkProcess::setGrandfatheringTime(PAL::SessionID sessionID, Seconds seconds, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->setGrandfatheringTime(seconds, WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::setMaxStatisticsEntries(PAL::SessionID sessionID, uint64_t maximumEntryCount, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->setMaxStatisticsEntries(maximumEntryCount, WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::setMinimumTimeBetweenDataRecordsRemoval(PAL::SessionID sessionID, Seconds seconds, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->setMinimumTimeBetweenDataRecordsRemoval(seconds, WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::setPruneEntriesDownTo(PAL::SessionID sessionID, uint64_t pruneTargetCount, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->setPruneEntriesDownTo(pruneTargetCount, WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::setTimeToLiveUserInteraction(PAL::SessionID sessionID, Seconds seconds, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->setTimeToLiveUserInteraction(seconds, WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::setShouldClassifyResourcesBeforeDataRecordsRemoval(PAL::SessionID sessionID, bool value, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->setShouldClassifyResourcesBeforeDataRecordsRemoval(value, WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::setTrackingPreventionEnabled(PAL::SessionID sessionID, bool enabled)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->setTrackingPreventionEnabled(enabled);
}

void NetworkProcess::updateStorageAccessPromptQuirks(Vector<WebCore::OrganizationStorageAccessPromptQuirk>&& organizationStorageAccessPromptQuirks)
{
    WebCore::updateStorageAccessPromptQuirks(WTF::move(organizationStorageAccessPromptQuirks));
}

void NetworkProcess::setResourceLoadStatisticsLogTestingEvent(bool enabled)
{
    forEachNetworkSession([enabled](auto& session) {
        session.setResourceLoadStatisticsLogTestingEvent(enabled);
    });
}

void NetworkProcess::setResourceLoadStatisticsDebugMode(PAL::SessionID sessionID, bool debugMode, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->setResourceLoadStatisticsDebugMode(debugMode, WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::isResourceLoadStatisticsEphemeral(PAL::SessionID sessionID, CompletionHandler<void(bool)>&& completionHandler) const
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics()) {
            completionHandler(resourceLoadStatistics->isEphemeral());
            return;
        }
    } else
        ASSERT_NOT_REACHED();
    completionHandler(false);
}

void NetworkProcess::resetCacheMaxAgeCapForPrevalentResources(PAL::SessionID sessionID, CompletionHandler<void()>&& completionHandler)
{
    if (auto* networkStorageSession = storageSession(sessionID))
        networkStorageSession->resetCacheMaxAgeCapForPrevalentResources();
    else
        ASSERT_NOT_REACHED();
    completionHandler();
}

void NetworkProcess::didCommitCrossSiteLoadWithDataTransfer(PAL::SessionID sessionID, RegistrableDomain&& fromDomain, RegistrableDomain&& toDomain, OptionSet<WebCore::CrossSiteNavigationDataTransfer::Flag> navigationDataTransfer, WebPageProxyIdentifier webPageProxyID, DidFilterKnownLinkDecoration didFilterKnownLinkDecoration)
{
    ASSERT(!navigationDataTransfer.isEmpty());

    if (CheckedPtr networkStorageSession = storageSession(sessionID)) {
        if (!networkStorageSession->shouldBlockThirdPartyCookies(fromDomain))
            return;

        if (navigationDataTransfer.contains(CrossSiteNavigationDataTransfer::Flag::DestinationLinkDecoration))
            networkStorageSession->didCommitCrossSiteLoadWithDataTransferFromPrevalentResource(toDomain, webPageProxyID);

        if (navigationDataTransfer.contains(CrossSiteNavigationDataTransfer::Flag::ReferrerLinkDecoration))
            protect(parentProcessConnection())->send(Messages::NetworkProcessProxy::DidCommitCrossSiteLoadWithDataTransferFromPrevalentResource(webPageProxyID), 0);
    } else
        ASSERT_NOT_REACHED();

    if (navigationDataTransfer.contains(CrossSiteNavigationDataTransfer::Flag::DestinationLinkDecoration)) {
        if (CheckedPtr session = networkSession(sessionID)) {
            if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
                resourceLoadStatistics->logCrossSiteLoadWithLinkDecoration(WTF::move(fromDomain), WTF::move(toDomain), didFilterKnownLinkDecoration, [] { });
        } else
            ASSERT_NOT_REACHED();
    }
}

void NetworkProcess::didCommitMainFrameNavigation(PAL::SessionID sessionID, WebPageProxyIdentifier webPageProxyID, RegistrableDomain&& committedDomain, RegistrableDomain&& previouslyCommittedDomain, WebCore::RestoredFromBackForwardCache restoredFromBackForwardCache)
{
    if (CheckedPtr networkStorageSession = storageSession(sessionID))
        networkStorageSession->didCommitMainFrameNavigation(webPageProxyID, committedDomain, previouslyCommittedDomain, restoredFromBackForwardCache);
}

void NetworkProcess::setCrossSiteLoadWithLinkDecorationForTesting(PAL::SessionID sessionID, RegistrableDomain&& fromDomain, RegistrableDomain&& toDomain, DidFilterKnownLinkDecoration didFilterKnownLinkDecoration, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics()) {
            resourceLoadStatistics->logCrossSiteLoadWithLinkDecoration(WTF::move(fromDomain), WTF::move(toDomain), didFilterKnownLinkDecoration, WTF::move(completionHandler));
            return;
        }
    } else
        ASSERT_NOT_REACHED();
    completionHandler();
}

void NetworkProcess::resetCrossSiteLoadsWithLinkDecorationForTesting(PAL::SessionID sessionID, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr networkStorageSession = storageSession(sessionID))
        networkStorageSession->resetCrossSiteLoadsWithLinkDecorationForTesting();
    else
        ASSERT_NOT_REACHED();
    completionHandler();
}

void NetworkProcess::grantStorageAccessForTesting(PAL::SessionID sessionID, Vector<RegistrableDomain>&& subFrameDomains, RegistrableDomain&& topFrameDomain, CompletionHandler<void(void)>&& completionHandler)
{
    HashSet allowedDomains { "site1.example"_str, "site2.example"_str, "site3.example"_str, "site4.example"_str };
    if (!allowedDomains.contains(topFrameDomain.string())) {
        completionHandler();
        return;
    }
    if (CheckedPtr networkStorageSession = storageSession(sessionID)) {
        for (auto&& subFrameDomain : borrow(subFrameDomains))
            networkStorageSession->grantCrossPageStorageAccess(WTF::move(topFrameDomain), WTF::move(subFrameDomain));
    } else
        ASSERT_NOT_REACHED();
    completionHandler();
}

void NetworkProcess::setStorageAccessPermissionForTesting(PAL::SessionID sessionID, bool granted, WebPageProxyIdentifier webPageProxyID, RegistrableDomain&& topFrameDomain, RegistrableDomain&& subFrameDomain, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            return resourceLoadStatistics->setStorageAccessPermissionForTesting(granted, webPageProxyID, WTF::move(topFrameDomain), WTF::move(subFrameDomain), WTF::move(completionHandler));
    } else
        ASSERT_NOT_REACHED();
    completionHandler();
}

void NetworkProcess::clearStorageAccessForTesting(PAL::SessionID sessionID, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr networkStorageSession = storageSession(sessionID))
        networkStorageSession->removeAllStorageAccess();
    completionHandler();
}

void NetworkProcess::hasIsolatedSession(PAL::SessionID sessionID, const WebCore::RegistrableDomain& domain, CompletionHandler<void(bool)>&& completionHandler) const
{
    bool result = false;
    if (CheckedPtr session = networkSession(sessionID))
        result = session->hasIsolatedSession(domain);
    completionHandler(result);
}

#if ENABLE(APP_BOUND_DOMAINS)
void NetworkProcess::setAppBoundDomainsForResourceLoadStatistics(PAL::SessionID sessionID, HashSet<WebCore::RegistrableDomain>&& appBoundDomains, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics()) {
            resourceLoadStatistics->setAppBoundDomains(WTF::move(appBoundDomains), WTF::move(completionHandler));
            return;
        }
    }
    ASSERT_NOT_REACHED();
    completionHandler();
}
#endif

#if ENABLE(MANAGED_DOMAINS)
void NetworkProcess::setManagedDomainsForResourceLoadStatistics(PAL::SessionID sessionID, HashSet<WebCore::RegistrableDomain>&& managedDomains, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        RefPtr { supplement<WebCookieManager>() }->setHTTPCookieAcceptPolicy(sessionID, WebCore::HTTPCookieAcceptPolicy::AlwaysAccept, [session = WeakPtr { *session }, managedDomains = WTF::move(managedDomains), completionHandler = WTF::move(completionHandler)]() mutable {
            if (session) {
                if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics()) {
                    resourceLoadStatistics->setManagedDomains(WTF::move(managedDomains), WTF::move(completionHandler));
                    return;
                }
            }
            completionHandler();
        });
        return;
    }
    ASSERT_NOT_REACHED();
    completionHandler();
}
#endif

void NetworkProcess::setShouldDowngradeReferrerForTesting(bool enabled, CompletionHandler<void()>&& completionHandler)
{
    forEachNetworkSession([enabled](auto& session) {
        session.setShouldDowngradeReferrerForTesting(enabled);
    });
    completionHandler();
}

void NetworkProcess::setThirdPartyCookieBlockingMode(PAL::SessionID sessionID, WebCore::ThirdPartyCookieBlockingMode blockingMode, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->setThirdPartyCookieBlockingMode(blockingMode);
    else
        ASSERT_NOT_REACHED();
    completionHandler();
}

void NetworkProcess::setShouldEnbleSameSiteStrictEnforcementForTesting(PAL::SessionID sessionID, WebCore::SameSiteStrictEnforcementEnabled enabled, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->setShouldEnbleSameSiteStrictEnforcement(enabled);
    else
        ASSERT_NOT_REACHED();
    completionHandler();
}

void NetworkProcess::setExemptAllowlistedCookiesFromITP(PAL::SessionID sessionID, bool exempt, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->setExemptAllowlistedCookiesFromITP(exempt);
    completionHandler();
}

void NetworkProcess::setScriptWrittenStorageRemovalEnabled(PAL::SessionID sessionID, bool enabled, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->setScriptWrittenStorageRemovalEnabled(enabled, WTF::move(completionHandler));
    else
        completionHandler();
}

void NetworkProcess::setFirstPartyWebsiteDataRemovalModeForTesting(PAL::SessionID sessionID, WebCore::FirstPartyWebsiteDataRemovalMode mode, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
            resourceLoadStatistics->setFirstPartyWebsiteDataRemovalMode(mode, WTF::move(completionHandler));
        else
            completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::setToSameSiteStrictCookiesForTesting(PAL::SessionID sessionID, const WebCore::RegistrableDomain& domain, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr networkStorageSession = storageSession(sessionID))
        networkStorageSession->setAllCookiesToSameSiteStrict(domain, WTF::move(completionHandler));
    else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}

void NetworkProcess::setFirstPartyHostCNAMEDomainForTesting(PAL::SessionID sessionID, String&& firstPartyHost, WebCore::RegistrableDomain&& cnameDomain, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->setFirstPartyHostCNAMEDomain(WTF::move(firstPartyHost), WTF::move(cnameDomain));
    completionHandler();
}

void NetworkProcess::setThirdPartyCNAMEDomainForTesting(PAL::SessionID sessionID, WebCore::RegistrableDomain&& domain, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->setThirdPartyCNAMEDomainForTesting(WTF::move(domain));
    completionHandler();
}

void NetworkProcess::setResolvedCNAMEChainForTesting(PAL::SessionID sessionID, String&& host, Vector<String>&& chain, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->setResolvedCNAMEChainForTesting(WTF::move(host), WTF::move(chain));
    completionHandler();
}

void NetworkProcess::setPrivateClickMeasurementEnabled(bool enabled)
{
    m_privateClickMeasurementEnabled = enabled;
}

bool NetworkProcess::privateClickMeasurementEnabled() const
{
    return m_privateClickMeasurementEnabled;
}

#if HAVE(ENHANCED_SECURITY_LINKS)
void NetworkProcess::setIsEnhancedSecurityLinksEnabled(bool enabled)
{
    m_isEnhancedSecurityLinksEnabled = enabled;

    if (enabled)
        return;

    RELEASE_LOG(Process, "Setting sandbox state flag to block Enhanced Security Links access");
    if (auto auditTokenForSelf = WTF::auditTokenForSelf()) {
        if (!sandbox_enable_state_flag("BlockEnhancedSecurityLinks", *auditTokenForSelf))
            RELEASE_LOG_ERROR(Process, "Unable to set sandbox state flag to block Enhanced Security Links");
    } else
        RELEASE_LOG_FAULT(Process, "Unable to get audit token to block Enhanced Security Links access");
}

bool NetworkProcess::isEnhancedSecurityLinksEnabled() const
{
    return m_isEnhancedSecurityLinksEnabled;
}
#endif // HAVE(ENHANCED_SECURITY_LINKS)

void NetworkProcess::notifyMediaStreamingActivity(bool activity)
{
#if PLATFORM(COCOA)
    static constexpr auto notifyMediaStreamingName = "com.apple.WebKit.mediaStreamingActivity"_s;
    // Every observer of that notification is woken up by it, so the published state is rate-limited:
    // content toggling streaming rapidly gets coalesced into the state it settles on.
    static constexpr Seconds notificationInterval = 10_s;

    if (m_notifiedMediaStreamingActivity == activity) {
        m_pendingMediaStreamingActivity.reset();
        return;
    }

    auto elapsed = MonotonicTime::now() - m_lastMediaStreamingActivityNotificationTime;
    if (m_notifiedMediaStreamingActivity && elapsed < notificationInterval) {
        m_pendingMediaStreamingActivity = activity;
        if (std::exchange(m_mediaStreamingActivityFlushScheduled, true))
            return;
        RunLoop::mainSingleton().dispatchAfter(notificationInterval - elapsed, [protectedThis = Ref { *this }] {
            protectedThis->m_mediaStreamingActivityFlushScheduled = false;
            if (auto activity = std::exchange(protectedThis->m_pendingMediaStreamingActivity, { }))
                protectedThis->notifyMediaStreamingActivity(*activity);
        });
        return;
    }
    m_pendingMediaStreamingActivity.reset();

    if (m_mediaStreamingActivitityToken == NOTIFY_TOKEN_INVALID) {
        auto status = notify_register_check(notifyMediaStreamingName, &m_mediaStreamingActivitityToken);
        if (status != NOTIFY_STATUS_OK || m_mediaStreamingActivitityToken == NOTIFY_TOKEN_INVALID) {
            RELEASE_LOG_ERROR(IPC, "notify_register_check() for %s failed with status (%d) 0x%X", notifyMediaStreamingName, status, status);
            m_mediaStreamingActivitityToken = NOTIFY_TOKEN_INVALID;
            return;
        }
    }
    auto status = notify_set_state(m_mediaStreamingActivitityToken, activity ? 1 : 0);
    if (status != NOTIFY_STATUS_OK) {
        RELEASE_LOG_ERROR(IPC, "notify_set_state() for %s failed with status (%d) 0x%X", notifyMediaStreamingName, status, status);
        return;
    }
    m_notifiedMediaStreamingActivity = activity;
    m_lastMediaStreamingActivityNotificationTime = MonotonicTime::now();
    status = notify_post(notifyMediaStreamingName);
    RELEASE_LOG_ERROR_IF(status != NOTIFY_STATUS_OK, IPC, "notify_post() for %s failed with status (%d) 0x%X", notifyMediaStreamingName, status, status);
#else
    UNUSED_PARAM(activity);
#endif
}

void NetworkProcess::setPrivateClickMeasurementDebugMode(PAL::SessionID sessionID, bool enabled)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->setPrivateClickMeasurementDebugMode(enabled);
}

void NetworkProcess::setPrivateClickMeasurementPrivateRelayEnforcement(PAL::SessionID sessionID, bool enabled)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->setPrivateClickMeasurementPrivateRelayEnforcement(enabled);
}

void NetworkProcess::setShouldSendPrivateTokenIPCForTesting(PAL::SessionID sessionID, bool enabled) const
{
    if (CheckedPtr session = networkSession(sessionID))
        session->setShouldSendPrivateTokenIPCForTesting(enabled);
}

#if ENABLE(OPT_IN_PARTITIONED_COOKIES)
void NetworkProcess::setOptInCookiePartitioningEnabled(PAL::SessionID sessionID, bool enabled) const
{
    if (CheckedPtr session = networkSession(sessionID))
        session->setOptInCookiePartitioningEnabled(enabled);
}
#endif

void NetworkProcess::preconnectTo(PAL::SessionID sessionID, WebPageProxyIdentifier webPageProxyID, WebCore::PageIdentifier webPageID, WebCore::ResourceRequest&& request, WebCore::StoredCredentialsPolicy storedCredentialsPolicy, std::optional<NavigatingToAppBoundDomain> isNavigatingToAppBoundDomain, OptionSet<WebCore::AdvancedPrivacyProtections> advancedPrivacyProtections, uint64_t requiredCookiesVersion)
{
    auto url = request.url();
    auto userAgent = request.httpUserAgent();

    LOG_WITH_STREAM(Network, stream << "(NetworkProcess) Preconnecting to URL "_s << url.string() << " (storedCredentialsPolicy "_s << (int)storedCredentialsPolicy << ")"_s);

#if ENABLE(SERVER_PRECONNECT)
#if ENABLE(LEGACY_CUSTOM_PROTOCOL_MANAGER)
    if (RefPtr { supplement<LegacyCustomProtocolManager>() }->supportsScheme(url.protocol().toString()))
        return;
#endif

    CheckedPtr session = networkSession(sessionID);
    if (!session)
        return;

    NetworkLoadParameters parameters;
    parameters.request = WTF::move(request);
    parameters.webPageProxyID = webPageProxyID;
    parameters.webPageID = webPageID;
    parameters.isNavigatingToAppBoundDomain = isNavigatingToAppBoundDomain;
    parameters.storedCredentialsPolicy = storedCredentialsPolicy;
    parameters.shouldPreconnectOnly = PreconnectOnly::Yes;
    parameters.requiredCookiesVersion = requiredCookiesVersion;
    parameters.advancedPrivacyProtections = advancedPrivacyProtections;

    NetworkLoadParameters parametersForAdditionalPreconnect = parameters;

    protect(session->networkLoadScheduler())->startedPreconnectForMainResource(url, userAgent);
    Ref task = PreconnectTask::create(*session, WTF::move(parameters));
    task->start([weakSession = WeakPtr { *session }, url, userAgent, parametersForAdditionalPreconnect = WTF::move(parametersForAdditionalPreconnect)](const WebCore::ResourceError& error, const WebCore::NetworkLoadMetrics& metrics) mutable {
        if (CheckedPtr session = weakSession.get()) {
            protect(session->networkLoadScheduler())->finishedPreconnectForMainResource(url, userAgent, error);
#if ENABLE(ADDITIONAL_PRECONNECT_ON_HTTP_1X)
            if (equalLettersIgnoringASCIICase(metrics.protocol, "http/1.1"_s)) {
                auto parameters = parametersForAdditionalPreconnect;
                Ref task = PreconnectTask::create(*session, WTF::move(parameters));
                task->start();
            }
#endif // ENABLE(ADDITIONAL_PRECONNECT_ON_HTTP_1X)
        }
    }, 10_s);
#else
    UNUSED_PARAM(url);
    UNUSED_PARAM(userAgent);
    UNUSED_PARAM(storedCredentialsPolicy);
    UNUSED_PARAM(advancedPrivacyProtections);
#endif
}

bool NetworkProcess::sessionIsControlledByAutomation(PAL::SessionID sessionID) const
{
    return m_sessionsControlledByAutomation.contains(sessionID);
}

void NetworkProcess::setSessionIsControlledByAutomation(PAL::SessionID sessionID, bool controlled)
{
    if (controlled)
        m_sessionsControlledByAutomation.add(sessionID);
    else
        m_sessionsControlledByAutomation.remove(sessionID);
}

void NetworkProcess::fetchWebsitesWithUserInteractions(PAL::SessionID sessionID, CompletionHandler<void(std::optional<HashMap<RegistrableDomain, WallTime>>&&)>&& completionHandler)
{
    CheckedPtr session = networkSession(sessionID);
    ASSERT(session);
    if (!session)
        return completionHandler(std::nullopt);

    RefPtr resourceLoadStatistics = session->resourceLoadStatistics();
    if (!resourceLoadStatistics)
        return completionHandler(std::nullopt);

    resourceLoadStatistics->loadWebsitesWithUserInteraction(WTF::move(completionHandler));
}

void NetworkProcess::fetchWebsiteData(PAL::SessionID sessionID, OptionSet<WebsiteDataType> websiteDataTypes, OptionSet<WebsiteDataFetchOption> fetchOptions, CompletionHandler<void(WebsiteData&&)>&& completionHandler)
{
    RELEASE_LOG(Storage, "NetworkProcess::fetchWebsiteData started to fetch data for session %" PRIu64, sessionID.toUInt64());
    struct CallbackAggregator final : public ThreadSafeRefCounted<CallbackAggregator> {
        explicit CallbackAggregator(CompletionHandler<void(WebsiteData&&)>&& completionHandler)
            : m_completionHandler(WTF::move(completionHandler))
        {
        }

        ~CallbackAggregator()
        {
            RunLoop::mainSingleton().dispatch([completionHandler = WTF::move(m_completionHandler), websiteData = WTF::move(m_websiteData)] () mutable {
                completionHandler(WTF::move(websiteData));
                RELEASE_LOG(Storage, "NetworkProcess::fetchWebsiteData finished fetching data");
            });
        }

        CompletionHandler<void(WebsiteData&&)> m_completionHandler;
        WebsiteData m_websiteData;
    };

    auto callbackAggregator = adoptRef(*new CallbackAggregator(WTF::move(completionHandler)));
    CheckedPtr session = networkSession(sessionID);

    if (websiteDataTypes.contains(WebsiteDataType::Cookies)) {
        if (CheckedPtr networkStorageSession = storageSession(sessionID))
            networkStorageSession->getHostnamesWithCookies(callbackAggregator->m_websiteData.hostNamesWithCookies);
    }

    if (websiteDataTypes.contains(WebsiteDataType::Credentials)) {
        if (storageSession(sessionID)) {
            auto securityOrigins = storageSession(sessionID)->credentialStorage().originsWithCredentials();
            for (auto& securityOrigin : securityOrigins)
                callbackAggregator->m_websiteData.entries.append({ securityOrigin, WebsiteDataType::Credentials, 0 });
        }
        if (session) {
            for (auto origin : session->originsWithCredentials())
                callbackAggregator->m_websiteData.entries.append({ origin, WebsiteDataType::Credentials, 0 });
        }
    }

#if PLATFORM(COCOA) || USE(SOUP)
    if (websiteDataTypes.contains(WebsiteDataType::HSTSCache))
        callbackAggregator->m_websiteData.hostNamesWithHSTSCache = hostNamesWithHSTSCache(sessionID);
#endif

    if (websiteDataTypes.contains(WebsiteDataType::ServiceWorkerRegistrations) && session && session->hasServiceWorkerDatabasePath()) {
        protect(session->ensureSWServer())->getOriginsWithRegistrations([callbackAggregator](const HashSet<SecurityOriginData>& securityOrigins) mutable {
            for (auto& origin : securityOrigins)
                callbackAggregator->m_websiteData.entries.append({ origin, WebsiteDataType::ServiceWorkerRegistrations, 0 });
        });
    }
    if (websiteDataTypes.contains(WebsiteDataType::DiskCache) && session) {
        if (RefPtr cache = session->cache()) {
            cache->fetchData(fetchOptions.contains(WebsiteDataFetchOption::ComputeSizes), [callbackAggregator](auto entries) mutable {
                callbackAggregator->m_websiteData.entries.appendVector(entries);
            });
        }
    }

#if HAVE(ALTERNATIVE_SERVICE)
    if (websiteDataTypes.contains(WebsiteDataType::AlternativeServices) && session) {
        for (auto& origin : session->hostNamesWithAlternativeServices())
            callbackAggregator->m_websiteData.entries.append({ origin, WebsiteDataType::AlternativeServices, 0 });
    }
#endif

    if (websiteDataTypes.contains(WebsiteDataType::ResourceLoadStatistics) && session) {
        if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics()) {
            resourceLoadStatistics->registrableDomains([callbackAggregator](auto&& domains) mutable {
                while (!domains.isEmpty())
                    callbackAggregator->m_websiteData.registrableDomainsWithResourceLoadStatistics.add(domains.takeLast());
            });
        }
    }

    if (NetworkStorageManager::canHandleTypes(websiteDataTypes) && session) {
        auto shouldComputeSize = fetchOptions.contains(WebsiteDataFetchOption::ComputeSizes) ? NetworkStorageManager::ShouldComputeSize::Yes : NetworkStorageManager::ShouldComputeSize::No;
        session->storageManager().fetchData(websiteDataTypes, shouldComputeSize, [callbackAggregator](auto entries) mutable {
            callbackAggregator->m_websiteData.entries.appendVector(WTF::move(entries));
        });
    }

    if (websiteDataTypes.contains(WebsiteDataType::PrivateClickMeasurements) && session) {
        session->privateClickMeasurement().fetchRegistrableDomains([callbackAggregator](auto&& domains) mutable {
            for (auto& domain : borrow(domains)) {
                WebsiteData::Entry entry {
                    WebCore::SecurityOriginData::fromURL(URL { makeString("https://"_s, domain.string()).releaseImpl() }),
                    WebsiteDataType::PrivateClickMeasurements,
                    0
                };
                callbackAggregator->m_websiteData.entries.append(WTF::move(entry));
            }
        });
    }
}

void NetworkProcess::performDeleteWebsiteDataTask(TaskIdentifier taskIdentifier, TaskTrigger trigger)
{
    auto task = m_deleteWebsiteDataTasks.take(taskIdentifier);
    if (!task.sessionID)
        return;

    RELEASE_LOG(Storage, "NetworkProcess::performDeleteWebsiteDataTask started task (%" PRIu64 ") because %" PUBLIC_LOG_STRING, taskIdentifier.toUInt64(), trigger == TaskTrigger::Timer ? "timer is fired" : "connections are closed");
    deleteWebsiteDataImpl(*task.sessionID, task.websiteDataTypes, task.modifiedSince, WTF::move(task.completionHandler));
}

void NetworkProcess::deleteWebsiteData(PAL::SessionID sessionID, OptionSet<WebsiteDataType> websiteDataTypes, WallTime modifiedSince, const HashSet<WebCore::ProcessIdentifier>& activeWebProcesses, CompletionHandler<void()>&& completionHandler)
{
    auto taskIdentifier = TaskIdentifier::generate();
    bool willWait = false;
    m_deleteWebsiteDataTasks.add(taskIdentifier, DeleteWebsiteDataTask { sessionID, websiteDataTypes, modifiedSince, WTF::move(completionHandler) });

    RELEASE_LOG(Storage, "NetworkProcess::deleteWebsiteData scheduled task (%" PRIu64 ") to delete data modified since %f for session %" PRIu64, taskIdentifier.toUInt64(), modifiedSince.secondsSinceEpoch().value(), sessionID.toUInt64());
    auto deleteTaskAggregator = WTF::CallbackAggregator::create([weakThis = WeakPtr { *this }, taskIdentifier]() mutable {
        if (RefPtr protectedThis = weakThis.get())
            protectedThis->performDeleteWebsiteDataTask(taskIdentifier);
    });
    for (auto& [identifier, connection] : borrow(m_webProcessConnections)) {
        if (connection->sessionID() != sessionID || activeWebProcesses.contains(identifier))
            continue;

#if OS(DARWIN)
        Ref ipcConnection = connection->connection();
        auto remoteProcessID = ipcConnection->remoteProcessID();
        // Connection is not available.
        if (!remoteProcessID)
            continue;
        RELEASE_LOG(Storage, "NetworkProcess::deleteWebsiteData task (%" PRIu64 ") will start after process %" PRIu64 " (pid=%d) exits", taskIdentifier.toUInt64(), identifier.toUInt64(), remoteProcessID);
#endif
        auto& completionHandlers = m_webProcessConnectionCloseHandlers.ensure(identifier, [&]() {
            return Vector<CompletionHandler<void()>> { };
        }).iterator->value;
        completionHandlers.append([deleteTaskAggregator] { });
        willWait = true;
    }

    if (websiteDataTypes.contains(WebsiteDataType::ServiceWorkerRegistrations)) {
        CheckedPtr session = networkSession(sessionID);
        RefPtr swServer = session ? session->swServer() : nullptr;
        if (swServer && swServer->addHandlerIfHasControlledClients([deleteTaskAggregator] { }))
            willWait = true;
    }

    if (!willWait)
        return;

    // Schedule a timer in case web processes do not exit on time.
    RunLoop::currentSingleton().dispatchAfter(3_s, [protectedThis = Ref { *this }, taskIdentifier]() mutable {
        protectedThis->performDeleteWebsiteDataTask(taskIdentifier, TaskTrigger::Timer);
    });
}

void NetworkProcess::deleteWebsiteDataImpl(PAL::SessionID sessionID, OptionSet<WebsiteDataType> websiteDataTypes, WallTime modifiedSince, CompletionHandler<void()>&& completionHandler)
{
    auto clearTasksHandler = WTF::CallbackAggregator::create([completionHandler = WTF::move(completionHandler)]() mutable {
        completionHandler();
        RELEASE_LOG(Storage, "NetworkProcess::deleteWebsiteDataImpl finishes deleting modified data");
    });

    RELEASE_LOG(Storage, "NetworkProcess::deleteWebsiteDataImpl starts deleting data modified since %f for session %" PRIu64, modifiedSince.secondsSinceEpoch().value(), sessionID.toUInt64());
    CheckedPtr session = networkSession(sessionID);

#if PLATFORM(COCOA) || USE(SOUP)
    if (websiteDataTypes.contains(WebsiteDataType::HSTSCache))
        clearHSTSCache(sessionID, modifiedSince);
#endif

    if (websiteDataTypes.contains(WebsiteDataType::Cookies)) {
        if (CheckedPtr networkStorageSession = storageSession(sessionID))
            networkStorageSession->deleteAllCookiesModifiedSince(modifiedSince, [clearTasksHandler] { });
    }

    if (websiteDataTypes.contains(WebsiteDataType::Credentials)) {
        if (CheckedPtr storage = storageSession(sessionID))
            storage->credentialStorage().clearCredentials();
        if (session)
            session->clearCredentials(modifiedSince);
    }

    bool clearServiceWorkers = websiteDataTypes.contains(WebsiteDataType::DOMCache) || websiteDataTypes.contains(WebsiteDataType::ServiceWorkerRegistrations);
    if (clearServiceWorkers && !sessionID.isEphemeral() && session) {
        protect(session->ensureSWServer())->clearAll([clearTasksHandler] { });

#if ENABLE(WEB_PUSH_NOTIFICATIONS)
        session->notificationManager().removeAllPushSubscriptions([clearTasksHandler](auto&&) { });
#endif
    }

    if (websiteDataTypes.contains(WebsiteDataType::ResourceLoadStatistics)) {
        if (RefPtr resourceLoadStatistics = session ? session->resourceLoadStatistics() : nullptr) {
            // If we are deleting all of the data types that the resource load statistics store monitors
            // we do not need to re-grandfather old data.
            auto shouldGrandfather = websiteDataTypes.containsAll(WebResourceLoadStatisticsStore::monitoredDataTypes()) ? ShouldGrandfatherStatistics::No : ShouldGrandfatherStatistics::Yes;
            resourceLoadStatistics->scheduleClearInMemoryAndPersistent(modifiedSince, shouldGrandfather, [clearTasksHandler] { });
        }
    }

    if (session)
        session->removeNetworkWebsiteData(modifiedSince, std::nullopt, [clearTasksHandler] { });

    if (websiteDataTypes.contains(WebsiteDataType::MemoryCache))
        CrossOriginPreflightResultCache::singleton().clear();

    if (websiteDataTypes.contains(WebsiteDataType::DiskCache) && session) {
        if (RefPtr cache = session->cache())
            cache->clear(modifiedSince, [clearTasksHandler] { });
    }

    if (websiteDataTypes.contains(WebsiteDataType::PrivateClickMeasurements) && session)
        session->clearPrivateClickMeasurement([clearTasksHandler] { });

#if HAVE(ALTERNATIVE_SERVICE)
    if (websiteDataTypes.contains(WebsiteDataType::AlternativeServices) && session)
        session->clearAlternativeServices(modifiedSince);
#endif

#if ENABLE(CONTENT_EXTENSIONS)
    if (websiteDataTypes.contains(WebsiteDataType::DiskCache) && session)
        session->clearResourceMonitorThrottlerData([clearTasksHandler] { });
#endif

    if (NetworkStorageManager::canHandleTypes(websiteDataTypes) && session)
        session->storageManager().deleteDataModifiedSince(websiteDataTypes, modifiedSince, [clearTasksHandler] { });
}

enum class CacheRecordsToDelete : bool { AllTypes, CompressionDictionariesOnly };

static void deleteCacheRecordsForOrigin(NetworkCache::Cache& cache, const ClientOrigin& origin, CacheRecordsToDelete recordsToDelete, Ref<WTF::CallbackAggregator>&& clearTasksHandler)
{
    Vector<NetworkCache::Key> cacheKeysToDelete;
    RegistrableDomain topDomain = RegistrableDomain::uncheckedCreateFromHost(origin.topOrigin.host());
    String cachePartition = origin.clientOrigin == origin.topOrigin ? emptyString() : (topDomain.isEmpty() ? emptyString() : topDomain.string());
    // A first-party origin has no partition of its own, so its traversal sees every origin's
    // records; only whole-disk-cache removal is allowed to take them all.
    bool shouldClearAllEntriesInPartition = origin.clientOrigin == origin.topOrigin && recordsToDelete == CacheRecordsToDelete::AllTypes;
    auto matches = [shouldClearAllEntriesInPartition, clientOrigin = origin.clientOrigin](const std::optional<URL>& url) {
        return shouldClearAllEntriesInPartition || (url && SecurityOriginData::fromURLWithoutStrictOpaqueness(*url) == clientOrigin);
    };
    // A dictionary is indexed when it is registered, before its record has been written, so the
    // traversal below cannot see one that was registered moments ago. Take those now, and remove
    // only what was registered by this point, since the same key is reused when a dictionary is
    // registered again.
    auto deletionTime = WallTime::now();
    for (auto& key : cache.compressionDictionaryKeys(cachePartition)) {
        if (matches(URL { key.identifier().impl() }))
            cacheKeysToDelete.append(key);
    }
    // Likewise, a resource stored moments ago may still be waiting to be written.
    if (recordsToDelete == CacheRecordsToDelete::AllTypes) {
        for (auto& key : cache.pendingKeys({ NetworkCache::RecordType::Resource }, cachePartition)) {
            if (matches(URL { key.identifier().impl() }))
                cacheKeysToDelete.append(key);
        }
    }

    auto recordHandler = [cache = Ref { cache }, clearTasksHandler = WTF::move(clearTasksHandler), shouldClearAllEntriesInPartition, matches = WTF::move(matches), cachePartition, deletionTime, cacheKeysToDelete = WTF::move(cacheKeysToDelete)](auto* traversalRecord) mutable {
        if (traversalRecord) {
            ASSERT_UNUSED(cachePartition, equalIgnoringNullity(traversalRecord->record.key.partition(), cachePartition));
            if (shouldClearAllEntriesInPartition || matches(traversalRecord->url()))
                cacheKeysToDelete.append(traversalRecord->record.key);
            return;
        }

        cache->remove(cacheKeysToDelete, [clearTasksHandler] { }, deletionTime);
    };

    if (recordsToDelete == CacheRecordsToDelete::CompressionDictionariesOnly)
        cache.traverseCompressionDictionaryRecords(cachePartition, WTF::move(recordHandler));
    else
        cache.traverseRecords(cachePartition, WTF::move(recordHandler));
}

void NetworkProcess::deleteWebsiteDataForOrigin(PAL::SessionID sessionID, OptionSet<WebsiteDataType> websiteDataTypes, const ClientOrigin& origin, CompletionHandler<void()>&& completionHandler)
{
    auto clearTasksHandler = WTF::CallbackAggregator::create([completionHandler = WTF::move(completionHandler)]() mutable {
        completionHandler();
        RELEASE_LOG(Storage, "NetworkProcess::deleteWebsiteDataForOrigin finished deleting data");
    });
    RELEASE_LOG(Storage, "NetworkProcess::deleteWebsiteDataForOrigin started to delete data for session %" PRIu64, sessionID.toUInt64());

    CheckedPtr session = networkSession(sessionID);
    if (websiteDataTypes.contains(WebsiteDataType::Cookies)) {
        if (CheckedPtr networkStorageSession = storageSession(sessionID))
            networkStorageSession->deleteCookies(origin, [clearTasksHandler] { });

        // Compression dictionaries are cleared along with cookies, see
        // https://github.com/w3c/webappsec-clear-site-data/pull/94.
        if (!websiteDataTypes.contains(WebsiteDataType::DiskCache) && !sessionID.isEphemeral() && session) {
            if (RefPtr cache = session->cache())
                deleteCacheRecordsForOrigin(*cache, origin, CacheRecordsToDelete::CompressionDictionariesOnly, clearTasksHandler.copyRef());
        }
    }
    if (websiteDataTypes.contains(WebsiteDataType::DiskCache) && !sessionID.isEphemeral() && session) {
        if (RefPtr cache = session->cache())
            deleteCacheRecordsForOrigin(*cache, origin, CacheRecordsToDelete::AllTypes, clearTasksHandler.copyRef());
    }
    if (NetworkStorageManager::canHandleTypes(websiteDataTypes) && session)
        session->storageManager().deleteData(websiteDataTypes, origin, [clearTasksHandler] { });

    bool clearServiceWorkers = websiteDataTypes.contains(WebsiteDataType::DOMCache) || websiteDataTypes.contains(WebsiteDataType::ServiceWorkerRegistrations);
    if (clearServiceWorkers && !sessionID.isEphemeral() && session)
        protect(session->ensureSWServer())->clear(origin, [clearTasksHandler] { });
}

void NetworkProcess::deleteWebsiteDataForOrigins(PAL::SessionID sessionID, OptionSet<WebsiteDataType> websiteDataTypes, const Vector<SecurityOriginData>& originDatas, const Vector<String>& cookieHostNames, const Vector<String>& HSTSCacheHostNames, const Vector<RegistrableDomain>& registrableDomains, CompletionHandler<void()>&& completionHandler)
{
    auto clearTasksHandler = WTF::CallbackAggregator::create([completionHandler = WTF::move(completionHandler)]() mutable {
        completionHandler();
        RELEASE_LOG(Storage, "NetworkProcess::deleteWebsiteDataForOrigins finished deleting data");
    });

    RELEASE_LOG(Storage, "NetworkProcess::deleteWebsiteDataForOrigins started to delete data for session %" PRIu64, sessionID.toUInt64());
    CheckedPtr session = networkSession(sessionID);

    Borrow borrowedCookieHostNames = cookieHostNames;
    if (websiteDataTypes.contains(WebsiteDataType::Cookies)) {
        if (CheckedPtr networkStorageSession = storageSession(sessionID))
            networkStorageSession->deleteCookiesForHostnames(borrowedCookieHostNames->span(), [clearTasksHandler] { });
    }

#if PLATFORM(COCOA) || USE(SOUP)
    if (websiteDataTypes.contains(WebsiteDataType::HSTSCache))
        deleteHSTSCacheForHostNames(sessionID, HSTSCacheHostNames);
#endif

#if HAVE(ALTERNATIVE_SERVICE)
    if (websiteDataTypes.contains(WebsiteDataType::AlternativeServices) && session) {
        auto hosts = originDatas.map([](auto& originData) {
            return originData.host();
        });
        session->deleteAlternativeServicesForHostNames(hosts);
    }
#endif

    Borrow borrowedOriginDatas = originDatas;
    if (websiteDataTypes.contains(WebsiteDataType::PrivateClickMeasurements) && session) {
        for (auto& originData : borrowedOriginDatas)
            session->clearPrivateClickMeasurementForRegistrableDomain(RegistrableDomain::uncheckedCreateFromHost(originData.host()), [clearTasksHandler] { });
    }

    bool clearServiceWorkers = websiteDataTypes.contains(WebsiteDataType::DOMCache) || websiteDataTypes.contains(WebsiteDataType::ServiceWorkerRegistrations);
    if (clearServiceWorkers && !sessionID.isEphemeral() && session) {
        Ref server = session->ensureSWServer();
        for (auto& originData : borrowedOriginDatas) {
            server->clear(originData, [clearTasksHandler] { });

#if ENABLE(WEB_PUSH_NOTIFICATIONS)
            session->notificationManager().removePushSubscriptionsForOrigin(SecurityOriginData { originData }, [clearTasksHandler](auto&&) { });
#endif
        }
    }

    if (websiteDataTypes.contains(WebsiteDataType::MemoryCache))
        CrossOriginPreflightResultCache::singleton().clear();

    if (websiteDataTypes.contains(WebsiteDataType::DiskCache) && session) {
        if (RefPtr cache = session->cache())
            cache->deleteData(originDatas, [clearTasksHandler] { });
    }

    if (websiteDataTypes.contains(WebsiteDataType::Credentials)) {
        if (CheckedPtr storage = storageSession(sessionID)) {
            for (auto& originData : borrowedOriginDatas)
                storage->credentialStorage().removeCredentialsWithOrigin(originData);
        }
        if (session)
            session->removeCredentialsForOrigins(originDatas);
    }

    Borrow borrowedRegistrableDomains = registrableDomains;
    if (websiteDataTypes.contains(WebsiteDataType::ResourceLoadStatistics) && session) {
        for (auto& domain : borrowedRegistrableDomains) {
            if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics())
                resourceLoadStatistics->removeDataForDomain(domain, [clearTasksHandler] { });
        }
    }

    if (NetworkStorageManager::canHandleTypes(websiteDataTypes) && session)
        session->storageManager().deleteData(websiteDataTypes, originDatas, [clearTasksHandler] { });

    if (session) {
        HashSet<WebCore::RegistrableDomain> domainsToDeleteNetworkDataFor;
        for (auto& originData : borrowedOriginDatas)
            domainsToDeleteNetworkDataFor.add(WebCore::RegistrableDomain::uncheckedCreateFromHost(originData.host()));
        for (auto& cookieHostName : borrowedCookieHostNames)
            domainsToDeleteNetworkDataFor.add(WebCore::RegistrableDomain::uncheckedCreateFromHost(cookieHostName));
        for (auto& cacheHostName : borrow(HSTSCacheHostNames))
            domainsToDeleteNetworkDataFor.add(WebCore::RegistrableDomain::uncheckedCreateFromHost(cacheHostName));
        for (auto& domain : borrowedRegistrableDomains)
            domainsToDeleteNetworkDataFor.add(domain);

        session->removeNetworkWebsiteData(std::nullopt, WTF::move(domainsToDeleteNetworkDataFor), [clearTasksHandler] { });
    }
}

static Vector<String> filterForRegistrableDomains(const Vector<RegistrableDomain>& registrableDomains, const HashSet<String>& foundValues)
{
    Vector<String> result;
    for (const auto& value : foundValues) {
        if (registrableDomains.contains(RegistrableDomain::uncheckedCreateFromHost(value)))
            result.append(value);
    }
    
    return result;
}

static Vector<WebCore::SecurityOriginData> filterForRegistrableDomains(const HashSet<WebCore::SecurityOriginData>& origins, const Vector<RegistrableDomain>& domainsToDelete, HashSet<RegistrableDomain>& domainsDeleted)
{
    Vector<SecurityOriginData> originsDeleted;
    for (const auto& origin : origins) {
        auto domain = RegistrableDomain::uncheckedCreateFromHost(origin.host());
        if (!domainsToDelete.contains(domain))
            continue;
        originsDeleted.append(origin);
        domainsDeleted.add(domain);
    }

    return originsDeleted;
}

void NetworkProcess::deleteAndRestrictWebsiteDataForRegistrableDomains(PAL::SessionID sessionID, OptionSet<WebsiteDataType> websiteDataTypes, RegistrableDomainsToDeleteOrRestrictWebsiteDataFor&& domains, CompletionHandler<void(HashSet<RegistrableDomain>&&)>&& completionHandler)
{
    RELEASE_LOG(Storage, "NetworkProcess::deleteAndRestrictWebsiteDataForRegistrableDomains started to delete and restrict data for session %" PRIu64 " with candidate domains - %zu domainsToDeleteAllCookiesFor, %zu domainsToDeleteAllButHttpOnlyCookiesFor, %zu domainsToDeleteAllScriptWrittenStorageFor", sessionID.toUInt64(), domains.domainsToDeleteAllCookiesFor.size(), domains.domainsToDeleteAllButHttpOnlyCookiesFor.size(), domains.domainsToDeleteAllScriptWrittenStorageFor.size());
    CheckedPtr session = networkSession(sessionID);

    OptionSet<WebsiteDataFetchOption> fetchOptions = WebsiteDataFetchOption::DoNotCreateProcesses;

    struct CallbackAggregator final : public ThreadSafeRefCounted<CallbackAggregator> {
        explicit CallbackAggregator(CompletionHandler<void(HashSet<RegistrableDomain>&&)>&& completionHandler)
            : m_completionHandler(WTF::move(completionHandler))
        {
        }
        
        ~CallbackAggregator()
        {
            RunLoop::mainSingleton().dispatch([completionHandler = WTF::move(m_completionHandler), domains = WTF::move(m_domains)] () mutable {
                RELEASE_LOG(Storage, "NetworkProcess::deleteAndRestrictWebsiteDataForRegistrableDomains finished deleting and restricting data");
                completionHandler(WTF::move(domains));
            });
        }
        
        CompletionHandler<void(HashSet<RegistrableDomain>&&)> m_completionHandler;
        HashSet<RegistrableDomain> m_domains;
    };
    
    auto callbackAggregator = adoptRef(*new CallbackAggregator([completionHandler = WTF::move(completionHandler)] (HashSet<RegistrableDomain>&& domainsWithData) mutable {
        RunLoop::mainSingleton().dispatch([completionHandler = WTF::move(completionHandler), domainsWithData = WTF::move(domainsWithData)] mutable {
            completionHandler(WTF::move(domainsWithData));
        });
    }));

    HashSet<String> hostNamesWithHSTSCache;
    auto domainsToDeleteAllScriptWrittenStorageFor = domains.domainsToDeleteAllScriptWrittenStorageFor;
    if (websiteDataTypes.contains(WebsiteDataType::Cookies)) {
        if (CheckedPtr networkStorageSession = storageSession(sessionID)) {
            HashSet<String> hostNamesWithCookies;
            networkStorageSession->getHostnamesWithCookies(hostNamesWithCookies);

            const auto hostnamesWithCookiesToDelete = filterForRegistrableDomains(domains.domainsToDeleteAllCookiesFor, hostNamesWithCookies);
            networkStorageSession->deleteCookiesForHostnames(hostnamesWithCookiesToDelete, WebCore::IncludeHttpOnlyCookies::Yes, ScriptWrittenCookiesOnly::No, ExemptAllowlistedCookies::Yes, [callbackAggregator] { });

#if ENABLE(JS_COOKIE_CHECKING)
            const auto hostnamesWithScriptWrittenCookiesToDelete = filterForRegistrableDomains(domains.domainsToDeleteAllScriptWrittenStorageFor, hostNamesWithCookies);
            networkStorageSession->deleteCookiesForHostnames(hostnamesWithScriptWrittenCookiesToDelete, WebCore::IncludeHttpOnlyCookies::No, ScriptWrittenCookiesOnly::Yes, ExemptAllowlistedCookies::Yes, [callbackAggregator] { });
#else
            const Vector<String> hostnamesWithScriptWrittenCookiesToDelete;
#endif
            for (const auto& host : hostnamesWithCookiesToDelete)
                callbackAggregator->m_domains.add(RegistrableDomain::uncheckedCreateFromHost(host));

            const auto hostnamesWithCookiesToDeleteAllButHttpOnly = filterForRegistrableDomains(domains.domainsToDeleteAllButHttpOnlyCookiesFor, hostNamesWithCookies);
            networkStorageSession->deleteCookiesForHostnames(hostnamesWithCookiesToDeleteAllButHttpOnly, WebCore::IncludeHttpOnlyCookies::No, ScriptWrittenCookiesOnly::No, ExemptAllowlistedCookies::Yes, [callbackAggregator] { });

            for (const auto& host : hostnamesWithCookiesToDeleteAllButHttpOnly)
                callbackAggregator->m_domains.add(RegistrableDomain::uncheckedCreateFromHost(host));
            RELEASE_LOG(Storage, "NetworkProcess::deleteAndRestrictWebsiteDataForRegistrableDomains deleted cookies for session %" PRIu64 " - %zu domainsToDeleteAllCookiesFor, %zu domainsToDeleteAllButHttpOnlyCookiesFor, %zu domainsToDeleteAllScriptWrittenStorageFor", sessionID.toUInt64(), hostnamesWithCookiesToDelete.size(), hostnamesWithCookiesToDeleteAllButHttpOnly.size(), hostnamesWithScriptWrittenCookiesToDelete.size());
        }
    }

#if PLATFORM(COCOA) || USE(SOUP)
    if (websiteDataTypes.contains(WebsiteDataType::HSTSCache)) {
        hostNamesWithHSTSCache = this->hostNamesWithHSTSCache(sessionID);
        const auto hostnamesWithHSTSToDelete = filterForRegistrableDomains(domainsToDeleteAllScriptWrittenStorageFor, hostNamesWithHSTSCache);

        for (const auto& host : hostnamesWithHSTSToDelete)
            callbackAggregator->m_domains.add(RegistrableDomain::uncheckedCreateFromHost(host));

        deleteHSTSCacheForHostNames(sessionID, hostnamesWithHSTSToDelete);
    }
#endif

#if HAVE(ALTERNATIVE_SERVICE)
    if (websiteDataTypes.contains(WebsiteDataType::AlternativeServices) && session) {
        auto registrableDomainsToDelete = domainsToDeleteAllScriptWrittenStorageFor.map([](auto& domain) {
            return domain.string();
        });
        session->deleteAlternativeServicesForHostNames(registrableDomainsToDelete);
    }
#endif

    if (websiteDataTypes.contains(WebsiteDataType::Credentials)) {
        if (CheckedPtr session = storageSession(sessionID)) {
            auto origins = session->credentialStorage().originsWithCredentials();
            const auto originsToDelete = filterForRegistrableDomains(origins, domainsToDeleteAllScriptWrittenStorageFor, callbackAggregator->m_domains);
            for (auto& origin : originsToDelete)
                session->credentialStorage().removeCredentialsWithOrigin(origin);
        }

        if (session) {
            auto origins = session->originsWithCredentials();
            auto originsToDelete = filterForRegistrableDomains(origins, domainsToDeleteAllScriptWrittenStorageFor, callbackAggregator->m_domains);
            session->removeCredentialsForOrigins(originsToDelete);
        }
    }
    
    bool clearServiceWorkers = websiteDataTypes.contains(WebsiteDataType::DOMCache) || websiteDataTypes.contains(WebsiteDataType::ServiceWorkerRegistrations);
    if (clearServiceWorkers && session && session->hasServiceWorkerDatabasePath()) {
        protect(session->ensureSWServer())->getOriginsWithRegistrations([domainsToDeleteAllScriptWrittenStorageFor, callbackAggregator, weakSession = WeakPtr { *session }](const HashSet<SecurityOriginData>& securityOrigins) mutable {
            for (auto& securityOrigin : securityOrigins) {
                if (!domainsToDeleteAllScriptWrittenStorageFor.contains(RegistrableDomain::uncheckedCreateFromHost(securityOrigin.host())))
                    continue;
                callbackAggregator->m_domains.add(RegistrableDomain::uncheckedCreateFromHost(securityOrigin.host()));
                if (CheckedPtr session = weakSession) {
                    protect(session->ensureSWServer())->clear(securityOrigin, [callbackAggregator] { });

#if ENABLE(WEB_PUSH_NOTIFICATIONS)
#if ENABLE(DECLARATIVE_WEB_PUSH)
                    if (session->isDeclarativeWebPushEnabled())
                        continue;
#endif
                    session->notificationManager().removePushSubscriptionsForOrigin(SecurityOriginData { securityOrigin }, [callbackAggregator](auto&&) { });
#endif
                }
            }
        });
    }

    if (websiteDataTypes.contains(WebsiteDataType::DiskCache) && session) {
        if (RefPtr cache = session->cache()) {
            cache->deleteDataForRegistrableDomains(domainsToDeleteAllScriptWrittenStorageFor, [callbackAggregator](auto&& deletedDomains) mutable {
                for (auto domain : deletedDomains)
                    callbackAggregator->m_domains.add(WTF::move(domain));
            });
        }
    }

    if (NetworkStorageManager::canHandleTypes(websiteDataTypes) && session) {
        session->storageManager().deleteDataForRegistrableDomains(websiteDataTypes, domainsToDeleteAllScriptWrittenStorageFor, [callbackAggregator](auto&& deletedDomains) mutable {
            for (auto domain : deletedDomains)
                callbackAggregator->m_domains.add(WTF::move(domain));
        });
    }

    auto dataTypesForUIProcess = WebsiteData::filter(websiteDataTypes, WebsiteDataProcessType::UI);
    if (!dataTypesForUIProcess.isEmpty() && !domainsToDeleteAllScriptWrittenStorageFor.isEmpty()) {
        CompletionHandler<void(const HashSet<RegistrableDomain>&)> completionHandler = [callbackAggregator] (const HashSet<RegistrableDomain>& domains) {
            for (auto& domain : domains)
                callbackAggregator->m_domains.add(domain);
        };
        protect(parentProcessConnection())->sendWithAsyncReply(Messages::NetworkProcessProxy::DeleteWebsiteDataInUIProcessForRegistrableDomains(sessionID, dataTypesForUIProcess, fetchOptions, domainsToDeleteAllScriptWrittenStorageFor), WTF::move(completionHandler));
    }
}

void NetworkProcess::deleteCookiesForTesting(PAL::SessionID sessionID, RegistrableDomain domain, bool includeHttpOnlyCookies, CompletionHandler<void()>&& completionHandler)
{
    OptionSet<WebsiteDataType> cookieType = WebsiteDataType::Cookies;
    RegistrableDomainsToDeleteOrRestrictWebsiteDataFor toDeleteFor;
    if (includeHttpOnlyCookies)
        toDeleteFor.domainsToDeleteAllCookiesFor.append(domain);
    else
        toDeleteFor.domainsToDeleteAllButHttpOnlyCookiesFor.append(domain);

    deleteAndRestrictWebsiteDataForRegistrableDomains(sessionID, cookieType, WTF::move(toDeleteFor), [completionHandler = WTF::move(completionHandler)] (HashSet<RegistrableDomain>&& domainsDeletedFor) mutable {
        UNUSED_PARAM(domainsDeletedFor);
        completionHandler();
    });
}

void NetworkProcess::registrableDomainsWithWebsiteData(PAL::SessionID sessionID, OptionSet<WebsiteDataType> websiteDataTypes, CompletionHandler<void(HashSet<RegistrableDomain>&&)>&& completionHandler)
{
    CheckedPtr session = networkSession(sessionID);
    struct CallbackAggregator final : public ThreadSafeRefCounted<CallbackAggregator> {
        explicit CallbackAggregator(CompletionHandler<void(HashSet<RegistrableDomain>&&)>&& completionHandler)
            : m_completionHandler(WTF::move(completionHandler))
        {
        }
        
        ~CallbackAggregator()
        {
            RunLoop::mainSingleton().dispatch([completionHandler = WTF::move(m_completionHandler), websiteData = WTF::move(m_websiteData)] () mutable {
                HashSet<RegistrableDomain> domains;
                for (const auto& hostnameWithCookies : websiteData.hostNamesWithCookies)
                    domains.add(RegistrableDomain::uncheckedCreateFromHost(hostnameWithCookies));

                for (const auto& hostnameWithHSTS : websiteData.hostNamesWithHSTSCache)
                    domains.add(RegistrableDomain::uncheckedCreateFromHost(hostnameWithHSTS));

                for (const auto& entry : borrow(websiteData.entries))
                    domains.add(RegistrableDomain::uncheckedCreateFromHost(entry.origin.host()));

                completionHandler(WTF::move(domains));
            });
        }
        
        CompletionHandler<void(HashSet<RegistrableDomain>&&)> m_completionHandler;
        WebsiteData m_websiteData;
    };
    
    auto callbackAggregator = adoptRef(*new CallbackAggregator([completionHandler = WTF::move(completionHandler)] (HashSet<RegistrableDomain>&& domainsWithData) mutable {
        RunLoop::mainSingleton().dispatch([completionHandler = WTF::move(completionHandler), domainsWithData = WTF::move(domainsWithData)] mutable {
            completionHandler(WTF::move(domainsWithData));
        });
    }));
    
    auto& websiteData = callbackAggregator->m_websiteData;
    
    if (websiteDataTypes.contains(WebsiteDataType::Cookies)) {
        if (CheckedPtr networkStorageSession = storageSession(sessionID))
            networkStorageSession->getHostnamesWithCookies(websiteData.hostNamesWithCookies);
    }
    
#if PLATFORM(COCOA) || USE(SOUP)
    if (websiteDataTypes.contains(WebsiteDataType::HSTSCache))
        websiteData.hostNamesWithHSTSCache = hostNamesWithHSTSCache(sessionID);
#endif

    if (websiteDataTypes.contains(WebsiteDataType::Credentials)) {
        if (CheckedPtr networkStorageSession = storageSession(sessionID)) {
            auto securityOrigins = networkStorageSession->credentialStorage().originsWithCredentials();
            for (auto& securityOrigin : securityOrigins)
                callbackAggregator->m_websiteData.entries.append({ securityOrigin, WebsiteDataType::Credentials, 0 });
        }

        if (session) {
            for (auto origin : session->originsWithCredentials())
                callbackAggregator->m_websiteData.entries.append({ origin, WebsiteDataType::Credentials, 0 });
        }
    }
    
    if (websiteDataTypes.contains(WebsiteDataType::ServiceWorkerRegistrations) && session && session->hasServiceWorkerDatabasePath()) {
        protect(session->ensureSWServer())->getOriginsWithRegistrations([callbackAggregator](const HashSet<SecurityOriginData>& securityOrigins) mutable {
            for (auto& securityOrigin : securityOrigins)
                callbackAggregator->m_websiteData.entries.append({ securityOrigin, WebsiteDataType::ServiceWorkerRegistrations, 0 });
        });
    }
    
    if (websiteDataTypes.contains(WebsiteDataType::DiskCache) && session) {
        if (RefPtr cache = session->cache()) {
            cache->fetchData(false, [callbackAggregator](auto entries) mutable {
                callbackAggregator->m_websiteData.entries.appendVector(entries);
            });
        }
    }

    if (session) {
        session->storageManager().fetchData(websiteDataTypes, NetworkStorageManager::ShouldComputeSize::No, [callbackAggregator](auto entries) mutable {
            callbackAggregator->m_websiteData.entries.appendVector(WTF::move(entries));
        });
    }
}

void NetworkProcess::closeITPDatabase(PAL::SessionID sessionID, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        session->destroyResourceLoadStatistics(WTF::move(completionHandler));
        return;
    }

    completionHandler();
}

void NetworkProcess::downloadRequest(PAL::SessionID sessionID, DownloadID downloadID, const ResourceRequest& request, const std::optional<WebCore::SecurityOriginData>& topOrigin, std::optional<NavigatingToAppBoundDomain> isNavigatingToAppBoundDomain, OptionSet<WebCore::AdvancedPrivacyProtections> advancedPrivacyProtections, const String& suggestedFilename)
{
    protect(downloadManager())->startDownload(sessionID, downloadID, request, topOrigin, isNavigatingToAppBoundDomain, advancedPrivacyProtections, suggestedFilename);
}

void NetworkProcess::resumeDownload(PAL::SessionID sessionID, DownloadID downloadID, std::span<const uint8_t> resumeData, const String& path, WebKit::SandboxExtensionHandle&& sandboxExtensionHandle, CallDownloadDidStart callDownloadDidStart, std::span<const uint8_t> activityAccessToken)
{
    protect(downloadManager())->resumeDownload(sessionID, downloadID, resumeData, path, WTF::move(sandboxExtensionHandle), callDownloadDidStart, activityAccessToken);
}

void NetworkProcess::cancelDownload(DownloadID downloadID, CompletionHandler<void(std::span<const uint8_t>)>&& completionHandler)
{
    protect(downloadManager())->cancelDownload(downloadID, WTF::move(completionHandler));
}

#if PLATFORM(COCOA)
#if HAVE(MODERN_DOWNLOADPROGRESS)
void NetworkProcess::publishDownloadProgress(DownloadID downloadID, const URL& url, std::span<const uint8_t> bookmarkData, WebKit::UseDownloadPlaceholder useDownloadPlaceholder, std::span<const uint8_t> activityAccessToken)
{
    downloadManager().publishDownloadProgress(downloadID, url, bookmarkData, useDownloadPlaceholder, activityAccessToken);
}
#else
void NetworkProcess::publishDownloadProgress(DownloadID downloadID, const URL& url, SandboxExtension::Handle&& sandboxExtensionHandle)
{
    protect(downloadManager())->publishDownloadProgress(downloadID, url, WTF::move(sandboxExtensionHandle));
}
#endif
#endif

void NetworkProcess::findPendingDownloadLocation(NetworkDataTask& networkDataTask, ResponseCompletionHandler&& completionHandler, const ResourceResponse& response)
{
    String suggestedFilename = networkDataTask.suggestedFilename();

    // Some downloads might already have a destination.
    // e.g. A download the client attempted to resume, but we decided to force it to restart instead.
    // Skip the destination deciding callback in those cases.
    if (!networkDataTask.pendingDownloadLocation().isEmpty()) {
        auto downloadID = *networkDataTask.pendingDownloadID();
        Ref protectedTask = networkDataTask;
        completionHandler(PolicyAction::Download);
        if (protectedTask->state() == NetworkDataTask::State::Canceling || protectedTask->state() == NetworkDataTask::State::Completed)
            return;
        CheckedRef downloadManager = this->downloadManager();
        if (downloadManager->download(downloadID))
            return;
        downloadManager->downloadDestinationDecided(downloadID, WTF::move(protectedTask));
        return;
    }

    RefPtr connection = downloadProxyConnection();
    if (!connection) {
        RELEASE_LOG_ERROR(Network, "NetworkProcess::findPendingDownloadLocation: No download proxy connection for download %" PRIu64, networkDataTask.pendingDownloadID()->toUInt64());
        completionHandler(PolicyAction::Ignore);
        return;
    }

    connection->sendWithAsyncReply(Messages::DownloadProxy::DecideDestinationWithSuggestedFilename(response, suggestedFilename), [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler), networkDataTask = Ref { networkDataTask }] (String&& destination, SandboxExtension::Handle&& sandboxExtensionHandle, AllowOverwrite allowOverwrite, WebKit::UseDownloadPlaceholder usePlaceholder, URL&& alternatePlaceholderURL, SandboxExtension::Handle&& placeholderSandboxExtensionHandle, std::span<const uint8_t> placeholderBookmarkData, std::span<const uint8_t> activityAccessToken) mutable {
#if !HAVE(MODERN_DOWNLOADPROGRESS)
        UNUSED_PARAM(placeholderBookmarkData);
        UNUSED_PARAM(activityAccessToken);
#endif
        auto downloadID = *networkDataTask->pendingDownloadID();
        if (destination.isEmpty())
            return completionHandler(PolicyAction::Ignore);
        networkDataTask->setPendingDownloadLocation(destination, WTF::move(sandboxExtensionHandle), allowOverwrite == AllowOverwrite::Yes);

#if PLATFORM(COCOA)
        URL publishURL;
        if (usePlaceholder == UseDownloadPlaceholder::No && !alternatePlaceholderURL.isEmpty())
            publishURL = alternatePlaceholderURL;
        else
            publishURL = URL::fileURLWithFileSystemPath(destination);
        if (usePlaceholder == UseDownloadPlaceholder::Yes || !alternatePlaceholderURL.isEmpty())
#if HAVE(MODERN_DOWNLOADPROGRESS)
            publishDownloadProgress(downloadID, publishURL, placeholderBookmarkData, usePlaceholder, activityAccessToken);
#else
            publishDownloadProgress(downloadID, publishURL, WTF::move(placeholderSandboxExtensionHandle));
#endif // HAVE(MODERN_DOWNLOADPROGRESS)
#endif // PLATFORM(COCOA)

        completionHandler(PolicyAction::Download);
        if (networkDataTask->state() == NetworkDataTask::State::Canceling || networkDataTask->state() == NetworkDataTask::State::Completed)
            return;

        CheckedRef downloadManager = this->downloadManager();

        if (downloadManager->download(downloadID)) {
            // The completion handler already called dataTaskBecameDownloadTask().
            return;
        }

        downloadManager->downloadDestinationDecided(downloadID, WTF::move(networkDataTask));
    }, *networkDataTask.pendingDownloadID());
}

void NetworkProcess::dataTaskWithRequest(WebPageProxyIdentifier pageID, PAL::SessionID sessionID, WebCore::ResourceRequest&& request, const std::optional<WebCore::SecurityOriginData>& topOrigin, IPC::FormDataReference&& httpBody, CompletionHandler<void(std::optional<DataTaskIdentifier>)>&& completionHandler)
{
    request.setHTTPBody(httpBody.takeData());
    protect(networkSession(sessionID))->dataTaskWithRequest(pageID, WTF::move(request), topOrigin, [completionHandler = WTF::move(completionHandler)](auto dataTaskIdentifier) mutable {
        completionHandler(dataTaskIdentifier);
    });
}

void NetworkProcess::cancelDataTask(DataTaskIdentifier identifier, PAL::SessionID sessionID, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->cancelDataTask(identifier);
    completionHandler();
}

void NetworkProcess::setCacheModelSynchronouslyForTesting(CacheModel cacheModel, CompletionHandler<void()>&& completionHandler)
{
    setCacheModel(cacheModel);
    completionHandler();
}

void NetworkProcess::setCacheModel(CacheModel cacheModel)
{
    if (m_hasSetCacheModel && (cacheModel == m_cacheModel))
        return;

    m_hasSetCacheModel = true;
    m_cacheModel = cacheModel;

    forEachNetworkSession([](auto& session) {
        if (RefPtr cache = session.cache())
            cache->updateCapacity();
    });
}

void NetworkProcess::allowTLSCertificateChainForLocalPCMTesting(PAL::SessionID sessionID, const WebCore::CertificateInfo& certificateInfo)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->allowTLSCertificateChainForLocalPCMTesting(certificateInfo);
}

void NetworkProcess::logDiagnosticMessage(WebPageProxyIdentifier webPageProxyID, const String& message, const String& description, ShouldSample shouldSample)
{
    if (!DiagnosticLoggingClient::shouldLogAfterSampling(shouldSample))
        return;

    protect(parentProcessConnection())->send(Messages::NetworkProcessProxy::LogDiagnosticMessage(webPageProxyID, message, description, ShouldSample::No), 0);
}

void NetworkProcess::logDiagnosticMessageWithResult(WebPageProxyIdentifier webPageProxyID, const String& message, const String& description, DiagnosticLoggingResultType result, ShouldSample shouldSample)
{
    if (!DiagnosticLoggingClient::shouldLogAfterSampling(shouldSample))
        return;

    protect(parentProcessConnection())->send(Messages::NetworkProcessProxy::LogDiagnosticMessageWithResult(webPageProxyID, message, description, result, ShouldSample::No), 0);
}

void NetworkProcess::logDiagnosticMessageWithValue(WebPageProxyIdentifier webPageProxyID, const String& message, const String& description, double value, unsigned significantFigures, ShouldSample shouldSample)
{
    if (!DiagnosticLoggingClient::shouldLogAfterSampling(shouldSample))
        return;

    protect(parentProcessConnection())->send(Messages::NetworkProcessProxy::LogDiagnosticMessageWithValue(webPageProxyID, message, description, value, significantFigures, ShouldSample::No), 0);
}

void NetworkProcess::terminate()
{
    platformTerminate();
    AuxiliaryProcess::terminate();
}

void NetworkProcess::processWillSuspendImminentlyForTestingSync(CompletionHandler<void()>&& completionHandler)
{
    prepareToSuspend(true, MonotonicTime::now(), WTF::move(completionHandler));
}

void NetworkProcess::terminateRemoteWorkerContextConnectionWhenPossible(RemoteWorkerType workerType, PAL::SessionID sessionID, const WebCore::RegistrableDomain& registrableDomain, WebCore::ProcessIdentifier processIdentifier)
{
    CheckedPtr session = networkSession(sessionID);
    if (!session)
        return;

    switch (workerType) {
    case RemoteWorkerType::ServiceWorker:
        if (RefPtr swServer = session->swServer())
            swServer->terminateContextConnectionWhenPossible(registrableDomain, processIdentifier);
        break;
    case RemoteWorkerType::SharedWorker:
        if (CheckedPtr sharedWorkerServer = session->sharedWorkerServer())
            sharedWorkerServer->terminateContextConnectionWhenPossible(registrableDomain, processIdentifier);
        break;
    }
}

void NetworkProcess::runningOrTerminatingServiceWorkerCountForTesting(PAL::SessionID sessionID, CompletionHandler<void(unsigned)>&& completionHandler) const
{
    CheckedPtr session = networkSession(sessionID);
    if (!session)
        return completionHandler(0);

    completionHandler(session->ensureSWServer().runningOrTerminatingCount());
}

void NetworkProcess::loadersAwaitingWebProcessTransferCountForTesting(PAL::SessionID sessionID, CompletionHandler<void(uint64_t)>&& completionHandler) const
{
    CheckedPtr session = networkSession(sessionID);
    if (!session)
        return completionHandler(0);

    completionHandler(session->loadersAwaitingWebProcessTransferCount());
}

void NetworkProcess::webProcessConnectionCountForTesting(PAL::SessionID sessionID, CompletionHandler<void(uint64_t)>&& completionHandler) const
{
    uint64_t count = 0;
    for (auto& connection : m_webProcessConnections.values()) {
        if (connection->sessionID() == sessionID)
            ++count;
    }
    completionHandler(count);
}

void NetworkProcess::isStorageSuspendedForTesting(PAL::SessionID sessionID, CompletionHandler<void(bool)>&& completionHandler)
{
    CheckedPtr session = networkSession(sessionID);
    if (!session)
        return completionHandler(true);

    completionHandler(session->storageManager().isSuspended());
}

void NetworkProcess::canPrefetchDNSForTesting(PAL::SessionID sessionID, CompletionHandler<void(bool)>&& completionHandler)
{
    CheckedPtr session = networkSession(sessionID);
    if (!session)
        return completionHandler(true);

    completionHandler(session->canPrefetchDNS());
}

void NetworkProcess::prefetchedDNSHostnameCountForTesting(CompletionHandler<void(uint64_t)>&& completionHandler) const
{
    completionHandler(WebCore::prefetchedHostnameCountForTesting());
}

void NetworkProcess::prepareToSuspend(bool isSuspensionImminent, MonotonicTime estimatedSuspendTime, CompletionHandler<void()>&& completionHandler)
{
#if !RELEASE_LOG_DISABLED
    auto nowTime = MonotonicTime::now();
    double remainingRunTime = estimatedSuspendTime > nowTime ? (estimatedSuspendTime - nowTime).value() : 0.0;
#endif
    RELEASE_LOG(ProcessSuspension, "%p - NetworkProcess::prepareToSuspend(), isSuspensionImminent=%d, remainingRunTime=%fs", this, isSuspensionImminent, remainingRunTime);

    m_isSuspended = true;
    lowMemoryHandler(Critical::Yes);

    RefPtr callbackAggregator = CallbackAggregator::create([weakThis = WeakPtr { *this }, completionHandler = WTF::move(completionHandler)]() mutable {
        RELEASE_LOG(ProcessSuspension, "%p - NetworkProcess::prepareToSuspend() Process is ready to suspend", weakThis.get());
        completionHandler();
    });
    
    WebResourceLoadStatisticsStore::suspend([callbackAggregator] { });
    PCM::PersistentStore::prepareForProcessToSuspend([callbackAggregator] { });

    forEachNetworkSession([&] (auto& session) {
        platformFlushCookies(session.sessionID(), [callbackAggregator] { });
        session.storageManager().suspend([callbackAggregator] { });
    });

    for (Ref storageManager : m_closingStorageManagers)
        storageManager->suspend([callbackAggregator] { });
}

void NetworkProcess::applicationDidEnterBackground()
{
    m_downloadManager.applicationDidEnterBackground();
}

void NetworkProcess::applicationWillEnterForeground()
{
    m_downloadManager.applicationWillEnterForeground();
}

void NetworkProcess::processDidResume(bool forForegroundActivity)
{
    RELEASE_LOG(ProcessSuspension, "%p - NetworkProcess::processDidResume() forForegroundActivity=%d", this, forForegroundActivity);

    m_isSuspended = false;

    WebResourceLoadStatisticsStore::resume();
    PCM::PersistentStore::processDidResume();

    forEachNetworkSession([](auto& session) {
        session.storageManager().resume();
    });

    for (Ref storageManager : m_closingStorageManagers)
        storageManager->resume();
}

#if PLATFORM(MAC)
void NetworkProcess::systemProxySettingsChanged()
{
    forEachNetworkSession([](NetworkSession& session) {
        downcast<NetworkSessionCocoa>(session).systemProxySettingsChanged();
    });
}

void NetworkProcess::systemDidWake()
{
    forEachNetworkSession([](auto& session) {
        session.privateClickMeasurement().checkAttributionTimer();
    });
}
#endif

#if USE(SOUP)
void NetworkProcess::prefetchDNS(const String& hostname)
{
    WebCore::prefetchDNS(hostname);
}
#endif

void NetworkProcess::registerURLSchemeAsSecure(const String& scheme) const
{
    LegacySchemeRegistry::registerURLSchemeAsSecure(scheme);
}

void NetworkProcess::registerURLSchemeAsBypassingContentSecurityPolicy(const String& scheme) const
{
    LegacySchemeRegistry::registerURLSchemeAsBypassingContentSecurityPolicy(scheme);
}

void NetworkProcess::registerURLSchemeAsLocal(const String& scheme) const
{
    LegacySchemeRegistry::registerURLSchemeAsLocal(scheme);
}

#if ENABLE(ALL_LEGACY_REGISTERED_SPECIAL_URL_SCHEMES)
void NetworkProcess::registerURLSchemeAsNoAccess(const String& scheme) const
{
    LegacySchemeRegistry::registerURLSchemeAsNoAccess(scheme);
}
#endif

void NetworkProcess::syncLocalStorage(CompletionHandler<void()>&& completionHandler)
{
    auto aggregator = CallbackAggregator::create(WTF::move(completionHandler));
    forEachNetworkSession([&](auto& session) {
        session.storageManager().syncLocalStorage([aggregator] { });
    });
}

void NetworkProcess::storeServiceWorkerRegistrations(PAL::SessionID sessionID, CompletionHandler<void()>&& completionHandler)
{
    CheckedPtr session = networkSession(sessionID);
    RefPtr server = session ? session->swServer() : nullptr;
    if (!server)
        return completionHandler();

    server->storeRegistrationsOnDisk(WTF::move(completionHandler));
}

void NetworkProcess::resetQuota(PAL::SessionID sessionID, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID))
        return session->storageManager().resetQuotaForTesting(WTF::move(completionHandler));

    completionHandler();
}

void NetworkProcess::setOriginQuotaRatioEnabledForTesting(PAL::SessionID sessionID, bool enabled, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID))
        return session->storageManager().setOriginQuotaRatioEnabledForTesting(enabled, WTF::move(completionHandler));

    completionHandler();
}

void NetworkProcess::resetStoragePersistedState(PAL::SessionID sessionID, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->storageManager().resetStoragePersistedState(WTF::move(completionHandler));
    else
        completionHandler();
}

void NetworkProcess::cloneSessionStorageForWebPage(PAL::SessionID sessionID, WebPageProxyIdentifier sourcePage, WebPageProxyIdentifier destinationPage)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->storageManager().cloneSessionStorageForWebPage(sourcePage, destinationPage);
}

void NetworkProcess::didIncreaseQuota(PAL::SessionID sessionID, ClientOrigin&& origin, QuotaIncreaseRequestIdentifier identifier, std::optional<uint64_t> newQuota)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->storageManager().didIncreaseQuota(WTF::move(origin), identifier, newQuota);
}

void NetworkProcess::renameOriginInWebsiteData(PAL::SessionID sessionID, SecurityOriginData&& oldOrigin, SecurityOriginData&& newOrigin, OptionSet<WebsiteDataType> dataTypes, CompletionHandler<void()>&& completionHandler)
{
    auto aggregator = CallbackAggregator::create(WTF::move(completionHandler));

    if (oldOrigin.isNull() || newOrigin.isNull())
        return;

    if (CheckedPtr session = networkSession(sessionID))
        session->storageManager().moveData(dataTypes, WTF::move(oldOrigin), WTF::move(newOrigin), [aggregator] { });
}

void NetworkProcess::websiteDataOriginDirectoryForTesting(PAL::SessionID sessionID, ClientOrigin&& origin, OptionSet<WebsiteDataType> dataType, CompletionHandler<void(const String&)>&& completionHandler)
{
    if (!dataType.hasExactlyOneBitSet()) {
        ASSERT_NOT_REACHED();
        return;
    }
    
    CheckedPtr session = networkSession(sessionID);
    if (!session)
        return completionHandler({ });

    session->storageManager().getOriginDirectory(WTF::move(origin), *dataType.toSingleValue(), WTF::move(completionHandler));
}

void NetworkProcess::processNotificationEvent(NotificationData&& data, NotificationEventType eventType, CompletionHandler<void(bool)>&& callback)
{
    CheckedPtr session = networkSession(data.sourceSession);
    if (!session) {
        callback(false);
        return;
    }

    protect(session->ensureSWServer())->processNotificationEvent(WTF::move(data), eventType, WTF::move(callback));
}

void NetworkProcess::getAllBackgroundFetchIdentifiers(PAL::SessionID sessionID, CompletionHandler<void(Vector<String>&&)>&& callback)
{
    CheckedPtr session = networkSession(sessionID);
    if (!session) {
        callback({ });
        return;
    }

    session->getAllBackgroundFetchIdentifiers(WTF::move(callback));
}

void NetworkProcess::getBackgroundFetchState(PAL::SessionID sessionID, const String& identifier, CompletionHandler<void(std::optional<BackgroundFetchState>&&)>&& callback)
{
    CheckedPtr session = networkSession(sessionID);
    if (!session) {
        callback({ });
        return;
    }

    session->getBackgroundFetchState(identifier, WTF::move(callback));
}

void NetworkProcess::abortBackgroundFetch(PAL::SessionID sessionID, const String& identifier, CompletionHandler<void()>&& callback)
{
    CheckedPtr session = networkSession(sessionID);
    if (!session) {
        callback();
        return;
    }

    session->abortBackgroundFetch(identifier, WTF::move(callback));
}

void NetworkProcess::pauseBackgroundFetch(PAL::SessionID sessionID, const String& identifier, CompletionHandler<void()>&& callback)
{
    CheckedPtr session = networkSession(sessionID);
    if (!session) {
        callback();
        return;
    }

    session->pauseBackgroundFetch(identifier, WTF::move(callback));
}

void NetworkProcess::resumeBackgroundFetch(PAL::SessionID sessionID, const String& identifier, CompletionHandler<void()>&& callback)
{
    CheckedPtr session = networkSession(sessionID);
    if (!session) {
        callback();
        return;
    }

    session->resumeBackgroundFetch(identifier, WTF::move(callback));
}

void NetworkProcess::clickBackgroundFetch(PAL::SessionID sessionID, const String& identifier, CompletionHandler<void()>&& callback)
{
    CheckedPtr session = networkSession(sessionID);
    if (!session) {
        callback();
        return;
    }

    session->clickBackgroundFetch(identifier, WTF::move(callback));
}
#if ENABLE(WEB_PUSH_NOTIFICATIONS)

void NetworkProcess::getPendingPushMessage(PAL::SessionID sessionID, CompletionHandler<void(const std::optional<WebPushMessage>&)>&& callback)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        RELEASE_LOG(Push, "NetworkProcess getting pending push messages for session ID %" PRIu64, sessionID.toUInt64());
        session->notificationManager().getPendingPushMessage(WTF::move(callback));
        return;
    }

    RELEASE_LOG(Push, "NetworkProcess could not find session for ID %llu to get pending push messages", sessionID.toUInt64());
    callback(std::nullopt);
}

void NetworkProcess::getPendingPushMessages(PAL::SessionID sessionID, CompletionHandler<void(const Vector<WebPushMessage>&)>&& callback)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        LOG(Notifications, "NetworkProcess getting pending push messages for session ID %" PRIu64, sessionID.toUInt64());
        session->notificationManager().getPendingPushMessages(WTF::move(callback));
        return;
    }

    LOG(Notifications, "NetworkProcess could not find session for ID %llu to get pending push messages", sessionID.toUInt64());
    callback({ });
}

void NetworkProcess::getPendingNotificationClicks(PAL::SessionID sessionID, CompletionHandler<void(Vector<WebCore::NotificationData>&&)>&& callback)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        RELEASE_LOG(Push, "NetworkProcess getting pending notification clicks for session ID %" PRIu64, sessionID.toUInt64());
        session->notificationManager().getPendingNotificationClicks(WTF::move(callback));
        return;
    }

    RELEASE_LOG(Push, "NetworkProcess could not find session for ID %" PRIu64 " to get pending notification clicks", sessionID.toUInt64());
    callback({ });
}

void NetworkProcess::processPushMessage(PAL::SessionID sessionID, WebPushMessage&& pushMessage, PushPermissionState permissionState, bool builtInNotficationsEnabled, CompletionHandler<void(bool, std::optional<WebCore::NotificationPayload>&&)>&& callback)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        RELEASE_LOG(Push, "Networking process handling a push message from UI process in session %llu", sessionID.toUInt64());
        auto origin = SecurityOriginData::fromURL(pushMessage.registrationURL);

        if (permissionState == PushPermissionState::Prompt) {
            RELEASE_LOG(Push, "Push message from %" SENSITIVE_LOG_STRING " won't be processed since permission is in the prompt state; removing push subscription", origin.toString());
            session->notificationManager().removePushSubscriptionsForOrigin(SecurityOriginData { origin }, [callback = WTF::move(callback)](auto&&) mutable {
                callback(false, std::nullopt);
            });
            return;
        }

        if (permissionState == PushPermissionState::Denied) {
            RELEASE_LOG(Push, "Push message from %" SENSITIVE_LOG_STRING " won't be processed since permission is in the denied state", origin.toString());
            // FIXME: move topic to ignore list in webpushd if permission is denied.
            callback(false, std::nullopt);
            return;
        }

        ASSERT(permissionState == PushPermissionState::Granted);
        String scope = pushMessage.registrationURL.string();
        bool isDeclarative = !!pushMessage.notificationPayload;
        protect(session->ensureSWServer())->processPushMessage(WTF::move(pushMessage.pushData), WTF::move(pushMessage.notificationPayload), WTF::move(pushMessage.registrationURL), [this, protectedThis = Ref { *this }, sessionID, origin = WTF::move(origin), scope = WTF::move(scope), callback = WTF::move(callback), isDeclarative, builtInNotficationsEnabled](bool result, std::optional<WebCore::NotificationPayload>&& resultPayload) mutable {
            // When using built-in notifications, we expect clients to use getPendingPushMessage, which automatically tracks silent push counts within webpushd.
            if (!builtInNotficationsEnabled &&!isDeclarative && !result) {
                if (CheckedPtr session = networkSession(sessionID)) {
                    session->notificationManager().incrementSilentPushCount(WTF::move(origin), [scope = WTF::move(scope), callback = WTF::move(callback), result](unsigned newSilentPushCount) mutable {
                        RELEASE_LOG_ERROR(Push, "Push message for scope %" SENSITIVE_LOG_STRING " not handled properly; new silent push count: %u", scope, newSilentPushCount);
                        callback(result, std::nullopt);
                    });
                    return;
                }
            }

            callback(result, WTF::move(resultPayload));
        });
    } else {
        RELEASE_LOG_ERROR(Push, "Networking process asked to handle a push message from UI process in session %llu, but that session doesn't exist", sessionID.toUInt64());
        callback(false, WTF::move(pushMessage.notificationPayload));
    }
}

#else

void NetworkProcess::getPendingPushMessage(PAL::SessionID, CompletionHandler<void(const std::optional<WebPushMessage>&)>&& callback)
{
    callback({ });
}

void NetworkProcess::getPendingPushMessages(PAL::SessionID, CompletionHandler<void(const Vector<WebPushMessage>&)>&& callback)
{
    callback({ });
}

void NetworkProcess::getPendingNotificationClicks(PAL::SessionID, CompletionHandler<void(Vector<WebCore::NotificationData>&&)>&& callback)
{
    callback({ });
}

void NetworkProcess::processPushMessage(PAL::SessionID, WebPushMessage&&, PushPermissionState, bool, CompletionHandler<void(bool, std::optional<WebCore::NotificationPayload>&&)>&& callback)
{
    callback(false, std::nullopt);
}

#endif // ENABLE(WEB_PUSH_NOTIFICATIONS)

void NetworkProcess::showDeclarativePushNotification(PAL::SessionID sessionID, NotificationData&& notificationData, CompletionHandler<void()>&& callback)
{
#if ENABLE(WEB_PUSH_NOTIFICATIONS)
    if (CheckedPtr session = networkSession(sessionID)) {
        session->notificationManager().showNotification(notificationData, nullptr, WTF::move(callback));
        return;
    }
#else
    UNUSED_PARAM(sessionID);
    UNUSED_PARAM(notificationData);
#endif
    callback();
}

void NetworkProcess::setPushAndNotificationsEnabledForOrigin(PAL::SessionID sessionID, const SecurityOriginData& origin, bool enabled, CompletionHandler<void()>&& callback)
{
#if ENABLE(WEB_PUSH_NOTIFICATIONS)
    if (CheckedPtr session = networkSession(sessionID)) {
        session->notificationManager().setPushAndNotificationsEnabledForOrigin(origin, enabled, WTF::move(callback));
        return;
    }
#endif
    callback();
}

void NetworkProcess::removePushSubscriptionsForOrigin(PAL::SessionID sessionID, const SecurityOriginData& origin, CompletionHandler<void(unsigned)>&& callback)
{
#if ENABLE(WEB_PUSH_NOTIFICATIONS)
    if (CheckedPtr session = networkSession(sessionID)) {
        session->notificationManager().removePushSubscriptionsForOrigin(SecurityOriginData { origin }, WTF::move(callback));
        return;
    }
#endif
    callback(0);
}

void NetworkProcess::hasPushSubscriptionForTesting(PAL::SessionID sessionID, URL&& scopeURL, CompletionHandler<void(bool)>&& callback)
{
#if ENABLE(WEB_PUSH_NOTIFICATIONS)
    if (CheckedPtr session = networkSession(sessionID)) {
        session->notificationManager().getPushSubscription(WTF::move(scopeURL), [callback = WTF::move(callback)](auto &&result) mutable {
            callback(result && result->has_value());
        });
        return;
    }
#endif

    callback(false);
}

void NetworkProcess::getAppBadgeForTesting(PAL::SessionID sessionID, CompletionHandler<void(std::optional<uint64_t>)>&& callback)
{
#if ENABLE(WEB_PUSH_NOTIFICATIONS)
    if (CheckedPtr session = networkSession(sessionID)) {
        session->notificationManager().getAppBadgeForTesting(WTF::move(callback));
        return;
    }
#endif

    callback(std::nullopt);
}

#if ENABLE(INSPECTOR_NETWORK_THROTTLING)

void NetworkProcess::setEmulatedConditions(PAL::SessionID sessionID, std::optional<uint64_t> bandwidthBytesPerSecond, Seconds latency)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->setEmulatedConditions(bandwidthBytesPerSecond, latency);
}

#endif // ENABLE(INSPECTOR_NETWORK_THROTTLING)

#if !PLATFORM(COCOA)
void NetworkProcess::initializeProcess(const AuxiliaryProcessInitializationParameters&)
{
}

void NetworkProcess::initializeProcessName(const AuxiliaryProcessInitializationParameters&)
{
}

void NetworkProcess::initializeSandbox(const AuxiliaryProcessInitializationParameters&, SandboxInitializationParameters&)
{
}

void NetworkProcess::flushCookies(PAL::SessionID, CompletionHandler<void()>&& completionHandler)
{
    completionHandler();
}

void NetworkProcess::platformFlushCookies(PAL::SessionID, CompletionHandler<void()>&& completionHandler)
{
    completionHandler();
}

#endif

void NetworkProcess::storePrivateClickMeasurement(PAL::SessionID sessionID, WebCore::PrivateClickMeasurement&& privateClickMeasurement)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->storePrivateClickMeasurement(WTF::move(privateClickMeasurement));
}

void NetworkProcess::simulatePrivateClickMeasurementConversion(PAL::SessionID sessionID, int priority, int triggerData, const URL& sourceURL, const URL& destinationURL)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->simulatePrivateClickMeasurementConversion(priority, triggerData, sourceURL, destinationURL);
}

void NetworkProcess::dumpPrivateClickMeasurement(PAL::SessionID sessionID, CompletionHandler<void(String&&)>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID))
        return session->dumpPrivateClickMeasurement(WTF::move(completionHandler));

    completionHandler({ });
}

void NetworkProcess::clearPrivateClickMeasurement(PAL::SessionID sessionID, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->clearPrivateClickMeasurement(WTF::move(completionHandler));
    else
        completionHandler();
}

bool NetworkProcess::allowsPrivateClickMeasurementTestFunctionality() const
{
#if !PLATFORM(COCOA) || !USE(APPLE_INTERNAL_SDK)
    return true;
#else
    auto auditToken = sourceApplicationAuditToken();
    if (!auditToken)
        return false;
    return WTF::hasEntitlement(*auditToken, "com.apple.private.webkit.adattributiond.testing"_s);
#endif
}

void NetworkProcess::setPrivateClickMeasurementOverrideTimerForTesting(PAL::SessionID sessionID, bool value, CompletionHandler<void()>&& completionHandler)
{
    if (!allowsPrivateClickMeasurementTestFunctionality())
        return completionHandler();

    if (CheckedPtr session = networkSession(sessionID))
        session->setPrivateClickMeasurementOverrideTimerForTesting(value);
    
    completionHandler();
}

void NetworkProcess::closePCMDatabase(PAL::SessionID sessionID, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        session->destroyPrivateClickMeasurementStore(WTF::move(completionHandler));
        return;
    }

    completionHandler();
}

void NetworkProcess::simulatePrivateClickMeasurementSessionRestart(PAL::SessionID sessionID, CompletionHandler<void()>&& completionHandler)
{
    if (!allowsPrivateClickMeasurementTestFunctionality())
        return completionHandler();

    if (CheckedPtr session = networkSession(sessionID)) {
        session->destroyPrivateClickMeasurementStore([weakSession = WeakPtr { *session }, completionHandler = WTF::move(completionHandler)] () mutable {
            if (CheckedPtr session = weakSession)
                session->firePrivateClickMeasurementTimerImmediatelyForTesting();
            completionHandler();
        });
        return;
    }
    completionHandler();
}

void NetworkProcess::markAttributedPrivateClickMeasurementsAsExpiredForTesting(PAL::SessionID sessionID, CompletionHandler<void()>&& completionHandler)
{
    if (!allowsPrivateClickMeasurementTestFunctionality())
        return completionHandler();

    if (CheckedPtr session = networkSession(sessionID)) {
        session->markAttributedPrivateClickMeasurementsAsExpiredForTesting(WTF::move(completionHandler));
        return;
    }
    completionHandler();
}

void NetworkProcess::setPrivateClickMeasurementEphemeralMeasurementForTesting(PAL::SessionID sessionID, bool value, CompletionHandler<void()>&& completionHandler)
{
    if (!allowsPrivateClickMeasurementTestFunctionality())
        return completionHandler();

    if (CheckedPtr session = networkSession(sessionID))
        session->setPrivateClickMeasurementEphemeralMeasurementForTesting(value);
    
    completionHandler();
}

void NetworkProcess::setPrivateClickMeasurementTokenPublicKeyURLForTesting(PAL::SessionID sessionID, URL&& url, CompletionHandler<void()>&& completionHandler)
{
    if (!allowsPrivateClickMeasurementTestFunctionality())
        return completionHandler();

    if (CheckedPtr session = networkSession(sessionID))
        session->setPrivateClickMeasurementTokenPublicKeyURLForTesting(WTF::move(url));

    completionHandler();
}

void NetworkProcess::setPrivateClickMeasurementTokenSignatureURLForTesting(PAL::SessionID sessionID, URL&& url, CompletionHandler<void()>&& completionHandler)
{
    if (!allowsPrivateClickMeasurementTestFunctionality())
        return completionHandler();

    if (CheckedPtr session = networkSession(sessionID))
        session->setPrivateClickMeasurementTokenSignatureURLForTesting(WTF::move(url));
    
    completionHandler();
}

void NetworkProcess::setPrivateClickMeasurementAttributionReportURLsForTesting(PAL::SessionID sessionID, URL&& sourceURL, URL&& destinationURL, CompletionHandler<void()>&& completionHandler)
{
    if (!allowsPrivateClickMeasurementTestFunctionality())
        return completionHandler();

    if (CheckedPtr session = networkSession(sessionID))
        session->setPrivateClickMeasurementAttributionReportURLsForTesting(WTF::move(sourceURL), WTF::move(destinationURL));

    completionHandler();
}

void NetworkProcess::markPrivateClickMeasurementsAsExpiredForTesting(PAL::SessionID sessionID, CompletionHandler<void()>&& completionHandler)
{
    if (!allowsPrivateClickMeasurementTestFunctionality())
        return completionHandler();

    if (CheckedPtr session = networkSession(sessionID))
        session->markPrivateClickMeasurementsAsExpiredForTesting();

    completionHandler();
}

void NetworkProcess::setPCMFraudPreventionValuesForTesting(PAL::SessionID sessionID, String&& unlinkableToken, String&& secretToken, String&& signature, String&& keyID, CompletionHandler<void()>&& completionHandler)
{
    if (!allowsPrivateClickMeasurementTestFunctionality())
        return completionHandler();

    if (CheckedPtr session = networkSession(sessionID))
        session->setPCMFraudPreventionValuesForTesting(WTF::move(unlinkableToken), WTF::move(secretToken), WTF::move(signature), WTF::move(keyID));

    completionHandler();
}

void NetworkProcess::setPrivateClickMeasurementAppBundleIDForTesting(PAL::SessionID sessionID, String&& appBundleIDForTesting, CompletionHandler<void()>&& completionHandler)
{
    if (!allowsPrivateClickMeasurementTestFunctionality())
        return completionHandler();

    if (CheckedPtr session = networkSession(sessionID))
        session->setPrivateClickMeasurementAppBundleIDForTesting(WTF::move(appBundleIDForTesting));

    completionHandler();
}

void NetworkProcess::addKeptAliveLoad(Ref<NetworkResourceLoader>&& loader)
{
    if (CheckedPtr session = networkSession(loader->sessionID()))
        session->addKeptAliveLoad(WTF::move(loader));
}

void NetworkProcess::removeKeptAliveLoad(NetworkResourceLoader& loader)
{
    if (CheckedPtr session = networkSession(loader.sessionID()))
        session->removeKeptAliveLoad(loader);
}

void NetworkProcess::connectionToWebProcessClosed(IPC::Connection& connection, PAL::SessionID sessionID)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->storageManager().stopReceivingMessageFromConnection(connection);
}

NetworkConnectionToWebProcess* NetworkProcess::webProcessConnection(ProcessIdentifier identifier) const
{
    return m_webProcessConnections.get(identifier);
}

NetworkConnectionToWebProcess* NetworkProcess::webProcessConnection(const IPC::Connection& connection) const
{
    for (auto& webProcessConnection : m_webProcessConnections.values()) {
        if (webProcessConnection->connection().uniqueID() == connection.uniqueID())
            return webProcessConnection.ptr();
    }
    return nullptr;
}

void NetworkProcess::lastPageLoadNetworkActivityCompletionCodeForTesting(PAL::SessionID sessionID, PageIdentifier pageID, CompletionHandler<void(std::optional<NetworkActivityTracker::CompletionCode>)>&& completionHandler)
{
    for (auto& connection : borrow(m_webProcessConnections).values()) {
        if (connection->sessionID() == sessionID) {
            if (auto code = connection->lastRootActivityCompletionCodeForTesting(pageID)) {
                completionHandler(code);
                return;
            }
        }
    }
    completionHandler(std::nullopt);
}

const Seconds NetworkProcess::defaultServiceWorkerFetchTimeout = 70_s;
void NetworkProcess::setServiceWorkerFetchTimeoutForTesting(Seconds timeout, CompletionHandler<void()>&& completionHandler)
{
    m_serviceWorkerFetchTimeout = timeout;
    completionHandler();
}

void NetworkProcess::resetServiceWorkerFetchTimeoutForTesting(CompletionHandler<void()>&& completionHandler)
{
    m_serviceWorkerFetchTimeout = defaultServiceWorkerFetchTimeout;
    completionHandler();
}

void NetworkProcess::clearCrossOriginPreflightResultCacheForTesting(CompletionHandler<void()>&& completionHandler)
{
    CrossOriginPreflightResultCache::singleton().clear();
    completionHandler();
}

void NetworkProcess::terminateIdleServiceWorkers(WebCore::ProcessIdentifier processIdentifier, CompletionHandler<void()>&& callback)
{
    if (RefPtr connection = webProcessConnection(processIdentifier))
        connection->terminateIdleServiceWorkers();
    callback();
}

void NetworkProcess::setWebProcessSuspended(WebCore::ProcessIdentifier processIdentifier, bool isSuspended)
{
    RefPtr connection = webProcessConnection(processIdentifier);
    if (!connection)
        return;

    if (CheckedPtr session = networkSession(connection->sessionID()))
        session->storageManager().setWebProcessSuspended(processIdentifier, isSuspended);
}

Seconds NetworkProcess::randomClosedPortDelay()
{
    // Random delay in the range [10ms, 110ms).
    return 10_ms + Seconds { cryptographicallyRandomUnitInterval() * (100_ms).value() };
}

#if ENABLE(APP_BOUND_DOMAINS)
void NetworkProcess::hasAppBoundSession(PAL::SessionID sessionID, CompletionHandler<void(bool)>&& completionHandler) const
{
    bool result = false;
    if (CheckedPtr session = networkSession(sessionID))
        result = session->hasAppBoundSession();
    completionHandler(result);
}

void NetworkProcess::clearAppBoundSession(PAL::SessionID sessionID, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        session->clearAppBoundSession();
        completionHandler();
    } else {
        ASSERT_NOT_REACHED();
        completionHandler();
    }
}
#endif

void NetworkProcess::broadcastConsoleMessage(PAL::SessionID sessionID, JSC::MessageSource source, JSC::MessageLevel level, const String& message)
{
    for (Ref networkConnectionToWebProcess : borrow(m_webProcessConnections).values()) {
        if (networkConnectionToWebProcess->sessionID() == sessionID)
            networkConnectionToWebProcess->broadcastConsoleMessage(source, level, message);
    }
}

void NetworkProcess::updateBundleIdentifier(String&& bundleIdentifier, CompletionHandler<void()>&& completionHandler)
{
#if PLATFORM(COCOA)
    clearApplicationBundleIdentifierTestingOverride();
    setApplicationBundleIdentifierOverride(bundleIdentifier.impl());
#endif
    completionHandler();
}

void NetworkProcess::clearBundleIdentifier(CompletionHandler<void()>&& completionHandler)
{
#if PLATFORM(COCOA)
    clearApplicationBundleIdentifierTestingOverride();
#endif
    completionHandler();
}

bool NetworkProcess::shouldDisableCORSForRequestTo(PageIdentifier pageIdentifier, const URL& url) const
{
    return std::ranges::any_of(m_extensionCORSDisablingPatterns.get(pageIdentifier), [&](auto& pattern) {
        return pattern.matches(url);
    });
}

void NetworkProcess::setCORSDisablingPatternsForPage(WebCore::ProcessIdentifier webProcessIdentifier, PageIdentifier pageIdentifier, Vector<String>&& patterns)
{
    // This message is sent directly from the UIProcess rather than from the WebProcess because a compromised
    // WebContent process must not be able to disable CORS on the NetworkProcess side; that would let it read
    // the content of arbitrary cross-origin sites.
    auto parsedPatterns = WTF::compactMap(WTF::move(patterns), [&](auto&& pattern) -> std::optional<UserContentURLPattern> {
        UserContentURLPattern parsedPattern(WTF::move(pattern));
        if (!parsedPattern.isValid())
            return std::nullopt;
        if (RefPtr connection = webProcessConnection(webProcessIdentifier))
            connection->originAccessPatterns().allowAccessTo(parsedPattern);
        return parsedPattern;
    });

    parsedPatterns.shrinkToFit();

    if (parsedPatterns.isEmpty()) {
        m_extensionCORSDisablingPatterns.remove(pageIdentifier);
        return;
    }

    m_extensionCORSDisablingPatterns.set(pageIdentifier, WTF::move(parsedPatterns));
}

void NetworkProcess::recordMessagePortTransferDestinationsForSiteIsolation(Vector<WebCore::MessagePortIdentifier>&& portsMoveIn, WebCore::ProcessIdentifier destination, CompletionHandler<void()>&& completionHandler)
{
    const auto ports = WTF::move(portsMoveIn);
    for (auto& port : ports)
        m_messagePortChannelRegistry.recordPendingTransferDestination(port, destination);
    completionHandler();
}

#if PLATFORM(COCOA)
void NetworkProcess::appPrivacyReportTestingData(PAL::SessionID sessionID, CompletionHandler<void(const AppPrivacyReportTestingData&)>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID)) {
        completionHandler(session->appPrivacyReportTestingData());
        return;
    }
    completionHandler({ });
}

void NetworkProcess::clearAppPrivacyReportTestingData(PAL::SessionID sessionID, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->appPrivacyReportTestingData().clearAppPrivacyReportTestingData();

    completionHandler();
}
#endif

#if ENABLE(WEB_RTC)
RTCDataChannelRemoteManagerProxy& NetworkProcess::rtcDataChannelProxy() LIFETIME_BOUND
{
    ASSERT(isMainRunLoop());
    if (!m_rtcDataChannelProxy)
        lazyInitialize(m_rtcDataChannelProxy, RTCDataChannelRemoteManagerProxy::create());
    return *m_rtcDataChannelProxy;
}
#endif

void NetworkProcess::addWebPageNetworkParameters(PAL::SessionID sessionID, WebPageProxyIdentifier pageID, WebPageNetworkParameters&& parameters)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->addWebPageNetworkParameters(pageID, WTF::move(parameters));
}

#if ENABLE(WK_WEB_EXTENSIONS)
void NetworkProcess::enableWebExtensionResourceLoadMessagesForPage(WebPageProxyIdentifier pageID)
{
    for (Ref connection : borrow(m_webProcessConnections).values())
        connection->enableWebExtensionResourceLoadMessagesForPage(pageID);
}
#endif

void NetworkProcess::removeWebPageNetworkParameters(PAL::SessionID sessionID, WebPageProxyIdentifier pageID)
{
    if (CheckedPtr storageSession = this->storageSession(sessionID))
        storageSession->clearPageSpecificDataForResourceLoadStatistics(pageID);

    CheckedPtr session = networkSession(sessionID);
    if (!session)
        return;

    session->removeWebPageNetworkParameters(pageID);
    session->storageManager().clearStorageForWebPage(pageID);

    if (RefPtr resourceLoadStatistics = session->resourceLoadStatistics()) {
        resourceLoadStatistics->clearFrameLoadRecordsForStorageAccess(pageID);
        resourceLoadStatistics->wasRevokedStorageAccessPermissionInPage(pageID);
    }

    m_pagesWithRelaxedThirdPartyCookieBlocking.remove(pageID);

    // Not removing pageID from m_allowedWebPageProxyIdentifiers: a web process can still have page-scoped loads in
    // flight after teardown, and dropping the grant would cancel them. Entries are cleared when the connection goes
    // away, and a stale identifier grants nothing as long as everything keyed by pageID is revoked above.
}

void NetworkProcess::countNonDefaultSessionSets(PAL::SessionID sessionID, CompletionHandler<void(uint64_t)>&& completionHandler)
{
    CheckedPtr session = networkSession(sessionID);
    completionHandler(session ? session->countNonDefaultSessionSets() : 0);
}

void NetworkProcess::allowFilesAccessFromWebProcess(WebCore::ProcessIdentifier processID, const Vector<String>& paths, CompletionHandler<void()>&& completionHandler)
{
    Borrow borrowedPaths = paths;
    if (RefPtr connection = webProcessConnection(processID)) {
        for (auto& path : borrowedPaths)
            connection->allowAccessToFile(path);
    } else {
        // If web process is not launched yet, buffer the grant so it can be applied
        // once createNetworkConnectionToWebProcess() runs for this process identifier.
        auto& pendingPaths = m_pendingAllowedFilePathsByProcess.ensure(processID, [] {
            return HashSet<String> { };
        }).iterator->value;
        for (auto& path : borrowedPaths)
            pendingPaths.add(path);
    }
    completionHandler();
}

void NetworkProcess::allowFileAccessFromWebProcess(WebCore::ProcessIdentifier processID, const String& path, std::optional<WebKit::SandboxExtensionHandle> handle, CompletionHandler<void()>&& completionHandler)
{
    if (RefPtr connection = webProcessConnection(processID)) {
        if (handle)
            SandboxExtension::consumePermanently(*handle);
        connection->allowAccessToFile(path);
    }
    completionHandler();
}

void NetworkProcess::requestBackgroundFetchPermission(PAL::SessionID sessionID, const ClientOrigin& origin, CompletionHandler<void(bool)>&& callback)
{
    protect(parentProcessConnection())->sendWithAsyncReply(Messages::NetworkProcessProxy::RequestBackgroundFetchPermission(sessionID, origin), WTF::move(callback));
}

#if USE(RUNNINGBOARD)
void NetworkProcess::setIsHoldingLockedFiles(bool isHoldingLockedFiles)
{
#if PLATFORM(MAC)
    // The sandbox doesn't allow the network process to talk to runningboardd on macOS.
    UNUSED_PARAM(isHoldingLockedFiles);
#else
    if (!isHoldingLockedFiles) {
        m_holdingLockedFileAssertion = nullptr;
        return;
    }

    if (m_holdingLockedFileAssertion && m_holdingLockedFileAssertion->isValid())
        return;

    // We synchronously take a process assertion when beginning a SQLite transaction so that we don't get suspended
    // while holding a locked file. We would get killed if suspended while holding locked files.
    m_holdingLockedFileAssertion = ProcessAssertion::create(getCurrentProcessID(), "Network Process is holding locked files"_s, ProcessAssertionType::FinishTaskCanSleep, ProcessAssertion::Mode::Sync);
#endif
}
#endif

void NetworkProcess::setInspectionForServiceWorkersAllowed(PAL::SessionID sessionID, bool inspectable)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->setInspectionForServiceWorkersAllowed(inspectable);
}

void NetworkProcess::setStorageSiteValidationEnabled(PAL::SessionID sessionID, bool enabled)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->storageManager().setStorageSiteValidationEnabled(enabled);
}

void NetworkProcess::setPersistedDomains(PAL::SessionID sessionID, HashSet<RegistrableDomain>&& domains)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->setPersistedDomains(WTF::move(domains));
}

void NetworkProcess::fetchLocalStorage(PAL::SessionID sessionID, CompletionHandler<void(std::optional<HashMap<WebCore::ClientOrigin, HashMap<String, String>>>&&)>&& completionHandler)
{
    CheckedPtr session = networkSession(sessionID);
    if (!session) {
        completionHandler(std::nullopt);
        return;
    }

    session->storageManager().fetchLocalStorage(WTF::move(completionHandler));
}

void NetworkProcess::restoreLocalStorage(PAL::SessionID sessionID, HashMap<WebCore::ClientOrigin, HashMap<String, String>>&& localStorageMap, CompletionHandler<void(bool)>&& completionHandler)
{
    CheckedPtr session = networkSession(sessionID);
    if (!session) {
        completionHandler(false);
        return;
    }

    session->storageManager().restoreLocalStorage(WTF::move(localStorageMap), WTF::move(completionHandler));
}

void NetworkProcess::fetchSessionStorage(PAL::SessionID sessionID, WebPageProxyIdentifier pageID, CompletionHandler<void(std::optional<HashMap<WebCore::ClientOrigin, HashMap<String, String>>>&&)>&& completionHandler)
{
    CheckedPtr session = networkSession(sessionID);
    if (!session) {
        completionHandler(std::nullopt);
        return;
    }

    session->storageManager().fetchSessionStorageForWebPage(pageID, WTF::move(completionHandler));
}

void NetworkProcess::restoreSessionStorage(PAL::SessionID sessionID, WebPageProxyIdentifier pageID, HashMap<WebCore::ClientOrigin, HashMap<String, String>>&& sessionStorageMap, CompletionHandler<void(bool)>&& completionHandler)
{
    CheckedPtr session = networkSession(sessionID);
    if (!session) {
        completionHandler(false);
        return;
    }

    session->storageManager().restoreSessionStorageForWebPage(pageID, WTF::move(sessionStorageMap), WTF::move(completionHandler));
}

void NetworkProcess::setShouldRelaxThirdPartyCookieBlockingForPage(WebPageProxyIdentifier pageID)
{
    m_pagesWithRelaxedThirdPartyCookieBlocking.add(pageID);
}

ShouldRelaxThirdPartyCookieBlocking NetworkProcess::shouldRelaxThirdPartyCookieBlockingForPage(std::optional<WebPageProxyIdentifier> pageID) const
{
    return pageID && m_pagesWithRelaxedThirdPartyCookieBlocking.contains(*pageID) ? ShouldRelaxThirdPartyCookieBlocking::Yes : ShouldRelaxThirdPartyCookieBlocking::No;
}

#if ENABLE(CONTENT_EXTENSIONS)
void NetworkProcess::resetResourceMonitorThrottlerForTesting(PAL::SessionID sessionID, CompletionHandler<void()>&& completionHandler)
{
    if (CheckedPtr session = networkSession(sessionID))
        session->clearResourceMonitorThrottlerData(WTF::move(completionHandler));
    else
        completionHandler();
}

void NetworkProcess::setTrackingPreventionContentRuleList(std::optional<WebCompiledContentRuleListData>&& ruleListData)
{
    protect(networkContentRuleListManager())->setTrackingPreventionContentRuleList(WTF::move(ruleListData));
}
#endif

void NetworkProcess::setDefaultRequestTimeoutInterval(double timeoutInterval)
{
    ResourceRequestBase::setDefaultTimeoutInterval(timeoutInterval);
}

#if HAVE(WEBCONTENTRESTRICTIONS)
void NetworkProcess::allowEvaluatedURL(const WebCore::ParentalControlsURLFilterParameters& parameters, CompletionHandler<void(bool)>&& completionHandler)
{
#if HAVE(WEBCONTENTRESTRICTIONS_PATH_SPI)
    Ref filter = WebCore::ParentalControlsURLFilter::filterWithConfigurationPath(parameters.configurationPath);
#else
    Ref filter = WebCore::ParentalControlsURLFilter::singleton();
#endif

#if HAVE(WEBCONTENTRESTRICTIONS_ASK_TO)
    if (parameters.referrerURL) {
        filter->requestPermissionForURL(parameters.urlToAllow, *parameters.referrerURL, WTF::move(completionHandler));
        return;
    }
#endif
    filter->allowURL(parameters.urlToAllow, WTF::move(completionHandler));

}

void NetworkProcess::installMockParentalControlsURLFilterForTesting(Vector<URL>&& blockedURLs, std::span<const uint8_t> replacementData, CompletionHandler<void()>&& completionHandler)
{
    Ref mock = WebCore::MockParentalControlsURLFilter::create(WTF::move(blockedURLs), replacementData);
    WebCore::ParentalControlsURLFilter::setFilterForTesting(WTF::move(mock));
    completionHandler();
}
#endif

#if HAVE(ENHANCED_SECURITY_LINKS)
void NetworkProcess::isEnhancedSecurityLink(const URL& url, CompletionHandler<void(bool)>&& completionHandler)
{
    if (!isEnhancedSecurityLinksEnabled())
        return completionHandler(false);

    isEnhancedSecurityEnabledForURL(url, WTF::move(completionHandler));
}
#endif

#if ENABLE(SCRIPT_SOURCE_PROFILING)
void NetworkProcess::shouldEnableScriptSourceProfiling(CompletionHandler<void(std::optional<bool>)>&& completionHandler)
{
    NetworkScriptSourceProfiler::shouldEnableInNewWebProcesses(WTF::move(completionHandler));
}

#if ENABLE(IPC_TESTING_API)
void NetworkProcess::setScriptSourceProfilingAlwaysProfileForTesting(bool alwaysProfile, CompletionHandler<void(bool)>&& completionHandler)
{
    NetworkScriptSourceProfiler::setAlwaysProfileForTesting(alwaysProfile, WTF::move(completionHandler));
}
#endif
#endif

} // namespace WebKit
