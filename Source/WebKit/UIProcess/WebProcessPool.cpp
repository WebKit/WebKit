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
#include "WebProcessPool.h"

#include "APIArray.h"
#include "APIAutomationClient.h"
#include "APICustomProtocolManagerClient.h"
#include "APIDownloadClient.h"
#include "APIFrameInfo.h"
#include "APIHTTPCookieStore.h"
#include "APIInjectedBundleClient.h"
#include "APILegacyContextHistoryClient.h"
#include "APINavigation.h"
#include "APIPageConfiguration.h"
#include "APIProcessPoolConfiguration.h"
#include "APIString.h"
#include "APIURLRequest.h"
#include "AuxiliaryProcessMessages.h"
#include "AuxiliaryProcessProxy.h"
#include "BrowsingContextGroup.h"
#include "DownloadProxy.h"
#include "DownloadProxyMessages.h"
#include "EnhancedSecurity.h"
#include "FrameProcess.h"
#include "GPUProcessConnectionParameters.h"
#include "GamepadData.h"
#include "LegacyGlobalSettings.h"
#include "LoadedWebArchive.h"
#include "Logging.h"
#include "ModelProcessConnectionParameters.h"
#include "ModelProcessProxy.h"
#include "NetworkProcessCreationParameters.h"
#include "NetworkProcessMessages.h"
#include "NetworkProcessProxy.h"
#include "NetworkStorageSession.h"
#include "OverrideLanguages.h"
#include "PageLoadState.h"
#include "ProcessTerminationReason.h"
#include "RemotePageProxy.h"
#include "RemoteWorkerType.h"
#include "SandboxExtension.h"
#include "SessionState.h"
#include "SharedPreferencesForWebProcess.h"
#include "SuspendedPageProxy.h"
#include "TextChecker.h"
#include "UIGamepad.h"
#include "UIGamepadProvider.h"
#include "UIProcessInitialization.h"
#include "UIProcessLogInitialization.h"
#include "WKAPICast.h"
#include "WKContextPrivate.h"
#include "WebAutomationSession.h"
#include "WebBackForwardCache.h"
#include "WebBackForwardCacheEntry.h"
#include "WebBackForwardList.h"
#include "WebBackForwardListItem.h"
#include "WebCompiledContentRuleList.h"
#include "WebContextSupplement.h"
#include "WebFrameProxy.h"
#include "WebGeolocationManagerProxy.h"
#include "WebInspectorUtilities.h"
#include "WebKit2Initialize.h"
#include "WebKitServiceNames.h"
#include "WebMemorySampler.h"
#include "WebNotificationManagerProxy.h"
#include "WebPageGroup.h"
#include "WebPageProxy.h"
#include "WebPreferences.h"
#include "WebPreferencesKeys.h"
#include "WebProcessCache.h"
#include "WebProcessCreationParameters.h"
#include "WebProcessDataStoreParameters.h"
#include "WebProcessMessages.h"
#include "WebProcessPoolMessages.h"
#include "WebProcessProxy.h"
#include "WebProcessProxyMessages.h"
#include "WebUserContentControllerProxy.h"
#include "WebsiteDataStore.h"
#include "WebsiteDataStoreParameters.h"
#include <JavaScriptCore/JSCInlines.h>
#include <WebCore/GamepadProvider.h>
#include <WebCore/MockRealtimeMediaSourceCenter.h>
#include <WebCore/NotImplemented.h>
#include <WebCore/PlatformMediaSessionManager.h>
#include <WebCore/PlatformScreen.h>
#include <WebCore/ProcessIdentifier.h>
#include <WebCore/ProcessWarming.h>
#include <WebCore/QuirkTable.h>
#include <WebCore/RegistrableDomain.h>
#include <WebCore/ResourceRequest.h>
#include <WebCore/SecurityPolicy.h>
#include <WebCore/Site.h>
#include <algorithm>
#include <pal/SessionID.h>
#include <wtf/Borrow.h>
#include <wtf/CallbackAggregator.h>
#include <wtf/CryptographicallyRandomNumber.h>
#include <wtf/MainThread.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/ProcessPrivilege.h>
#include <wtf/RunLoop.h>
#include <wtf/Scope.h>
#include <wtf/URLParser.h>
#include <wtf/WallTime.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/TextStream.h>

#if ENABLE(SERVICE_CONTROLS)
#include "ServicesController.h"
#endif

#if ENABLE(GPU_PROCESS)
#include "GPUProcessCreationParameters.h"
#include "GPUProcessMessages.h"
#include "GPUProcessProxy.h"
#endif

#if ENABLE(REMOTE_INSPECTOR)
#include <JavaScriptCore/RemoteInspector.h>
#endif

#if OS(LINUX)
#include "MemoryPressureMonitor.h"
#endif

#if PLATFORM(COCOA)
#include "DefaultWebBrowserChecks.h"
#include "WebPrivacyHelpers.h"
#include <WebCore/GameControllerGamepadProvider.h>
#include <WebCore/HIDGamepadProvider.h>
#include <WebCore/MultiGamepadProvider.h>
#include <WebCore/PowerSourceNotifier.h>
#include <wtf/cocoa/Entitlements.h>
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#endif

#if ENABLE(IPC_TESTING_API)
#include "IPCTesterMessages.h"
#endif

#if ENABLE(EXTENSION_MEDIA_CAPABILITIES)
#include "ExtensionCapabilityGrant.h"
#include "ExtensionCapabilityGranter.h"
#include "MediaCapability.h"
#endif

#if ENABLE(WK_WEB_EXTENSIONS)
#include "WebExtensionMatchPattern.h"
#endif

#if ENABLE(WEB_PROCESS_SUSPENSION_DELAY)
#include <sys/sysctl.h>
#endif

#define WEBPROCESSPOOL_RELEASE_LOG(channel, fmt, ...) RELEASE_LOG(channel, "%p - WebProcessPool::" fmt, static_cast<void*>(this), ##__VA_ARGS__)
#define WEBPROCESSPOOL_RELEASE_LOG_STATIC(channel, fmt, ...) RELEASE_LOG(channel, "WebProcessPool::" fmt, ##__VA_ARGS__)
#define WEBPROCESSPOOL_RELEASE_LOG_ERROR(channel, fmt, ...) RELEASE_LOG_ERROR(channel, "%p - WebProcessPool::" fmt, static_cast<void*>(this), ##__VA_ARGS__)

namespace WebKit {
using namespace WebCore;

#if ENABLE(GPU_PROCESS)
constexpr Seconds resetGPUProcessCrashCountDelay { 30_s };
constexpr unsigned maximumGPUProcessRelaunchAttemptsBeforeKillingWebProcesses { 2 };
#endif

#if ENABLE(MODEL_PROCESS)
constexpr Seconds resetModelProcessCrashCountDelay { 30_s };
constexpr unsigned maximumModelProcessRelaunchAttemptsBeforeKillingWebProcesses { 2 };
#endif

static bool s_hasAnyProcessPoolUsedSiteIsolation;

Ref<WebProcessPool> WebProcessPool::create(API::ProcessPoolConfiguration& configuration)
{
    return adoptRef(*new WebProcessPool(configuration));
}

NODELETE static Vector<WeakRef<WebProcessPool>>& processPools()
{
    static NeverDestroyed<Vector<WeakRef<WebProcessPool>>> processPools;
    return processPools;
}

Vector<Ref<WebProcessPool>> WebProcessPool::allProcessPools()
{
    return WTF::map(processPools(), [] (auto&& v) -> Ref<WebProcessPool> {
        return v.get();
    });
}

NODELETE static HashSet<String, ASCIICaseInsensitiveHash>& globalURLSchemesWithCustomProtocolHandlers()
{
    static NeverDestroyed<HashSet<String, ASCIICaseInsensitiveHash>> set;
    return set;
}

Vector<String> WebProcessPool::urlSchemesWithCustomProtocolHandlers()
{
    return copyToVector(globalURLSchemesWithCustomProtocolHandlers());
}

#if ENABLE(WEB_PROCESS_SUSPENSION_DELAY)
static Seconds memoryPressureCheckInterval()
{
    static Seconds interval = []() {
        auto value = CFPreferencesGetAppIntegerValue(CFSTR("DebugWebProcessMemoryPressureCheckInterval"), kCFPreferencesCurrentApplication, nullptr);
        return value > 0 ? Seconds(value) : 8_min;
    }();
    return interval;
}
#endif

WebProcessPool::WebProcessPool(API::ProcessPoolConfiguration& configuration)
    : m_configuration(configuration.copy())
    , m_defaultPageGroup(WebPageGroup::create())
    , m_injectedBundleClient(makeUnique<API::InjectedBundleClient>())
    , m_automationClient(makeUnique<API::AutomationClient>())
    , m_historyClient(makeUnique<API::LegacyContextHistoryClient>())
    , m_visitedLinkStore(VisitedLinkStore::create())
#if PLATFORM(MAC)
    , m_smartListsEnabled(TextChecker::state().contains(TextCheckerState::SmartListsEnabled))
#endif
    , m_alwaysRunsAtBackgroundPriority(m_configuration->alwaysRunsAtBackgroundPriority())
    , m_shouldTakeUIBackgroundAssertion(m_configuration->shouldTakeUIBackgroundAssertion())
    , m_userObservablePageCounter([weakThis = WeakPtr { *this }](RefCounterEvent) {
        if (RefPtr protectedThis = weakThis)
            protectedThis->updateProcessSuppressionState();
    })
    , m_processSuppressionDisabledForPageCounter([weakThis = WeakPtr { *this }](RefCounterEvent) {
        if (RefPtr protectedThis = weakThis)
            protectedThis->updateProcessSuppressionState();
    })
    , m_hiddenPageThrottlingAutoIncreasesCounter([weakThis = WeakPtr { *this }](RefCounterEvent) {
        if (RefPtr protectedThis = weakThis)
            protectedThis->m_hiddenPageThrottlingTimer.startOneShot(0_s);
    })
    , m_hiddenPageThrottlingTimer(RunLoop::mainSingleton(), "WebProcessPool::HiddenPageThrottlingTimer"_s, this, &WebProcessPool::updateHiddenPageThrottlingAutoIncreaseLimit)
#if ENABLE(GPU_PROCESS)
    , m_resetGPUProcessCrashCountTimer(RunLoop::mainSingleton(), "WebProcessPool::ResetGPUProcessCrashCountTimer"_s, [this] { m_recentGPUProcessCrashCount = 0; })
#endif
#if ENABLE(GPU_PROCESS) && PLATFORM(COCOA)
    , m_printProcessState(*this, WebProcessProxy::LockdownMode::Disabled)
    , m_lockdownPrintProcessState(*this, WebProcessProxy::LockdownMode::Enabled)
#endif
#if ENABLE(MODEL_PROCESS)
    , m_resetModelProcessCrashCountTimer(RunLoop::mainSingleton(), "WebProcessPool::ResetModelProcessCrashCountTimer"_s, [this] { m_recentModelProcessCrashCount = 0; })
#endif
    , m_foregroundWebProcessCounter([weakThis = WeakPtr { *this }](RefCounterEvent) {
        if (RefPtr protectedThis = weakThis)
            protectedThis->updateProcessAssertions();
    })
    , m_backgroundWebProcessCounter([weakThis = WeakPtr { *this }](RefCounterEvent) {
        if (RefPtr protectedThis = weakThis)
            protectedThis->updateProcessAssertions();
    })
    , m_backForwardCache(makeUniqueRefWithoutRefCountedCheck<WebBackForwardCache>(*this))
    , m_webProcessCache(makeUniqueRefWithoutRefCountedCheck<WebProcessCache>(*this))
    , m_webProcessWithAudibleMediaCounter([weakThis = WeakPtr { *this }](RefCounterEvent) {
        if (RefPtr protectedThis = weakThis)
            protectedThis->updateAudibleMediaAssertions();
    })
    , m_audibleActivityTimer(RunLoop::mainSingleton(), "WebProcessPool::AudibleActivityTimer"_s, this, &WebProcessPool::clearAudibleActivity)
    , m_webProcessWithMediaStreamingCounter([weakThis = WeakPtr { *this }](RefCounterEvent) {
        if (RefPtr protectedThis = weakThis)
            protectedThis->updateMediaStreamingActivity();
    })
#if ENABLE(WEB_PROCESS_SUSPENSION_DELAY)
    , m_lastMemoryPressureStatusTime(ApproximateTime::now() - memoryPressureCheckInterval())
    , m_checkMemoryPressureStatusTimer(RunLoop::mainSingleton(), "WebProcessPool::CheckMemoryPressureStatusTimer"_s, this, &WebProcessPool::checkMemoryPressureStatus)
#endif
#if ENABLE(CONTENT_EXTENSIONS)
    , m_resourceMonitorRuleListRefreshTimer(RunLoop::mainSingleton(), "WebProcessPool::ResourceMonitorRuleListRefreshTimer"_s, this, &WebProcessPool::loadOrUpdateResourceMonitorRuleList)
#endif
#if PLATFORM(COCOA)
    , m_screenPropertiesUpdateTimer(RunLoop::mainSingleton(), "WebProcessPool::ScreenPropertiesUpdateTimer"_s, this, &WebProcessPool::screenPropertiesUpdateTimerFired)
#endif
#if ENABLE(IPC_TESTING_API)
    , m_ipcTester(IPCTester::create())
#endif
{
    UIProcess::initialize();

    static auto s_needsGlobalStaticInitialization = NeedsGlobalStaticInitialization::Yes;
    auto needsGlobalStaticInitialization = std::exchange(s_needsGlobalStaticInitialization, NeedsGlobalStaticInitialization::No);
    if (needsGlobalStaticInitialization == NeedsGlobalStaticInitialization::Yes) {
        WTF::setProcessPrivileges(allPrivileges());
        NetworkStorageSession::permitProcessToUseCookieAPI(true);
        Process::setIdentifier(WebCore::Process::generateIdentifier());
    }

    for (auto& scheme : m_configuration->alwaysRevalidatedURLSchemes())
        m_schemesToRegisterAsAlwaysRevalidated.add(scheme);

    for (const auto& urlScheme : m_configuration->cachePartitionedURLSchemes())
        m_schemesToRegisterAsCachePartitioned.add(urlScheme);

    platformInitialize(needsGlobalStaticInitialization);

#if OS(LINUX) && !OS(ANDROID)
    if (!MemoryPressureMonitor::disabled())
        MemoryPressureMonitor::singleton().start();
#endif

    addMessageReceiver(Messages::WebProcessPool::messageReceiverName(), *this);
#if ENABLE(IPC_TESTING_API)
    addMessageReceiver(Messages::IPCTester::messageReceiverName(), m_ipcTester.get());
#endif

    addSupplement<WebNotificationManagerProxy>();
    // NOTE: These sub-objects must be initialized after m_messageReceiverMap..
    addSupplement<WebGeolocationManagerProxy>();

    processPools().append(*this);

    resolvePathsForSandboxExtensions();

#if !LOG_DISABLED || !RELEASE_LOG_DISABLED
    UIProcess::initializeLoggingIfNecessary();
#endif // !LOG_DISABLED || !RELEASE_LOG_DISABLED

    RELEASE_ASSERT(RunLoop::isMain());

    updateBackForwardCacheCapacity();

#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)
    Ref storageAccessUserAgentStringQuirkController = StorageAccessUserAgentStringQuirkController::sharedSingleton();
    Ref storageAccessPromptQuirkController = StorageAccessPromptQuirkController::sharedSingleton();

    lazyInitialize(m_storageAccessUserAgentStringQuirksDataUpdateObserver, storageAccessUserAgentStringQuirkController->observeUpdates([weakThis = WeakPtr { *this }] {
        // FIXME: Filter by process's site when site isolation is enabled
        if (RefPtr protectedThis = weakThis.get())
            protectedThis->sendToAllProcesses(Messages::WebProcess::UpdateStorageAccessUserAgentStringQuirks(StorageAccessUserAgentStringQuirkController::sharedSingleton().cachedListData()));
    }));

    lazyInitialize(m_storageAccessPromptQuirksDataUpdateObserver, storageAccessPromptQuirkController->observeUpdates([weakThis = WeakPtr { *this }] {
        if (RefPtr protectedThis = weakThis.get()) {
            HashSet<WebCore::RegistrableDomain> domainSet;
            for (auto&& entry : StorageAccessPromptQuirkController::sharedSingleton().cachedListData()) {
                if (!entry.triggerPages.isEmpty()) {
                    for (auto&& page : borrow(entry.triggerPages))
                        domainSet.add(RegistrableDomain::uncheckedCreateFromRegistrableDomainString(page.string()));
                    continue;
                }
                for (auto&& domain : borrow(entry.quirkDomains).keys())
                    domainSet.add(domain);
            }
            protectedThis->sendToAllProcesses(Messages::WebProcess::UpdateDomainsWithStorageAccessQuirks(domainSet));
        }
    }));
    storageAccessPromptQuirkController->initializeIfNeeded();
    storageAccessUserAgentStringQuirkController->initializeIfNeeded();
#endif // ENABLE(ADVANCED_PRIVACY_PROTECTIONS)
}

WebProcessPool::~WebProcessPool()
{
#if ENABLE(GPU_PROCESS)
    // Some apps keep destroying and reconstructing new WebProcessPool objects whenever
    // they create new web views (rdar://121128159). To avoid relaunching the GPUProcess
    // unnecessarily in this case, we keep the GPUProcess running for a minute after the
    // last WebProcessPool object gets destroyed.
    if (m_gpuProcess && GPUProcessProxy::singletonIfCreated() == m_gpuProcess.get())
        GPUProcessProxy::keepProcessAliveTemporarily();
#endif

    m_webProcessCache->clear();

    bool removed = processPools().removeFirst(*this);
    ASSERT_UNUSED(removed, removed);

    m_messageReceiverMap.invalidate();

    for (auto& supplement : borrow(m_supplements).values()) {
        supplement->processPoolDestroyed();
        supplement->clearProcessPool();
    }

    platformInvalidateContext();

#if ENABLE(GAMEPAD)
    if (!m_processesUsingGamepads.computeIsEmpty())
        UIGamepadProvider::singleton().processPoolStoppedUsingGamepads(*this);
#endif

    // Only remaining processes should be pre-warmed ones as other keep the process pool alive.
    while (!m_processes.isEmpty()) {
        // FIXME: `process` gets destroyed manually during the call to `shutDown`, so we can't statically verify lifetime safety here. This needs a new design.
        SUPPRESS_UNBORROWED_LOCAL auto& process = m_processes.first();

        ASSERT(process->isPrewarmed());
        // We need to be the only one holding a reference to the pre-warmed process so that it gets destroyed.
        // WebProcessProxies currently always expect to have a WebProcessPool.
        ASSERT(process->hasOneRef());

        process->shutDown();
    }
}

void WebProcessPool::initializeClient(const WKContextClientBase* client)
{
    m_client.initialize(client);
}

void WebProcessPool::setInjectedBundleClient(std::unique_ptr<API::InjectedBundleClient>&& client)
{
    if (!client)
        m_injectedBundleClient = makeUnique<API::InjectedBundleClient>();
    else
        m_injectedBundleClient = WTF::move(client);
}

void WebProcessPool::setHistoryClient(std::unique_ptr<API::LegacyContextHistoryClient>&& historyClient)
{
    if (!historyClient)
        m_historyClient = makeUnique<API::LegacyContextHistoryClient>();
    else
        m_historyClient = WTF::move(historyClient);
}

void WebProcessPool::setLegacyDownloadClient(RefPtr<API::DownloadClient>&& client)
{
    m_legacyDownloadClient = WTF::move(client);
}

void WebProcessPool::setAutomationClient(std::unique_ptr<API::AutomationClient>&& automationClient)
{
    if (!automationClient)
        m_automationClient = makeUnique<API::AutomationClient>();
    else
        m_automationClient = WTF::move(automationClient);
}

void WebProcessPool::setOverrideLanguages(Vector<String>&& languages)
{
    LOG_WITH_STREAM(Language, stream << "WebProcessPool is setting OverrideLanguages: " << languages);
    WebKit::setOverrideLanguages(WTF::move(languages));

    sendToAllProcesses(Messages::WebProcess::UserPreferredLanguagesChanged(overrideLanguages()));

#if ENABLE(GPU_PROCESS)
    if (RefPtr gpuProcess = GPUProcessProxy::singletonIfCreated())
        gpuProcess->send(Messages::GPUProcess::UserPreferredLanguagesChanged(overrideLanguages()), 0);
#endif
#if USE(SOUP)
    for (Ref networkProcess : NetworkProcessProxy::allNetworkProcesses())
        networkProcess->send(Messages::NetworkProcess::UserPreferredLanguagesChanged(overrideLanguages()), 0);
#endif
}

void WebProcessPool::fullKeyboardAccessModeChanged(bool fullKeyboardAccessEnabled)
{
    sendToAllProcesses(Messages::WebProcess::FullKeyboardAccessModeChanged(fullKeyboardAccessEnabled));
}

#if OS(LINUX) && !OS(ANDROID)
void WebProcessPool::sendMemoryPressureEvent(bool isCritical)
{
    sendToAllProcesses(Messages::AuxiliaryProcess::DidReceiveMemoryPressureEvent(isCritical));
    for (Ref networkProcess : NetworkProcessProxy::allNetworkProcesses())
        networkProcess->send(Messages::AuxiliaryProcess::DidReceiveMemoryPressureEvent(isCritical), 0);
}
#endif

void WebProcessPool::textCheckerStateChanged()
{
    sendToAllProcesses(Messages::WebProcess::SetTextCheckerState(TextChecker::state()));
}

void WebProcessPool::notifyProcessPoolsTextCheckerStateChanged()
{
    for (auto& processPool : allProcessPools())
        processPool->textCheckerStateChanged();
}

void WebProcessPool::setApplicationIsActive(bool isActive)
{
    m_webProcessCache->setApplicationIsActive(isActive);
}

NODELETE static bool shouldReportNetworkOrGPUProcessCrash(ProcessTerminationReason reason)
{
    switch (reason) {
    case ProcessTerminationReason::ExceededMemoryLimit:
    case ProcessTerminationReason::ExceededCPULimit:
    case ProcessTerminationReason::Unresponsive:
    case ProcessTerminationReason::Crash:
        return true;
    case ProcessTerminationReason::RequestedByClient:
    case ProcessTerminationReason::IdleExit:
    case ProcessTerminationReason::ExceededProcessCountLimit:
    case ProcessTerminationReason::NavigationSwap:
    case ProcessTerminationReason::RequestedByNetworkProcess:
    case ProcessTerminationReason::RequestedByGPUProcess:
    case ProcessTerminationReason::RequestedByModelProcess:
        return false;
    case ProcessTerminationReason::GPUProcessCrashedTooManyTimes:
    case ProcessTerminationReason::ModelProcessCrashedTooManyTimes:
    case ProcessTerminationReason::NonMainFrameWebContentProcessCrash:
    case ProcessTerminationReason::InvalidMessageToUIProcess:
        ASSERT_NOT_REACHED();
        return false;
    }

    return false;
}

void WebProcessPool::networkProcessDidTerminate(NetworkProcessProxy& networkProcessProxy, ProcessTerminationReason reason)
{
    for (auto& process : m_processes)
        process->resetHasRegisteredServiceWorkerClients();

    if (shouldReportNetworkOrGPUProcessCrash(reason))
        m_client.networkProcessDidCrash(this, networkProcessProxy.lastProcessID(), reason);

    if (RefPtr automationSession = m_automationSession)
        automationSession->terminate();

    terminateServiceWorkers();
}

void WebProcessPool::serviceWorkerProcessCrashed(ProcessID processIdentifier, ProcessTerminationReason reason)
{
    if (reason == ProcessTerminationReason::IdleExit)
        return;
    m_client.serviceWorkerProcessDidCrash(this, processIdentifier, reason);
}

#if ENABLE(GPU_PROCESS)
GPUProcessProxy& WebProcessPool::ensureGPUProcess() LIFETIME_BOUND
{
    if (!m_gpuProcess) {
        Ref gpuProcess = GPUProcessProxy::getOrCreate();
        m_gpuProcess = gpuProcess.copyRef();
        for (Ref process : borrow(m_processes))
            gpuProcess->updatePreferences(process);
        gpuProcess->updateScreenPropertiesIfNeeded(*this);
    }
    return *m_gpuProcess;
}

void WebProcessPool::gpuProcessDidFinishLaunching(ProcessID)
{
    auto processes = m_processes;
    for (Ref process : processes)
        process->gpuProcessDidFinishLaunching();
}

void WebProcessPool::gpuProcessExited(ProcessID identifier, ProcessTerminationReason reason)
{
    WEBPROCESSPOOL_RELEASE_LOG(Process, "gpuProcessDidExit: PID=%d, reason=%" PUBLIC_LOG_STRING, identifier, processTerminationReasonToString(reason));
    m_gpuProcess = nullptr;

    if (shouldReportNetworkOrGPUProcessCrash(reason))
        m_client.gpuProcessDidCrash(this, identifier, reason);

    Vector<Ref<WebProcessProxy>> processes = m_processes;
    for (Ref process : processes)
        process->gpuProcessExited(reason);

    if (reason == ProcessTerminationReason::Crash || reason == ProcessTerminationReason::Unresponsive) {
        if (++m_recentGPUProcessCrashCount > maximumGPUProcessRelaunchAttemptsBeforeKillingWebProcesses) {
            WEBPROCESSPOOL_RELEASE_LOG_ERROR(Process, "gpuProcessDidExit: GPU Process has crashed more than %u times in the last %g seconds, terminating all WebProcesses", maximumGPUProcessRelaunchAttemptsBeforeKillingWebProcesses, resetGPUProcessCrashCountDelay.seconds());
            m_resetGPUProcessCrashCountTimer.stop();
            m_recentGPUProcessCrashCount = 0;
            terminateAllWebContentProcesses(ProcessTerminationReason::GPUProcessCrashedTooManyTimes);
        } else if (!m_resetGPUProcessCrashCountTimer.isActive())
            m_resetGPUProcessCrashCountTimer.startOneShot(resetGPUProcessCrashCountDelay);
    }
}

void WebProcessPool::createGPUProcessConnection(WebProcessProxy& webProcessProxy, IPC::Connection::Handle&& connectionIdentifier, WebKit::GPUProcessConnectionParameters&& parameters)
{
#if PLATFORM(COCOA)
    parameters.applicationBundleIdentifier = applicationBundleIdentifier();
#endif
    protect(ensureGPUProcess())->createGPUProcessConnection(webProcessProxy, WTF::move(connectionIdentifier), WTF::move(parameters));
}
#endif // ENABLE(GPU_PROCESS)

#if ENABLE(MODEL_PROCESS)
ModelProcessProxy& WebProcessPool::ensureModelProcess() LIFETIME_BOUND
{
    if (!m_modelProcess)
        m_modelProcess = ModelProcessProxy::getOrCreate();
    return *m_modelProcess;
}

void WebProcessPool::modelProcessDidFinishLaunching(ProcessID)
{
    auto processes = m_processes;
    for (Ref process : processes)
        process->modelProcessDidFinishLaunching();
}

void WebProcessPool::modelProcessExited(ProcessID identifier, ProcessTerminationReason reason)
{
    WEBPROCESSPOOL_RELEASE_LOG(Process, "modelProcessDidExit: PID=%d, reason=%" PUBLIC_LOG_STRING, identifier, processTerminationReasonToString(reason));
    m_modelProcess = nullptr;

    // TODO: notify m_client.modelProcessDidCrash for C API if needed here

    Vector<Ref<WebProcessProxy>> processes = m_processes;
    for (Ref process : processes)
        process->modelProcessExited(reason);

    if (reason == ProcessTerminationReason::Crash || reason == ProcessTerminationReason::Unresponsive) {
        if (++m_recentModelProcessCrashCount > maximumModelProcessRelaunchAttemptsBeforeKillingWebProcesses) {
            WEBPROCESSPOOL_RELEASE_LOG_ERROR(Process, "modelProcessDidExit: Model Process has crashed more than %u times in the last %g seconds, terminating related WebProcesses", maximumModelProcessRelaunchAttemptsBeforeKillingWebProcesses, resetModelProcessCrashCountDelay.seconds());
            m_resetModelProcessCrashCountTimer.stop();
            m_recentModelProcessCrashCount = 0;
            terminateAllWebContentProcessesWithModelPlayers();
        } else if (!m_resetModelProcessCrashCountTimer.isActive())
            m_resetModelProcessCrashCountTimer.startOneShot(resetModelProcessCrashCountDelay);
    }
}

void WebProcessPool::createModelProcessConnection(WebProcessProxy& webProcessProxy, IPC::Connection::Handle&& connectionIdentifier, WebKit::ModelProcessConnectionParameters&& parameters)
{
#if ENABLE(IPC_TESTING_API)
    parameters.ignoreInvalidMessageForTesting = webProcessProxy.ignoreInvalidMessageForTesting();
#endif

#if HAVE(AUDIT_TOKEN)
    parameters.presentingApplicationAuditToken = configuration().presentingApplicationProcessToken();
#endif

    RELEASE_ASSERT(webProcessProxy.sharedPreferencesForWebProcessValue().modelElementEnabled);
    RELEASE_ASSERT(webProcessProxy.sharedPreferencesForWebProcessValue().modelProcessEnabled);
    protect(ensureModelProcess())->createModelProcessConnection(webProcessProxy, WTF::move(connectionIdentifier), WTF::move(parameters));
}

void WebProcessPool::startedPlayingModels(IPC::Connection& connection)
{
    RefPtr proxy = webProcessProxyFromConnection(connection);
    if (!proxy)
        return;

    ASSERT(!m_processesWithModelPlayers.contains(*proxy));
    WEBPROCESSPOOL_RELEASE_LOG(Process, "startedPlayingModels (process=%p, PID=%i)", proxy.get(), proxy->processID());
    m_processesWithModelPlayers.add(*proxy);
    updateModelProcessAssertion();
}

void WebProcessPool::stoppedPlayingModels(IPC::Connection& connection)
{
    RefPtr proxy = webProcessProxyFromConnection(connection);
    if (!proxy)
        return;

    if (m_processesWithModelPlayers.contains(*proxy)) {
        WEBPROCESSPOOL_RELEASE_LOG(Process, "stoppedPlayingModels (process=%p, PID=%i)", proxy.get(), proxy->processID());
        m_processesWithModelPlayers.remove(*proxy);
        updateModelProcessAssertion();
    }
}

bool WebProcessPool::hasForegroundWebProcessesWithModels() const
{
    for (Ref process : m_processesWithModelPlayers) {
        if (process->isForeground())
            return true;
    }
    return false;
}

bool WebProcessPool::hasBackgroundWebProcessesWithModels() const
{
    for (Ref process : m_processesWithModelPlayers) {
        if (process->isBackground())
            return true;
    }
    return false;
}

void WebProcessPool::updateModelProcessAssertion()
{
    if (RefPtr modelProcess = ModelProcessProxy::singletonIfCreated())
        modelProcess->updateProcessAssertion();
}

void WebProcessPool::terminateAllWebContentProcessesWithModelPlayers()
{
    WEBPROCESSPOOL_RELEASE_LOG_ERROR(Process, "terminateAllWebContentProcessesWithModelPlayers");
    for (auto& weakProcess : copyToVector(m_processesWithModelPlayers)) {
        if (RefPtr process = weakProcess.get()) {
            WEBPROCESSPOOL_RELEASE_LOG(Process, "terminateAllWebContentProcessesWithModelPlayers request termination of WebProcess: (process=%p, PID=%i)", process.get(), process->processID());
            process->requestTermination(ProcessTerminationReason::ModelProcessCrashedTooManyTimes);
        }
    }
}
#endif // ENABLE(MODEL_PROCESS)

bool WebProcessPool::s_useSeparateServiceWorkerProcess = false;

static EnhancedSecurity defaultEnhancedSecurity(const WebProcessPool& processPool, WebProcessProxy::LockdownMode lockdownMode, const WebPreferences& preferences)
{
    if (lockdownMode == WebProcessProxy::LockdownMode::Enabled || !processPool.shouldEnableEnhancedSecurityByDefault(preferences))
        return EnhancedSecurity::Disabled;
    return EnhancedSecurity::EnabledPolicy;
}

void WebProcessPool::establishRemoteWorkerContextConnectionToNetworkProcess(RemoteWorkerType workerType, Site&& site, std::optional<WebCore::ProcessIdentifier> requestingProcessIdentifier, std::optional<ScriptExecutionContextIdentifier> serviceWorkerPageIdentifier, PAL::SessionID sessionID, WebCore::CrossOriginEmbedderPolicyValue workerCrossOriginEmbedderPolicy, CompletionHandler<void(WebCore::ProcessIdentifier)>&& completionHandler)
{
    RefPtr websiteDataStore = WebsiteDataStore::existingDataStoreForSessionID(sessionID);
    if (!websiteDataStore)
        websiteDataStore = WebsiteDataStore::defaultDataStore();
    if (!processPools().size())
        static NeverDestroyed<Ref<WebProcessPool>> remoteWorkerProcessPool(WebProcessPool::create(API::ProcessPoolConfiguration::create().get()));

    RefPtr requestingProcess = requestingProcessIdentifier ? WebProcessProxy::processForIdentifier(*requestingProcessIdentifier) : nullptr;
    auto crossOriginMode = isCompatibleWithCrossOriginIsolation(workerCrossOriginEmbedderPolicy) ? CrossOriginMode::Isolated : CrossOriginMode::Shared;
    Ref processPool = requestingProcess ? requestingProcess->processPool() : processPools()[0].get();
    auto lockdownMode = requestingProcess ? requestingProcess->lockdownMode() : ((protect(processPool->defaultPageGroup().preferences())->forceLockdownMode() || lockdownModeEnabledBySystem()) ? WebProcessProxy::LockdownMode::Enabled : WebProcessProxy::LockdownMode::Disabled);
    auto enhancedSecurity = requestingProcess ? requestingProcess->enhancedSecurity() : defaultEnhancedSecurity(processPool, lockdownMode, protect(processPool->defaultPageGroup().preferences()));

    struct WebPreferencesStoreRef {
        RefPtr<WebPreferences> webPreferences;
        RefPtr<WebProcessPool> processPool;
        RefPtr<WebPageGroup> webPageGroup;
        const WebPreferencesStore& store;
    } preferencesStore = [&] {
        if (workerType == RemoteWorkerType::ServiceWorker && websiteDataStore->serviceWorkerOverridePreferences())
            return WebPreferencesStoreRef { websiteDataStore->serviceWorkerOverridePreferences(), nullptr, nullptr, websiteDataStore->serviceWorkerOverridePreferences()->store() };

        if (processPool->m_remoteWorkerPreferences)
            return WebPreferencesStoreRef { nullptr, processPool.copyRef(), nullptr, *processPool->m_remoteWorkerPreferences };

        Ref pageGroup = processPool->m_defaultPageGroup;
        return WebPreferencesStoreRef { nullptr, nullptr, pageGroup.copyRef(), pageGroup->preferences().store() };
    }();

    // Starting a worker merges its preferences into the shared preferences of its process, which can turn Site
    // Isolation on but never off. A process without Site Isolation can host a page's cross-site frames, which
    // would then fail the first-party checks that Site Isolation enables.
    bool workerUsesSiteIsolation = WebKit::sharedPreferencesForWebProcess(preferencesStore.store, lockdownMode == WebProcessProxy::LockdownMode::Enabled).siteIsolationEnabled;
    auto canHostWorkerWithoutTurningOnSiteIsolation = [&](const WebProcessProxy& process) {
        return !workerUsesSiteIsolation || process.sharedPreferencesForWebProcessValue().siteIsolationEnabled;
    };

    RefPtr<WebProcessProxy> remoteWorkerProcessProxy;

    auto useProcessForRemoteWorkers = [&](WebProcessProxy& process) {
        remoteWorkerProcessProxy = process;
        process.didBecomeRemoteWorkerHostForSite(site);
        bool alreadyEnabled = workerType == RemoteWorkerType::SharedWorker ? process.isRunningSharedWorkers() : process.isRunningServiceWorkers();
        if (!alreadyEnabled)
            process.enableRemoteWorkers(workerType, processPool->userContentControllerForRemoteWorkers());
        RELEASE_ASSERT(!process.isInProcessCache());
    };

    if (serviceWorkerPageIdentifier) {
        ASSERT(workerType == RemoteWorkerType::ServiceWorker);
        // This is a service worker for a service worker page so we need to make sure we use use the page's WebProcess for the service worker.
        if (RefPtr process = WebProcessProxy::processForIdentifier(serviceWorkerPageIdentifier->processIdentifier()); process && !process->isInProcessCache())
            useProcessForRemoteWorkers(*process);
    }

    // Prioritize the requesting WebProcess for running the service worker.
    if (!remoteWorkerProcessProxy && !s_useSeparateServiceWorkerProcess && requestingProcess && requestingProcess->state() != WebProcessProxy::State::Terminated) {
        if (requestingProcess->websiteDataStore() == websiteDataStore && requestingProcess->site() == site && requestingProcess->crossOriginMode() == crossOriginMode && canHostWorkerWithoutTurningOnSiteIsolation(*requestingProcess) && !requestingProcess->isInProcessCache())
            useProcessForRemoteWorkers(*requestingProcess);
    }

    if (!remoteWorkerProcessProxy && !s_useSeparateServiceWorkerProcess) {
        for (Ref process : borrow(processPool->m_processes)) {
            if (process->isPrewarmed() || process->isDummyProcessProxy() || process->isPrintProcess())
                continue;
            if (process->websiteDataStore() != websiteDataStore)
                continue;
            if (process->site() != site)
                continue;
            if (process->lockdownMode() != lockdownMode)
                continue;
            if (process->crossOriginMode() != crossOriginMode)
                continue;
            if (!canHostWorkerWithoutTurningOnSiteIsolation(process))
                continue;
            if (process->isInProcessCache())
                continue;

            useProcessForRemoteWorkers(process);

            WEBPROCESSPOOL_RELEASE_LOG_STATIC(ServiceWorker, "establishRemoteWorkerContextConnectionToNetworkProcess reusing an existing web process (process=%p, workerType=%" PUBLIC_LOG_STRING ", PID=%d)", remoteWorkerProcessProxy.get(), workerType == RemoteWorkerType::ServiceWorker ? "service" : "shared", remoteWorkerProcessProxy->processID());
            break;
        }
    }

    if (!remoteWorkerProcessProxy) {
        Ref newProcessProxy = WebProcessProxy::createForRemoteWorkers(workerType, processPool, Site { site }, *websiteDataStore, crossOriginMode, lockdownMode, enhancedSecurity);
        remoteWorkerProcessProxy = newProcessProxy.copyRef();

        WEBPROCESSPOOL_RELEASE_LOG_STATIC(ServiceWorker, "establishRemoteWorkerContextConnectionToNetworkProcess creating a new service worker process (process=%p, workerType=%" PUBLIC_LOG_STRING ", PID=%d)", remoteWorkerProcessProxy.get(), workerType == RemoteWorkerType::ServiceWorker ? "service" : "shared", remoteWorkerProcessProxy->processID());

        processPool->initializeNewWebProcess(newProcessProxy, websiteDataStore.get(), WebProcessProxy::IsPrewarmed::No, WebProcessProxy::EnableWebAssemblyDebugger::No, WebKit::jscOptionsForWebProcess(preferencesStore.store, lockdownMode == WebProcessProxy::LockdownMode::Enabled));
        processPool->m_processes.append(WTF::move(newProcessProxy));
    }

    auto aggregator = CallbackAggregator::create([completionHandler = WTF::move(completionHandler), remoteProcessIdentifier = remoteWorkerProcessProxy->coreProcessIdentifier()]() mutable {
        completionHandler(remoteProcessIdentifier);
    });
    auto workerPageProxyID = remoteWorkerProcessProxy->remoteWorkerPageProxyID(workerType);
    // The network process must have both grants before the first load of a worker. That load can start as soon as
    // the web process establishes the context, before its reply gets here.
    auto initializationAggregator = CallbackAggregator::create([remoteWorkerProcessProxy = Ref { *remoteWorkerProcessProxy }, workerType, workerPageProxyID, preferencesStore = WTF::move(preferencesStore), site = Site { site }, serviceWorkerPageIdentifier, workerCrossOriginEmbedderPolicy, processPool = WTF::move(processPool), sessionID, aggregator] {
        if (remoteWorkerProcessProxy->remoteWorkerPageProxyID(workerType) != workerPageProxyID) {
            WEBPROCESSPOOL_RELEASE_LOG_STATIC(ServiceWorker, "establishRemoteWorkerContextConnectionToNetworkProcess worker host stopped before initialization");
            return;
        }
        remoteWorkerProcessProxy->establishRemoteWorkerContext(workerType, preferencesStore.store, site, serviceWorkerPageIdentifier, workerCrossOriginEmbedderPolicy, [aggregator] { });
        // A first page created while waiting for the grants sent its preferences before the worker context existed.
        if (preferencesStore.webPageGroup && processPool->m_remoteWorkerPreferences)
            remoteWorkerProcessProxy->updateRemoteWorkerPreferencesStore(*processPool->m_remoteWorkerPreferences);
        if (!processPool->m_remoteWorkerUserAgent.isNull())
            remoteWorkerProcessProxy->setRemoteWorkerUserAgent(processPool->m_remoteWorkerUserAgent);
        for (Ref process : borrow(processPool->m_processes)) {
            if (process->shouldRegisterServiceWorkerClients(site, sessionID))
                process->registerServiceWorkerClients([aggregator] { });
        }
    });
    protect(websiteDataStore->networkProcess())->addAllowedFirstPartyForCookies(*remoteWorkerProcessProxy, site, LoadedWebArchive::No, [initializationAggregator] { });
    if (workerPageProxyID)
        protect(websiteDataStore->networkProcess())->addAllowedWebPageProxyIdentifier(*remoteWorkerProcessProxy, *workerPageProxyID, [initializationAggregator] { });
}

void WebProcessPool::addRemoteWorkerProcess(WebProcessProxy& process)
{
    ASSERT(&process.processPool() == this);
    ASSERT(process.isRunningWorkers());
    remoteWorkerProcesses().add(process);
}

void WebProcessPool::removeRemoteWorkerProcess(WebProcessProxy& process)
{
    ASSERT(!process.isRunningWorkers());
    ASSERT(m_processes.containsIf([&](auto& item) { return item.ptr() == &process; }));
    ASSERT(remoteWorkerProcesses().contains(process));
    remoteWorkerProcesses().remove(process);
}

void WebProcessPool::windowServerConnectionStateChanged()
{
    for (Ref process : borrow(m_processes))
        process->windowServerConnectionStateChanged();
}

void (*s_invalidMessageCallback)(WKStringRef messageName);

void WebProcessPool::setInvalidMessageCallback(void (*invalidMessageCallback)(WKStringRef messageName))
{
    s_invalidMessageCallback = invalidMessageCallback;
}

void WebProcessPool::didReceiveInvalidMessage(IPC::MessageName messageName)
{
    if (!s_invalidMessageCallback)
        return;

    s_invalidMessageCallback(toAPI(API::String::create(String::fromLatin1(description(messageName))).ptr()));
}

void WebProcessPool::resolvePathsForSandboxExtensions()
{
    m_resolvedPaths.injectedBundlePath = resolvePathForSandboxExtension(injectedBundlePath());

    m_resolvedPaths.additionalWebProcessSandboxExtensionPaths = WTF::map(m_configuration->additionalReadAccessAllowedPaths(), [](auto& path) {
        return resolvePathForSandboxExtension(path);
    });

    platformResolvePathsForSandboxExtensions();
}

Ref<WebProcessProxy> WebProcessPool::createNewWebProcess(WebsiteDataStore* websiteDataStore, WebProcessProxy::LockdownMode lockdownMode, EnhancedSecurity enhancedSecurity, WebProcessProxy::EnableWebAssemblyDebugger enableWebAssemblyDebugger, WebProcessProxy::IsPrewarmed isPrewarmed, ProcessCrossOriginIsolation crossOriginIsolation, JSCOptionsForWebProcess jscOptions)
{
    auto processProxy = WebProcessProxy::create(*this, websiteDataStore, lockdownMode, enhancedSecurity, isPrewarmed, crossOriginIsolation, WebProcessProxy::ShouldLaunchProcess::Yes);
    initializeNewWebProcess(processProxy, websiteDataStore, isPrewarmed, enableWebAssemblyDebugger, jscOptions);
    m_processes.append(processProxy.copyRef());

    return processProxy;
}

RefPtr<WebProcessProxy> WebProcessPool::tryTakePrewarmedProcess(WebsiteDataStore& websiteDataStore, WebProcessProxy::LockdownMode lockdownMode, EnhancedSecurity enhancedSecurity, const API::PageConfiguration& pageConfiguration, ProcessCrossOriginIsolation crossOriginIsolation)
{
#if ENABLE(WEBASSEMBLY_DEBUGGER) && ENABLE(REMOTE_INSPECTOR)
    // Cannot use prewarmed processes if WebAssembly debugger is needed because they were
    // initialized without shouldEnableWebAssemblyDebugger set, and we cannot re-initialize.
    if (protect(pageConfiguration.preferences())->webAssemblyDebuggerEnabled()) [[unlikely]]
        return nullptr;
#endif

    // A prewarmed process created its VM with the default JSC::Options (a pageless launch
    // applies the default JSCOptionsForWebProcess), and those options are frozen once the VM
    // exists. It can only serve a page whose feature-flag values all match those defaults; a
    // page that needs different values must get a process launched with them. Other shared
    // preferences are applied at runtime and so do not gate reuse here. See WebProcess::initializeWebProcess.
    if (WebKit::jscOptionsForWebProcess(pageConfiguration.preferences().store(), lockdownMode == WebProcessProxy::LockdownMode::Enabled) != JSCOptionsForWebProcess { }) {
        WEBPROCESSPOOL_RELEASE_LOG(Process, "tryTakePrewarmedProcess: Not using prewarmed process because the page requires non-default JavaScript feature flags");
        return nullptr;
    }

    RefPtr<WebProcessProxy> prewarmedProcess;

    for (Ref process : m_prewarmedProcesses) {
        if (process->lockdownMode() != lockdownMode || process->enhancedSecurity() != enhancedSecurity || process->crossOriginIsolation() != crossOriginIsolation)
            continue;

        if (process->hasWebsiteDataStore() && process->websiteDataStore() != &websiteDataStore)
            continue;

        if (process->wasTerminated()) {
            // There is sometimes a delay until we get notified that a prewarmed process has been terminated (e.g. after resuming
            // from suspension) so make sure the process is still running here before deciding to use it.
            WEBPROCESSPOOL_RELEASE_LOG_ERROR(Process, "tryTakePrewarmedProcess: Not using prewarmed process because it has been terminated (process=%p, PID=%d)", process.ptr(), process->processID());
            continue;
        }

        prewarmedProcess = process.ptr();
        break;
    }

    if (!prewarmedProcess) {
        if (configuration().isAutomaticProcessWarmingEnabled())
            WTFEmitSignpost(this, ProcessPrewarming, "Not using prewarmed process");
        return nullptr;
    }

    WTFEmitSignpost(this, ProcessPrewarming, "Using prewarmed process with pid %d", prewarmedProcess->processID());

    bool didRemove = m_prewarmedProcesses.remove(*prewarmedProcess);
    ASSERT_UNUSED(didRemove, didRemove);

    ASSERT(prewarmedProcess->isPrewarmed());
    if (!prewarmedProcess->hasWebsiteDataStore())
        prewarmedProcess->setWebsiteDataStore(websiteDataStore);
    prewarmedProcess->markIsNoLongerInPrewarmedPool();

    return prewarmedProcess;
}

#if !PLATFORM(MAC)
void WebProcessPool::registerDisplayConfigurationCallback()
{
}
#endif // !PLATFORM(MAC)

#if !PLATFORM(MAC) && !PLATFORM(IOS) && !PLATFORM(VISION)
void WebProcessPool::registerHighDynamicRangeChangeCallback()
{
}
#endif

WebProcessDataStoreParameters WebProcessPool::webProcessDataStoreParameters(WebProcessProxy& process, WebsiteDataStore& websiteDataStore)
{
    auto& resolvedDirectories = websiteDataStore.resolvedDirectories();
    String mediaCacheDirectory = resolvedDirectories.mediaCacheDirectory;
#if !ENABLE(GPU_PROCESS)
    SandboxExtension::Handle mediaCacheDirectoryExtensionHandle;
    if (!mediaCacheDirectory.isEmpty()) {
        if (auto handle = SandboxExtension::createHandleWithoutResolvingPath(mediaCacheDirectory, SandboxExtension::Type::ReadWrite))
            mediaCacheDirectoryExtensionHandle = WTF::move(*handle);
    }
#endif

    String mediaKeyStorageDirectory = resolvedDirectories.mediaKeysStorageDirectory;
    SandboxExtension::Handle mediaKeyStorageDirectoryExtensionHandle;
    if (!mediaKeyStorageDirectory.isEmpty()) {
        if (auto handle = SandboxExtension::createHandleWithoutResolvingPath(mediaKeyStorageDirectory, SandboxExtension::Type::ReadWrite))
            mediaKeyStorageDirectoryExtensionHandle = WTF::move(*handle);
    }
    auto mediaKeyStorageSalt = websiteDataStore.mediaKeysStorageSalt();

    String javaScriptConfigurationDirectory;
    if (!m_javaScriptConfigurationDirectory.isEmpty())
        javaScriptConfigurationDirectory = resolvePathForSandboxExtension(m_javaScriptConfigurationDirectory);
    else if (javaScriptConfigurationFileEnabled())
        javaScriptConfigurationDirectory = resolvedDirectories.javaScriptConfigurationDirectory;

    SandboxExtension::Handle javaScriptConfigurationDirectoryExtensionHandle;
    if (!javaScriptConfigurationDirectory.isEmpty()) {
        if (auto handle = SandboxExtension::createHandleWithoutResolvingPath(javaScriptConfigurationDirectory, SandboxExtension::Type::ReadWrite))
            javaScriptConfigurationDirectoryExtensionHandle = WTF::move(*handle);
    }


#if PLATFORM(IOS_FAMILY) && !USE(EXTENSIONKIT)
    SandboxExtension::Handle containerTemporaryDirectoryExtensionHandle;
    if (auto directory = websiteDataStore.resolvedContainerTemporaryDirectory(); !directory.isEmpty()) {
        if (m_cachedWebContentTempDirectory.isEmpty())
            m_cachedWebContentTempDirectory = resolveAndCreateReadWriteDirectoryForSandboxExtension(FileSystem::pathByAppendingComponent(directory, webContentServiceName));
        if (auto handle = SandboxExtension::createHandleWithoutResolvingPath(m_cachedWebContentTempDirectory, SandboxExtension::Type::ReadWrite))
            containerTemporaryDirectoryExtensionHandle = WTF::move(*handle);
    }
#endif // PLATFORM(IOS_FAMILY) && !USE(EXTENSIONKIT)

    return WebProcessDataStoreParameters {
        websiteDataStore.sessionID(),
        WTF::move(mediaCacheDirectory),
#if !ENABLE(GPU_PROCESS)
        WTF::move(mediaCacheDirectoryExtensionHandle),
#endif
        WTF::move(mediaKeyStorageDirectory),
        WTF::move(mediaKeyStorageDirectoryExtensionHandle),
        WTF::move(mediaKeyStorageSalt),
        WTF::move(javaScriptConfigurationDirectory),
        WTF::move(javaScriptConfigurationDirectoryExtensionHandle),
        websiteDataStore.thirdPartyCookieBlockingMode(),
        m_domainsWithUserInteraction,
        m_domainsWithCrossPageStorageAccessQuirk,
#if PLATFORM(IOS_FAMILY) && !USE(EXTENSIONKIT)
        WTF::move(containerTemporaryDirectoryExtensionHandle),
#endif
        websiteDataStore.trackingPreventionEnabled()
#if ENABLE(OPT_IN_PARTITIONED_COOKIES)
        , websiteDataStore.computeIsOptInCookiePartitioningEnabled()
#endif
    };
}

void WebProcessPool::initializeNewWebProcess(WebProcessProxy& process, WebsiteDataStore* websiteDataStore, WebProcessProxy::IsPrewarmed isPrewarmed, WebProcessProxy::EnableWebAssemblyDebugger enableWebAssemblyDebugger, JSCOptionsForWebProcess jscOptions)
{
    WebProcessCreationParameters parameters;
    parameters.auxiliaryProcessParameters = AuxiliaryProcessProxy::auxiliaryProcessParameters();

    parameters.injectedBundlePath = m_resolvedPaths.injectedBundlePath;
    if (!parameters.injectedBundlePath.isEmpty()) {
        if (auto handle = SandboxExtension::createHandleWithoutResolvingPath(parameters.injectedBundlePath, SandboxExtension::Type::ReadOnly))
            parameters.injectedBundlePathExtensionHandle = WTF::move(*handle);
    }

    parameters.additionalSandboxExtensionHandles = WTF::compactMap(m_resolvedPaths.additionalWebProcessSandboxExtensionPaths, [](auto& path) {
        return SandboxExtension::createHandleWithoutResolvingPath(path, SandboxExtension::Type::ReadOnly);
    });

#if PLATFORM(IOS_FAMILY)
    setJavaScriptConfigurationFileEnabledFromDefaults();
#endif

    parameters.cacheModel = LegacyGlobalSettings::singleton().cacheModel();
    parameters.overrideLanguages = overrideLanguages();
    LOG_WITH_STREAM(Language, stream << "WebProcessPool is initializing a new web process with overrideLanguages: " << parameters.overrideLanguages);

    parameters.urlSchemesRegisteredAsSecure = copyToVector(LegacyGlobalSettings::singleton().schemesToRegisterAsSecure());
    parameters.urlSchemesRegisteredAsBypassingContentSecurityPolicy = copyToVector(LegacyGlobalSettings::singleton().schemesToRegisterAsBypassingContentSecurityPolicy());
    parameters.urlSchemesRegisteredAsLocal = copyToVector(LegacyGlobalSettings::singleton().schemesToRegisterAsLocal());
#if ENABLE(ALL_LEGACY_REGISTERED_SPECIAL_URL_SCHEMES)
    parameters.urlSchemesRegisteredAsNoAccess = copyToVector(LegacyGlobalSettings::singleton().schemesToRegisterAsNoAccess());
#endif

    parameters.urlSchemesRegisteredAsEmptyDocument = copyToVector(m_schemesToRegisterAsEmptyDocument);
    parameters.urlSchemesForWhichDomainRelaxationIsForbidden = copyToVector(m_schemesToSetDomainRelaxationForbiddenFor);
    parameters.urlSchemesRegisteredAsDisplayIsolated = copyToVector(m_schemesToRegisterAsDisplayIsolated);
    parameters.urlSchemesRegisteredAsCORSEnabled = copyToVector(m_schemesToRegisterAsCORSEnabled);
    parameters.urlSchemesRegisteredAsAlwaysRevalidated = copyToVector(m_schemesToRegisterAsAlwaysRevalidated);
    parameters.urlSchemesRegisteredAsCachePartitioned = copyToVector(m_schemesToRegisterAsCachePartitioned);
    parameters.urlSchemesRegisteredAsCanDisplayOnlyIfCanRequest = copyToVector(m_schemesToRegisterAsCanDisplayOnlyIfCanRequest);

#if ENABLE(WK_WEB_EXTENSIONS)
    parameters.urlSchemesRegisteredAsWebExtensions = copyToVector(WebExtensionMatchPattern::extensionSchemes());
#endif

    parameters.shouldAlwaysUseComplexTextCodePath = m_alwaysUsesComplexTextCodePath;
    parameters.disableFontSubpixelAntialiasingForTesting = m_disableFontSubpixelAntialiasingForTesting;

    parameters.textCheckerState = TextChecker::state();

    parameters.fullKeyboardAccessEnabled = WebProcessProxy::fullKeyboardAccessEnabled();

    parameters.defaultRequestTimeoutInterval = API::URLRequest::defaultTimeoutInterval();

    parameters.backForwardCacheCapacity = backForwardCache().capacity();

#if ENABLE(NOTIFICATIONS)
    // FIXME: There should be a generic way for supplements to add to the intialization parameters.
    if (websiteDataStore) {
        if (websiteDataStore->configuration().overridePersistentNotificationMinimumLifetimeForTesting())
            parameters.overridePersistentNotificationMinimumLifetime = Seconds(*websiteDataStore->configuration().overridePersistentNotificationMinimumLifetimeForTesting());
        parameters.notificationPermissions = websiteDataStore->client().notificationPermissions();
    }
    if (parameters.notificationPermissions.isEmpty())
        parameters.notificationPermissions = protect(supplement<WebNotificationManagerProxy>())->notificationPermissions();
#endif

    parameters.memoryCacheDisabled = m_memoryCacheDisabled;
    parameters.hiddenPageDOMTimerThrottlingIncreaseLimit = m_hiddenPageDOMTimerThrottlingIncreaseLimit;
    parameters.attrStyleEnabled = m_configuration->attrStyleEnabled();
    parameters.shouldThrowExceptionForGlobalConstantRedeclaration = m_configuration->shouldThrowExceptionForGlobalConstantRedeclaration();
    parameters.crossOriginMode = process.crossOriginMode();
    parameters.jscOptions = jscOptions;

    // FIXME(rdar://188839922): this should be enabled for all configs, not just when Site Isolation is enabled.
    if (hasAnyProcessPoolUsedSiteIsolation())
        parameters.jscOptions.cachedAssemblerDataCapacityLimitEnabled = true;

#if ENABLE(SERVICE_CONTROLS)
    auto& serviceController = ServicesController::singleton();
    parameters.hasImageServices = serviceController.hasImageServices();
    parameters.hasSelectionServices = serviceController.hasSelectionServices();
    parameters.hasRichContentServices = serviceController.hasRichContentServices();
    serviceController.refreshExistingServices();
#endif

#if OS(LINUX)
    parameters.shouldEnableMemoryPressureReliefLogging = true;
#endif

    parameters.presentingApplicationPID = m_configuration->presentingApplicationPID();

    parameters.timeZoneOverride = m_configuration->timeZoneOverride();
    parameters.quirkTable = quirkTable();

    parameters.memoryFootprintPollIntervalForTesting = m_configuration->memoryFootprintPollIntervalForTesting();

    parameters.memoryFootprintNotificationThresholds = m_configuration->memoryFootprintNotificationThresholds();

#if ENABLE(WEBASSEMBLY_DEBUGGER) && ENABLE(REMOTE_INSPECTOR)
    parameters.shouldEnableWebAssemblyDebugger = (enableWebAssemblyDebugger == WebProcessProxy::EnableWebAssemblyDebugger::Yes);
#else
    UNUSED_PARAM(enableWebAssemblyDebugger);
#endif

    // Add any platform specific parameters
    platformInitializeWebProcess(process, parameters);

    RefPtr injectedBundleInitializationUserData = m_injectedBundleClient->getInjectedBundleInitializationUserData(*this);
    if (!injectedBundleInitializationUserData)
        injectedBundleInitializationUserData = m_injectedBundleInitializationUserData;
    parameters.initializationUserData = UserData(process.transformObjectsToHandles(injectedBundleInitializationUserData.get()));
    
    if (websiteDataStore)
        parameters.websiteDataStoreParameters = webProcessDataStoreParameters(process, *websiteDataStore);
    parameters.isPrintProcess = process.isPrintProcess();

    process.initializeWebProcess(WTF::move(parameters));

#if HAVE(MEDIA_ACCESSIBILITY_FRAMEWORK)
    setMediaAccessibilityPreferences(process);
#endif

    if (RefPtr automationSession = m_automationSession) {
        process.send(Messages::WebProcess::EnsureAutomationSessionProxy(automationSession->sessionIdentifier()), 0);
        automationSession->didEnsureAutomationSessionProxy(process);
    }

    ASSERT(m_messagesToInjectedBundlePostedToEmptyContext.isEmpty());

    if (isPrewarmed == WebProcessProxy::IsPrewarmed::Yes)
        m_prewarmedProcesses.add(process);

#if PLATFORM(IOS_FAMILY) && !PLATFORM(MACCATALYST)
    process.send(Messages::WebProcess::BacklightLevelDidChange(displayBrightness()), 0);
#endif

#if HAVE(AUDIO_COMPONENT_SERVER_REGISTRATIONS)
    process.sendAudioComponentRegistrations();
#endif

#if PLATFORM(IOS) && ENABLE(REMOVE_XPC_AND_MACH_SANDBOX_EXTENSIONS_IN_WEBCONTENT)
    if (WTF::CocoaApplication::isAppleBooks())
        registerAssetFonts(process);
#endif

    registerDisplayConfigurationCallback();
    registerHighDynamicRangeChangeCallback();
}

void WebProcessPool::prewarmProcess(WebsiteDataStore* websiteDataStore, std::optional<WebProcessProxy::LockdownMode> requestedLockdownMode)
{
#if PLATFORM(GTK) || PLATFORM(WPE)
    // Bubblewrap/flatpak can only expose the WebsiteDataStore directories at launch, so
    // a sandboxed prewarmed process is launched for the WebsiteDataStore that will use it.
    if (m_sandboxEnabled) {
        if (!websiteDataStore)
            return;

        m_prewarmedProcesses.forEach([&](auto& process) {
            if (process.websiteDataStore() != websiteDataStore)
                process.shutDown();
        });
    } else
        websiteDataStore = nullptr;
#else
    websiteDataStore = nullptr;
#endif

    auto lockdownMode = requestedLockdownMode.value_or(lockdownModeEnabledBySystem() ? WebProcessProxy::LockdownMode::Enabled : WebProcessProxy::LockdownMode::Disabled);

    // When the Lockdown Mode setting changes, we may have prewarmed processes that the requester cannot use. This
    // could happen when the setting changes or when a page's ForceLockdownMode preference is enabled. Clear unusable
    // prewarmed processes if this occurs.
    for (WeakPtr maybePrewarmedProcess : copyToVector(m_prewarmedProcesses)) {
        RefPtr prewarmedProcess = maybePrewarmedProcess;
        if (prewarmedProcess && prewarmedProcess->lockdownMode() != lockdownMode && !prewarmedProcess->isLaunching())
            prewarmedProcess->shutDown();
    }

    if (m_prewarmedProcesses.computeSize() >= prewarmedProcessCountLimit())
        return;

    if (WebProcessProxy::isNearingProcessCountLimit()) {
        WEBPROCESSPOOL_RELEASE_LOG(PerformanceLogging, "prewarmProcess: Not prewarming a WebProcess due to nearing process count limit (running WebProcesses: %u)", WebProcessProxy::runningProcessCount());
        return;
    }

    auto enhancedSecurity = defaultEnhancedSecurity(*this, lockdownMode, protect(m_defaultPageGroup->preferences()));
    if (shouldPrewarmEnhancedSecurityProcessForSharedProcess(lockdownMode, enhancedSecurity))
        enhancedSecurity = EnhancedSecurity::EnabledPolicy;

    WEBPROCESSPOOL_RELEASE_LOG(PerformanceLogging, "prewarmProcess: Prewarming a WebProcess for performance (enhancedSecurity=%d)", isEnhancedSecurityEnabledForState(enhancedSecurity));
    createNewWebProcess(websiteDataStore, lockdownMode, enhancedSecurity, WebProcessProxy::EnableWebAssemblyDebugger::No, WebProcessProxy::IsPrewarmed::Yes);
}

bool WebProcessPool::shouldPrewarmEnhancedSecurityProcessForSharedProcess(WebProcessProxy::LockdownMode lockdownMode, EnhancedSecurity enhancedSecurity)
{
    if (!m_hasUsedSharedProcessEnhancedSecurity || lockdownMode == WebProcessProxy::LockdownMode::Enabled || isEnhancedSecurityEnabledForState(enhancedSecurity))
        return false;

    bool hasStandardProcess = false;
    for (Ref process : m_prewarmedProcesses) {
        if (process->wasTerminated() || process->lockdownMode() == WebProcessProxy::LockdownMode::Enabled)
            continue;
        if (isEnhancedSecurityEnabledForState(process->enhancedSecurity()))
            return false;
        hasStandardProcess = true;
    }
    return hasStandardProcess;
}

void WebProcessPool::enableProcessTermination()
{
    WEBPROCESSPOOL_RELEASE_LOG(Process, "enableProcessTermination:");
    m_processTerminationEnabled = true;
    Vector<Ref<WebProcessProxy>> processes = m_processes;
    for (Ref process : processes) {
        if (shouldTerminate(process))
            process->terminate();
    }
}

void WebProcessPool::disableProcessTermination()
{
    if (!m_processTerminationEnabled)
        return;

    WEBPROCESSPOOL_RELEASE_LOG(Process, "disableProcessTermination:");
    m_processTerminationEnabled = false;
}

bool WebProcessPool::shouldTerminate(WebProcessProxy& process)
{
    ASSERT(m_processes.containsIf([&](auto& item) { return item.ptr() == &process; }));

    if (!m_processTerminationEnabled || m_configuration->alwaysKeepAndReuseSwappedProcesses())
        return false;

    return true;
}

void WebProcessPool::processDidFinishLaunching(WebProcessProxy& process)
{
    ASSERT(m_processes.containsIf([&](auto& item) { return item.ptr() == &process; }));

    if (!m_visitedLinksPopulated) {
        populateVisitedLinks();
        m_visitedLinksPopulated = true;
    }

    // Sometimes the memorySampler gets initialized after process initialization has happened but before the process has finished launching
    // so check if it needs to be started here
    if (m_memorySamplerEnabled) {
        SandboxExtension::Handle sampleLogSandboxHandle;        
        WallTime now = WallTime::now();
        auto sampleLogFilePath = makeString("WebProcess"_s, now.secondsSinceEpoch().secondsAs<uint64_t>(), "pid"_s, process.processID());
        if (auto handleAndFilePath = SandboxExtension::createHandleForTemporaryFile(sampleLogFilePath, SandboxExtension::Type::ReadWrite)) {
            sampleLogSandboxHandle = WTF::move(handleAndFilePath->first);
            sampleLogFilePath = WTF::move(handleAndFilePath->second);
        }
        
        process.send(Messages::WebProcess::StartMemorySampler(WTF::move(sampleLogSandboxHandle), sampleLogFilePath, m_memorySamplerInterval), 0);
    }

    if (m_configuration->fullySynchronousModeIsAllowedForTesting())
        process.connection().allowFullySynchronousModeForTesting();

    if (m_configuration->ignoreSynchronousMessagingTimeoutsForTesting())
        process.connection().ignoreTimeoutsForTesting();

#if ENABLE(EXTENSION_MEDIA_CAPABILITIES)
    for (auto& page : process.pages()) {
        if (RefPtr mediaCapability = page->mediaCapability()) {
            WEBPROCESSPOOL_RELEASE_LOG(ProcessCapabilities, "processDidFinishLaunching[envID=%" PUBLIC_LOG_STRING "]: updating media capability", mediaCapability->environmentIdentifier());
            page->updateMediaCapability();
        }
    }
#endif

    // Continue spawning prewarmed processes until we hit the prewarmed process limit.
    if (process.isPrewarmed() && m_prewarmedProcesses.computeSize() < prewarmedProcessCountLimit()) {
#if PLATFORM(COCOA)
        static Seconds prewarmedLaunchInterval = []() {
            auto value = CFPreferencesGetAppIntegerValue(CFSTR("DebugWebProcessPoolPrewarmingIntervalMillis"), kCFPreferencesCurrentApplication, nullptr);
            return value ? Seconds::fromMilliseconds(value) : 0_s;
        }();
#else
        static Seconds prewarmedLaunchInterval = 0_s;
#endif
        RefPtr websiteDataStore = process.hasWebsiteDataStore() ? process.websiteDataStore() : nullptr;
        WorkQueue::mainSingleton().dispatchAfter(prewarmedLaunchInterval, [weakThis = WeakPtr { *this }, websiteDataStore = WTF::move(websiteDataStore), lockdownMode = process.lockdownMode()] mutable {
            if (RefPtr protectedThis = weakThis.get())
                protectedThis->didReachGoodTimeToPrewarm(websiteDataStore.get(), lockdownMode);
        });
    }
}

void WebProcessPool::disconnectProcess(WebProcessProxy& process)
{
    ASSERT(m_processes.containsIf([&](auto& item) { return item.ptr() == &process; }));

    if (process.isPrewarmed()) {
        bool didRemove = m_prewarmedProcesses.remove(process);
        ASSERT_UNUSED(didRemove, didRemove);
    } else if (process.isDummyProcessProxy()) {
        auto removedProcess = m_dummyProcessProxies.take(process.sessionID());
        ASSERT_UNUSED(removedProcess, removedProcess == &process);
    }

#if ENABLE(GPU_PROCESS) && PLATFORM(COCOA)
    if (process.isPrintProcess())
        printProcessDidDisconnect(process);
#endif

    // FIXME (Multi-WebProcess): <rdar://problem/12239765> Some of the invalidation calls of the other supplements are still necessary in multi-process mode, but they should only affect data structures pertaining to the process being disconnected.
    // Clearing everything causes assertion failures, so it's less trouble to skip that for now.
    Ref protectedProcess { process };

#if ENABLE(MODEL_PROCESS) && HAVE(TASK_IDENTITY_TOKEN)
    process.unregisterMemoryAttributionIDIfNeeded();
#endif

    m_backForwardCache->removeEntriesForProcess(process);

    if (process.isRunningWorkers())
        process.disableRemoteWorkers({ RemoteWorkerType::ServiceWorker, RemoteWorkerType::SharedWorker });
    ASSERT(!remoteWorkerProcesses().contains(process));

    protect(supplement<WebGeolocationManagerProxy>())->webProcessIsGoingAway(process);

    m_processes.removeFirstMatching([&](auto& item) { return item.ptr() == &process; });

#if ENABLE(GAMEPAD)
    if (m_processesUsingGamepads.contains(process))
        processStoppedUsingGamepads(process);
#endif

#if ENABLE(MODEL_PROCESS)
    if (m_processesWithModelPlayers.contains(process)) {
        WEBPROCESSPOOL_RELEASE_LOG(Process, "disconnectProcess stop tracking WebProcess (process=%p, PID=%i) with connection to Model Process", &process, process.processID());
        m_processesWithModelPlayers.remove(process);
    }
#endif

    removeProcessFromOriginCacheSet(process);

#if ENABLE(EXTENSION_MEDIA_CAPABILITIES)
    ExtensionCapabilityGranter::invalidateGrants(moveToVector(std::exchange(process.extensionCapabilityGrants(), { }).values()));
#endif
}

Ref<WebProcessProxy> WebProcessPool::processForSite(WebsiteDataStore& websiteDataStore, WebProcessProxy::IsolatedProcessType isolatedProcessType, const std::optional<Site>& site, const std::optional<Site>& mainFrameSite, WebProcessProxy::LockdownMode lockdownMode, EnhancedSecurity enhancedSecurity, const API::PageConfiguration& pageConfiguration, ProcessCrossOriginIsolation crossOriginIsolation, const std::optional<ProcessForCOOPSwitch>& coopSwitch, WebProcessProxy* reusableProvisionalProcess, const std::optional<SecurityOriginData>& cachedCOOPProcessOrigin)
{
    // Reusable processes are never isolated.
    bool canReuseAnExistingProcess = crossOriginIsolation == ProcessCrossOriginIsolation::None;

    if (isolatedProcessType == WebProcessProxy::IsolatedProcessType::Shared) {
        ASSERT(canReuseAnExistingProcess);
        ASSERT(mainFrameSite);
        if (RefPtr process = webProcessCache().takeSharedProcess(*mainFrameSite, websiteDataStore, lockdownMode, enhancedSecurity, pageConfiguration)) {
            Ref isolatedSiteStore = websiteDataStore.isolatedSiteStore();
            ASSERT(isolatedSiteStore->isReady());
            bool containsIsolatedDomain = std::ranges::any_of(process->sharedProcessDomains(), [&](auto& domain) {
                return isolatedSiteStore->containsDomain(domain);
            });
            if (!containsIsolatedDomain) {
                ASSERT(m_processes.containsIf([&](auto& item) { return item.ptr() == process; }));
                WEBPROCESSPOOL_RELEASE_LOG(ProcessSwapping, "processForSite: Using shared WebProcess from WebProcess cache (process=%p, PID=%i)", process.get(), process->processID());
                ASSERT(!process->isInProcessCache());
                return process.releaseNonNull();
            } else
                WEBPROCESSPOOL_RELEASE_LOG(ProcessSwapping, "processForSite: discarding the shared process since it contains a domain that needs to be isolated (process=%p, PID=%i)", process.get(), process->processID());
        }
    } else if (canReuseAnExistingProcess && site && !site->isEmpty() && !coopSwitch) {
        // A browsing context group switch's process is keyed by origin, see ProcessForCOOPSwitch.
        if (RefPtr process = webProcessCache().takeProcess(*site, isolatedProcessType, mainFrameSite, websiteDataStore, lockdownMode, enhancedSecurity, pageConfiguration)) {
            WEBPROCESSPOOL_RELEASE_LOG(ProcessSwapping, "processForSite: Using WebProcess from WebProcess cache (process=%p, PID=%i)", process.get(), process->processID());
            ASSERT(m_processes.containsIf([&](auto& item) { return item.ptr() == process; }));
            return process.releaseNonNull();
        }

        // RefPtr if we have a suspended page for the given registrable domain and use its process if we do, for performance reasons.
        if (RefPtr process = SuspendedPageProxy::findReusableSuspendedPageProcess(*this, *site, websiteDataStore, lockdownMode, enhancedSecurity, pageConfiguration)) {
            WEBPROCESSPOOL_RELEASE_LOG(ProcessSwapping, "processForSite: Using WebProcess from a SuspendedPage (process=%p, PID=%i)", process.get(), process->processID());
            ASSERT(m_processes.containsIf([&](auto& item) { return item.ptr() == process; }));
            return process.releaseNonNull();
        }
    } else if (canReuseAnExistingProcess && coopSwitch && coopSwitch->origin) {
        if (RefPtr process = webProcessCache().takeCOOPProcess(*coopSwitch->origin, websiteDataStore, lockdownMode, enhancedSecurity, pageConfiguration)) {
            WEBPROCESSPOOL_RELEASE_LOG(ProcessSwapping, "processForSite: Using COOP WebProcess from WebProcess cache (process=%p, PID=%i)", process.get(), process->processID());
            ASSERT(m_processes.containsIf([&](auto& item) { return item.ptr() == process; }));
            return process.releaseNonNull();
        }
    }

    if (canReuseAnExistingProcess && cachedCOOPProcessOrigin) {
        ASSERT(!coopSwitch);
        if (RefPtr process = webProcessCache().takeCOOPProcess(*cachedCOOPProcessOrigin, websiteDataStore, lockdownMode, enhancedSecurity, pageConfiguration)) {
            WEBPROCESSPOOL_RELEASE_LOG(ProcessSwapping, "processForSite: Using COOP WebProcess from WebProcess cache before the browsing context group switch (process=%p, PID=%i)", process.get(), process->processID());
            ASSERT(m_processes.containsIf([&](auto& item) { return item.ptr() == process; }));
            process->markCOOPCacheOriginAsUnconfirmed();
            return process.releaseNonNull();
        }
    }

    auto updateWebProcessCacheEligibilityForCOOPSwap = [&](WebProcessProxy& process) {
        if (!coopSwitch)
            return;
        if (coopSwitch->origin)
            process.setCOOPCacheOrigin(*coopSwitch->origin);
        else
            process.setIneligbleForWebProcessCache();
    };

    if (RefPtr process = canReuseAnExistingProcess ? reusableProvisionalProcess : nullptr) {
        WEBPROCESSPOOL_RELEASE_LOG(ProcessSwapping, "processForSite: Continuing navigation in the provisional process since it has not committed any load (process=%p, PID=%i)", process.get(), process->processID());
        updateWebProcessCacheEligibilityForCOOPSwap(*process);
        return process.releaseNonNull();
    }

    if (RefPtr process = tryTakePrewarmedProcess(websiteDataStore, lockdownMode, enhancedSecurity, pageConfiguration, crossOriginIsolation)) {
        WEBPROCESSPOOL_RELEASE_LOG(ProcessSwapping, "processForSite: Using prewarmed process (process=%p, PID=%i)", process.get(), process->processID());
        if (site && !site->isEmpty())
            tryPrewarmWithDomainInformation(*process, site->domain());
        ASSERT(m_processes.containsIf([&](auto& item) { return item.ptr() == process; }));
        process->setIsolatedProcessType(isolatedProcessType, mainFrameSite);
        updateWebProcessCacheEligibilityForCOOPSwap(*process);
        return process.releaseNonNull();
    }

    if (canReuseAnExistingProcess && usesSingleWebProcess()) {
#if PLATFORM(COCOA)
        bool mustMatchDataStore = WebKit::WebsiteDataStore::defaultDataStoreExists() && &websiteDataStore != &WebKit::WebsiteDataStore::defaultDataStore();
#else
        bool mustMatchDataStore = false;
#endif

        for (Ref process : borrow(m_processes)) {
            if (process->isPrewarmed() || process->isDummyProcessProxy() || process->isPrintProcess())
                continue;
            if (process->isRunningServiceWorkers())
                continue;
            if (process->crossOriginMode() != CrossOriginMode::Shared)
                continue;
            if (mustMatchDataStore && process->websiteDataStore() != &websiteDataStore)
                continue;
            return process;
        }
    }
    auto enableWebAssemblyDebugger = protect(pageConfiguration.preferences())->webAssemblyDebuggerEnabled() ? WebProcessProxy::EnableWebAssemblyDebugger::Yes : WebProcessProxy::EnableWebAssemblyDebugger::No;
    Ref process = createNewWebProcess(&websiteDataStore, lockdownMode, enhancedSecurity, enableWebAssemblyDebugger, WebProcessProxy::IsPrewarmed::No, crossOriginIsolation, WebKit::jscOptionsForWebProcess(pageConfiguration.preferences().store(), lockdownMode == WebProcessProxy::LockdownMode::Enabled));
    process->setIsolatedProcessType(isolatedProcessType, mainFrameSite);
    updateWebProcessCacheEligibilityForCOOPSwap(process);
    return process;
}

#if ENABLE(GPU_PROCESS) && PLATFORM(COCOA)

WebProcessPool::PrintProcessState::PrintProcessState(WebProcessPool& processPool, WebProcessProxy::LockdownMode lockdownMode)
    : idleTimer(RunLoop::mainSingleton(), "WebProcessPool::PrintProcessIdleTimer"_s, [weakProcessPool = WeakPtr { processPool }, lockdownMode] {
        if (RefPtr processPool = weakProcessPool)
            processPool->shutDownPrintProcess(lockdownMode);
    })
    , useCounter([weakProcessPool = WeakPtr { processPool }, lockdownMode](RefCounterEvent) {
        if (RefPtr processPool = weakProcessPool)
            processPool->printProcessUseCountDidChange(lockdownMode);
    })
{
}

PrintProcessUseCounter::Token WebProcessPool::ensurePrintProcess(WebProcessProxy::LockdownMode lockdownMode)
{
    auto& state = printProcessState(lockdownMode);
    if (state.process)
        return state.useCounter.count();

    if (!state.dataStore)
        state.dataStore = WebsiteDataStore::createNonPersistent();
    Ref dataStore = *state.dataStore;

    Ref process = WebProcessProxy::create(*this, dataStore.ptr(), lockdownMode, EnhancedSecurity::EnabledPolicy, WebProcessProxy::IsPrewarmed::No);
    process->setIsPrintProcess();
    WEBPROCESSPOOL_RELEASE_LOG(Process, "ensurePrintProcess: Launching the print process (process=%p, lockdownMode=%d)", process.ptr(), lockdownMode == WebProcessProxy::LockdownMode::Enabled);
    initializeNewWebProcess(process, dataStore.ptr(), WebProcessProxy::IsPrewarmed::No, WebProcessProxy::EnableWebAssemblyDebugger::No, WebKit::jscOptionsForWebProcess(protect(m_defaultPageGroup->preferences())->store(), lockdownMode == WebProcessProxy::LockdownMode::Enabled));
    m_processes.append(process.copyRef());
    state.process = process.copyRef();

    // The print process has no pages, so nothing else keeps it from being terminated or suspended.
    state.shutdownPreventingScope = process->shutdownPreventingScope();
    state.activity = protect(process->throttler())->backgroundActivity("Print process"_s);

    process->sendWithAsyncReply(Messages::WebProcess::PrepareForPrinting(), [weakThis = WeakPtr { *this }, weakProcess = WeakPtr { process.get() }, lockdownMode](bool success) {
        RefPtr protectedThis = weakThis;
        RefPtr process = weakProcess;
        if (!protectedThis || !process)
            return;

        auto& state = protectedThis->printProcessState(lockdownMode);
        if (state.process != process)
            return;

        if (!success) {
            RELEASE_LOG_ERROR(Process, "%p - WebProcessPool::ensurePrintProcess: The print process could not prepare for printing (process=%p)", protectedThis.get(), process.get());
            // The reply is also cancelled while shutting down the process invalidates the connection, so shutting down
            // from here would reenter it.
            RunLoop::mainSingleton().dispatch([weakThis, weakProcess, lockdownMode] {
                RefPtr protectedThis = weakThis;
                if (protectedThis && protectedThis->printProcessState(lockdownMode).process == weakProcess.get())
                    protectedThis->shutDownPrintProcess(lockdownMode);
            });
            return;
        }

        state.isReady = true;
        for (auto& callback : std::exchange(state.readyCallbacks, { }))
            callback(process.get());
    });

    return state.useCounter.count();
}

void WebProcessPool::printProcessUseCountDidChange(WebProcessProxy::LockdownMode lockdownMode)
{
    auto& state = printProcessState(lockdownMode);
    if (state.useCounter.value()) {
        state.idleTimer.stop();
        if (RefPtr process = state.process; process && !state.inUseActivity)
            state.inUseActivity = protect(process->throttler())->foregroundActivity("Print process in use"_s);
        return;
    }

    state.inUseActivity = nullptr;
    if (state.process)
        state.idleTimer.startOneShot(m_printProcessIdleTimeout);
}

void WebProcessPool::whenPrintProcessReady(WebProcessProxy::LockdownMode lockdownMode, CompletionHandler<void(WebProcessProxy*)>&& callback)
{
    auto& state = printProcessState(lockdownMode);
    RefPtr process = state.process;
    if (!process || state.isReady) {
        callback(process.get());
        return;
    }
    state.readyCallbacks.append(WTF::move(callback));
}

std::optional<WebCore::ProcessIdentifier> WebProcessPool::readyPrintProcessIdentifier(WebProcessProxy::LockdownMode lockdownMode)
{
    auto& state = printProcessState(lockdownMode);
    RefPtr process = state.process;
    if (!process || !state.isReady)
        return std::nullopt;
    return process->coreProcessIdentifier();
}

void WebProcessPool::shutDownPrintProcess(WebProcessProxy::LockdownMode lockdownMode)
{
    if (RefPtr process = printProcessState(lockdownMode).process) {
        WEBPROCESSPOOL_RELEASE_LOG(Process, "shutDownPrintProcess: (process=%p, PID=%i)", process.get(), process->processID());
        process->shutDown();
    }
}

void WebProcessPool::printProcessDidDisconnect(WebProcessProxy& process)
{
    auto& state = printProcessState(process.lockdownMode());
    if (state.process != &process)
        return;

    state.idleTimer.stop();
    state.process = nullptr;
    state.dataStore = nullptr;
    state.activity = nullptr;
    state.inUseActivity = nullptr;
    state.shutdownPreventingScope = nullptr;
    state.isReady = false;
    for (auto& callback : std::exchange(state.readyCallbacks, { }))
        callback(nullptr);
}

#endif // ENABLE(GPU_PROCESS) && PLATFORM(COCOA)

Ref<WebUserContentControllerProxy> WebProcessPool::userContentControllerForRemoteWorkers()
{
    if (!m_userContentControllerForRemoteWorkers)
        m_userContentControllerForRemoteWorkers = WebUserContentControllerProxy::create();

    return *m_userContentControllerForRemoteWorkers;
}

static bool canShareProcessWithOpener(WebProcessProxy& openerProcess, const API::PageConfiguration& pageConfiguration, WebProcessProxy::LockdownMode lockdownMode, EnhancedSecurity enhancedSecurity)
{
    // A FrameProcess created for a shared process in a group that does not have one would dedicate
    // that process to a single site.
    if (openerProcess.isSharedProcess())
        return false;

    // We do not support several WebsiteDataStores sharing a single process.
    if (openerProcess.websiteDataStore() != &pageConfiguration.websiteDataStore())
        return false;

    if (!openerProcess.matchesLockdownModeAndEnhancedSecurity(lockdownMode, enhancedSecurity))
        return false;

    if (openerProcess.crossOriginMode() != pageConfiguration.crossOriginMode())
        return false;

    auto sharedPreferences = openerProcess.sharedPreferencesForWebProcessValue();
    return !updateSharedPreferencesForWebProcess(sharedPreferences, pageConfiguration.preferences().store(), lockdownMode == WebProcessProxy::LockdownMode::Enabled);
}

Ref<WebPageProxy> WebProcessPool::createWebPage(PageClient& pageClient, Ref<API::PageConfiguration>&& pageConfigurationMoveIn)
{
    Ref pageConfiguration = WTF::move(pageConfigurationMoveIn);
    if (!pageConfiguration->pageGroup())
        pageConfiguration->setPageGroup(m_defaultPageGroup.copyRef());

    if (protect(pageConfiguration->preferences())->enhancedSecurityBaselineJITEnabled())
        m_enhancedSecurityUsesBaselineJIT = true;

    RefPtr<WebProcessProxy> process;
    auto lockdownMode = pageConfiguration->lockdownModeEnabled() ? WebProcessProxy::LockdownMode::Enabled : WebProcessProxy::LockdownMode::Disabled;

    bool useEnhancedSecurityFallback = lockdownMode == WebProcessProxy::LockdownMode::Disabled && lockdownModeEnabledBySystem();
    auto enhancedSecurity = (protect(pageConfiguration->preferences())->forceEnhancedSecurity() || pageConfiguration->isEnhancedSecurityEnabled() || pageConfiguration->isEnhancedSecurityEnabledByDefault(lockdownMode == WebProcessProxy::LockdownMode::Enabled) || useEnhancedSecurityFallback) ? EnhancedSecurity::EnabledPolicy : EnhancedSecurity::Disabled;

    RefPtr relatedPage = pageConfiguration->relatedPage();
    bool siteIsolationEnabled = protect(pageConfiguration->preferences())->siteIsolationEnabled();
    if (siteIsolationEnabled)
        protect(pageConfiguration->preferences())->setMultiProcessBackForwardCacheEnabled(true);
    RefPtr preferredBrowsingContextGroup = pageConfiguration->preferredBrowsingContextGroup();
    RefPtr preferredProcess = preferredBrowsingContextGroup ? preferredBrowsingContextGroup->processForNavigationToSite(pageConfiguration->openedSite(), processCrossOriginIsolationForBrowsingContextGroup(preferredBrowsingContextGroup->crossOriginMode()), protect(pageConfiguration->websiteDataStore()), lockdownMode, enhancedSecurity) : nullptr;
    auto crossOriginMode = pageConfiguration->crossOriginMode();
    if (auto& openerInfo = pageConfiguration->openerInfo(); openerInfo && siteIsolationEnabled) {
        ASSERT(openerInfo->browsingContextGroup->canUseProcessForCrossOriginIsolation(openerInfo->process));
        process = openerInfo->process.ptr();
        pageConfiguration->setProcessInheritedFromOpener(true);
    } else if (preferredProcess)
        process = preferredProcess;
    else if (RefPtr openerProcess = pageConfiguration->preferredProcessFromOpener(); openerProcess && canShareProcessWithOpener(*openerProcess, pageConfiguration, lockdownMode, enhancedSecurity))
        process = openerProcess;
    else if (relatedPage && !relatedPage->isClosed() && relatedPage->hasSameGPUAndNetworkProcessPreferencesAs(pageConfiguration) && !siteIsolationEnabled && protect(relatedPage->browsingContextGroup())->crossOriginMode() == crossOriginMode) {
        // Sharing processes, e.g. when creating the page via window.open().
        process = relatedPage->ensureRunningProcess();
    } else if (pageConfiguration->delaysWebProcessLaunchUntilFirstLoad()) {
        WEBPROCESSPOOL_RELEASE_LOG(Process, "createWebPage: delaying WebProcess launch until first load");
        // In the common case, we delay process launch until something is actually loaded in the page.
        process = dummyProcessProxy(pageConfiguration->websiteDataStore().sessionID());
        if (!process) {
            process = WebProcessProxy::create(*this, protect(pageConfiguration->websiteDataStore()).ptr(), lockdownMode, enhancedSecurity, WebProcessProxy::IsPrewarmed::No, ProcessCrossOriginIsolation::None, WebProcessProxy::ShouldLaunchProcess::No);
            m_dummyProcessProxies.add(pageConfiguration->websiteDataStore().sessionID(), *process);
            m_processes.append(*process);
        }
    } else {
        WEBPROCESSPOOL_RELEASE_LOG(Process, "createWebPage: Not delaying WebProcess launch");
        process = processForSite(protect(pageConfiguration->websiteDataStore()), WebProcessProxy::IsolatedProcessType::MainFrame, std::nullopt, std::nullopt, lockdownMode, enhancedSecurity, pageConfiguration, processCrossOriginIsolationForBrowsingContextGroup(crossOriginMode));
    }

    Ref userContentController = pageConfiguration->userContentController();
    
    ASSERT(process);

    // We do not support several WebsiteDataStores sharing a single process, so a page that starts out in another page's
    // process, such as a popup in its opener's, uses its data store, which a WKWebpagePreferences or web archive load can
    // have changed from the configuration's.
    pageConfiguration->setWebsiteDataStore(process->websiteDataStore());
    
    process->setAllowTestOnlyIPC(pageConfiguration->allowTestOnlyIPC());

    auto page = process->createWebPage(pageClient, WTF::move(pageConfiguration));
    Ref pagePreference = page->preferences();

    if (!m_remoteWorkerPreferences) {
        m_remoteWorkerPreferences = page->preferencesStore();
        for (Ref workerProcess : remoteWorkerProcesses())
            workerProcess->updateRemoteWorkerPreferencesStore(*m_remoteWorkerPreferences);
    }
    m_userContentControllerForRemoteWorkers = userContentController.ptr();

    bool enableProcessSwapOnCrossSiteNavigation = pagePreference->processSwapOnCrossSiteNavigationEnabled();
    Ref configuration = m_configuration;
    bool wasProcessSwappingOnNavigationEnabled = configuration->processSwapsOnNavigation();
    configuration->setProcessSwapsOnNavigationFromExperimentalFeatures(enableProcessSwapOnCrossSiteNavigation);
    if (wasProcessSwappingOnNavigationEnabled != configuration->processSwapsOnNavigation())
        m_webProcessCache->updateCapacity(*this);

#if ENABLE(GPU_PROCESS)
#if PLATFORM(COCOA)
    ensureGPUProcess();
#else
    if (pagePreference->useGPUProcessForDOMRenderingEnabled())
        ensureGPUProcess();
#endif

    if (RefPtr gpuProcess = GPUProcessProxy::singletonIfCreated()) {
        gpuProcess->updatePreferences(*process);
        gpuProcess->updateScreenPropertiesIfNeeded(*this);
    }
#endif

    return page;
}

void WebProcessPool::updateRemoteWorkerUserAgent(const String& userAgent)
{
    if (m_remoteWorkerUserAgent == userAgent)
        return;
    m_remoteWorkerUserAgent = userAgent;
    for (Ref workerProcess : remoteWorkerProcesses())
        workerProcess->setRemoteWorkerUserAgent(m_remoteWorkerUserAgent);
}

void WebProcessPool::pageBeginUsingWebsiteDataStore(WebPageProxy& page, WebsiteDataStore& dataStore)
{
    RELEASE_ASSERT(RunLoop::isMain());
    RELEASE_ASSERT(dataStore.sessionID().isValid());
    auto result = m_sessionToPageIDsMap.add(dataStore.sessionID(), HashSet<WebPageProxyIdentifier>()).iterator->value.add(page.identifier());
    ASSERT_UNUSED(result, result.isNewEntry);
    dataStore.addPage(page);

#if ENABLE(CONTENT_EXTENSIONS)
    if (protect(page.preferences())->scriptTrackingPrivacyNetworkRequestBlockingEnabled())
        NetworkProcessProxy::requestTrackingPreventionContentRuleList();
#endif
}

void WebProcessPool::pageEndUsingWebsiteDataStore(WebPageProxy& page, WebsiteDataStore& dataStore)
{
    RELEASE_ASSERT(RunLoop::isMain());
    auto sessionID = dataStore.sessionID();
    RELEASE_ASSERT(dataStore.sessionID().isValid());
    auto iterator = m_sessionToPageIDsMap.find(sessionID);
    RELEASE_ASSERT(iterator != m_sessionToPageIDsMap.end());

    auto pageID = page.identifier();
    auto takenPageID = iterator->value.take(pageID);
    ASSERT_UNUSED(takenPageID, takenPageID == pageID);

    if (iterator->value.isEmpty()) {
        m_sessionToPageIDsMap.remove(iterator);

        if (sessionID.isEphemeral()) {
            m_webProcessCache->clearAllProcessesForSession(sessionID);
            shutDownPrewarmedProcessesForWebsiteDataStore(dataStore);
        }
    }
    dataStore.removePage(page);
}

void WebProcessPool::shutDownPrewarmedProcessesForWebsiteDataStore(WebsiteDataStore& dataStore)
{
#if PLATFORM(GTK) || PLATFORM(WPE)
    m_prewarmedProcesses.forEach([&](auto& process) {
        if (process.hasWebsiteDataStore() && process.websiteDataStore() == &dataStore)
            process.shutDown();
    });
#else
    UNUSED_PARAM(dataStore);
#endif
}

bool WebProcessPool::hasPagesUsingWebsiteDataStore(WebsiteDataStore& dataStore) const
{
    RELEASE_ASSERT(RunLoop::isMain());
    RELEASE_ASSERT(dataStore.sessionID().isValid());
    return m_sessionToPageIDsMap.contains(dataStore.sessionID());
}

Ref<DownloadProxy> WebProcessPool::download(WebsiteDataStore& dataStore, WebPageProxy* initiatingPage, const ResourceRequest& request, const std::optional<FrameInfoData>& frameInfo, const String& suggestedFilename)
{
    Ref downloadProxy = createDownloadProxy(dataStore, request, initiatingPage, frameInfo ? RefPtr { API::FrameInfo::create(FrameInfoData { *frameInfo }) } : nullptr);
    dataStore.download(downloadProxy, suggestedFilename);
    return downloadProxy;
}

Ref<DownloadProxy> WebProcessPool::resumeDownload(WebsiteDataStore& dataStore, WebPageProxy* initiatingPage, const API::Data& resumeData, const String& path, CallDownloadDidStart callDownloadDidStart)
{
    Ref downloadProxy = createDownloadProxy(dataStore, ResourceRequest(), initiatingPage, { });
    dataStore.resumeDownload(downloadProxy, resumeData, path, callDownloadDidStart);
    return downloadProxy;
}

void WebProcessPool::postMessageToInjectedBundle(const String& messageName, API::Object* messageBody)
{
    for (Ref process : borrow(m_processes)) {
        // FIXME: Return early if the message body contains any references to WKPageRefs/WKFrameRefs etc. since they're local to a process.
        process->send(Messages::WebProcess::HandleInjectedBundleMessage(messageName, UserData(process->transformObjectsToHandles(messageBody).get())), 0);
    }
}

void WebProcessPool::didReachGoodTimeToPrewarm(WebsiteDataStore* websiteDataStore, WebProcessProxy::LockdownMode lockdownMode)
{
    if (!configuration().isAutomaticProcessWarmingEnabled() || !configuration().processSwapsOnNavigation() || usesSingleWebProcess())
        return;

    if (shouldAvoidIdleProcessesDueToMemoryPressure()) {
        WEBPROCESSPOOL_RELEASE_LOG(PerformanceLogging, "didReachGoodTimeToPrewarm: Not prewarming a WebProcess due to memory pressure");
        return;
    }

    prewarmProcess(websiteDataStore, lockdownMode);
}

void WebProcessPool::populateVisitedLinks()
{
    m_historyClient->populateVisitedLinks(*this);
}

WebProcessPool::Statistics& WebProcessPool::statistics()
{
    static Statistics statistics = Statistics();

    return statistics;
}

void WebProcessPool::reclaimIdleProcesses()
{
    // Clear back/forward cache first as processes removed from the back/forward cache will likely
    // be added to the WebProcess cache.
    m_backForwardCache->clear();
    m_webProcessCache->clear();

    for (WeakPtr maybePrewarmedProcess : copyToVector(m_prewarmedProcesses)) {
        if (RefPtr prewarmedProcess = maybePrewarmedProcess.get())
            prewarmedProcess->shutDown();
    }

    ASSERT(m_prewarmedProcesses.computeIsEmpty());
}

void WebProcessPool::handleMemoryPressureWarning(Critical)
{
    WEBPROCESSPOOL_RELEASE_LOG(PerformanceLogging, "handleMemoryPressureWarning:");

    reclaimIdleProcesses();

    for (Ref process : borrow(m_processes))
        process->clearSandboxExtensions();
}

HashSet<ProcessID> WebProcessPool::prewarmedProcessIdentifiers()
{
    HashSet<ProcessID> pids;
    for (Ref process : m_prewarmedProcesses) {
        if (auto pid = process->processID())
            pids.add(pid);
    }
    return pids;
}

HashSet<ProcessID> WebProcessPool::crossOriginIsolatedProcessIdentifiers()
{
    HashSet<ProcessID> pids;
    for (Ref process : borrow(m_processes)) {
        if (process->crossOriginMode() != CrossOriginMode::Isolated)
            continue;
        if (auto pid = process->processID())
            pids.add(pid);
    }
    return pids;
}

void WebProcessPool::activePagesOriginsInWebProcessForTesting(ProcessID pid, CompletionHandler<void(Vector<String>&&)>&& completionHandler)
{
    for (Ref process : borrow(m_processes)) {
        if (process->processID() == pid)
            return process->activePagesDomainsForTesting(WTF::move(completionHandler));
    }
    completionHandler({ });
}

void WebProcessPool::unhandledMessagesInWebProcessForTesting(ProcessID pid, CompletionHandler<void(std::optional<uint64_t>, Vector<String>&&)>&& completionHandler)
{
    for (Ref process : m_processes) {
        if (process->processID() == pid)
            return process->unhandledMessagesForTesting(WTF::move(completionHandler));
    }
    completionHandler(std::nullopt, { });
}

void WebProcessPool::countWebPagesInAllProcessesForTesting(CompletionHandler<void(unsigned)>&& completionHandler)
{
    class ResultAggregator : public RefCounted<ResultAggregator> {
    public:
        static Ref<ResultAggregator> create(CompletionHandler<void(size_t)>&& completionHandler) { return adoptRef(*new ResultAggregator(WTF::move(completionHandler))); }
        NODELETE void addWebPageCount(unsigned count) { m_count += count; }
        ~ResultAggregator()
        {
            m_completionHandler(m_count);
        }

    private:
        ResultAggregator(CompletionHandler<void(unsigned)>&& completionHandler)
            : m_completionHandler(WTF::move(completionHandler)) { }

        CompletionHandler<void(unsigned)> m_completionHandler;
        unsigned m_count { 0 };
    };

    Ref aggregator = ResultAggregator::create(WTF::move(completionHandler));
    for (auto& process : borrow(m_processes)) {
        process->sendWithAsyncReply(Messages::WebProcess::CountWebPagesForTesting(), [aggregator] (unsigned count) mutable {
            aggregator->addWebPageCount(count);
        });
    }
}

void WebProcessPool::setAlwaysUsesComplexTextCodePath(bool alwaysUseComplexText)
{
    m_alwaysUsesComplexTextCodePath = alwaysUseComplexText;
    sendToAllProcesses(Messages::WebProcess::SetAlwaysUsesComplexTextCodePath(alwaysUseComplexText));
}

#if PLATFORM(COCOA)
void WebProcessPool::sendMemoryPressureEventToWebProcessesForTesting(bool isCritical)
{
    // Rely on m_processes to include cached, prewarmed, and suspended-page processes until they terminate.
    sendToAllProcesses(Messages::WebProcess::SimulateMemoryPressureForTesting(isCritical));
}

#if ENABLE(GPU_PROCESS)
void WebProcessPool::setGPUProcessSimulatedMemoryPressureForTesting(bool isUnderMemoryPressure)
{
    if (RefPtr gpuProcess = GPUProcessProxy::singletonIfCreated())
        gpuProcess->setSimulatedMemoryPressureForTesting(isUnderMemoryPressure);
}
#endif
#endif

void WebProcessPool::setDisableFontSubpixelAntialiasingForTesting(bool disable)
{
    m_disableFontSubpixelAntialiasingForTesting = disable;
    sendToAllProcesses(Messages::WebProcess::SetDisableFontSubpixelAntialiasingForTesting(disable));
}

void WebProcessPool::registerURLSchemeAsEmptyDocument(const String& urlScheme)
{
    m_schemesToRegisterAsEmptyDocument.add(urlScheme);
    sendToAllProcesses(Messages::WebProcess::RegisterURLSchemeAsEmptyDocument(urlScheme));
}

void WebProcessPool::registerURLSchemeAsSecure(const String& urlScheme)
{
    LegacyGlobalSettings::singleton().registerURLSchemeAsSecure(urlScheme);
    sendToAllProcesses(Messages::WebProcess::RegisterURLSchemeAsSecure(urlScheme));
    for (Ref networkProcess : NetworkProcessProxy::allNetworkProcesses())
        networkProcess->send(Messages::NetworkProcess::RegisterURLSchemeAsSecure(urlScheme), 0);
}

void WebProcessPool::registerURLSchemeAsBypassingContentSecurityPolicy(const String& urlScheme)
{
    LegacyGlobalSettings::singleton().registerURLSchemeAsBypassingContentSecurityPolicy(urlScheme);
    sendToAllProcesses(Messages::WebProcess::RegisterURLSchemeAsBypassingContentSecurityPolicy(urlScheme));
    for (Ref networkProcess : NetworkProcessProxy::allNetworkProcesses())
        networkProcess->send(Messages::NetworkProcess::RegisterURLSchemeAsBypassingContentSecurityPolicy(urlScheme), 0);
}

void WebProcessPool::setDomainRelaxationForbiddenForURLScheme(const String& urlScheme)
{
    m_schemesToSetDomainRelaxationForbiddenFor.add(urlScheme);
    sendToAllProcesses(Messages::WebProcess::SetDomainRelaxationForbiddenForURLScheme(urlScheme));
}

void WebProcessPool::registerURLSchemeAsLocal(const String& urlScheme)
{
    LegacyGlobalSettings::singleton().registerURLSchemeAsLocal(urlScheme);
    sendToAllProcesses(Messages::WebProcess::RegisterURLSchemeAsLocal(urlScheme));
    for (Ref networkProcess : NetworkProcessProxy::allNetworkProcesses())
        networkProcess->send(Messages::NetworkProcess::RegisterURLSchemeAsLocal(urlScheme), 0);
}

#if ENABLE(ALL_LEGACY_REGISTERED_SPECIAL_URL_SCHEMES)
void WebProcessPool::registerURLSchemeAsNoAccess(const String& urlScheme)
{
    LegacyGlobalSettings::singleton().registerURLSchemeAsNoAccess(urlScheme);
    sendToAllProcesses(Messages::WebProcess::RegisterURLSchemeAsNoAccess(urlScheme));
    for (Ref networkProcess : NetworkProcessProxy::allNetworkProcesses())
        networkProcess->send(Messages::NetworkProcess::RegisterURLSchemeAsNoAccess(urlScheme), 0);
}
#endif

void WebProcessPool::registerURLSchemeAsDisplayIsolated(const String& urlScheme)
{
    m_schemesToRegisterAsDisplayIsolated.add(urlScheme);
    sendToAllProcesses(Messages::WebProcess::RegisterURLSchemeAsDisplayIsolated(urlScheme));
}

void WebProcessPool::registerURLSchemeAsCORSEnabled(const String& urlScheme)
{
    m_schemesToRegisterAsCORSEnabled.add(urlScheme);
    sendToAllProcesses(Messages::WebProcess::RegisterURLSchemeAsCORSEnabled(urlScheme));
}

void WebProcessPool::registerGlobalURLSchemeAsHavingCustomProtocolHandlers(const String& urlScheme)
{
    if (!urlScheme)
        return;

    InitializeWebKit2();
    globalURLSchemesWithCustomProtocolHandlers().add(urlScheme);
    for (Ref networkProcess : NetworkProcessProxy::allNetworkProcesses())
        networkProcess->registerSchemeForLegacyCustomProtocol(urlScheme);
}

void WebProcessPool::unregisterGlobalURLSchemeAsHavingCustomProtocolHandlers(const String& urlScheme)
{
    if (!urlScheme)
        return;

    InitializeWebKit2();
    globalURLSchemesWithCustomProtocolHandlers().remove(urlScheme);
    for (Ref networkProcess : NetworkProcessProxy::allNetworkProcesses())
        networkProcess->unregisterSchemeForLegacyCustomProtocol(urlScheme);
}

void WebProcessPool::registerURLSchemeAsCachePartitioned(const String& urlScheme)
{
    m_schemesToRegisterAsCachePartitioned.add(urlScheme);
    sendToAllProcesses(Messages::WebProcess::RegisterURLSchemeAsCachePartitioned(urlScheme));
}

void WebProcessPool::registerURLSchemeAsCanDisplayOnlyIfCanRequest(const String& urlScheme)
{
    m_schemesToRegisterAsCanDisplayOnlyIfCanRequest.add(urlScheme);
    sendToAllProcesses(Messages::WebProcess::RegisterURLSchemeAsCanDisplayOnlyIfCanRequest(urlScheme));
}

void WebProcessPool::updateBackForwardCacheCapacity()
{
    if (!m_configuration->usesBackForwardCache())
        return;

    unsigned dummy = 0;
    Seconds dummyInterval;
    unsigned backForwardCacheCapacity = 0;
    calculateMemoryCacheSizes(LegacyGlobalSettings::singleton().cacheModel(), dummy, dummy, dummy, dummyInterval, backForwardCacheCapacity);

    m_backForwardCache->setCapacity(*this, backForwardCacheCapacity);
}

void WebProcessPool::setCacheModel(CacheModel cacheModel)
{
    updateBackForwardCacheCapacity();

    sendToAllProcesses(Messages::WebProcess::SetCacheModel(cacheModel));

    for (Ref networkProcess : NetworkProcessProxy::allNetworkProcesses())
        networkProcess->send(Messages::NetworkProcess::SetCacheModel(cacheModel), 0);
}

void WebProcessPool::setCacheModelSynchronouslyForTesting(CacheModel cacheModel)
{
    updateBackForwardCacheCapacity();

    for (Ref networkProcess : NetworkProcessProxy::allNetworkProcesses())
        networkProcess->sendSync(Messages::NetworkProcess::SetCacheModelSynchronouslyForTesting(cacheModel), 0);
}

void WebProcessPool::setDefaultRequestTimeoutInterval(double timeoutInterval)
{
    sendToAllProcesses(Messages::WebProcess::SetDefaultRequestTimeoutInterval(timeoutInterval));
}

Ref<DownloadProxy> WebProcessPool::createDownloadProxy(WebsiteDataStore& dataStore, const ResourceRequest& request, WebPageProxy* originatingPage, RefPtr<API::FrameInfo>&& frameInfo)
{
    Ref client = m_legacyDownloadClient ? Ref<API::DownloadClient>(*m_legacyDownloadClient) : adoptRef(*new API::DownloadClient);
    return dataStore.createDownloadProxy(WTF::move(client), request, originatingPage, WTF::move(frameInfo));
}

void WebProcessPool::addMessageReceiver(IPC::ReceiverName messageReceiverName, IPC::MessageReceiver& messageReceiver)
{
    m_messageReceiverMap.addMessageReceiver(messageReceiverName, messageReceiver);
}

void WebProcessPool::addMessageReceiver(IPC::ReceiverName messageReceiverName, uint64_t destinationID, IPC::MessageReceiver& messageReceiver)
{
    m_messageReceiverMap.addMessageReceiver(messageReceiverName, destinationID, messageReceiver);
}

void WebProcessPool::removeMessageReceiver(IPC::ReceiverName messageReceiverName)
{
    m_messageReceiverMap.removeMessageReceiver(messageReceiverName);
}

void WebProcessPool::removeMessageReceiver(IPC::ReceiverName messageReceiverName, uint64_t destinationID)
{
    m_messageReceiverMap.removeMessageReceiver(messageReceiverName, destinationID);
}

bool WebProcessPool::dispatchMessage(IPC::Connection& connection, IPC::Decoder& decoder)
{
    return m_messageReceiverMap.dispatchMessage(connection, decoder);
}

bool WebProcessPool::dispatchSyncMessage(IPC::Connection& connection, IPC::Decoder& decoder, UniqueRef<IPC::Encoder>& replyEncoder)
{
    return m_messageReceiverMap.dispatchSyncMessage(connection, decoder, replyEncoder);
}

void WebProcessPool::setEnhancedAccessibility(bool flag)
{
    sendToAllProcesses(Messages::WebProcess::SetEnhancedAccessibility(flag));
}
    
void WebProcessPool::startMemorySampler(const double interval)
{    
    // For new WebProcesses we will also want to start the Memory Sampler
    m_memorySamplerEnabled = true;
    m_memorySamplerInterval = interval;
    
    // For UIProcess
#if ENABLE(MEMORY_SAMPLER)
    WebMemorySampler::singleton()->start(interval);
#endif
    
    for (auto& process : borrow(m_processes)) {
        if (!process->canSendMessage())
            continue;

        // For WebProcess
        SandboxExtension::Handle sampleLogSandboxHandle;
        WallTime now = WallTime::now();
        auto sampleLogFilePath = makeString("WebProcess"_s, now.secondsSinceEpoch().secondsAs<uint64_t>());
        if (auto handleAndFilePath = SandboxExtension::createHandleForTemporaryFile(sampleLogFilePath, SandboxExtension::Type::ReadWrite)) {
            sampleLogSandboxHandle = WTF::move(handleAndFilePath->first);
            sampleLogFilePath = WTF::move(handleAndFilePath->second);
        }

        process->send(Messages::WebProcess::StartMemorySampler(WTF::move(sampleLogSandboxHandle), sampleLogFilePath, interval), 0);
    }
}

void WebProcessPool::stopMemorySampler()
{    
    // For WebProcess
    m_memorySamplerEnabled = false;
    
    // For UIProcess
#if ENABLE(MEMORY_SAMPLER)
    WebMemorySampler::singleton()->stop();
#endif

    sendToAllProcesses(Messages::WebProcess::StopMemorySampler());
}

void WebProcessPool::terminateAllWebContentProcesses(ProcessTerminationReason reason)
{
    WEBPROCESSPOOL_RELEASE_LOG_ERROR(Process, "terminateAllWebContentProcesses");
    Vector<Ref<WebProcessProxy>> processes = m_processes;
    for (Ref process : processes)
        process->requestTermination(reason);
}

void WebProcessPool::terminateServiceWorkersForSession(PAL::SessionID sessionID)
{
    Ref protectedThis { *this };
    Vector<Ref<WebProcessProxy>> serviceWorkerProcesses;
    remoteWorkerProcesses().forEach([&](auto& process) {
        if (process.isRunningServiceWorkers() && process.sessionID() == sessionID)
            serviceWorkerProcesses.append(process);
    });
    for (Ref serviceWorkerProcess : serviceWorkerProcesses)
        serviceWorkerProcess->disableRemoteWorkers(RemoteWorkerType::ServiceWorker);
}

void WebProcessPool::terminateServiceWorkers()
{
    Ref protectedThis { *this };
    Vector<Ref<WebProcessProxy>> serviceWorkerProcesses;
    remoteWorkerProcesses().forEach([&](auto& process) {
        if (process.isRunningServiceWorkers())
            serviceWorkerProcesses.append(process);
    });
    for (Ref serviceWorkerProcess : serviceWorkerProcesses)
        serviceWorkerProcess->disableRemoteWorkers(RemoteWorkerType::ServiceWorker);
}

void WebProcessPool::updateAutomationCapabilities() const
{
#if ENABLE(REMOTE_INSPECTOR)
    Inspector::RemoteInspector::singleton().clientCapabilitiesDidChange();
#endif
}

void WebProcessPool::setAutomationSession(RefPtr<WebAutomationSession>&& automationSession)
{
    if (RefPtr previousSession = m_automationSession)
        previousSession->setProcessPool(nullptr);
    
    m_automationSession = WTF::move(automationSession);

#if ENABLE(REMOTE_INSPECTOR)
    if (RefPtr automationSession = m_automationSession) {
        automationSession->init();
        automationSession->setProcessPool(this);

        sendToAllProcesses(Messages::WebProcess::EnsureAutomationSessionProxy(automationSession->sessionIdentifier()));
    } else
        sendToAllProcesses(Messages::WebProcess::DestroyAutomationSessionProxy());
#endif
}

void WebProcessPool::setHTTPPipeliningEnabled(bool enabled)
{
#if PLATFORM(COCOA)
    ResourceRequest::setHTTPPipeliningEnabled(enabled);
#else
    UNUSED_PARAM(enabled);
#endif
}

bool WebProcessPool::httpPipeliningEnabled() const
{
#if PLATFORM(COCOA)
    return ResourceRequest::httpPipeliningEnabled();
#else
    return false;
#endif
}

RefPtr<WebProcessProxy> WebProcessPool::webProcessProxyFromConnection(const IPC::Connection& connection) const
{
    for (auto& process : m_processes) {
        if (process->hasConnection(connection))
            return &process.get();
    }

    ASSERT_NOT_REACHED();
    return nullptr;
}

std::optional<SharedPreferencesForWebProcess> WebProcessPool::sharedPreferencesForWebProcess(const IPC::Connection& connection) const
{
    return webProcessProxyFromConnection(connection)->sharedPreferencesForWebProcess();
}

void WebProcessPool::handleMessage(IPC::Connection& connection, const String& messageName, const WebKit::UserData& messageBody)
{
    RefPtr webProcessProxy = webProcessProxyFromConnection(connection);
    if (!webProcessProxy)
        return;
    m_injectedBundleClient->didReceiveMessageFromInjectedBundle(*this, messageName, webProcessProxy->transformHandlesToObjects(protect(messageBody.object()).get()).get());
}

void WebProcessPool::handleSynchronousMessage(IPC::Connection& connection, const String& messageName, const UserData& messageBody, CompletionHandler<void(UserData&&)>&& completionHandler)
{
    RefPtr webProcessProxy = webProcessProxyFromConnection(connection);
    if (!webProcessProxy)
        return completionHandler({ });

    m_injectedBundleClient->didReceiveSynchronousMessageFromInjectedBundle(*this, messageName, webProcessProxy->transformHandlesToObjects(protect(messageBody.object()).get()).get(), [webProcessProxy = protect(*webProcessProxy), completionHandler = WTF::move(completionHandler)] (RefPtr<API::Object>&& returnData) mutable {
        completionHandler(UserData(webProcessProxy->transformObjectsToHandles(RefPtr { WTF::move(returnData) }.get())));
    });
}

#if ENABLE(GAMEPAD)

void WebProcessPool::startedUsingGamepads(IPC::Connection& connection)
{
    RefPtr proxy = webProcessProxyFromConnection(connection);
    if (!proxy)
        return;

    bool wereAnyProcessesUsingGamepads = !m_processesUsingGamepads.computeIsEmpty();
    if (!wereAnyProcessesUsingGamepads)
        UIGamepadProvider::singleton().processPoolStartedUsingGamepads(*this);

    // Add the process proxy after notifying the UIGamepadProvider so that any gamepad connected while starting
    // to monitor gamepads doesn't produce a GamepadConnected message, and it's only sent as initial gamepad.
    ASSERT(!m_processesUsingGamepads.contains(*proxy));
    m_processesUsingGamepads.add(*proxy);

    proxy->send(Messages::WebProcess::SetInitialGamepads(UIGamepadProvider::singleton().snapshotGamepads()), 0);
}

void WebProcessPool::stoppedUsingGamepads(IPC::Connection& connection, CompletionHandler<void()>&& completionHandler)
{
    CompletionHandlerCallingScope callCompletionHandlerOnExit(WTF::move(completionHandler));
    RefPtr proxy = webProcessProxyFromConnection(connection);
    if (!proxy)
        return;

    ASSERT(m_processesUsingGamepads.contains(*proxy));
    processStoppedUsingGamepads(*proxy);
}

void WebProcessPool::playGamepadEffect(unsigned gamepadIndex, const String& gamepadID, WebCore::GamepadHapticEffectType type, const WebCore::GamepadEffectParameters& parameters, CompletionHandler<void(bool)>&& completionHandler)
{
    GamepadProvider::singleton().playEffect(gamepadIndex, gamepadID, type, parameters, WTF::move(completionHandler));
}

void WebProcessPool::stopGamepadEffects(unsigned gamepadIndex, const String& gamepadID, CompletionHandler<void()>&& completionHandler)
{
    GamepadProvider::singleton().stopEffects(gamepadIndex, gamepadID, WTF::move(completionHandler));
}

void WebProcessPool::processStoppedUsingGamepads(WebProcessProxy& process)
{
    bool wereAnyProcessesUsingGamepads = !m_processesUsingGamepads.computeIsEmpty();

    ASSERT(m_processesUsingGamepads.contains(process));
    m_processesUsingGamepads.remove(process);

    if (wereAnyProcessesUsingGamepads && m_processesUsingGamepads.computeIsEmpty())
        UIGamepadProvider::singleton().processPoolStoppedUsingGamepads(*this);
}

void WebProcessPool::gamepadConnected(const UIGamepad& gamepad, EventMakesGamepadsVisible eventVisibility)
{
    for (Ref process : m_processesUsingGamepads)
        process->send(Messages::WebProcess::GamepadConnected(gamepad.gamepadData(), eventVisibility), 0);
}

void WebProcessPool::gamepadDisconnected(const UIGamepad& gamepad)
{
    for (Ref process : m_processesUsingGamepads)
        process->send(Messages::WebProcess::GamepadDisconnected(gamepad.index()), 0);
}

#endif // ENABLE(GAMEPAD)

size_t WebProcessPool::numberOfConnectedGamepadsForTesting(GamepadType gamepadType)
{
#if ENABLE(GAMEPAD)
    switch (gamepadType) {
    case GamepadType::All:
        return UIGamepadProvider::singleton().numberOfConnectedGamepads();
#if PLATFORM(MAC)
    case GamepadType::HID:
        return HIDGamepadProvider::singleton().numberOfConnectedGamepads();
    case GamepadType::GameControllerFramework:
        return GameControllerGamepadProvider::singleton().numberOfConnectedGamepads();
#else
    case GamepadType::HID:
    case GamepadType::GameControllerFramework:
        return 0;
    default:
        return 0;
#endif
    }
#else
    return 0;
#endif
}

void WebProcessPool::setUsesOnlyHIDGamepadProviderForTesting(bool hidProviderOnly)
{
#if ENABLE(GAMEPAD) && HAVE(MULTIGAMEPADPROVIDER_SUPPORT)
    MultiGamepadProvider::singleton().setUsesOnlyHIDGamepadProvider(hidProviderOnly);
#endif
}

void WebProcessPool::setJavaScriptConfigurationFileEnabled(bool flag)
{
    m_javaScriptConfigurationFileEnabled = flag;
}

void WebProcessPool::garbageCollectJavaScriptObjects()
{
    sendToAllProcesses(Messages::WebProcess::GarbageCollectJavaScriptObjects());
}

void WebProcessPool::setJavaScriptGarbageCollectorTimerEnabled(bool flag)
{
    sendToAllProcesses(Messages::WebProcess::SetJavaScriptGarbageCollectorTimerEnabled(flag));
}

void WebProcessPool::addSupportedPlugin(String&& matchingDomain, String&& name, HashSet<String>&& mimeTypes, HashSet<String> extensions)
{
    UNUSED_PARAM(matchingDomain);
    UNUSED_PARAM(name);
    UNUSED_PARAM(mimeTypes);
    UNUSED_PARAM(extensions);
}

void WebProcessPool::clearSupportedPlugins()
{
}

void WebProcessPool::setMemoryCacheDisabled(bool disabled)
{
    m_memoryCacheDisabled = disabled;
    sendToAllProcesses(Messages::WebProcess::SetMemoryCacheDisabled(disabled));
}

void WebProcessPool::setFontAllowList(API::Array* array)
{
    m_fontAllowList.clear();
    if (array) {
        for (size_t i = 0; i < array->size(); ++i) {
            if (RefPtr font = array->at<API::String>(i))
                m_fontAllowList.append(font->string());
        }
    }
}

void WebProcessPool::updateHiddenPageThrottlingAutoIncreaseLimit()
{
    // We're estimating an upper bound for a set of background timer fires for a page to be 200ms
    // (including all timer fires, all paging-in, and any resulting GC). To ensure this does not
    // result in more than 1% CPU load allow for one timer fire per 100x this duration.
    static int maximumTimerThrottlePerPageInMS = 200 * 100;

    int limitInMilliseconds = maximumTimerThrottlePerPageInMS * m_hiddenPageThrottlingAutoIncreasesCounter.value();
    m_hiddenPageDOMTimerThrottlingIncreaseLimit = Seconds::fromMilliseconds(limitInMilliseconds);
    sendToAllProcesses(Messages::WebProcess::SetHiddenPageDOMTimerThrottlingIncreaseLimit(m_hiddenPageDOMTimerThrottlingIncreaseLimit));
}

WeakHashSet<WebProcessProxy>& WebProcessPool::remoteWorkerProcesses()
{
    static NeverDestroyed<WeakHashSet<WebProcessProxy>> processes;
    return processes;
}

void WebProcessPool::updateProcessAssertions()
{
    if (RefPtr networkProcess = NetworkProcessProxy::defaultNetworkProcess().get())
        networkProcess->updateProcessAssertion();

#if ENABLE(GPU_PROCESS)
    if (RefPtr gpuProcess = GPUProcessProxy::singletonIfCreated())
        gpuProcess->updateProcessAssertion();
#endif

#if ENABLE(MODEL_PROCESS)
    updateModelProcessAssertion();
#endif

    // Check on next run loop since the web process proxy tokens are probably being updated.
    callOnMainRunLoop([] {
        remoteWorkerProcesses().forEach([](auto& workerProcess) {
            if (workerProcess.isRunningServiceWorkers())
                workerProcess.updateRemoteWorkerProcessAssertion(RemoteWorkerType::ServiceWorker);
            if (workerProcess.isRunningSharedWorkers())
                workerProcess.updateRemoteWorkerProcessAssertion(RemoteWorkerType::SharedWorker);
        });
    });
}

bool WebProcessPool::isServiceWorkerPageID(WebPageProxyIdentifier pageID) const
{
    // FIXME: This is inefficient.
    return std::ranges::any_of(remoteWorkerProcesses(), [pageID](auto& process) {
        return process.hasServiceWorkerPageProxy(pageID);
    });
    return false;
}

void WebProcessPool::addProcessToOriginCacheSet(WebProcessProxy& process, const URL& url)
{
    auto registrableDomain = WebCore::RegistrableDomain { url };
    bool isNewEntry = m_swappedProcessesPerRegistrableDomain.set(registrableDomain, process).isNewEntry;

    LOG_WITH_STREAM(ProcessSwapping, stream << "(ProcessSwapping) Registrable domain "_s << registrableDomain.string() << " just saved a cached process with pid "_s << process.processID());
    if (!isNewEntry)
        LOG(ProcessSwapping, "(ProcessSwapping) Note: It already had one saved");
}

void WebProcessPool::removeProcessFromOriginCacheSet(WebProcessProxy& process)
{
    LOG(ProcessSwapping, "(ProcessSwapping) Removing process with pid %i from the origin cache set", process.processID());

    // FIXME: This can be very inefficient as the number of remembered origins and processes grows
    m_swappedProcessesPerRegistrableDomain.removeIf([&](auto& entry) {
        return entry.value.ptr() == &process;
    });
}

static void enableIPCSendOnCallingThread()
{
    IPC::Connection::enableSendOnCallingThread();

    for (Ref process : WebProcessProxy::allProcesses()) {
        if (process->canSendMessage())
            process->send(Messages::AuxiliaryProcess::EnableIPCSendOnCallingThread(), 0);
    }
    for (Ref networkProcess : NetworkProcessProxy::allNetworkProcesses())
        networkProcess->send(Messages::AuxiliaryProcess::EnableIPCSendOnCallingThread(), 0);
#if ENABLE(GPU_PROCESS)
    if (RefPtr gpuProcess = GPUProcessProxy::singletonIfCreated())
        gpuProcess->send(Messages::AuxiliaryProcess::EnableIPCSendOnCallingThread(), 0);
#endif
#if ENABLE(MODEL_PROCESS)
    if (RefPtr modelProcess = ModelProcessProxy::singletonIfCreated())
        modelProcess->send(Messages::AuxiliaryProcess::EnableIPCSendOnCallingThread(), 0);
#endif
}

bool WebProcessPool::hasAnyProcessPoolUsedSiteIsolation()
{
    return s_hasAnyProcessPoolUsedSiteIsolation;
}

unsigned WebProcessPool::prewarmedProcessCountLimit() const
{
#if PLATFORM(COCOA)
    static unsigned processCountLimitFromPreferences = []() {
        return static_cast<unsigned>(CFPreferencesGetAppIntegerValue(CFSTR("DebugWebProcessPoolPrewarmedProcessCountLimit"), kCFPreferencesCurrentApplication, nullptr));
    }();

    if (processCountLimitFromPreferences)
        return processCountLimitFromPreferences;
#endif

    if (unsigned limit = m_configuration->prewarmedProcessCountLimitForTesting())
        return limit;

    return m_hasUsedSiteIsolation ? 2 : 1;
}

void WebProcessPool::processForNavigation(WebPageProxy& page, WebFrameProxy& frame, const API::Navigation& navigation, WebProcessProxy& processInitiatingNavigation, const URL& sourceURL, BrowsingContextGroup& browsingContextGroup, WebProcessProxy::IsolatedProcessType isolatedProcessType, const Site& mainFrameSite, ProcessSwapRequestedByClient processSwapRequestedByClient, WebProcessProxy::LockdownMode lockdownMode, EnhancedSecurity enhancedSecurity, LoadedWebArchive loadedWebArchive, const FrameInfoData& frameInfo, Ref<WebsiteDataStore>&& dataStoreMoveIn, const std::optional<InheritedSite>& backForwardInheritedSite, CompletionHandler<void(Ref<WebProcessProxy>&&, SuspendedPageProxy*, ASCIILiteral)>&& completionHandler)
{
    Ref dataStore = WTF::move(dataStoreMoveIn);
    Site site { navigation.currentRequest().url() };

    bool siteIsolationEnabled = protect(page.preferences())->siteIsolationEnabled();
    if (siteIsolationEnabled && !m_hasUsedSiteIsolation) {
        m_hasUsedSiteIsolation = true;
        if (!s_hasAnyProcessPoolUsedSiteIsolation) {
            s_hasAnyProcessPoolUsedSiteIsolation = true;
            // FIXME(rdar://188839922): Enable this always, not only when Site Isolation is enabled.
            enableIPCSendOnCallingThread();
        }
        m_webProcessCache->updateCapacity(*this);
    }

    if (!m_hasUsedSharedProcessEnhancedSecurity && BrowsingContextGroup::shouldUseEnhancedSecurityForSharedProcess(protect(page.preferences()), lockdownMode))
        m_hasUsedSharedProcessEnhancedSecurity = true;

    bool isMainFrameNavigation = frame.isMainFrame();
    Ref sourceProcess = frame.process();

    if (siteIsolationEnabled && processSwapRequestedByClient == ProcessSwapRequestedByClient::No) {
        // Only allow the target back/forward item to influence process selection when the navigation is within the same site.
        // Compare two Sites rather than using Site::matches(): matches() derives the registrable domain from
        // URL::host(), which is empty for a blob URL, so a blob-URL item would not even match itself.
        if (RefPtr targetItem = navigation.targetItem(); targetItem && frame.isMainFrame() && Site { URL { targetItem->url().impl() } } == site) {
            if (RefPtr suspendedPage = targetItem->suspendedPage()) {
                Ref process = suspendedPage->process();
                if (process->state() != AuxiliaryProcessProxy::State::Terminated && browsingContextGroup.canUseProcessForNavigation(process, dataStore, lockdownMode, enhancedSecurity)) {
                    ASSERT(isolatedProcessType != WebProcessProxy::IsolatedProcessType::Shared);
                    prepareProcessForNavigation(WTF::move(process), page, suspendedPage.get(),
                        "Using target back/forward item's process and suspended page"_s, isolatedProcessType,
                        site, mainFrameSite, navigation, lockdownMode, enhancedSecurity, loadedWebArchive,
                        WTF::move(dataStore), browsingContextGroup, sourceProcess, WTF::move(completionHandler));
                    return;
                }
            }
            RefPtr<WebProcessProxy> backForwardCacheProcess;
            if (RefPtr entry = targetItem->backForwardCacheEntry())
                backForwardCacheProcess = entry->process();
            else if (auto processIdentifier = navigation.backForwardCacheMainFrameProcessIdentifier())
                backForwardCacheProcess = WebProcessProxy::processForIdentifier(*processIdentifier);
            if (backForwardCacheProcess && backForwardCacheProcess->state() != AuxiliaryProcessProxy::State::Terminated && browsingContextGroup.canUseProcessForNavigation(*backForwardCacheProcess, dataStore, lockdownMode, enhancedSecurity)) {
                ASSERT(isolatedProcessType != WebProcessProxy::IsolatedProcessType::Shared);
                // The cached page may since have been evicted without the entry being dropped (e.g. its WebPage
                // closed after a client redirect), letting the process enter the WebProcessCache. Take it out
                // before using it, like the non-site-isolation path does.
                if (backForwardCacheProcess->isInProcessCache()) {
                    m_webProcessCache->removeProcess(*backForwardCacheProcess, WebProcessCache::ShouldShutDownProcess::No);
                    ASSERT(!backForwardCacheProcess->isInProcessCache());
                }
                prepareProcessForNavigation(backForwardCacheProcess.releaseNonNull(), page, nullptr,
                    "Using target back/forward item's process (in-process BFCache)"_s, isolatedProcessType,
                    site, mainFrameSite, navigation, lockdownMode, enhancedSecurity, loadedWebArchive,
                    WTF::move(dataStore), browsingContextGroup, sourceProcess, WTF::move(completionHandler));
                return;
            }
        }
    }

    if (siteIsolationEnabled && !site.isEmpty()) {
        RefPtr mainFrame = page.mainFrame();
        ASSERT(frame.isMainFrame() ? site == mainFrameSite : !mainFrame || Site(mainFrame->url()) == mainFrameSite);
        // Until the response arrives, a same-site navigation stays in the process for documents with a Document-Isolation-Policy.
        // Substitute data has no response to decide with and never gets a policy.
        auto crossOriginIsolation = processCrossOriginIsolationForBrowsingContextGroup(browsingContextGroup.crossOriginMode());
        if (sourceProcess->isDocumentIsolationPolicyProcess() && sourceProcess->site() == site && !navigation.substituteData())
            crossOriginIsolation = ProcessCrossOriginIsolation::DocumentIsolationPolicy;
        if (!frame.isMainFrame() && mainFrame && site == mainFrameSite) {
            Ref mainFrameProcess = mainFrame->process();
            if (!mainFrameProcess->isInProcessCache() && mainFrameProcess->crossOriginIsolation() == crossOriginIsolation)
                return completionHandler(mainFrameProcess.copyRef(), nullptr, "Found process for the same site as main frame"_s);
        }
        if (RefPtr process = browsingContextGroup.processForNavigationToSite(site, crossOriginIsolation, dataStore, lockdownMode, enhancedSecurity)) {
            page.addAllowedFirstPartyForCookies(*process, mainFrameSite, LoadedWebArchive::No, [completionHandler = WTF::move(completionHandler), process, preventProcessShutdownScope = process->shutdownPreventingScope()] () mutable {
                completionHandler(process.releaseNonNull(), nullptr, "Found process for the same site"_s);
            });
            return;
        }
    }

    ASSERT(isolatedProcessType != WebProcessProxy::IsolatedProcessType::Shared);
    auto [process, suspendedPage, reason] = processForNavigationInternal(page, frame, navigation, processInitiatingNavigation, sourceURL, browsingContextGroup, isolatedProcessType, mainFrameSite, processSwapRequestedByClient, lockdownMode, enhancedSecurity, frameInfo, dataStore.copyRef(), backForwardInheritedSite);

    // We are process-swapping so automatic process prewarming would be beneficial if the client has not explicitly enabled / disabled it.
    bool doingAnAutomaticProcessSwap = processSwapRequestedByClient == ProcessSwapRequestedByClient::No && process.ptr() != sourceProcess.ptr();
    Ref configuration = this->configuration();
    if (doingAnAutomaticProcessSwap && !configuration->wasAutomaticProcessWarmingSetByClient() && !configuration->clientWouldBenefitFromAutomaticProcessPrewarming()) {
        WEBPROCESSPOOL_RELEASE_LOG(PerformanceLogging, "processForNavigation: Automatically turning on process prewarming because the client would benefit from it");
        configuration->setClientWouldBenefitFromAutomaticProcessPrewarming(true);
    }

    if (configuration->alwaysKeepAndReuseSwappedProcesses() && process.ptr() != sourceProcess.ptr()) {
        static std::once_flag onceFlag;
        std::call_once(onceFlag, [] {
            WTFLogAlways("WARNING: The option to always keep swapped web processes alive is active. This is meant for debugging and testing only.");
        });

        addProcessToOriginCacheSet(sourceProcess, sourceURL);

        LOG_WITH_STREAM(ProcessSwapping, stream << "(ProcessSwapping) Navigating from "_s << sourceURL.string() << " to "_s << navigation.currentRequest().url().string() << ", keeping around old process. Now holding on to old processes for "_s << m_swappedProcessesPerRegistrableDomain.size() << " origins."_s);
    }

    if (!isMainFrameNavigation && siteIsolationEnabled)
        return completionHandler(WTF::move(process), suspendedPage.get(), reason);

    ASSERT(process->state() != AuxiliaryProcessProxy::State::Terminated);
    prepareProcessForNavigation(WTF::move(process), page, suspendedPage.get(), reason, isolatedProcessType, site, mainFrameSite, navigation, lockdownMode, enhancedSecurity, loadedWebArchive, WTF::move(dataStore), browsingContextGroup, sourceProcess, WTF::move(completionHandler));
}

void WebProcessPool::prepareProcessForNavigation(Ref<WebProcessProxy>&& processMoveIn, WebPageProxy& page, SuspendedPageProxy* suspendedPage, ASCIILiteral reason, WebProcessProxy::IsolatedProcessType isolatedProcessType, const Site& site, const Site& mainFrameSite,
    const API::Navigation& navigation, WebProcessProxy::LockdownMode lockdownMode, EnhancedSecurity enhancedSecurity, LoadedWebArchive loadedWebArchive, Ref<WebsiteDataStore>&& dataStoreMoveIn, BrowsingContextGroup& browsingContextGroup, WebProcessProxy& sourceProcess, CompletionHandler<void(Ref<WebProcessProxy>&&, SuspendedPageProxy*, ASCIILiteral)>&& completionHandler, unsigned previousAttemptsCount)
{
    Ref process = WTF::move(processMoveIn);
    Ref dataStore = WTF::move(dataStoreMoveIn);
    static constexpr unsigned maximumNumberOfAttempts = 3;
    auto preventProcessShutdownScope = process->shutdownPreventingScope();

    RefPtr<FrameProcess> reservedFrameProcess;
    if (protect(page.preferences())->siteIsolationEnabled() && !site.isEmpty() && !suspendedPage && process.ptr() != &sourceProcess && !browsingContextGroup.processForSite(site)) {
        // BrowsingContextGroup's process map holds the FrameProcess weakly, so this strong reference is captured in the completion handler lambda below.
        reservedFrameProcess = browsingContextGroup.ensureProcessForSite(site, mainFrameSite, process, protect(page.preferences()), loadedWebArchive, BrowsingContextGroupUpdate::None);
        browsingContextGroup.addFrameProcessAndInjectPageContextIf(*reservedFrameProcess, [navigatingPage = Ref { page }](WebPageProxy& otherPage) {
            return navigatingPage.ptr() != &otherPage;
        });
    }

    auto callCompletionHandler = [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler), page = protect(page), navigation = protect(navigation), process, preventProcessShutdownScope = WTF::move(preventProcessShutdownScope), reason, dataStore, lockdownMode, enhancedSecurity, loadedWebArchive, previousAttemptsCount, isolatedProcessType, site, mainFrameSite, browsingContextGroup = Ref { browsingContextGroup }, sourceProcess = Ref { sourceProcess }, reservedFrameProcess = WTF::move(reservedFrameProcess)](SuspendedPageProxy* suspendedPage) mutable {
        // Since the IPC is asynchronous, make sure the destination process and suspended page are still valid.
        if (process->state() == AuxiliaryProcessProxy::State::Terminated && previousAttemptsCount < maximumNumberOfAttempts) {
            // The destination process crashed during the IPC to the network process, use a new process.
            ASSERT(isolatedProcessType != WebProcessProxy::IsolatedProcessType::Shared);
            Ref fallbackProcess = processForSite(dataStore, isolatedProcessType, site, mainFrameSite, lockdownMode, enhancedSecurity, page->configuration(), processCrossOriginIsolationForBrowsingContextGroup(browsingContextGroup->crossOriginMode()));
            prepareProcessForNavigation(WTF::move(fallbackProcess), page, nullptr, reason, isolatedProcessType, site, mainFrameSite, navigation, lockdownMode, enhancedSecurity, loadedWebArchive, WTF::move(dataStore), browsingContextGroup, sourceProcess, WTF::move(completionHandler), previousAttemptsCount + 1);
            return;
        }
        if (suspendedPage) {
            if (RefPtr targetItem = navigation->targetItem(); !targetItem || suspendedPage != targetItem->suspendedPage())
                suspendedPage = nullptr;
        }
        completionHandler(WTF::move(process), suspendedPage, reason);
    };

    page.addAllowedFirstPartyForCookies(process, site, loadedWebArchive, [callCompletionHandler = WTF::move(callCompletionHandler), weakSuspendedPage = WeakPtr { suspendedPage }]() mutable {
        if (RefPtr suspendedPage = weakSuspendedPage.get())
            suspendedPage->waitUntilReadyToUnsuspend(WTF::move(callCompletionHandler));
        else
            callCompletionHandler(nullptr);
    });
}

std::tuple<Ref<WebProcessProxy>, RefPtr<SuspendedPageProxy>, ASCIILiteral> WebProcessPool::processForNavigationInternal(WebPageProxy& page, WebFrameProxy& frame, const API::Navigation& navigation, WebProcessProxy& processInitiatingNavigation, const URL& pageSourceURL, BrowsingContextGroup& browsingContextGroup, WebProcessProxy::IsolatedProcessType isolatedProcessType, const Site& mainFrameSite, ProcessSwapRequestedByClient processSwapRequestedByClient, WebProcessProxy::LockdownMode lockdownMode, EnhancedSecurity enhancedSecurity, const FrameInfoData& frameInfo, Ref<WebsiteDataStore>&& dataStoreMoveIn, const std::optional<InheritedSite>& backForwardInheritedSite)
{
    const Ref dataStore = WTF::move(dataStoreMoveIn);
    auto& targetURL = navigation.currentRequest().url();
    auto targetSite = Site { targetURL };
    Ref pageConfiguration = page.configuration();
    Ref sourceProcess = frame.process();
    auto crossOriginMode = browsingContextGroup.crossOriginMode();

    auto createNewProcess = [&] () -> Ref<WebProcessProxy> {
        ASSERT(isolatedProcessType != WebProcessProxy::IsolatedProcessType::Shared);
        return processForSite(dataStore, isolatedProcessType, targetSite, mainFrameSite, lockdownMode, enhancedSecurity, pageConfiguration, processCrossOriginIsolationForBrowsingContextGroup(crossOriginMode));
    };

    if (usesSingleWebProcess())
        return { WTF::move(sourceProcess), nullptr, "Single WebProcess mode is enabled"_s };

    if (pageConfiguration->relatedPage() && page.alwaysUseRelatedPageProcess())
        return { WTF::move(sourceProcess), nullptr, "Always using related page process"_s };

    if (!sourceProcess->matchesLockdownModeAndEnhancedSecurity(lockdownMode, enhancedSecurity))
        return { createNewProcess(), nullptr, "Process swap due to Lockdown mode or EnhancedSecurity change"_s };

    if (processSwapRequestedByClient == ProcessSwapRequestedByClient::Yes)
        return { createNewProcess(), nullptr, "Process swap was requested by the client"_s };

    bool siteIsolationEnabled = protect(page.preferences())->siteIsolationEnabled();

    // With site isolation, processForNavigation() already looked for the target back/forward item's process.
    auto processForTargetBackForwardItem = [&] -> std::optional<std::tuple<Ref<WebProcessProxy>, RefPtr<SuspendedPageProxy>, ASCIILiteral>> {
        RefPtr targetItem = navigation.targetItem();
        if (!targetItem || !frame.isMainFrame() || siteIsolationEnabled)
            return std::nullopt;

        // Only allow the target back/forward item to influence process selection when the navigation is within the same site.
        // Otherwise the targeted process might get some undeserved first party privileges.
        // Compare two Sites rather than using Site::matches(): matches() derives the registrable domain from
        // URL::host(), which is empty for a blob URL, so a blob-URL item would not even match itself.
        if (Site { URL { targetItem->url().impl() } } != targetSite)
            return std::nullopt;

        if (CheckedPtr suspendedPage = targetItem->suspendedPage()) {
            if (suspendedPage->process().state() != AuxiliaryProcessProxy::State::Terminated && browsingContextGroup.canUseProcessForNavigation(suspendedPage->process(), dataStore, lockdownMode, enhancedSecurity))
                return { { suspendedPage->process(), suspendedPage.get(), "Using target back/forward item's process and suspended page"_s } };
        }

        if (RefPtr process = WebProcessProxy::processForIdentifier(targetItem->lastProcessIdentifier())) {
            if (process->state() != WebProcessProxy::State::Terminated && process->hasSameGPUAndNetworkProcessPreferencesAs(pageConfiguration) && browsingContextGroup.canUseProcessForNavigation(*process, dataStore, lockdownMode, enhancedSecurity)) {
                // Make sure we remove the process from the cache if it is in there since we're about to use it.
                if (process->isInProcessCache()) {
                    m_webProcessCache->removeProcess(*process, WebProcessCache::ShouldShutDownProcess::No);
                    ASSERT(!process->isInProcessCache());
                }

                return { { process.releaseNonNull(), nullptr, "Using target back/forward item's process"_s } };
            }
        }
        return std::nullopt;
    };

    if (sourceProcess->websiteDataStore() != dataStore.ptr()) {
        if (auto targetBackForwardItemProcess = processForTargetBackForwardItem())
            return WTF::move(*targetBackForwardItemProcess);
        return { createNewProcess(), nullptr, "Process swap due to website data store change"_s };
    }

    // Responses decide whether navigations leave a process for documents with a Document-Isolation-Policy, but substitute data has none.
    if (sourceProcess->crossOriginMode() != crossOriginMode && (!sourceProcess->isDocumentIsolationPolicyProcess() || navigation.substituteData())) {
        if (auto targetBackForwardItemProcess = processForTargetBackForwardItem())
            return WTF::move(*targetBackForwardItemProcess);
        return { createNewProcess(), nullptr, "Process swap due to cross-origin isolation change"_s };
    }

    if (!m_configuration->processSwapsOnNavigation() && !siteIsolationEnabled)
        return { WTF::move(sourceProcess), nullptr, "Feature is disabled"_s };

    if (m_automationSession && !siteIsolationEnabled)
        return { WTF::move(sourceProcess), nullptr, "An automation session is active"_s };

    // Redirects to a different scheme for which the client has registered their own custom handler.
    // We need to process swap so that we end up with a fresh navigation instead of a redirect, so
    // that the app's scheme handler gets used (rdar://117891282).
    if (navigation.currentRequestIsRedirect() && navigation.originalRequest().url().protocol() != targetURL.protocol() && page.urlSchemeHandlerForScheme(targetURL.protocol()))
        return { createNewProcess(), nullptr, "Redirect to a different scheme for which the app registered a custom handler"_s };

    if (siteIsolationEnabled && &browsingContextGroup != &page.browsingContextGroup()) {
        // Only main frame navigation can swap browsing context group.
        ASSERT(frame.isMainFrame());
        RefPtr siteProcess = protect(page.browsingContextGroup())->processForSite(targetSite);
        if (siteProcess && siteProcess->isSharedProcess())
            return { createNewProcess(), nullptr, "Process swap because the main frame site is in the shared process"_s };
    }

    bool isProcessInUseBySingleFrame = !siteIsolationEnabled || (sourceProcess->frameProcessCount() == 1 && frame.frameProcess().frameCount() <= 1);
    if (!sourceProcess->hasCommittedAnyProvisionalLoads() && isProcessInUseBySingleFrame && !sourceProcess->wasTerminated()) {
        tryPrewarmWithDomainInformation(sourceProcess, targetSite.domain());
        return { WTF::move(sourceProcess), nullptr, "Process has not yet committed any provisional loads"_s };
    }

    if (navigation.currentRequestIsRedirect() && sourceProcess->isCOOPCacheOriginUnconfirmed() && sourceProcess->coopCacheOrigin() != SecurityOriginData::fromURL(targetURL))
        return { createNewProcess(), nullptr, "Redirect away from the origin of a process taken from the COOP process cache"_s };

    // A data: URL document restored from session history gets the policy container of its history entry.
    if (siteIsolationEnabled && targetURL.protocolIsData() && backForwardInheritedSite && !frame.isMainFrame()) {
        if (RefPtr frameProcess = browsingContextGroup.processForSite(backForwardInheritedSite->site, backForwardInheritedSite->crossOriginIsolation))
            return { frameProcess->process(), nullptr, "Frame is navigating back/forward to a data: URL. Switching to process of the site recorded on the history entry."_s };
        return { processForSite(dataStore, isolatedProcessType, backForwardInheritedSite->site, mainFrameSite, lockdownMode, enhancedSecurity, pageConfiguration, backForwardInheritedSite->crossOriginIsolation), nullptr, "Frame is navigating back/forward to a data: URL. Using a new process for the site recorded on the history entry."_s };
    }

    if (siteIsolationEnabled && (targetURL.isAboutBlank() || targetURL.isAboutSrcDoc())) {
        if (backForwardInheritedSite) {
            if (RefPtr frameProcess = browsingContextGroup.processForSite(backForwardInheritedSite->site, backForwardInheritedSite->crossOriginIsolation))
                return { frameProcess->process(), nullptr, "Frame is navigating back/forward to about:blank or about:srcdoc. Switching to process of the site recorded on the history entry."_s };
        }

        RefPtr navigationOriginatorFrameInfo = navigation.originatingFrameInfo();
        RefPtr navigationOriginatorFrame = navigationOriginatorFrameInfo ? WebFrameProxy::webFrame(navigationOriginatorFrameInfo->frameInfoData().frameID) : nullptr;
        RefPtr originatorProcess = navigationOriginatorFrame ? &navigationOriginatorFrame->process() : nullptr;
        if (originatorProcess && !originatorProcess->wasTerminated()) {
            // The originator's process belongs to the browsing context group the navigation leaves. When the originator shares the
            // main frame's process, the web process enforces the opener policy against the document the navigation replaces.
            if (navigation.browsingContextGroupSwitchDecisionForEmptyDocument() != BrowsingContextGroupSwitchDecision::StayInGroup && originatorProcess != sourceProcess.ptr())
                return { createNewProcess(), nullptr, "Main frame is navigating to about:blank with an opener policy that requires a new browsing context group"_s };
            return { originatorProcess.releaseNonNull(), nullptr, "Frame is navigating to about:blank or about:srcdoc from a cross site origin. Switching to process that originated navigation."_s };
        }
    }

    // A data: URL document inherits the Document-Isolation-Policy of the document that started the navigation.
    // That document can be gone by now, but it ran in the process that asked for the navigation.
    if (siteIsolationEnabled && targetURL.protocolIsData() && !navigation.targetItem()) {
        bool targetProcessWillBeDocumentIsolationPolicy = sourceProcess->isDocumentIsolationPolicyProcess() && (frame.isMainFrame() || !sourceProcess->wasTerminated());
        if (navigation.originatingFrameInfo() && processInitiatingNavigation.isDocumentIsolationPolicyProcess() != targetProcessWillBeDocumentIsolationPolicy) {
            if (!frame.isMainFrame() && !processInitiatingNavigation.wasTerminated() && !processInitiatingNavigation.isInProcessCache())
                return { processInitiatingNavigation, nullptr, "Frame is navigating to a data: URL with the Document-Isolation-Policy of another process. Switching to process that originated navigation."_s };
            // The originator's process belongs to its own site, which a main frame can't join, and it can be gone by now. A child
            // frame then gets another process for that site, as a data: URL document has no site of its own.
            auto crossOriginIsolation = processInitiatingNavigation.isDocumentIsolationPolicyProcess() ? ProcessCrossOriginIsolation::DocumentIsolationPolicy : ProcessCrossOriginIsolation::None;
            auto& originatorSite = processInitiatingNavigation.site();
            auto site = !frame.isMainFrame() && originatorSite && !originatorSite->isEmpty() ? *originatorSite : targetSite;
            return { processForSite(dataStore, isolatedProcessType, site, mainFrameSite, lockdownMode, enhancedSecurity, pageConfiguration, crossOriginIsolation), nullptr, "Frame is navigating to a data: URL with the Document-Isolation-Policy of another process. Using a process with that policy."_s };
        }
    }

    // The frame stays in its terminated process until it loads somewhere else. The paths above can join
    // a live process, and every other navigation needs a new process.
    if (!frame.isMainFrame() && sourceProcess->wasTerminated())
        return { createNewProcess(), nullptr, "The frame's process has terminated"_s };

    // FIXME: We should support process swap when a window has been opened via window.open() without 'noopener'.
    // The issue is that the opener has a handle to the WindowProxy.
    //
    // We may allow a process swap to occur even when the window has an opener if the request came from the client
    // (e.g. a location bar navigation as opposed to a link click). If there's substitute data, then the response
    // may be a response generated by the engine, so consider those navigations as non-client-initiated.
    bool isRequestFromClientOrUserInput = navigation.isRequestFromClientOrUserInput() && !navigation.substituteData();
    if (navigation.openedByDOMWithOpener()
        && page.mainFrame() && (page.mainFrame()->opener() || page.mainFrame()->disownedOpener())
        && !(isRequestFromClientOrUserInput || siteIsolationEnabled))
        return { WTF::move(sourceProcess), nullptr, "Browsing context been opened by DOM without 'noopener'"_s };

    // FIXME: We should support process swap when a window has opened other windows via window.open.
    // Currently we only allow the swap if the user has performed some manual navigation action
    // (e.g. navigated via typing in the location bar).
    if (navigation.hasOpenedFrames()
        && page.hasOpenedPage()
        && !(isRequestFromClientOrUserInput || siteIsolationEnabled))
        return { WTF::move(sourceProcess), nullptr, "Browsing context has opened other windows"_s };

    if (auto targetBackForwardItemProcess = processForTargetBackForwardItem())
        return WTF::move(*targetBackForwardItemProcess);

    // If it is the first navigation in a DOM popup and there is no opener, then force a process swap no matter what since
    // popup windows are originally created in their opener's process.
    // However, if the navigation is same-site with the site the window was opened at, keep it in
    // the opener's process. If openerFrameIdentifier is set,
    // the page was originally opened with an opener but COOP severed it, so we should still swap processes.
    // Note that we currently do not process swap if the window popup has a name. In theory, we should be able to swap in this case too
    // but we would need to transfer over the name to the new process. At this point, it is not clear it is worth the extra complexity.
    if (page.openedByDOM() && !navigation.openedByDOMWithOpener() && !page.hasCommittedAnyProvisionalLoads() && frameInfo.frameName.isEmpty() && !targetURL.protocolIsBlob()) {
        bool isSameSiteWithOpener = false;
        if (!page.openerFrameIdentifier() && pageConfiguration->preferredProcessFromOpener())
            isSameSiteWithOpener = targetSite == pageConfiguration->openedSite();
        if (!isSameSiteWithOpener)
            return { createNewProcess(), nullptr, "Process swap because this is a first navigation in a DOM popup without opener"_s };
    }

    URL sourceURL;
    if (page.isPageOpenedByDOMShowingInitialEmptyDocument()) {
        if (RefPtr openerFrame = WebFrameProxy::webFrame(page.openerFrameIdentifier()))
            sourceURL = URL { openerFrame->url().protocolHostAndPort() };
    }
    if (sourceURL.isEmpty())
        sourceURL = pageSourceURL;

    if (sourceURL.isEmpty()) {
        if (RefPtr relatedPage = pageConfiguration->relatedPage()) {
            sourceURL = relatedPage->pageLoadState().url();
            WEBPROCESSPOOL_RELEASE_LOG(ProcessSwapping, "processForNavigationInternal: Using related page's URL as source URL for process swap decision (page=%p)", pageConfiguration->relatedPage());
        }
    }

    const bool treatAsSameOriginNavigation = [&targetURL, &sourceURL, siteIsolationEnabled] {
        if (siteIsolationEnabled) {
            if (targetURL.protocolIsAbout() && !SecurityPolicy::shouldInheritSecurityOriginFromOwner(targetURL))
                return false;
        }

        return targetURL.protocolIsAbout() || targetURL.protocolIsData()
            || (targetURL.protocolIsBlob() && sourceURL.isValid()
                && SecurityOrigin::create(targetURL)->isSameOriginAs(SecurityOrigin::create(sourceURL).get()));
    }();

    if (treatAsSameOriginNavigation)
        return { WTF::move(sourceProcess), nullptr, "The treatAsSameOriginNavigation flag is set"_s };

    // For non-HTTP(s) URLs, we only swap when navigating to a new scheme, unless processSwapsOnNavigationWithinSameNonHTTPFamilyProtocol is set.
    if (!m_configuration->processSwapsOnNavigationWithinSameNonHTTPFamilyProtocol() && !sourceURL.protocolIsInHTTPFamily() && sourceURL.protocol() == targetURL.protocol() && !siteIsolationEnabled)
        return { WTF::move(sourceProcess), nullptr, "Navigation within the same non-HTTP(s) protocol"_s };

    bool sourceURLIsInvalid = !sourceURL.isValid() || sourceURL.isEmpty();
    if (!siteIsolationEnabled && (sourceURLIsInvalid || !targetURL.isValid() || targetSite.domain().matches(sourceURL)))
        return { WTF::move(sourceProcess), nullptr, "Navigation is same-site"_s };

    bool sourceProcessSiteMatchesTarget = !sourceProcess->site() || sourceProcess->site().value() == targetSite || (sourceProcess->site()->isEmpty() && targetSite.isEmpty());
    if (siteIsolationEnabled && sourceProcessSiteMatchesTarget && (sourceURLIsInvalid || !targetURL.isValid() || targetSite.matches(sourceURL)))
        return { WTF::move(sourceProcess), nullptr, "Navigation is same-site"_s };

    if (sourceURL.protocolIsAbout()) {
        if (auto sourceSite = sourceProcess->site()) {
            if (!siteIsolationEnabled && sourceSite->domain().matches(targetURL))
                return { WTF::move(sourceProcess), nullptr, "Navigation is treated as same-site (matched domain)"_s };
            if (siteIsolationEnabled && sourceSite->matches(targetURL))
                return { WTF::move(sourceProcess), nullptr, "Navigation is treated as same-site (matched site)"_s };
        }

        const bool treatAsSameSiteForAboutNavigation = [&sourceProcess, &siteIsolationEnabled] {
            if (sourceProcess->hasCommittedAnyMeaningfulProvisionalLoads())
                return false;
            if (siteIsolationEnabled) {
                auto sourceSite = sourceProcess->site();
                if (sourceSite)
                    return sourceSite->isEmpty();
                return sourceSite.error() == WebProcessProxy::SiteState::NotYetSpecified;
            }

            return true;
        }();

        if (treatAsSameSiteForAboutNavigation)
            return { WTF::move(sourceProcess), nullptr, "Navigation is treated as same-site"_s };
    }

    auto reason = "Navigation is cross-site"_s;
    
    if (m_configuration->alwaysKeepAndReuseSwappedProcesses()) {
        LOG_WITH_STREAM(ProcessSwapping, stream << "(ProcessSwapping) Considering re-use of a previously cached process for domain "_s << targetSite.domain().string());

        if (RefPtr process = m_swappedProcessesPerRegistrableDomain.get(targetSite.domain())) {
            if (process->websiteDataStore() == dataStore.ptr() && process->state() != AuxiliaryProcessProxy::State::Terminated && process->crossOriginMode() == crossOriginMode) {
                LOG_WITH_STREAM(ProcessSwapping, stream << "(ProcessSwapping) Reusing a previously cached process with pid "_s << process->processID() << " to continue navigation to URL "_s << targetURL.string());

                return { process.releaseNonNull(), nullptr, reason };
            }
        }
    }

    if (frame.isMainFrame() && isolatedProcessType == WebProcessProxy::IsolatedProcessType::MainFrame && !navigation.targetItem() && crossOriginMode == CrossOriginMode::Shared && targetURL.protocolIsInHTTPFamily()) {
        Ref process = processForSite(dataStore, isolatedProcessType, targetSite, mainFrameSite, lockdownMode, enhancedSecurity, pageConfiguration, ProcessCrossOriginIsolation::None, std::nullopt, nullptr, SecurityOriginData::fromURL(targetURL));
        if (process->isCOOPCacheOriginUnconfirmed())
            reason = "Using cached COOP process for the target origin"_s;
        return { WTF::move(process), nullptr, reason };
    }

    return { createNewProcess(), nullptr, reason };
}

void WebProcessPool::addMockMediaDevice(const MockMediaDevice& device)
{
#if ENABLE(MEDIA_STREAM)
    MockRealtimeMediaSourceCenter::addDevice(device);
    sendToAllProcesses(Messages::WebProcess::AddMockMediaDevice { device });
#if ENABLE(GPU_PROCESS) && !USE(GSTREAMER)
    protect(ensureGPUProcess())->addMockMediaDevice(device);
#endif
#endif
}

void WebProcessPool::clearMockMediaDevices()
{
#if ENABLE(MEDIA_STREAM)
    MockRealtimeMediaSourceCenter::setDevices({ });
    sendToAllProcesses(Messages::WebProcess::ClearMockMediaDevices { });
#if ENABLE(GPU_PROCESS) && !USE(GSTREAMER)
    protect(ensureGPUProcess())->clearMockMediaDevices();
#endif
#endif
}

void WebProcessPool::removeMockMediaDevice(const String& persistentId)
{
#if ENABLE(MEDIA_STREAM)
    MockRealtimeMediaSourceCenter::removeDevice(persistentId);
    sendToAllProcesses(Messages::WebProcess::RemoveMockMediaDevice { persistentId });
#if ENABLE(GPU_PROCESS) && !USE(GSTREAMER)
    protect(ensureGPUProcess())->removeMockMediaDevice(persistentId);
#endif
#endif
}


void WebProcessPool::setMockMediaDeviceIsEphemeral(const String& persistentId, bool isEphemeral)
{
#if ENABLE(MEDIA_STREAM)
    MockRealtimeMediaSourceCenter::setDeviceIsEphemeral(persistentId, isEphemeral);
    sendToAllProcesses(Messages::WebProcess::SetMockMediaDeviceIsEphemeral { persistentId, isEphemeral });
#if ENABLE(GPU_PROCESS) && !USE(GSTREAMER)
    protect(ensureGPUProcess())->setMockMediaDeviceIsEphemeral(persistentId, isEphemeral);
#endif
#endif
}

void WebProcessPool::resetMockMediaDevices()
{
#if ENABLE(MEDIA_STREAM)
    MockRealtimeMediaSourceCenter::resetDevices();
    sendToAllProcesses(Messages::WebProcess::ResetMockMediaDevices { });
#if ENABLE(GPU_PROCESS) && !USE(GSTREAMER)
    protect(ensureGPUProcess())->resetMockMediaDevices();
#endif
#endif
}

void WebProcessPool::didCollectPrewarmInformation(const WebCore::RegistrableDomain& registrableDomain, const WebCore::PrewarmInformation& prewarmInformation)
{
    static const size_t maximumSizeToPreventUnlimitedGrowth = 100;
    if (m_prewarmInformationPerRegistrableDomain.size() == maximumSizeToPreventUnlimitedGrowth)
        m_prewarmInformationPerRegistrableDomain.remove(m_prewarmInformationPerRegistrableDomain.random());

    auto& value = m_prewarmInformationPerRegistrableDomain.ensure(registrableDomain, [] {
        return makeUnique<WebCore::PrewarmInformation>();
    }).iterator->value;

    *value = prewarmInformation;
}

void WebProcessPool::tryPrewarmWithDomainInformation(WebProcessProxy& process, const RegistrableDomain& registrableDomain)
{
    Borrow prewarmInformationPerRegistrableDomain { m_prewarmInformationPerRegistrableDomain };
    auto* prewarmInformation = prewarmInformationPerRegistrableDomain->get(registrableDomain);
    if (!prewarmInformation)
        return;
    process.send(Messages::WebProcess::PrewarmWithDomainInformation(*prewarmInformation), 0);
}

void WebProcessPool::clearCurrentModifierStateForTesting()
{
    sendToAllProcesses(Messages::WebProcess::ClearCurrentModifierStateForTesting());
}

void WebProcessPool::setDomainsWithUserInteraction(HashSet<WebCore::RegistrableDomain>&& domains)
{
    sendToAllProcesses(Messages::WebProcess::SetDomainsWithUserInteraction(domains));
    m_domainsWithUserInteraction = WTF::move(domains);
}

void WebProcessPool::setDomainsWithCrossPageStorageAccess(HashMap<TopFrameDomain, Vector<SubResourceDomain>>&& domains, CompletionHandler<void()>&& completionHandler)
{    
    Ref callbackAggregator = CallbackAggregator::create(WTF::move(completionHandler));

    for (Ref process : borrow(this->processes()).get())
        process->sendWithAsyncReply(Messages::WebProcess::SetDomainsWithCrossPageStorageAccess(domains), [callbackAggregator] { });

    for (auto& topDomain : borrow(domains).keys())
        m_domainsWithCrossPageStorageAccessQuirk.set(topDomain, domains.get(topDomain));
}

void WebProcessPool::seedResourceLoadStatisticsForTesting(const RegistrableDomain& firstPartyDomain, const RegistrableDomain& thirdPartyDomain, bool shouldScheduleNotification, CompletionHandler<void()>&& completionHandler)
{
    Ref callbackAggregator = CallbackAggregator::create(WTF::move(completionHandler));

    for (Ref process : borrow(this->processes()).get())
        process->sendWithAsyncReply(Messages::WebProcess::SeedResourceLoadStatisticsForTesting(firstPartyDomain, thirdPartyDomain, shouldScheduleNotification), [callbackAggregator] { });
}

void WebProcessPool::sendResourceLoadStatisticsDataImmediately(CompletionHandler<void()>&& completionHandler)
{
    auto callbackAggregator = CallbackAggregator::create(WTF::move(completionHandler));

    for (Ref process : borrow(this->processes()).get()) {
        // WebProcess already flushes outstanding stats to NetworkProcess on suspend, so there's no
        // need to resume a suspended process to force another flush.
        if (!process->pageCount() || process->throttler().isSuspended())
            continue;

        process->sendWithAsyncReply(Messages::WebProcess::SendResourceLoadStatisticsDataImmediately(), [callbackAggregator] { });
    }
}

WebProcessWithAudibleMediaToken WebProcessPool::webProcessWithAudibleMediaToken() const
{
    return m_webProcessWithAudibleMediaCounter.count();
}

void WebProcessPool::clearAudibleActivity()
{
    WEBPROCESSPOOL_RELEASE_LOG(ProcessSuspension, "clearAudibleActivity: The number of processes playing audible media is now zero. Releasing UI process assertion.");
    ASSERT(!m_webProcessWithAudibleMediaCounter.value());
    m_audibleMediaActivity = std::nullopt;
}

void WebProcessPool::updateAudibleMediaAssertions()
{
    if (!m_webProcessWithAudibleMediaCounter.value()) {
        WEBPROCESSPOOL_RELEASE_LOG(ProcessSuspension, "updateAudibleMediaAssertions: Starting timer to clear audible activity in %g seconds because we are no longer playing audio", audibleActivityClearDelay.seconds());
        // We clear the audible activity on a timer for 2 reasons:
        // 1. Media may start playing shortly after (e.g. switching from one track to another)
        // 2. It minimizes the risk of the GPUProcess getting suspended while shutting down the media stack.
        m_audibleActivityTimer.startOneShot(audibleActivityClearDelay);
        return;
    }

    m_audibleActivityTimer.stop();
    if (m_audibleMediaActivity)
        return;

    WEBPROCESSPOOL_RELEASE_LOG(ProcessSuspension, "updateAudibleMediaAssertions: The number of processes playing audible media is now greater than zero. Taking UI process assertion.");
#if PLATFORM(COCOA)
    bool shouldTakeUIProcessAssertion = WTF::processHasEntitlement("com.apple.runningboard.assertions.webkit"_s);
#else
    bool shouldTakeUIProcessAssertion = true;
#endif
    m_audibleMediaActivity = AudibleMediaActivity {
        shouldTakeUIProcessAssertion ?  RefPtr<ProcessAssertion> { ProcessAssertion::create(getCurrentProcessID(), "WebKit Media Playback"_s, ProcessAssertionType::MediaPlayback) } : nullptr
#if ENABLE(GPU_PROCESS)
        , gpuProcess() ? RefPtr<ProcessAssertion> { ProcessAssertion::create(*protect(gpuProcess()), "WebKit Media Playback"_s, ProcessAssertionType::MediaPlayback) } : nullptr
#endif
    };
}

WebProcessWithMediaStreamingToken WebProcessPool::webProcessWithMediaStreamingToken() const
{
    return m_webProcessWithMediaStreamingCounter.count();
}

void WebProcessPool::updateMediaStreamingActivity()
{
    if (!m_webProcessWithMediaStreamingCounter.value()) {
        WEBPROCESSPOOL_RELEASE_LOG(ProcessSuspension, "updateMediaStreamingActivity: The number of processes with media networking now zero. Notify network.");
        m_mediaStreamingActivity = false;
        notifyMediaStreamingActivity(false);
        return;
    }

    if (m_mediaStreamingActivity)
        return;

    WEBPROCESSPOOL_RELEASE_LOG(ProcessSuspension, "updateMediaStreamingActivity: The number of processes with media networking is now greater than zero. Notify network.");
    m_mediaStreamingActivity = true;
    notifyMediaStreamingActivity(true);
}

void WebProcessPool::notifyMediaStreamingActivity(bool activity)
{
    if (RefPtr networkProcess = NetworkProcessProxy::defaultNetworkProcess().get())
        networkProcess->notifyMediaStreamingActivity(activity);
}

void WebProcessPool::setUseSeparateServiceWorkerProcess(bool useSeparateServiceWorkerProcess)
{
    if (s_useSeparateServiceWorkerProcess == useSeparateServiceWorkerProcess)
        return;

    WEBPROCESSPOOL_RELEASE_LOG_STATIC(ServiceWorker, "setUseSeparateServiceWorkerProcess: (useSeparateServiceWorkerProcess=%d)", useSeparateServiceWorkerProcess);

    s_useSeparateServiceWorkerProcess = useSeparateServiceWorkerProcess;
    for (Ref processPool : allProcessPools())
        processPool->terminateServiceWorkers();
}

bool WebProcessPool::anyProcessPoolNeedsUIBackgroundAssertion()
{
    return std::ranges::any_of(WebProcessPool::allProcessPools(), [](auto& processPool) {
        return processPool->shouldTakeUIBackgroundAssertion();
    });
}

void WebProcessPool::forEachProcessForSession(PAL::SessionID sessionID, NOESCAPE const Function<void(WebProcessProxy&)>& apply)
{
    for (Ref process : borrow(m_processes)) {
        if (process->isPrewarmed() || process->sessionID() != sessionID)
            continue;
        apply(process);
    }
}

size_t WebProcessPool::serviceWorkerProxiesCount() const
{
    unsigned count = 0;
    remoteWorkerProcesses().forEach([&](auto& process) {
        if (process.isRunningServiceWorkers())
            ++count;
    });
    return count;
}

void WebProcessPool::isJITDisabledInAllRemoteWorkerProcesses(CompletionHandler<void(bool)>&& completionHandler) const
{
    class JITDisabledCallbackAggregator : public RefCounted<JITDisabledCallbackAggregator> {
    public:
        static auto create(CompletionHandler<void(bool)>&& callback) { return adoptRef(*new JITDisabledCallbackAggregator(WTF::move(callback))); }

        ~JITDisabledCallbackAggregator()
        {
            if (m_callback)
                m_callback(m_isJITDisabled);
        }

        NODELETE void setJITEnabled(bool isJITEnabled) { m_isJITDisabled &= !isJITEnabled; }

    private:
        explicit JITDisabledCallbackAggregator(CompletionHandler<void(bool)>&& callback)
            : m_callback(WTF::move(callback))
        { }

        CompletionHandler<void(bool)> m_callback;
        bool m_isJITDisabled { true };
    };

    Ref callbackAggregator = JITDisabledCallbackAggregator::create(WTF::move(completionHandler));
    remoteWorkerProcesses().forEach([&](auto& process) {
        process.sendWithAsyncReply(Messages::WebProcess::IsJITEnabled(), [callbackAggregator](bool isJITEnabled) {
            callbackAggregator->setJITEnabled(isJITEnabled);
        }, 0);
    });
}

bool WebProcessPool::hasServiceWorkerForegroundActivityForTesting() const
{
    return std::ranges::any_of(remoteWorkerProcesses(), [](auto& process) {
        return process.hasServiceWorkerForegroundActivityForTesting();
    });
}

bool WebProcessPool::hasServiceWorkerBackgroundActivityForTesting() const
{
    return std::ranges::any_of(remoteWorkerProcesses(), [](auto& process) {
        return process.hasServiceWorkerBackgroundActivityForTesting();
    });
}

#if !PLATFORM(COCOA)
void addLockdownModeObserver(LockdownModeObserver&)
{
}
void removeLockdownModeObserver(LockdownModeObserver&)
{
}
bool lockdownModeEnabledBySystem()
{
    return false;
}
void setLockdownModeEnabledGloballyForTesting(std::optional<bool>)
{
}
bool WebProcessPool::shouldEnableEnhancedSecurityByDefault(const WebPreferences& preferences) const
{
    return preferences.enhancedSecurityEnabledByDefault();
}
void WebProcessPool::setHasEnhancedSecurityDefaultOptOutEntitlementForTesting(std::optional<bool>)
{
}
void WebProcessPool::setIsSystemApplicationForTesting(bool)
{
}
#endif

#if PLATFORM(WIN) // FIXME: remove this line when this feature is enabled for playstation port.
#if ENABLE(REMOTE_INSPECTOR)
void WebProcessPool::setPagesControlledByAutomation(bool controlled)
{
    for (auto& process : m_processes) {
        for (auto& page : process->pages())
            page->setControlledByAutomation(controlled);
    }
}
#endif
#endif

#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)

void WebProcessPool::observeScriptTrackingPrivacyUpdatesIfNeeded()
{
    if (m_scriptTrackingPrivacyDataUpdateObserver)
        return;

    Ref controller = ScriptTrackingPrivacyController::sharedSingleton();
    lazyInitialize(m_scriptTrackingPrivacyDataUpdateObserver, controller->observeUpdates([weakThis = WeakPtr { *this }] {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        if (auto data = ScriptTrackingPrivacyController::sharedSingleton().cachedListData(); !data.isEmpty())
            protectedThis->sendToAllProcesses(Messages::WebProcess::UpdateScriptTrackingPrivacyFilter(WTF::move(data)));
    }));
    controller->initializeIfNeeded();
}

void WebProcessPool::observeConsistentQueryParameterFilteringQuirkUpdatesIfNeeded()
{
    if (m_consistentPrivacyQuirkDataUpdateObserver)
        return;

    Ref controller = ConsistentPrivacyQuirkController::sharedSingleton();
    lazyInitialize(m_consistentPrivacyQuirkDataUpdateObserver, controller->observeUpdates([weakThis = WeakPtr { *this }] {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        if (auto data = ConsistentPrivacyQuirkController::sharedSingleton().cachedListData(); !data.isEmpty())
            protectedThis->sendToAllProcesses(Messages::WebProcess::UpdateConsistentPrivacyQuirkFilter(WTF::move(data)));
    }));
    controller->initializeIfNeeded();
}

#endif // ENABLE(ADVANCED_PRIVACY_PROTECTIONS)

#if ENABLE(WEB_PROCESS_SUSPENSION_DELAY)

static ASCIILiteral systemMemoryPressureStatusDescription(SystemMemoryPressureStatus status)
{
    switch (status) {
    case SystemMemoryPressureStatus::Normal:
        return "normal"_s;
    case SystemMemoryPressureStatus::Warning:
        return "warning"_s;
    case SystemMemoryPressureStatus::Critical:
        return "critical"_s;
    default:
        return "unknown"_s;
    }
}

static SystemMemoryPressureStatus systemMemoryPressureStatus()
{
    int level = DISPATCH_MEMORYPRESSURE_NORMAL;
    size_t length = sizeof(level);
    sysctlbyname("kern.memorystatus_vm_pressure_level", &level, &length, nullptr, 0);

    switch (level) {
    case DISPATCH_MEMORYPRESSURE_WARN:
        return SystemMemoryPressureStatus::Warning;
    case DISPATCH_MEMORYPRESSURE_CRITICAL:
        return SystemMemoryPressureStatus::Critical;
    default:
        return SystemMemoryPressureStatus::Normal;
    }
}

static bool shouldSuspendAggressivelyBasedOnSystemMemoryPressureStatus(SystemMemoryPressureStatus status)
{
    static int threshold = []() {
        auto value = CFPreferencesGetAppIntegerValue(CFSTR("DebugWebProcessMemoryPressureThresholdForAggressiveSuspension"), kCFPreferencesCurrentApplication, nullptr);
        return value ? value : DISPATCH_MEMORYPRESSURE_WARN;
    }();

    if (status == SystemMemoryPressureStatus::Warning)
        return threshold <= DISPATCH_MEMORYPRESSURE_WARN;
    if (status == SystemMemoryPressureStatus::Critical)
        return threshold <= DISPATCH_MEMORYPRESSURE_CRITICAL;
    return false;
}

void WebProcessPool::checkMemoryPressureStatus()
{
    auto now = ApproximateTime::now();

    // Typically a WebContent process receiving a memory pressure notification would update this,
    // but double check in case no WebContent processes have run recently.
    auto status = systemMemoryPressureStatus();
    if (shouldSuspendAggressivelyBasedOnSystemMemoryPressureStatus(status)) {
        WEBPROCESSPOOL_RELEASE_LOG(MemoryPressure, "checkMemoryPressureStatus: System is at %" PUBLIC_LOG_STRING " memory pressure level. WebContent processes will continue suspending aggressively.", systemMemoryPressureStatusDescription(status));
        m_lastMemoryPressureStatusTime = now;
    }

    auto intervalSinceLastMemoryPressureEvent = now - m_lastMemoryPressureStatusTime;

    if (intervalSinceLastMemoryPressureEvent >= memoryPressureCheckInterval()) {
        WEBPROCESSPOOL_RELEASE_LOG(MemoryPressure, "checkMemoryPressureStatus: System has not been under memory pressure for a long period of time. WebContent processes will suspend normally.");
        updateWebProcessSuspensionDelay();
        return;
    }

    m_checkMemoryPressureStatusTimer.startOneShot(memoryPressureCheckInterval() - intervalSinceLastMemoryPressureEvent);
}

Seconds WebProcessPool::defaultWebProcessSuspensionDelay()
{
    static Seconds delay = []() {
        auto value = CFPreferencesGetAppIntegerValue(CFSTR("DebugWebProcessSuspensionDelay"), kCFPreferencesCurrentApplication, nullptr);
        return value > 0 ? Seconds(value) : 4_min;
    }();
    return delay;
}

Seconds WebProcessPool::webProcessSuspensionDelay() const
{
    static Seconds fastSuspensionDelay = []() {
        auto value = CFPreferencesGetAppIntegerValue(CFSTR("DebugWebProcessFastSuspensionDelay"), kCFPreferencesCurrentApplication, nullptr);
        return value > 0 ? Seconds(value) : 10_s;
    }();

    if (!m_configuration->suspendsWebProcessesAggressivelyOnMemoryPressure())
        return defaultWebProcessSuspensionDelay();

    // The system has been under critical memory pressure recently, so suspend processes faster than normal.
    if (ApproximateTime::now() < m_lastMemoryPressureStatusTime + memoryPressureCheckInterval())
        return fastSuspensionDelay;

    return defaultWebProcessSuspensionDelay();
}

void WebProcessPool::memoryPressureStatusChangedForProcess(WebProcessProxy& process, SystemMemoryPressureStatus)
{
    // Read the most up-to-date status from the kernel to make sure this isn't a stale event from a
    // suspended process that just resumed.
    SystemMemoryPressureStatus status = systemMemoryPressureStatus();

    if (status == SystemMemoryPressureStatus::Critical && process.isRunningServiceWorkers()) {
        RefPtr store = process.websiteDataStore();
        RefPtr networkProcess = store ? store->networkProcessIfExists() : nullptr;
        if (networkProcess)
            networkProcess->terminateIdleServiceWorkers(process.coreProcessIdentifier(), [activity = protect(process.throttler())->backgroundActivity("Idle service worker processing"_s)] { });
    }

    if (!m_configuration->suspendsWebProcessesAggressivelyOnMemoryPressure() || !shouldSuspendAggressivelyBasedOnSystemMemoryPressureStatus(status))
        return;

    m_lastMemoryPressureStatusTime = ApproximateTime::now();

    // Immediately tell this process to update its suspension delay, which might cause it to suspend
    // and help relieve the pressure.
    process.updateWebProcessSuspensionDelay();

    if (m_checkMemoryPressureStatusTimer.isActive())
        return;
    m_checkMemoryPressureStatusTimer.startOneShot(memoryPressureCheckInterval());

    WEBPROCESSPOOL_RELEASE_LOG(MemoryPressure, "memoryPressureStatusChangedForProcess: System is at %" PUBLIC_LOG_STRING " memory pressure level. WebContent processes will suspend aggressively.", systemMemoryPressureStatusDescription(status));
    updateWebProcessSuspensionDelay();
}

void WebProcessPool::updateWebProcessSuspensionDelay()
{
    WeakHashSet<WebPageProxy> pages;
    for (Ref process : borrow(processes()).get()) {
        for (Ref page : process->mainPages()) {
            if (page->hasRecentlyVisibleActivity())
                pages.add(page);
        }
    }

    updateWebProcessSuspensionDelayWithPacing(WTF::move(pages));
}

void WebProcessPool::updateWebProcessSuspensionDelayWithPacing(WeakHashSet<WebPageProxy>&& pages)
{
    RefPtr page = pages.takeAny();
    if (!page)
        return;

    page->updateWebProcessSuspensionDelay();

    // Updating the timeout can make all processes of the page suspend, which then triggers other
    // operations (like full GC and cache clearing) that can be expensive. We pace these state
    // changes to reduce the likelihood of CPU or swap storms.
    static constexpr Seconds intervalBetweenUpdates { 500_ms };
    WorkQueue::mainSingleton().dispatchAfter(intervalBetweenUpdates, [weakThis = WeakPtr { *this }, pages = WTF::move(pages)] mutable {
        if (RefPtr protectedThis = weakThis)
            protectedThis->updateWebProcessSuspensionDelayWithPacing(WTF::move(pages));
    });
}

#endif // ENABLE(WEB_PROCESS_SUSPENSION_DELAY)

bool WebProcessPool::shouldAvoidIdleProcessesDueToMemoryPressure()
{
    auto& memoryPressureHandler = MemoryPressureHandler::singleton();
    if (memoryPressureHandler.isUnderMemoryPressure())
        return true;

#if ENABLE(WEB_PROCESS_SUSPENSION_DELAY)
    // Memory warnings kill idle processes, so don't launch or keep them while the system is at the warning level.
    // Ask the kernel for the level, since MemoryPressureHandler stops listening for a while after each event and can
    // miss the system going back to normal.
    return memoryPressureHandler.isSimulatingMemoryWarning() || systemMemoryPressureStatus() != SystemMemoryPressureStatus::Normal;
#else
    return false;
#endif
}

#if ENABLE(CONTENT_EXTENSIONS)

constexpr static Seconds resourceMonitorRuleListCheckInterval = 24_h;

WebCompiledContentRuleList* WebProcessPool::cachedResourceMonitorRuleList(bool forTesting)
{
    if (m_resourceMonitorRuleListCache)
        return m_resourceMonitorRuleListCache.get();

    if (forTesting) {
        setResourceMonitorURLsForTesting(platformResourceMonitorRuleListSourceForTesting(), [] { });
        return nullptr;
    }

    loadOrUpdateResourceMonitorRuleList();
    return nullptr;
}

void WebProcessPool::loadOrUpdateResourceMonitorRuleList()
{
    if (m_resourceMonitorRuleListLoading || m_resourceMonitorRuleListFailed)
        return;

    WEBPROCESSPOOL_RELEASE_LOG(ResourceMonitoring, "loadOrUpdateResourceMonitorRuleList: rule list is requested");

    m_resourceMonitorRuleListLoading = true;

    void* savedRuleList = reinterpret_cast<void*>(m_resourceMonitorRuleListCache.get());
    platformLoadResourceMonitorRuleList([weakThis = WeakPtr { *this }, savedRuleList](RefPtr<WebCompiledContentRuleList> ruleList) {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        protectedThis->m_resourceMonitorRuleListLoading = false;

        if (!ruleList) {
            protectedThis->m_resourceMonitorRuleListFailed = true;
            return;
        }

        // Check somebody already updates the list or not.
        if (savedRuleList != protectedThis->m_resourceMonitorRuleListCache.get())
            return;

        protectedThis->m_resourceMonitorRuleListCache = ruleList;

        if (!protectedThis->m_resourceMonitorRuleListRefreshTimer.isActive()) {
            auto interval = resourceMonitorRuleListCheckInterval + Seconds::fromHours(cryptographicallyRandomUnitInterval());
            protectedThis->m_resourceMonitorRuleListRefreshTimer.startOneShot(interval);
        }

        if (protectedThis->m_processes.isEmpty())
            return;

        for (Ref process : borrow(protectedThis->m_processes))
            process->setResourceMonitorRuleListsIfRequired(protect(ruleList));
    });
}

void WebProcessPool::setResourceMonitorURLsForTesting(const String& rulesText, CompletionHandler<void()>&& completionHandler)
{
    auto callbackAggregator = CallbackAggregator::create(WTF::move(completionHandler));

    platformCompileResourceMonitorRuleList(rulesText, [weakThis = WeakPtr { *this }, callbackAggregator](auto ruleList) {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis || !ruleList)
            return;

        protectedThis->m_resourceMonitorRuleListCache = ruleList;
        protectedThis->m_resourceMonitorRuleListRefreshTimer.stop();

        if (protectedThis->m_processes.isEmpty())
            return;

        for (Ref process : borrow(protectedThis->m_processes))
            process->setResourceMonitorRuleLists(protect(ruleList), [callbackAggregator] { });
    });
}

#if !PLATFORM(COCOA)
void WebProcessPool::platformLoadResourceMonitorRuleList(CompletionHandler<void(RefPtr<WebCompiledContentRuleList>)>&& completionHandler)
{
    notImplemented();
    completionHandler(nullptr);
}

void WebProcessPool::platformCompileResourceMonitorRuleList(const String& rulesText, CompletionHandler<void(RefPtr<WebCompiledContentRuleList>)>&& completionHandler)
{
    notImplemented();
    completionHandler(nullptr);
}

String WebProcessPool::platformResourceMonitorRuleListSourceForTesting()
{
    notImplemented();
    return "[]"_s;
}

#endif

#endif

#if ENABLE(INITIALIZE_ACCESSIBILITY_ON_DEMAND)
void WebProcessPool::initializeAccessibilityIfNecessary()
{
    RELEASE_LOG(Process, "WebProcessPool::initializeAccessibility");
    if (m_hasReceivedAXRequestInUIProcess)
        return;

    for (auto& process : borrow(m_processes)) {
        auto handleArray = SandboxExtension::createHandlesForMachLookup({ }, process->auditToken(), SandboxExtension::MachBootstrapOptions::EnableMachBootstrap);
        process->send(Messages::WebProcess::InitializeAccessibility(WTF::move(handleArray)), 0);
    }

    m_hasReceivedAXRequestInUIProcess = true;
}
#endif

} // namespace WebKit
