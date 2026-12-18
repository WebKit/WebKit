/*
 * Copyright (C) 2010-2025 Apple Inc. All rights reserved.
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
#include "WebProcessProxy.h"

#include "APIFrameHandle.h"
#include "APIPageConfiguration.h"
#include "APIPageHandle.h"
#include "APIUIClient.h"
#include "AuthenticatorManager.h"
#include "AuxiliaryProcessMessages.h"
#include "BidiPreloadScripts.h"
#include "DownloadProxyMap.h"
#include "DrawingAreaProxy.h"
#include "GPUProcessConnectionParameters.h"
#include "GPUProcessProxy.h"
#include "GoToBackForwardItemParameters.h"
#include "JavaScriptEvaluationResult.h"
#include "LoadParameters.h"
#include "Logging.h"
#include "ModelProcessConnectionParameters.h"
#include "ModelProcessProxy.h"
#include "NetworkProcessConnectionInfo.h"
#include "NetworkProcessMessages.h"
#include "NotificationManagerMessageHandlerMessages.h"
#include "PageLoadState.h"
#include "PlatformXRSystem.h"
#include "ProcessTerminationReason.h"
#include "ProvisionalFrameProxy.h"
#include "ProvisionalPageProxy.h"
#include "RemotePageProxy.h"
#include "RemoteWorkerType.h"
#include "ServiceWorkerNotificationHandler.h"
#include "SessionState.h"
#include "SpeechRecognitionPermissionRequest.h"
#include "SpeechRecognitionRemoteRealtimeMediaSourceManager.h"
#include "SpeechRecognitionRemoteRealtimeMediaSourceManagerMessages.h"
#include "SpeechRecognitionServerMessages.h"
#include "SuspendedPageProxy.h"
#include "TextChecker.h"
#include "TextCheckerState.h"
#include "UserData.h"
#include "ValidationProcedures.h"
#include "WebAutomationSession.h"
#include "WebBackForwardCache.h"
#include "WebBackForwardListFrameItem.h"
#include "WebBackForwardListItem.h"
#include "WebCompiledContentRuleList.h"
#include "WebFrameProxy.h"
#include "WebFrameProxyMessages.h"
#include "WebInspectorUtilities.h"
#include "WebLockRegistryProxy.h"
#include "WebNavigationDataStore.h"
#include "WebNotificationManagerProxy.h"
#include "WebPageGroup.h"
#include "WebPageMessages.h"
#include "WebPageProxy.h"
#include "WebPasteboardProxy.h"
#include "WebPermissionControllerMessages.h"
#include "WebPermissionControllerProxy.h"
#include "WebPreferencesDefaultValues.h"
#include "WebPreferencesKeys.h"
#include "WebProcessCache.h"
#include "WebProcessDataStoreParameters.h"
#include "WebProcessMessages.h"
#include "WebProcessPool.h"
#include "WebProcessProxyMessages.h"
#include "WebSWContextManagerConnectionMessages.h"
#include "WebSharedWorkerContextManagerConnectionMessages.h"
#include "WebUserContentControllerProxy.h"
#include "WebsiteData.h"
#include "WebsiteDataFetchOption.h"
#include <WebCore/AXObjectTypes.h>
#include <WebCore/AudioSession.h>
#include <WebCore/CryptoKey.h>
#include <WebCore/DiagnosticLoggingClient.h>
#include <WebCore/DiagnosticLoggingKeys.h>
#include <WebCore/MediaProducer.h>
#include <WebCore/PermissionName.h>
#include <WebCore/PlatformMediaSessionManager.h>
#include <WebCore/PrewarmInformation.h>
#include <WebCore/PublicSuffixStore.h>
#include <WebCore/RealtimeMediaSourceCenter.h>
#include <WebCore/ResourceResponse.h>
#include <WebCore/SecurityOriginData.h>
#include <WebCore/SerializedCryptoKeyWrap.h>
#include <WebCore/SerializedScriptValue.h>
#include <WebCore/SharedMemory.h>
#include <WebCore/StorageUtilities.h>
#include <WebCore/SuddenTermination.h>
#include <WebCore/WrappedCryptoKey.h>
#include <algorithm>
#include <optional>
#include <pal/system/Sound.h>
#include <ranges>
#include <stdio.h>
#include <wtf/Borrow.h>
#include <wtf/FileSystem.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/ProcessPrivilege.h>
#include <wtf/RunLoop.h>
#include <wtf/Scope.h>
#include <wtf/SetForScope.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/URL.h>
#include <wtf/URLHash.h>
#include <wtf/Vector.h>
#include <wtf/WeakListHashSet.h>
#include <wtf/text/ASCIILiteral.h>
#include <wtf/text/CString.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/TextStream.h>
#include <wtf/text/WTFString.h>

#if PLATFORM(COCOA)
#include "RemoteObjectRegistry.h"
#include "RemoteObjectRegistryMessages.h"
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#endif

#if ENABLE(GPU_PROCESS)
#include "APIPageConfiguration.h"
#endif

#if ENABLE(OFFSCREEN_CANVAS) && ENABLE(GPU_PROCESS)
#include "GPUProcessMessages.h"
#include "GPUProcessProxy.h"
#if PLATFORM(COCOA)
#include "RemoteLayerBackingStore.h"
#include "RemoteLayerTreeDrawingAreaProxy.h"
#endif
#endif

#if ENABLE(MEDIA_STREAM)
#include "UserMediaProcessManager.h"
#endif

#if ENABLE(SEC_ITEM_SHIM)
#include "SecItemShimProxy.h"
#endif

#if ENABLE(ROUTING_ARBITRATION)
#include "AudioSessionRoutingArbitratorProxy.h"
#endif

#if ENABLE(WEBASSEMBLY_DEBUGGER) && ENABLE(REMOTE_INSPECTOR)
#include "WasmDebuggerDispatcherMessages.h"
#endif

#if PLATFORM(IOS_FAMILY)
#import <pal/system/ios/Device.h>
#endif

#if ENABLE(VIDEO) || ENABLE(WEB_AUDIO)
#include "RemoteMediaSessionManagerProxy.h"
#include "RemoteMediaSessionManagerProxyMessages.h"
#endif

#define MESSAGE_CHECK(assertion) MESSAGE_CHECK_BASE(assertion, connection())
#define MESSAGE_CHECK_URL(url) MESSAGE_CHECK_BASE(checkURLReceivedFromWebProcess(url), connection())
#define MESSAGE_CHECK_COMPLETION(assertion, completion) MESSAGE_CHECK_COMPLETION_BASE(assertion, connection(), completion)

#define EXTRACT_WITH_MESSAGE_CHECK(name, untrusted, ...) \
    EXTRACT_WITH_MESSAGE_CHECK_BASE(connection(), name, untrusted, (void)0, __VA_ARGS__)

#define WEBPROCESSPROXY_RELEASE_LOG(channel, fmt, ...) RELEASE_LOG(channel, "%p - [PID=%i] WebProcessProxy::" fmt, static_cast<const void*>(this), processID(), ##__VA_ARGS__)
#define WEBPROCESSPROXY_RELEASE_LOG_WITH_THIS(channel, thisPtr, fmt, ...) RELEASE_LOG(channel, "%p - [PID=%i] WebProcessProxy::" fmt, static_cast<const void*>(WTF::getPtr(thisPtr)), thisPtr->processID(), ##__VA_ARGS__)

#define WEBPROCESSPROXY_RELEASE_LOG_ERROR(channel, fmt, ...) RELEASE_LOG_ERROR(channel, "%p - [PID=%i] WebProcessProxy::" fmt, static_cast<const void*>(this), processID(), ##__VA_ARGS__)

namespace WebKit {
using namespace WebCore;

static constexpr unsigned defaultMaxProcessCount { 400 };
static constexpr unsigned defaultMaxProcessCountWithSiteIsolation { 512 };

// Stop prewarming processes if we're near the process limit.
static constexpr unsigned processCountLimitHeadroom { 8 };

static unsigned s_maxProcessCountOverride;
static unsigned s_runningProcessCount;

static unsigned maxProcessCount()
{
    if (s_maxProcessCountOverride)
        return s_maxProcessCountOverride;

    if (WebProcessPool::hasAnyProcessPoolUsedSiteIsolation())
        return defaultMaxProcessCountWithSiteIsolation;

    return defaultMaxProcessCount;
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(WebProcessProxy);

void WebProcessProxy::setProcessCountLimit(unsigned limit)
{
    s_maxProcessCountOverride = limit;
}

unsigned WebProcessProxy::runningProcessCount()
{
    return s_runningProcessCount;
}

bool WebProcessProxy::isNearingProcessCountLimit()
{
    return s_runningProcessCount + processCountLimitHeadroom >= maxProcessCount();
}

bool WebProcessProxy::hasReachedProcessCountLimit()
{
    return s_runningProcessCount >= maxProcessCount();
}

void WebProcessProxy::didStartRunningProcess()
{
    ASSERT(RunLoop::isMain());
    ASSERT(!m_isRunningProcess);
    m_isRunningProcess = true;
    ++s_runningProcessCount;
}

void WebProcessProxy::didStopRunningProcess()
{
    ASSERT(RunLoop::isMain());
    if (!m_isRunningProcess)
        return;
    m_isRunningProcess = false;
    ASSERT(s_runningProcessCount > 0);
    --s_runningProcessCount;
}

NODELETE static bool isMainThreadOrCheckDisabled()
{
    if (RunLoop::isMain()) [[likely]]
        return true;

#if PLATFORM(IOS_FAMILY)
    if (!linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::MainThreadReleaseAssertionInWebPageProxy))
        return true;
#elif PLATFORM(MAC)
    if (!linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::MainThreadReleaseAssertionInWebPageProxy))
        return true;
#endif
    return false;
}

WebProcessProxy::WebProcessProxyMap& WebProcessProxy::allProcessMap()
{
    RELEASE_ASSERT(isMainThreadOrCheckDisabled());
    static NeverDestroyed<WebProcessProxy::WebProcessProxyMap> map;
    return map;
}

// The accessibility mode every web content process should be in. When one web content process changes mode,
// it reports to us (the UI process). Then, if needed, the mode is updated and broadcast to other web content processes.
static WebCore::AccessibilityMode& webContentAccessibilityModeStorage()
{
    ASSERT(isMainRunLoop());
    static WebCore::AccessibilityMode mode { };
    return mode;
}

Vector<Ref<WebProcessProxy>> WebProcessProxy::allProcesses()
{
    return WTF::map(allProcessMap(), [] (auto& keyValue) -> Ref<WebProcessProxy> {
        return keyValue.value.get();
    });
}

RefPtr<WebProcessProxy> WebProcessProxy::processForIdentifier(ProcessIdentifier identifier)
{
    return allProcessMap().get(identifier);
}

Ref<WebProcessProxy> WebProcessProxy::fromConnection(const IPC::Connection& connection)
{
    RefPtr process = dynamicDowncast<WebProcessProxy>(AuxiliaryProcessProxy::fromConnection(connection));
    RELEASE_ASSERT(process);
    return *process;
}

auto WebProcessProxy::globalPageMap() -> WebPageProxyMap&
{
    RELEASE_ASSERT(isMainThreadOrCheckDisabled());
    static NeverDestroyed<WebPageProxyMap> pageMap;
    return pageMap;
}

Vector<Ref<WebPageProxy>> WebProcessProxy::globalPages()
{
    return WTF::map(globalPageMap(), [] (auto& keyValue) -> Ref<WebPageProxy> {
        return keyValue.value.get();
    });
}

Vector<Ref<WebPageProxy>> WebProcessProxy::pages() const
{
    auto pages = mainPages();
    for (Ref remotePage : m_remotePages) {
        if (RefPtr page = remotePage->page())
            pages.append(page.releaseNonNull());
    }
    return pages;
}

Vector<Ref<WebPageProxy>> WebProcessProxy::mainPages() const
{
    return WTF::map(m_pageMap, [] (auto& keyValue) -> Ref<WebPageProxy> {
        return keyValue.value.get();
    });
}

void WebProcessProxy::forEachWebPage(NOESCAPE const Function<void(WebPageProxy&, PageIdentifier)>& function)
{
    for (Ref page : mainPages())
        function(page.get(), page->webPageIDInMainFrameProcess());
    for (Ref provisionalPage : m_provisionalPages) {
        if (RefPtr page = provisionalPage->page())
            function(*page, provisionalPage->webPageID());
    }
    // This includes remote pages in suspended browsing context groups, which
    // reuse their WebPages when restored from the back-forward cache.
    for (Ref remotePage : m_remotePages) {
        if (RefPtr page = remotePage->page())
            function(*page, remotePage->pageID());
    }
}

unsigned WebProcessProxy::provisionalPageCount() const
{
    return m_provisionalPages.computeSize();
}

#if ENABLE(WEBDRIVER_BIDI)
void WebProcessProxy::setBidiPreloadScripts(PageIdentifier pageID, const BidiPreloadScripts& scripts, CompletionHandler<void()>&& completionHandler)
{
    sendWithAsyncReply(Messages::WebProcess::SetBidiPreloadScripts(pageID, scripts), WTF::move(completionHandler), 0, IPC::SendOption::DispatchMessageEvenWhenWaitingForUnboundedSyncReply);
}
#endif

bool WebProcessProxy::hasVisiblePage() const
{
    for (Ref page : pages()) {
        if (page->isViewVisible())
            return true;
    }

    for (Ref provisionalPage : m_provisionalPages) {
        RefPtr page = provisionalPage->page();
        if (page && page->isViewVisible())
            return true;
    }

    return false;
}

Vector<WeakPtr<RemotePageProxy>> WebProcessProxy::remotePages() const
{
    return WTF::copyToVector(m_remotePages);
}

unsigned WebProcessProxy::remotePageCount() const
{
    return m_remotePages.computeSize();
}

void WebProcessProxy::accessibilityModeDidChange(WebCore::AccessibilityMode mode)
{
    // A web process reporting the mode it just transitioned to. It must not be echoed back. That process
    // already has the mode, and the echo would arrive asynchronously, potentially after the process
    // deliberately turned accessibility back off (which Internals::resetToConsistentState does between
    // layout tests).
    setAccessibilityModeForWebContent(mode, /* processToSkip */ this);
}

WebCore::AccessibilityMode WebProcessProxy::accessibilityModeForWebContent()
{
    ASSERT(isMainRunLoop());
    return webContentAccessibilityModeStorage();
}

void WebProcessProxy::setAccessibilityModeForWebContent(WebCore::AccessibilityMode mode, const WebProcessProxy* processToSkip)
{
    ASSERT(isMainRunLoop());

    // This only allows the mode to increase. resetAccessibilityModeForTesting is the only way it decreases, and it does
    // so through direct assignment rather than through here.
    if (WebCore::accessibilityModeRank(mode) <= WebCore::accessibilityModeRank(webContentAccessibilityModeStorage()))
        return;

    webContentAccessibilityModeStorage() = mode;

    // All web content processes should now be notified of the mode change.
    for (Ref process : allProcesses()) {
        if (process.ptr() == processToSkip)
            continue;
        process->send(Messages::WebProcess::SetAccessibilityMode(mode), 0);
    }

#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    // Frame geometry is per-page and is only computed while accessibility is on, so every page needs a
    // fresh one now that it is.
    for (Ref page : globalPages())
        page->scheduleAccessibilityFrameGeometryUpdate();
#endif
}

void WebProcessProxy::resetAccessibilityModeForTesting()
{
    ASSERT(isMainRunLoop());
    // Assigned directly rather than going through setAccessibilityModeForWebContent, which only ever
    // raises the mode. Tests share one UI process, so a test that turns accessibility on has to be able
    // to put this back or it would change the behavior of every test that follows it.
    webContentAccessibilityModeStorage() = WebCore::AccessibilityMode::Off;
}

void WebProcessProxy::forWebPagesWithOrigin(PAL::SessionID sessionID, const SecurityOriginData& origin, NOESCAPE const Function<void(WebPageProxy&)>& callback)
{
    for (Ref page : globalPages()) {
        if (page->sessionID() != sessionID || SecurityOriginData::fromURLWithoutStrictOpaqueness(URL { page->currentURL().impl() }) != origin)
            continue;
        callback(page);
    }
}

void WebProcessProxy::addAllowedFirstPartyForCookies(const WebCore::Site& site, LoadedWebArchive loadedWebArchive)
{
    m_allowedFirstPartiesForCookies.second.add(site);
    if (loadedWebArchive == LoadedWebArchive::Yes)
        m_allowedFirstPartiesForCookies.first = LoadedWebArchive::Yes;
}

Ref<WebProcessProxy> WebProcessProxy::create(WebProcessPool& processPool, WebsiteDataStore* websiteDataStore, LockdownMode lockdownMode, EnhancedSecurity enhancedSecurity, IsPrewarmed isPrewarmed, ProcessCrossOriginIsolation crossOriginIsolation, ShouldLaunchProcess shouldLaunchProcess)
{
    Ref proxy = adoptRef(*new WebProcessProxy(processPool, websiteDataStore, isPrewarmed, crossOriginIsolation, lockdownMode, enhancedSecurity));
#if PLATFORM(MAC) && USE(RUNNINGBOARD)
    // FIXME(rdar://188839922): disable jetsam boost on prewarmed processes always, not just when SI is enabled.
    if (isPrewarmed == IsPrewarmed::Yes && WebProcessPool::hasAnyProcessPoolUsedSiteIsolation())
        proxy->setJetsamBoostEnabled(false);
#endif
    if (shouldLaunchProcess == ShouldLaunchProcess::Yes) {
        proxy->didStartRunningProcess();
        proxy->connect();
        scheduleReclaimProcessesIfNeeded();
    }
    return proxy;
}

void WebProcessProxy::scheduleReclaimProcessesIfNeeded()
{
    if (!hasReachedProcessCountLimit())
        return;

    // Reclaiming unloads a page, which calls out to the client and can start another load.
    // Reclaim on the next run loop to avoid reentrancy issues.
    RunLoop::mainSingleton().dispatch([] {
        reclaimProcessesIfNeeded();
    });
}

void WebProcessProxy::reclaimProcessesIfNeeded()
{
    static bool isReclaiming = false;
    if (isReclaiming)
        return;
    SetForScope reclaiming(isReclaiming, true);

    if (!hasReachedProcessCountLimit())
        return;

    for (auto& processPool : WebProcessPool::allProcessPools())
        processPool->reclaimIdleProcesses();

    if (!hasReachedProcessCountLimit()) {
        RELEASE_LOG(Process, "WebProcessProxy::reclaimProcessesIfNeeded: reaped idle processes due to exceeding the process count limit of %u (new count: %u)", maxProcessCount(), s_runningProcessCount);
        return;
    }

    RefPtr page = WebPageProxy::leastRecentlyVisiblePageToUnload();
    if (!page) {
        RELEASE_LOG_ERROR(Process, "WebProcessProxy::reclaimProcessesIfNeeded: exceeding the process count limit of %u because no page could be unloaded (running WebProcesses: %u)", maxProcessCount(), s_runningProcessCount);
        return;
    }

    Ref process = page->siteIsolatedProcess();
    RELEASE_LOG(Process, "WebProcessProxy::reclaimProcessesIfNeeded: unloading page %" PRIu64 " (PID=%i) to stay under the process count limit of %u", page->identifier().toUInt64(), process->processID(), maxProcessCount());
    process->requestTermination(ProcessTerminationReason::ExceededProcessCountLimit);
}

Ref<WebProcessProxy> WebProcessProxy::createForRemoteWorkers(RemoteWorkerType workerType, WebProcessPool& processPool, Site&& site, WebsiteDataStore& websiteDataStore, CrossOriginMode crossOriginMode, LockdownMode lockdownMode, EnhancedSecurity enhancedSecurity)
{
    Ref proxy = adoptRef(*new WebProcessProxy(processPool, &websiteDataStore, IsPrewarmed::No, processCrossOriginIsolationForBrowsingContextGroup(crossOriginMode), lockdownMode, enhancedSecurity));
    proxy->m_committedSites.add(site);
    proxy->m_remoteWorkerDomains.add(site.domain());
    proxy->m_site = WTF::move(site);
    // Workers are placed by top site, so this process also runs third-party workers from sites it has no record of.
    proxy->m_hostedSiteTracking = HostedSiteTracking::AnySite;
    proxy->enableRemoteWorkers(workerType, processPool.userContentControllerForRemoteWorkers());
    proxy->didStartRunningProcess();
    proxy->connect();
    scheduleReclaimProcessesIfNeeded();
    return proxy;
}

WebProcessProxy::WebProcessProxy(WebProcessPool& processPool, WebsiteDataStore* websiteDataStore, IsPrewarmed isPrewarmed, ProcessCrossOriginIsolation crossOriginIsolation, LockdownMode lockdownMode, EnhancedSecurity enhancedSecurity)
    : AuxiliaryProcessProxy("WebProcess"_s, processPool.shouldTakeUIBackgroundAssertion() ? ShouldTakeUIBackgroundAssertion::Yes : ShouldTakeUIBackgroundAssertion::No
    , processPool.alwaysRunsAtBackgroundPriority() ? AlwaysRunsAtBackgroundPriority::Yes : AlwaysRunsAtBackgroundPriority::No)
    , m_backgroundResponsivenessTimer(makeUniqueRef<BackgroundProcessResponsivenessTimer>(*this))
    , m_processPool(processPool)
    , m_processPoolKeepAlive(isPrewarmed == IsPrewarmed::Yes ? nullptr : &processPool)
#if HAVE(DISPLAY_LINK)
    , m_displayLinkClient(makeUniqueRef<DisplayLinkProcessProxyClient>())
#endif
    , m_isResponsive(NoOrMaybe::Maybe)
    , m_visiblePageCounter([weakThis = WeakPtr { *this }](RefCounterEvent) {
        if (RefPtr protectedThis = weakThis)
            protectedThis->updateBackgroundResponsivenessTimer();
    })
    , m_websiteDataStore(websiteDataStore)
    , m_isPrewarmed(isPrewarmed == IsPrewarmed::Yes)
    , m_lockdownMode(lockdownMode)
    , m_enhancedSecurity(enhancedSecurity)
    , m_crossOriginIsolation(crossOriginIsolation)
    , m_shutdownPreventingScopeCounter([weakThis = WeakPtr { *this }](RefCounterEvent event) {
        if (RefPtr protectedThis = weakThis; protectedThis && event == RefCounterEvent::Decrement)
            protectedThis->maybeShutDown();
    })
#if ENABLE(GPU_PROCESS)
    , m_gpuProcessShutdownPreventingScopeTimer(RunLoop::mainSingleton(), "WebProcessProxy::GPUProcessShutdownPreventingScopeTimer"_s, this, &WebProcessProxy::clearGPUProcessShutdownPreventingScope)
#endif
    , m_webLockRegistry(websiteDataStore ? makeUniqueWithoutRefCountedCheck<WebLockRegistryProxy>(*this) : nullptr)
    , m_webPermissionController(makeUniqueRefWithoutRefCountedCheck<WebPermissionControllerProxy>(*this))
{
    RELEASE_ASSERT(isMainThreadOrCheckDisabled());
    WEBPROCESSPROXY_RELEASE_LOG(Process, "constructor:");

    bool isNewEntry = allProcessMap().add(coreProcessIdentifier(), *this).isNewEntry;
    ASSERT_UNUSED(isNewEntry, isNewEntry);

    WebPasteboardProxy::singleton().addWebProcessProxy(*this);

    platformInitialize();

#if PLATFORM(COCOA)
    static bool registeredObservers;
    if (!registeredObservers) {
        registeredObservers = true;
        registerNotifyObservers();
    }
#endif
}

#if !PLATFORM(IOS_FAMILY)
void WebProcessProxy::platformInitialize()
{
}
#endif

WebProcessProxy::~WebProcessProxy()
{
    RELEASE_ASSERT(isMainThreadOrCheckDisabled());
    WEBPROCESSPROXY_RELEASE_LOG(Process, "destructor:");

#if ENABLE(OFFSCREEN_CANVAS) && ENABLE(GPU_PROCESS)
    removeOffscreenCanvasPlaceholdersForProcess(coreProcessIdentifier());
#endif

    // ~AuxiliaryProcessProxy() replies to pending messages after our members are gone; a reply
    // handler that upgrades its still-live WeakPtr<WebProcessProxy> would then touch freed members
    // (e.g. m_pagesPendingClose). Cancel them now, while our state is intact.
    replyToPendingMessages();

    didStopRunningProcess();

    for (auto identifier : m_speechRecognitionServerMap.keys())
        removeMessageReceiver(Messages::SpeechRecognitionServer::messageReceiverName(), identifier);

#if ENABLE(MEDIA_STREAM)
    if (m_speechRecognitionRemoteRealtimeMediaSourceManager)
        removeMessageReceiver(Messages::SpeechRecognitionRemoteRealtimeMediaSourceManager::messageReceiverName());
#endif

    if (auto completionHandler = std::exchange(m_sharedPreferencesForWebProcessCompletionHandler, { }))
        completionHandler(false);

    auto result = allProcessMap().remove(coreProcessIdentifier());
    ASSERT_UNUSED(result, result);

    WebPasteboardProxy::singleton().removeWebProcessProxy(*this);

#if HAVE(DISPLAY_LINK)
    if (RefPtr<WebProcessPool> processPool = m_processPool.get())
        processPool->displayLinks().stopDisplayLinks(m_displayLinkClient.get());
#endif

    auto isResponsiveCallbacks = WTF::move(m_isResponsiveCallbacks);
    for (auto& callback : borrow(isResponsiveCallbacks))
        callback(false);

    while (m_numberOfTimesSuddenTerminationWasDisabled-- > 0)
        WebCore::enableSuddenTermination();

    platformDestroy();
}

#if !PLATFORM(COCOA)
void WebProcessProxy::platformDestroy()
{
}
#endif

void WebProcessProxy::addSharedProcessDomain(const RegistrableDomain& domain)
{
    if (m_sharedProcessDomains.add(domain).isNewEntry)
        sendHostedDomainsToNetworkProcess();
}

std::optional<HashSet<RegistrableDomain>> WebProcessProxy::hostedDomains() const
{
    if (m_hostedSiteTracking != HostedSiteTracking::Recorded)
        return std::nullopt;

    auto domains = m_sharedProcessDomains;
    for (auto& site : m_committedSites) {
        if (!site.isEmpty())
            domains.add(site.domain());
    }
    return domains;
}

void WebProcessProxy::setMayHostAnySite()
{
    if (std::exchange(m_hostedSiteTracking, HostedSiteTracking::AnySite) == HostedSiteTracking::AnySite)
        return;
    sendHostedDomainsToNetworkProcess();
}

// Sent ahead of the AddAllowedFirstPartyForCookies that every load waits for, on the same connection.
void WebProcessProxy::sendHostedDomainsToNetworkProcess()
{
    RefPtr dataStore = m_websiteDataStore;
    if (!dataStore)
        return;
    if (RefPtr networkProcess = dataStore->networkProcessIfExists())
        networkProcess->send(Messages::NetworkProcess::SetHostedDomains(coreProcessIdentifier(), hostedDomains()), 0);
}

void WebProcessProxy::setIsolatedProcessType(IsolatedProcessType isolatedProcessType, std::optional<WebCore::Site> mainFrameSite)
{
    ASSERT(isolatedProcessType != IsolatedProcessType::Unspecified);

    m_isolatedProcessType = isolatedProcessType;

    if (m_isolatedProcessType == IsolatedProcessType::MainFrame)
        return;

    ASSERT(mainFrameSite.has_value());
    m_mainFrameSite = mainFrameSite;
}

void WebProcessProxy::setCOOPCacheOrigin(const SecurityOriginData& origin)
{
    m_coopCacheOrigin = origin;
    m_isCOOPCacheOriginUnconfirmed = false;
}

void WebProcessProxy::markCOOPCacheOriginAsUnconfirmed()
{
    ASSERT(m_coopCacheOrigin);
    m_isCOOPCacheOriginUnconfirmed = true;
}

void WebProcessProxy::setIsInProcessCache(bool value, WillShutDown willShutDown)
{
    WEBPROCESSPROXY_RELEASE_LOG(Process, "setIsInProcessCache(%d)", value);
    if (value) {
        RELEASE_ASSERT(m_pageMap.isEmpty());
        RELEASE_ASSERT(m_suspendedPages.computeIsEmpty());
        RELEASE_ASSERT(m_provisionalPages.computeIsEmpty());
        m_previouslyApprovedFilePaths.clear();
        m_isCOOPCacheOriginUnconfirmed = false;
        m_audibleMediaActivity = std::nullopt;
        m_mediaStreamingActivity = std::nullopt;
    }

    ASSERT(m_isInProcessCache != value);
    m_isInProcessCache = value;

    // No point in doing anything else if the process is about to shut down.
    ASSERT(willShutDown == WillShutDown::No || !value);
    if (willShutDown == WillShutDown::Yes)
        return;

#if PLATFORM(MAC) && USE(RUNNINGBOARD)
    // FIXME: disable jetsam boost on cached processes always, not just when SI is enabled.
    if (WebProcessPool::hasAnyProcessPoolUsedSiteIsolation())
        setJetsamBoostEnabled(!m_isInProcessCache);
#endif

    // The WebProcess might be task_suspended at this point, so use sendWithAsyncReply to resume
    // the process via a background activity long enough to process the IPC if necessary.
    sendWithAsyncReply(Messages::WebProcess::SetIsInProcessCache(m_isInProcessCache), []() { });

    if (m_isInProcessCache) {
        // WebProcessProxy objects normally keep the process pool alive but we do not want this to be the case
        // for cached processes or it would leak the pool.
        m_processPoolKeepAlive = nullptr;
#if ENABLE(WEBASSEMBLY_DEBUGGER) && ENABLE(REMOTE_INSPECTOR)
        // Destroy the debuggable so LLDB detaches cleanly. It will be recreated when the
        // process exits cache via wasmDebugServerReady(). Also send ResetServer to the
        // WorkQueue dispatcher — safe even if the main VM is blocked.
        if (m_wasmDebuggerDebuggable) [[unlikely]] {
            destroyWasmDebuggerTarget();
            send(Messages::WasmDebuggerDispatcher::ResetServer(), 0);
        }
#endif
    } else {
        RELEASE_ASSERT(m_processPool);
        m_processPoolKeepAlive = m_processPool.get();
    }

    updateRuntimeStatistics();
}

void WebProcessProxy::setWebsiteDataStore(WebsiteDataStore& dataStore)
{
    ASSERT(!m_websiteDataStore);
    WEBPROCESSPROXY_RELEASE_LOG(Process, "setWebsiteDataStore() dataStore=%p, sessionID=%" PRIu64, &dataStore, dataStore.sessionID().toUInt64());
#if PLATFORM(COCOA)
    if (!m_websiteDataStore)
        protect(dataStore.networkProcess())->sendXPCEndpointToProcess(*this);
#endif
    m_websiteDataStore = dataStore;
    logger().setEnabled(this, isAlwaysOnLoggingAllowed());
    updateRegistrationWithDataStore();
    send(Messages::WebProcess::SetWebsiteDataStoreParameters(protect(processPool())->webProcessDataStoreParameters(*this, dataStore)), 0);

    // Delay construction of the WebLockRegistryProxy until the WebProcessProxy has a data store since the data store holds the
    // LocalWebLockRegistry.
    lazyInitialize(m_webLockRegistry, makeUniqueWithoutRefCountedCheck<WebLockRegistryProxy>(*this));
}

bool WebProcessProxy::isDummyProcessProxy() const
{
    return m_websiteDataStore && processPool().dummyProcessProxy(m_websiteDataStore->sessionID()) == this;
}

void WebProcessProxy::updateRegistrationWithDataStore()
{
    if (RefPtr dataStore = websiteDataStore()) {
        if (pageCount() || provisionalPageCount() || remotePageCount())
            dataStore->registerProcess(*this);
        else
            dataStore->unregisterProcess(*this);
    }
}

void WebProcessProxy::initializeWebProcess(WebProcessCreationParameters&& parameters)
{
    sendWithAsyncReply(Messages::WebProcess::InitializeWebProcess(WTF::move(parameters)), [weakThis = WeakPtr { *this }, initializationActivityAndGrant = initializationActivityAndGrant()] (ProcessIdentity processIdentity) {
        if (RefPtr protectedThis = weakThis.get())
            protectedThis->m_processIdentity = WTF::move(processIdentity);
    }, 0);
}

void WebProcessProxy::initializePreferencesForGPUAndNetworkProcesses(const WebPageProxy& page)
{
    // A dummy process proxy is shared by session and never launches a process, so its shared preferences
    // are never used and pages that disagree on them may legitimately share the same dummy proxy.
    if (isDummyProcessProxy())
        return;

    if (!m_sharedPreferencesForWebProcess.version) {
        updateSharedPreferences(page.preferences().store());
        ASSERT(m_sharedPreferencesForWebProcess.version);
    } else {
#if ASSERT_ENABLED
        auto sharedPreferencesForWebProcess = m_sharedPreferencesForWebProcess;
        ASSERT(!WebKit::updateSharedPreferencesForWebProcess(sharedPreferencesForWebProcess, page.preferences().store(), lockdownMode() == WebProcessProxy::LockdownMode::Enabled));
#endif
    }

}

bool WebProcessProxy::hasSameGPUAndNetworkProcessPreferencesAs(const API::PageConfiguration& pageConfiguration) const
{
    if (m_sharedPreferencesForWebProcess.version) {
        auto sharedPreferencesForWebProcess = m_sharedPreferencesForWebProcess;
        if (WebKit::updateSharedPreferencesForWebProcess(sharedPreferencesForWebProcess, pageConfiguration.preferences().store(), lockdownMode() == WebProcessProxy::LockdownMode::Enabled))
            return false;
    }
    return true;
}

void WebProcessProxy::addProvisionalPageProxy(ProvisionalPageProxy& provisionalPage)
{
    ASSERT(provisionalPage.page());
    WEBPROCESSPROXY_RELEASE_LOG(Loading, "addProvisionalPageProxy: provisionalPage=%p, pageProxyID=%" PRIu64 ", webPageID=%" PRIu64, &provisionalPage, provisionalPage.page()->identifier().toUInt64(), provisionalPage.webPageID().toUInt64());

    ASSERT(!m_isInProcessCache);
    ASSERT(!m_provisionalPages.contains(provisionalPage));
    m_provisionalPages.add(provisionalPage);
    recordPageWithoutSiteIsolationIfNeeded(*protect(provisionalPage.page()));
    initializePreferencesForGPUAndNetworkProcesses(*protect(provisionalPage.page()));
    updateRegistrationWithDataStore();
}

void WebProcessProxy::removeProvisionalPageProxy(ProvisionalPageProxy& provisionalPage)
{
    WEBPROCESSPROXY_RELEASE_LOG(Loading, "removeProvisionalPageProxy: provisionalPage=%p, pageProxyID=%" PRIu64 ", webPageID=%" PRIu64, &provisionalPage, provisionalPage.page() ? provisionalPage.page()->identifier().toUInt64() : 0, provisionalPage.webPageID().toUInt64());

    ASSERT(m_provisionalPages.contains(provisionalPage));
    m_provisionalPages.remove(provisionalPage);
    updateRegistrationWithDataStore();
    if (m_provisionalPages.computeIsEmpty()) {
        m_isCOOPCacheOriginUnconfirmed = false;
        if (RefPtr page = provisionalPage.page())
            reportProcessDisassociatedWithPageIfNecessary(page->identifier());
        maybeShutDown();
    }
}

void WebProcessProxy::addRemotePageProxy(RemotePageProxy& remotePage)
{
    WEBPROCESSPROXY_RELEASE_LOG(Loading, "addRemotePageProxy: remotePage=%p", &remotePage);

    ASSERT(!m_isInProcessCache);
    ASSERT(!m_remotePages.contains(remotePage));
    m_remotePages.add(remotePage);
    updateRegistrationWithDataStore();
    initializePreferencesForGPUAndNetworkProcesses(*protect(remotePage.page()));
    updateNearSuspendedAssertionPolicy();
}

void WebProcessProxy::removeRemotePageProxy(RemotePageProxy& remotePage)
{
    if (RefPtr page = remotePage.page(); page && m_isResponsive == NoOrMaybe::No)
        page->processDidBecomeResponsive(*this);
    WEBPROCESSPROXY_RELEASE_LOG(Loading, "removeRemotePageProxy: remotePage=%p", &remotePage);
    m_remotePages.remove(remotePage);
    updateAudibleMediaAssertions();
    updateMediaStreamingActivity();
    updateRegistrationWithDataStore();
    updateNearSuspendedAssertionPolicy();
    if (m_remotePages.computeIsEmpty())
        maybeShutDown();
}

void WebProcessProxy::getLaunchOptions(ProcessLauncher::LaunchOptions& launchOptions)
{
    launchOptions.processType = ProcessLauncher::ProcessType::Web;

    AuxiliaryProcessProxy::getLaunchOptions(launchOptions);

    if (WebKit::isInspectorProcessPool(processPool()))
        launchOptions.extraInitializationData.add<HashTranslatorASCIILiteral>("inspector-process"_s, "1"_s);

    launchOptions.nonValidInjectedCodeAllowed = shouldAllowNonValidInjectedCode();

    if (isPrewarmed())
        launchOptions.extraInitializationData.add<HashTranslatorASCIILiteral>("is-prewarmed"_s, "1"_s);

#if PLATFORM(PLAYSTATION)
    launchOptions.processPath = processPool().webProcessPath();
    launchOptions.userId = processPool().userId();
#endif

    if (processPool().shouldMakeNextWebProcessLaunchFailForTesting()) {
        processPool().setShouldMakeNextWebProcessLaunchFailForTesting(false);
        launchOptions.shouldMakeProcessLaunchFailForTesting = true;
    }

    if (m_serviceWorkerInformation) {
        launchOptions.extraInitializationData.add<HashTranslatorASCIILiteral>("service-worker-process"_s, "1"_s);
        launchOptions.extraInitializationData.add<HashTranslatorASCIILiteral>("registrable-domain"_s, m_site->domain().string());
    }

    if (shouldEnableLockdownMode())
        launchOptions.extraInitializationData.add<HashTranslatorASCIILiteral>("enable-lockdown-mode"_s, "1"_s);
    else if (shouldEnableEnhancedSecurity()) {
        launchOptions.extraInitializationData.add<HashTranslatorASCIILiteral>("enable-enhanced-security"_s, "1"_s);
        if (processPool().enhancedSecurityUsesBaselineJIT())
            launchOptions.extraInitializationData.add<HashTranslatorASCIILiteral>("enable-enhanced-security-baseline-jit"_s, "1"_s);
    }
}

#if !PLATFORM(GTK) && !PLATFORM(WPE)
void WebProcessProxy::platformGetLaunchOptions(ProcessLauncher::LaunchOptions& launchOptions)
{
    AuxiliaryProcessProxy::platformGetLaunchOptions(launchOptions);
}
#endif

bool WebProcessProxy::shouldSendPendingMessage(const IPC::Encoder& encoder)
{
    if (encoder.messageName() == IPC::MessageName::WebPage_LoadRequestWaitingForProcessLaunch) {
        auto decoder = IPC::Decoder::create(encoder.span(), { });
        ASSERT(decoder);
        if (!decoder)
            return false;

        auto loadParameters = decoder->decode<LoadParameters>();
        auto resourceDirectoryURL = decoder->decode<URL>();
        auto pageID = decoder->decode<WebPageProxyIdentifier>();
        auto checkAssumedReadAccessToResourceURL = decoder->decode<bool>();
        auto destinationID = decoder->destinationID();
        if (loadParameters && resourceDirectoryURL && pageID && checkAssumedReadAccessToResourceURL) {
            if (RefPtr page = WebProcessProxy::webPage(*pageID)) {
                auto url = loadParameters->request.url();
                page->maybeInitializeSandboxExtensionHandle(*this, url, *resourceDirectoryURL,  *checkAssumedReadAccessToResourceURL, [weakThis = WeakPtr { *this }, destinationID, loadParameters = WTF::move(loadParameters)](std::optional<SandboxExtension::Handle>&& sandboxExtension) mutable {
                    RefPtr protectedThis = weakThis;
                    if (!protectedThis)
                        return;
                    if (sandboxExtension)
                        loadParameters->sandboxExtensionHandle = WTF::move(*sandboxExtension);
                    protectedThis->send(Messages::WebPage::LoadRequest(WTF::move(*loadParameters)), destinationID);
                });
            }
        } else
            ASSERT_NOT_REACHED();
        return false;
    }
    if (encoder.messageName() == IPC::MessageName::WebPage_GoToBackForwardItemWaitingForProcessLaunch) {
        auto decoder = IPC::Decoder::create(encoder.span(), { });
        ASSERT(decoder);
        if (!decoder)
            return false;

        auto parameters = decoder->decode<GoToBackForwardItemParameters>();
        if (!parameters)
            return false;
        auto pageID = decoder->decode<WebPageProxyIdentifier>();
        if (!pageID)
            return false;
        auto destinationID = decoder->destinationID();
        auto frameState = parameters->frameState;
        auto completionHandler = [weakThis = WeakPtr { *this }, parameters = WTF::move(parameters), destinationID] (std::optional<SandboxExtension::Handle>&& sandboxExtension) mutable {
            RefPtr protectedThis = weakThis;
            if (!protectedThis)
                return;
            if (sandboxExtension)
                parameters->sandboxExtensionHandle = WTF::move(*sandboxExtension);
            protectedThis->sendWithAsyncReply(Messages::WebPage::GoToBackForwardItem(WTF::move(*parameters)), [](FrameTraversalResult) { }, destinationID);
        };
        if (RefPtr page = WebProcessProxy::webPage(*pageID)) {
            if (RefPtr item = WebBackForwardListItem::itemForID(*frameState->itemID))
                page->maybeInitializeSandboxExtensionHandle(*this, URL { item->url().impl() }, item->resourceDirectoryURL(), true, WTF::move(completionHandler));
        } else
            completionHandler(std::nullopt);
        return false;
    }
    return true;
}

void WebProcessProxy::connectionWillOpen(IPC::Connection& connection)
{
    ASSERT(&this->connection() == &connection);

    // Throttling IPC messages coming from the WebProcesses so that the UIProcess stays responsive, even
    // if one of the WebProcesses misbehaves.
    connection.enableIncomingMessagesThrottling();

    // Use this flag to force synchronous messages to be treated as asynchronous messages in the WebProcess.
    // Otherwise, the WebProcess would process incoming synchronous IPC while waiting for a synchronous IPC
    // reply from the UIProcess, which would be unsafe.
    connection.setOnlySendMessagesAsDispatchWhenWaitingForSyncReplyWhenProcessingSuchAMessage(true);

#if HAVE(DISPLAY_LINK)
    m_displayLinkClient->setConnection(&connection);
#endif
}

void WebProcessProxy::processWillShutDown(IPC::Connection& connection)
{
    WEBPROCESSPROXY_RELEASE_LOG(Process, "processWillShutDown:");
    ASSERT_UNUSED(connection, &this->connection() == &connection);

#if HAVE(DISPLAY_LINK)
    m_displayLinkClient->setConnection(nullptr);
    processPool().displayLinks().stopDisplayLinks(m_displayLinkClient.get());
#endif
}

#if HAVE(DISPLAY_LINK)
std::optional<unsigned> WebProcessProxy::nominalFramesPerSecondForDisplay(WebCore::PlatformDisplayID displayID)
{
    return processPool().displayLinks().nominalFramesPerSecondForDisplay(displayID);
}

void WebProcessProxy::startDisplayLink(DisplayLinkObserverID observerID, WebCore::PlatformDisplayID displayID, WebCore::FramesPerSecond preferredFramesPerSecond)
{
    ASSERT(hasProcessPrivilege(ProcessPrivilege::CanCommunicateWithWindowServer));
    processPool().displayLinks().startDisplayLink(m_displayLinkClient.get(), observerID, displayID, preferredFramesPerSecond);
}

void WebProcessProxy::stopDisplayLink(DisplayLinkObserverID observerID, WebCore::PlatformDisplayID displayID)
{
    processPool().displayLinks().stopDisplayLink(m_displayLinkClient.get(), observerID, displayID);
}

void WebProcessProxy::setDisplayLinkPreferredFramesPerSecond(DisplayLinkObserverID observerID, WebCore::PlatformDisplayID displayID, WebCore::FramesPerSecond preferredFramesPerSecond)
{
    processPool().displayLinks().setDisplayLinkPreferredFramesPerSecond(m_displayLinkClient.get(), observerID, displayID, preferredFramesPerSecond);
}

void WebProcessProxy::setDisplayLinkForDisplayWantsFullSpeedUpdates(WebCore::PlatformDisplayID displayID, bool wantsFullSpeedUpdates)
{
    processPool().displayLinks().setDisplayLinkForDisplayWantsFullSpeedUpdates(m_displayLinkClient.get(), displayID, wantsFullSpeedUpdates);
}
#endif

void WebProcessProxy::shutDown()
{
    RELEASE_ASSERT(isMainThreadOrCheckDisabled());
    WEBPROCESSPROXY_RELEASE_LOG(Process, "shutDown:");

    m_isShuttingDown = true;

#if ENABLE(OFFSCREEN_CANVAS) && ENABLE(GPU_PROCESS)
    removeOffscreenCanvasPlaceholdersForProcess(coreProcessIdentifier());
#endif

    didStopRunningProcess();

    if (m_isInProcessCache) {
        protect(processPool().webProcessCache())->removeProcess(*this, WebProcessCache::ShouldShutDownProcess::No);
        ASSERT(!m_isInProcessCache);
    }

#if ENABLE(WEBASSEMBLY_DEBUGGER) && ENABLE(REMOTE_INSPECTOR)
    if (m_wasmDebuggerDebuggable) [[unlikely]]
        destroyWasmDebuggerTarget();
#endif

    shutDownProcess();

#if ENABLE(LOGD_BLOCKING_IN_WEBCONTENT)
    // Tear down the log stream as soon as the process shuts down, rather than waiting for this
    // proxy to be destroyed (which may be delayed, or leak). Otherwise its underlying default-QOS
    // IPC connection — and the Mach port / kqueue workloop it holds — lingers with a dead peer and
    // accumulates until the UI process is killed for resource exhaustion. See rdar://182244946.
    stopLogStream();
#endif

    m_backgroundResponsivenessTimer->invalidate();
    m_audibleMediaActivity = std::nullopt;
    m_mediaStreamingActivity = std::nullopt;
    m_foregroundToken = nullptr;
    m_backgroundToken = nullptr;

    for (Ref page : mainPages())
        page->disconnectFramesFromPage();

#if ENABLE(GPU_PROCESS)
    clearGPUProcessShutdownPreventingScope();
    // Any frame this process was asked to record into a snapshot will not be recorded now.
    if (RefPtr gpuProcess = GPUProcessProxy::singletonIfCreated())
        gpuProcess->abandonSnapshotFramesOwnedBy(coreProcessIdentifier());
#endif

    m_userInitiatedActionMap.clear();

    if (RefPtr webLockRegistry = m_webLockRegistry.get())
        webLockRegistry->processDidExit();

#if ENABLE(ROUTING_ARBITRATION)
    if (RefPtr routingArbitrator = m_routingArbitrator.get())
        routingArbitrator->processDidTerminate();
#endif

#if ENABLE(VIDEO) || ENABLE(WEB_AUDIO)
    // Under site isolation the process-wide RemoteMediaSessionManagerProxy holds this process's audio
    // sessions; drop them now so the shared audio session can deactivate instead of staying wedged
    // active on behalf of a process that no longer exists.
    if (RefPtr remoteMediaSessionManagerProxy = RemoteMediaSessionManagerProxy::singletonIfCreated())
        remoteMediaSessionManagerProxy->webProcessWillShutDown(coreProcessIdentifier());
#endif

    Ref<WebProcessPool> { processPool() }->disconnectProcess(*this);
}

WebPageProxy* WebProcessProxy::webPage(WebPageProxyIdentifier pageID)
{
    return globalPageMap().get(pageID);
}

WebPageProxy* WebProcessProxy::webPage(PageIdentifier pageID)
{
    for (WeakRef page : globalPageMap().values()) {
        if (page->webPageIDInMainFrameProcess() == pageID)
            return page.ptr();
    }
    return nullptr;
}

WebPageProxy* WebProcessProxy::audioCapturingWebPage()
{
    for (WeakRef page : globalPageMap().values()) {
        if (page->hasActiveAudioStream())
            return page.ptr();
    }
    return nullptr;
}

#if ENABLE(WEBXR)
WebPageProxy* WebProcessProxy::webPageWithActiveXRSession()
{
    for (WeakRef weakPage : globalPageMap().values()) {
        Ref page = weakPage.get();
        RefPtr xrSystem = page->xrSystem();
        if (xrSystem && xrSystem->hasActiveSession())
            return weakPage.ptr();
    }
    return nullptr;
}
#endif

void WebProcessProxy::setThirdPartyCookieBlockingMode(ThirdPartyCookieBlockingMode thirdPartyCookieBlockingMode, CompletionHandler<void()>&& completionHandler)
{
    sendWithAsyncReply(Messages::WebProcess::SetThirdPartyCookieBlockingMode(thirdPartyCookieBlockingMode), WTF::move(completionHandler));
}

#if ENABLE(OPT_IN_PARTITIONED_COOKIES)
void WebProcessProxy::setOptInCookiePartitioningEnabled(bool enabled)
{
    send(Messages::WebProcess::SetOptInCookiePartitioningEnabled(enabled), 0);
}
#endif

Ref<WebPageProxy> WebProcessProxy::createWebPage(PageClient& pageClient, Ref<API::PageConfiguration>&& pageConfiguration)
{
    Ref webPage = WebPageProxy::create(pageClient, *this, WTF::move(pageConfiguration));

    addExistingWebPage(webPage.get(), BeginsUsingDataStore::Yes);

    return webPage;
}

static bool pageWantsNearSuspendedAssertion(WebPageProxy& page)
{
    Ref preferences = page.preferences();
    return preferences->shouldTakeNearSuspendedAssertions() || !preferences->pageVisibilityBasedProcessSuppressionEnabled();
}

static bool pageWantsNearSuspendedAssertionDroppedAfterDelay(WebPageProxy& page)
{
    Ref preferences = page.preferences();
    return preferences->shouldDropNearSuspendedAssertionAfterDelay() && preferences->pageVisibilityBasedProcessSuppressionEnabled();
}

bool WebProcessProxy::shouldTakeNearSuspendedAssertion() const
{
#if USE(RUNNINGBOARD)
    auto pages = this->pages();
    if (pages.isEmpty())
        return defaultShouldTakeNearSuspendedAssertion();
    return std::ranges::any_of(pages, pageWantsNearSuspendedAssertion);
#else
    return false;
#endif
}

bool WebProcessProxy::shouldDropNearSuspendedAssertionAfterDelay() const
{
    auto pages = this->pages();
    if (pages.isEmpty())
        return defaultShouldDropNearSuspendedAssertionAfterDelay();
    return std::ranges::all_of(pages, [](auto& page) {
        return !pageWantsNearSuspendedAssertion(page) || pageWantsNearSuspendedAssertionDroppedAfterDelay(page);
    });
}

void WebProcessProxy::updateNearSuspendedAssertionPolicy()
{
    Ref throttler = this->throttler();
    throttler->setShouldTakeNearSuspendedAssertion(shouldTakeNearSuspendedAssertion());
    throttler->setShouldDropNearSuspendedAssertionAfterDelay(shouldDropNearSuspendedAssertionAfterDelay());
}

void WebProcessProxy::addExistingWebPage(WebPageProxy& webPage, BeginsUsingDataStore beginsUsingDataStore)
{
    WEBPROCESSPROXY_RELEASE_LOG(Process, "addExistingWebPage: webPage=%p, pageProxyID=%" PRIu64 ", webPageID=%" PRIu64, &webPage, webPage.identifier().toUInt64(), webPage.webPageIDInMainFrameProcess().toUInt64());

    ASSERT(!m_pageMap.contains(webPage.identifier()));
    ASSERT(!globalPageMap().contains(webPage.identifier()));
    RELEASE_ASSERT(!m_isInProcessCache);
    ASSERT(!m_websiteDataStore || websiteDataStore() == &webPage.websiteDataStore());

    bool wasStandaloneServiceWorkerProcess = isStandaloneServiceWorkerProcess();

    if (beginsUsingDataStore == BeginsUsingDataStore::Yes) {
        RELEASE_ASSERT(m_processPool);
        protect(processPool())->pageBeginUsingWebsiteDataStore(webPage, protect(webPage.websiteDataStore()));
    }

    initializePreferencesForGPUAndNetworkProcesses(webPage);

#if PLATFORM(MAC) && USE(RUNNINGBOARD)
    if (webPage.preferences().backgroundWebContentRunningBoardThrottlingEnabled())
        setRunningBoardThrottlingEnabled();
#endif
    recordPageWithoutSiteIsolationIfNeeded(webPage);
    m_pageMap.set(webPage.identifier(), webPage);
    globalPageMap().set(webPage.identifier(), webPage);

#if ENABLE(GPU_PROCESS)
    if (!isDummyProcessProxy())
        preventGPUProcessShutdownUntilConnection();
#endif

    logger().setEnabled(this, isAlwaysOnLoggingAllowed());

    updateNearSuspendedAssertionPolicy();

    updateRegistrationWithDataStore();
    updateBackgroundResponsivenessTimer();
    protect(websiteDataStore())->propagateSettingUpdates();

    // If this was previously a standalone worker process with no pages we need to call didChangeThrottleState()
    // to update our process assertions on the network process since standalone worker processes do not hold
    // assertions on the network process
    if (wasStandaloneServiceWorkerProcess)
        didChangeThrottleState(throttler().currentState());
}

void WebProcessProxy::markIsNoLongerInPrewarmedPool()
{
    ASSERT(m_isPrewarmed);
    WEBPROCESSPROXY_RELEASE_LOG(Process, "markIsNoLongerInPrewarmedPool:");

    m_isPrewarmed = false;
    RELEASE_ASSERT(m_processPool);
    m_processPoolKeepAlive = m_processPool.get();

#if PLATFORM(MAC) && USE(RUNNINGBOARD)
    setJetsamBoostEnabled(true);
#endif

    send(Messages::WebProcess::MarkIsNoLongerPrewarmed(), 0);

    updateRuntimeStatistics();
}

void WebProcessProxy::removeWebPage(WebPageProxy& webPage, EndsUsingDataStore endsUsingDataStore)
{
    if (m_isResponsive == NoOrMaybe::No)
        webPage.processDidBecomeResponsive(*this);

    WEBPROCESSPROXY_RELEASE_LOG(Process, "removeWebPage: webPage=%p, pageProxyID=%" PRIu64 ", webPageID=%" PRIu64, &webPage, webPage.identifier().toUInt64(), webPage.webPageIDInMainFrameProcess().toUInt64());
    RefPtr removedPage = m_pageMap.take(webPage.identifier()).get();
    ASSERT_UNUSED(removedPage, removedPage == &webPage);

    // reportProcessDisassociatedWithPageIfNecessary gets page from globalPageMap() for operation,
    // so it must be invoked before removal.
    reportProcessDisassociatedWithPageIfNecessary(webPage.identifier());
    removedPage = globalPageMap().take(webPage.identifier()).get();
    ASSERT_UNUSED(removedPage, removedPage == &webPage);

    logger().setEnabled(this, isAlwaysOnLoggingAllowed());

    if (endsUsingDataStore == EndsUsingDataStore::Yes)
        protect(processPool())->pageEndUsingWebsiteDataStore(webPage, protect(webPage.websiteDataStore()));

    removeVisitedLinkStoreUser(webPage.visitedLinkStore(), webPage.identifier());
    updateRegistrationWithDataStore();
    updateNearSuspendedAssertionPolicy();
    updateAudibleMediaAssertions();
    updateMediaStreamingActivity();
    updateBackgroundResponsivenessTimer();
    protect(websiteDataStore())->propagateSettingUpdates();

#if ENABLE(MEDIA_STREAM)
    UserMediaProcessManager::singleton().revokeSandboxExtensionsIfNeeded(protect(*this));
#endif

#if ENABLE(WEBASSEMBLY_DEBUGGER) && ENABLE(REMOTE_INSPECTOR)
    // Refresh the WASM debugger listing for this process since it lost a page.
    // remoteInspectorInformationDidChange() does not cover this case — on a process
    // swap it only updates the new process, and on page close it does not fire at all.
    updateWasmDebuggerTarget();
#endif

    maybeShutDown();
}

void WebProcessProxy::sendPageCloseMessage(std::optional<WebPageProxyIdentifier> pageProxyID, WebCore::PageIdentifier pageID, CompletionHandler<void()>&& completionHandler)
{
    if (pageProxyID)
        m_pagesPendingClose.add(*pageProxyID);
    sendWithAsyncReply(Messages::WebPage::Close(), [weakThis = WeakPtr { *this }, pageProxyID, completionHandler = WTF::move(completionHandler)]() mutable {
        if (RefPtr protectedThis = weakThis; protectedThis && pageProxyID) {
            protectedThis->m_pagesPendingClose.remove(*pageProxyID);
            protectedThis->reportProcessDisassociatedWithPageIfNecessary(*pageProxyID);
        }
        if (completionHandler)
            completionHandler();
    }, pageID);
}

void WebProcessProxy::addPagePendingClose(WebPageProxyIdentifier pageID)
{
    m_pagesPendingClose.add(pageID);
}

void WebProcessProxy::removePagePendingClose(WebPageProxyIdentifier pageID)
{
    m_pagesPendingClose.remove(pageID);
}

bool WebProcessProxy::hasCommittedClientOrigin(const WebCore::ClientOrigin& clientOrigin) const
{
    if (m_committedClientOrigins.contains(clientOrigin))
        return true;

    // A remote-worker process is authenticated only for the top-domain partitions it hosts workers
    // for, not for those workers' own (possibly cross-site) origins, so validate the top domain here.
    // The network process assigns workers to processes by registrable domain, regardless of scheme.
    return m_remoteWorkerDomains.contains(RegistrableDomain { clientOrigin.topOrigin });
}

// Terminates only on positive evidence that no page this process participates in can speak for the
// site: an inconclusive answer from any of them, or no page to ask, has to be tolerated.
WebProcessProxy::FirstPartyAccessResult WebProcessProxy::participatesInPageWithFirstPartySite(const WebCore::Site& site) const
{
    bool askedAnyPage = false;
    bool anyAnswerInconclusive = false;
    auto mainFrameProcessAllowsSite = [&](WebPageProxy& page) {
        RefPtr mainFrame = page.mainFrame();
        if (!mainFrame)
            return false;
        askedAnyPage = true;
        switch (protect(mainFrame->process())->allowsFirstPartyAccess(site.domain())) {
        case FirstPartyAccessResult::Pass:
            return true;
        case FirstPartyAccessResult::SilentFailure:
            anyAnswerInconclusive = true;
            return false;
        case FirstPartyAccessResult::HardFailure:
            return false;
        }
        RELEASE_ASSERT_NOT_REACHED();
    };

    for (Ref page : pages()) {
        if (mainFrameProcessAllowsSite(page))
            return FirstPartyAccessResult::Pass;
    }

    for (Ref remotePage : m_remotePages) {
        if (RefPtr page = remotePage->page(); page && mainFrameProcessAllowsSite(*page))
            return FirstPartyAccessResult::Pass;
    }

    if (anyAnswerInconclusive || !askedAnyPage)
        return FirstPartyAccessResult::SilentFailure;
    return FirstPartyAccessResult::HardFailure;
}

void WebProcessProxy::didCommitLoadClientOrigin(WebCore::ClientOrigin&& clientOrigin)
{
    m_committedClientOrigins.add(WTF::move(clientOrigin));
}

bool WebProcessProxy::hasCommittedStorageClientOrigin(const WebCore::ClientOrigin& clientOrigin) const
{
    return m_committedStorageClientOrigins.contains(clientOrigin) || hasCommittedClientOrigin(clientOrigin);
}

void WebProcessProxy::didCommitStorageClientOrigin(WebCore::ClientOrigin&& clientOrigin)
{
    m_committedStorageClientOrigins.add(WTF::move(clientOrigin));
}

void WebProcessProxy::didBecomeRemoteWorkerHostForSite(const WebCore::Site& site)
{
    m_remoteWorkerDomains.add(site.domain());
}

void WebProcessProxy::addVisitedLinkStoreUser(VisitedLinkStore& visitedLinkStore, WebPageProxyIdentifier pageID)
{
    auto& users = m_visitedLinkStoresWithUsers.ensure(visitedLinkStore, [] {
        return HashCountedSet<WebPageProxyIdentifier> { };
    }).iterator->value;

    bool hadUsers = !users.isEmpty();
    users.add(pageID);

    if (!hadUsers)
        visitedLinkStore.addProcess(*this);
}

void WebProcessProxy::removeVisitedLinkStoreUser(VisitedLinkStore& visitedLinkStore, WebPageProxyIdentifier pageID)
{
    auto it = m_visitedLinkStoresWithUsers.find(visitedLinkStore);
    if (it == m_visitedLinkStoresWithUsers.end())
        return;

    auto& users = it->value;
    users.remove(pageID);
    if (users.isEmpty()) {
        m_visitedLinkStoresWithUsers.remove(it);
        visitedLinkStore.removeProcess(*this);
    }
}

static bool networkProcessWillCheckBlobFileAccess()
{
#if PLATFORM(COCOA)
    return WTF::linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::BlobFileAccessEnforcementAndNetworkProcessRoundTrip);
#else
    return true;
#endif
}

void WebProcessProxy::assumeReadAccessToBaseURL(WebPageProxy& page, const String& urlString, CompletionHandler<void()>&& completionHandler, CreateSandboxExtensionForNetworkingProcess createSandboxExtension)
{
    URL url { urlString.impl() };
    if (!url.protocolIsFile())
        return completionHandler();

    // There's a chance that urlString does not point to a directory.
    // Get url's base URL to add to m_localPathsWithAssumedReadAccess.
    auto baseURL = url.truncatedForUseAsBase();
    String path = baseURL.fileSystemPath();
    WEBPROCESSPROXY_RELEASE_LOG(Sandbox, "assumeReadAccessToBaseURL(%u): path = %" PRIVATE_LOG_STRING, baseURL.isValid() ? WTF::URLHash::hash(baseURL) : 0, path);
    if (path.isNull())
        return completionHandler();

    RefPtr dataStore = websiteDataStore();
    if (!dataStore)
        return completionHandler();
    auto afterAllowAccess = [weakThis = WeakPtr { *this }, weakPage = WeakPtr { page }, path, completionHandler = WTF::move(completionHandler)] mutable {
        RefPtr page = weakPage;
        if (!weakThis || !page)
            return completionHandler();

        // Client loads an alternate string. This doesn't grant universal file read, but the web process is assumed
        // to have read access to this directory already.
        weakThis->m_localPathsWithAssumedReadAccess.add(path);
        page->addPreviouslyVisitedPath(path);
        completionHandler();
    };

    if (!networkProcessWillCheckBlobFileAccess())
        return afterAllowAccess();

    RefPtr networkProcess = dataStore->networkProcess();
    std::optional<SandboxExtension::Handle> handle;
    if (createSandboxExtension == CreateSandboxExtensionForNetworkingProcess::Yes) {
#if HAVE(AUDIT_TOKEN)
        std::optional<audit_token_t> token;
        if (networkProcess->hasConnection())
            token = protect(networkProcess->connection())->getAuditToken();
        if (token)
            handle = SandboxExtension::createHandleForReadByAuditToken(path, *token);
        else
#endif
        handle = SandboxExtension::createHandle(path, SandboxExtension::Type::ReadOnly);
    }
    networkProcess->sendWithAsyncReply(Messages::NetworkProcess::AllowFileAccessFromWebProcess(coreProcessIdentifier(), path, WTF::move(handle)), WTF::move(afterAllowAccess));
}

void WebProcessProxy::assumeReadAccessToBaseURLs(WebPageProxy& page, const Vector<String>& urls, CompletionHandler<void()>&& completionHandler)
{
    RefPtr dataStore = websiteDataStore();
    if (!dataStore)
        return completionHandler();
    Vector<String> paths;
    for (auto& urlString : borrow(urls)) {
        URL url { urlString.impl() };
        if (!url.protocolIsFile())
            continue;

        // There's a chance that urlString does not point to a directory.
        // Get url's base URL to add to m_localPathsWithAssumedReadAccess.
        String path = url.truncatedForUseAsBase().fileSystemPath();
        if (path.isNull())
            return completionHandler();
        paths.append(path);
    }
    if (!paths.size())
        return completionHandler();

    if (!networkProcessWillCheckBlobFileAccess())
        return completionHandler();

    auto messagePaths = paths;
    protect(dataStore->networkProcess())->sendWithAsyncReply(Messages::NetworkProcess::AllowFilesAccessFromWebProcess(coreProcessIdentifier(), WTF::move(messagePaths)), [weakThis = WeakPtr { *this }, weakPage = WeakPtr { page }, paths = WTF::move(paths), completionHandler = WTF::move(completionHandler)] mutable {
        RefPtr page = weakPage;
        if (!weakThis || !page)
            return completionHandler();

        // Client loads an alternate string. This doesn't grant universal file read, but the web process is assumed
        // to have read access to this directory already.
        for (auto& path : borrow(paths)) {
            weakThis->m_localPathsWithAssumedReadAccess.add(path);
            page->addPreviouslyVisitedPath(path);
        }
        completionHandler();
    });
}

bool WebProcessProxy::hasAssumedReadAccessToURL(const URL& url) const
{
    if (!url.protocolIsFile()) {
        WEBPROCESSPROXY_RELEASE_LOG_ERROR(Sandbox, "hasAssumedReadAccessToURL: URL is not a local file");
        return false;
    }

    auto urlHash = url.isValid() ? WTF::URLHash::hash(url) : 0;
    ASSERT_UNUSED(urlHash, urlHash > 0);

    String path = url.fileSystemPath();
    auto startsWithURLPath = [&path, protectedThis = RefPtr { this }](const String& assumedAccessPath) {
        // There are no ".." components, because URL removes those.
        WEBPROCESSPROXY_RELEASE_LOG_WITH_THIS(Sandbox, protectedThis, "hasAssumedReadAccessToURL: checking if url is contained in url(%u) with assumed access", WTF::URLHash::hash(URL::fileURLWithFileSystemPath(assumedAccessPath)));
        return FileSystem::pathIsSameOrDescendantOf(path, assumedAccessPath);
    };

    auto& platformPaths = platformPathsWithAssumedReadAccess();
    if (std::ranges::find_if(platformPaths, startsWithURLPath) != platformPaths.end()) {
        WEBPROCESSPROXY_RELEASE_LOG(Sandbox, "hasAssumedReadAccessToURL(%u): has assumed access to platform path", urlHash);
        return true;
    }

    if (std::ranges::find_if(m_localPathsWithAssumedReadAccess, startsWithURLPath) != m_localPathsWithAssumedReadAccess.end()) {
        WEBPROCESSPROXY_RELEASE_LOG(Sandbox, "hasAssumedReadAccessToURL(%u): has assumed access to local path", urlHash);
        return true;
    }

    WEBPROCESSPROXY_RELEASE_LOG_ERROR(Sandbox, "hasAssumedReadAccessToURL(%u): no access", urlHash);
    return false;
}

bool WebProcessProxy::checkURLReceivedFromWebProcess(const String& urlString, CheckBackForwardList checkBackForwardList)
{
    return checkURLReceivedFromWebProcess(URL(URL(), urlString.impl()), checkBackForwardList);
}

bool WebProcessProxy::checkURLReceivedFromWebProcess(const URL& url, CheckBackForwardList checkBackForwardList)
{
    // FIXME: Consider checking that the URL is valid. Currently, WebProcess sends invalid URLs in many cases, but it probably doesn't have good reasons to do that.

    // Any other non-file URL is OK.
    if (!url.protocolIsFile())
        return true;

    // Any file URL is also OK if we've loaded a file URL through API before, granting universal read access.
    if (m_mayHaveUniversalFileReadSandboxExtension)
        return true;

    // If we loaded a string with a file base URL before, loading resources from that subdirectory is fine.
    if (hasAssumedReadAccessToURL(url))
        return true;

    // Items in back/forward list have been already checked.
    // One case where we don't have sandbox extensions for file URLs in b/f list is if the list has been reinstated after a crash or a browser restart.
    // Only consider items belonging to a page hosted by this WebProcessProxy.
    if (checkBackForwardList == CheckBackForwardList::Yes) {
        String path = url.fileSystemPath();
        for (auto& item : borrow(WebBackForwardListItem::allItems()).values()) {
            if (!m_pageMap.contains(item->pageID()))
                continue;
            URL itemURL { item->url().impl() };
            if (itemURL.protocolIsFile() && equal(itemURL.fileSystemPath(), path.impl()))
                return true;
            URL itemOriginalURL { item->originalURL().impl() };
            if (itemOriginalURL.protocolIsFile() && equal(itemOriginalURL.fileSystemPath(), path.impl()))
                return true;
        }
    }

    // A Web process that was never asked to load a file URL should not ever ask us to do anything with a file URL.
    WEBPROCESSPROXY_RELEASE_LOG_ERROR(Loading, "checkURLReceivedFromWebProcess: Received an unexpected URL from the web process");
    return false;
}

#if !PLATFORM(COCOA)
bool WebProcessProxy::fullKeyboardAccessEnabled()
{
    return false;
}
#endif // !PLATFORM(COCOA)

void WebProcessProxy::getNetworkProcessConnection(CompletionHandler<void(NetworkProcessConnectionInfo&&)>&& reply)
{
    MESSAGE_CHECK_COMPLETION(!m_isPrintProcess, reply({ }));

    RefPtr dataStore = websiteDataStore();
    if (!dataStore) {
        ASSERT_NOT_REACHED();
        RELEASE_LOG_FAULT(Process, "WebProcessProxy should always have a WebsiteDataStore when used by a web process requesting a network process connection");
        return reply({ });
    }
    dataStore->getNetworkProcessConnection(*this, WTF::move(reply));
}

#if ENABLE(GPU_PROCESS)

void WebProcessProxy::createGPUProcessConnection(GPUProcessConnectionIdentifier identifier, IPC::Connection::Handle&& connectionHandle)
{
    WebKit::GPUProcessConnectionParameters parameters;
#if ASSERT_ENABLED && HAVE(TASK_IDENTITY_TOKEN)
    if (!WebCore::isMemoryAttributionDisabled())
        ASSERT(m_processIdentity);
#endif
    parameters.webProcessIdentity = m_processIdentity;
    parameters.sharedPreferencesForWebProcess = m_sharedPreferencesForWebProcess;
#if ENABLE(IPC_TESTING_API)
    parameters.ignoreInvalidMessageForTesting = ignoreInvalidMessageForTesting();
#endif
    parameters.isLockdownModeEnabled = lockdownMode() == WebProcessProxy::LockdownMode::Enabled;
#if HAVE(AUDIT_TOKEN)
    parameters.presentingApplicationAuditTokens = presentingApplicationAuditTokens();
#endif
    ASSERT(!m_gpuProcessConnectionIdentifier);
    m_gpuProcessConnectionIdentifier = identifier;
    protect(processPool())->createGPUProcessConnection(*this, WTF::move(connectionHandle), WTF::move(parameters));
}

void WebProcessProxy::gpuProcessConnectionDidBecomeUnresponsive(GPUProcessConnectionIdentifier identifier)
{
    if (identifier != m_gpuProcessConnectionIdentifier)
        return;
    WEBPROCESSPROXY_RELEASE_LOG_ERROR(Process, "gpuProcessConnectionDidBecomeUnresponsive");
    if (RefPtr process = processPool().gpuProcess())
        process->childConnectionDidBecomeUnresponsive();
}

// A frame hosted in another process was painted into a snapshot here. Received by the process rather
// than a page, because the frame may be going away along with the last of this process's frames in
// the page, and a request that reached nothing would leave the snapshot waiting for it.
void WebProcessProxy::drawFrameToSnapshot(WebCore::FrameIdentifier frameID, const WebCore::IntRect& rectRelativeToVisibleContent, RemoteSnapshotIdentifier snapshotIdentifier, WebCore::RenderingMode renderingMode, const WebCore::FloatSize& scale, SelectionInSnapshot selectionInSnapshot)
{
    MESSAGE_CHECK(renderingMode == WebCore::RenderingMode::DisplayList || renderingMode == WebCore::RenderingMode::PDFDocument);

    // Nothing can be waiting for a snapshot the GPU process does not have.
    RefPtr gpuProcess = GPUProcessProxy::singletonIfCreated();
    if (!gpuProcess)
        return;

    // Gone since it was painted, so it draws nothing.
    RefPtr frame = WebFrameProxy::webFrame(frameID);
    RefPtr parentFrame = frame ? frame->parentFrame() : nullptr;
    if (!parentFrame) {
        gpuProcess->abandonSnapshotFrame(snapshotIdentifier, frameID);
        return;
    }

    // Only the process that painted the frame's parent can have painted the frame. The parent may also
    // have moved to another process since it was painted, so the frame draws nothing either way.
    if (&parentFrame->process() != this) {
        WEBPROCESSPROXY_RELEASE_LOG_ERROR(Process, "drawFrameToSnapshot: asked for a frame whose parent is hosted elsewhere");
        gpuProcess->abandonSnapshotFrame(snapshotIdentifier, frameID);
        return;
    }

    Ref frameProcess = frame->process();
    if (!frameProcess->canSendMessage()) {
        gpuProcess->abandonSnapshotFrame(snapshotIdentifier, frameID);
        return;
    }

    // Told before the frame's process is asked, so that the frame is abandoned if that process goes
    // away first: either by the GPU process, if it had connected there, or by shutDown(), on this same
    // connection so that it cannot overtake this.
    gpuProcess->snapshotFrameWillBeDrawnByProcess(snapshotIdentifier, frameID, frameProcess->coreProcessIdentifier());
    // Also while the frame's process is waiting on this one, as it does for alert(), since this
    // process may itself be blocked waiting for the snapshot.
    frameProcess->send(Messages::WebProcess::DrawFrameToSnapshot(frameID, rectRelativeToVisibleContent, snapshotIdentifier, renderingMode, scale, selectionInSnapshot), 0, IPC::SendOption::DispatchMessageEvenWhenWaitingForUnboundedSyncReply);
}

#if HAVE(IOSURFACE)

RefPtr<WebPageProxy> WebProcessProxy::pageHostedAs(WebCore::PageIdentifier pageID)
{
    for (Ref page : pages()) {
        if (page->hasWebPageInProcess(*this, pageID))
            return page;
    }
    for (auto& remotePage : remotePages()) {
        RefPtr page = remotePage ? remotePage->page() : nullptr;
        if (page && page->hasWebPageInProcess(*this, pageID))
            return page;
    }
    return nullptr;
}

void WebProcessProxy::completeDisplayOnlyImage(WebCore::PageIdentifier pageID, RemoteSnapshotIdentifier imageIdentifier, WebCore::FrameIdentifier rootFrameIdentifier, float scale, const WebCore::ColorSpace& colorSpace, CompletionHandler<void(bool)>&& completionHandler)
{
    // Otherwise a compromised process could cash in a rendering it did not ask for, and have this
    // page display it.
    MESSAGE_CHECK_COMPLETION(imageIdentifier.processIdentifier() == coreProcessIdentifier(), completionHandler(false));

    RefPtr page = pageHostedAs(pageID);
    if (!page) {
        completionHandler(false);
        return;
    }
    page->completeDisplayOnlyImage(imageIdentifier, rootFrameIdentifier, scale, colorSpace, WTF::move(completionHandler));
}

void WebProcessProxy::releaseDisplayOnlyImage(WebCore::PageIdentifier pageID, RemoteSnapshotIdentifier imageIdentifier)
{
    // Otherwise a compromised process could drop a rendering another site is displaying.
    MESSAGE_CHECK(imageIdentifier.processIdentifier() == coreProcessIdentifier());

    if (RefPtr page = pageHostedAs(pageID))
        page->releaseDisplayOnlyImage(imageIdentifier);

    // The GPU process drops its side when the rendering is drawn, but the snapshot may never have
    // been completed: a transition can be skipped before every frame has come in.
    if (RefPtr gpuProcess = GPUProcessProxy::singletonIfCreated())
        gpuProcess->releaseSnapshot(imageIdentifier);
}

#endif // HAVE(IOSURFACE)

void WebProcessProxy::gpuProcessDidFinishLaunching()
{
    for (Ref page : pages())
        page->gpuProcessDidFinishLaunching();
}

void WebProcessProxy::gpuProcessExited(ProcessTerminationReason reason)
{
    WEBPROCESSPROXY_RELEASE_LOG_ERROR(Process, "gpuProcessExited: reason=%" PUBLIC_LOG_STRING, processTerminationReasonToString(reason));
    clearGPUProcessShutdownPreventingScope();
    m_gpuProcessConnectionIdentifier = std::nullopt;
    for (Ref page : pages())
        page->gpuProcessExited(reason);
}

static Seconds gpuProcessShutdownPreventingScopeTimeout { 5_s };

void WebProcessProxy::preventGPUProcessShutdownUntilConnection()
{
    if (m_gpuProcessConnectionIdentifier)
        return;

    RefPtr gpuProcess = GPUProcessProxy::singletonIfCreated();
    if (!gpuProcess)
        return;

    m_gpuProcessShutdownPreventingScope = gpuProcess->shutdownPreventingScope();
    m_gpuProcessShutdownPreventingScopeTimer.startOneShot(gpuProcessShutdownPreventingScopeTimeout);
}

void WebProcessProxy::setGPUProcessShutdownPreventingScopeTimeoutForTesting(Seconds timeout)
{
    gpuProcessShutdownPreventingScopeTimeout = timeout;
    for (Ref process : allProcesses()) {
        if (process->m_gpuProcessShutdownPreventingScopeTimer.isActive())
            process->m_gpuProcessShutdownPreventingScopeTimer.startOneShot(timeout);
    }
}

void WebProcessProxy::didCreateGPUProcessConnection()
{
    clearGPUProcessShutdownPreventingScope();
}

void WebProcessProxy::clearGPUProcessShutdownPreventingScope()
{
    m_gpuProcessShutdownPreventingScopeTimer.stop();
    m_gpuProcessShutdownPreventingScope = nullptr;
}
#endif

#if ENABLE(MODEL_PROCESS)
void WebProcessProxy::createModelProcessConnection(IPC::Connection::Handle&& connectionIdentifier)
{
    bool anyPageHasModelProcessEnabled = false;
    for (Ref page : pages())
        anyPageHasModelProcessEnabled |= page->preferences().modelElementEnabled() && page->preferences().modelProcessEnabled();
    MESSAGE_CHECK(anyPageHasModelProcessEnabled);

    WebKit::ModelProcessConnectionParameters parameters;
    parameters.webProcessIdentity = m_processIdentity;
    parameters.sharedPreferencesForWebProcess = m_sharedPreferencesForWebProcess;
    MESSAGE_CHECK(parameters.sharedPreferencesForWebProcess.modelElementEnabled);
    MESSAGE_CHECK(parameters.sharedPreferencesForWebProcess.modelProcessEnabled);

    protect(processPool())->createModelProcessConnection(*this, WTF::move(connectionIdentifier), WTF::move(parameters));
}

void WebProcessProxy::modelProcessDidFinishLaunching()
{
    for (Ref page : pages())
        page->modelProcessDidFinishLaunching();
}

void WebProcessProxy::modelProcessExited(ProcessTerminationReason reason)
{
    WEBPROCESSPROXY_RELEASE_LOG_ERROR(Process, "modelProcessExited: reason=%" PUBLIC_LOG_STRING, processTerminationReasonToString(reason));

    for (Ref page : pages())
        page->modelProcessExited(reason);
}

#if HAVE(TASK_IDENTITY_TOKEN)
void WebProcessProxy::createMemoryAttributionIDIfNeeded(CompletionHandler<void(const std::optional<String>&)>&& completionHandler)
{
    if (m_memoryAttributionID.has_value()) {
        completionHandler(m_memoryAttributionID);
        return;
    }

    GPUProcessProxy::getOrCreate()->createMemoryAttributionIDForTask(m_processIdentity, [this, weakThis = WeakPtr { *this }, completionHandler = WTF::move(completionHandler)]
    (const std::optional<String>& attributionTaskID) mutable {
        if (!weakThis)
            return;

        if (attributionTaskID.has_value()) {
            WEBPROCESSPROXY_RELEASE_LOG(Process, "createMemoryAttributionIDIfNeeded: created memory attribution ID");
            m_memoryAttributionID = attributionTaskID;
        }

        completionHandler(m_memoryAttributionID);
    });

}

void WebProcessProxy::unregisterMemoryAttributionIDIfNeeded()
{
    if (!m_memoryAttributionID.has_value())
        return;

    GPUProcessProxy::getOrCreate()->unregisterMemoryAttributionID(m_memoryAttributionID.value(), [this, weakThis = WeakPtr { *this }]() mutable {
        if (!weakThis)
            return;

        WEBPROCESSPROXY_RELEASE_LOG(Process, "unregisterMemoryAttributionIDIfNeeded: unregistered memory attribution ID");
    });
}
#endif // HAVE(TASK_IDENTITY_TOKEN)
#endif // ENABLE(MODEL_PROCESS)

#if !PLATFORM(MAC)
bool WebProcessProxy::shouldAllowNonValidInjectedCode() const
{
    return false;
}
#endif

#if PLATFORM(COCOA)
bool WebProcessProxy::handleRemoteObjectRegistryMessage(IPC::Connection& connection, IPC::Decoder& decoder)
{
    if (!WebPageProxyIdentifier::isValidIdentifier(decoder.destinationID()))
        return false;

    WebPageProxyIdentifier pageID(decoder.destinationID());

    RefPtr page = WebPageProxy::fromIdentifier(pageID);
    if (!page)
        return true;

    if (!isAssociatedWithPage(pageID))
        return false;

    RefPtr registry = page->uiRemoteObjectRegistry();
    if (!registry)
        return true;

    registry->didReceiveMessage(connection, decoder);
    return true;
}
#endif

bool WebProcessProxy::dispatchMessage(IPC::Connection& connection, IPC::Decoder& decoder)
{
    // If AuxiliaryProcessProxy gets .messages.in, use WantsDispatchMessages and remove this.
    if (AuxiliaryProcessProxy::dispatchMessage(connection, decoder))
        return true;
    if (protect(processPool())->dispatchMessage(connection, decoder))
        return true;
    auto messageName = decoder.messageReceiverName();
#if PLATFORM(COCOA)
    if (messageName == Messages::RemoteObjectRegistry::messageReceiverName())
        return handleRemoteObjectRegistryMessage(connection, decoder);
#endif
    if (messageName == Messages::WebFrameProxy::messageReceiverName()) {
        if (RefPtr frame = FrameIdentifier::isValidIdentifier(decoder.destinationID()) ? WebFrameProxy::webFrame(FrameIdentifier(decoder.destinationID())) : nullptr)
            frame->didReceiveMessage(connection, decoder);
        return true;
    }
#if ENABLE(VIDEO) || ENABLE(WEB_AUDIO)
    if (messageName == Messages::RemoteMediaSessionManagerProxy::messageReceiverName()) {
        RemoteMediaSessionManagerProxy::singleton()->didReceiveMessage(connection, decoder);
        return true;
    }
#endif

    // FIXME: Add unhandled message logging.
    // WebProcessProxy will receive messages to instances that were removed from
    // the message receiver map. Filter these out.
    return true;
}

bool WebProcessProxy::dispatchSyncMessage(IPC::Connection& connection, IPC::Decoder& decoder, UniqueRef<IPC::Encoder>& replyEncoder)
{
    // If AuxiliaryProcessProxy gets .messages.in, use WantsDispatchMessages and remove this.
    if (AuxiliaryProcessProxy::dispatchSyncMessage(connection, decoder, replyEncoder))
        return true;
    if (protect(processPool())->dispatchSyncMessage(connection, decoder, replyEncoder))
        return true;
    // WebProcessProxy will receive messages to instances that were removed from
    // the message receiver map. Mark all messages as handled. Unreplied messages
    // will be cancelled by the caller.
    return true;
}

ProcessTerminationReason WebProcessProxy::terminationReason() const
{
    if (!m_sharedPreferencesForWebProcess.siteIsolationEnabled)
        return ProcessTerminationReason::Crash;

    for (auto& page : m_pageMap.values()) {
        if (this == &page->siteIsolatedProcess())
            return ProcessTerminationReason::Crash;
    }

    return ProcessTerminationReason::NonMainFrameWebContentProcessCrash;
}

void WebProcessProxy::didClose(IPC::Connection& connection)
{
#if OS(DARWIN)
    WEBPROCESSPROXY_RELEASE_LOG_ERROR(Process, "didClose: (web process %d crash)", connection.remoteProcessID());
#else
    WEBPROCESSPROXY_RELEASE_LOG_ERROR(Process, "didClose (web process crash)");
#endif

    processDidTerminateOrFailedToLaunch(terminationReason());
}

struct PageProcessTermination {
    Ref<WebPageProxy> page;
    ProcessTerminationScope scope;
    Vector<Ref<RemotePageProxy>> remotePages;
};

// Must run before shutDown(), which disconnects the frames and remote pages that this inspects.
// Pages whose main frame was in this process come first, so their clients are notified first.
Vector<PageProcessTermination> WebProcessProxy::classifyAffectedPagesUponTermination() const
{
    auto affectedPages = WTF::map(mainPages(), [](auto&& page) {
        return PageProcessTermination { WTF::move(page), ProcessTerminationScope::MainFrame, { } };
    });

    auto ensurePage = [&](Ref<WebPageProxy>&& page) -> PageProcessTermination& {
        auto index = affectedPages.findIf([&](auto& termination) {
            return termination.page.ptr() == page.ptr();
        });
        if (index != notFound)
            return affectedPages[index];
        affectedPages.append(PageProcessTermination { WTF::move(page), ProcessTerminationScope::NoFrames, { } });
        return affectedPages.last();
    };

    for (Ref remotePage : m_remotePages) {
        RefPtr page = remotePage->page();
        if (!page || page->isClosed())
            continue;
        if (auto& termination = ensurePage(page.releaseNonNull()); termination.scope != ProcessTerminationScope::MainFrame)
            termination.remotePages.append(WTF::move(remotePage));
    }

    // A provisional main frame load that took over the page's RemotePageProxy in this process
    // removed it from m_remotePages, so look for the page's committed frames here too.
    for (Ref provisionalPage : m_provisionalPages) {
        if (RefPtr page = provisionalPage->page(); page && !page->isClosed() && page->hasCommittedFrameInProcess(*this))
            ensurePage(page.releaseNonNull());
    }

    for (auto& termination : borrow(affectedPages)) {
        if (termination.scope != ProcessTerminationScope::MainFrame && protect(termination.page)->hasCommittedFrameInProcess(*this))
            termination.scope = ProcessTerminationScope::Subframes;
    }

    return affectedPages;
}

void WebProcessProxy::processDidTerminateOrFailedToLaunch(ProcessTerminationReason reason)
{
    auto pid = lastProcessID();

    WEBPROCESSPROXY_RELEASE_LOG_ERROR(Process, "processDidTerminateOrFailedToLaunch: reason=%" PUBLIC_LOG_STRING, processTerminationReasonToString(reason));

    // Protect ourselves, as the call to shutDown() below may otherwise cause us
    // to be deleted before we can finish our work.
    Ref protectedThis { *this };

    const Vector pages = mainPages();

    const Vector provisionalPages = [&] {
        Vector<Ref<ProvisionalPageProxy>> provisionalPages;
        m_provisionalPages.forEach([&](auto& page) {
            provisionalPages.append(page);
        });
        return provisionalPages;
    }();

    auto affectedPages = classifyAffectedPagesUponTermination();

    auto isResponsiveCallbacks = std::exchange(m_isResponsiveCallbacks, { });
    for (auto& callback : borrow(isResponsiveCallbacks))
        callback(false);

    Ref processPool = this->processPool();
    if (auto& handler = processPool->webProcessTerminationHandlerForTesting())
        handler(pid, reason);

    if (isStandaloneServiceWorkerProcess())
        processPool->serviceWorkerProcessCrashed(pid, reason);

    for (auto& page : pages)
        page->markProcessesIneligibleForWebProcessCache();

#if ENABLE(WEBDRIVER_BIDI)
    if (RefPtr automationSession = processPool->automationSession())
        automationSession->webProcessDidTerminate(coreProcessIdentifier());
#endif

    shutDown();

    // FIXME: Perhaps this should consider ProcessTerminationReasons ExceededMemoryLimit, ExceededCPULimit, Unresponsive as well.
    if (pages.size() == 1 && (reason == ProcessTerminationReason::Crash || reason == ProcessTerminationReason::InvalidMessageToUIProcess)) {
        auto& page = pages[0];
        auto domain = PublicSuffixStore::singleton().topPrivatelyControlledDomain(URL({ }, page->currentURL().impl()).host());
        if (!domain.isEmpty())
            page->logDiagnosticMessageWithEnhancedPrivacy(WebCore::DiagnosticLoggingKeys::domainCausingCrashKey(), domain, WebCore::ShouldSample::No);
    }

#if ENABLE(ROUTING_ARBITRATION)
    if (RefPtr routingArbitrator = m_routingArbitrator.get())
        routingArbitrator->processDidTerminate();
#endif

    // There is a nested transaction in WebPageProxy::resetStateAfterProcessExited() that we don't want to commit before the client calls below.
    auto pageLoadStateTransactions = WTF::map(pages, [&](auto& page) {
        auto transaction = protect(page->pageLoadState())->transaction();
        page->resetStateAfterProcessTermination(reason);
        return transaction;
    });

    for (auto& provisionalPage : provisionalPages)
        provisionalPage->processDidTerminate();

    for (auto& termination : borrow(affectedPages)) {
        Ref page = termination.page;
        if (termination.scope == ProcessTerminationScope::MainFrame) {
            page->mainFrameProcessDidTerminate(*this);
            continue;
        }
        page->nonMainFrameProcessDidTerminate(*this);
        // Clear termination.remotePages now so disconnected RemotePageProxy objects are destroyed
        // before client callbacks run.
        termination.remotePages.clear();
    }

    // Notify clients only after updating every affected page, because a callback can reload or
    // close other pages.
    for (const auto& termination : borrow(affectedPages))
        protect(termination.page)->dispatchProcessDidTerminate(pid, termination.scope, reason);
}

bool WebProcessProxy::detectAndHandleTermination()
{
    if (state() != State::Running || !wasTerminated())
        return false;

    WEBPROCESSPROXY_RELEASE_LOG_ERROR(Process, "detectAndHandleTermination: process exited before its connection was closed");
    processDidTerminateOrFailedToLaunch(terminationReason());
    return true;
}

void WebProcessProxy::didReceiveInvalidMessage(IPC::Connection& connection, IPC::MessageName messageName, const Vector<uint32_t>& indexOfObjectFailingDecoding)
{
    logInvalidMessage(connection, messageName);

    WebProcessPool::didReceiveInvalidMessage(messageName);

    requestTermination(ProcessTerminationReason::InvalidMessageToUIProcess, messageName);
}

void WebProcessProxy::didBecomeUnresponsive()
{
    WEBPROCESSPROXY_RELEASE_LOG_ERROR(Process, "didBecomeUnresponsive:");

    Ref protectedThis { *this };

    m_isResponsive = NoOrMaybe::No;

    auto isResponsiveCallbacks = WTF::move(m_isResponsiveCallbacks);

    for (Ref page : pages())
        page->processDidBecomeUnresponsive(*this);

    bool isWebProcessResponsive = false;
    for (auto& callback : borrow(isResponsiveCallbacks))
        callback(isWebProcessResponsive);

    // If the web process becomes unresponsive and only runs service/shared workers, kill it ourselves since there are no native clients to do it.
    if (isRunningWorkers() && m_pageMap.isEmpty()) {
        WEBPROCESSPROXY_RELEASE_LOG_ERROR(PerformanceLogging, "didBecomeUnresponsive: Terminating worker-only web process because it is unresponsive");
        disableRemoteWorkers({ RemoteWorkerType::ServiceWorker, RemoteWorkerType::SharedWorker });
        terminate();
    }
}

void WebProcessProxy::didBecomeResponsive()
{
    WEBPROCESSPROXY_RELEASE_LOG(Process, "didBecomeResponsive:");
    m_isResponsive = NoOrMaybe::Maybe;

    for (Ref page : pages())
        page->processDidBecomeResponsive(*this);
}

void WebProcessProxy::willChangeIsResponsive()
{
    for (Ref page : pages())
        page->willChangeProcessIsResponsive();
}

void WebProcessProxy::didChangeIsResponsive()
{
    for (Ref page : pages())
        page->didChangeProcessIsResponsive();
}

#if ENABLE(IPC_TESTING_API)
void WebProcessProxy::setIgnoreInvalidMessageForTesting()
{
    if (state() == State::Running)
        protect(connection())->setIgnoreInvalidMessageForTesting();
    m_ignoreInvalidMessageForTesting = true;
}
#endif

#if ENABLE(ATTACHMENT_ELEMENT)
void WebProcessProxy::addAllowedAttachmentFilePath(const String& filePath)
{
    if (!filePath.isEmpty())
        m_allowedAttachmentFilePaths.add(filePath);
}

bool WebProcessProxy::isAllowedAttachmentFilePath(const String& filePath) const
{
    return m_allowedAttachmentFilePaths.contains(filePath);
}
#endif

void WebProcessProxy::didFinishLaunching(ProcessLauncher* launcher, IPC::Connection::Identifier&& connectionIdentifier)
{
    WEBPROCESSPROXY_RELEASE_LOG(Process, "didFinishLaunching:");
    ASSERT(m_isRunningProcess);
    RELEASE_ASSERT(isMainThreadOrCheckDisabled());

    Ref protectedThis { *this };
    bool didTerminate = !connectionIdentifier;
    AuxiliaryProcessProxy::didFinishLaunching(launcher, WTF::move(connectionIdentifier));

    if (didTerminate) {
        WEBPROCESSPROXY_RELEASE_LOG_ERROR(Process, "didFinishLaunching: Invalid connection identifier (web process failed to launch)");
        processDidTerminateOrFailedToLaunch(terminationReason());
        return;
    }

#if PLATFORM(COCOA)
    if (RefPtr websiteDataStore = m_websiteDataStore)
        protect(websiteDataStore->networkProcess())->sendXPCEndpointToProcess(*this);
#endif

    protect(processPool())->processDidFinishLaunching(*this);
    m_backgroundResponsivenessTimer->updateState();

#if ENABLE(IPC_TESTING_API)
    if (m_ignoreInvalidMessageForTesting)
        protect(connection())->setIgnoreInvalidMessageForTesting();
#endif

#if USE(RUNNINGBOARD) && PLATFORM(MAC)
    for (Ref page : mainPages()) {
        if (page->preferences().backgroundWebContentRunningBoardThrottlingEnabled()) {
            setRunningBoardThrottlingEnabled();
            break;
        }
    }
    for (auto& weakRemotePage : remotePages()) {
        if (RefPtr remotePage = weakRemotePage.get()) {
            if (protect(remotePage->page())->preferences().backgroundWebContentRunningBoardThrottlingEnabled()) {
                setRunningBoardThrottlingEnabled();
                break;
            }
        }
    }
#endif // USE(RUNNINGBOARD) && PLATFORM(MAC)

    updateNearSuspendedAssertionPolicy();

#if PLATFORM(COCOA)
    unblockAccessibilityServerIfNeeded();
#if ENABLE(REMOTE_INSPECTOR)
    enableRemoteInspectorIfNeeded();
#endif
#endif

    beginResponsivenessChecks();
}

auto WebProcessProxy::visiblePageToken() const -> VisibleWebPageToken
{
    return m_visiblePageCounter.count();
}

void WebProcessProxy::addPreviouslyApprovedFileURL(const URL& url)
{
    ASSERT(url.protocolIsFile());
    String fileSystemPath = url.fileSystemPath();
    if (!fileSystemPath.isEmpty())
        m_previouslyApprovedFilePaths.add(fileSystemPath);
}

void WebProcessProxy::addPreviouslyApprovedFileURLsFromFrameStateTree(const FrameState& frameState)
{
    URL url { frameState.urlString.impl() };
    if (url.protocolIsFile())
        addPreviouslyApprovedFileURL(url);
    URL originalURL { frameState.originalURLString.impl() };
    if (originalURL.protocolIsFile())
        addPreviouslyApprovedFileURL(originalURL);
    for (auto& child : borrow(frameState.children))
        addPreviouslyApprovedFileURLsFromFrameStateTree(child.get());
}

bool WebProcessProxy::wasPreviouslyApprovedFileURL(const URL& url) const
{
    ASSERT(url.protocolIsFile());
    String fileSystemPath = url.fileSystemPath();
    if (fileSystemPath.isEmpty())
        return false;
    return m_previouslyApprovedFilePaths.contains(fileSystemPath);
}

bool WebProcessProxy::hasGrantedSandboxExtensionForFile(const URL& url) const
{
    return m_mayHaveUniversalFileReadSandboxExtension
        || hasAssumedReadAccessToURL(url)
        || wasPreviouslyApprovedFileURL(url);
}

void WebProcessProxy::recordUserGestureAuthorizationToken(PageIdentifier pageID, WTF::UUID authorizationToken)
{
    if (!authorizationToken)
        return;

    m_userInitiatedActionByAuthorizationTokenMap.ensure(pageID, [] {
        return UserInitiatedActionByAuthorizationTokenMap { };
    }).iterator->value.ensure(authorizationToken, [authorizationToken] {
        Ref action = API::UserInitiatedAction::create();
        action->setAuthorizationToken(authorizationToken);
        return action;
    });
}

RefPtr<API::UserInitiatedAction> WebProcessProxy::userInitiatedActivity(std::optional<UserGestureTokenIdentifier> identifier)
{
    if (!identifier)
        return nullptr;

    return m_userInitiatedActionMap.ensure(*identifier, [] {
        return API::UserInitiatedAction::create();
    }).iterator->value.ptr();
}

RefPtr<API::UserInitiatedAction> WebProcessProxy::userInitiatedActivity(PageIdentifier pageID, std::optional<WTF::UUID> authorizationToken, std::optional<UserGestureTokenIdentifier> identifier)
{
    if (!identifier)
        return nullptr;

    if (authorizationToken) {
        Borrow userInitiatedActionByAuthorizationTokenMap { m_userInitiatedActionByAuthorizationTokenMap };
        auto authorizationTokenMapByPageIterator = userInitiatedActionByAuthorizationTokenMap->find(pageID);
        if (authorizationTokenMapByPageIterator != userInitiatedActionByAuthorizationTokenMap->end()) {
            if (RefPtr action = authorizationTokenMapByPageIterator->value.get(*authorizationToken)) {
                return m_userInitiatedActionMap.ensure(*identifier, [&] {
                    return Ref { *action };
                }).iterator->value.ptr();
            }
        }
    }

    return userInitiatedActivity(identifier);
}

void WebProcessProxy::consumeIfNotVerifiablyFromUIProcess(PageIdentifier pageID, API::UserInitiatedAction& action, std::optional<WTF::UUID> authToken)
{
    auto authorizationTokenMapByPageIterator = m_userInitiatedActionByAuthorizationTokenMap.find(pageID);
    if (authorizationTokenMapByPageIterator != m_userInitiatedActionByAuthorizationTokenMap.end()) {
        if (authToken && authorizationTokenMapByPageIterator->value.contains(*authToken)) {
            m_userInitiatedActionByAuthorizationTokenMap.remove(authorizationTokenMapByPageIterator);
            return;
        }
    }
    action.setConsumed();
}

bool WebProcessProxy::isResponsive() const
{
    return responsivenessTimer().isResponsive() && m_backgroundResponsivenessTimer->isResponsive();
}

void WebProcessProxy::didDestroyUserGestureToken(PageIdentifier pageID, UserGestureTokenIdentifier identifier)
{
    auto authorizationTokenMapByPageIterator = m_userInitiatedActionByAuthorizationTokenMap.find(pageID);
    if (authorizationTokenMapByPageIterator != m_userInitiatedActionByAuthorizationTokenMap.end()) {
        if (auto removed = m_userInitiatedActionMap.take(identifier); removed && removed->authorizationToken()) {
            authorizationTokenMapByPageIterator->value.remove(*removed->authorizationToken());
            if (authorizationTokenMapByPageIterator->value.isEmpty())
                m_userInitiatedActionByAuthorizationTokenMap.remove(authorizationTokenMapByPageIterator);
        }
    }
}

bool WebProcessProxy::canBeAddedToWebProcessCache() const
{
    if (m_isPrintProcess) {
        WEBPROCESSPROXY_RELEASE_LOG(Process, "canBeAddedToWebProcessCache: Not adding to process cache because the process is the print process");
        return false;
    }

    if (isRunningServiceWorkers()) {
        WEBPROCESSPROXY_RELEASE_LOG(Process, "canBeAddedToWebProcessCache: Not adding to process cache because the process is running workers");
        return false;
    }

    if (crossOriginMode() == CrossOriginMode::Isolated) {
        WEBPROCESSPROXY_RELEASE_LOG(Process, "canBeAddedToWebProcessCache: Not adding to process cache because the process is cross-origin isolated");
        return false;
    }

    if (WebKit::isInspectorProcessPool(processPool()))
        return false;

    return true;
}

void WebProcessProxy::decrementFrameProcessCount()
{
    ASSERT(m_frameProcessCount);
    // A process backing live FrameProcesses (e.g. cross-site subframes preserved in the
    // back/forward cache) is kept out of the WebProcess cache and alive by
    // canTerminateAuxiliaryProcess(). Once the last FrameProcess goes away we may now be able
    // to cache or shut the process down, so re-evaluate here as we do when other counts drop.
    if (!--m_frameProcessCount)
        maybeShutDown();
}

void WebProcessProxy::maybeShutDown()
{
    if (isDummyProcessProxy() && m_pageMap.isEmpty()) {
        ASSERT(state() == State::Terminated);
        protect(processPool())->disconnectProcess(*this);
        return;
    }

    // shutDownProcess() can re-entrantly trigger maybeShutDown() when
    // cancelAsyncReplyHandlers() releases shutdown-preventing scope tokens.
    if (state() == State::Terminated || m_isShuttingDown || !canTerminateAuxiliaryProcess())
        return;

    if (canBeAddedToWebProcessCache() && protect(processPool().webProcessCache())->addProcessIfPossible(*this)) {
        WEBPROCESSPROXY_RELEASE_LOG(ProcessSwapping, "maybeShutDown: adding process to WebProcess cache (isSharedProcess=%d, frameProcessCount=%" PRIu64 ")", isSharedProcess(), m_frameProcessCount);
        return;
    }

    shutDown();
}

bool WebProcessProxy::canTerminateAuxiliaryProcess()
{
    if (!m_pageMap.isEmpty()
        || !m_remotePages.computeIsEmpty()
        || !m_suspendedPages.computeIsEmpty()
        || !m_provisionalPages.computeIsEmpty()
        || m_frameProcessCount
        || m_isInProcessCache
        || m_shutdownPreventingScopeCounter.value()) {
        WEBPROCESSPROXY_RELEASE_LOG(Process, "canTerminateAuxiliaryProcess: returns false (pageCount=%u, remotePageCount=%u, provisionalPageCount=%u, suspendedPageCount=%u, frameProcessCount=%" PRIu64 ", m_isInProcessCache=%d, m_shutdownPreventingScopeCounter=%zu)", m_pageMap.size(), m_remotePages.computeSize(), m_provisionalPages.computeSize(), m_suspendedPages.computeSize(), m_frameProcessCount, m_isInProcessCache, m_shutdownPreventingScopeCounter.value());
        return false;
    }

    if (isRunningServiceWorkers()) {
        WEBPROCESSPROXY_RELEASE_LOG(Process, "canTerminateAuxiliaryProcess: returns false because process is running service workers");
        return false;
    }

    if (!processPool().shouldTerminate(*this)) {
        WEBPROCESSPROXY_RELEASE_LOG(Process, "canTerminateAuxiliaryProcess: returns false because process termination is disabled");
        return false;
    }

    WEBPROCESSPROXY_RELEASE_LOG(Process, "canTerminateAuxiliaryProcess: returns true");
    return true;
}

void WebProcessProxy::shouldTerminate(CompletionHandler<void(bool)>&& completionHandler)
{
    bool shouldTerminate = canTerminateAuxiliaryProcess();
    if (shouldTerminate) {
        // We know that the web process is going to terminate so start shutting it down in the UI process.
        shutDown();
    }
    completionHandler(shouldTerminate);
}

void WebProcessProxy::updateTextCheckerState()
{
    if (canSendMessage())
        send(Messages::WebProcess::SetTextCheckerState(TextChecker::state()), 0);
}

void WebProcessProxy::windowServerConnectionStateChanged()
{
    for (Ref page : pages())
        page->activityStateDidChange(ActivityState::IsVisuallyIdle);
}

#if HAVE(MOUSE_DEVICE_OBSERVATION)

void WebProcessProxy::notifyHasMouseDeviceChanged(bool hasMouseDevice)
{
    ASSERT(isMainRunLoop());
    for (auto webProcessProxy : WebProcessProxy::allProcesses())
        webProcessProxy->send(Messages::WebProcess::SetHasMouseDevice(hasMouseDevice), 0);
}

#endif // HAVE(MOUSE_DEVICE_OBSERVATION)

#if HAVE(STYLUS_DEVICE_OBSERVATION)

void WebProcessProxy::notifyHasStylusDeviceChanged(bool hasStylusDevice)
{
    ASSERT(isMainRunLoop());
    for (auto webProcessProxy : WebProcessProxy::allProcesses())
        webProcessProxy->send(Messages::WebProcess::SetHasStylusDevice(hasStylusDevice), 0);
}

#endif // HAVE(STYLUS_DEVICE_OBSERVATION)

void WebProcessProxy::fetchWebsiteData(PAL::SessionID sessionID, OptionSet<WebsiteDataType> dataTypes, CompletionHandler<void(WebsiteData)>&& completionHandler)
{
    ASSERT(canSendMessage());
    ASSERT_UNUSED(sessionID, sessionID == this->sessionID());

    WEBPROCESSPROXY_RELEASE_LOG(ProcessSuspension, "fetchWebsiteData: Taking a background assertion because the Web process is fetching Website data");

    sendWithAsyncReply(Messages::WebProcess::FetchWebsiteData(dataTypes), [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)] (auto reply) mutable {
#if RELEASE_LOG_DISABLED
        UNUSED_PARAM(this);
#endif
        completionHandler(WTF::move(reply));
        WEBPROCESSPROXY_RELEASE_LOG(ProcessSuspension, "fetchWebsiteData: Releasing a background assertion because the Web process is done fetching Website data");
    });
}

void WebProcessProxy::deleteWebsiteData(PAL::SessionID sessionID, OptionSet<WebsiteDataType> dataTypes, WallTime modifiedSince, CompletionHandler<void()>&& completionHandler)
{
    ASSERT(canSendMessage());
    ASSERT_UNUSED(sessionID, sessionID == this->sessionID());

    WEBPROCESSPROXY_RELEASE_LOG(ProcessSuspension, "deleteWebsiteData: Taking a background assertion because the Web process is deleting Website data");

    sendWithAsyncReply(Messages::WebProcess::DeleteWebsiteData(dataTypes, modifiedSince), [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)] () mutable {
#if RELEASE_LOG_DISABLED
        UNUSED_PARAM(this);
#endif
        completionHandler();
        WEBPROCESSPROXY_RELEASE_LOG(ProcessSuspension, "deleteWebsiteData: Releasing a background assertion because the Web process is done deleting Website data");
    });
}

void WebProcessProxy::deleteWebsiteDataForOrigins(PAL::SessionID sessionID, OptionSet<WebsiteDataType> dataTypes, const Vector<WebCore::SecurityOriginData>& origins, CompletionHandler<void()>&& completionHandler)
{
    ASSERT(canSendMessage());
    ASSERT_UNUSED(sessionID, sessionID == this->sessionID());

    WEBPROCESSPROXY_RELEASE_LOG(ProcessSuspension, "deleteWebsiteDataForOrigins: Taking a background assertion because the Web process is deleting Website data for several origins");

    sendWithAsyncReply(Messages::WebProcess::DeleteWebsiteDataForOrigins(dataTypes, origins), [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)] () mutable {
#if RELEASE_LOG_DISABLED
        UNUSED_PARAM(this);
#endif
        completionHandler();
        WEBPROCESSPROXY_RELEASE_LOG(ProcessSuspension, "deleteWebsiteDataForOrigins: Releasing a background assertion because the Web process is done deleting Website data for several origins");
    });
}

void WebProcessProxy::requestTermination(ProcessTerminationReason reason, std::optional<IPC::MessageName> invalidMessageName)
{
    if (state() == State::Terminated)
        return;

    Ref protectedThis { *this };
    WEBPROCESSPROXY_RELEASE_LOG_ERROR(Process, "requestTermination: reason=%" PUBLIC_LOG_STRING, processTerminationReasonToString(reason));

    AuxiliaryProcessProxy::terminate(invalidMessageName);

    processDidTerminateOrFailedToLaunch(reason);
}

void WebProcessProxy::enableSuddenTermination()
{
    if (state() != State::Running)
        return;

    ASSERT(m_numberOfTimesSuddenTerminationWasDisabled);
    WebCore::enableSuddenTermination();
    --m_numberOfTimesSuddenTerminationWasDisabled;
}

void WebProcessProxy::disableSuddenTermination()
{
    if (state() != State::Running)
        return;

    WebCore::disableSuddenTermination();
    ++m_numberOfTimesSuddenTerminationWasDisabled;
}

RefPtr<API::Object> WebProcessProxy::transformHandlesToObjects(API::Object* object)
{
    struct Transformer final : UserData::Transformer {
        Transformer(WebProcessProxy& webProcessProxy)
            : m_webProcessProxy(webProcessProxy)
        {
        }

        bool shouldTransformObject(const API::Object& object) const override
        {
            switch (object.type()) {
            case API::Object::Type::FrameHandle:
                return downcast<const API::FrameHandle>(object).isAutoconverting();

            case API::Object::Type::PageHandle:
                return downcast<const API::PageHandle>(object).isAutoconverting();

            default:
                return false;
            }
        }

        RefPtr<API::Object> transformObject(API::Object& object) const override
        {
            switch (object.type()) {
            case API::Object::Type::FrameHandle: {
                ASSERT(downcast<API::FrameHandle>(object).isAutoconverting());
                auto frameID = downcast<API::FrameHandle>(object).frameID();
                return WebFrameProxy::webFrame(frameID);
            }
            case API::Object::Type::PageHandle:
                ASSERT(downcast<API::PageHandle>(object).isAutoconverting());
                return protect(process())->webPage(downcast<API::PageHandle>(object).pageProxyID());

            default:
                return &object;
            }
        }

        NODELETE WebProcessProxy& process() const { return m_webProcessProxy; }

        WeakRef<WebProcessProxy> m_webProcessProxy;
    };

    return UserData::transform(object, Transformer(*this));
}

RefPtr<API::Object> WebProcessProxy::transformObjectsToHandles(API::Object* object)
{
    struct Transformer final : UserData::Transformer {
        bool shouldTransformObject(const API::Object& object) const override
        {
            switch (object.type()) {
            case API::Object::Type::Frame:
            case API::Object::Type::Page:
            case API::Object::Type::PageGroup:
                return true;

            default:
                return false;
            }
        }

        RefPtr<API::Object> transformObject(API::Object& object) const override
        {
            switch (object.type()) {
            case API::Object::Type::Frame:
                return API::FrameHandle::createAutoconverting(downcast<WebFrameProxy>(object).frameID());

            case API::Object::Type::Page:
                return API::PageHandle::createAutoconverting(downcast<WebPageProxy>(object).identifier(), downcast<WebPageProxy>(object).webPageIDInMainFrameProcess());

            default:
                return &object;
            }
        }
    };

    return UserData::transform(object, Transformer());
}

void WebProcessProxy::sendPrepareToSuspend(IsSuspensionImminent isSuspensionImminent, double remainingRunTime, CompletionHandler<void()>&& completionHandler)
{
    WEBPROCESSPROXY_RELEASE_LOG(ProcessSuspension, "sendPrepareToSuspend: isSuspensionImminent=%d", isSuspensionImminent == IsSuspensionImminent::Yes);
    sendWithAsyncReply(Messages::WebProcess::PrepareToSuspend(isSuspensionImminent == IsSuspensionImminent::Yes, MonotonicTime::now() + Seconds(remainingRunTime)), WTF::move(completionHandler), 0, { }, ShouldStartProcessThrottlerActivity::No);

    for (Ref page : mainPages()) {
        if (RefPtr drawingArea = page->drawingArea())
            drawingArea->hideContentUntilPendingUpdate();
    }
    for (Ref provisionalPage : m_provisionalPages) {
        if (RefPtr drawingArea = provisionalPage->drawingArea())
            drawingArea->hideContentUntilPendingUpdate();
    }
}

void WebProcessProxy::sendProcessDidResume(ResumeReason)
{
    WEBPROCESSPROXY_RELEASE_LOG(ProcessSuspension, "sendProcessDidResume:");
    if (canSendMessage())
        send(Messages::WebProcess::ProcessDidResume(), 0);
}

void WebProcessProxy::setThrottleStateForTesting(ProcessThrottleState state)
{
    m_areThrottleStateChangesEnabled = true;
    didChangeThrottleState(state);
    m_areThrottleStateChangesEnabled = false;
}

void WebProcessProxy::didChangeThrottleState(ProcessThrottleState type)
{
    AuxiliaryProcessProxy::didChangeThrottleState(type);

    auto scope = makeScopeExit([this, protectedThis = Ref { *this }]() {
        updateRuntimeStatistics();
    });

    if (!m_areThrottleStateChangesEnabled) [[unlikely]]
        return;
    WEBPROCESSPROXY_RELEASE_LOG(ProcessSuspension, "didChangeThrottleState: type=%u", (unsigned)type);

    bool isNowSuspended = type == ProcessThrottleState::Suspended;
    if (m_lastNotifiedNetworkProcessSuspended != isNowSuspended) {
        m_lastNotifiedNetworkProcessSuspended = isNowSuspended;
        // The network process aborts in-progress IndexedDB transactions of a suspended process
        // when they block transactions from other processes, so it needs to know about
        // suspension state changes.
        if (RefPtr dataStore = m_websiteDataStore) {
            if (RefPtr networkProcess = dataStore->networkProcessIfExists())
                networkProcess->send(Messages::NetworkProcess::SetWebProcessSuspended(coreProcessIdentifier(), isNowSuspended), 0);
        }
    }

    if (isStandaloneServiceWorkerProcess()) {
        WEBPROCESSPROXY_RELEASE_LOG(ProcessSuspension, "didChangeThrottleState: Release all assertions for network process because this is a service worker process without page");
        m_foregroundToken = nullptr;
        m_backgroundToken = nullptr;
        return;
    }

    ASSERT(!m_backgroundToken || !m_foregroundToken);

    switch (type) {
    case ProcessThrottleState::Suspended:
        WEBPROCESSPROXY_RELEASE_LOG(ProcessSuspension, "didChangeThrottleState(Suspended) Release all assertions for network process");
        m_foregroundToken = nullptr;
        m_backgroundToken = nullptr;
#if PLATFORM(IOS_FAMILY)
        for (Ref page : pages())
            page->processWillBecomeSuspended(protect(*this));
#endif
        break;

    case ProcessThrottleState::Background:
        WEBPROCESSPROXY_RELEASE_LOG(ProcessSuspension, "didChangeThrottleState(Background) Taking background assertion for network process");
        m_backgroundToken = protect(processPool())->backgroundWebProcessToken();
        m_foregroundToken = nullptr;
        break;
    
    case ProcessThrottleState::Foreground:
        WEBPROCESSPROXY_RELEASE_LOG(ProcessSuspension, "didChangeThrottleState(Foreground) Taking foreground assertion for network process");
        m_foregroundToken = protect(processPool())->foregroundWebProcessToken();
        m_backgroundToken = nullptr;
#if PLATFORM(IOS_FAMILY)
        for (Ref page : pages())
            page->processWillBecomeForeground(protect(*this));
#endif
        break;
    }

    ASSERT(!m_backgroundToken || !m_foregroundToken);
    m_backgroundResponsivenessTimer->updateState();

    updateMediaStreamingActivity();
}

void WebProcessProxy::didDropLastAssertion()
{
    m_backgroundResponsivenessTimer->updateState();
    updateRuntimeStatistics();
}

void WebProcessProxy::prepareToDropLastAssertion(CompletionHandler<void()>&& completionHandler)
{
#if !ENABLE(NON_VISIBLE_WEBPROCESS_MEMORY_CLEANUP_TIMER) && ENABLE(WEBPROCESS_CACHE)
    if (isInProcessCache() || !m_suspendedPages.computeIsEmpty() || (canTerminateAuxiliaryProcess() && canBeAddedToWebProcessCache())) {
        // We avoid freeing caches if:
        //
        //  1. The process is already in the WebProcess cache.
        //  2. The process is already in the back/forward cache.
        //  3. The process might end up in the process cache (canTerminateAuxiliaryProcess() && canBeAddedToWebProcessCache())
        //
        // The idea here is that we want these cached processes to retain useful data if they're
        // reused. They have a low jetsam priority and will be killed by our low memory handler or
        // the kernel if necessary.
        return completionHandler();
    }
    // When the WebProcess cache is enabled, instead of freeing caches in the PrepareToSuspend
    // we free caches here just before we drop our last process assertion.
    sendWithAsyncReply(Messages::WebProcess::ReleaseMemory(), WTF::move(completionHandler), 0, { }, ShouldStartProcessThrottlerActivity::No);
#else
    completionHandler();
#endif
}

void WebProcessProxy::updateAudibleMediaAssertions()
{
    bool hasAudibleMainPage = std::ranges::any_of(mainPages(), [](auto& page) {
#if ENABLE(EXTENSION_MEDIA_CAPABILITIES)
        if (page->preferences().mediaCapabilityGrantsEnabled())
            return false;
#endif
        return page->mainFrameMediaState().contains(MediaProducerMediaState::IsPlayingAudio);
    });
    bool hasAudibleRemotePage = std::ranges::any_of(remotePages(), [](auto& remotePage) {
#if ENABLE(EXTENSION_MEDIA_CAPABILITIES)
        if (RefPtr page = remotePage ? protect(remotePage->page()) : nullptr) {
            if (page->preferences().mediaCapabilityGrantsEnabled())
                return false;
        }
#endif
        return remotePage ? remotePage->mediaState().contains(MediaProducerMediaState::IsPlayingAudio) : false;
    });
    bool hasAudibleWebPage = canSendMessage() && (hasAudibleMainPage || hasAudibleRemotePage);

    if (!!m_audibleMediaActivity == hasAudibleWebPage)
        return;

    if (hasAudibleWebPage) {
        WEBPROCESSPROXY_RELEASE_LOG(ProcessSuspension, "updateAudibleMediaAssertions: Taking MediaPlayback assertion for WebProcess");
        m_audibleMediaActivity = AudibleMediaActivity {
            ProcessAssertion::create(*this, "WebKit Media Playback"_s, ProcessAssertionType::MediaPlayback),
            protect(processPool())->webProcessWithAudibleMediaToken()
        };
    } else {
        WEBPROCESSPROXY_RELEASE_LOG(ProcessSuspension, "updateAudibleMediaAssertions: Releasing MediaPlayback assertion for WebProcess");
        m_audibleMediaActivity = std::nullopt;
    }
}

void WebProcessProxy::updateMediaStreamingActivity()
{
    bool hasMediaStreamingMainPage = std::ranges::any_of(mainPages(), [](auto& page) {
        return page->mainFrameMediaState().contains(MediaProducerMediaState::HasStreamingActivity);
    });
    bool hasMediaStreamingRemotePage = std::ranges::any_of(remotePages(), [](auto& remotePage) {
        return remotePage ? remotePage->mediaState().contains(MediaProducerMediaState::HasStreamingActivity) : false;
    });
    bool hasMediaStreamingWebPage = canSendMessage() && (hasMediaStreamingMainPage || hasMediaStreamingRemotePage);

    if (isSuspended())
        hasMediaStreamingWebPage = false;

    if (!!m_mediaStreamingActivity == hasMediaStreamingWebPage)
        return;

    if (hasMediaStreamingWebPage) {
        WEBPROCESSPROXY_RELEASE_LOG(ProcessSuspension, "updateMediaStreamingActivity: Start Media Networking Activity for WebProcess");
        m_mediaStreamingActivity = protect(processPool())->webProcessWithMediaStreamingToken();
    } else {
        WEBPROCESSPROXY_RELEASE_LOG(ProcessSuspension, "updateMediaStreamingActivity: Stop Media Networking Activity for WebProcess");
        m_mediaStreamingActivity = std::nullopt;
    }
}

void WebProcessProxy::isResponsive(CompletionHandler<void(bool isWebProcessResponsive)>&& callback)
{
    if (m_isResponsive == NoOrMaybe::No) {
        if (callback) {
            RunLoop::mainSingleton().dispatch([callback = WTF::move(callback)]() mutable {
                bool isWebProcessResponsive = false;
                callback(isWebProcessResponsive);
            });
        }
        return;
    }

    if (callback)
        m_isResponsiveCallbacks.append(WTF::move(callback));

    checkForResponsiveness([weakThis = WeakPtr { *this }]() mutable {
        if (!weakThis)
            return;

        for (auto& isResponsive : std::exchange(weakThis->m_isResponsiveCallbacks, { }))
            isResponsive(true);
    });
}

void WebProcessProxy::isResponsiveWithLazyStop()
{
    if (m_isResponsive == NoOrMaybe::No)
        return;

    if (!responsivenessTimer().hasActiveTimer()) {
        // We do not send a ping if we are already waiting for the WebProcess.
        // Spamming pings on a slow web process is not helpful.
        checkForResponsiveness([weakThis = WeakPtr { *this }]() mutable {
            if (!weakThis)
                return;

            for (auto& isResponsive : std::exchange(weakThis->m_isResponsiveCallbacks, { }))
                isResponsive(true);
        }, UseLazyStop::Yes);
    }
}

bool WebProcessProxy::shouldConfigureJSCForTesting() const
{
    return processPool().configuration().shouldConfigureJSCForTesting();
}

bool WebProcessProxy::isJITEnabled() const
{
    return processPool().configuration().isJITEnabled();
}

void WebProcessProxy::didReceiveBackgroundResponsivenessPing()
{
    m_backgroundResponsivenessTimer->didReceiveBackgroundResponsivenessPong();
}

void WebProcessProxy::processTerminated()
{
    WEBPROCESSPROXY_RELEASE_LOG(Process, "processTerminated:");
    m_backgroundResponsivenessTimer->processTerminated();
}

void WebProcessProxy::logDiagnosticMessageForResourceLimitTermination(const String& limitKey)
{
    if (pageCount()) {
        if (RefPtr page = pages()[0].ptr())
            page->logDiagnosticMessage(DiagnosticLoggingKeys::simulatedPageCrashKey(), limitKey, ShouldSample::No);
    }
}

void WebProcessProxy::memoryPressureStatusChanged(SystemMemoryPressureStatus status)
{
    m_memoryPressureStatus = status;

#if ENABLE(WEB_PROCESS_SUSPENSION_DELAY)
    if (RefPtr pool = m_processPool.get())
        pool->memoryPressureStatusChangedForProcess(*this, status);
#endif
}

#if ENABLE(WEB_PROCESS_SUSPENSION_DELAY)

void WebProcessProxy::updateWebProcessSuspensionDelay()
{
    for (Ref page : pages()) {
        // Ignore pages that only reference this process from the back/forward cache.
        if (page->isActivityTarget(*this))
            page->updateWebProcessSuspensionDelay();
    }
}

#endif

#if PLATFORM(COCOA)
void WebProcessProxy::processIsReadyToExit()
{
    if (pageCount() || provisionalPageCount() || remotePageCount() || m_shutdownPreventingScopeCounter.value()) {
        WEBPROCESSPROXY_RELEASE_LOG(Process, "processIsReadyToExit: Not terminating WebProcess because it is in use (pageCount=%u, provisionalPageCount=%u, remotePageCount=%u, shutdownPreventingScopeCount=%zu)", pageCount(), provisionalPageCount(), remotePageCount(), m_shutdownPreventingScopeCounter.value());
        return;
    }

    WEBPROCESSPROXY_RELEASE_LOG(Process, "processIsReadyToExit: Terminating WebProcess because it is idle and under memory pressure");
    requestTermination(ProcessTerminationReason::IdleExit);
}
#endif

void WebProcessProxy::didExceedActiveMemoryLimit()
{
    WEBPROCESSPROXY_RELEASE_LOG_ERROR(PerformanceLogging, "didExceedActiveMemoryLimit: Terminating WebProcess because it has exceeded the active memory limit");
    logDiagnosticMessageForResourceLimitTermination(DiagnosticLoggingKeys::exceededActiveMemoryLimitKey());
    requestTermination(ProcessTerminationReason::ExceededMemoryLimit);
}

void WebProcessProxy::didExceedInactiveMemoryLimit()
{
    WEBPROCESSPROXY_RELEASE_LOG_ERROR(PerformanceLogging, "didExceedInactiveMemoryLimit: Terminating WebProcess because it has exceeded the inactive memory limit");
    logDiagnosticMessageForResourceLimitTermination(DiagnosticLoggingKeys::exceededInactiveMemoryLimitKey());
    requestTermination(ProcessTerminationReason::ExceededMemoryLimit);
}

void WebProcessProxy::didExceedMemoryFootprintThreshold(uint64_t footprint)
{
    WEBPROCESSPROXY_RELEASE_LOG(PerformanceLogging, "didExceedMemoryFootprintThreshold: WebProcess exceeded notification threshold (current footprint: %" PRIu64 " MB)", footprint >> 20);

    RefPtr dataStore = websiteDataStore();
    if (!dataStore)
        return;

    String domain;
    bool wasPrivateRelayed = false;
    bool hasAllowedToRunInTheBackgroundActivity = false;

    for (Ref page : this->pages()) {
        auto pageDomain = PublicSuffixStore::singleton().topPrivatelyControlledDomain(URL({ }, page->currentURL().impl()).host());
        if (domain.isEmpty())
            domain = WTF::move(pageDomain);
        else if (domain != pageDomain)
            domain = "multiple"_s;

        wasPrivateRelayed = wasPrivateRelayed || page->pageLoadState().wasPrivateRelayed();
        hasAllowedToRunInTheBackgroundActivity = hasAllowedToRunInTheBackgroundActivity || page->hasAllowedToRunInTheBackgroundActivity();
    }

    if (domain.isEmpty())
        domain = "unknown"_s;

    auto activeTime = totalForegroundTime() + totalBackgroundTime() + totalSuspendedTime();
    dataStore->client().didExceedMemoryFootprintThreshold(footprint, domain, pageCount(), activeTime, throttler().currentState() == ProcessThrottleState::Foreground, wasPrivateRelayed ? WebCore::WasPrivateRelayed::Yes : WebCore::WasPrivateRelayed::No, hasAllowedToRunInTheBackgroundActivity ? WebsiteDataStoreClient::CanSuspend::No : WebsiteDataStoreClient::CanSuspend::Yes);
}

void WebProcessProxy::didInvalidateAllActivities()
{
    if (m_hasPendingActivityLoss)
        return;
    m_hasPendingActivityLoss = true;

    // Defer to the next run loop turn to stay off ProcessThrottler / ProcessAssertion invalidation
    // stacks.
    RunLoop::mainSingleton().dispatch([weakThis = WeakPtr { *this }] {
        RefPtr protectedThis = weakThis;
        if (!protectedThis)
            return;
        protectedThis->m_hasPendingActivityLoss = false;

        // If the process exited, handle termination instead of propagating the loss to the page's
        // other processes.
        if (protectedThis->wasTerminated()) {
            protectedThis->detectAndHandleTermination();
            return;
        }

        WEBPROCESSPROXY_RELEASE_LOG_WITH_THIS(ProcessSuspension, protectedThis, "didInvalidateAllActivities: Invalidating the activities of the pages of this process");
        for (Ref page : protectedThis->pages())
            page->processDidLoseActivities(*protectedThis);
    });
}

void WebProcessProxy::didExceedCPULimit()
{
    Ref protectedThis { *this };

    for (Ref page : pages()) {
        if (page->isPlayingAudio()) {
            WEBPROCESSPROXY_RELEASE_LOG(PerformanceLogging, "didExceedCPULimit: WebProcess has exceeded the background CPU limit but we are not terminating it because there is audio playing");
            return;
        }

        if (page->hasActiveAudioStream() || page->hasActiveVideoStream()) {
            WEBPROCESSPROXY_RELEASE_LOG(PerformanceLogging, "didExceedCPULimit: WebProcess has exceeded the background CPU limit but we are not terminating it because it is capturing audio / video");
            return;
        }

        if (page->isViewVisible()) {
            // We only notify the client that the process exceeded the CPU limit when it is visible, we do not terminate it.
            WEBPROCESSPROXY_RELEASE_LOG(PerformanceLogging, "didExceedCPULimit: WebProcess has exceeded the background CPU limit but we are not terminating it because it has a visible page");
            return;
        }
    }

#if PLATFORM(MAC) && USE(RUNNINGBOARD)
    // This background WebProcess is using too much CPU so we try to suspend it if possible.
    if (runningBoardThrottlingEnabled() && !throttler().isSuspended() && !isRunningServiceWorkers()) {
        WEBPROCESSPROXY_RELEASE_LOG_ERROR(PerformanceLogging, "didExceedCPULimit: Suspending background WebProcess that has exceeded the background CPU limit");
        throttler().invalidateAllActivitiesAndDropAssertion();
        return;
    }
#endif

    // We were unable to suspend the process or we are running service workers so we're terminating it.
    WEBPROCESSPROXY_RELEASE_LOG_ERROR(PerformanceLogging, "didExceedCPULimit: Terminating background WebProcess that has exceeded the background CPU limit");
    logDiagnosticMessageForResourceLimitTermination(DiagnosticLoggingKeys::exceededBackgroundCPULimitKey());
    requestTermination(ProcessTerminationReason::ExceededCPULimit);
}

void WebProcessProxy::updateBackgroundResponsivenessTimer()
{
    m_backgroundResponsivenessTimer->updateState();
}

#if !PLATFORM(COCOA)
const MemoryCompactLookupOnlyRobinHoodHashSet<String>& WebProcessProxy::platformPathsWithAssumedReadAccess()
{
    static NeverDestroyed<MemoryCompactLookupOnlyRobinHoodHashSet<String>> platformPathsWithAssumedReadAccess;
    return platformPathsWithAssumedReadAccess;
}
#endif

void WebProcessProxy::didCollectPrewarmInformation(IPC::Untrusted<WebCore::RegistrableDomain>&& untrustedDomain, const WebCore::PrewarmInformation& prewarmInformation)
{
    EXTRACT_WITH_MESSAGE_CHECK(domain, untrustedDomain, ProcessSpeaksForDomain { *this });
    MESSAGE_CHECK(!domain.isEmpty());
    protect(processPool())->didCollectPrewarmInformation(domain, prewarmInformation);
}

void WebProcessProxy::didObserveFirstPartyUserGesture(IPC::Untrusted<WebCore::Site>&& untrustedSite)
{
    EXTRACT_WITH_MESSAGE_CHECK(site, untrustedSite, ProcessParticipatesInPageWithSite { *this });
    MESSAGE_CHECK(!site.isEmpty());
    if (RefPtr dataStore = websiteDataStore())
        protect(dataStore->isolatedSiteStore())->addSite(site, IsolatedSiteStore::Signal::FirstPartyUserGesture);
}

void WebProcessProxy::activePagesDomainsForTesting(CompletionHandler<void(Vector<String>&&)>&& completionHandler)
{
    sendWithAsyncReply(Messages::WebProcess::GetActivePagesOriginsForTesting(), WTF::move(completionHandler));
}

void WebProcessProxy::unhandledMessagesForTesting(CompletionHandler<void(std::optional<uint64_t>, Vector<String>&&)>&& completionHandler)
{
    sendWithAsyncReply(Messages::WebProcess::GetUnhandledMessagesForTesting(), WTF::move(completionHandler));
}

#if ENABLE(NOTIFY_BLOCKING)
void WebProcessProxy::getNotifyStateForTesting(const String& name, CompletionHandler<void(std::optional<uint64_t>)>&& completionHandler)
{
    sendWithAsyncReply(Messages::WebProcess::GetNotifyStateForTesting(name), WTF::move(completionHandler));
}
#endif

#if ENABLE(SCRIPT_SOURCE_PROFILING) && ENABLE(IPC_TESTING_API)
void WebProcessProxy::flushScriptSourceProfilerForTesting(CompletionHandler<void()>&& completionHandler)
{
    sendWithAsyncReply(Messages::WebProcess::FlushScriptSourceProfilerForTesting(), WTF::move(completionHandler));
}
#endif

void WebProcessProxy::didStartProvisionalLoadForMainFrame(const URL& url)
{
    RELEASE_ASSERT(!isInProcessCache());
    WEBPROCESSPROXY_RELEASE_LOG(Loading, "didStartProvisionalLoadForMainFrame:");

    updateSiteForMainFrameNavigation(url);
}

void WebProcessProxy::didCommitMainFrameLoad(const URL& url)
{
    RELEASE_ASSERT(!isInProcessCache());

    if (!m_sharedPreferencesForWebProcess.siteIsolationEnabled || m_hasHostedPageWithoutSiteIsolation) {
        // We need to update site state both in didStartProvisionalLoad and didCommitMainFrameLoad when
        // Site Isolation is disabled, or when this process has hosted a page that has it disabled. For instance:
        //
        // - Process A starts a provisional load
        // - Response forces a BCG switch (e.g. due to COOP response header)
        // - Process B commits the load after the BCG switch
        //
        // Now both process A and B have to update the sites associated with their WebProcessProxy. This
        // code takes care of updating the state for process B.
        //
        // This is not necessary when site isolation is enabled, since that goes down a different site
        // update path even in the case of a BCG switch (didStartUsingProcessForSiteIsolation).
        updateSiteForMainFrameNavigation(url);
    }

    m_isCOOPCacheOriginUnconfirmed = false;

    if (m_coopCacheOrigin && !url.protocolIsAbout() && SecurityOriginData::fromURL(url) != *m_coopCacheOrigin) {
        WEBPROCESSPROXY_RELEASE_LOG(ProcessSwapping, "didCommitMainFrameLoad: Main frame committed a different origin, process is no longer eligible for the WebProcess cache");
        m_coopCacheOrigin = std::nullopt;
        setIneligbleForWebProcessCache();
    }
}

void WebProcessProxy::updateSiteForMainFrameNavigation(const URL& url)
{
    if (firstPartyAccessIsAnswerable(*this))
        return;

    // This process has been used for several registrable domains already.
    if (!m_site && m_site.error() == SiteState::MultipleSites)
        return;

    if (url.protocolIsAbout())
        return;

    if (!url.protocolIsInHTTPFamily() && !processPool().configuration().processSwapsOnNavigationWithinSameNonHTTPFamilyProtocol()) {
        // Unless the processSwapsOnNavigationWithinSameNonHTTPFamilyProtocol flag is set, we don't process swap on navigations withing the same
        // non HTTP(s) protocol. For this reason, we ignore the registrable domain and processes are not eligible for the process cache.
        m_site = makeUnexpected(SiteState::MultipleSites);
        return;
    }

    auto site = WebCore::Site { url };
    RefPtr dataStore = websiteDataStore();
    if (dataStore && m_site && *m_site != site) {
        if (isRunningServiceWorkers())
            protect(dataStore->networkProcess())->terminateRemoteWorkerContextConnectionWhenPossible(RemoteWorkerType::ServiceWorker, dataStore->sessionID(), m_site->domain(), coreProcessIdentifier());
        if (isRunningSharedWorkers())
            protect(dataStore->networkProcess())->terminateRemoteWorkerContextConnectionWhenPossible(RemoteWorkerType::SharedWorker, dataStore->sessionID(), m_site->domain(), coreProcessIdentifier());

        m_site = makeUnexpected(SiteState::MultipleSites);
        return;
    }

    if (m_sharedPreferencesForWebProcess.siteIsolationEnabled && !m_hasHostedPageWithoutSiteIsolation)
        ASSERT((m_site && *m_site == site) || m_site.error() == SiteState::SharedProcess);
    else {
        // Associate the process with this site.
        m_committedSites.add(site);
        m_site = WTF::move(site);
    }
}

void WebProcessProxy::didStartUsingProcessForSiteIsolation(const std::optional<WebCore::Site>& site, const WebCore::Site& mainFrameSite)
{
    if (!site) {
        ASSERT(m_site.error() == SiteState::NotYetSpecified || m_site.error() == SiteState::SharedProcess);
        m_sharedProcessDomains.clear();
        m_site = makeUnexpected(SiteState::SharedProcess);
        m_sharedProcessMainFrameSite = mainFrameSite;
        m_hostedSiteTracking = std::max(m_hostedSiteTracking, HostedSiteTracking::Recorded);
        sendHostedDomainsToNetworkProcess();
        return;
    }
    ASSERT(m_site ? (m_site.value().isEmpty() || m_site.value() == *site || !m_hasCommittedAnyProvisionalLoads) : (m_site.error() == SiteState::NotYetSpecified || m_site.error() == SiteState::MultipleSites));
    m_committedSites.add(*site);
    m_site = *site;
    m_hostedSiteTracking = std::max(m_hostedSiteTracking, HostedSiteTracking::Recorded);
    sendHostedDomainsToNetworkProcess();
}

unsigned WebProcessProxy::suspendedPageCount() const
{
    return m_suspendedPages.computeSize();
}

void WebProcessProxy::addSuspendedPageProxy(SuspendedPageProxy& suspendedPage)
{
    m_suspendedPages.add(suspendedPage);
    if (RefPtr page = suspendedPage.page())
        recordPageWithoutSiteIsolationIfNeeded(*page);
    auto suspendedPageCount = this->suspendedPageCount();
    WEBPROCESSPROXY_RELEASE_LOG(Process, "addSuspendedPageProxy: suspendedPageCount=%u", suspendedPageCount);
    if (suspendedPageCount == 1)
        send(Messages::WebProcess::SetHasSuspendedPageProxy(true), 0);
}

void WebProcessProxy::removeSuspendedPageProxy(SuspendedPageProxy& suspendedPage)
{
    ASSERT(m_suspendedPages.contains(suspendedPage));
    m_suspendedPages.remove(suspendedPage);
    auto suspendedPageCount = this->suspendedPageCount();
    WEBPROCESSPROXY_RELEASE_LOG(Process, "removeSuspendedPageProxy: suspendedPageCount=%u", suspendedPageCount);
    if (!suspendedPageCount) {
        if (RefPtr page = suspendedPage.page())
            reportProcessDisassociatedWithPageIfNecessary(page->identifier());
        send(Messages::WebProcess::SetHasSuspendedPageProxy(false), 0);
        maybeShutDown();
    }
}

void WebProcessProxy::reportProcessDisassociatedWithPageIfNecessary(WebPageProxyIdentifier pageID)
{
    if (isAssociatedWithPage(pageID))
        return;

    if (RefPtr page = webPage(pageID))
        page->processIsNoLongerAssociatedWithPage(*this);
}

bool WebProcessProxy::isAssociatedWithPage(WebPageProxyIdentifier pageID) const
{
    if (m_pageMap.contains(pageID))
        return true;

    for (Ref remotePage : m_remotePages) {
        if (remotePage->page() && remotePage->page()->identifier() == pageID)
            return true;
    }
    for (Ref provisionalPage : m_provisionalPages) {
        if (provisionalPage->page() && provisionalPage->page()->identifier() == pageID)
            return true;
    }
    for (auto& suspendedPage : m_suspendedPages) {
        if (suspendedPage.page() && suspendedPage.page()->identifier() == pageID)
            return true;
    }
    if (m_pagesPendingClose.contains(pageID))
        return true;
    return false;
}

WebProcessPool* WebProcessProxy::processPoolIfExists() const
{
    if (m_isPrewarmed || m_isInProcessCache)
        WEBPROCESSPROXY_RELEASE_LOG_ERROR(Process, "processPoolIfExists: trying to get WebProcessPool from an inactive WebProcessProxy");
    else
        ASSERT(m_processPool);
    return m_processPool.get();
}

void WebProcessProxy::enableMediaPlaybackIfNecessary()
{
    if (!m_sharedPreferencesForWebProcess.mediaPlaybackEnabled)
        return;

#if USE(AUDIO_SESSION)
    if (!WebCore::AudioSession::enableMediaPlayback())
        return;
#endif

#if ENABLE(ROUTING_ARBITRATION)
    ASSERT(!m_routingArbitrator);
    lazyInitialize(m_routingArbitrator, makeUniqueWithoutRefCountedCheck<AudioSessionRoutingArbitratorProxy>(*this));
#endif
}

void WebProcessProxy::sharedPreferencesDidChange()
{
    enableMediaPlaybackIfNecessary();

    auto currentVersion = m_sharedPreferencesForWebProcess.version;
    if (m_sharedPreferencesVersionInNetworkProcess != currentVersion) {
        RefPtr networkProcess = m_websiteDataStore ? m_websiteDataStore->networkProcessIfExists() : nullptr;
        if (networkProcess) {
            auto sharedPreferencesForWebProcess = m_sharedPreferencesForWebProcess;
            networkProcess->sharedPreferencesForWebProcessDidChange(*this, WTF::move(sharedPreferencesForWebProcess), [weakThis = WeakPtr { this }, syncedVersion = currentVersion]() {
                if (RefPtr process = weakThis.get())
                    process->didSyncSharedPreferencesForWebProcessWithNetworkProcess(syncedVersion);
            });
        }
    }

#if ENABLE(GPU_PROCESS)
    if (m_sharedPreferencesVersionInGPUProcess != currentVersion) {
        if (RefPtr gpuProcess = processPool().gpuProcess()) {
            auto sharedPreferencesForWebProcess = m_sharedPreferencesForWebProcess;
            gpuProcess->sharedPreferencesForWebProcessDidChange(*this, WTF::move(sharedPreferencesForWebProcess), [weakThis = WeakPtr { this }, syncedVersion = currentVersion]() {
                if (RefPtr process = weakThis.get())
                    process->didSyncSharedPreferencesForWebProcessWithGPUProcess(syncedVersion);
            });
        }
    }
#endif

#if ENABLE(MODEL_PROCESS)
    if (m_sharedPreferencesVersionInModelProcess != currentVersion) {
        if (RefPtr modelProcess = processPool().modelProcess()) {
            auto sharedPreferencesForWebProcess = m_sharedPreferencesForWebProcess;
            modelProcess->sharedPreferencesForWebProcessDidChange(*this, WTF::move(sharedPreferencesForWebProcess), [weakThis = WeakPtr { this }, syncedVersion = currentVersion]() {
                if (RefPtr process = weakThis.get())
                    process->didSyncSharedPreferencesForWebProcessWithModelProcess(syncedVersion);
            });
        }
    }
#endif
}

std::optional<SharedPreferencesForWebProcess> WebProcessProxy::updateSharedPreferences(const WebPreferencesStore& preferencesStore)
{
    if (WebKit::updateSharedPreferencesForWebProcess(m_sharedPreferencesForWebProcess, preferencesStore, lockdownMode() == WebProcessProxy::LockdownMode::Enabled)) {
        ++m_sharedPreferencesForWebProcess.version;
        sharedPreferencesDidChange();

        return m_sharedPreferencesForWebProcess;
    }
    return std::nullopt;
}

void WebProcessProxy::didSyncSharedPreferencesForWebProcessWithNetworkProcess(uint64_t syncedSharedPreferencesVersion)
{
    m_sharedPreferencesVersionInNetworkProcess = syncedSharedPreferencesVersion;
    if (m_sharedPreferencesVersionInNetworkProcess < m_awaitedSharedPreferencesVersion
#if ENABLE(GPU_PROCESS)
        || m_sharedPreferencesVersionInGPUProcess < m_awaitedSharedPreferencesVersion
#endif
#if ENABLE(MODEL_PROCESS)
        || m_sharedPreferencesVersionInModelProcess < m_awaitedSharedPreferencesVersion
#endif
        )
        return;
    auto completionHandler = std::exchange(m_sharedPreferencesForWebProcessCompletionHandler, { });
    if (!completionHandler)
        return;
    completionHandler(true);
    m_awaitedSharedPreferencesVersion = 0;
}

#if ENABLE(GPU_PROCESS)
void WebProcessProxy::didSyncSharedPreferencesForWebProcessWithGPUProcess(uint64_t syncedSharedPreferencesVersion)
{
    m_sharedPreferencesVersionInGPUProcess = syncedSharedPreferencesVersion;
    if (m_sharedPreferencesVersionInNetworkProcess < m_awaitedSharedPreferencesVersion
        || m_sharedPreferencesVersionInGPUProcess < m_awaitedSharedPreferencesVersion
#if ENABLE(MODEL_PROCESS)
        || m_sharedPreferencesVersionInModelProcess < m_awaitedSharedPreferencesVersion
#endif
        )
        return;
    auto completionHandler = std::exchange(m_sharedPreferencesForWebProcessCompletionHandler, { });
    if (!completionHandler)
        return;
    completionHandler(true);
    m_awaitedSharedPreferencesVersion = 0;
}
#endif

#if ENABLE(MODEL_PROCESS)
void WebProcessProxy::didSyncSharedPreferencesForWebProcessWithModelProcess(uint64_t syncedSharedPreferencesVersion)
{
    m_sharedPreferencesVersionInModelProcess = syncedSharedPreferencesVersion;
    if (m_sharedPreferencesVersionInNetworkProcess < m_awaitedSharedPreferencesVersion
#if ENABLE(GPU_PROCESS)
        || m_sharedPreferencesVersionInGPUProcess < m_awaitedSharedPreferencesVersion
#endif
        || m_sharedPreferencesVersionInModelProcess < m_awaitedSharedPreferencesVersion)
        return;
    auto completionHandler = std::exchange(m_sharedPreferencesForWebProcessCompletionHandler, { });
    if (!completionHandler)
        return;
    completionHandler(true);
    m_awaitedSharedPreferencesVersion = 0;
}
#endif

void WebProcessProxy::waitForSharedPreferencesForWebProcessToSync(uint64_t sharedPreferencesVersion, CompletionHandler<void(bool success)>&& completionHandler)
{
    ASSERT(!m_sharedPreferencesForWebProcessCompletionHandler);
    ASSERT(!m_awaitedSharedPreferencesVersion);
    if (m_sharedPreferencesVersionInNetworkProcess >= sharedPreferencesVersion
#if ENABLE(GPU_PROCESS)
        || m_sharedPreferencesVersionInGPUProcess >= m_awaitedSharedPreferencesVersion
#endif
        )
        return completionHandler(true);
    m_awaitedSharedPreferencesVersion = sharedPreferencesVersion;
    m_sharedPreferencesForWebProcessCompletionHandler = WTF::move(completionHandler);
}

PAL::SessionID WebProcessProxy::sessionID() const
{
    ASSERT(m_websiteDataStore);
    return m_websiteDataStore->sessionID();
}

void WebProcessProxy::createSpeechRecognitionServer(SpeechRecognitionServerIdentifier identifier)
{
    RefPtr<WebPageProxy> targetPage;
    for (Ref page : pages()) {
        if (page->hasWebPageInProcess(*this, identifier)) {
            targetPage = WTF::move(page);
            break;
        }
    }

    if (!targetPage)
        return;

    ASSERT(!m_speechRecognitionServerMap.contains(identifier));
    MESSAGE_CHECK(!m_speechRecognitionServerMap.contains(identifier));

    auto permissionChecker = [weakPage = WeakPtr { targetPage }](auto& request, FrameInfoData&& frameInfo, SpeechRecognitionPermissionRequestCallback&& completionHandler) mutable {
        RefPtr page = weakPage.get();
        if (!page) {
            completionHandler(WebCore::SpeechRecognitionError { SpeechRecognitionErrorType::NotAllowed, "Page no longer exists"_s });
            return;
        }

        page->requestSpeechRecognitionPermission(request, WTF::move(frameInfo), WTF::move(completionHandler));
    };
    auto checkIfMockCaptureDevicesEnabled = [weakPage = WeakPtr { targetPage }]() {
        return weakPage && protect(weakPage->preferences())->mockCaptureDevicesEnabled();
    };

    m_speechRecognitionServerMap.ensure(identifier, [&]() {
#if ENABLE(MEDIA_STREAM)
        auto createRealtimeMediaSource = [weakPage = WeakPtr { targetPage }, weakThis = WeakPtr { *this }, identifier](WebCore::SpeechRecognitionConnectionClientIdentifier clientIdentifier) {
            RefPtr page = weakPage;
            RefPtr protectedThis = weakThis;
            return page && protectedThis ? page->createRealtimeMediaSourceForSpeechRecognition(*protectedThis, identifier, clientIdentifier) : CaptureSourceOrError { { "Page is invalid"_s, WebCore::MediaAccessDenialReason::InvalidAccess } };
        };
        Ref speechRecognitionServer = SpeechRecognitionServer::create(*this, identifier, WTF::move(permissionChecker), WTF::move(checkIfMockCaptureDevicesEnabled), WTF::move(createRealtimeMediaSource));
#else
        Ref speechRecognitionServer = SpeechRecognitionServer::create(*this, identifier, WTF::move(permissionChecker), WTF::move(checkIfMockCaptureDevicesEnabled));
#endif
        addMessageReceiver(Messages::SpeechRecognitionServer::messageReceiverName(), identifier, speechRecognitionServer);
        return speechRecognitionServer;
    });

}

void WebProcessProxy::destroySpeechRecognitionServer(SpeechRecognitionServerIdentifier identifier)
{
    if (RefPtr server = m_speechRecognitionServerMap.take(identifier))
        removeMessageReceiver(Messages::SpeechRecognitionServer::messageReceiverName(), identifier);
}

#if ENABLE(MEDIA_STREAM)

SpeechRecognitionRemoteRealtimeMediaSourceManager& WebProcessProxy::ensureSpeechRecognitionRemoteRealtimeMediaSourceManager()
{
    if (!m_speechRecognitionRemoteRealtimeMediaSourceManager) {
        lazyInitialize(m_speechRecognitionRemoteRealtimeMediaSourceManager, makeUniqueWithoutRefCountedCheck<SpeechRecognitionRemoteRealtimeMediaSourceManager>(*this));
        addMessageReceiver(Messages::SpeechRecognitionRemoteRealtimeMediaSourceManager::messageReceiverName(), *protect(speechRecognitionRemoteRealtimeMediaSourceManager()));
    }

    return *m_speechRecognitionRemoteRealtimeMediaSourceManager;
}

void WebProcessProxy::muteCaptureInPagesExcept(WebCore::PageIdentifier pageID)
{
#if PLATFORM(COCOA)
    for (Ref page : globalPages()) {
        if (page->webPageIDInMainFrameProcess() != pageID)
            page->setMediaStreamCaptureMuted(true);
    }
#else
    UNUSED_PARAM(pageID);
#endif
}

void WebProcessProxy::muteCaptureInPagesExcept(const WebProcessProxy& process, WebCore::PageIdentifier pageIDInProcess)
{
#if PLATFORM(COCOA)
    for (Ref page : globalPages()) {
        if (!page->hasWebPageInProcess(process, pageIDInProcess))
            page->setMediaStreamCaptureMuted(true);
    }
#else
    UNUSED_PARAM(process);
    UNUSED_PARAM(pageIDInProcess);
#endif
}

#endif

void WebProcessProxy::pageMutedStateChanged(WebCore::PageIdentifier identifier, WebCore::MediaProducerMutedStateFlags flags)
{
    bool mutedForCapture = flags.containsAny(MediaProducer::AudioAndVideoCaptureIsMuted);
    if (!mutedForCapture)
        return;

    if (RefPtr speechRecognitionServer = m_speechRecognitionServerMap.get(identifier))
        speechRecognitionServer->mute();
}

void WebProcessProxy::pageIsBecomingInvisible(WebCore::PageIdentifier identifier)
{
#if ENABLE(MEDIA_STREAM)
    if (!RealtimeMediaSourceCenter::shouldInterruptAudioOnPageVisibilityChange())
        return;
#endif

    if (RefPtr speechRecognitionServer = m_speechRecognitionServerMap.get(identifier))
        speechRecognitionServer->mute();
}

#if PLATFORM(WATCHOS)

void WebProcessProxy::startBackgroundActivityForFullscreenInput()
{
    if (m_backgroundActivityForFullscreenFormControls)
        return;

    m_backgroundActivityForFullscreenFormControls = protect(throttler())->backgroundActivity("Fullscreen input"_s);
    WEBPROCESSPROXY_RELEASE_LOG(ProcessSuspension, "startBackgroundActivityForFullscreenInput: UIProcess is taking a background assertion because it is presenting fullscreen UI for form controls.");
}

void WebProcessProxy::endBackgroundActivityForFullscreenInput()
{
    if (!m_backgroundActivityForFullscreenFormControls)
        return;

    m_backgroundActivityForFullscreenFormControls = nullptr;
    WEBPROCESSPROXY_RELEASE_LOG(ProcessSuspension, "endBackgroundActivityForFullscreenInput: UIProcess is releasing a background assertion because it has dismissed fullscreen UI for form controls.");
}

#endif

void WebProcessProxy::establishRemoteWorkerContext(RemoteWorkerType workerType, const WebPreferencesStore& store, const Site& site, std::optional<ScriptExecutionContextIdentifier> serviceWorkerPageIdentifier, CrossOriginEmbedderPolicyValue workerCrossOriginEmbedderPolicy, CompletionHandler<void()>&& completionHandler)
{
    updateSharedPreferences(store);
    WEBPROCESSPROXY_RELEASE_LOG(Loading, "establishRemoteWorkerContext: Started (workerType=%" PUBLIC_LOG_STRING ")", workerType == RemoteWorkerType::ServiceWorker ? "service" : "shared");
    auto& remoteWorkerInformation = workerType == RemoteWorkerType::ServiceWorker ? m_serviceWorkerInformation : m_sharedWorkerInformation;
    remoteWorkerInformation->didRequestContext = true;
    sendWithAsyncReply(Messages::WebProcess::EstablishRemoteWorkerContextConnectionToNetworkProcess { workerType, processPool().defaultPageGroup().pageGroupID(), remoteWorkerInformation->remoteWorkerPageProxyID, remoteWorkerInformation->remoteWorkerPageID, store, site, serviceWorkerPageIdentifier, remoteWorkerInformation->initializationData, workerCrossOriginEmbedderPolicy }, [weakThis = WeakPtr { *this }, workerType, completionHandler = WTF::move(completionHandler)]() mutable {
#if RELEASE_LOG_DISABLED
        UNUSED_PARAM(workerType);
#endif
        if (RefPtr protectedThis = weakThis.get())
            WEBPROCESSPROXY_RELEASE_LOG_WITH_THIS(Loading, protectedThis, "establishRemoteWorkerContext: Finished (workerType=%" PUBLIC_LOG_STRING ")", workerType == RemoteWorkerType::ServiceWorker ? "service" : "shared");
        completionHandler();
    }, 0);
}

void WebProcessProxy::setRemoteWorkerUserAgent(const String& userAgent)
{
    if (m_serviceWorkerInformation && m_serviceWorkerInformation->didRequestContext)
        send(Messages::WebSWContextManagerConnection::SetUserAgent { userAgent }, 0);
    if (m_sharedWorkerInformation && m_sharedWorkerInformation->didRequestContext)
        send(Messages::WebSharedWorkerContextManagerConnection::SetUserAgent { userAgent }, 0);
}

void WebProcessProxy::updateRemoteWorkerPreferencesStore(const WebPreferencesStore& store)
{
    updateSharedPreferences(store);

    if (m_serviceWorkerInformation && m_serviceWorkerInformation->didRequestContext)
        send(Messages::WebSWContextManagerConnection::UpdatePreferencesStore { store }, 0);
    if (m_sharedWorkerInformation && m_sharedWorkerInformation->didRequestContext)
        send(Messages::WebSharedWorkerContextManagerConnection::UpdatePreferencesStore { store }, 0);
}

void WebProcessProxy::updateRemoteWorkerProcessAssertion(RemoteWorkerType workerType)
{
    auto& workerInformation = workerType == RemoteWorkerType::SharedWorker ? m_sharedWorkerInformation : m_serviceWorkerInformation;
    ASSERT(workerInformation);
    if (!workerInformation)
        return;

    WEBPROCESSPROXY_RELEASE_LOG(ProcessSuspension, "updateRemoteWorkerProcessAssertion: workerType=%" PUBLIC_LOG_STRING, workerType == RemoteWorkerType::SharedWorker ? "shared" : "service");

    bool shouldTakeForegroundActivity = std::ranges::any_of(workerInformation->clientProcesses, [&](auto& process) {
        return &process != this && !!process.m_foregroundToken;
    });
    if (shouldTakeForegroundActivity) {
        if (!ProcessThrottler::isValidForegroundActivity(workerInformation->activity.get()))
            workerInformation->activity = protect(throttler())->foregroundActivity("Worker for foreground view(s)"_s);
        return;
    }

    bool shouldTakeBackgroundActivity = std::ranges::any_of(workerInformation->clientProcesses, [&](auto& process) {
        return &process != this && !!process.m_backgroundToken;
    });
    if (shouldTakeBackgroundActivity) {
        if (!ProcessThrottler::isValidBackgroundActivity(workerInformation->activity.get()))
            workerInformation->activity = protect(throttler())->backgroundActivity("Worker for background view(s)"_s);
        return;
    }

    if (workerType == RemoteWorkerType::ServiceWorker && m_hasServiceWorkerBackgroundProcessing) {
        WEBPROCESSPROXY_RELEASE_LOG(ProcessSuspension, "Service Worker for background processing");
        if (!ProcessThrottler::isValidBackgroundActivity(workerInformation->activity.get()))
            workerInformation->activity = protect(throttler())->backgroundActivity("Service Worker for background processing"_s);
        return;
    }

    workerInformation->activity = nullptr;
}

void WebProcessProxy::registerRemoteWorkerClientProcess(RemoteWorkerType workerType, WebProcessProxy& proxy)
{
    auto& workerInformation = workerType == RemoteWorkerType::SharedWorker ? m_sharedWorkerInformation : m_serviceWorkerInformation;
    if (!workerInformation)
        return;

    WEBPROCESSPROXY_RELEASE_LOG(Worker, "registerWorkerClientProcess: workerType=%" PUBLIC_LOG_STRING ", clientProcess=%p, clientPID=%d", workerType == RemoteWorkerType::SharedWorker ? "shared" : "service", &proxy, proxy.processID());
    workerInformation->clientProcesses.add(proxy);
    updateRemoteWorkerProcessAssertion(workerType);
}

void WebProcessProxy::unregisterRemoteWorkerClientProcess(RemoteWorkerType workerType, WebProcessProxy& proxy)
{
    auto& workerInformation = workerType == RemoteWorkerType::SharedWorker ? m_sharedWorkerInformation : m_serviceWorkerInformation;
    if (!workerInformation)
        return;

    WEBPROCESSPROXY_RELEASE_LOG(Worker, "unregisterWorkerClientProcess: workerType=%" PUBLIC_LOG_STRING ", clientProcess=%p, clientPID=%d", workerType == RemoteWorkerType::SharedWorker ? "shared" : "service", &proxy, proxy.processID());
    workerInformation->clientProcesses.remove(proxy);
    updateRemoteWorkerProcessAssertion(workerType);
}

bool WebProcessProxy::hasSharedWorkerClientProcessWithPages() const
{
    if (!m_sharedWorkerInformation)
        return false;
    return std::ranges::any_of(m_sharedWorkerInformation->clientProcesses, [](auto& process) {
        return process.pageCount() || process.provisionalPageCount();
    });
}

bool WebProcessProxy::hasServiceWorkerForegroundActivityForTesting() const
{
    return m_serviceWorkerInformation && ProcessThrottler::isValidForegroundActivity(m_serviceWorkerInformation->activity.get());
}

bool WebProcessProxy::hasServiceWorkerBackgroundActivityForTesting() const
{
    return m_serviceWorkerInformation && ProcessThrottler::isValidBackgroundActivity(m_serviceWorkerInformation->activity.get());
}

void WebProcessProxy::startServiceWorkerBackgroundProcessing()
{
    if (!m_serviceWorkerInformation)
        return;

    WEBPROCESSPROXY_RELEASE_LOG(ProcessSuspension, "startServiceWorkerBackgroundProcessing");
    m_hasServiceWorkerBackgroundProcessing = true;
    updateRemoteWorkerProcessAssertion(RemoteWorkerType::ServiceWorker);
}

void WebProcessProxy::endServiceWorkerBackgroundProcessing()
{
    if (!m_serviceWorkerInformation)
        return;

    WEBPROCESSPROXY_RELEASE_LOG(ProcessSuspension, "endServiceWorkerBackgroundProcessing");
    m_hasServiceWorkerBackgroundProcessing = false;
    updateRemoteWorkerProcessAssertion(RemoteWorkerType::ServiceWorker);
}

void WebProcessProxy::disableRemoteWorkers(OptionSet<RemoteWorkerType> workerTypes)
{
    bool didDisableWorkers = false;

    if (workerTypes.contains(RemoteWorkerType::SharedWorker) && m_sharedWorkerInformation) {
        WEBPROCESSPROXY_RELEASE_LOG(Process, "disableWorkers: Disabling shared workers");
        m_sharedWorkerInformation = { };
        didDisableWorkers = true;
    }

    if (workerTypes.contains(RemoteWorkerType::ServiceWorker) && m_serviceWorkerInformation) {
        WEBPROCESSPROXY_RELEASE_LOG(Process, "disableWorkers: Disabling service workers");
        removeMessageReceiver(Messages::NotificationManagerMessageHandler::messageReceiverName(), m_serviceWorkerInformation->remoteWorkerPageID);
        m_serviceWorkerInformation = { };
        didDisableWorkers = true;
    }

    if (!didDisableWorkers)
        return;

    updateBackgroundResponsivenessTimer();

    if (!isRunningWorkers())
        protect(processPool())->removeRemoteWorkerProcess(*this);

    if (workerTypes.contains(RemoteWorkerType::SharedWorker))
        send(Messages::WebSharedWorkerContextManagerConnection::Close { }, 0);

    if (workerTypes.contains(RemoteWorkerType::ServiceWorker))
        send(Messages::WebSWContextManagerConnection::Close { }, 0);

    maybeShutDown();
}

void WebProcessProxy::enableRemoteWorkers(RemoteWorkerType workerType, const WebUserContentControllerProxy& userContentController)
{
    WEBPROCESSPROXY_RELEASE_LOG(ServiceWorker, "enableWorkers: workerType=%u", static_cast<unsigned>(workerType));
    auto& workerInformation = workerType == RemoteWorkerType::SharedWorker ? m_sharedWorkerInformation : m_serviceWorkerInformation;
    ASSERT(!workerInformation);

    workerInformation = RemoteWorkerInformation {
        WebPageProxyIdentifier::generate(),
        PageIdentifier::generate(),
        RemoteWorkerInitializationData { userContentController.parametersForProcess(*this) },
        nullptr,
        { }
    };

    protect(processPool())->addRemoteWorkerProcess(*this);

    if (workerType == RemoteWorkerType::ServiceWorker)
        addMessageReceiver(Messages::NotificationManagerMessageHandler::messageReceiverName(), m_serviceWorkerInformation->remoteWorkerPageID, ServiceWorkerNotificationHandler::singleton());

    updateBackgroundResponsivenessTimer();

    updateRemoteWorkerProcessAssertion(workerType);
}

std::optional<WebPageProxyIdentifier> WebProcessProxy::remoteWorkerPageProxyID(RemoteWorkerType workerType) const
{
    auto& workerInformation = workerType == RemoteWorkerType::SharedWorker ? m_sharedWorkerInformation : m_serviceWorkerInformation;
    if (!workerInformation)
        return std::nullopt;
    return workerInformation->remoteWorkerPageProxyID;
}

#if !USE(GLIB)
void WebProcessProxy::systemBeep()
{
    PAL::systemBeep();
}
#endif

void WebProcessProxy::getNotifications(IPC::Untrusted<URL>&& untrustedRegistrationURL, const String& tag, CompletionHandler<void(Vector<NotificationData>&&)>&& callback)
{
    auto registrationURL = WTF::move(untrustedRegistrationURL).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);

    if (RefPtr websiteDataStore = m_websiteDataStore; websiteDataStore->hasClientGetDisplayedNotifications()) {
        auto callbackHandlingTags = [tag, callback = WTF::move(callback)] (Vector<NotificationData>&& notifications) mutable {
            if (tag.isEmpty()) {
                callback(WTF::move(notifications));
                return;
            }

            Vector<NotificationData> filteredNotifications;
            for (auto& notification : borrow(notifications)) {
                if (tag == notification.tag)
                    filteredNotifications.append(notification);
            }

            callback(WTF::move(filteredNotifications));
        };
        websiteDataStore->getNotifications(registrationURL, WTF::move(callbackHandlingTags));
        return;
    }

    WebNotificationManagerProxy::serviceWorkerManagerSingleton().getNotifications(registrationURL, tag, sessionID(), WTF::move(callback));
}

void WebProcessProxy::getWebCryptoMasterKey(CompletionHandler<void(std::optional<Vector<uint8_t>>&&)>&& completionHandler)
{
    m_websiteDataStore->client().webCryptoMasterKey([completionHandler = WTF::move(completionHandler)](std::optional<Vector<uint8_t>>&& key) mutable {
        if (key)
            return completionHandler(WTF::move(key));
        return WebCore::getDefaultWebCryptoMasterKey(WTF::move(completionHandler));
    });
}

void WebProcessProxy::wrapCryptoKey(Vector<uint8_t>&& key, CompletionHandler<void(std::optional<Vector<uint8_t>>&&)>&& completionHandler)
{
    getWebCryptoMasterKey([key = WTF::move(key), completionHandler = WTF::move(completionHandler)](std::optional<Vector<uint8_t>> && masterKey) mutable {
#if PLATFORM(COCOA)
        if (!masterKey)
            return completionHandler(std::nullopt);
#endif
        Vector<uint8_t> wrappedKey;
        const Vector<uint8_t> blankMasterKey;
        if (wrapSerializedCryptoKey(masterKey.value_or(blankMasterKey), key, wrappedKey))
            return completionHandler(WTF::move(wrappedKey));
        completionHandler(std::nullopt);
    });
}

void WebProcessProxy::serializeAndWrapCryptoKey(WebCore::CryptoKeyData&& keyData, CompletionHandler<void(std::optional<Vector<uint8_t>>&&)>&& completionHandler)
{
    auto key = WebCore::CryptoKey::create(WTF::move(keyData));
    MESSAGE_CHECK_COMPLETION(key, completionHandler(std::nullopt));
    MESSAGE_CHECK_COMPLETION(key->isValid(), completionHandler(std::nullopt));
    MESSAGE_CHECK_COMPLETION(key->algorithmIdentifier() != CryptoAlgorithmIdentifier::DEPRECATED_SHA_224, completionHandler(std::nullopt));

    auto serializedKey = WebCore::SerializedScriptValue::serializeCryptoKey(*key);
    wrapCryptoKey(WTF::move(serializedKey), WTF::move(completionHandler));
}

void WebProcessProxy::unwrapCryptoKey(WrappedCryptoKey&& wrappedKey, CompletionHandler<void(std::optional<Vector<uint8_t>>&&)>&& completionHandler)
{
    getWebCryptoMasterKey([wrappedKey = WTF::move(wrappedKey), completionHandler = WTF::move(completionHandler)](std::optional<Vector<uint8_t>> && masterKey) mutable {
#if PLATFORM(COCOA)
        if (!masterKey)
            return completionHandler(std::nullopt);
#endif
        const Vector<uint8_t> blankMasterKey;
        if (auto key = WebCore::unwrapCryptoKey(masterKey.value_or(blankMasterKey), wrappedKey))
            return completionHandler(WTF::move(key));
        completionHandler(std::nullopt);
    });

}

WebProcessProxy::FirstPartyAccessResult WebProcessProxy::allowsFirstPartyAccess(const WebCore::RegistrableDomain& domain) const
{
    // A web archive's documents have whatever origins the archive claims, which the UI process cannot verify.
    if (hasCommittedWebArchive())
        return FirstPartyAccessResult::Pass;

    if (m_site)
        return domain == m_site->domain() ? FirstPartyAccessResult::Pass : FirstPartyAccessResult::HardFailure;

    switch (m_site.error()) {
    case SiteState::NotYetSpecified:
        return FirstPartyAccessResult::Pass;
    case SiteState::MultipleSites:
        // A web process under the MultipleSites categorization should not be doing things like
        // sending badge updates.
        // This is expected sometimes, like right as a new load is starting, so we can silently ignore.
        return FirstPartyAccessResult::SilentFailure;
    case SiteState::SharedProcess:
        return sharedProcessDomains().contains(domain) ? FirstPartyAccessResult::Pass : FirstPartyAccessResult::HardFailure;
    }

    RELEASE_ASSERT_NOT_REACHED();
}

// A process whose shared preferences have site isolation on can still host a page that has it off, and that
// page's main frame commits cross-site loads in place.
void WebProcessProxy::recordPageWithoutSiteIsolationIfNeeded(WebPageProxy& page)
{
    if (!m_hasHostedPageWithoutSiteIsolation && !protect(page.preferences())->siteIsolationEnabled())
        m_hasHostedPageWithoutSiteIsolation = true;
}

void WebProcessProxy::setAppBadgeFromWorker(IPC::Untrusted<WebCore::SecurityOriginData>&& untrustedOrigin, std::optional<uint64_t> badge)
{
    // A web archive can claim any origin, so it must not badge the app of one.
    if (hasCommittedWebArchive())
        return;

    EXTRACT_WITH_MESSAGE_CHECK(origin, untrustedOrigin, ProcessSpeaksForDomain { *this, ShouldCheckWithoutSiteIsolation::Yes });
    if (RefPtr dataStore = websiteDataStore())
        dataStore->workerUpdatedAppBadge(origin, badge);
}

const WeakHashSet<WebProcessProxy>* WebProcessProxy::serviceWorkerClientProcesses() const
{
    if (m_serviceWorkerInformation)
        return &m_serviceWorkerInformation.value().clientProcesses;
    return nullptr;
}

const WeakHashSet<WebProcessProxy>* WebProcessProxy::sharedWorkerClientProcesses() const
{
    if (m_sharedWorkerInformation)
        return &m_sharedWorkerInformation.value().clientProcesses;
    return nullptr;
}

void WebProcessProxy::permissionChanged(WebCore::PermissionName permissionName, const WebCore::SecurityOriginData& topOrigin)
{
    const Vector webProcessPools = WebKit::WebProcessPool::allProcessPools();

    for (auto& webProcessPool : webProcessPools) {
        for (Ref webProcessProxy : webProcessPool->processes())
            webProcessProxy->processPermissionChanged(permissionName, topOrigin);
    }
}

void WebProcessProxy::processPermissionChanged(WebCore::PermissionName permissionName, const WebCore::SecurityOriginData& topOrigin)
{
#if ENABLE(MEDIA_STREAM)
    if (permissionName == WebCore::PermissionName::Camera || permissionName == WebCore::PermissionName::Microphone) {
        for (auto& page : borrow(m_pageMap).values()) {
            if (SecurityOriginData::fromURLWithoutStrictOpaqueness(URL { page->currentURL().impl() }) == topOrigin)
                page->clearUserMediaPermissionRequestHistory(permissionName);
        }
    }
#endif
    send(Messages::WebPermissionController::permissionChanged(permissionName, topOrigin), 0);
}

Logger& WebProcessProxy::logger()
{
    if (!m_logger) {
        Ref logger = Logger::create(this);
        lazyInitialize(m_logger, logger.copyRef());
        logger->setEnabled(this, isAlwaysOnLoggingAllowed());
    }
    return *m_logger;
}

void WebProcessProxy::resetState()
{
    m_hasCommittedAnyProvisionalLoads = false;
    m_hasCommittedAnyMeaningfulProvisionalLoads = false;
}

Seconds WebProcessProxy::totalForegroundTime() const
{
    if (m_throttleStateForStatistics == ProcessThrottleState::Foreground && m_throttleStateForStatisticsTimestamp)
        return m_totalForegroundTime + (MonotonicTime::now() - m_throttleStateForStatisticsTimestamp);
    return m_totalForegroundTime;
}

Seconds WebProcessProxy::totalBackgroundTime() const
{
    if (m_throttleStateForStatistics == ProcessThrottleState::Background && m_throttleStateForStatisticsTimestamp)
        return m_totalBackgroundTime + (MonotonicTime::now() - m_throttleStateForStatisticsTimestamp);
    return m_totalBackgroundTime;
}

Seconds WebProcessProxy::totalSuspendedTime() const
{
    if (m_throttleStateForStatistics == ProcessThrottleState::Suspended && m_throttleStateForStatisticsTimestamp)
        return m_totalSuspendedTime + (MonotonicTime::now() - m_throttleStateForStatisticsTimestamp);
    return m_totalSuspendedTime;
}

void WebProcessProxy::updateRuntimeStatistics()
{
    auto newState = ProcessThrottleState::Suspended;
    auto newTimestamp = MonotonicTime { };

    // We only start a new interval for foreground/background/suspended time if the process isn't
    // prewarmed or in the process cache.
    if (!isPrewarmed() && !isInProcessCache()) {
        // ProcessThrottleState can be misleading, as it can claim the process is suspended even
        // when the process is holding an assertion that actually prevents suspension. So we only
        // transition to the suspended state if the process is actually holding no assertions
        // (when `ProcessThrottler::isSuspended()` returns true).
        newState = throttler().currentState();
        if (newState == ProcessThrottleState::Suspended && !throttler().isSuspended())
            newState = ProcessThrottleState::Background;

        newTimestamp = MonotonicTime::now();
    }

    if (m_throttleStateForStatisticsTimestamp) {
        auto delta = MonotonicTime::now() - m_throttleStateForStatisticsTimestamp;
        switch (m_throttleStateForStatistics) {
        case ProcessThrottleState::Suspended:
            m_totalSuspendedTime += delta;
            break;
        case ProcessThrottleState::Background:
            m_totalBackgroundTime += delta;
            break;
        case ProcessThrottleState::Foreground:
            m_totalForegroundTime += delta;
            break;
        }
    }

    m_throttleStateForStatistics = newState;
    m_throttleStateForStatisticsTimestamp = newTimestamp;

    if (RefPtr pool = m_processPool.get()) {
        if (pool->webProcessStateUpdatesForPageClientEnabled()) {
            for (Ref page : mainPages())
                page->processDidUpdateThrottleState();
        }
    }
}

bool WebProcessProxy::isAlwaysOnLoggingAllowed() const
{
    return std::ranges::all_of(pages(), [](auto& page) {
        return page->isAlwaysOnLoggingAllowed();
    });
}

bool WebProcessProxy::shouldRegisterServiceWorkerClients(const Site& site, PAL::SessionID sessionID) const
{
    if (m_hasRegisteredServiceWorkerClients)
        return false;

    if (!m_websiteDataStore || this->sessionID() != sessionID)
        return false;

    if (m_site && !m_site->isEmpty() && *m_site != site)
        return false;

    for (Ref page : pages()) {
        if (RefPtr webFrame = page->mainFrame()) {
            if (site.matches(webFrame->url()))
                return true;
        }
    }

    return false;
}

void WebProcessProxy::registerServiceWorkerClients(CompletionHandler<void()>&& completionHandler)
{
    sendWithAsyncReply(Messages::WebProcess::RegisterServiceWorkerClients { }, [weakThis = WeakPtr { *this }, completionHandler = WTF::move(completionHandler)](bool result) mutable {
        {
            auto* protectedThis = weakThis.get();
            if (result && protectedThis)
                protectedThis->m_hasRegisteredServiceWorkerClients = true;
        }
        completionHandler();
    });
}

#if HAVE(AUDIT_TOKEN)
HashMap<WebCore::PageIdentifier, CoreIPCAuditToken> WebProcessProxy::presentingApplicationAuditTokens() const
{
    HashMap<WebCore::PageIdentifier, CoreIPCAuditToken> presentingApplicationAuditTokens;
    for (auto& page : pages()) {
        if (page->presentingApplicationAuditToken())
            presentingApplicationAuditTokens.add(page->webPageIDInMainFrameProcess(), page->presentingApplicationAuditToken().value());
    }
    return presentingApplicationAuditTokens;
}
#endif

TextStream& operator<<(TextStream& ts, const WebProcessProxy& process)
{
    auto appendCount = [&ts](unsigned value, ASCIILiteral description) {
        if (value)
            ts << ", "_s << description << ": "_s << value;
    };
    auto appendIf = [&ts](bool value, ASCIILiteral description) {
        if (value)
            ts << ", "_s << description;
    };

    ts << "pid: "_s << process.processID();
    appendCount(process.pageCount(), "pages"_s);
    appendCount(process.visiblePageCount(), "visible-pages"_s);
    appendCount(process.provisionalPageCount(), "provisional-pages"_s);
    appendCount(process.suspendedPageCount(), "suspended-pages"_s);
    appendIf(process.isPrewarmed(), "prewarmed"_s);
    appendIf(process.isInProcessCache(), "in-process-cache"_s);
    appendIf(process.isRunningServiceWorkers(), "has-service-worker"_s);
    appendIf(process.isRunningSharedWorkers(), "has-shared-worker"_s);
    appendIf(process.memoryPressureStatus() == SystemMemoryPressureStatus::Warning, "warning-memory-pressure"_s);
    appendIf(process.memoryPressureStatus() == SystemMemoryPressureStatus::Critical, "critical-memory-pressure"_s);
    ts << ", "_s << protect(process.throttler()).get();

#if PLATFORM(COCOA)
    auto description = [](ProcessThrottleState state) -> ASCIILiteral {
        switch (state) {
        case ProcessThrottleState::Foreground: return "foreground"_s;
        case ProcessThrottleState::Background: return "background"_s;
        case ProcessThrottleState::Suspended: return "suspended"_s;
        }
        return "unknown"_s;
    };

    if (auto taskInfo = process.taskInfo()) {
        ts << ", state: "_s << description(taskInfo->state);
        ts << ", phys_footprint_mb: "_s << (taskInfo->physicalFootprint / MB) << " MB"_s;
    }
#endif

    return ts;
}

#if ENABLE(WEBXR)
const WebCore::ProcessIdentity& WebProcessProxy::processIdentity()
{
    return m_processIdentity;
}
#endif

#if ENABLE(CONTENT_EXTENSIONS)
void WebProcessProxy::requestResourceMonitorRuleLists(bool forTesting)
{
    if (RefPtr processPool = m_processPool.get()) {
        m_resourceMonitorRuleListRequestedBySomePage = true;

        if (RefPtr ruleList = processPool->cachedResourceMonitorRuleList(forTesting))
            setResourceMonitorRuleListsIfRequired(WTF::move(ruleList));
    }
}

void WebProcessProxy::setResourceMonitorRuleListsIfRequired(RefPtr<WebCompiledContentRuleList> ruleList)
{
    if (!m_resourceMonitorRuleListRequestedBySomePage || m_resourceMonitorRuleList == ruleList.get())
        return;

    m_resourceMonitorRuleList = ruleList.get();
    if (ruleList)
        send(Messages::WebProcess::SetResourceMonitorContentRuleList(ruleList->data()), 0);
}

void WebProcessProxy::setResourceMonitorRuleLists(RefPtr<WebCompiledContentRuleList> ruleList, CompletionHandler<void()>&& completionHandler)
{
    m_resourceMonitorRuleList = ruleList.get();
    sendWithAsyncReply(Messages::WebProcess::SetResourceMonitorContentRuleListAsync(ruleList->data()), WTF::move(completionHandler));
}
#endif

std::optional<SandboxExtension::Handle> WebProcessProxy::sandboxExtensionForFile(const String& fileName) const
{
    auto handle = m_fileSandboxExtensions.getOptional(fileName);
    WEBPROCESSPROXY_RELEASE_LOG(Sandbox, "sandboxExtensionForFile: %" PRIVATE_LOG_STRING ", has cached extension: %d", fileName, !!handle);
    return handle;
}

void WebProcessProxy::addSandboxExtensionForFile(const String& fileName, SandboxExtension::Handle handle)
{
    WEBPROCESSPROXY_RELEASE_LOG(Sandbox, "addSandboxExtensionForFile: %" PRIVATE_LOG_STRING, fileName);
    m_fileSandboxExtensions.add(fileName, handle);
}

void WebProcessProxy::clearSandboxExtensions()
{
    m_fileSandboxExtensions.clear();
}

void WebProcessProxy::didPostMessage(WebPageProxyIdentifier pageID, UserContentControllerIdentifier identifier, FrameInfoData&& frameInfo, ScriptMessageHandlerIdentifier handlerID, JavaScriptEvaluationResult&& message, CompletionHandler<void(std::expected<WebKit::JavaScriptEvaluationResult, String>&&)>&& completionHandler)
{
    RefPtr page = WebPageProxy::fromIdentifier(pageID);
    if (!page)
        return completionHandler(makeUnexpected(String()));
    if (!isAssociatedWithPage(pageID))
        return completionHandler(makeUnexpected(String()));
    RefPtr controller = WebUserContentControllerProxy::get(identifier);
    if (!controller)
        return completionHandler(makeUnexpected(String()));
    controller->didPostMessage(*page, WTF::move(frameInfo), handlerID, WTF::move(message), WTF::move(completionHandler));
}

void WebProcessProxy::didPostLegacySynchronousMessage(WebPageProxyIdentifier pageID, UserContentControllerIdentifier identifier, FrameInfoData&& frameInfo, ScriptMessageHandlerIdentifier handlerID, JavaScriptEvaluationResult&& message, CompletionHandler<void(std::expected<JavaScriptEvaluationResult, String>&&)>&& completionHandler)
{
    didPostMessage(pageID, identifier, WTF::move(frameInfo), handlerID, WTF::move(message), WTF::move(completionHandler));
}

#if ENABLE(WEBASSEMBLY_DEBUGGER) && ENABLE(REMOTE_INSPECTOR)

void WebProcessProxy::createWasmDebuggerTarget()
{
    ASSERT(!m_wasmDebuggerDebuggable);
    m_wasmDebuggerDebuggable = WasmDebuggerDebuggable::create(*this);
    RefPtr debuggable = m_wasmDebuggerDebuggable;
    debuggable->setInspectable(true);
    debuggable->init();
}

void WebProcessProxy::destroyWasmDebuggerTarget()
{
    if (RefPtr debuggable = m_wasmDebuggerDebuggable) [[unlikely]] {
        debuggable->detachFromProcess();
        m_wasmDebuggerDebuggable = nullptr;
    }
}

void WebProcessProxy::connectWasmDebuggerTarget(bool isAutomaticConnection, bool immediatelyPause)
{
    // Called by RWI framework when a frontend connects to this WebAssembly debug target.
    //
    // This is intentionally a no-op because the WasmDebugServer has process-lifetime semantics:
    // - Server starts when WebContent process launches (if JSC::Options::enableWasmDebugger() flag is set)
    // - Server is always "ready" to receive debug packets once started
    // - No per-connection lifecycle management needed
    //
    // This differs from WebPageDebuggable which forwards to WebPageInspectorController
    // because web page debugging has per-page state and connection lifecycle.
    UNUSED_PARAM(isAutomaticConnection);
    UNUSED_PARAM(immediatelyPause);
}

void WebProcessProxy::disconnectWasmDebuggerTarget()
{
    // Called by RWI framework when a frontend disconnects from this WebAssembly debug target.
    //
    // This is intentionally a no-op because the WasmDebugServer continues running for
    // the entire process lifetime. When the frontend disconnects, we simply stop receiving
    // debug packets - no cleanup or state changes needed in the server.
}

void WebProcessProxy::dispatchWasmDebuggerMessage(const String& message)
{
    RefPtr debuggable = m_wasmDebuggerDebuggable;
    if (!debuggable) {
        WEBPROCESSPROXY_RELEASE_LOG_ERROR(Inspector, "dispatchWasmDebuggerMessage: Cannot dispatch message - no WebAssembly debug target");
        return;
    }

    if (canSendMessage())
        send(Messages::WasmDebuggerDispatcher::DispatchMessage(message), 0);
}

void WebProcessProxy::setWasmDebuggerTargetIndicating(bool indicating)
{
    // Called by RWI framework to show/hide visual indication when debugging is active.
    //
    // This is intentionally a no-op because WebAssembly debugging has no visual indication.
    // Unlike web page debugging (which shows a blue overlay when Web Inspector is attached),
    // Wasm debugging is purely backend/protocol-level with no UI indication needed.
    UNUSED_PARAM(indicating);
}

void WebProcessProxy::wasmDebugServerReady()
{
    // WebContent sends WasmDebugServerReady in two cases:
    //   1. Fresh launch: after startRWI() succeeds in initializeWebProcess()
    //   2. Cache reuse: when SetIsInProcessCache(false) is processed and enableWasmDebugger is true
    // Guard against a stale WasmDebugServerReady IPC delivered after the process entered the cache:
    // setIsInProcessCache(true) already called destroyWasmDebuggerTarget(), so we must not recreate it.
    if (m_isInProcessCache)
        return;
    if (!m_wasmDebuggerDebuggable) [[likely]]
        createWasmDebuggerTarget();
}

void WebProcessProxy::sendWasmDebuggerResponse(const String& response)
{
    RefPtr debuggable = m_wasmDebuggerDebuggable;
    if (!debuggable) {
        WEBPROCESSPROXY_RELEASE_LOG_ERROR(Inspector, "sendWasmDebuggerResponse: Cannot send response - no WebAssembly debug target");
        return;
    }

    debuggable->sendResponseToFrontend(response);
}

void WebProcessProxy::updateWasmDebuggerTarget()
{
    if (RefPtr debuggable = m_wasmDebuggerDebuggable) [[unlikely]]
        debuggable->update();
}

#endif // ENABLE(WEBASSEMBLY_DEBUGGER) && ENABLE(REMOTE_INSPECTOR)

#if ENABLE(IPC_TESTING_API)
void WebProcessProxy::takeInvalidMessageStringForTesting(CompletionHandler<void(String&&)>&& callback)
{
    String error = protect(connection())->takeErrorString();
    if (error.isNull())
        error = emptyString();
    callback(WTF::move(error));
}
#endif

#if ENABLE(OFFSCREEN_CANVAS) && ENABLE(GPU_PROCESS)
struct OffscreenCanvasPlaceholderFrame {
    WebCore::ImageBufferTransferHandle transferHandle;
    WebCore::PlaceholderFrameIdentifier frame;
    bool originClean { false };
    bool opaque { false };
};

struct OffscreenCanvasPlaceholder {
    WTF_MAKE_STRUCT_TZONE_ALLOCATED(OffscreenCanvasPlaceholder);

    Markable<WebCore::ProcessIdentifier> owner; // Always set.
    WebCore::PlaceholderFrameIdentifier lastFrame;
    bool frameInFlightToOwner { false };
    std::optional<OffscreenCanvasPlaceholderFrame> pendingFrame { };
    // The layer displaying the placeholder, so that a committed frame can be applied to it directly.
    Markable<WebCore::PlatformLayerIdentifier> layerID { };
    Markable<WebPageProxyIdentifier> pageID { };
};

WTF_MAKE_STRUCT_TZONE_ALLOCATED_IMPL(OffscreenCanvasPlaceholder);

static void releaseTransferredImageBuffers(Vector<WebCore::ImageBufferTransferIdentifier>&& identifiers)
{
    if (identifiers.isEmpty())
        return;
    if (RefPtr gpuProcess = GPUProcessProxy::singletonIfCreated())
        gpuProcess->send(Messages::GPUProcess::ReleaseTransferredImageBuffers(WTF::move(identifiers)), 0);
}

// The placeholder's process was never told about a pending frame, so it cannot be claiming it.
static void releasePendingFrames(const Vector<UniqueRef<OffscreenCanvasPlaceholder>>& placeholders)
{
    releaseTransferredImageBuffers(WTF::compactMap(placeholders, [](auto& placeholder) -> std::optional<WebCore::ImageBufferTransferIdentifier> {
        if (!placeholder->pendingFrame)
            return std::nullopt;
        return placeholder->pendingFrame->transferHandle.identifier;
    }));
}

// Where to deliver frames committed to each placeholder. Process wide because frames can come from
// any process the canvas was transferred to.
static HashMap<WebCore::PlaceholderRenderingContextIdentifier, UniqueRef<OffscreenCanvasPlaceholder>>& offscreenCanvasPlaceholders()
{
    RELEASE_ASSERT(isMainThreadOrCheckDisabled());
    static NeverDestroyed<HashMap<WebCore::PlaceholderRenderingContextIdentifier, UniqueRef<OffscreenCanvasPlaceholder>>> placeholders;
    return placeholders;
}

static RefPtr<WebProcessProxy> liveProcessForIdentifier(WebCore::ProcessIdentifier identifier)
{
    RefPtr process = WebProcessProxy::processForIdentifier(identifier);
    if (!process || process->state() == AuxiliaryProcessProxy::State::Terminated)
        return nullptr;
    return process;
}

void WebProcessProxy::offscreenCanvasPlaceholderCreated(WebCore::PlaceholderRenderingContextIdentifier identifier)
{
    bool isNewEntry = offscreenCanvasPlaceholders().add(identifier, makeUniqueRef<OffscreenCanvasPlaceholder>(OffscreenCanvasPlaceholder { coreProcessIdentifier(), { } })).isNewEntry;
    // A fresh UUID never collides, so this process is trying to take over another's placeholder.
    MESSAGE_CHECK(isNewEntry);
}

void WebProcessProxy::offscreenCanvasPlaceholderDestroyed(WebCore::PlaceholderRenderingContextIdentifier identifier)
{
    {
        Borrow placeholders { offscreenCanvasPlaceholders() };
        auto* placeholder = placeholders->get(identifier);
        if (!placeholder)
            return;
        MESSAGE_CHECK(placeholder->owner == coreProcessIdentifier());
        if (auto& pendingFrame = placeholder->pendingFrame)
            releaseTransferredImageBuffers({ pendingFrame->transferHandle.identifier });
    }
    offscreenCanvasPlaceholders().remove(identifier);
}

void WebProcessProxy::setOffscreenCanvasPlaceholderLayer(WebCore::PlaceholderRenderingContextIdentifier identifier, WebPageProxyIdentifier pageID, std::optional<WebCore::PlatformLayerIdentifier> layerID)
{
    Borrow placeholders { offscreenCanvasPlaceholders() };
    auto* placeholder = placeholders->get(identifier);
    if (!placeholder)
        return;
    MESSAGE_CHECK(placeholder->owner == coreProcessIdentifier());
    placeholder->layerID = layerID;
    placeholder->pageID = layerID ? std::optional { pageID } : std::nullopt;
}

#if PLATFORM(COCOA)
// Optional: when there is no layer to target, the rendering update that the placeholder's process
// schedules delivers the frame instead.
static void applyFrameToOffscreenCanvasPlaceholderLayer(const OffscreenCanvasPlaceholder& placeholder, ImageBufferBackendHandle&& handle, WebCore::PlaceholderFrameIdentifier frame, bool opaque)
{
    if (!placeholder.layerID)
        return;
    RefPtr page = WebProcessProxy::webPage(*placeholder.pageID);
    if (!page)
        return;
    RefPtr drawingArea = dynamicDowncast<RemoteLayerTreeDrawingAreaProxy>(page->drawingArea());
    if (!drawingArea)
        return;
    drawingArea->setLayerContentsFromAnotherProcess(*placeholder.layerID, RemoteLayerBackingStoreProperties(WTF::move(handle), frame, opaque));
}
#endif

void WebProcessProxy::removeOffscreenCanvasPlaceholdersForProcess(WebCore::ProcessIdentifier processIdentifier)
{
    Vector<UniqueRef<OffscreenCanvasPlaceholder>> removed;
    offscreenCanvasPlaceholders().removeIf([&](auto& entry) {
        if (entry.value->owner != processIdentifier)
            return false;
        removed.append(WTF::move(entry.value));
        return true;
    });
    releasePendingFrames(removed);
}

static void sendOffscreenCanvasPlaceholderFrameToOwner(WebCore::PlaceholderRenderingContextIdentifier, WebProcessProxy& owner, OffscreenCanvasPlaceholderFrame&&);

static void offscreenCanvasPlaceholderFrameHandledByOwner(WebCore::PlaceholderRenderingContextIdentifier identifier, WebCore::ImageBufferTransferIdentifier transferIdentifier, bool handled)
{
    // Not handled means the owner exited first.
    if (!handled)
        releaseTransferredImageBuffers({ transferIdentifier });

    Borrow placeholders { offscreenCanvasPlaceholders() };
    auto* placeholder = placeholders->get(identifier);
    if (!placeholder)
        return;

    auto next = std::exchange(placeholder->pendingFrame, std::nullopt);
    RefPtr owner = handled ? liveProcessForIdentifier(*placeholder->owner) : nullptr;
    if (!next || !owner) {
        placeholder->frameInFlightToOwner = false;
        if (next)
            releaseTransferredImageBuffers({ next->transferHandle.identifier });
        return;
    }
    sendOffscreenCanvasPlaceholderFrameToOwner(identifier, *owner, WTF::move(*next));
}

static void sendOffscreenCanvasPlaceholderFrameToOwner(WebCore::PlaceholderRenderingContextIdentifier identifier, WebProcessProxy& owner, OffscreenCanvasPlaceholderFrame&& frame)
{
    auto transferIdentifier = frame.transferHandle.identifier;
    owner.sendWithAsyncReply(Messages::WebProcess::CommitOffscreenCanvasPlaceholderFrame(identifier, WTF::move(frame.transferHandle), frame.frame, frame.originClean, frame.opaque), [identifier, transferIdentifier](bool handled) {
        offscreenCanvasPlaceholderFrameHandledByOwner(identifier, transferIdentifier, handled);
    });
}

// A frame as committed by a process the canvas was transferred to.
struct CommittedOffscreenCanvasPlaceholderFrame {
    WTF_MAKE_STRUCT_TZONE_ALLOCATED(CommittedOffscreenCanvasPlaceholderFrame);

    WebCore::ImageBufferTransferHandle transferHandle;
    std::optional<ImageBufferBackendHandle> layerContentsHandle;
    bool originClean { false };
    bool opaque { false };
    CompletionHandler<void(bool placeholderMayExist)> completionHandler;
};

WTF_MAKE_STRUCT_TZONE_ALLOCATED_IMPL(CommittedOffscreenCanvasPlaceholderFrame);

static HashMap<WebCore::PlaceholderRenderingContextIdentifier, UniqueRef<CommittedOffscreenCanvasPlaceholderFrame>>& offscreenCanvasPlaceholderFramesAwaitingOwner()
{
    RELEASE_ASSERT(isMainThreadOrCheckDisabled());
    static NeverDestroyed<HashMap<WebCore::PlaceholderRenderingContextIdentifier, UniqueRef<CommittedOffscreenCanvasPlaceholderFrame>>> frames;
    return frames;
}

static void commitFrameToOffscreenCanvasPlaceholder(WebCore::PlaceholderRenderingContextIdentifier identifier, CommittedOffscreenCanvasPlaceholderFrame&& committedFrame)
{
    Borrow placeholders { offscreenCanvasPlaceholders() };
    auto* placeholder = placeholders->get(identifier);
    RefPtr destination = placeholder ? liveProcessForIdentifier(*placeholder->owner) : nullptr;
    if (!destination) {
        releaseTransferredImageBuffers({ committedFrame.transferHandle.identifier });
        return committedFrame.completionHandler(false);
    }
    committedFrame.completionHandler(true);

    auto frame = placeholder->lastFrame.increment();

    // Set the buffer to the layer immediately rather than waiting for a rendering update round trip.
#if PLATFORM(COCOA)
    if (committedFrame.layerContentsHandle)
        applyFrameToOffscreenCanvasPlaceholderLayer(*placeholder, WTF::move(*committedFrame.layerContentsHandle), frame, committedFrame.opaque);
#endif

    // Without a GPU process the buffer went with it; frames resume once one relaunches.
    RefPtr gpuProcess = GPUProcessProxy::singletonIfCreated();
    if (!gpuProcess)
        return;

    // Eagerly transfer ownership of the buffer in case the sending process crashes.
    gpuProcess->send(Messages::GPUProcess::HandOverTransferredImageBuffers({ committedFrame.transferHandle.identifier }, destination->coreProcessIdentifier()), 0);

    OffscreenCanvasPlaceholderFrame placeholderFrame { WTF::move(committedFrame.transferHandle), frame, committedFrame.originClean, committedFrame.opaque };
    if (placeholder->frameInFlightToOwner) {
        // Queue the newest frame while the in flight one is processed, releasing the pending one if it exists, since it's been superceeded.
        if (auto superseded = std::exchange(placeholder->pendingFrame, WTF::move(placeholderFrame)))
            releaseTransferredImageBuffers({ superseded->transferHandle.identifier });
        return;
    }
    placeholder->frameInFlightToOwner = true;
    sendOffscreenCanvasPlaceholderFrameToOwner(identifier, *destination, WTF::move(placeholderFrame));
}

void WebProcessProxy::commitOffscreenCanvasPlaceholderFrame(WebCore::RemotePlaceholderRenderingContextIdentifier&& identifier, WebCore::ImageBufferTransferHandle&& transferHandle, std::optional<ImageBufferBackendHandle>&& layerContentsHandle, bool originClean, bool opaque, CompletionHandler<void(bool)>&& completionHandler)
{
    auto placeholderIdentifier = identifier.object();
    CommittedOffscreenCanvasPlaceholderFrame frame { WTF::move(transferHandle), WTF::move(layerContentsHandle), originClean, opaque, WTF::move(completionHandler) };
    if (offscreenCanvasPlaceholders().contains(placeholderIdentifier))
        return commitFrameToOffscreenCanvasPlaceholder(placeholderIdentifier, WTF::move(frame));

    RefPtr owner = liveProcessForIdentifier(identifier.processIdentifier());
    if (!owner) {
        releaseTransferredImageBuffers({ frame.transferHandle.identifier });
        return frame.completionHandler(false);
    }

    // An unknown placeholder is not treated as an attack: it may have been destroyed, or its owner's
    // registration may not have arrived. Hold on to the most recent buffer while we do a round trip
    // to the source process to flush out the pending registration case.
    auto result = offscreenCanvasPlaceholderFramesAwaitingOwner().ensure(placeholderIdentifier, [&] {
        return makeUniqueRef<CommittedOffscreenCanvasPlaceholderFrame>(WTF::move(frame));
    });
    if (result.isNewEntry) {
        owner->sendWithAsyncReply(Messages::AuxiliaryProcess::MainThreadPing(), [placeholderIdentifier] {
            if (auto frame = offscreenCanvasPlaceholderFramesAwaitingOwner().take(placeholderIdentifier))
                commitFrameToOffscreenCanvasPlaceholder(placeholderIdentifier, WTF::move(*frame));
        });
    } else {
        auto superseded = std::exchange(result.iterator->value.get(), WTF::move(frame));
        releaseTransferredImageBuffers({ superseded.transferHandle.identifier });
        superseded.completionHandler(true);
    }
}
#endif

void WebProcessProxy::ensureMediaKeysStorageDirectory(WebCore::FrameIdentifier frameID)
{
    WEBPROCESSPROXY_RELEASE_LOG(Media, "ensureMediaKeysStorageDirectory: frameID = %" PRIu64, frameID.toUInt64());

    RefPtr frame = WebFrameProxy::webFrame(frameID);
    if (!frame) {
        WEBPROCESSPROXY_RELEASE_LOG_ERROR(Media, "ensureMediaKeysStorageDirectory: frame not found");
        return;
    }
    MESSAGE_CHECK(frame->process() == *this);
    RefPtr page = frame->page();
    if (!page) {
        WEBPROCESSPROXY_RELEASE_LOG_ERROR(Media, "ensureMediaKeysStorageDirectory: page not found");
        return;
    }
    if (page->sessionID().isEphemeral())
        return;

    Ref dataStore = page->websiteDataStore();
    auto mediaKeysStorageSalt = dataStore->mediaKeysStorageSalt();
    auto& resolvedDirectories = dataStore->resolvedDirectories();
    String mediaKeysStorageDirectory = resolvedDirectories.mediaKeysStorageDirectory;
    if (mediaKeysStorageDirectory.isEmpty())
        return;
    auto origin = frame->documentSecurityOriginData();

    auto originDirectoryName = WebCore::StorageUtilities::encodeSecurityOriginForFileName(mediaKeysStorageSalt, origin);
    auto originDirectory = FileSystem::pathByAppendingComponent(mediaKeysStorageDirectory, originDirectoryName);
    WebCore::StorageUtilities::writeOriginToFile(FileSystem::pathByAppendingComponent(originDirectory, "origin"_s), WebCore::ClientOrigin { origin, origin });
}

WebCore::CertificateInfo WebProcessProxy::certificateInfoForHostAndPort(const String& hostAndPort) const
{
    return m_hostAndPortToCertificateInfo.get(hostAndPort);
}

void WebProcessProxy::setCertificateInfoForHostAndPort(String&& hostAndPort, WebCore::CertificateInfo&& certificateInfo)
{
    if (hostAndPort.isNull())
        return;

    // FIXME: This has no corresponding remove call. It is bounded by the number of distinct hosts and ports loaded in this process.
    m_hostAndPortToCertificateInfo.set(WTF::move(hostAndPort), WTF::move(certificateInfo));
}

} // namespace WebKit

#undef EXTRACT_WITH_MESSAGE_CHECK
#undef MESSAGE_CHECK
#undef MESSAGE_CHECK_URL
#undef MESSAGE_CHECK_COMPLETION
#undef WEBPROCESSPROXY_RELEASE_LOG
#undef WEBPROCESSPROXY_RELEASE_LOG_ERROR

