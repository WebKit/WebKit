/*
 * Copyright (C) 2009-2025 Apple Inc. All rights reserved.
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
#include "WebProcess.h"

#include "APIFrameHandle.h"
#include "APIPageHandle.h"
#include "AudioMediaStreamTrackRendererInternalUnitManager.h"
#include "AuxiliaryProcessMessages.h"
#include "EventDispatcher.h"
#include "InjectedBundle.h"
#include "LibWebRTCNetwork.h"
#include "Logging.h"
#include "MessageSenderInlines.h"
#include "ModelProcessModelPlayerManager.h"
#include "NetworkConnectionToWebProcessMessages.h"
#include "NetworkProcessConnection.h"
#include "NetworkProcessConnectionInfo.h"
#include "NetworkSession.h"
#include "NotificationManagerMessageHandlerMessages.h"
#include "RemoteAudioHardwareListener.h"
#include "RemoteAudioSession.h"
#include "RemoteLegacyCDMFactory.h"
#include "RemoteMediaEngineConfigurationFactory.h"
#include "RemoteMediaSessionManagerProxyMessages.h"
#include "RemoteRemoteCommandListener.h"
#include "RemoteWebLockRegistry.h"
#include "RemoteWorkerType.h"
#include "SpeechRecognitionRealtimeMediaSourceManager.h"
#include "StorageAreaMap.h"
#include "UserData.h"
#include "WebAutomationSessionProxy.h"
#include "WebBadgeClient.h"
#include "WebBroadcastChannelRegistry.h"
#include "WebCacheStorageProvider.h"
#include "WebChromeClient.h"
#include "WebCookieJar.h"
#include "WebExtensionMatchPattern.h"
#include "WebFileSystemStorageConnection.h"
#include "WebFrame.h"
#include "WebFrameMessages.h"
#include "WebGamepadProvider.h"
#include "WebGeolocationManager.h"
#include "WebIDBConnectionToServer.h"
#include "WebLoaderStrategy.h"
#include "WebMediaKeyStorageManager.h"
#include "WebMediaStrategy.h"
#include "WebMemorySampler.h"
#include "WebMessagePortChannelProvider.h"
#include "WebNotificationManager.h"
#include "WebPage.h"
#include "WebPageCreationParameters.h"
#include "WebPageGroupProxy.h"
#include "WebPageInlines.h"
#include "WebPageProxy.h"
#include "WebPageProxyMessages.h"
#include "WebPaymentCoordinator.h"
#include "WebPermissionController.h"
#include "WebPlatformStrategies.h"
#include "WebPreferencesKeys.h"
#include "WebPreferencesStore.h"
#include "WebProcessCreationParameters.h"
#if ENABLE(OFFSCREEN_CANVAS) && ENABLE(GPU_PROCESS)
#include <WebCore/PlaceholderRenderingContextSource.h>
#endif
#if ENABLE(GPU_PROCESS)
#include "RemoteImageBufferProxy.h"
#endif
#include <WebCore/ImageBuffer.h>
#include "WebProcessDataStoreParameters.h"
#include "WebProcessMessages.h"
#include "WebProcessProxyMessages.h"
#include "WebResourceLoadObserver.h"
#include "WebSWClientConnection.h"
#include "WebSWContextManagerConnection.h"
#include "WebSWContextManagerConnectionMessages.h"
#include "WebServiceWorkerProvider.h"
#include "WebSharedWorkerContextManagerConnection.h"
#include "WebSharedWorkerContextManagerConnectionMessages.h"
#include "WebSharedWorkerProvider.h"
#include "WebStorageNamespaceProvider.h"
#include "WebTransportSession.h"
#include "WebUserContentController.h"
#include "WebsiteData.h"
#include "WebsiteDataStoreParameters.h"
#include "WebsiteDataType.h"
#include <JavaScriptCore/IdentifiersFactory.h>
#include <JavaScriptCore/JSLock.h>
#include <JavaScriptCore/MemoryStatistics.h>
#include <JavaScriptCore/WasmFaultSignalHandler.h>
#include <WebCore/AXObjectCache.h>
#include <WebCore/AuthenticationChallenge.h>
#include <WebCore/BackForwardCache.h>
#include <WebCore/CPUMonitor.h>
#include <WebCore/ClientOrigin.h>
#include <WebCore/CommonVM.h>
#include <WebCore/CrossOriginPreflightResultCache.h>
#include <WebCore/DNS.h>
#include <WebCore/DatabaseManager.h>
#include <WebCore/DatabaseTracker.h>
#include <WebCore/DeprecatedGlobalSettings.h>
#include <WebCore/DiagnosticLoggingClient.h>
#include <WebCore/DiagnosticLoggingKeys.h>
#include <WebCore/Font.h>
#include <WebCore/FontCache.h>
#include <WebCore/FontCascade.h>
#include <WebCore/FrameLoader.h>
#include <WebCore/GarbageCollectionController.h>
#include <WebCore/GlyphPage.h>
#include <WebCore/HTMLMediaElement.h>
#include <WebCore/LegacySchemeRegistry.h>
#include <WebCore/LocalDOMWindow.h>
#include <WebCore/LocalFrame.h>
#include <WebCore/MemoryCache.h>
#include <WebCore/MemoryRelease.h>
#include <WebCore/MessagePort.h>
#include <WebCore/MockRealtimeMediaSourceCenter.h>
#include <WebCore/NavigatorGamepad.h>
#include <WebCore/Notification.h>
#include <WebCore/Page.h>
#include <WebCore/PageGroup.h>
#include <WebCore/PermissionController.h>
#include <WebCore/PlatformKeyboardEvent.h>
#include <WebCore/PlatformMediaEngineConfigurationFactory.h>
#include <WebCore/PlatformMediaSession.h>
#include <WebCore/ProcessIdentifier.h>
#include <WebCore/ProcessWarming.h>
#include <WebCore/QuirkTable.h>
#include <WebCore/Quirks.h>
#include <WebCore/RegistrableDomain.h>
#include <WebCore/RemoteCommandListener.h>
#include <WebCore/RenderTreeAsText.h>
#include <WebCore/ResourceLoadStatistics.h>
#include <WebCore/ScriptController.h>
#include <WebCore/ScriptExecutionContext.h>
#include <WebCore/SecurityOrigin.h>
#include <WebCore/ServiceWorkerContextData.h>
#include <WebCore/Settings.h>
#include <WebCore/SharedWorkerContextManager.h>
#include <WebCore/SharedWorkerThreadProxy.h>
#include <WebCore/StorageNamespaceProvider.h>
#include <WebCore/ThirdPartyCookieBlockingMode.h>
#include <WebCore/UserGestureIndicator.h>
#include <WebCore/VideoDecoder.h>
#include <WebCore/WebKitJSHandle.h>
#include <WebCore/WorkerGlobalScope.h>
#include <algorithm>
#include <pal/Logging.h>
#include <wtf/Borrow.h>
#include <wtf/CallbackAggregator.h>
#include <wtf/CoroutineUtilities.h>
#include <wtf/DateMath.h>
#include <wtf/Language.h>
#include <wtf/ProcessPrivilege.h>
#include <wtf/RunLoop.h>
#include <wtf/RuntimeApplicationChecks.h>
#include <wtf/SystemTracing.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/URLParser.h>
#include <wtf/WTFProcess.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringHash.h>
#include <wtf/text/TextStream.h>


#if !OS(WINDOWS)
#include <unistd.h>
#endif

#if ENABLE(MEDIA_STREAM)
#include "UserMediaCaptureManager.h"
#endif

#if USE(CG)
#include <WebCore/ImageDecoderCG.h>
#endif

#if HAVE(DISPLAY_LINK)
#include <WebCore/DisplayRefreshMonitorManager.h>
#endif

#if ENABLE(NOTIFICATIONS)
#include "WebNotificationManager.h"
#endif

#if ENABLE(GPU_PROCESS)
#include "GPUConnectionToWebProcessMessages.h"
#include "GPUProcessConnection.h"
#include "RemoteRenderingBackendProxy.h"
#endif

#if ENABLE(MODEL_PROCESS)
#include "ModelConnectionToWebProcessMessages.h"
#include "ModelProcessConnection.h"
#include "ModelProcessConnectionParameters.h"
#endif

#if ENABLE(REMOTE_INSPECTOR)
#include <JavaScriptCore/RemoteInspector.h>
#endif

#if ENABLE(WEBASSEMBLY_DEBUGGER) && ENABLE(REMOTE_INSPECTOR)
#include <JavaScriptCore/WasmDebugServer.h>
#endif

#if ENABLE(GPU_PROCESS) && ENABLE(VIDEO)
#include "RemoteMediaPlayerManager.h"
#endif

#if ENABLE(GPU_PROCESS) && HAVE(AVASSETREADER)
#include "RemoteImageDecoderAVFManager.h"
#endif

#if USE(LIBWEBRTC) && PLATFORM(COCOA) && ENABLE(GPU_PROCESS)
#include "LibWebRTCCodecs.h"
#endif

#if ENABLE(ENCRYPTED_MEDIA)
#include "RemoteCDMFactory.h"
#endif

#if PLATFORM(IOS_FAMILY)
#include "RemoteMediaSessionHelper.h"
#endif

#if ENABLE(ROUTING_ARBITRATION)
#include "AudioSessionRoutingArbitrator.h"
#endif

#if ENABLE(GPU_PROCESS) && HAVE(AVASSETREADER)
#include "RemoteImageDecoderAVF.h"
#include <WebCore/ImageDecoder.h>
#endif

#if PLATFORM(COCOA)
#include <WebCore/SystemBattery.h>
#include <WebCore/VP9UtilitiesCocoa.h>
#endif

#if HAVE(LOCKDOWN_MODE_PDF_ADDITIONS)
#include <pal/spi/cg/CoreGraphicsSPI.h>
#endif

#if OS(LINUX)
#include <wtf/linux/HighPriorityThreads.h>
#endif

#if ENABLE(CONTENT_FILTERING)
#include "WebMockContentFilterManager.h"
#endif

#if ENABLE(CONTENT_EXTENSIONS)
#include "WebCompiledContentRuleList.h"
#include <WebCore/ResourceMonitorChecker.h>
#endif

#if HAVE(LSDATABASECONTEXT)
#include "LaunchServicesDatabaseManager.h"
#endif

#if ENABLE(LOCKDOWN_MODE_API)
#import <pal/cocoa/LockdownModeCocoa.h>
#endif

#if PLATFORM(COCOA)
#import <pal/cocoa/EnhancedSecurityCocoa.h>
#endif

#if PLATFORM(MAC)
#import <WebCore/LocalDefaultSystemAppearance.h>
#import <wtf/spi/darwin/SandboxSPI.h>
#endif

#if ENABLE(GPU_PROCESS) && ENABLE(WEBGL) && USE(COORDINATED_GRAPHICS) && USE(GBM)
#include <WebCore/GraphicsContextGLGBM.h>
#endif

#undef WEBPROCESS_RELEASE_LOG
#define RELEASE_LOG_SESSION_ID (m_sessionID ? m_sessionID->toUInt64() : 0)
#if RELEASE_LOG_DISABLED
#define WEBPROCESS_RELEASE_LOG(channel, fmt, ...) UNUSED_VARIABLE(this)
#define WEBPROCESS_RELEASE_LOG_FORWARDABLE(channel, fmt, ...) UNUSED_VARIABLE(this)
#define WEBPROCESS_RELEASE_LOG_ERROR(channel, fmt, ...) UNUSED_VARIABLE(this)
#else
#define WEBPROCESS_RELEASE_LOG(channel, fmt, ...) RELEASE_LOG(channel, "%p - [sessionID=%" PRIu64 "] WebProcess::" fmt, this, RELEASE_LOG_SESSION_ID, ##__VA_ARGS__)
#define WEBPROCESS_RELEASE_LOG_FORWARDABLE(channel, fmt, ...) RELEASE_LOG_FORWARDABLE(channel, fmt, RELEASE_LOG_SESSION_ID, ##__VA_ARGS__)
#define WEBPROCESS_RELEASE_LOG_ERROR(channel, fmt, ...) RELEASE_LOG_ERROR(channel, "%p - [sessionID=%" PRIu64 "] WebProcess::" fmt, this, RELEASE_LOG_SESSION_ID, ##__VA_ARGS__)
#endif

// This should be greater than tileRevalidationTimeout in TileController.
static const Seconds nonVisibleProcessEarlyMemoryCleanupDelay { 10_s };

#if ENABLE(NON_VISIBLE_WEBPROCESS_MEMORY_CLEANUP_TIMER)
// This should be long enough to support a workload where a user is actively switching between multiple tabs,
// since our memory cleanup routine could potentially delete a good amount of JIT code.
static const Seconds nonVisibleProcessMemoryCleanupDelay { 120_s };
#endif

namespace WebKit {
using namespace WebCore;

WTF_MAKE_TZONE_ALLOCATED_IMPL(WebProcess);

#if !PLATFORM(GTK) && !PLATFORM(WPE)
[[noreturn]] static void callExit(IPC::Connection*)
{
    terminateProcess(EXIT_SUCCESS);
}
#endif

#if PLATFORM(GTK) || PLATFORM(WPE)
static void crashAfter10Seconds(IPC::Connection*)
{
    // If the connection has been closed and we haven't responded in the main thread for 10 seconds the process will exit forcibly.
    static const auto watchdogDelay = 10_s;
    WorkQueue::create("WebKit.WebProcess.WatchDogQueue"_s)->dispatchAfter(watchdogDelay, [] {
        // We use g_error() here to cause a crash and allow debugging this unexpected late exit.
        g_error("WebProcess didn't exit as expected after the UI process connection was closed");
    });
}
#endif

WebProcess& WebProcess::singleton()
{
    static NeverDestroyed<Ref<WebProcess>> process = adoptRef(*new WebProcess);
    return process.get().get();
}

WebNotificationManager& WebProcess::notificationManager() LIFETIME_BOUND
{
    return *supplement<WebNotificationManager>();
}

WebGeolocationManager& WebProcess::geolocationManager() LIFETIME_BOUND
{
    return *supplement<WebGeolocationManager>();
}

#if ENABLE(MEDIA_STREAM)
UserMediaCaptureManager& WebProcess::userMediaCaptureManager() LIFETIME_BOUND
{
    return *supplement<UserMediaCaptureManager>();
}
#endif

WebProcess::WebProcess()
    : m_eventDispatcher(*this)
#if ENABLE(UI_SIDE_COMPOSITING)
    , m_viewUpdateDispatcher(*this)
#endif
    , m_webInspectorInterruptDispatcher(*this)
#if PLATFORM(GTK) || PLATFORM(WPE)
    , m_memoryPressureDispatcher(*this)
#endif
#if ENABLE(WEBASSEMBLY_DEBUGGER) && ENABLE(REMOTE_INSPECTOR)
    , m_wasmDebuggerDispatcher(*this)
#endif
    , m_webLoaderStrategy(makeUniqueRefWithoutRefCountedCheck<WebLoaderStrategy>(*this))
#if PLATFORM(COCOA) && USE(LIBWEBRTC) && ENABLE(WEB_CODECS)
    , m_remoteVideoCodecFactory(*this)
#endif
#if ENABLE(MODEL_PROCESS)
    , m_modelProcessModelPlayerManager(ModelProcessModelPlayerManager::create())
#endif
    , m_cacheStorageProvider(WebCacheStorageProvider::create())
    , m_badgeClient(WebBadgeClient::create())
#if ENABLE(GPU_PROCESS) && ENABLE(VIDEO)
    , m_remoteMediaPlayerManager(RemoteMediaPlayerManager::create())
#endif
#if ENABLE(GPU_PROCESS) && HAVE(AVASSETREADER)
    , m_remoteImageDecoderAVFManager(RemoteImageDecoderAVFManager::create())
#endif
    , m_broadcastChannelRegistry(WebBroadcastChannelRegistry::create())
    , m_cookieJar(WebCookieJar::create())
    , m_dnsPrefetchHystereris([weakThis = WeakPtr { *this }](PAL::HysteresisState state) {
        if (RefPtr protectedThis = weakThis; protectedThis && state == PAL::HysteresisState::Stopped)
            protectedThis->m_dnsPrefetchedHosts.clear();
    })
#if ENABLE(NON_VISIBLE_WEBPROCESS_MEMORY_CLEANUP_TIMER)
    , m_nonVisibleProcessMemoryCleanupTimer(*this, &WebProcess::nonVisibleProcessMemoryCleanupTimerFired)
#endif
{
    // Initialize our platform strategies.
    WebPlatformStrategies::initialize();

    // FIXME: This should moved to where WebProcess::initialize is called,
    // so that ports have a chance to customize, and ifdefs in this file are
    // limited.
    addSupplementWithoutRefCountedCheck<WebGeolocationManager>();

#if ENABLE(NOTIFICATIONS)
    addSupplementWithoutRefCountedCheck<WebNotificationManager>();
#endif

#if ENABLE(LEGACY_ENCRYPTED_MEDIA)
    addSupplement<WebMediaKeyStorageManager>();
#endif

#if PLATFORM(COCOA) && ENABLE(MEDIA_STREAM)
    addSupplementWithoutRefCountedCheck<UserMediaCaptureManager>();
#endif

#if ENABLE(GPU_PROCESS) && ENABLE(ENCRYPTED_MEDIA)
    addSupplementWithoutRefCountedCheck<RemoteCDMFactory>();
#endif

#if ENABLE(GPU_PROCESS) && ENABLE(LEGACY_ENCRYPTED_MEDIA)
    addSupplementWithoutRefCountedCheck<RemoteLegacyCDMFactory>();
#endif

#if ENABLE(GPU_PROCESS)
    addSupplementWithoutRefCountedCheck<RemoteMediaEngineConfigurationFactory>();
#endif

    Gigacage::forbidDisablingPrimitiveGigacage();

#if ENABLE(CONTENT_FILTERING)
    WebMockContentFilterManager::singleton().startObservingSettings();
#endif

    WebCore::WebLockRegistry::setSharedRegistry(RemoteWebLockRegistry::create(*this));
    WebCore::PermissionController::setSharedController(WebPermissionController::create(*this));

    WebCore::AXObjectCache::setSyncModeToOtherProcessesCallback([](WebCore::AccessibilityMode mode) {
        WebProcess::singleton().send(Messages::WebProcessProxy::AccessibilityModeDidChange(mode), 0);
    });
}

WebProcess::~WebProcess()
{
    ASSERT_NOT_REACHED();
}

const IPC::MessageTable& WebProcess::messageTable() const
{
    return IPC::completeMessageTable();
}

void WebProcess::initializeProcess(const AuxiliaryProcessInitializationParameters& parameters)
{
    m_isLockdownModeEnabled = parameters.extraInitializationData.get<HashTranslatorASCIILiteral>("enable-lockdown-mode"_s) == "1"_s;
    m_isEnhancedSecurityEnabled = parameters.extraInitializationData.get<HashTranslatorASCIILiteral>("enable-enhanced-security"_s) == "1"_s;

    WTF::setProcessPrivileges({ });

    {
        JSC::Options::AllowUnfinalizedAccessScope scope;
        JSC::Options::allowNonSPTagging() = false;
        JSC::Options::notifyOptionsChanged();
    }

    MessagePortChannelProvider::setSharedProvider(WebMessagePortChannelProvider::singleton());

    platformInitializeProcess(parameters);
    updateCPULimit();

    Inspector::IdentifiersFactory::setIdentifierPrefix(String::number(parameters.processIdentifier->toUInt64()));
}

void WebProcess::initializeConnection(IPC::Connection* connection)
{
    AuxiliaryProcess::initializeConnection(connection);

// Do not call exit in background queue for GTK and WPE because we need to ensure
// resources like EGL displays are released in the main thread before exiting.
// Unless the main thread doesn't exit after 10 senconds to avoid leaking the process.
#if PLATFORM(GTK) || PLATFORM(WPE)
    IPC::Connection::DidCloseOnConnectionWorkQueueCallback callExitCallback = crashAfter10Seconds;
#else
    // We call _exit() directly from the background queue in case the main thread is unresponsive
    // and AuxiliaryProcess::didClose() does not get called.
    IPC::Connection::DidCloseOnConnectionWorkQueueCallback callExitCallback = callExit;
#endif
    connection->setDidCloseOnConnectionWorkQueueCallback(callExitCallback);

#if !PLATFORM(GTK) && !PLATFORM(WPE) && !ENABLE(IPC_TESTING_API)
    connection->setShouldExitOnSyncMessageSendFailure(true);
#endif

    protect(eventDispatcher())->initializeConnection(*connection);
#if ENABLE(UI_SIDE_COMPOSITING)
    Ref { m_viewUpdateDispatcher }->initializeConnection(*connection);
#endif

    protect(m_webInspectorInterruptDispatcher)->initializeConnection(*connection);
#if PLATFORM(GTK) || PLATFORM(WPE)
    protect(m_memoryPressureDispatcher)->initializeConnection(*connection);
#endif
#if ENABLE(WEBASSEMBLY_DEBUGGER) && ENABLE(REMOTE_INSPECTOR)
    protect(m_wasmDebuggerDispatcher)->initializeConnection(*connection);
#endif

    for (auto& supplement : borrow(m_supplements).values())
        supplement->initializeConnection(connection);
}

static void scheduleLogMemoryStatistics(LogMemoryStatisticsReason reason)
{
    // Log stats in the next turn of the run loop so that it runs after the low memory handler.
    RunLoop::mainSingleton().dispatch([reason] {
        WebCore::logMemoryStatistics(reason);
    });
}

void WebProcess::initializeWebProcess(WebProcessCreationParameters&& parameters, CompletionHandler<void(ProcessIdentity)>&& completionHandler)
{
    TraceScope traceScope(InitializeWebProcessStart, InitializeWebProcessEnd);
    // Reply immediately so that the identity is available as soon as possible.
    completionHandler(ProcessIdentity { ProcessIdentity::CurrentProcess });

    ASSERT(m_pageMap.isEmpty());

    m_isPrintProcess = parameters.isPrintProcess;

    if (parameters.websiteDataStoreParameters)
        setWebsiteDataStoreParameters(WTF::move(*parameters.websiteDataStoreParameters));

    setLegacyPresentingApplicationPID(parameters.presentingApplicationPID);

#if ENABLE(OFFSCREEN_CANVAS) && ENABLE(GPU_PROCESS)
    WebCore::PlaceholderRenderingContextSource::setPlaceholderLifetimeHandlers([](WebCore::PlaceholderRenderingContextIdentifier identifier) {
        WebProcess::singleton().send(Messages::WebProcessProxy::OffscreenCanvasPlaceholderCreated(identifier), 0);
    }, [](WebCore::PlaceholderRenderingContextIdentifier identifier) {
        WebProcess::singleton().send(Messages::WebProcessProxy::OffscreenCanvasPlaceholderDestroyed(identifier), 0);
    });
#endif

#if OS(LINUX)
    MemoryPressureHandler::ReliefLogger::setLoggingEnabled(parameters.shouldEnableMemoryPressureReliefLogging);
#endif

    platformInitializeWebProcess(parameters);

    // Match the QoS of the UIProcess and the scrolling thread but use a slightly lower priority.
    WTF::Thread::setCurrentThreadIsUserInteractive(-1);

    m_suppressMemoryPressureHandler = parameters.shouldSuppressMemoryPressureHandler;
    if (!m_suppressMemoryPressureHandler) {
        auto& memoryPressureHandler = MemoryPressureHandler::singleton();
        memoryPressureHandler.setLowMemoryHandler([this, protectedThis = Ref { *this }] (Critical critical, Synchronous synchronous) {
            // If this process contains only non-visible content (e.g. only contains background
            // tabs), then treat the memory warning as if it was a critical warning to maximize the
            // amount of memory released for foreground apps to use.
            if (m_pagesInWindows.isEmpty() && critical == Critical::No)
                critical = Critical::Yes;

            if (JSC::Options::dumpHeapOnLowMemory()) [[unlikely]]
                GarbageCollectionController::singleton().dumpHeap();

#if PLATFORM(COCOA)
            // Ask the UI process to terminate a process kept around for performance, then free its memory in case the UI process keeps it.
            if (m_allowExitOnMemoryPressure && isProcessBeingCachedForPerformance()) {
                if (m_processType == ProcessType::CachedWebContent)
                    WEBPROCESS_RELEASE_LOG(Process, "initializeWebProcess: Cached WebProcess is ready to exit due to memory pressure");
                else if (m_processType == ProcessType::PrewarmedWebContent)
                    WEBPROCESS_RELEASE_LOG(Process, "initializeWebProcess: Prewarmed WebProcess is ready to exit due to memory pressure");
                else if (m_pageMap.isEmpty())
                    WEBPROCESS_RELEASE_LOG(Process, "initializeWebProcess: WebProcess with no pages is ready to exit due to memory pressure");
                else
                    WEBPROCESS_RELEASE_LOG(Process, "initializeWebProcess: Suspended WebProcess is ready to exit due to memory pressure");
                protect(parentProcessConnection())->send(Messages::WebProcessProxy::ProcessIsReadyToExit(), 0);
            }
#endif

            auto maintainBackForwardCache = m_allowExitOnMemoryPressure ? WebCore::MaintainBackForwardCache::No : WebCore::MaintainBackForwardCache::Yes;
            auto maintainMemoryCache = (m_allowExitOnMemoryPressure || !m_hasSuspendedPageProxy) ? WebCore::MaintainMemoryCache::No : WebCore::MaintainMemoryCache::Yes;
            WebCore::releaseMemory(critical, synchronous, maintainBackForwardCache, maintainMemoryCache);
            for (auto& page : borrow(m_pageMap).values())
                page->releaseMemory(critical);
        });
#if ENABLE(PERIODIC_MEMORY_MONITOR)
        if (auto pollInterval = parameters.memoryFootprintPollIntervalForTesting)
            memoryPressureHandler.setMemoryFootprintPollIntervalForTesting(pollInterval);
#if !USE(SYSTEM_MALLOC)
        // If we're running with FastMalloc disabled, some kind of testing or debugging is probably happening.
        // Let's be nice and not enable the memory kill mechanism.
        memoryPressureHandler.setShouldUsePeriodicMemoryMonitor(isFastMallocEnabled() || JSC::Options::enableStrongRefTracker() || JSC::Options::dumpHeapOnLowMemory());
#endif
        memoryPressureHandler.setMemoryKillCallback([this, protectedThis = Ref { *this }] () {
            WebCore::logMemoryStatistics(LogMemoryStatisticsReason::OutOfMemoryDeath);
            RefPtr parentProcessConnection = this->parentProcessConnection();
            if (MemoryPressureHandler::singleton().processState() == WebsamProcessState::Active)
                parentProcessConnection->send(Messages::WebProcessProxy::DidExceedActiveMemoryLimit(), 0);
            else
                parentProcessConnection->send(Messages::WebProcessProxy::DidExceedInactiveMemoryLimit(), 0);
        });
        memoryPressureHandler.setMemoryFootprintNotificationThresholds(WTF::move(parameters.memoryFootprintNotificationThresholds), [this, protectedThis = Ref { *this }](size_t footprint) {
            protect(parentProcessConnection())->send(Messages::WebProcessProxy::DidExceedMemoryFootprintThreshold(footprint), 0);
        });
#endif
        memoryPressureHandler.setMemoryPressureStatusChangedCallback([this, protectedThis = Ref { *this }]() {
            if (RefPtr parentProcessConnection = this->parentProcessConnection())
                parentProcessConnection->send(Messages::WebProcessProxy::MemoryPressureStatusChanged(MemoryPressureHandler::singleton().memoryPressureStatus()), 0);
        });
        memoryPressureHandler.setDidExceedProcessMemoryLimitCallback([this, protectedThis = Ref { *this }](WTF::ProcessMemoryLimit limit) {
            if (limit == WTF::ProcessMemoryLimit::Warning && !m_loggedProcessLimitWarningMemoryStatistics) {
                m_loggedProcessLimitWarningMemoryStatistics = true;
                scheduleLogMemoryStatistics(LogMemoryStatisticsReason::WarningMemoryPressureNotification);
            } else if (limit == WTF::ProcessMemoryLimit::Critical && !m_loggedProcessLimitCriticalMemoryStatistics) {
                m_loggedProcessLimitCriticalMemoryStatistics = true;
                scheduleLogMemoryStatistics(LogMemoryStatisticsReason::CriticalMemoryPressureNotification);
            }
        });
        memoryPressureHandler.install();

        PAL::registerNotifyCallback("com.apple.WebKit.logMemStats"_s, [] {
            WebCore::logMemoryStatistics(LogMemoryStatisticsReason::DebugNotification);
        });
    }

#if !RELEASE_LOG_DISABLED
    PAL::registerNotifyCallback("com.apple.WebKit.logPageState"_s, [this, protectedThis = Ref { *this }] {
        for (auto& page : borrow(m_pageMap).values()) {
            int64_t loadCommitTime = 0;
#if USE(OS_STATE)
            loadCommitTime = static_cast<int64_t>(page->loadCommitTime().secondsSinceEpoch().seconds());
#endif

            WTF::TextStream activityStateStream(WTF::TextStream::LineMode::SingleLine);
            activityStateStream << page->activityState();

            RELEASE_LOG(ActivityState, "WebPage %p - load_time: %" PRId64 ", visible: %d, throttleable: %d , suspended: %d , websam_state: %" PUBLIC_LOG_STRING ", activity_state: %" PUBLIC_LOG_STRING ", url: %" PRIVATE_LOG_STRING, page.ptr(), loadCommitTime, page->isVisible(), page->isThrottleable(), page->isSuspended(), MemoryPressureHandler::processStateDescription(), activityStateStream.release(), page->mainWebFrame().url());
        }
    });
#endif

    SandboxExtension::consumePermanently(parameters.additionalSandboxExtensionHandles);

#if PLATFORM(MAC) && HAVE(SANDBOX_STATE_FLAGS)
    if (!parameters.injectedBundlePath.endsWith("StoreWebBundle.bundle"_s)) {
        auto auditToken = auditTokenForSelf();
        if (!sandbox_enable_state_flag("WebProcessDidNotInjectStoreBundle", auditToken.value()))
            WEBPROCESS_RELEASE_LOG_ERROR(Process, "Could not state sandbox state flag");
    }
#endif

    if (!parameters.injectedBundlePath.isEmpty()) {
        if (RefPtr injectedBundle = InjectedBundle::create(parameters, transformHandlesToObjects(protect(parameters.initializationUserData.object()).get())))
            lazyInitialize(m_injectedBundle, injectedBundle.releaseNonNull());
        else
            WEBPROCESS_RELEASE_LOG_ERROR(Process, "Failed to create injected bundle for path [%" PUBLIC_LOG_STRING "]; bundle plug-in callbacks will not fire for any WebPage in this process", parameters.injectedBundlePath);
    }

    for (auto& supplement : borrow(m_supplements).values())
        supplement->initialize(parameters);
#if ENABLE(GPU_PROCESS) && ENABLE(VIDEO)
    protect(remoteMediaPlayerManager())->initialize(parameters);
#endif

    setCacheModel(parameters.cacheModel);

    if (!parameters.timeZoneOverride.isEmpty())
        setTimeZoneOverride(parameters.timeZoneOverride);

    if (!parameters.overrideLanguages.isEmpty()) {
        LOG_WITH_STREAM(Language, stream << "Web Process initialization is setting overrideLanguages: " << parameters.overrideLanguages);
        overrideUserPreferredLanguages(WTF::map(parameters.overrideLanguages, [](auto& language) -> RefPtr<StringImpl> {
            return language.impl();
        }));
    } else
        LOG(Language, "Web process initialization is not setting overrideLanguages");

    m_textCheckerState = parameters.textCheckerState;

    m_fullKeyboardAccessEnabled = parameters.fullKeyboardAccessEnabled;

#if HAVE(MOUSE_DEVICE_OBSERVATION)
    m_hasMouseDevice = parameters.hasMouseDevice;
#endif

#if HAVE(STYLUS_DEVICE_OBSERVATION)
    m_hasStylusDevice = parameters.hasStylusDevice;
#endif

    for (auto& scheme : borrow(parameters.urlSchemesRegisteredAsEmptyDocument))
        registerURLSchemeAsEmptyDocument(scheme);

    for (auto& scheme : borrow(parameters.urlSchemesRegisteredAsSecure))
        registerURLSchemeAsSecure(scheme);

    for (auto& scheme : borrow(parameters.urlSchemesRegisteredAsBypassingContentSecurityPolicy))
        registerURLSchemeAsBypassingContentSecurityPolicy(scheme);

    for (auto& scheme : borrow(parameters.urlSchemesForWhichDomainRelaxationIsForbidden))
        setDomainRelaxationForbiddenForURLScheme(scheme);

    for (auto& scheme : borrow(parameters.urlSchemesRegisteredAsLocal))
        registerURLSchemeAsLocal(scheme);

#if ENABLE(ALL_LEGACY_REGISTERED_SPECIAL_URL_SCHEMES)
    for (auto& scheme : borrow(parameters.urlSchemesRegisteredAsNoAccess))
        registerURLSchemeAsNoAccess(scheme);
#endif

    for (auto& scheme : borrow(parameters.urlSchemesRegisteredAsDisplayIsolated))
        registerURLSchemeAsDisplayIsolated(scheme);

    for (auto& scheme : borrow(parameters.urlSchemesRegisteredAsCORSEnabled))
        LegacySchemeRegistry::registerURLSchemeAsCORSEnabled(scheme);

    for (auto& scheme : borrow(parameters.urlSchemesRegisteredAsAlwaysRevalidated))
        registerURLSchemeAsAlwaysRevalidated(scheme);

    for (auto& scheme : borrow(parameters.urlSchemesRegisteredAsCachePartitioned))
        registerURLSchemeAsCachePartitioned(scheme);

    for (auto& scheme : borrow(parameters.urlSchemesRegisteredAsCanDisplayOnlyIfCanRequest))
        registerURLSchemeAsCanDisplayOnlyIfCanRequest(scheme);

#if ENABLE(WK_WEB_EXTENSIONS)
    for (auto& scheme : borrow(parameters.urlSchemesRegisteredAsWebExtensions))
        WebExtensionMatchPattern::registerCustomURLScheme(scheme);
#endif

    if (parameters.defaultRequestTimeoutInterval)
        setDefaultRequestTimeoutInterval(*parameters.defaultRequestTimeoutInterval);

    setBackForwardCacheCapacity(parameters.backForwardCacheCapacity);

    setAlwaysUsesComplexTextCodePath(parameters.shouldAlwaysUseComplexTextCodePath);

    setDisableFontSubpixelAntialiasingForTesting(parameters.disableFontSubpixelAntialiasingForTesting);

#if ENABLE(NOTIFICATIONS)
    if (parameters.overridePersistentNotificationMinimumLifetime)
        WebCore::Notification::setOverridePersistentNotificationMinimumLifetime(*parameters.overridePersistentNotificationMinimumLifetime);
#endif

    setMemoryCacheDisabled(parameters.memoryCacheDisabled);

    setHiddenPageDOMTimerThrottlingIncreaseLimit(parameters.hiddenPageDOMTimerThrottlingIncreaseLimit);

    WebCore::DeprecatedGlobalSettings::setAttrStyleEnabled(parameters.attrStyleEnabled);

    // Push the launching page's feature-flag options into the process-global JSC::Options
    // before the first VM is created. On first VM creation JSC::Options freeze and, in
    // production, the config page is made read-only, so this is the only point at which
    // these options can be set for this process; there is no safe later write. A page that
    // needs different values is given a different web process by the UI process's process
    // matching, so a single apply here is correct for the life of the process. For a
    // pageless launch (prewarm/dummy) jscOptions is default-constructed to the option
    // defaults, so this apply is a no-op. See commonVM() below, which creates the VM.
    if (!WebCore::commonVMOrNull()) {
        const auto& jscOptions = parameters.jscOptions;
        JSC::Options::AllowUnfinalizedAccessScope scope;
#define WEBKIT_APPLY_JSC_OPTION_FROM_SHARED_PREFERENCE(jscOption, preferenceField) JSC::Options::jscOption() = jscOptions.preferenceField;
        FOR_EACH_JSC_OPTION_SHARED_PREFERENCE(WEBKIT_APPLY_JSC_OPTION_FROM_SHARED_PREFERENCE)
#undef WEBKIT_APPLY_JSC_OPTION_FROM_SHARED_PREFERENCE
        JSC::Options::notifyOptionsChanged();
    }

    commonVM().setGlobalConstRedeclarationShouldThrow(parameters.shouldThrowExceptionForGlobalConstantRedeclaration);

    ScriptExecutionContext::setCrossOriginMode(parameters.crossOriginMode);
    DeprecatedGlobalSettings::setArePDFImagesEnabled(!isLockdownModeEnabled());

#if ENABLE(LOCKDOWN_MODE_API)
    PAL::setLockdownModeEnabledForCurrentProcess(isLockdownModeEnabled());
#endif

#if PLATFORM(COCOA)
    PAL::setEnhancedSecurityEnabledForCurrentProcess(enhancedSecurityEnabled());
#endif

#if ENABLE(SERVICE_CONTROLS)
    setEnabledServices(parameters.hasImageServices, parameters.hasSelectionServices, parameters.hasRichContentServices);
#endif

#if ENABLE(REMOTE_INSPECTOR) && PLATFORM(COCOA) && !ENABLE(REMOVE_XPC_AND_MACH_SANDBOX_EXTENSIONS_IN_WEBCONTENT)
    if (std::optional<audit_token_t> auditToken = protect(parentProcessConnection())->getAuditToken()) {
        RetainPtr<CFDataRef> auditData = adoptCF(CFDataCreate(nullptr, (const UInt8*)&*auditToken, sizeof(*auditToken)));
        Inspector::RemoteInspector::singleton().setParentProcessInformation(legacyPresentingApplicationPID(), auditData);
    }
    // We need to connect to webinspectord before the first page load for the XPC connection to be successfully opened.
    // This is because we block launchd before the first page load, and launchd is required to establish the connection.
    // This is only done if Web Inspector is enabled, which is determined by the size of the Web Inspector extension vector.
    // See WebProcessProxy::shouldEnableRemoteInspector().
    if (parameters.enableRemoteWebInspectorExtensionHandles.size())
        Inspector::RemoteInspector::singleton().connectToWebInspector();
#endif

#if ENABLE(GAMEPAD)
    GamepadProvider::singleton().setSharedProvider(WebGamepadProvider::singleton());
#endif

    ServiceWorkerProvider::setSharedProvider(WebServiceWorkerProvider::singleton());
    SharedWorkerProvider::setSharedProvider(WebSharedWorkerProvider::singleton());

#if !RELEASE_LOG_DISABLED
    WebResourceLoadObserver::setShouldLogUserInteraction(parameters.shouldLogUserInteraction);
#endif

#if PLATFORM(COCOA)
    if (m_processType == ProcessType::PrewarmedWebContent)
        prewarmGlobally();
    else {
        // Prewarm some commonly used caches soon even for non-prewarmed web content.
        RunLoop::currentSingleton().dispatch([]() {
            defaultLanguage();
        });
    }
#endif

    setQuirkTable(WTF::move(parameters.quirkTable));
    updateStorageAccessUserAgentStringQuirks(WTF::move(parameters.storageAccessUserAgentStringQuirksData));
    updateDomainsWithStorageAccessQuirks(WTF::move(parameters.storageAccessPromptQuirksDomains));
    updateScriptTrackingPrivacyFilter(WTF::move(parameters.scriptTrackingPrivacyRules));

#if ENABLE(GAMEPAD)
    // Web processes need to periodically notify the UI process of gamepad access at least as frequently
    // as the WebPageProxy::gamepadsRecentlyAccessedThreshold value.
    // 3-times-as-often seems like it will guarantee proper behavior for almost all web pages.
    WebCore::NavigatorGamepad::setGamepadsRecentlyAccessedThreshold(WebPageProxy::gamepadsRecentlyAccessedThreshold / 3);
#endif

#if ENABLE(INITIALIZE_ACCESSIBILITY_ON_DEMAND)
    m_shouldInitializeAccessibility = parameters.shouldInitializeAccessibility;
#endif

#if ENABLE(WEBASSEMBLY_DEBUGGER) && ENABLE(REMOTE_INSPECTOR) && CPU(ARM64)
    if (JSC::Options::enableWasmDebugger()) [[unlikely]] {
        JSC::Wasm::DebugServer::singleton().startRWI([](const String& response) {
            return WebKit::WebProcess::singleton().send(Messages::WebProcessProxy::SendWasmDebuggerResponse(response), 0);
        });
        send(Messages::WebProcessProxy::WasmDebugServerReady(), 0);
    }
#endif

    WEBPROCESS_RELEASE_LOG(Process, "initializeWebProcess: Presenting processPID=%d", legacyPresentingApplicationPID());
}

void WebProcess::setWebsiteDataStoreParameters(WebProcessDataStoreParameters&& parameters)
{
    ASSERT(!m_sessionID);
    m_sessionID = parameters.sessionID;

#if ENABLE(VIDEO)
    if (!parameters.mediaCacheDirectory.isEmpty())
        WebCore::HTMLMediaElement::setMediaCacheDirectory(parameters.mediaCacheDirectory);
#endif


    setTrackingPreventionEnabled(parameters.trackingPreventionEnabled);

    m_thirdPartyCookieBlockingMode = parameters.thirdPartyCookieBlockingMode;
    if (parameters.trackingPreventionEnabled) {
        if (!ResourceLoadObserver::singletonIfExists())
            ResourceLoadObserver::setShared(*new WebResourceLoadObserver(parameters.sessionID.isEphemeral() ? WebCore::ResourceLoadStatistics::IsEphemeral::Yes : WebCore::ResourceLoadStatistics::IsEphemeral::No));
        ResourceLoadObserver::singleton().setDomainsWithUserInteraction(WTF::move(parameters.domainsWithUserInteraction));
        if (!parameters.sessionID.isEphemeral())
            ResourceLoadObserver::singleton().setDomainsWithCrossPageStorageAccess(WTF::move(parameters.domainsWithStorageAccessQuirk), [] { });
    }

    m_mediaKeysStorageDirectory = parameters.mediaKeyStorageDirectory;
    m_mediaKeysStorageSalt = parameters.mediaKeysStorageSalt;
    for (auto& supplement : borrow(m_supplements).values())
        supplement->setWebsiteDataStore(parameters);

    platformSetWebsiteDataStoreParameters(WTF::move(parameters));

    if (!m_isPrintProcess)
        ensureNetworkProcessConnection();

#if ENABLE(OPT_IN_PARTITIONED_COOKIES)
    setOptInCookiePartitioningEnabled(parameters.isOptInCookiePartitioningEnabled);
#endif
}

bool WebProcess::areAllPagesSuspended() const
{
    for (auto& page : m_pageMap.values()) {
        if (!page->isSuspended())
            return false;
    }
    return true;
}

void WebProcess::updateIsBroadcastChannelEnabled()
{
    if (m_isBroadcastChannelEnabled)
        return;

    for (auto& page : m_pageMap.values()) {
        if (page->corePage()->settings().broadcastChannelEnabled()) {
            m_isBroadcastChannelEnabled = true;
            return;
        }
    }
}

#if USE(AUDIO_SESSION)
void WebProcess::remoteAudioSessionConfigurationChanged(const RemoteAudioSessionConfiguration& configuration)
{
    for (auto& page : borrow(m_pageMap).values()) {
        RefPtr manager = page->mediaSessionManagerIfExists();
        if (!manager)
            continue;

        send(Messages::RemoteMediaSessionManagerProxy::RemoteAudioConfigurationChanged(configuration), page->identifier().toUInt64());
    }
}
#endif

void WebProcess::setHasSuspendedPageProxy(bool hasSuspendedPageProxy)
{
    ASSERT(m_hasSuspendedPageProxy != hasSuspendedPageProxy);
    m_hasSuspendedPageProxy = hasSuspendedPageProxy;
}

void WebProcess::setIsInProcessCache(bool isInProcessCache, CompletionHandler<void()>&& completionHandler)
{
#if PLATFORM(COCOA)
    if (isInProcessCache) {
        ASSERT(m_processType == ProcessType::WebContent);
        m_processType = ProcessType::CachedWebContent;
    } else {
        ASSERT(m_processType == ProcessType::CachedWebContent);
        m_processType = ProcessType::WebContent;
    }

    updateProcessName(IsInProcessInitialization::No);
    accessibilityRelayProcessSuspended(isInProcessCache);
#else
    UNUSED_PARAM(isInProcessCache);
#endif

#if ENABLE(WEBASSEMBLY_DEBUGGER) && ENABLE(REMOTE_INSPECTOR) && CPU(ARM64)
    // When exiting process cache, notify UIProcess that DebugServer is still running
    // so it can recreate the debuggable. DebugServer never stops (process-lifetime).
    if (!isInProcessCache && JSC::Options::enableWasmDebugger())
        send(Messages::WebProcessProxy::WasmDebugServerReady(), 0);
#endif

    completionHandler();
}

void WebProcess::markIsNoLongerPrewarmed()
{
#if PLATFORM(COCOA)
    ASSERT(m_processType == ProcessType::PrewarmedWebContent);
    m_processType = ProcessType::WebContent;

    updateProcessName(IsInProcessInitialization::No);
#endif
}

void WebProcess::prewarmGlobally()
{
    if (MemoryPressureHandler::singleton().isUnderMemoryPressure()) {
        RELEASE_LOG(PerformanceLogging, "WebProcess::prewarmGlobally: Not prewarming because the system in under memory pressure");
        return;
    }
    WebCore::ProcessWarming::prewarmGlobally();

#if PLATFORM(MAC)
    WebCore::LocalDefaultSystemAppearance appearance(false);
#endif
}

void WebProcess::prewarmWithDomainInformation(WebCore::PrewarmInformation&& prewarmInformation)
{
    WebCore::ProcessWarming::prewarmWithInformation(WTF::move(prewarmInformation));
}

void WebProcess::registerURLSchemeAsEmptyDocument(const String& urlScheme)
{
    LegacySchemeRegistry::registerURLSchemeAsEmptyDocument(urlScheme);
}

void WebProcess::registerURLSchemeAsSecure(const String& urlScheme) const
{
    LegacySchemeRegistry::registerURLSchemeAsSecure(urlScheme);
}

void WebProcess::registerURLSchemeAsBypassingContentSecurityPolicy(const String& urlScheme) const
{
    LegacySchemeRegistry::registerURLSchemeAsBypassingContentSecurityPolicy(urlScheme);
}

void WebProcess::setDomainRelaxationForbiddenForURLScheme(const String& urlScheme) const
{
    LegacySchemeRegistry::setDomainRelaxationForbiddenForURLScheme(true, urlScheme);
}

void WebProcess::registerURLSchemeAsLocal(const String& urlScheme) const
{
    LegacySchemeRegistry::registerURLSchemeAsLocal(urlScheme);
}

#if ENABLE(ALL_LEGACY_REGISTERED_SPECIAL_URL_SCHEMES)
void WebProcess::registerURLSchemeAsNoAccess(const String& urlScheme) const
{
    LegacySchemeRegistry::registerURLSchemeAsNoAccess(urlScheme);
}
#endif

void WebProcess::registerURLSchemeAsDisplayIsolated(const String& urlScheme) const
{
    LegacySchemeRegistry::registerURLSchemeAsDisplayIsolated(urlScheme);
}

void WebProcess::registerURLSchemeAsCORSEnabled(const String& urlScheme)
{
    LegacySchemeRegistry::registerURLSchemeAsCORSEnabled(urlScheme);
    protect(ensureNetworkProcessConnection())->connection().send(Messages::NetworkConnectionToWebProcess::RegisterURLSchemesAsCORSEnabled({ urlScheme }), 0);
}

void WebProcess::registerURLSchemeAsAlwaysRevalidated(const String& urlScheme) const
{
    LegacySchemeRegistry::registerURLSchemeAsAlwaysRevalidated(urlScheme);
}

void WebProcess::registerURLSchemeAsCachePartitioned(const String& urlScheme) const
{
    LegacySchemeRegistry::registerURLSchemeAsCachePartitioned(urlScheme);
}

void WebProcess::registerURLSchemeAsCanDisplayOnlyIfCanRequest(const String& urlScheme) const
{
    LegacySchemeRegistry::registerAsCanDisplayOnlyIfCanRequest(urlScheme);
}

#if ENABLE(WK_WEB_EXTENSIONS)
void WebProcess::registerURLSchemeAsWebExtension(const String& urlScheme) const
{
    WebExtensionMatchPattern::registerCustomURLScheme(urlScheme);
}
#endif

void WebProcess::setDefaultRequestTimeoutInterval(double timeoutInterval)
{
    ResourceRequest::setDefaultTimeoutInterval(timeoutInterval);
}

void WebProcess::setAlwaysUsesComplexTextCodePath(bool alwaysUseComplexText)
{
    WebCore::FontCascade::setForcedCodePath(alwaysUseComplexText ? Markable(WebCore::FontCascade::CodePath::Complex) : std::nullopt);
}

void WebProcess::setDisableFontSubpixelAntialiasingForTesting(bool disable)
{
    WebCore::Font::setDisableFontSubpixelAntialiasingForTesting(disable);
}

void WebProcess::userPreferredLanguagesChanged(const Vector<String>& languages) const
{
    LOG_WITH_STREAM(Language, stream << "The web process's userPreferredLanguagesChanged: " << languages);
    overrideUserPreferredLanguages(WTF::map(languages, [](auto& language) -> RefPtr<StringImpl> {
        return language.impl();
    }));
}

void WebProcess::fullKeyboardAccessModeChanged(bool fullKeyboardAccessEnabled)
{
    m_fullKeyboardAccessEnabled = fullKeyboardAccessEnabled;
}

void WebProcess::setCacheModel(CacheModel cacheModel)
{
    if (m_hasSetCacheModel && (cacheModel == m_cacheModel))
        return;

    m_hasSetCacheModel = true;
    m_cacheModel = cacheModel;

    unsigned cacheTotalCapacity = 0;
    unsigned cacheMinDeadCapacity = 0;
    unsigned cacheMaxDeadCapacity = 0;
    Seconds deadDecodedDataDeletionInterval;
    unsigned backForwardCacheSize = 0;
    calculateMemoryCacheSizes(cacheModel, cacheTotalCapacity, cacheMinDeadCapacity, cacheMaxDeadCapacity, deadDecodedDataDeletionInterval, backForwardCacheSize);

    Ref memoryCache = MemoryCache::singleton();
    memoryCache->setCapacities(cacheMinDeadCapacity, cacheMaxDeadCapacity, cacheTotalCapacity);
    memoryCache->setDeadDecodedDataDeletionInterval(deadDecodedDataDeletionInterval);
    BackForwardCache::singleton().setMaxSize(backForwardCacheSize);

    platformSetCacheModel(cacheModel);
}

WebPage* WebProcess::focusedWebPage() const
{    
    for (auto& page : m_pageMap.values()) {
        if (page->windowAndWebPageAreFocused())
            return page.ptr();
    }
    return 0;
}

void WebProcess::updateStorageAccessUserAgentStringQuirks(HashMap<RegistrableDomain, String>&& userAgentStringQuirk)
{
    Quirks::updateStorageAccessUserAgentStringQuirks(WTF::move(userAgentStringQuirk));
}
    
WebPage* WebProcess::webPage(PageIdentifier pageID) const
{
    return m_pageMap.get(pageID);
}

void WebProcess::createWebPage(PageIdentifier pageID, WebPageCreationParameters&& parameters)
{
    m_hasEverHadAnyWebPages = true;

    // Read before the parameters are moved from.
    auto accessibilityMode = parameters.accessibilityMode;
#if ENABLE(WEBDRIVER_BIDI)
    bool isProcessSwap = parameters.isProcessSwap;
    if (auto pendingScripts = m_pendingBidiPreloadScripts.take(pageID); pendingScripts.revision > parameters.bidiPreloadScripts.revision)
        parameters.bidiPreloadScripts = WTF::move(pendingScripts);
#endif

    bool isNewEntry = false;
    Ref page = m_pageMap.ensure(pageID, [&] {
        isNewEntry = true;
        return WebPage::create(pageID, WTF::move(parameters));
    }).iterator->value;

    // It is necessary to check for page existence here since during a window.open() (or targeted
    // link) the WebPage gets created both in the synchronous handler and through the normal way.
    if (isNewEntry) {
#if ENABLE(WEBDRIVER_BIDI)
        // An injected-bundle callback can receive an update during WebPage::create().
        if (auto pendingScripts = m_pendingBidiPreloadScripts.take(pageID); pendingScripts.revision)
            page->setBidiPreloadScripts(WTF::move(pendingScripts));
#endif
        page->setHiddenPageDOMTimerThrottlingIncreaseLimit(m_hiddenPageDOMTimerThrottlingIncreaseLimit);

        // User style sheets delivered in the creation parameters could not be injected while the WebPage was being constructed.
        page->injectUserStyleSheetsScopedToThisPage();

#if ENABLE(GPU_PROCESS)
        assertIsMainRunLoop();
        if (RefPtr gpuProcessConnection = m_gpuProcessConnection)
            page->gpuProcessConnectionDidBecomeAvailable(*gpuProcessConnection);
#endif

        // Balanced by an enableTermination in removeWebPage.
        disableTermination();
        updateCPULimit();
        updateIsBroadcastChannelEnabled();

#if OS(LINUX)
        HighPriorityThreads::singleton().setEnabled(hasVisibleWebPage());
#endif
    } else
        page->reinitializeWebPage(WTF::move(parameters));

    // Bring this process up to the mode the UI process says web content should be in.
    setAccessibilityMode(accessibilityMode);

    if (m_hasPendingAccessibilityUnsuspension) {
        m_hasPendingAccessibilityUnsuspension = false;
        accessibilityRelayProcessSuspended(false);
    }

#if ENABLE(WEBDRIVER_BIDI)
    if (isNewEntry && !isProcessSwap) {
        if (RefPtr automationSession = automationSessionProxy()) {
            if (RefPtr frame = page->localMainFrame(); frame && frame->loader().stateMachine().isDisplayingInitialEmptyDocument())
                automationSession->runPreloadScriptsForFrame(page->mainWebFrame());
        }
    }
#endif
}

Awaitable<unsigned> WebProcess::countWebPagesForTesting()
{
    co_return m_pageMap.size();
}

#if ENABLE(WEBDRIVER_BIDI)
void WebProcess::setBidiPreloadScripts(PageIdentifier pageID, BidiPreloadScripts&& scripts, CompletionHandler<void()>&& completionHandler)
{
    if (RefPtr page = webPage(pageID))
        page->setBidiPreloadScripts(WTF::move(scripts));
    else {
        // An update can dispatch while an alert is holding CreateWebPage in the normal queue.
        auto& pendingScripts = m_pendingBidiPreloadScripts.add(pageID, BidiPreloadScripts { }).iterator->value;
        if (scripts.revision > pendingScripts.revision)
            pendingScripts = WTF::move(scripts);
    }
    completionHandler();
}

void WebProcess::clearBidiPreloadScripts(const String& sessionIdentifier)
{
    m_pendingBidiPreloadScripts.removeIf([&](const auto& entry) {
        return entry.value.sessionIdentifier == sessionIdentifier;
    });
    for (Ref page : m_pageMap.values())
        page->clearBidiPreloadScripts(sessionIdentifier);
}
#endif

void WebProcess::removeWebPage(PageIdentifier pageID)
{
    ASSERT(m_pageMap.contains(pageID));

    flushResourceLoadStatistics();

    pageWillLeaveWindow(pageID);
    m_pageMap.remove(pageID);
#if ENABLE(WEBDRIVER_BIDI)
    m_pendingBidiPreloadScripts.remove(pageID);
#endif

    enableTermination();
    updateCPULimit();
    updateIsBroadcastChannelEnabled();

#if OS(LINUX)
    HighPriorityThreads::singleton().setEnabled(hasVisibleWebPage());
#endif
}

bool WebProcess::shouldTerminate()
{
    ASSERT(m_pageMap.isEmpty());

    // FIXME: the ShouldTerminate message should also send termination parameters, such as any session cookies that need to be preserved.
    auto sendResult = protect(parentProcessConnection())->sendSync(Messages::WebProcessProxy::ShouldTerminate(), 0);
    auto [shouldTerminate] = sendResult.takeReplyOr(true);
    return shouldTerminate;
}

void WebProcess::terminate()
{
#ifndef NDEBUG
    // These are done in an attempt to reduce LEAK output.
    GarbageCollectionController::singleton().garbageCollectNow();
    Page::invalidateAllFontCaches();
    MemoryCache::singleton().setDisabled(true);
#endif

    platformTerminate();

    AuxiliaryProcess::terminate();
}

bool WebProcess::dispatchMessage(IPC::Connection& connection, IPC::Decoder& decoder)
{
    if (decoder.messageReceiverName() == Messages::WebFrame::messageReceiverName()) {
        if (RefPtr frame = FrameIdentifier::isValidIdentifier(decoder.destinationID()) ? webFrame(FrameIdentifier(decoder.destinationID())) : nullptr)
            frame->didReceiveMessage(connection, decoder);
        // If the frame is gone, the message is left unhandled; Connection::dispatchMessage() sends a
        // CancelAsyncReply for any unhandled async-reply message so the sender is not left waiting.
        return true;
    }
    if (decoder.messageReceiverName() == Messages::WebSWContextManagerConnection::messageReceiverName()) {
        ASSERT(SWContextManager::singleton().connection());
        if (RefPtr contextManagerConnection = SWContextManager::singleton().connection())
            downcast<WebSWContextManagerConnection>(*contextManagerConnection).didReceiveMessage(connection, decoder);
        return true;
    }

    if (decoder.messageReceiverName() == Messages::WebSharedWorkerContextManagerConnection::messageReceiverName()) {
        ASSERT(SharedWorkerContextManager::singleton().connection());
        if (RefPtr contextManagerConnection = SharedWorkerContextManager::singleton().connection())
            downcast<WebSharedWorkerContextManagerConnection>(*contextManagerConnection).didReceiveMessage(connection, decoder);
        return true;
    }
    return false;
}

bool WebProcess::filterUnhandledMessage(IPC::Connection&, IPC::Decoder& decoder)
{
    // Note: due to receiving messages to non-existing IDs, we have to filter the messages.
    // This should be removed once these messages are fixed.
    LOG_ERROR("Unhandled web process message '%s' (destination: %" PRIu64 " pid: %d)", description(decoder.messageName()), decoder.destinationID(), static_cast<int>(getCurrentProcessID()));
    ++m_unhandledMessageCountForTesting;
    if (m_unhandledMessagesForTesting.size() < maxUnhandledMessagesForTesting)
        m_unhandledMessagesForTesting.append({ decoder.messageName(), decoder.destinationID() });
    return true;
}

void WebProcess::getUnhandledMessagesForTesting(CompletionHandler<void(std::optional<uint64_t>, Vector<String>&&)>&& completionHandler)
{
    completionHandler(m_unhandledMessageCountForTesting, WTF::map(m_unhandledMessagesForTesting, [](auto& message) {
        return makeString(description(message.first), " destination="_s, message.second);
    }));
}

void WebProcess::didClose(IPC::Connection& connection)
{
#if ENABLE(VIDEO)
    FileSystem::markPurgeable(WebCore::HTMLMediaElement::mediaCacheDirectory().impl());
#endif
    AuxiliaryProcess::didClose(connection);
}

WebFrame* WebProcess::webFrame(std::optional<FrameIdentifier> frameID) const
{
    return frameID ? m_frameMap.get(*frameID) : nullptr;
}

void WebProcess::addWebFrame(FrameIdentifier frameID, WebFrame* frame)
{
    m_frameMap.set(frameID, frame);
}

void WebProcess::removeWebFrame(FrameIdentifier frameID, WebPage* page)
{
    RefPtr frame = m_frameMap.take(frameID).get();
    if (!frame)
        return;
    if (frame->coreLocalFrame() && m_networkProcessConnection)
        protect(m_networkProcessConnection->connection())->send(Messages::NetworkConnectionToWebProcess::ClearFrameLoadRecordsForStorageAccess(frameID), 0);

    // We can end up here after our connection has closed when WebCore's frame life-support timer
    // fires when the application is shutting down. There's no need (and no way) to update the UI
    // process in this case.
    if (!parentProcessConnection())
        return;

    if (!page)
        return;

    if (frame->wasRemovedInAnotherProcess() || page->isClosed())
        return;

    page->send(Messages::WebPageProxy::DidDestroyFrame(frameID));
}

WebPageGroupProxy& WebProcess::webPageGroup(WebPageGroupData&& pageGroupData)
{
    return m_pageGroupMap.ensure(pageGroupData.pageGroupID, [&] {
        return WebPageGroupProxy::create(WTF::move(pageGroupData));
    }).iterator->value;
}

std::optional<WebCore::UserGestureTokenIdentifier> WebProcess::userGestureTokenIdentifier(std::optional<PageIdentifier> pageID, RefPtr<UserGestureToken> token)
{
    if (!pageID)
        return std::nullopt;

    if (!token || !token->processingUserGesture())
        return std::nullopt;

    auto result = m_userGestureTokens.ensure(*token, [&] {
        return token->identifier();
    });
    if (result.isNewEntry) {
        Ref { result.iterator->key }->addDestructionObserver([pageID] (UserGestureToken& tokenBeingDestroyed) {
            WebProcess::singleton().userGestureTokenDestroyed(*pageID, tokenBeingDestroyed);
        });
    }
    
    return result.iterator->value;
}

void WebProcess::userGestureTokenDestroyed(PageIdentifier pageID, UserGestureToken& token)
{
    auto identifier = m_userGestureTokens.take(token);
    protect(parentProcessConnection())->send(Messages::WebProcessProxy::DidDestroyUserGestureToken(pageID, identifier), 0);
}

void WebProcess::isJITEnabled(CompletionHandler<void(bool)>&& completionHandler)
{
    completionHandler(JSC::Options::useJIT());
}

void WebProcess::isEnhancedSecurityEnabled(CompletionHandler<void(bool)>&& completionHandler)
{
    completionHandler(m_isEnhancedSecurityEnabled.value_or(false));
}

void WebProcess::garbageCollectJavaScriptObjects()
{
    GarbageCollectionController::singleton().garbageCollectNow();
}

void WebProcess::getStorageAreaMapCountForTesting(CompletionHandler<void(uint64_t)>&& completionHandler)
{
    GarbageCollectionController::singleton().garbageCollectNow();
    completionHandler(WebStorageNamespaceProvider::getOrCreate()->localStorageAreaMapCountForTesting());
}

void WebProcess::backgroundResponsivenessPing()
{
    protect(parentProcessConnection())->send(Messages::WebProcessProxy::DidReceiveBackgroundResponsivenessPing(), 0);
}

void WebProcess::messagesAvailableForPort(const MessagePortIdentifier& identifier)
{
    MessagePort::notifyMessageAvailable(identifier);
}

#if HAVE(MOUSE_DEVICE_OBSERVATION)

void WebProcess::setHasMouseDevice(bool hasMouseDevice)
{
    if (hasMouseDevice == m_hasMouseDevice)
        return;

    m_hasMouseDevice = hasMouseDevice;

    Page::updateStyleForAllPagesAfterGlobalChangeInEnvironment();
}

#endif // HAVE(MOUSE_DEVICE_OBSERVATION)

#if HAVE(STYLUS_DEVICE_OBSERVATION)

void WebProcess::setHasStylusDevice(bool hasStylusDevice)
{
    if (hasStylusDevice == m_hasStylusDevice)
        return;

    m_hasStylusDevice = hasStylusDevice;

    Page::updateStyleForAllPagesAfterGlobalChangeInEnvironment();
}

#endif // HAVE(STYLUS_DEVICE_OBSERVATION)

#if ENABLE(GAMEPAD)

void WebProcess::setInitialGamepads(const Vector<std::optional<GamepadData>>& gamepadDatas)
{
    WebGamepadProvider::singleton().setInitialGamepads(gamepadDatas);
}

void WebProcess::gamepadConnected(const GamepadData& gamepadData, WebCore::EventMakesGamepadsVisible eventVisibility)
{
    WebGamepadProvider::singleton().gamepadConnected(gamepadData, eventVisibility);
}

void WebProcess::gamepadDisconnected(unsigned index)
{
    WebGamepadProvider::singleton().gamepadDisconnected(index);
}

#endif

void WebProcess::setJavaScriptGarbageCollectorTimerEnabled(bool flag)
{
    GarbageCollectionController::singleton().setJavaScriptGarbageCollectorTimerEnabled(flag);
}

void WebProcess::handleInjectedBundleMessage(const String& messageName, const UserData& messageBody)
{
    RefPtr injectedBundle = WebProcess::singleton().injectedBundle();
    if (!injectedBundle)
        return;

    injectedBundle->didReceiveMessage(messageName, transformHandlesToObjects(protect(messageBody.object()).get()));
}

void WebProcess::setInjectedBundleParameter(const String& key, std::span<const uint8_t> value)
{
    RefPtr injectedBundle = WebProcess::singleton().injectedBundle();
    if (!injectedBundle)
        return;

    injectedBundle->setBundleParameter(key, value);
}

void WebProcess::setInjectedBundleParameters(std::span<const uint8_t> value)
{
    RefPtr injectedBundle = WebProcess::singleton().injectedBundle();
    if (!injectedBundle)
        return;

    injectedBundle->setBundleParameters(value);
}

[[noreturn]] inline void failedToGetNetworkProcessConnection(IPC::Error sendSyncError = IPC::Error::NoError)
{
#if PLATFORM(GTK) || PLATFORM(WPE)
    // GTK and WPE ports don't exit on send sync message failure.
    // In this particular case, the network process can be terminated by the UI process while the
    // Web process is still initializing, so we always want to exit instead of crashing. This can
    // happen when the WebView is created and then destroyed quickly.
    // See https://bugs.webkit.org/show_bug.cgi?id=183348.
    UNUSED_PARAM(sendSyncError);
    exitProcess(0);
#else
    // If the UI process is gone, for example because it exited while this process was still initializing,
    // exit quietly, as the connection's close handler is about to (see callExit()). Builds with the IPC
    // testing API get here, because they don't exit in IPC::Connection when a sync message fails.
    if (sendSyncError == IPC::Error::InvalidConnection || sendSyncError == IPC::Error::CantWaitForSyncReplies)
        terminateProcess(EXIT_SUCCESS);
    CRASH();
#endif
}

static NetworkProcessConnectionInfo getNetworkProcessConnection(IPC::Connection& connection)
{
    NetworkProcessConnectionInfo connectionInfo;
    auto requestConnection = [&]() -> bool {
        RELEASE_LOG(Process, "getNetworkProcessConnection: Request connection for core identifier %" PRIu64, WebCore::Process::identifier().toUInt64());
        auto sendResult = connection.sendSync(Messages::WebProcessProxy::GetNetworkProcessConnection(), 0, IPC::Timeout::infinity(), IPC::SendSyncOption::MaintainOrderingWithAsyncMessages);
        if (!sendResult.succeeded()) {
            RELEASE_LOG_ERROR(Process, "getNetworkProcessConnection: Failed to send message or receive invalid message: error %" PUBLIC_LOG_STRING, IPC::errorAsString(sendResult.error()));
            failedToGetNetworkProcessConnection(sendResult.error());
        }
        std::tie(connectionInfo) = sendResult.takeReply();
        return !!connectionInfo.connection;
    };

    static constexpr unsigned maxFailedAttempts = 30;
    unsigned failedAttempts = 0;
    while (!requestConnection()) {
        if (++failedAttempts >= maxFailedAttempts)
            failedToGetNetworkProcessConnection();

        RELEASE_LOG_ERROR(Process, "getNetworkProcessConnection: Failed to get connection to network process, will retry...");

        // If we failed, retry after a delay. The attachment may have become invalid
        // before it was received by the web process if the network process crashed.
        sleep(100_ms);
    }
    return connectionInfo;
}

NetworkProcessConnection& WebProcess::ensureNetworkProcessConnection() LIFETIME_BOUND
{
    RELEASE_ASSERT(RunLoop::isMain());
    ASSERT(m_sessionID);

    // If we've lost our connection to the network process (e.g. it crashed) try to re-establish it.
    if (!m_networkProcessConnection) {
        auto connectionInfo = getNetworkProcessConnection(Ref { *parentProcessConnection() });

        m_networkProcessConnection = NetworkProcessConnection::create(IPC::Connection::Identifier { WTF::move(connectionInfo.connection) }, connectionInfo.cookieAcceptPolicy);
#if HAVE(AUDIT_TOKEN)
        m_networkProcessConnection->setNetworkProcessAuditToken(connectionInfo.auditToken ? std::optional(connectionInfo.auditToken->auditToken()) : std::nullopt);
#endif
        protect(m_networkProcessConnection->connection())->send(Messages::NetworkConnectionToWebProcess::RegisterURLSchemesAsCORSEnabled(WebCore::LegacySchemeRegistry::allURLSchemesRegisteredAsCORSEnabled()), 0);

        if (!Document::allDocuments().isEmpty() || SharedWorkerThreadProxy::hasInstances())
            protect(protect(m_networkProcessConnection.get())->serviceWorkerConnection())->registerServiceWorkerClients();

#if HAVE(LSDATABASECONTEXT)
        // On Mac, this needs to be called before NSApplication is being initialized.
        // The NSApplication initialization is being done in [NSApplication _accessibilityInitialize]
        LaunchServicesDatabaseManager::singleton().waitForDatabaseUpdate();
#endif
#if ENABLE(LAUNCHSERVICES_SANDBOX_EXTENSION_BLOCKING)
        if (auto auditToken = auditTokenForSelf()) {
            protect(m_networkProcessConnection->connection())->send(Messages::NetworkConnectionToWebProcess::CheckInWebProcess(*auditToken), 0);
            if (!m_pendingDisplayName.isNull())
                protect(m_networkProcessConnection->connection())->send(Messages::NetworkConnectionToWebProcess::UpdateActivePages(std::exchange(m_pendingDisplayName, String()), { }, *auditToken), 0);
        }
#endif
    }

    return *m_networkProcessConnection;
}

void WebProcess::logDiagnosticMessageForNetworkProcessCrash()
{
    RefPtr<WebCore::Page> page;

    if (RefPtr webPage = focusedWebPage())
        page = webPage->corePage();

    if (!page) {
        for (auto& webPage : borrow(m_pageMap).values()) {
            if (RefPtr corePage = webPage->corePage()) {
                page = WTF::move(corePage);
                break;
            }
        }
    }

    if (page)
        protect(page->diagnosticLoggingClient())->logDiagnosticMessage(WebCore::DiagnosticLoggingKeys::internalErrorKey(), WebCore::DiagnosticLoggingKeys::networkProcessCrashedKey(), WebCore::ShouldSample::No);
}

void WebProcess::networkProcessConnectionClosed(NetworkProcessConnection* connection)
{
#if OS(DARWIN)
    WEBPROCESS_RELEASE_LOG(Loading, "networkProcessConnectionClosed: NetworkProcess (%d) closed its connection (Crashed)", connection ? connection->connection().remoteProcessID() : 0);
#else
    WEBPROCESS_RELEASE_LOG(Loading, "networkProcessConnectionClosed: NetworkProcess closed its connection (Crashed)");
#endif

    ASSERT(m_networkProcessConnection);
    ASSERT_UNUSED(connection, m_networkProcessConnection == connection);

    for (auto key : copyToVector(m_storageAreaMaps.keys())) {
        if (RefPtr map = m_storageAreaMaps.get(key))
            map->disconnect();
    }

    if (SWContextManager::singleton().connection())
        SWContextManager::singleton().stopAllServiceWorkers();

    m_networkProcessConnection = nullptr;

    logDiagnosticMessageForNetworkProcessCrash();

    m_webLoaderStrategy->networkProcessCrashed();
    m_webSocketChannelManager.networkProcessCrashed();
    m_broadcastChannelRegistry->networkProcessCrashed();
    WebMessagePortChannelProvider::singleton().networkProcessConnectionClosed();

#if USE(LIBWEBRTC)
    if (m_libWebRTCNetwork)
        m_libWebRTCNetwork->networkProcessCrashed();
#endif

    for (auto& page : borrow(m_pageMap).values()) {
        page->stopAllURLSchemeTasks();
#if ENABLE(APPLE_PAY)
        if (RefPtr paymentCoordinator = page->paymentCoordinator())
            paymentCoordinator->networkProcessConnectionClosed();
#endif
    }

    // Recreate a new connection with valid IPC connection on next operation.
    if (RefPtr fileSystemStorageConnection = m_fileSystemStorageConnection) {
        fileSystemStorageConnection->connectionClosed();
        m_fileSystemStorageConnection = nullptr;
    }

    m_cacheStorageProvider->networkProcessConnectionClosed();

    const Vector sessions = [&] {
        Locker locker { m_webTransportSessionsLock };
        return copyToVector(m_webTransportSessions.values());
    }();
    for (auto& weakSession : sessions) {
        if (RefPtr webtransportSession = weakSession.get())
            webtransportSession->didFail(std::nullopt, String(emptyString()));
    }
}

WebFileSystemStorageConnection& WebProcess::fileSystemStorageConnection() LIFETIME_BOUND
{
    if (!m_fileSystemStorageConnection)
        m_fileSystemStorageConnection = WebFileSystemStorageConnection::create(Ref { ensureNetworkProcessConnection().connection() });

    return *m_fileSystemStorageConnection;
}

WebLoaderStrategy& WebProcess::webLoaderStrategy()
{
    return m_webLoaderStrategy;
}

#if ENABLE(GPU_PROCESS)

GPUProcessConnection& WebProcess::ensureGPUProcessConnection() LIFETIME_BOUND
{
    RELEASE_ASSERT(RunLoop::isMain());
    assertIsMainRunLoop();

    if (RefPtr gpuProcessConnection = m_gpuProcessConnection; gpuProcessConnection && !gpuProcessConnection->connection().isValid())
        gpuProcessConnection->close();

    // If we've lost our connection to the GPU process (e.g. it crashed) try to re-establish it.
    if (!m_gpuProcessConnection) {
        auto connectionIdentifiers = IPC::Connection::createConnectionIdentifierPair();
        if (!connectionIdentifiers)
            CRASH();

        Ref gpuConnection = IPC::Connection::createServerConnection(WTF::move(connectionIdentifiers->server));
#if ENABLE(IPC_TESTING_API)
        if (gpuConnection->ignoreInvalidMessageForTesting())
            gpuConnection->setIgnoreInvalidMessageForTesting();
#endif
        {
            Locker locker { m_gpuProcessConnectionLock };
            m_gpuProcessConnection = GPUProcessConnection::create(WTF::move(gpuConnection));
        }
        protect(parentProcessConnection())->send(Messages::WebProcessProxy::CreateGPUProcessConnection(m_gpuProcessConnection->identifier(),  WTF::move(connectionIdentifiers->client)), 0, IPC::SendOption::DispatchMessageEvenWhenWaitingForSyncReply);
        for (auto& page : borrow(m_pageMap).values())
            page->gpuProcessConnectionDidBecomeAvailable(Ref { *m_gpuProcessConnection });
    }
    return *m_gpuProcessConnection;
}

RefPtr<GPUProcessConnection> WebProcess::existingGPUProcessConnectionOffMainThread()
{
    Locker locker { m_gpuProcessConnectionLock };
    return m_gpuProcessConnection;
}

Seconds WebProcess::gpuProcessTimeoutDuration() const
{
    constexpr Seconds defaultTimeoutDuration = 15_s;
    if (m_childProcessDebuggabilityEnabled)
        return Seconds::infinity();
    return m_gpuProcessTimeoutForTesting > 0_s ? m_gpuProcessTimeoutForTesting : defaultTimeoutDuration;
}

void WebProcess::gpuProcessConnectionClosed()
{
    assertIsMainRunLoop();
    ASSERT(m_gpuProcessConnection);
    // Keeps the connection alive until after the lock is released.
    RefPtr<GPUProcessConnection> closedConnection;
    {
        Locker locker { m_gpuProcessConnectionLock };
        closedConnection = std::exchange(m_gpuProcessConnection, nullptr);
    }

    for (auto& page : borrow(m_pageMap).values())
        page->gpuProcessConnectionWasDestroyed();

#if ENABLE(MEDIA_STREAM) && PLATFORM(COCOA)
    if (m_audioMediaStreamTrackRendererInternalUnitManager)
        m_audioMediaStreamTrackRendererInternalUnitManager->restartAllUnits();
#endif
}

void WebProcess::gpuProcessConnectionDidBecomeUnresponsive()
{
    assertIsMainRunLoop();
    ASSERT(m_gpuProcessConnection);
    protect(parentProcessConnection())->send(Messages::WebProcessProxy::GPUProcessConnectionDidBecomeUnresponsive(m_gpuProcessConnection->identifier()), 0);
}

#if PLATFORM(COCOA) && USE(LIBWEBRTC)
LibWebRTCCodecs& WebProcess::libWebRTCCodecs() LIFETIME_BOUND
{
    if (!m_libWebRTCCodecs)
        lazyInitialize(m_libWebRTCCodecs, LibWebRTCCodecs::create());
    return *m_libWebRTCCodecs;
}
#endif

#if ENABLE(MEDIA_STREAM) && PLATFORM(COCOA)
AudioMediaStreamTrackRendererInternalUnitManager& WebProcess::audioMediaStreamTrackRendererInternalUnitManager() LIFETIME_BOUND
{
    if (!m_audioMediaStreamTrackRendererInternalUnitManager)
        lazyInitialize(m_audioMediaStreamTrackRendererInternalUnitManager, makeUnique<AudioMediaStreamTrackRendererInternalUnitManager>());
    return *m_audioMediaStreamTrackRendererInternalUnitManager;
}
#endif

#endif // ENABLE(GPU_PROCESS)

#if ENABLE(MODEL_PROCESS)

ModelProcessConnection& WebProcess::ensureModelProcessConnection() LIFETIME_BOUND
{
    RELEASE_ASSERT(RunLoop::isMain());

    // If we've lost our connection to the model process (e.g. it crashed) try to re-establish it.
    if (!m_modelProcessConnection) {
        m_modelProcessConnection = ModelProcessConnection::create(protect(*parentProcessConnection()));

        for (auto& page : m_pageMap.values())
            page->modelProcessConnectionDidBecomeAvailable(protect(*m_modelProcessConnection));
    }

    return *m_modelProcessConnection;
}

void WebProcess::modelProcessConnectionClosed(ModelProcessConnection& connection)
{
    ASSERT(m_modelProcessConnection);
    ASSERT_UNUSED(connection, m_modelProcessConnection == &connection);

    m_modelProcessConnection = nullptr;
}

#endif // ENABLE(MODEL_PROCESS)

void WebProcess::setEnhancedAccessibility(bool flag)
{
    WebCore::AXObjectCache::setEnhancedUserInterfaceAccessibility(flag);
}

void WebProcess::setAccessibilityMode(WebCore::AccessibilityMode mode)
{
    if (WebCore::isAccessibilityModeOff(mode)) {
        // Accessibility is never turned back off in production. The only transition to Off is
        // AXObjectCache::disableAccessibilityForTesting, which deliberately doesn't sync to other
        // processes. So receiving Off here just means this process isn't being asked to turn on.
        return;
    }

    // RequireSettingOnly, not None. This runs downstream of IPC mode transitions or webpage creation,
    // both of which may not have an actual client set. Assume that because a peer has seen a client that
    // allows for isolated tree enablement, we will too.
    auto preconditions = mode == WebCore::AccessibilityMode::AXThread
        ? WebCore::AXObjectCache::AXThreadModePreconditions::RequireSettingOnly
        : WebCore::AXObjectCache::AXThreadModePreconditions::RequireClientAndSetting;

    WebCore::AXObjectCache::enableAccessibility(preconditions);
}

void WebProcess::startMemorySampler(SandboxExtension::Handle&& sampleLogFileHandle, const String& sampleLogFilePath, const double interval)
{
#if ENABLE(MEMORY_SAMPLER)    
    WebMemorySampler::singleton()->start(WTF::move(sampleLogFileHandle), sampleLogFilePath, interval);
#else
    UNUSED_PARAM(sampleLogFileHandle);
    UNUSED_PARAM(sampleLogFilePath);
    UNUSED_PARAM(interval);
#endif
}
    
void WebProcess::stopMemorySampler()
{
#if ENABLE(MEMORY_SAMPLER)
    WebMemorySampler::singleton()->stop();
#endif
}

void WebProcess::setTextCheckerState(OptionSet<TextCheckerState> textCheckerState)
{
    bool continuousSpellCheckingTurnedOff = !textCheckerState.contains(TextCheckerState::ContinuousSpellCheckingEnabled) && m_textCheckerState.contains(TextCheckerState::ContinuousSpellCheckingEnabled);
    bool grammarCheckingTurnedOff = !textCheckerState.contains(TextCheckerState::GrammarCheckingEnabled) && m_textCheckerState.contains(TextCheckerState::GrammarCheckingEnabled);

    m_textCheckerState = textCheckerState;

    if (!continuousSpellCheckingTurnedOff && !grammarCheckingTurnedOff)
        return;

    for (auto& page : borrow(m_pageMap).values()) {
        if (continuousSpellCheckingTurnedOff)
            page->unmarkAllMisspellings();
        if (grammarCheckingTurnedOff)
            page->unmarkAllBadGrammar();
    }
}

void WebProcess::fetchWebsiteData(OptionSet<WebsiteDataType> websiteDataTypes, CompletionHandler<void(WebsiteData&&)>&& completionHandler)
{
    WebsiteData websiteData;
    if (websiteDataTypes.contains(WebsiteDataType::MemoryCache)) {
        auto origins = MemoryCache::singleton().originsWithCache(sessionID());
        websiteData.entries = WTF::map(origins, [](auto& origin) {
            return WebsiteData::Entry { origin->data(), WebsiteDataType::MemoryCache, 0 };
        });
    }
    completionHandler(WTF::move(websiteData));
}

void WebProcess::deleteWebsiteData(OptionSet<WebsiteDataType> websiteDataTypes, WallTime modifiedSince, CompletionHandler<void()>&& completionHandler)
{
    UNUSED_PARAM(modifiedSince);

    if (websiteDataTypes.contains(WebsiteDataType::MemoryCache)) {
        BackForwardCache::singleton().pruneToSizeNow(0, PruningReason::None);
        MemoryCache::singleton().evictResources(sessionID());

        CrossOriginPreflightResultCache::singleton().clear();
    }

    if (websiteDataTypes.contains(WebsiteDataType::ResourceLoadStatistics))
        clearResourceLoadStatistics();

    completionHandler();
}

void WebProcess::deleteAllCookies(CompletionHandler<void()>&& completionHandler)
{
    m_cookieJar->clearCache();
    completionHandler();
}

void WebProcess::deleteWebsiteDataForOrigin(OptionSet<WebsiteDataType> websiteDataTypes, const ClientOrigin& origin, CompletionHandler<void()>&& completionHandler)
{
    ASSERT(websiteDataTypes.contains(WebsiteDataType::MemoryCache)); // This would be useless IPC otherwise.
    if (websiteDataTypes.contains(WebsiteDataType::MemoryCache)) {
        MemoryCache::singleton().removeResourcesWithOrigin(origin);
        if (origin.topOrigin == origin.clientOrigin)
            BackForwardCache::singleton().clearEntriesForOrigins({ Ref { origin.clientOrigin.securityOrigin() } });
    }
    completionHandler();
}

void WebProcess::reloadExecutionContextsForOrigin(const ClientOrigin& origin, std::optional<FrameIdentifier> triggeringFrame, CompletionHandler<void()>&& completionHandler)
{
    for (auto& page : borrow(m_pageMap).values()) {
        if (RefPtr corePage = page->corePage())
            corePage->reloadExecutionContextsForOrigin(origin, triggeringFrame);
    }
    completionHandler();
}

void WebProcess::deleteWebsiteDataForOrigins(OptionSet<WebsiteDataType> websiteDataTypes, const Vector<WebCore::SecurityOriginData>& originDatas, CompletionHandler<void()>&& completionHandler)
{
    if (websiteDataTypes.contains(WebsiteDataType::MemoryCache)) {
        HashSet<Ref<SecurityOrigin>> origins;
        for (auto& originData : borrow(originDatas))
            origins.add(originData.securityOrigin());

        MemoryCache::singleton().removeResourcesWithOrigins(sessionID(), origins);
        BackForwardCache::singleton().clearEntriesForOrigins(origins);
    }
    completionHandler();
}

void WebProcess::setHiddenPageDOMTimerThrottlingIncreaseLimit(Seconds seconds)
{
    m_hiddenPageDOMTimerThrottlingIncreaseLimit = seconds;
    for (auto& page : borrow(m_pageMap).values())
        page->setHiddenPageDOMTimerThrottlingIncreaseLimit(seconds);
}

#if !PLATFORM(COCOA)
void WebProcess::initializeProcessName(const AuxiliaryProcessInitializationParameters&)
{
}

void WebProcess::initializeSandbox(const AuxiliaryProcessInitializationParameters&, SandboxInitializationParameters&)
{
}

void WebProcess::updateActivePages(const String& overrideDisplayName)
{
}

void WebProcess::getActivePagesOriginsForTesting(CompletionHandler<void(Vector<String>&&)>&& completionHandler)
{
    completionHandler({ });
}

void WebProcess::updateCPULimit()
{
}

void WebProcess::updateCPUMonitorState(CPUMonitorUpdateReason)
{
}

void WebProcess::bindAccessibilityFrameWithData(WebCore::FrameIdentifier, std::span<const uint8_t>)
{
}

#endif

#if ENABLE(GPU_PROCESS)

#if PLATFORM(COCOA)
void WebProcess::prepareForPrinting(CompletionHandler<void(bool)>&& completionHandler)
{
    ASSERT(m_isPrintProcess);
#if HAVE(LOCKDOWN_MODE_PDF_ADDITIONS)
    if (isLockdownModeEnabled())
        CGEnterLockdownModeForPDF();
#endif
    completionHandler(protect(ensureGPUProcessConnection())->waitForDidInitialize());
}
#endif

// Received by the process rather than a page, because the frame's page may have gone here since the
// frame was painted, and a request that reached nothing would leave the snapshot waiting for it.
void WebProcess::drawFrameToSnapshot(WebCore::FrameIdentifier frameID, const WebCore::IntRect& rectRelativeToVisibleContent, RemoteSnapshotIdentifier snapshotIdentifier, WebCore::RenderingMode renderingMode, const WebCore::FloatSize& scale, SelectionInSnapshot selectionInSnapshot)
{
    RefPtr frame = webFrame(frameID);
    RefPtr page = frame ? frame->page() : nullptr;
    if (!page) {
        abandonSnapshotFrame(snapshotIdentifier, frameID);
        return;
    }
    page->drawFrameToSnapshot(frameID, rectRelativeToVisibleContent, snapshotIdentifier, renderingMode, scale, selectionInSnapshot);
}

void WebProcess::abandonSnapshotFrame(RemoteSnapshotIdentifier snapshotIdentifier, WebCore::FrameIdentifier frameID)
{
    // Not through a page's rendering backend, since there may be no page left to have one.
    protect(ensureGPUProcessConnection().connection())->send(Messages::GPUConnectionToWebProcess::AbandonSnapshotFrame(snapshotIdentifier, frameID), 0);
}

void WebProcess::failSnapshot(RemoteSnapshotIdentifier snapshotIdentifier)
{
    protect(ensureGPUProcessConnection().connection())->send(Messages::GPUConnectionToWebProcess::FailSnapshot(snapshotIdentifier), 0);
}

#endif

void WebProcess::pageActivityStateDidChange(PageIdentifier, OptionSet<WebCore::ActivityState> changed)
{
    if (changed & WebCore::ActivityState::IsVisible) {
        updateCPUMonitorState(CPUMonitorUpdateReason::VisibilityHasChanged);
#if OS(LINUX)
        HighPriorityThreads::singleton().setEnabled(hasVisibleWebPage());
#endif
    }
}

void WebProcess::releaseMemory(CompletionHandler<void()>&& completionHandler)
{
    WEBPROCESS_RELEASE_LOG(ProcessSuspension, "releaseMemory: BEGIN");
    SetForScope allowExitScope(m_allowExitOnMemoryPressure, false);
    MemoryPressureHandler::singleton().releaseMemory(Critical::Yes, Synchronous::Yes);
    for (auto& page : borrow(m_pageMap).values())
        page->releaseMemory(Critical::Yes);
    WEBPROCESS_RELEASE_LOG(ProcessSuspension, "releaseMemory: END");
    completionHandler();
}

void WebProcess::prepareToSuspend(bool isSuspensionImminent, MonotonicTime estimatedSuspendTime, CompletionHandler<void()>&& completionHandler)
{
#if !RELEASE_LOG_DISABLED
    auto nowTime = MonotonicTime::now();
    double remainingRunTime = nowTime > estimatedSuspendTime ? (nowTime - estimatedSuspendTime).value() : 0.0;
#endif

    WEBPROCESS_RELEASE_LOG_FORWARDABLE(ProcessSuspension, WebProcessPrepareToSuspend, isSuspensionImminent, remainingRunTime);
    SetForScope allowExitScope(m_allowExitOnMemoryPressure, false);
    m_processIsSuspended = true;

    flushResourceLoadStatistics();

#if PLATFORM(COCOA)
    if (m_processType == ProcessType::PrewarmedWebContent) {
        WEBPROCESS_RELEASE_LOG_FORWARDABLE(ProcessSuspension, WebProcessReadyToSuspend);
        return completionHandler();
    }
#endif

#if ENABLE(VIDEO)
    suspendAllMediaBuffering();

    for (auto& page : borrow(m_pageMap).values())
        page->processWillSuspend();
#endif

    // Ask the process to slim down before it suspends, in case it suspends for a very long time.
    // We only allow this once for every time the process contains a visible page, to prevent
    // ourselves from constantly running releaseMemory if the process suspends and resumes a lot
    // while in the background. If the process is being cached for perf reasons, we don't dump
    // caches since we want those memory caches to contain useful state once the process is reused.
    if (!m_suppressMemoryPressureHandler && m_wasVisibleSinceLastProcessSuspensionEvent && !m_pageMap.isEmpty() && !isProcessBeingCachedForPerformance())
        releaseMemory([] { });
    m_wasVisibleSinceLastProcessSuspensionEvent = false;

    freezeAllLayerTrees();

#if PLATFORM(COCOA)
    destroyRenderingResources();
    accessibilityRelayProcessSuspended(true);
#endif

#if PLATFORM(IOS_FAMILY)
    updateFreezerStatus();
#endif

    markAllLayersVolatile([this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)]() mutable {
        WEBPROCESS_RELEASE_LOG_FORWARDABLE(ProcessSuspension, WebProcessReadyToSuspend);
        completionHandler();
    });
}

void WebProcess::accessibilityRelayProcessSuspended(bool suspended)
{
    if (m_pageMap.isEmpty()) {
        // Depending on timing, we can get a call to unsuspend the process at a moment when we don't have
        // any webpages (but may gain them soon). Set this flag so we can unsuspend when we do get a webpage,
        // as otherwise assistive technologies may think we are permanently suspended.
        m_hasPendingAccessibilityUnsuspension = !suspended;
        return;
    }

    // Take the first webpage. We only need to have the process on the other side relay this for the WebProcess.
    AXRelayProcessSuspendedNotification(protect(m_pageMap.begin()->value), AXRelayProcessSuspendedNotification::AutomaticallySend::No).sendProcessSuspendMessage(suspended);
}

void WebProcess::markAllLayersVolatile(CompletionHandler<void()>&& completionHandler)
{
    WEBPROCESS_RELEASE_LOG_FORWARDABLE(ProcessSuspension, WebProcessMarkAllLayersVolatile);
    auto callbackAggregator = CallbackAggregator::create(WTF::move(completionHandler));
    for (auto& page : borrow(m_pageMap).values()) {
        page->markLayersVolatile([this, protectedThis = Ref { *this }, callbackAggregator, pageID = page->identifier()] (bool succeeded) {
            if (succeeded)
                WEBPROCESS_RELEASE_LOG(ProcessSuspension, "markAllLayersVolatile: Successfuly marked layers as volatile for webPageID=%" PRIu64, pageID.toUInt64());
            else
                WEBPROCESS_RELEASE_LOG_ERROR(ProcessSuspension, "markAllLayersVolatile: Failed to mark layers as volatile for webPageID=%" PRIu64, pageID.toUInt64());
        });
    }
}

void WebProcess::cancelMarkAllLayersVolatile()
{
    WEBPROCESS_RELEASE_LOG(ProcessSuspension, "cancelMarkAllLayersVolatile:");
    for (auto& page : borrow(m_pageMap).values())
        page->cancelMarkLayersVolatile();
}

void WebProcess::freezeAllLayerTrees()
{
    WEBPROCESS_RELEASE_LOG_FORWARDABLE(ProcessSuspension, WebProcessFreezeAllLayerTrees);
    for (auto& page : borrow(m_pageMap).values())
        page->freezeLayerTree(WebPage::LayerTreeFreezeReason::ProcessSuspended);
}

void WebProcess::unfreezeAllLayerTrees()
{
    WEBPROCESS_RELEASE_LOG(ProcessSuspension, "unfreezeAllLayerTrees: WebProcess is unfreezing all layer trees");
    for (auto& page : borrow(m_pageMap).values())
        page->unfreezeLayerTree(WebPage::LayerTreeFreezeReason::ProcessSuspended);
}

void WebProcess::processDidResume()
{
    WEBPROCESS_RELEASE_LOG(ProcessSuspension, "processDidResume:");

    m_processIsSuspended = false;

#if PLATFORM(COCOA)
    if (m_processType == ProcessType::PrewarmedWebContent)
        return;
#endif

    cancelMarkAllLayersVolatile();
    unfreezeAllLayerTrees();

#if PLATFORM(COCOA)
    accessibilityRelayProcessSuspended(false);
#endif

#if ENABLE(VIDEO)
    for (auto& page : borrow(m_pageMap).values())
        page->processDidResume();
    resumeAllMediaBuffering();
#endif
}

void WebProcess::sendPrewarmInformation(const URL& url)
{
    auto registrableDomain = WebCore::RegistrableDomain { url };
    if (registrableDomain.isEmpty())
        return;
    protect(parentProcessConnection())->send(Messages::WebProcessProxy::DidCollectPrewarmInformation(registrableDomain, WebCore::ProcessWarming::collectPrewarmInformation()), 0);
}

void WebProcess::jSHandleDestroyed(WebCore::JSHandleIdentifier identifier)
{
    WebCore::WebKitJSHandle::jsHandleDestroyed(identifier);
}

void WebProcess::pageDidEnterWindow(PageIdentifier pageID)
{
    m_pagesInWindows.add(pageID);
    m_nonVisibleProcessEarlyMemoryCleanupTimer.reset();

#if ENABLE(NON_VISIBLE_WEBPROCESS_MEMORY_CLEANUP_TIMER)
    m_nonVisibleProcessMemoryCleanupTimer.stop();
#endif

    m_wasVisibleSinceLastProcessSuspensionEvent = true;
}

void WebProcess::pageWillLeaveWindow(PageIdentifier pageID)
{
    m_pagesInWindows.remove(pageID);

    if (m_pagesInWindows.isEmpty()) {
        if (!m_nonVisibleProcessEarlyMemoryCleanupTimer)
            m_nonVisibleProcessEarlyMemoryCleanupTimer.emplace(*this, &WebProcess::nonVisibleProcessEarlyMemoryCleanupTimerFired, nonVisibleProcessEarlyMemoryCleanupDelay);
        m_nonVisibleProcessEarlyMemoryCleanupTimer->restart();

#if ENABLE(NON_VISIBLE_WEBPROCESS_MEMORY_CLEANUP_TIMER)
        if (!m_nonVisibleProcessMemoryCleanupTimer.isActive())
            m_nonVisibleProcessMemoryCleanupTimer.startOneShot(nonVisibleProcessMemoryCleanupDelay);
#endif
    }
}

bool WebProcess::isProcessBeingCachedForPerformance()
{
#if PLATFORM(COCOA)
    return m_processType == ProcessType::CachedWebContent || m_processType == ProcessType::PrewarmedWebContent || areAllPagesSuspended();
#else
    return false;
#endif
}

void WebProcess::nonVisibleProcessEarlyMemoryCleanupTimerFired()
{
    ASSERT(m_pagesInWindows.isEmpty());
    if (!m_pagesInWindows.isEmpty())
        return;

    destroyDecodedDataForAllImages();

#if PLATFORM(COCOA) || PLATFORM(WPE) || PLATFORM(GTK)
#if PLATFORM(COCOA)
    destroyRenderingResources();
#endif
    releaseSystemMallocMemory();
#endif
}

void WebProcess::destroyDecodedDataForAllImages()
{
    // Only do this when UI side compositing is enabled, since for now only
    // RemoteLayerTreeDrawingArea will correctly synchronously decode images
    // after their decoded data has been destroyed.
    for (auto& page : m_pageMap.values()) {
        if (!page->isUsingUISideCompositing())
            return;
    }

    for (auto& page : m_pageMap.values())
        page->willDestroyDecodedDataForAllImages();

    MemoryCache::singleton().destroyDecodedDataForAllImages();
}

void WebProcess::deferNonVisibleProcessEarlyMemoryCleanupTimer()
{
    if (m_nonVisibleProcessEarlyMemoryCleanupTimer)
        m_nonVisibleProcessEarlyMemoryCleanupTimer->restart();
}

#if ENABLE(NON_VISIBLE_WEBPROCESS_MEMORY_CLEANUP_TIMER)
void WebProcess::nonVisibleProcessMemoryCleanupTimerFired()
{
    ASSERT(m_pagesInWindows.isEmpty());
    if (!m_pagesInWindows.isEmpty())
        return;

    // If this is a process that we keep around for performance, then don't proactively slim it down until absolutely necessary (in the memory pressure handler).
    if (m_processType == ProcessType::CachedWebContent || areAllPagesSuspended())
        return;

    WebCore::releaseMemory(Critical::Yes, Synchronous::No, MaintainBackForwardCache::Yes, MaintainMemoryCache::No);
    for (auto& page : borrow(m_pageMap).values())
        page->releaseMemory(Critical::Yes);
}
#endif

void WebProcess::registerStorageAreaMap(StorageAreaMap& storageAreaMap)
{
    auto identifier = storageAreaMap.identifier();
    ASSERT(!m_storageAreaMaps.contains(identifier));
    m_storageAreaMaps.add(identifier, storageAreaMap);
}

void WebProcess::unregisterStorageAreaMap(StorageAreaMap& storageAreaMap)
{
    auto identifier = storageAreaMap.identifier();
    ASSERT(m_storageAreaMaps.contains(identifier));
    ASSERT(m_storageAreaMaps.get(identifier) == &storageAreaMap);
    m_storageAreaMaps.remove(identifier);
}

WeakPtr<StorageAreaMap> WebProcess::storageAreaMap(StorageAreaMapIdentifier identifier) const
{
    return m_storageAreaMaps.get(identifier);
}

void WebProcess::setTrackingPreventionEnabled(bool enabled)
{
    if (WebCore::DeprecatedGlobalSettings::trackingPreventionEnabled() == enabled)
        return;
    WebCore::DeprecatedGlobalSettings::setTrackingPreventionEnabled(enabled);
    if (enabled && !ResourceLoadObserver::singletonIfExists())
        WebCore::ResourceLoadObserver::setShared(*new WebResourceLoadObserver(m_sessionID && m_sessionID->isEphemeral() ? WebCore::ResourceLoadStatistics::IsEphemeral::Yes : WebCore::ResourceLoadStatistics::IsEphemeral::No));
}

void WebProcess::clearResourceLoadStatistics()
{
    if (auto* observer = ResourceLoadObserver::singletonIfExists())
        observer->clearState();
    for (auto& page : borrow(m_pageMap).values()) {
        page->clearPageLevelStorageAccess();
        page->revokeFrameSpecificStorageAccess();
    }
}

void WebProcess::flushResourceLoadStatistics()
{
    if (auto* observer = ResourceLoadObserver::singletonIfExists())
        observer->updateCentralStatisticsStore([] { });
}

void WebProcess::seedResourceLoadStatisticsForTesting(const RegistrableDomain& firstPartyDomain, const RegistrableDomain& thirdPartyDomain, bool shouldScheduleNotification, CompletionHandler<void()>&& completionHandler)
{
    if (auto* observer = ResourceLoadObserver::singletonIfExists())
        observer->logSubresourceLoadingForTesting(firstPartyDomain, thirdPartyDomain, shouldScheduleNotification);
    completionHandler();
}

RefPtr<API::Object> WebProcess::transformHandlesToObjects(API::Object* object)
{
    struct Transformer final : UserData::Transformer {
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
                auto frameID = downcast<const API::FrameHandle>(object).frameID();
                return frameID ? WebProcess::singleton().webFrame(*frameID) : nullptr;
            }
            case API::Object::Type::PageHandle:
                return WebProcess::singleton().webPage(downcast<const API::PageHandle>(object).webPageID());

            default:
                return &object;
            }
        }
    };

    return UserData::transform(object, Transformer());
}

RefPtr<API::Object> WebProcess::transformObjectsToHandles(API::Object* object)
{
    struct Transformer final : UserData::Transformer {
        bool shouldTransformObject(const API::Object& object) const override
        {
            switch (object.type()) {
            case API::Object::Type::BundleFrame:
            case API::Object::Type::BundlePage:
                return true;

            default:
                return false;
            }
        }

        RefPtr<API::Object> transformObject(API::Object& object) const override
        {
            switch (object.type()) {
            case API::Object::Type::BundleFrame:
                return API::FrameHandle::createAutoconverting(downcast<const WebFrame>(object).frameID());

            case API::Object::Type::BundlePage:
                return API::PageHandle::createAutoconverting(downcast<const WebPage>(object).webPageProxyIdentifier(), downcast<const WebPage>(object).identifier());

            default:
                return &object;
            }
        }
    };

    return UserData::transform(object, Transformer());
}

void WebProcess::setMemoryCacheDisabled(bool disabled)
{
    Ref memoryCache = MemoryCache::singleton();
    if (memoryCache->disabled() != disabled)
        memoryCache->setDisabled(disabled);
}

#if ENABLE(SERVICE_CONTROLS)
void WebProcess::setEnabledServices(bool hasImageServices, bool hasSelectionServices, bool hasRichContentServices)
{
    m_hasImageServices = hasImageServices;
    m_hasSelectionServices = hasSelectionServices;
    m_hasRichContentServices = hasRichContentServices;
}
#endif

#if ENABLE(OPT_IN_PARTITIONED_COOKIES)
void WebProcess::setOptInCookiePartitioningEnabled(bool enabled)
{
    m_cookieJar->setOptInCookiePartitioningEnabled(enabled);
}
#endif

void WebProcess::ensureAutomationSessionProxy(const String& sessionIdentifier)
{
    if (m_automationSessionProxy && m_automationSessionProxy->sessionIdentifier() == sessionIdentifier)
        return;
    if (RefPtr automationSessionProxy = std::exchange(m_automationSessionProxy, nullptr))
        automationSessionProxy->endAutomationSession();
    m_automationSessionProxy = WebAutomationSessionProxy::create(sessionIdentifier);
}

void WebProcess::destroyAutomationSessionProxy()
{
    if (RefPtr automationSessionProxy = std::exchange(m_automationSessionProxy, nullptr))
        automationSessionProxy->endAutomationSession();
}

void WebProcess::prefetchDNS(const String& hostname)
{
    if (hostname.isEmpty())
        return;

    if (m_dnsPrefetchedHosts.add(hostname).isNewEntry)
        protect(ensureNetworkProcessConnection())->connection().send(Messages::NetworkConnectionToWebProcess::PrefetchDNS(hostname), 0);
    // The DNS prefetched hosts cache is only to avoid asking for the same hosts too many times
    // in a very short period of time, producing a lot of IPC traffic. So we clear this cache after
    // some time of no DNS requests.
    m_dnsPrefetchHystereris.impulse();
}

bool WebProcess::hasVisibleWebPage() const
{
    for (auto& page : m_pageMap.values()) {
        if (page->isVisible())
            return true;
    }
    return false;
}

void WebProcess::setBackForwardCacheCapacity(unsigned capacity)
{
    BackForwardCache::singleton().setMaxSize(capacity);
}

void WebProcess::clearCachedPage(BackForwardFrameItemIdentifier backForwardFrameItemID, CompletionHandler<void()>&& completionHandler)
{
    BackForwardCache::singleton().remove(backForwardFrameItemID);
    completionHandler();
}

#if USE(LIBWEBRTC)
LibWebRTCNetwork& WebProcess::libWebRTCNetwork() LIFETIME_BOUND
{
    if (!m_libWebRTCNetwork)
        lazyInitialize(m_libWebRTCNetwork, makeUniqueWithoutRefCountedCheck<LibWebRTCNetwork>(*this));
    return *m_libWebRTCNetwork;
}
#endif

void WebProcess::establishRemoteWorkerContextConnectionToNetworkProcess(RemoteWorkerType workerType, PageGroupIdentifier pageGroupID, WebPageProxyIdentifier webPageProxyID, PageIdentifier pageID, const WebPreferencesStore& store, Site&& site, std::optional<ScriptExecutionContextIdentifier> serviceWorkerPageIdentifier, RemoteWorkerInitializationData&& initializationData, CrossOriginEmbedderPolicyValue workerCrossOriginEmbedderPolicy, CompletionHandler<void()>&& completionHandler)
{
    // We are in the Remote Worker context process and the call below establishes our connection to the Network Process
    // by calling ensureNetworkProcessConnection. SWContextManager / SharedWorkerContextManager need to use the same underlying IPC::Connection as the
    // NetworkProcessConnection for synchronization purposes.
    Ref ipcConnection = ensureNetworkProcessConnection().connection();
    switch (workerType) {
    case RemoteWorkerType::ServiceWorker:
        SWContextManager::singleton().setConnection(WebSWContextManagerConnection::create(WTF::move(ipcConnection), WTF::move(site), serviceWorkerPageIdentifier, pageGroupID, webPageProxyID, pageID, store, WTF::move(initializationData), workerCrossOriginEmbedderPolicy));
        protect(SWContextManager::singleton().connection())->establishConnection(WTF::move(completionHandler));
        break;
    case RemoteWorkerType::SharedWorker:
        SharedWorkerContextManager::singleton().setConnection(WebSharedWorkerContextManagerConnection::create(WTF::move(ipcConnection), WTF::move(site), pageGroupID, webPageProxyID, pageID, store, WTF::move(initializationData), workerCrossOriginEmbedderPolicy));
        protect(SharedWorkerContextManager::singleton().connection())->establishConnection(WTF::move(completionHandler));
        break;
    }
}

void WebProcess::registerServiceWorkerClients(CompletionHandler<void(bool)>&& completionHandler)
{
    protect(ensureNetworkProcessConnection())->connection().sendWithAsyncReply(Messages::NetworkConnectionToWebProcess::PingPongForServiceWorkers { }, WTF::move(completionHandler));
}

void WebProcess::addServiceWorkerRegistration(WebCore::ServiceWorkerRegistrationIdentifier identifier)
{
    m_swRegistrationCounts.add(identifier);
}

bool WebProcess::removeServiceWorkerRegistration(WebCore::ServiceWorkerRegistrationIdentifier identifier)
{
    ASSERT(m_swRegistrationCounts.contains(identifier));
    return m_swRegistrationCounts.remove(identifier);
}

bool WebProcess::registerServiceWorker(WebCore::ServiceWorkerIdentifier identifier)
{
    return m_swServiceWorkerCounts.add(identifier).isNewEntry;
}

bool WebProcess::unregisterServiceWorker(WebCore::ServiceWorkerIdentifier identifier)
{
    ASSERT(m_swServiceWorkerCounts.contains(identifier));
    return m_swServiceWorkerCounts.remove(identifier);
}

#if ENABLE(MEDIA_STREAM)
void WebProcess::addMockMediaDevice(const WebCore::MockMediaDevice& device)
{
    MockRealtimeMediaSourceCenter::addDevice(device);
}

void WebProcess::clearMockMediaDevices()
{
    MockRealtimeMediaSourceCenter::setDevices({ });
}

void WebProcess::removeMockMediaDevice(const String& persistentId)
{
    MockRealtimeMediaSourceCenter::removeDevice(persistentId);
}

void WebProcess::setMockMediaDeviceIsEphemeral(const String& persistentId, bool isEphemeral)
{
    MockRealtimeMediaSourceCenter::setDeviceIsEphemeral(persistentId, isEphemeral);
}

void WebProcess::resetMockMediaDevices()
{
    MockRealtimeMediaSourceCenter::resetDevices();
}

#if ENABLE(SANDBOX_EXTENSIONS)
void WebProcess::grantUserMediaDeviceSandboxExtensions(MediaDeviceSandboxExtensions&& extensions)
{
    for (size_t i = 0; i < extensions.size(); i++) {
        auto extensionID = extensions[i].first;
        Ref sandboxExtension = extensions[i].second;
        sandboxExtension->consume();
        WEBPROCESS_RELEASE_LOG(WebRTC, "grantUserMediaDeviceSandboxExtensions: granted extension %s", extensionID);
        m_mediaCaptureSandboxExtensions.add(extensionID, WTF::move(sandboxExtension));
    }
    m_machBootstrapExtension = extensions.machBootstrapExtension();
    if (RefPtr machBootstrapExtension = m_machBootstrapExtension)
        machBootstrapExtension->consume();
}

NODELETE static inline void checkDocumentsCaptureStateConsistency(const Vector<String>& extensionIDs)
{
#if ASSERT_ENABLED
    bool isCapturingAudio = std::ranges::any_of(Document::allDocumentsMap().values(), [](auto& document) {
        return static_cast<bool>(document->mediaState() & MediaProducer::MicrophoneCaptureMask);
    });
    bool isCapturingVideo = std::ranges::any_of(Document::allDocumentsMap().values(), [](auto& document) {
        return static_cast<bool>(document->mediaState() & MediaProducer::VideoCaptureMask);
    });

    if (isCapturingAudio)
        ASSERT(!extensionIDs.containsIf([](auto& id) { return id.contains("microphone"_s); }));
    if (isCapturingVideo)
        ASSERT(!extensionIDs.containsIf([](auto& id) { return id.contains("camera"_s); }));
#endif // ASSERT_ENABLED
}

void WebProcess::revokeUserMediaDeviceSandboxExtensions(const Vector<String>& extensionIDs)
{
    checkDocumentsCaptureStateConsistency(extensionIDs);
    
    for (const auto& extensionID : borrow(extensionIDs)) {
        auto extension = m_mediaCaptureSandboxExtensions.take(extensionID);
        ASSERT(extension || MockRealtimeMediaSourceCenter::mockRealtimeMediaSourceCenterEnabled());
        if (extension) {
            extension->revoke();
            WEBPROCESS_RELEASE_LOG(WebRTC, "revokeUserMediaDeviceSandboxExtensions: revoked extension %s", extensionID);
        }
    }
    
    if (RefPtr machBootstrapExtension = m_machBootstrapExtension)
        machBootstrapExtension->revoke();
}
#endif
#endif

#if ENABLE(VIDEO)
void WebProcess::suspendAllMediaBuffering()
{
    for (auto& page : borrow(m_pageMap).values())
        page->suspendAllMediaBuffering();
}

void WebProcess::resumeAllMediaBuffering()
{
    for (auto& page : borrow(m_pageMap).values())
        page->resumeAllMediaBuffering();
}
#endif

void WebProcess::clearCurrentModifierStateForTesting()
{
    PlatformKeyboardEvent::setCurrentModifierState({ });
}

bool WebProcess::areAllPagesThrottleable() const
{
    return std::ranges::all_of(borrow(m_pageMap).values(), [](auto& page) {
        return page->isThrottleable();
    });
}

void WebProcess::setAppBadge(WebCore::Frame* frame, const WebCore::SecurityOriginData& origin, std::optional<uint64_t> badge)
{
#if ENABLE(WEB_PUSH_NOTIFICATIONS)
    if (DeprecatedGlobalSettings::builtInNotificationsEnabled()) {
        if (m_sessionID)
            protect(ensureNetworkProcessConnection())->connection().send(Messages::NotificationManagerMessageHandler::SetAppBadge({ origin, badge }), m_sessionID->toUInt64());
        return;
    }
#endif

    RefPtr protectedFrame = frame;
    if (frame) {
        if (RefPtr webFrame = WebFrame::fromCoreFrame(*frame))
            webFrame->setAppBadge(origin, badge);
    } else
        protect(parentProcessConnection())->send(Messages::WebProcessProxy::SetAppBadgeFromWorker(origin, badge), 0);
}

#if HAVE(DISPLAY_LINK)
void WebProcess::displayDidRefresh(uint32_t displayID, const DisplayUpdate& displayUpdate)
{
    RELEASE_ASSERT(RunLoop::isMain());
    protect(eventDispatcher())->notifyScrollingTreesDisplayDidRefresh(displayID);
    DisplayRefreshMonitorManager::sharedManager().displayDidRefresh(displayID, displayUpdate);
}
#endif

void WebProcess::setThirdPartyCookieBlockingMode(ThirdPartyCookieBlockingMode thirdPartyCookieBlockingMode, CompletionHandler<void()>&& completionHandler)
{
    if (m_thirdPartyCookieBlockingMode != thirdPartyCookieBlockingMode) {
        m_thirdPartyCookieBlockingMode = thirdPartyCookieBlockingMode;
        if (m_thirdPartyCookieBlockingMode != ThirdPartyCookieBlockingMode::All)
            updateCachedCookiesEnabled();
    }
    completionHandler();
}

void WebProcess::setDomainsWithUserInteraction(HashSet<WebCore::RegistrableDomain>&& domains)
{
    ResourceLoadObserver::singleton().setDomainsWithUserInteraction(WTF::move(domains));
}

void WebProcess::setDomainsWithCrossPageStorageAccess(HashMap<TopFrameDomain, Vector<SubResourceDomain>>&& domains, CompletionHandler<void()>&& completionHandler)
{
    for (auto& [domain, subResourceDomains] : borrow(domains)) {
        for (auto& subResourceDomain : borrow(subResourceDomains)) {
            for (auto& webPage : borrow(m_pageMap).values())
                webPage->addDomainWithPageLevelStorageAccess(domain, subResourceDomain);
        }
    }
    ResourceLoadObserver::singleton().setDomainsWithCrossPageStorageAccess(WTF::move(domains), WTF::move(completionHandler));
}

void WebProcess::sendResourceLoadStatisticsDataImmediately(CompletionHandler<void()>&& completionHandler)
{
    ResourceLoadObserver::singleton().updateCentralStatisticsStore(WTF::move(completionHandler));
}

bool WebProcess::haveStorageAccessQuirksForDomain(const WebCore::RegistrableDomain& domain)
{
    return m_domainsWithStorageAccessQuirks.contains(domain);
}

void WebProcess::updateDomainsWithStorageAccessQuirks(HashSet<WebCore::RegistrableDomain>&& domainsWithStorageAccessQuirks)
{
    m_domainsWithStorageAccessQuirks.clear();
    for (auto&& domain : domainsWithStorageAccessQuirks)
        m_domainsWithStorageAccessQuirks.add(domain);
}

void WebProcess::updateScriptTrackingPrivacyFilter(ScriptTrackingPrivacyRules&& rules)
{
    if (rules.isEmpty())
        return;

    m_scriptTrackingPrivacyFilter = WTF::makeUnique<ScriptTrackingPrivacyFilter>(WTF::move(rules));
}

void WebProcess::updateConsistentPrivacyQuirkFilter(ScriptTrackingPrivacyRules&& rules)
{
    if (rules.isEmpty())
        return;

    m_consistentPrivacyQuirkFilter = WTF::makeUnique<ScriptTrackingPrivacyFilter>(WTF::move(rules));
}

void WebProcess::setChildProcessDebuggabilityEnabled(bool childProcessDebuggabilityEnabled)
{
    m_childProcessDebuggabilityEnabled = childProcessDebuggabilityEnabled;
}

void WebProcess::updateProcessPreferences(const WebPreferencesStore& store)
{
    WebPage::updatePreferencesGenerated(store);

    DatabaseManager::singleton().setIsAvailable(store.getBoolValueForKey(WebPreferencesKey::databasesEnabledKey()));

    setChildProcessDebuggabilityEnabled(store.getBoolValueForKey(WebPreferencesKey::childProcessDebuggabilityEnabledKey()));
    m_gpuProcessTimeoutForTesting = Seconds { store.getDoubleValueForKey(WebPreferencesKey::webProcessGPUProcessTimeoutForTestingKey()) };

#if ENABLE(CONTENT_EXTENSIONS)
    if (auto threshold = store.getUInt32ValueForKey(WebPreferencesKey::iFrameResourceMonitorNetworkUsageThresholdForTestingKey()))
        WebCore::ResourceMonitorChecker::singleton().setNetworkUsageThreshold(threshold, store.getDoubleValueForKey(WebPreferencesKey::iFrameResourceMonitorNetworkUsageThresholdRandomnessForTestingKey()));
#endif

#if ENABLE(VP9) && PLATFORM(COCOA)
    VP9TestingOverrides::singleton().setSWVPDecodersAlwaysEnabled(store.getBoolValueForKey(WebPreferencesKey::sWVPDecodersAlwaysEnabledKey()));
#endif

#if ENABLE(AV1)
    VideoDecoder::setExtendedAV1SoftwareDecoderEnabled(store.getBoolValueForKey(WebPreferencesKey::extendedAV1SoftwareDecoderEnabledKey()));
#endif

#if ENABLE(WIRELESS_PLAYBACK_MEDIA_PLAYER)
    platformStrategies()->mediaStrategy()->setWirelessPlaybackMediaPlayerEnabled(store.getBoolValueForKey(WebPreferencesKey::wirelessPlaybackMediaPlayerEnabledKey()));
#endif

#if ENABLE(GPU_PROCESS) && ENABLE(VIDEO)
    m_videoCodecsDecodedInContentProcess.clear();
    for (auto codec : StringView(store.getStringValueForKey(WebPreferencesKey::mediaVideoCodecIDsDecodedInContentProcessKey())).split(',')) {
        if (auto fourCC = FourCC::fromString(codec))
            m_videoCodecsDecodedInContentProcess.append(*fourCC);
    }
#endif

    // The UI process only merges the preferences of the pages and workers into the shared preferences of
    // the process (see WebProcessProxy::updateSharedPreferences), so do the same here to keep them in sync.
    // Replacing them could drop flags that the UI process considers enabled, and the UI process would then
    // send messages that this process rejects.
    WebKit::updateSharedPreferencesForWebProcess(m_sharedPreferencesForWebProcess, store, isLockdownModeEnabled());
}

void WebProcess::updateRemoteWorkerPreferences(const WebPreferencesStore& store)
{
    updateProcessPreferences(store);

    // The pages set these from their preferences when they are created.
    if (!m_pageMap.isEmpty())
        return;

#if ENABLE(GPU_PROCESS)
    setUseGPUProcessFromPreferences(store);
#endif

#if PLATFORM(COCOA)
    bool shouldBlockIOKit = store.getBoolValueForKey(WebPreferencesKey::useGPUProcessForCanvasRenderingEnabledKey())
        && store.getBoolValueForKey(WebPreferencesKey::useGPUProcessForMediaEnabledKey());
    if (shouldBlockIOKit)
        blockIOKit();
#endif
}

#if ENABLE(GPU_PROCESS)
void WebProcess::setUseGPUProcessFromPreferences(const WebPreferencesStore& store)
{
    bool useGPUProcessForMedia = store.getBoolValueForKey(WebPreferencesKey::useGPUProcessForMediaEnabledKey());
    downcast<WebMediaStrategy>(platformStrategies()->mediaStrategy())->setUseGPUProcess(useGPUProcessForMedia);
#if ENABLE(VIDEO)
    protect(remoteMediaPlayerManager())->setUseGPUProcess(useGPUProcessForMedia);
#endif
#if HAVE(AVASSETREADER)
    protect(remoteImageDecoderAVFManager())->setUseGPUProcess(useGPUProcessForMedia);
#endif
    setUseGPUProcessForCanvasRendering(store.getBoolValueForKey(WebPreferencesKey::useGPUProcessForCanvasRenderingEnabledKey()));
    setUseGPUProcessForMedia(useGPUProcessForMedia);
#if ENABLE(WEBGL) && !PLATFORM(COCOA)
    setUseGPUProcessForWebGL(store.getBoolValueForKey(WebPreferencesKey::useGPUProcessForWebGLEnabledKey()));
#endif
}

void WebProcess::setUseGPUProcessForCanvasRendering(bool useGPUProcessForCanvasRendering)
{
    m_useGPUProcessForCanvasRendering = useGPUProcessForCanvasRendering;
}

#if !PLATFORM(COCOA)
void WebProcess::setUseGPUProcessForDOMRendering(bool useGPUProcessForDOMRendering)
{
    m_useGPUProcessForDOMRendering = useGPUProcessForDOMRendering;
}
#endif

void WebProcess::setUseGPUProcessForMedia(bool useGPUProcessForMedia)
{
    if (useGPUProcessForMedia == m_useGPUProcessForMedia)
        return;

    m_useGPUProcessForMedia = useGPUProcessForMedia;

#if ENABLE(ENCRYPTED_MEDIA)
    auto& cdmFactories = CDMFactory::registeredFactories();
    cdmFactories.clear();
    if (useGPUProcessForMedia)
        protect(cdmFactory())->registerFactory(cdmFactories);
    else
        CDMFactory::platformRegisterFactories(cdmFactories);
#endif

#if USE(AUDIO_SESSION)
    if (useGPUProcessForMedia)
        AudioSession::setSharedSession(RemoteAudioSession::create(*this));
    else
        AudioSession::setSharedSession(AudioSession::create());
#endif

#if PLATFORM(IOS_FAMILY)
    if (useGPUProcessForMedia)
        MediaSessionHelper::setSharedHelper(adoptRef(*new RemoteMediaSessionHelper()));
    else
        MediaSessionHelper::resetSharedHelper();
#endif

#if ENABLE(LEGACY_ENCRYPTED_MEDIA)
    if (useGPUProcessForMedia)
        protect(legacyCDMFactory())->registerFactory();
    else
        LegacyCDM::resetFactories();
#endif

    if (useGPUProcessForMedia)
        Ref { mediaEngineConfigurationFactory() }->registerFactory();
    else
        WebCore::PlatformMediaEngineConfigurationFactory::resetFactories();

    if (useGPUProcessForMedia) {
        WebCore::AudioHardwareListener::setCreationFunction([] (WebCore::AudioHardwareListener::Client& client) {
            return RemoteAudioHardwareListener::create(client);
        });
    } else
        WebCore::AudioHardwareListener::resetCreationFunction();

    if (useGPUProcessForMedia) {
        WebCore::RemoteCommandListener::setCreationFunction([] (WebCore::RemoteCommandListenerClient& client) {
            return RemoteRemoteCommandListener::create(client);
        });
    } else
        WebCore::RemoteCommandListener::resetCreationFunction();

#if PLATFORM(COCOA)
    if (useGPUProcessForMedia) {
        SystemBatteryStatusTestingOverrides::singleton().setConfigurationChangedCallback([this, protectedThis = Ref { *this }] (bool forceUpdate) {
            protect(ensureGPUProcessConnection())->updateMediaConfiguration(forceUpdate);
        });
#if ENABLE(VP9)
        VP9TestingOverrides::singleton().setConfigurationChangedCallback([this, protectedThis = Ref { *this }] (bool forceUpdate) {
            protect(ensureGPUProcessConnection())->updateMediaConfiguration(forceUpdate);
        });
#endif
    } else {
        SystemBatteryStatusTestingOverrides::singleton().setConfigurationChangedCallback(nullptr);
#if ENABLE(VP9)
        VP9TestingOverrides::singleton().setConfigurationChangedCallback(nullptr);
#endif
    }
#endif
}

bool WebProcess::shouldUseRemoteRenderingFor(RenderingPurpose purpose)
{
    switch (purpose) {
    case RenderingPurpose::Canvas:
        return m_useGPUProcessForCanvasRendering;
    case RenderingPurpose::DOM:
    case RenderingPurpose::LayerBacking:
    case RenderingPurpose::Snapshot:
    case RenderingPurpose::ShareableSnapshot:
#if PLATFORM(COCOA)
        return true;
#else
        return m_useGPUProcessForDOMRendering;
#endif
    case RenderingPurpose::MediaPainting:
        return m_useGPUProcessForMedia;
    case RenderingPurpose::ShareableLocalSnapshot:
    case RenderingPurpose::Unspecified:
        return false;
    }
    return false;
}

#if ENABLE(WEBGL) && !PLATFORM(COCOA)
void WebProcess::setUseGPUProcessForWebGL(bool useGPUProcessForWebGL)
{
    m_useGPUProcessForWebGL = useGPUProcessForWebGL;
}

bool WebProcess::shouldUseRemoteRenderingForWebGL() const
{
#if USE(COORDINATED_GRAPHICS)
#if USE(GBM)
    return m_useGPUProcessForWebGL && WebCore::GraphicsContextGLGBM::checkRequirements();
#else
    return false;
#endif
#else
    return m_useGPUProcessForWebGL;
#endif
}
#endif // ENABLE(WEBGL) && !PLATFORM(COCOA)

#endif // ENABLE(GPU_PROCESS)

#if ENABLE(MEDIA_STREAM)
SpeechRecognitionRealtimeMediaSourceManager& WebProcess::ensureSpeechRecognitionRealtimeMediaSourceManager() LIFETIME_BOUND
{
    if (!m_speechRecognitionRealtimeMediaSourceManager)
        lazyInitialize(m_speechRecognitionRealtimeMediaSourceManager, makeUniqueWithoutRefCountedCheck<SpeechRecognitionRealtimeMediaSourceManager>(*this));

    return *m_speechRecognitionRealtimeMediaSourceManager;
}
#endif

#if ENABLE(GPU_PROCESS) && ENABLE(LEGACY_ENCRYPTED_MEDIA)
RemoteLegacyCDMFactory& WebProcess::legacyCDMFactory() LIFETIME_BOUND
{
    return *supplement<RemoteLegacyCDMFactory>();
}
#endif

#if ENABLE(GPU_PROCESS) && ENABLE(ENCRYPTED_MEDIA)
RemoteCDMFactory& WebProcess::cdmFactory() LIFETIME_BOUND
{
    return *supplement<RemoteCDMFactory>();
}
#endif

#if ENABLE(GPU_PROCESS)
RemoteMediaEngineConfigurationFactory& WebProcess::mediaEngineConfigurationFactory() LIFETIME_BOUND
{
    return *supplement<RemoteMediaEngineConfigurationFactory>();
}
#endif

RefPtr<WebTransportSession> WebProcess::webTransportSession(WebTransportSessionIdentifier identifier)
{
    Locker locker { m_webTransportSessionsLock };
    return m_webTransportSessions.get(identifier).get();
}

void WebProcess::addWebTransportSession(WebTransportSessionIdentifier identifier, WebTransportSession& session)
{
    Locker locker { m_webTransportSessionsLock };
    ASSERT(!m_webTransportSessions.contains(identifier));
    m_webTransportSessions.set(identifier, session);
}

void WebProcess::removeWebTransportSession(WebTransportSessionIdentifier identifier)
{
    Locker locker { m_webTransportSessionsLock };
    ASSERT(m_webTransportSessions.contains(identifier));
    m_webTransportSessions.remove(identifier);
}

void WebProcess::updateCachedCookiesEnabled()
{
    for (auto& document : Document::allDocuments())
        document->updateCachedCookiesEnabled();
}

bool WebProcess::requiresScriptTrackingPrivacyProtections(const URL& url, const SecurityOrigin& topOrigin) const
{
    return m_scriptTrackingPrivacyFilter && m_scriptTrackingPrivacyFilter->matches(url, topOrigin);
}

bool WebProcess::requiresScriptTrackingPrivacyProtections(const Vector<String>& cnameChain, const SecurityOrigin& topOrigin) const
{
    if (!m_scriptTrackingPrivacyFilter)
        return false;

    return std::ranges::any_of(cnameChain, [&](auto& host) {
        return m_scriptTrackingPrivacyFilter->matches(host, topOrigin);
    });
}

bool WebProcess::shouldAllowScriptAccess(const URL& url, const SecurityOrigin& topOrigin, ScriptTrackingPrivacyCategory category) const
{
    return !m_scriptTrackingPrivacyFilter || m_scriptTrackingPrivacyFilter->shouldAllowAccess(url, topOrigin, category);
}

bool WebProcess::requiresConsistentPrivacyQuirkForDomain(const URL& url) const
{
    return m_consistentPrivacyQuirkFilter && m_consistentPrivacyQuirkFilter->matches(url, SecurityOrigin::create(url));
}

void WebProcess::enableMediaPlayback()
{
    m_mediaPlaybackEnabled = true;

#if USE(AUDIO_SESSION)
    if (!WebCore::AudioSession::enableMediaPlayback())
        return;
#endif

#if ENABLE(ROUTING_ARBITRATION)
    lazyInitialize(m_routingArbitrator, makeUniqueWithoutRefCountedCheck<AudioSessionRoutingArbitrator>(*this));
#endif
}

#if ENABLE(CONTENT_EXTENSIONS)
void WebProcess::setResourceMonitorContentRuleList(WebCompiledContentRuleListData&& ruleListData)
{
    WEBPROCESS_RELEASE_LOG(ResourceMonitoring, "setResourceMonitorContentRuleList");

    RefPtr compiledContentRuleList = WebCompiledContentRuleList::create(WTF::move(ruleListData));
    if (!compiledContentRuleList) {
        WEBPROCESS_RELEASE_LOG_ERROR(ResourceMonitoring, "setResourceMonitorContentRuleList: Failed to create rule list");
        return;
    }

    WebCore::ContentExtensions::ContentExtensionsBackend backend;
    auto identifier = compiledContentRuleList->data().identifier;
    backend.addContentExtension(identifier, compiledContentRuleList.releaseNonNull(), { }, ContentExtensions::ContentExtension::ShouldCompileCSS::No);

    WebCore::ResourceMonitorChecker::singleton().setContentRuleList(WTF::move(backend));
}

void WebProcess::setResourceMonitorContentRuleListAsync(WebCompiledContentRuleListData&& ruleListData, CompletionHandler<void()>&& completionHandler)
{
    WEBPROCESS_RELEASE_LOG(ResourceMonitoring, "setResourceMonitorContentRuleListAsync");
    setResourceMonitorContentRuleList(WTF::move(ruleListData));
    completionHandler();
}
#endif

void WebProcess::didReceiveRemoteCommand(PlatformMediaSession::RemoteControlCommandType type, const PlatformMediaSession::RemoteCommandArgument& argument, std::optional<WebCore::MediaSessionIdentifier> targetSession)
{
    if (!targetSession) {
        // The GPU process named no target session for this process. Let every page's manager re-select
        // locally rather than drop the command.
        for (auto& page : borrow(m_pageMap).values())
            page->didReceiveRemoteCommand(type, argument, std::nullopt);
        return;
    }

    // The GPU process elected one session, and at most one page's manager owns it.
    for (auto& page : borrow(m_pageMap).values()) {
        if (page->didReceiveRemoteCommand(type, argument, targetSession))
            return;
    }

    // The elected session went away or stopped accepting commands between the election and now. Fall back to
    // local re-selection rather than drop the command. Best effort only: m_pageMap has no stable order, and a
    // page can have a manager of its own, so there is no cross-page current-session order to follow here.
    for (auto& page : borrow(m_pageMap).values()) {
        if (page->didReceiveRemoteCommand(type, argument, std::nullopt))
            return;
    }
}

void WebProcess::contentWorldDestroyed(ContentWorldIdentifier identifier)
{
    WebUserContentController::removeContentWorld(identifier);
}

#if ENABLE(OFFSCREEN_CANVAS) && ENABLE(GPU_PROCESS)
void WebProcess::commitOffscreenCanvasPlaceholderFrame(WebCore::PlaceholderRenderingContextIdentifier identifier, WebCore::ImageBufferTransferHandle&& transferHandle, WebCore::PlaceholderFrameIdentifier frame, bool originClean, bool opaque, CompletionHandler<void(bool)>&& completionHandler)
{
    // Always true, only false if this processed crashed.
    completionHandler(true);

    if (WebCore::PlaceholderRenderingContextSource::commitFrameFromAnotherProcess(identifier, transferHandle, frame, originClean, opaque))
        return;

    if (!m_pageMap.isEmpty()) {
        Ref page = m_pageMap.begin()->value;
        if (protect(page->ensureRemoteRenderingBackendProxy())->takeTransferredBuffer(transferHandle))
            return;
    }
    releaseTransferredImageBuffer(transferHandle.identifier);
}

void WebProcess::releaseTransferredImageBuffer(WebCore::ImageBufferTransferIdentifier identifier)
{
    assertIsMainRunLoop();
    // The buffer went with the GPU process if there is no connection to it.
    if (RefPtr gpuProcessConnection = existingGPUProcessConnection())
        gpuProcessConnection->connection().send(Messages::GPUConnectionToWebProcess::ReleaseTransferredImageBuffer(identifier), 0);
}
#endif

} // namespace WebKit

#undef RELEASE_LOG_SESSION_ID
#undef WEBPROCESS_RELEASE_LOG
#undef WEBPROCESS_RELEASE_LOG_ERROR
