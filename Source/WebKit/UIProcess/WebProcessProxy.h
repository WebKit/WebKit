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

#pragma once

#include "APIUserInitiatedAction.h"
#include "AuxiliaryProcessProxy.h"
#include "BackgroundProcessResponsivenessTimer.h"
#include "EnhancedSecurity.h"
#include "GPUProcessConnectionIdentifier.h"
#if ENABLE(GPU_PROCESS)
#include "GPUProcessProxy.h"
#endif
#include "LoadedWebArchive.h"
#include "MessageReceiverMap.h"
#include "NetworkProcessProxy.h"
#include "PageClient.h"
#include "ProcessCrossOriginIsolation.h"
#include "ProcessLauncher.h"
#include "ProcessThrottler.h"
#include "RemoteSnapshotIdentifier.h"
#include "RemoteWorkerInitializationData.h"
#include "ResponsivenessTimer.h"
#include "ScopedActiveMessageReceiveQueue.h"
#include "SharedPreferencesForWebProcess.h"
#include "SpeechRecognitionServer.h"
#include "Untrusted.h"
#include "UserContentControllerIdentifier.h"
#include "VisibleWebPageCounter.h"
#include "WebPageProxyIdentifier.h"
#include "WebPermissionControllerProxy.h"
#include "WebProcessCreationParameters.h"
#include <WebCore/CertificateInfo.h>
#include <WebCore/CrossOriginMode.h>
#include <WebCore/FrameIdentifier.h>
#include <WebCore/MediaProducer.h>
#include <WebCore/PageIdentifier.h>
#include <WebCore/ProcessIdentifier.h>
#include <WebCore/ProcessIdentity.h>
#include <WebCore/RenderingMode.h>
#include <WebCore/SecurityOriginData.h>
#include <WebCore/ServiceWorkerIdentifier.h>
#include <WebCore/SharedStringHash.h>
#include <WebCore/Site.h>
#include <WebCore/UserGestureTokenIdentifier.h>
#include <pal/SessionID.h>
#include <wtf/Forward.h>
#include <wtf/HashCountedSet.h>
#include <wtf/HashMap.h>
#include <wtf/HashSet.h>
#include <wtf/Logger.h>
#include <wtf/MachSendRight.h>
#include <wtf/MemoryPressureHandler.h>
#include <wtf/RefCounted.h>
#include <wtf/RefPtr.h>
#include <wtf/RobinHoodHashSet.h>
#include <wtf/Seconds.h>
#include <wtf/SwiftBridging.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/UUID.h>
#include <wtf/WeakHashMap.h>
#include <wtf/WeakHashSet.h>

#if HAVE(MEDIA_ACCESSIBILITY_FRAMEWORK)
#include <WebCore/CaptionUserPreferences.h>
#endif

#if HAVE(DISPLAY_LINK)
#include "DisplayLinkObserverID.h"
#include "DisplayLinkProcessProxyClient.h"
#endif

#if ENABLE(LOGD_BLOCKING_IN_WEBCONTENT)
#include "LogStream.h"
#include "LogStreamIdentifier.h"
#endif

#if ENABLE(REMOTE_INSPECTOR) && PLATFORM(COCOA)
#include "ServiceWorkerDebuggableProxy.h"
#endif

#if ENABLE(WEBASSEMBLY_DEBUGGER) && ENABLE(REMOTE_INSPECTOR)
#include "WasmDebuggerDebuggable.h"
#endif

#if ENABLE(OFFSCREEN_CANVAS) && ENABLE(GPU_PROCESS)
#include "ImageBufferBackendHandle.h"
#include <WebCore/ImageBuffer.h>
#include <WebCore/PlaceholderFrameIdentifier.h>
#include <WebCore/PlaceholderRenderingContextIdentifier.h>
#include <WebCore/PlatformLayerIdentifier.h>
#endif

namespace API {
class Navigation;
class PageConfiguration;
}

namespace WebCore {
class ColorSpace;
class DeferrableOneShotTimer;
class ResourceRequest;
struct CryptoKeyData;
struct NotificationData;
struct PluginInfo;
struct PrewarmInformation;
struct WebProcessCreationParameters;
struct WrappedCryptoKey;

enum class AccessibilityMode : uint8_t;
enum class PermissionName : uint8_t;
enum class ThirdPartyCookieBlockingMode : uint8_t;
using FramesPerSecond = unsigned;
using PlatformDisplayID = uint32_t;
}

namespace WTF {
class TextStream;
}

namespace WebKit {

class AudioSessionRoutingArbitratorProxy;
class FrameState;
class JavaScriptEvaluationResult;
class ModelProcessProxy;
class ProvisionalPageProxy;
class RemotePageProxy;
class SuspendedPageProxy;
class UserMediaCaptureManagerProxy;
class VisitedLinkStore;
class WebBackForwardListItem;
class WebCompiledContentRuleList;
class WebCompiledContentRuleListData;
class WebFrameProxy;
class WebLockRegistryProxy;
class WebPageGroup;
class WebPageProxy;
class WebPreferences;
class WebProcessPool;
class WebUserContentControllerProxy;
class WebsiteDataStore;

struct BidiPreloadScripts;
struct CoreIPCAuditToken;
struct GPUProcessConnectionParameters;
struct ModelProcessConnectionParameters;
struct PageProcessTermination;
struct ScriptMessageHandlerIdentifierType;
struct UserContentControllerIdentifierType;
struct UserMessage;
struct WebNavigationDataStore;
struct WebPageCreationParameters;
struct WebPreferencesStore;
struct WebsiteData;

enum class ProcessTerminationReason : uint8_t;
enum class ProcessThrottleState : uint8_t;
enum class RemoteWorkerType : uint8_t;
enum class SelectionInSnapshot : bool;
enum class WebsiteDataType : uint32_t;

#if ENABLE(MEDIA_STREAM)
class SpeechRecognitionRemoteRealtimeMediaSourceManager;
#endif

using ScriptMessageHandlerIdentifier = ObjectIdentifier<ScriptMessageHandlerIdentifierType>;
using UserContentControllerIdentifier = ObjectIdentifier<UserContentControllerIdentifierType>;
enum ForegroundWebProcessCounterType { };
typedef RefCounter<ForegroundWebProcessCounterType> ForegroundWebProcessCounter;
typedef ForegroundWebProcessCounter::Token ForegroundWebProcessToken;
enum BackgroundWebProcessCounterType { };
typedef RefCounter<BackgroundWebProcessCounterType> BackgroundWebProcessCounter;
typedef BackgroundWebProcessCounter::Token BackgroundWebProcessToken;
enum WebProcessWithAudibleMediaCounterType { };
using WebProcessWithAudibleMediaCounter = RefCounter<WebProcessWithAudibleMediaCounterType>;
using WebProcessWithAudibleMediaToken = WebProcessWithAudibleMediaCounter::Token;
enum WebProcessWithMediaStreamingCounterType { };
using WebProcessWithMediaStreamingCounter = RefCounter<WebProcessWithMediaStreamingCounterType>;
using WebProcessWithMediaStreamingToken = WebProcessWithMediaStreamingCounter::Token;
enum class CheckBackForwardList : bool { No, Yes };
enum class LockdownMode : bool { Disabled, Enabled };

class WebProcessProxy final : public AuxiliaryProcessProxy {
    WTF_MAKE_TZONE_ALLOCATED(WebProcessProxy);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(WebProcessProxy);
public:
    using WebPageProxyMap = HashMap<WebPageProxyIdentifier, WeakRef<WebPageProxy>>;
    using UserInitiatedActionByAuthorizationTokenMap = HashMap<WTF::UUID, Ref<API::UserInitiatedAction>>;
    using UserInitiatedActionMap = HashMap<WebCore::UserGestureTokenIdentifier, Ref<API::UserInitiatedAction>>;

    enum class IsPrewarmed : bool { No, Yes };

    enum class ShouldLaunchProcess : bool { No, Yes };
    using LockdownMode = WebKit::LockdownMode;
    enum class EnableWebAssemblyDebugger : bool { No, Yes };
    enum class CreateSandboxExtensionForNetworkingProcess : bool { No, Yes };

    enum class IsolatedProcessType : uint8_t {
        Unspecified,
        MainFrame,
        SubFrame,
        Shared
    };

    static Ref<WebProcessProxy> create(WebProcessPool&, WebsiteDataStore*, LockdownMode, EnhancedSecurity, IsPrewarmed, ProcessCrossOriginIsolation = ProcessCrossOriginIsolation::None, ShouldLaunchProcess = ShouldLaunchProcess::Yes);

    static Ref<WebProcessProxy> createForRemoteWorkers(RemoteWorkerType, WebProcessPool&, WebCore::Site&&, WebsiteDataStore&, WebCore::CrossOriginMode, LockdownMode, EnhancedSecurity);

    ~WebProcessProxy();

    static void forWebPagesWithOrigin(PAL::SessionID, const WebCore::SecurityOriginData&, NOESCAPE const Function<void(WebPageProxy&)>&);
    void addAllowedFirstPartyForCookies(const WebCore::Site&, LoadedWebArchive);
    const std::pair<LoadedWebArchive, HashSet<WebCore::Site>>& allowedFirstPartiesForCookiesData() const LIFETIME_BOUND { return m_allowedFirstPartiesForCookies; }
    bool hasCommittedWebArchive() const { return m_hasCommittedWebArchive; }
    void setHasCommittedWebArchive() { m_hasCommittedWebArchive = true; }

    void initializeWebProcess(WebProcessCreationParameters&&);

    unsigned suspendedPageCount() const;
    void addSuspendedPageProxy(SuspendedPageProxy&);
    void removeSuspendedPageProxy(SuspendedPageProxy&);

    WebProcessPool* processPoolIfExists() const;
    inline WebProcessPool& processPool() const; // This function is implemented in WebProcessPool.h.

    std::optional<SharedPreferencesForWebProcess> sharedPreferencesForWebProcess() const { return m_sharedPreferencesForWebProcess; }
    const SharedPreferencesForWebProcess& sharedPreferencesForWebProcessValue() const LIFETIME_BOUND { return m_sharedPreferencesForWebProcess; }
    std::optional<SharedPreferencesForWebProcess> updateSharedPreferences(const WebPreferencesStore&);
    void didSyncSharedPreferencesForWebProcessWithNetworkProcess(uint64_t syncedPreferencesVersion);
#if ENABLE(GPU_PROCESS)
    void didSyncSharedPreferencesForWebProcessWithGPUProcess(uint64_t syncedPreferencesVersion);
#endif
#if ENABLE(MODEL_PROCESS)
    void didSyncSharedPreferencesForWebProcessWithModelProcess(uint64_t syncedPreferencesVersion);
#endif
    void waitForSharedPreferencesForWebProcessToSync(uint64_t sharedPreferencesVersion, CompletionHandler<void(bool success)>&&);

    enum class SiteState : uint8_t { NotYetSpecified, MultipleSites, SharedProcess };
    const std::expected<WebCore::Site, SiteState>& site() const LIFETIME_BOUND { return m_site; }

    bool isSharedProcess() const { return !m_site && m_site.error() == SiteState::SharedProcess; }
    const std::optional<WebCore::Site>& sharedProcessMainFrameSite() const LIFETIME_BOUND { return m_sharedProcessMainFrameSite; }
    void addSharedProcessDomain(const WebCore::RegistrableDomain&);
    const HashSet<WebCore::RegistrableDomain>& sharedProcessDomains() const LIFETIME_BOUND { return m_sharedProcessDomains; }

    // The only registrable domains this process's cookie IPC may name: those of every site it has hosted frames
    // for under site isolation, kept after the frames go away because their unload handlers can still use cookies.
    // std::nullopt means any, before the process is used for site isolation or once it hosts unrecorded sites.
    std::optional<HashSet<WebCore::RegistrableDomain>> hostedDomains() const;
    void setMayHostAnySite();

    IsolatedProcessType isolatedProcessType() const { return m_isolatedProcessType; }
    void setIsolatedProcessType(IsolatedProcessType, std::optional<WebCore::Site> mainFrameSite);
    const std::optional<WebCore::Site>& mainFrameSite() const LIFETIME_BOUND { return m_mainFrameSite; }

    enum class WillShutDown : bool { No, Yes };
    void setIsInProcessCache(bool, WillShutDown = WillShutDown::No);
    bool isInProcessCache() const { return m_isInProcessCache; }

    WebCore::CertificateInfo certificateInfoForHostAndPort(const String&) const;
    void setCertificateInfoForHostAndPort(String&&, WebCore::CertificateInfo&&);

    void enableRemoteWorkers(RemoteWorkerType, const WebUserContentControllerProxy&);
    void disableRemoteWorkers(OptionSet<RemoteWorkerType>);

    WebsiteDataStore* websiteDataStore() const { ASSERT(m_websiteDataStore); return m_websiteDataStore.get(); }
    bool hasWebsiteDataStore() const { return !!m_websiteDataStore; }
    void setWebsiteDataStore(WebsiteDataStore&);
    
    NODELETE PAL::SessionID sessionID() const;

    static unsigned runningProcessCount();
    static bool isNearingProcessCountLimit();
    static bool hasReachedProcessCountLimit();
    NODELETE static void setProcessCountLimit(unsigned);

    static void reclaimProcessesIfNeeded();
    static void scheduleReclaimProcessesIfNeeded();

    static RefPtr<WebProcessProxy> processForIdentifier(WebCore::ProcessIdentifier);
    static Ref<WebProcessProxy> fromConnection(const IPC::Connection&);
    static Vector<Ref<WebProcessProxy>> allProcesses();
    NODELETE static WebPageProxy* webPage(WebPageProxyIdentifier);
    NODELETE static WebPageProxy* webPage(WebCore::PageIdentifier);
    NODELETE static WebPageProxy* audioCapturingWebPage();
#if ENABLE(WEBXR)
    static WebPageProxy* webPageWithActiveXRSession();
#endif
    Ref<WebPageProxy> createWebPage(PageClient&, Ref<API::PageConfiguration>&&);

    enum class BeginsUsingDataStore : bool { No, Yes };
    void addExistingWebPage(WebPageProxy&, BeginsUsingDataStore);

    enum class EndsUsingDataStore : bool { No, Yes };
    void removeWebPage(WebPageProxy&, EndsUsingDataStore);

    void sendPageCloseMessage(std::optional<WebPageProxyIdentifier>, WebCore::PageIdentifier, CompletionHandler<void()>&& = [] { });
    void addPagePendingClose(WebPageProxyIdentifier);
    void removePagePendingClose(WebPageProxyIdentifier);
    bool isPagePendingClose(WebPageProxyIdentifier pageID) const { return m_pagesPendingClose.contains(pageID); }

    void addProvisionalPageProxy(ProvisionalPageProxy&);
    void removeProvisionalPageProxy(ProvisionalPageProxy&);
    void addRemotePageProxy(RemotePageProxy&);
    void removeRemotePageProxy(RemotePageProxy&);
    void forEachWebPage(NOESCAPE const Function<void(WebPageProxy&, WebCore::PageIdentifier)>&);

#if ENABLE(WEBDRIVER_BIDI)
    void setBidiPreloadScripts(WebCore::PageIdentifier, const BidiPreloadScripts&, CompletionHandler<void()>&&);
#endif

    Vector<Ref<WebPageProxy>> pages() const;
    Vector<Ref<WebPageProxy>> mainPages() const;
    unsigned pageCount() const { return m_pageMap.size(); }
    unsigned provisionalPageCount() const;
    unsigned visiblePageCount() const { return m_visiblePageCounter.value(); }

    // Unlike visiblePageCount(), this also accounts for pages this process only serves a subframe
    // or a provisional load for.
    bool hasVisiblePage() const;

    Vector<WeakPtr<RemotePageProxy>> remotePages() const;
    unsigned remotePageCount() const;

    void activePagesDomainsForTesting(CompletionHandler<void(Vector<String>&&)>&&); // This is what is reported to ActivityMonitor.
    void unhandledMessagesForTesting(CompletionHandler<void(std::optional<uint64_t>, Vector<String>&&)>&&);

#if ENABLE(NOTIFY_BLOCKING)
    void getNotifyStateForTesting(const String&, CompletionHandler<void(std::optional<uint64_t>)>&&);
#endif

#if ENABLE(SCRIPT_SOURCE_PROFILING) && ENABLE(IPC_TESTING_API)
    void flushScriptSourceProfilerForTesting(CompletionHandler<void()>&&);
#endif

    bool isRunningServiceWorkers() const { return !!m_serviceWorkerInformation; }
    bool isStandaloneServiceWorkerProcess() const { return isRunningServiceWorkers() && !pageCount(); }
    bool isRunningSharedWorkers() const { return !!m_sharedWorkerInformation; }
    bool isStandaloneSharedWorkerProcess() const { return isRunningSharedWorkers() && !pageCount(); }
    bool hasSharedWorkerClientProcessWithPages() const;
    bool isRunningWorkers() const { return m_sharedWorkerInformation || m_serviceWorkerInformation; }
    std::optional<WebPageProxyIdentifier> remoteWorkerPageProxyID(RemoteWorkerType) const;

    NODELETE bool isDummyProcessProxy() const;

    bool isPrintProcess() const { return m_isPrintProcess; }
    void setIsPrintProcess() { m_isPrintProcess = true; }

    void didCreateWebPageInProcess(WebCore::PageIdentifier);

    bool hasCommittedClientOrigin(const WebCore::ClientOrigin&) const;
    void didCommitLoadClientOrigin(WebCore::ClientOrigin&&);
    bool hasCommittedStorageClientOrigin(const WebCore::ClientOrigin&) const;
    void didCommitStorageClientOrigin(WebCore::ClientOrigin&&);
    void didBecomeRemoteWorkerHostForSite(const WebCore::Site&);

    void addVisitedLinkStoreUser(VisitedLinkStore&, WebPageProxyIdentifier);
    void removeVisitedLinkStoreUser(VisitedLinkStore&, WebPageProxyIdentifier);

    void recordUserGestureAuthorizationToken(WebCore::PageIdentifier, WTF::UUID);
    RefPtr<API::UserInitiatedAction> userInitiatedActivity(std::optional<WebCore::UserGestureTokenIdentifier>);
    RefPtr<API::UserInitiatedAction> userInitiatedActivity(WebCore::PageIdentifier, std::optional<WTF::UUID>, std::optional<WebCore::UserGestureTokenIdentifier>);

    void consumeIfNotVerifiablyFromUIProcess(WebCore::PageIdentifier, API::UserInitiatedAction&, std::optional<WTF::UUID>);

    NODELETE bool isResponsive() const;

    VisibleWebPageToken visiblePageToken() const;

    void addPreviouslyApprovedFileURL(const URL&);
    void addPreviouslyApprovedFileURLsFromFrameStateTree(const FrameState&);
    bool wasPreviouslyApprovedFileURL(const URL&) const;
    bool hasGrantedSandboxExtensionForFile(const URL&) const;

    bool isAssociatedWithPage(WebPageProxyIdentifier) const;

    void updateTextCheckerState();

    void willAcquireUniversalFileReadSandboxExtension() { m_mayHaveUniversalFileReadSandboxExtension = true; }
    void assumeReadAccessToBaseURL(WebPageProxy&, const String&, CompletionHandler<void()>&&, CreateSandboxExtensionForNetworkingProcess = CreateSandboxExtensionForNetworkingProcess::No);
    void assumeReadAccessToBaseURLs(WebPageProxy&, const Vector<String>&, CompletionHandler<void()>&&);
    bool hasAssumedReadAccessToURL(const URL&) const;

    bool checkURLReceivedFromWebProcess(const String&, CheckBackForwardList = CheckBackForwardList::Yes);
    bool checkURLReceivedFromWebProcess(const URL&, CheckBackForwardList = CheckBackForwardList::Yes);

    static bool fullKeyboardAccessEnabled();

#if HAVE(MOUSE_DEVICE_OBSERVATION)
    static void notifyHasMouseDeviceChanged(bool hasMouseDevice);
#endif

#if HAVE(STYLUS_DEVICE_OBSERVATION)
    static void notifyHasStylusDeviceChanged(bool hasStylusDevice);
#endif

    void fetchWebsiteData(PAL::SessionID, OptionSet<WebsiteDataType>, CompletionHandler<void(WebsiteData)>&&);
    void deleteWebsiteData(PAL::SessionID, OptionSet<WebsiteDataType>, WallTime modifiedSince, CompletionHandler<void()>&&);
    void deleteWebsiteDataForOrigins(PAL::SessionID, OptionSet<WebsiteDataType>, const Vector<WebCore::SecurityOriginData>&, CompletionHandler<void()>&&);

    void setThirdPartyCookieBlockingMode(WebCore::ThirdPartyCookieBlockingMode, CompletionHandler<void()>&&);
#if ENABLE(OPT_IN_PARTITIONED_COOKIES)
    void setOptInCookiePartitioningEnabled(bool);
#endif

    void didPostMessage(WebPageProxyIdentifier, UserContentControllerIdentifier, FrameInfoData&&, ScriptMessageHandlerIdentifier, JavaScriptEvaluationResult&&, CompletionHandler<void(std::expected<WebKit::JavaScriptEvaluationResult, String>&&)>&&);
    void didPostLegacySynchronousMessage(WebPageProxyIdentifier, UserContentControllerIdentifier, FrameInfoData&&, ScriptMessageHandlerIdentifier, JavaScriptEvaluationResult&&, CompletionHandler<void(std::expected<JavaScriptEvaluationResult, String>&&)>&&);

    void ensureMediaKeysStorageDirectory(WebCore::FrameIdentifier);

    void enableSuddenTermination();
    void disableSuddenTermination();
    bool isSuddenTerminationEnabled() { return !m_numberOfTimesSuddenTerminationWasDisabled; }

    bool detectAndHandleTermination();
    void requestTermination(ProcessTerminationReason, std::optional<IPC::MessageName> invalidMessageName = std::nullopt);

    RefPtr<API::Object> transformHandlesToObjects(API::Object*);
    static RefPtr<API::Object> transformObjectsToHandles(API::Object*);

    void windowServerConnectionStateChanged();

    void isResponsive(CompletionHandler<void(bool isWebProcessResponsive)>&&);
    void isResponsiveWithLazyStop();
    void didReceiveBackgroundResponsivenessPing();

    SystemMemoryPressureStatus memoryPressureStatus() const { return m_memoryPressureStatus; }
    void memoryPressureStatusChanged(SystemMemoryPressureStatus);

#if ENABLE(WEB_PROCESS_SUSPENSION_DELAY)
    void updateWebProcessSuspensionDelay();
#endif

    void processTerminated();

    void didExceedCPULimit();
    void didExceedActiveMemoryLimit();
    void didExceedInactiveMemoryLimit();
    void didExceedMemoryFootprintThreshold(uint64_t);

    void didCommitProvisionalLoad() { m_hasCommittedAnyProvisionalLoads = true; }
    bool hasCommittedAnyProvisionalLoads() const { return m_hasCommittedAnyProvisionalLoads; }

    void didCommitMeaningfulProvisionalLoad() { m_hasCommittedAnyMeaningfulProvisionalLoads = true; }
    bool hasCommittedAnyMeaningfulProvisionalLoads() const { return m_hasCommittedAnyMeaningfulProvisionalLoads; }

#if PLATFORM(WATCHOS)
    void startBackgroundActivityForFullscreenInput();
    void endBackgroundActivityForFullscreenInput();
#endif

    bool isPrewarmed() const { return m_isPrewarmed; }
    void markIsNoLongerInPrewarmedPool();

    bool isForeground() const { return !!m_foregroundToken; }
    bool isBackground() const { return !!m_backgroundToken; }

#if PLATFORM(COCOA)
    static const Vector<String>& mediaMIMETypes();
    void cacheMediaMIMETypes(const Vector<String>&);
    void cacheMediaSourceTypeSupported(const String& type, bool isSupported);

    void setTaskNamePort(MachSendRight&&);
    const MachSendRight& taskNamePort() const LIFETIME_BOUND { return m_taskNamePort; }
    void processIsReadyToExit();
#endif

#if PLATFORM(IOS_FAMILY) && ENABLE(UIPROCESS_PERIODIC_MEMORY_MONITOR)
    void didComputeAvailableMemory(uint64_t availableMemory);
#endif

#if HAVE(DISPLAY_LINK)
    DisplayLink::Client& displayLinkClient() LIFETIME_BOUND { return m_displayLinkClient; }
    std::optional<unsigned> nominalFramesPerSecondForDisplay(WebCore::PlatformDisplayID);

    void startDisplayLink(DisplayLinkObserverID, WebCore::PlatformDisplayID, WebCore::FramesPerSecond);
    void stopDisplayLink(DisplayLinkObserverID, WebCore::PlatformDisplayID);
    void setDisplayLinkPreferredFramesPerSecond(DisplayLinkObserverID, WebCore::PlatformDisplayID, WebCore::FramesPerSecond);
    void setDisplayLinkForDisplayWantsFullSpeedUpdates(WebCore::PlatformDisplayID, bool wantsFullSpeedUpdates);
#endif

    // Called when the web process has crashed or we know that it will terminate soon.
    // Will potentially cause the WebProcessProxy object to be freed.
    void shutDown();

    enum ShutdownPreventingScopeType { };
    using ShutdownPreventingScopeCounter = RefCounter<ShutdownPreventingScopeType>;
    ShutdownPreventingScopeCounter::Token shutdownPreventingScope() { return m_shutdownPreventingScopeCounter.count(); }
#if ENABLE(GPU_PROCESS)
    void didCreateGPUProcessConnection();
    static void setGPUProcessShutdownPreventingScopeTimeoutForTesting(Seconds);
#endif

    void didStartProvisionalLoadForMainFrame(const URL&);
    void didCommitMainFrameLoad(const URL&);
    void didStartUsingProcessForSiteIsolation(const std::optional<WebCore::Site>&, const WebCore::Site& mainFrameSite);

    // ProcessThrottlerClient
    void sendPrepareToSuspend(IsSuspensionImminent, double remainingRunTime, CompletionHandler<void()>&&) final;
    void sendProcessDidResume(ResumeReason) final;
    void didChangeThrottleState(ProcessThrottleState) final;
    void didInvalidateAllActivities() final;
    void prepareToDropLastAssertion(CompletionHandler<void()>&&) final;
    void didDropLastAssertion() final;

#if PLATFORM(COCOA)
    enum SandboxExtensionType : uint32_t {
        None = 0,
        Video = 1 << 0,
        Audio = 1 << 1
    };

    typedef uint32_t MediaCaptureSandboxExtensions;

    bool hasVideoCaptureExtension() const { return m_mediaCaptureSandboxExtensions & Video; }
    void grantVideoCaptureExtension() { m_mediaCaptureSandboxExtensions |= Video; }
    void revokeVideoCaptureExtension() { m_mediaCaptureSandboxExtensions &= ~Video; }

    bool hasAudioCaptureExtension() const { return m_mediaCaptureSandboxExtensions & Audio; }
    void grantAudioCaptureExtension() { m_mediaCaptureSandboxExtensions |= Audio; }
    void revokeAudioCaptureExtension() { m_mediaCaptureSandboxExtensions &= ~Audio; }

    void sendAudioComponentRegistrations();
#endif

    bool hasSameGPUAndNetworkProcessPreferencesAs(const API::PageConfiguration&) const;

#if ENABLE(REMOTE_INSPECTOR) && PLATFORM(COCOA)
    void enableRemoteInspectorIfNeeded();
#endif
    
#if PLATFORM(COCOA)
    void unblockAccessibilityServerIfNeeded();
#endif

    // A web process reporting the mode it just transitioned to.
    void accessibilityModeDidChange(WebCore::AccessibilityMode);

    // The mode web content should be in, UIProcess-wide. When one process enables accessibility we
    // propagate it to all of them. Tests can turn it back off with resetAccessibilityModeForTesting.
    static WebCore::AccessibilityMode accessibilityModeForWebContent();
    static void setAccessibilityModeForWebContent(WebCore::AccessibilityMode, const WebProcessProxy* processToSkip = nullptr);
    static void resetAccessibilityModeForTesting();

    void updateAudibleMediaAssertions();
    void updateNearSuspendedAssertionPolicy();
    void updateMediaStreamingActivity();
    bool hasAudibleMediaActivityForTesting() const { return !!m_audibleMediaActivity; }

    void setRemoteWorkerUserAgent(const String&);
    void updateRemoteWorkerPreferencesStore(const WebPreferencesStore&);
    void establishRemoteWorkerContext(RemoteWorkerType, const WebPreferencesStore&, const WebCore::Site&, std::optional<WebCore::ScriptExecutionContextIdentifier> serviceWorkerPageIdentifier, WebCore::CrossOriginEmbedderPolicyValue, CompletionHandler<void()>&&);
    void registerRemoteWorkerClientProcess(RemoteWorkerType, WebProcessProxy&);
    void unregisterRemoteWorkerClientProcess(RemoteWorkerType, WebProcessProxy&);
    void updateRemoteWorkerProcessAssertion(RemoteWorkerType);
    bool hasServiceWorkerPageProxy(WebPageProxyIdentifier pageProxyID) { return m_serviceWorkerInformation && m_serviceWorkerInformation->remoteWorkerPageProxyID == pageProxyID; }
    NODELETE bool hasServiceWorkerForegroundActivityForTesting() const;
    NODELETE bool hasServiceWorkerBackgroundActivityForTesting() const;
    void startServiceWorkerBackgroundProcessing();
    void endServiceWorkerBackgroundProcessing();
    void setThrottleStateForTesting(ProcessThrottleState);

#if ENABLE(GPU_PROCESS)
    void gpuProcessDidFinishLaunching();
    void gpuProcessExited(ProcessTerminationReason);
#endif

#if ENABLE(MODEL_PROCESS)
    void modelProcessDidFinishLaunching();
    void modelProcessExited(ProcessTerminationReason);
#if HAVE(TASK_IDENTITY_TOKEN)
    void createMemoryAttributionIDIfNeeded(CompletionHandler<void(const std::optional<String>&)>&&);
    void unregisterMemoryAttributionIDIfNeeded();
#endif
#endif

#if PLATFORM(COCOA)
    bool hasNetworkExtensionSandboxAccess() const { return m_hasNetworkExtensionSandboxAccess; }
    void markHasNetworkExtensionSandboxAccess() { m_hasNetworkExtensionSandboxAccess = true; }
#endif

#if ENABLE(ROUTING_ARBITRATION)
    AudioSessionRoutingArbitratorProxy* audioSessionRoutingArbitrator() LIFETIME_BOUND { return m_routingArbitrator.get(); }
#endif

#if ENABLE(IPC_TESTING_API)
    bool ignoreInvalidMessageForTesting() const { return m_ignoreInvalidMessageForTesting; }
    void setIgnoreInvalidMessageForTesting();
#endif

#if ENABLE(ATTACHMENT_ELEMENT)
    void addAllowedAttachmentFilePath(const String&);
    bool isAllowedAttachmentFilePath(const String&) const;
#endif
    
    bool allowTestOnlyIPC() const { return m_allowTestOnlyIPC; }
    void setAllowTestOnlyIPC(bool allowTestOnlyIPC) { m_allowTestOnlyIPC = allowTestOnlyIPC; }

#if ENABLE(MEDIA_STREAM)
    static void muteCaptureInPagesExcept(WebCore::PageIdentifier);
    static void muteCaptureInPagesExcept(const WebProcessProxy&, WebCore::PageIdentifier);
    SpeechRecognitionRemoteRealtimeMediaSourceManager& ensureSpeechRecognitionRemoteRealtimeMediaSourceManager() LIFETIME_BOUND;
    SpeechRecognitionRemoteRealtimeMediaSourceManager* speechRecognitionRemoteRealtimeMediaSourceManager() const LIFETIME_BOUND { return m_speechRecognitionRemoteRealtimeMediaSourceManager.get(); }
#endif
    void pageMutedStateChanged(WebCore::PageIdentifier, WebCore::MediaProducerMutedStateFlags);
    void pageIsBecomingInvisible(WebCore::PageIdentifier);

#if PLATFORM(COCOA) && ENABLE(REMOTE_INSPECTOR)
    static bool shouldEnableRemoteInspector();
#endif

#if PLATFORM(COCOA) || PLATFORM(GTK) || PLATFORM(WPE)
    void platformSuspendProcess();
    void platformResumeProcess();
#endif

#if HAVE(MEDIA_ACCESSIBILITY_FRAMEWORK)
    void setCaptionDisplayMode(WebCore::CaptionUserPreferences::CaptionDisplayMode);
    void setCaptionLanguage(const String&);
#endif
    void getNotifications(IPC::Untrusted<URL>&&, const String&, CompletionHandler<void(Vector<WebCore::NotificationData>&&)>&&);
    void serializeAndWrapCryptoKey(WebCore::CryptoKeyData&&, CompletionHandler<void(std::optional<Vector<uint8_t>>&&)>&&);
    void unwrapCryptoKey(WebCore::WrappedCryptoKey&&, CompletionHandler<void(std::optional<Vector<uint8_t>>&&)>&&);

    void setAppBadgeFromWorker(IPC::Untrusted<WebCore::SecurityOriginData>&&, std::optional<uint64_t> badge);

    ProcessCrossOriginIsolation crossOriginIsolation() const { return m_crossOriginIsolation; }
    WebCore::CrossOriginMode crossOriginMode() const { return toCrossOriginMode(m_crossOriginIsolation); }
    bool isDocumentIsolationPolicyProcess() const { return m_crossOriginIsolation == ProcessCrossOriginIsolation::DocumentIsolationPolicy; }
    LockdownMode lockdownMode() const { return m_lockdownMode; }
    EnhancedSecurity enhancedSecurity() const { return m_enhancedSecurity; }
    bool matchesLockdownModeAndEnhancedSecurity(LockdownMode lockdownMode, EnhancedSecurity enhancedSecurity) const { return m_lockdownMode == lockdownMode && enhancedSecurityStatesAreConsistent(m_enhancedSecurity, enhancedSecurity); }

#if PLATFORM(COCOA)
    std::optional<audit_token_t> auditToken() const;
#if !ENABLE(REMOVE_XPC_AND_MACH_SANDBOX_EXTENSIONS_IN_WEBCONTENT)
    std::optional<Vector<SandboxExtension::Handle>> fontdMachExtensionHandles();
#endif
#endif // PLATFORM(COCOA)

    bool isConnectedToHardwareConsole() const { return m_isConnectedToHardwareConsole; }

#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
    void hardwareConsoleStateChanged();
#endif

    NODELETE const WeakHashSet<WebProcessProxy>* serviceWorkerClientProcesses() const LIFETIME_BOUND;
    NODELETE const WeakHashSet<WebProcessProxy>* sharedWorkerClientProcesses() const LIFETIME_BOUND;

    static void permissionChanged(WebCore::PermissionName, const WebCore::SecurityOriginData&);
    void processPermissionChanged(WebCore::PermissionName, const WebCore::SecurityOriginData&);

    Logger& logger();

    NODELETE void resetState();

    ProcessThrottleState throttleStateForStatistics() const { return m_throttleStateForStatistics; }
    Seconds totalForegroundTime() const;
    Seconds totalBackgroundTime() const;
    Seconds totalSuspendedTime() const;

#if ENABLE(WEBXR)
    const WebCore::ProcessIdentity& processIdentity() LIFETIME_BOUND;
#endif

    bool isAlwaysOnLoggingAllowed() const;

    bool shouldRegisterServiceWorkerClients(const WebCore::Site&, PAL::SessionID) const;
    void registerServiceWorkerClients(CompletionHandler<void()>&&);
    void resetHasRegisteredServiceWorkerClients() { m_hasRegisteredServiceWorkerClients = false; }

#if HAVE(AUDIT_TOKEN)
    HashMap<WebCore::PageIdentifier, CoreIPCAuditToken> presentingApplicationAuditTokens() const;
#endif

#if ENABLE(CONTENT_EXTENSIONS)
    void requestResourceMonitorRuleLists(bool forTesting);
    void setResourceMonitorRuleListsIfRequired(RefPtr<WebCompiledContentRuleList>);
    void setResourceMonitorRuleLists(RefPtr<WebCompiledContentRuleList>, CompletionHandler<void()>&&);
#endif

    std::optional<SandboxExtension::Handle> sandboxExtensionForFile(const String& fileName) const;
    void addSandboxExtensionForFile(const String& fileName, SandboxExtension::Handle);
    void clearSandboxExtensions();

#if ENABLE(LOGD_BLOCKING_IN_WEBCONTENT)
    bool receivedLogsDuringLaunchForTesting() const { return m_didReceiveLogsDuringLaunchForTesting; }
#endif

#if ENABLE(WEBASSEMBLY_DEBUGGER) && ENABLE(REMOTE_INSPECTOR)
    void createWasmDebuggerTarget();
    void destroyWasmDebuggerTarget();
    NODELETE void connectWasmDebuggerTarget(bool isAutomaticConnection, bool immediatelyPause);
    NODELETE void disconnectWasmDebuggerTarget();
    void dispatchWasmDebuggerMessage(const String& message);
    NODELETE void setWasmDebuggerTargetIndicating(bool);

    void sendWasmDebuggerResponse(const String& response);
    void updateWasmDebuggerTarget();
    void wasmDebugServerReady();
#endif

#if ENABLE(IPC_TESTING_API)
    void takeInvalidMessageStringForTesting(CompletionHandler<void(String&&)>&&);
#endif

#if ENABLE(OFFSCREEN_CANVAS) && ENABLE(GPU_PROCESS)
    void commitOffscreenCanvasPlaceholderFrame(WebCore::RemotePlaceholderRenderingContextIdentifier&&, WebCore::ImageBufferTransferHandle&&, std::optional<ImageBufferBackendHandle>&& layerContentsHandle, bool originClean, bool opaque, CompletionHandler<void(bool)>&&);
    void offscreenCanvasPlaceholderCreated(WebCore::PlaceholderRenderingContextIdentifier);
    void offscreenCanvasPlaceholderDestroyed(WebCore::PlaceholderRenderingContextIdentifier);
    // Called by WebPageProxy, which is the authority on the page the layer belongs to.
    void setOffscreenCanvasPlaceholderLayer(WebCore::PlaceholderRenderingContextIdentifier, WebPageProxyIdentifier, std::optional<WebCore::PlatformLayerIdentifier>);
    static void removeOffscreenCanvasPlaceholdersForProcess(WebCore::ProcessIdentifier);
#endif

    void setIneligbleForWebProcessCache() { m_isEligibleForWebProcessCache = false; }
    bool isEligibleForWebProcessCache() const { return m_isEligibleForWebProcessCache; }

    void setCOOPCacheOrigin(const WebCore::SecurityOriginData&);
    const std::optional<WebCore::SecurityOriginData>& coopCacheOrigin() const LIFETIME_BOUND { return m_coopCacheOrigin; }

    void markCOOPCacheOriginAsUnconfirmed();
    bool isCOOPCacheOriginUnconfirmed() const { return m_isCOOPCacheOriginUnconfirmed; }

    void incrementFrameProcessCount() { ++m_frameProcessCount; }
    void decrementFrameProcessCount();
    uint64_t frameProcessCount() const { return m_frameProcessCount; }

    enum class FirstPartyAccessResult {
        Pass,
        SilentFailure,
        HardFailure,
    };
    FirstPartyAccessResult allowsFirstPartyAccess(const WebCore::RegistrableDomain&) const;
    FirstPartyAccessResult participatesInPageWithFirstPartySite(const WebCore::Site&) const;
    // Latched, because the content of a page without site isolation can outlive the page's registration here.
    bool hasHostedPageWithoutSiteIsolation() const { return m_hasHostedPageWithoutSiteIsolation; }
    void recordPageWithoutSiteIsolationIfNeeded(WebPageProxy&);

private:
    Type type() const final { return Type::WebContent; }

    WebProcessProxy(WebProcessPool&, WebsiteDataStore*, IsPrewarmed, ProcessCrossOriginIsolation, LockdownMode, EnhancedSecurity);

    void updateSiteForMainFrameNavigation(const URL&);
    void sendHostedDomainsToNetworkProcess();

    // AuxiliaryProcessProxy
    ASCIILiteral processName() const final { return "WebContent"_s; }

    void getLaunchOptions(ProcessLauncher::LaunchOptions&) override;
    void platformGetLaunchOptions(ProcessLauncher::LaunchOptions&) override;
    void connectionWillOpen(IPC::Connection&) override;
    void processWillShutDown(IPC::Connection&) override;
    bool shouldSendPendingMessage(const IPC::Encoder&) final;

#if PLATFORM(COCOA)
    bool handleRemoteObjectRegistryMessage(IPC::Connection&, IPC::Decoder&);
#endif

    // ProcessLauncher::Client
    void didFinishLaunching(ProcessLauncher*, IPC::Connection::Identifier&&) override;
    bool shouldConfigureJSCForTesting() const final;
    bool isJITEnabled() const final;
    bool shouldEnableLockdownMode() const final { return m_lockdownMode == LockdownMode::Enabled; }
    bool shouldEnableEnhancedSecurity() const final { return isEnhancedSecurityEnabledForState(m_enhancedSecurity); }
#if ENABLE(LOGD_BLOCKING_IN_WEBCONTENT)
    RefPtr<XPCEventHandler> xpcEventHandler() const final;
    void didReceiveLogsDuringLaunchForTesting() final;
#endif

    void validateFreezerStatus();

    void getWebCryptoMasterKey(CompletionHandler<void(std::optional<Vector<uint8_t>>&&)>&&);
    void wrapCryptoKey(Vector<uint8_t>&&, CompletionHandler<void(std::optional<Vector<uint8_t>>&&)>&&);

    using WebProcessProxyMap = HashMap<WebCore::ProcessIdentifier, CheckedRef<WebProcessProxy>>;
    NODELETE static WebProcessProxyMap& allProcessMap();
    NODELETE static WebPageProxyMap& globalPageMap();
    static Vector<Ref<WebPageProxy>> globalPages();

    void initializePreferencesForGPUAndNetworkProcesses(const WebPageProxy&);

    void reportProcessDisassociatedWithPageIfNecessary(WebPageProxyIdentifier);

    void platformInitialize();
    void platformDestroy();

#if PLATFORM(COCOA)
    static void registerNotifyObservers();
#endif

    NODELETE ProcessTerminationReason terminationReason() const;

    // IPC message handlers.
    void didDestroyUserGestureToken(WebCore::PageIdentifier, WebCore::UserGestureTokenIdentifier);

    bool canBeAddedToWebProcessCache() const;
    void shouldTerminate(CompletionHandler<void(bool)>&&);
    
    void getNetworkProcessConnection(CompletionHandler<void(NetworkProcessConnectionInfo&&)>&&);

#if ENABLE(GPU_PROCESS)
    void createGPUProcessConnection(GPUProcessConnectionIdentifier, IPC::Connection::Handle&&);
    void gpuProcessConnectionDidBecomeUnresponsive(GPUProcessConnectionIdentifier);
    void drawFrameToSnapshot(WebCore::FrameIdentifier, const WebCore::IntRect& rectRelativeToVisibleContent, RemoteSnapshotIdentifier, WebCore::RenderingMode, const WebCore::FloatSize& scale, SelectionInSnapshot);
#endif

#if HAVE(IOSURFACE)
    // Handled here rather than by the page, so that they are answered even once it is gone.
    void completeDisplayOnlyImage(WebCore::PageIdentifier, RemoteSnapshotIdentifier, WebCore::FrameIdentifier rootFrameIdentifier, float scale, const WebCore::ColorSpace&, CompletionHandler<void(bool)>&&);
    void releaseDisplayOnlyImage(WebCore::PageIdentifier, RemoteSnapshotIdentifier);
    RefPtr<WebPageProxy> pageHostedAs(WebCore::PageIdentifier);
#endif

#if ENABLE(MODEL_PROCESS)
    void createModelProcessConnection(IPC::Connection::Handle&&);
#endif

    bool shouldAllowNonValidInjectedCode() const;

    static const MemoryCompactLookupOnlyRobinHoodHashSet<String>& platformPathsWithAssumedReadAccess();

    void updateBackgroundResponsivenessTimer();

    void processDidTerminateOrFailedToLaunch(ProcessTerminationReason);
    Vector<PageProcessTermination> classifyAffectedPagesUponTermination() const;

    void didStartRunningProcess();
    void didStopRunningProcess();

    // IPC::Connection::Client
    void didReceiveMessage(IPC::Connection&, IPC::Decoder&) override;
    void didReceiveSyncMessage(IPC::Connection&, IPC::Decoder&, UniqueRef<IPC::Encoder>&) override;
    void didClose(IPC::Connection&) final;
    void didReceiveInvalidMessage(IPC::Connection&, IPC::MessageName, const Vector<uint32_t>& indicesOfObjectsFailingDecoding) override;
    bool dispatchMessage(IPC::Connection&, IPC::Decoder&);
    bool dispatchSyncMessage(IPC::Connection&, IPC::Decoder&, UniqueRef<IPC::Encoder>&);

    // ResponsivenessTimer::Client
    void didBecomeUnresponsive() override;
    void didBecomeResponsive() override;
    void willChangeIsResponsive() override;
    void didChangeIsResponsive() override;
    bool canTerminateAuxiliaryProcess();

    void didCollectPrewarmInformation(IPC::Untrusted<WebCore::RegistrableDomain>&&, const WebCore::PrewarmInformation&);

    void didObserveFirstPartyUserGesture(IPC::Untrusted<WebCore::Site>&&);

    void logDiagnosticMessageForResourceLimitTermination(const String& limitKey);
    
    void updateRegistrationWithDataStore();

    void maybeShutDown();

#if PLATFORM(GTK) || PLATFORM(WPE)
    void sendMessageToWebContext(UserMessage&&);
    void sendMessageToWebContextWithReply(UserMessage&&, CompletionHandler<void(UserMessage&&)>&&);
#endif

    void createSpeechRecognitionServer(SpeechRecognitionServerIdentifier);
    void destroySpeechRecognitionServer(SpeechRecognitionServerIdentifier);

    void systemBeep();
    
#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
    void requestAXAuthenticationDecision(CoreIPCAuditToken&&, CompletionHandler<void(uint32_t)>&&);
#endif

    bool shouldTakeNearSuspendedAssertion() const;
    bool shouldDropNearSuspendedAssertionAfterDelay() const;

    void updateRuntimeStatistics();
    void enableMediaPlaybackIfNecessary();
    void sharedPreferencesDidChange();

#if ENABLE(REMOTE_INSPECTOR) && PLATFORM(COCOA)
    void createServiceWorkerDebuggable(WebCore::ServiceWorkerIdentifier, IPC::Untrusted<URL>&&, WebCore::ServiceWorkerIsInspectable, CompletionHandler<void(bool shouldWaitForAutoInspection)>&&);
    void deleteServiceWorkerDebuggable(WebCore::ServiceWorkerIdentifier);
    void sendMessageToInspector(WebCore::ServiceWorkerIdentifier, String&& message);
#endif

    const UniqueRef<BackgroundProcessResponsivenessTimer> m_backgroundResponsivenessTimer;
    
    const WeakPtr<WebProcessPool> m_processPool;
    // Keeps m_processPool alive. Null for pre-warmed and cached processes, since they must not keep their pool alive.
    RefPtr<WebProcessPool> m_processPoolKeepAlive;

    bool m_mayHaveUniversalFileReadSandboxExtension { false }; // True if a read extension for "/" was ever granted - we don't track whether WebProcess still has it.
    HashSet<String> m_localPathsWithAssumedReadAccess;
    HashSet<String> m_previouslyApprovedFilePaths;

    WebPageProxyMap m_pageMap;
    WeakHashSet<RemotePageProxy> m_remotePages;
    WeakHashSet<ProvisionalPageProxy> m_provisionalPages;
    WeakHashSet<SuspendedPageProxy> m_suspendedPages;
    HashCountedSet<WebPageProxyIdentifier> m_pagesPendingClose;
    UserInitiatedActionMap m_userInitiatedActionMap;
    HashMap<WebCore::PageIdentifier, UserInitiatedActionByAuthorizationTokenMap> m_userInitiatedActionByAuthorizationTokenMap;
    uint64_t m_frameProcessCount { 0 };

    HashSet<WebCore::ClientOrigin> m_committedClientOrigins; // Only grows because WebProcess can navigate back to an old origin in a history item.
    HashSet<WebCore::ClientOrigin> m_committedStorageClientOrigins; // Storage keys of frames with unpartitioned storage access. Only grows, like m_committedClientOrigins.
    HashSet<WebCore::RegistrableDomain> m_remoteWorkerDomains; // Only grows so that messages sent by a remote worker that is going away remain valid.

    // A single page can register with a store more than once for the same process, e.g. when a
    // ProvisionalPageProxy and a RemotePageProxy for the same page live in the same process, so
    // the registrations need to be counted rather than deduplicated.
    WeakHashMap<VisitedLinkStore, HashCountedSet<WebPageProxyIdentifier>> m_visitedLinkStoresWithUsers;

    int m_numberOfTimesSuddenTerminationWasDisabled { 0 };
    ForegroundWebProcessToken m_foregroundToken;
    BackgroundWebProcessToken m_backgroundToken;
    bool m_areThrottleStateChangesEnabled { true };
    bool m_lastNotifiedNetworkProcessSuspended { false };

#if HAVE(DISPLAY_LINK)
    const UniqueRef<DisplayLinkProcessProxyClient> m_displayLinkClient;
#endif

#if PLATFORM(COCOA)
    bool m_hasSentMessageToUnblockAccessibilityServer { false };
#endif
    bool m_hasPendingActivityLoss { false };

    std::expected<WebCore::Site, SiteState> m_site { std::unexpected<SiteState> { SiteState::NotYetSpecified } };
    HashSet<WebCore::Site> m_committedSites;
    std::optional<WebCore::Site> m_sharedProcessMainFrameSite;
    HashSet<WebCore::RegistrableDomain> m_sharedProcessDomains;
    // Only moves forward. m_site cannot stand in for it: m_site is also set for processes that are not site-isolated
    // and for remote-worker processes, and it can move to MultipleSites.
    enum class HostedSiteTracking : uint8_t { NotStarted, Recorded, AnySite };
    HostedSiteTracking m_hostedSiteTracking { HostedSiteTracking::NotStarted };
    std::pair<LoadedWebArchive, HashSet<WebCore::Site>> m_allowedFirstPartiesForCookies { LoadedWebArchive::No, { } };
    bool m_isInProcessCache { false };
    HashMap<String, WebCore::CertificateInfo> m_hostAndPortToCertificateInfo;
    bool m_isEligibleForWebProcessCache { true };
    std::optional<WebCore::SecurityOriginData> m_coopCacheOrigin;
    bool m_isCOOPCacheOriginUnconfirmed { false };
    bool m_isShuttingDown { false };
    bool m_isRunningProcess { false };

    IsolatedProcessType m_isolatedProcessType { IsolatedProcessType::Unspecified };
    std::optional<WebCore::Site> m_mainFrameSite;

    enum class NoOrMaybe { No, Maybe } m_isResponsive;
    Vector<CompletionHandler<void(bool webProcessIsResponsive)>> m_isResponsiveCallbacks;

    VisibleWebPageCounter m_visiblePageCounter;
    RefPtr<WebsiteDataStore> m_websiteDataStore;

    SystemMemoryPressureStatus m_memoryPressureStatus { SystemMemoryPressureStatus::Normal };

    bool m_hasCommittedAnyProvisionalLoads { false };
    bool m_hasCommittedAnyMeaningfulProvisionalLoads { false }; // True if the process has committed a provisional load to a URL that was not about:*.
    bool m_hasCommittedWebArchive { false };
    bool m_hasHostedPageWithoutSiteIsolation { false };
    bool m_isPrewarmed;
    bool m_isPrintProcess { false };
    LockdownMode m_lockdownMode { LockdownMode::Disabled };
    EnhancedSecurity m_enhancedSecurity { EnhancedSecurity::Disabled };
    const ProcessCrossOriginIsolation m_crossOriginIsolation;
#if PLATFORM(COCOA)
    bool m_hasNetworkExtensionSandboxAccess { false };
    bool m_sentFontdMachExtensionHandles { false };
#endif

#if PLATFORM(WATCHOS)
    RefPtr<ProcessThrottler::BackgroundActivity> m_backgroundActivityForFullscreenFormControls;
#endif

#if PLATFORM(COCOA)
    MediaCaptureSandboxExtensions m_mediaCaptureSandboxExtensions { SandboxExtensionType::None };
    MachSendRight m_taskNamePort;
#endif
    const RefPtr<Logger> m_logger;

    struct RemoteWorkerInformation {
        WebPageProxyIdentifier remoteWorkerPageProxyID;
        WebCore::PageIdentifier remoteWorkerPageID;
        RemoteWorkerInitializationData initializationData;
        RefPtr<ProcessThrottler::Activity> activity;
        WeakHashSet<WebProcessProxy> clientProcesses;
        bool didRequestContext { false };
    };
    std::optional<RemoteWorkerInformation> m_serviceWorkerInformation;
    std::optional<RemoteWorkerInformation> m_sharedWorkerInformation;
    bool m_hasServiceWorkerBackgroundProcessing { false };

    struct AudibleMediaActivity {
        Ref<ProcessAssertion> assertion;
        WebProcessWithAudibleMediaToken token;
    };
    std::optional<AudibleMediaActivity> m_audibleMediaActivity;

    std::optional<WebProcessWithMediaStreamingToken> m_mediaStreamingActivity;

    ShutdownPreventingScopeCounter m_shutdownPreventingScopeCounter;
#if ENABLE(GPU_PROCESS)
    void preventGPUProcessShutdownUntilConnection();
    void clearGPUProcessShutdownPreventingScope();
    GPUProcessProxy::ShutdownPreventingScopeCounter::Token m_gpuProcessShutdownPreventingScope;
    RunLoop::Timer m_gpuProcessShutdownPreventingScopeTimer;
#endif

#if ENABLE(IPC_TESTING_API)
    bool m_ignoreInvalidMessageForTesting { false };
#endif

#if ENABLE(ATTACHMENT_ELEMENT)
    HashSet<String> m_allowedAttachmentFilePaths;
#endif
    
    bool m_allowTestOnlyIPC { false };

    using SpeechRecognitionServerMap = HashMap<SpeechRecognitionServerIdentifier, Ref<SpeechRecognitionServer>>;
    SpeechRecognitionServerMap m_speechRecognitionServerMap;
#if ENABLE(MEDIA_STREAM)
    const std::unique_ptr<SpeechRecognitionRemoteRealtimeMediaSourceManager> m_speechRecognitionRemoteRealtimeMediaSourceManager;
#endif
    const std::unique_ptr<WebLockRegistryProxy> m_webLockRegistry;
    const UniqueRef<WebPermissionControllerProxy> m_webPermissionController;
#if ENABLE(ROUTING_ARBITRATION)
    const std::unique_ptr<AudioSessionRoutingArbitratorProxy> m_routingArbitrator;
#endif
    bool m_isConnectedToHardwareConsole { true };
#if PLATFORM(COCOA)
    bool m_platformSuspendDidReleaseNearSuspendedAssertion { false };
#endif
    mutable SharedPreferencesForWebProcess m_sharedPreferencesForWebProcess;
    uint64_t m_sharedPreferencesVersionInNetworkProcess { 0 };
#if ENABLE(GPU_PROCESS)
    uint64_t m_sharedPreferencesVersionInGPUProcess { 0 };
#endif
#if ENABLE(MODEL_PROCESS)
    uint64_t m_sharedPreferencesVersionInModelProcess { 0 };
    std::optional<String> m_memoryAttributionID;
#endif
    uint64_t m_awaitedSharedPreferencesVersion { 0 };
    CompletionHandler<void(bool success)> m_sharedPreferencesForWebProcessCompletionHandler;
#if ENABLE(GPU_PROCESS)
    Markable<GPUProcessConnectionIdentifier> m_gpuProcessConnectionIdentifier;
#endif

    ProcessThrottleState m_throttleStateForStatistics { ProcessThrottleState::Suspended };
    MonotonicTime m_throttleStateForStatisticsTimestamp;
    Seconds m_totalForegroundTime;
    Seconds m_totalBackgroundTime;
    Seconds m_totalSuspendedTime;
    WebCore::ProcessIdentity m_processIdentity;

    bool m_hasRegisteredServiceWorkerClients { true };

#if ENABLE(CONTENT_EXTENSIONS)
    bool m_resourceMonitorRuleListRequestedBySomePage { false };
    RefPtr<WebCompiledContentRuleList> m_resourceMonitorRuleList;
#endif
#if ENABLE(REMOTE_INSPECTOR) && PLATFORM(COCOA)
    HashMap<WebCore::ServiceWorkerIdentifier, Ref<ServiceWorkerDebuggableProxy>> m_serviceWorkerDebuggableProxies;
#endif
#if ENABLE(WEBASSEMBLY_DEBUGGER) && ENABLE(REMOTE_INSPECTOR)
    RefPtr<WasmDebuggerDebuggable> m_wasmDebuggerDebuggable;
#endif

    HashMap<String, SandboxExtension::Handle> m_fileSandboxExtensions;

#if ENABLE(LOGD_BLOCKING_IN_WEBCONTENT)
    bool m_didReceiveLogsDuringLaunchForTesting { false };
#endif // ENABLE(LOGD_BLOCKING_IN_WEBCONTENT)
} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(refWebProcessProxy, derefWebProcessProxy);

WTF::TextStream& operator<<(WTF::TextStream&, const WebProcessProxy&);

using RefWebProcessProxy = Ref<WebProcessProxy>;

// Workaround for rdar://162519380
inline RefPtr<WebProcessProxy> downcastToWebProcessProxy(AuxiliaryProcessProxy* WTF_NONNULL app)
{
    return downcast<WebProcessProxy>(app);
}

} // namespace WebKit

#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
inline void refWebProcessProxy(WebKit::WebProcessProxy* WTF_NONNULL obj)
{
    obj->ref();
}

inline void derefWebProcessProxy(WebKit::WebProcessProxy* WTF_NONNULL obj)
{
    obj->deref();
}
#endif

SPECIALIZE_TYPE_TRAITS_BEGIN(WebKit::WebProcessProxy)
static bool isType(const WebKit::AuxiliaryProcessProxy& process) { return process.type() == WebKit::AuxiliaryProcessProxy::Type::WebContent; }
SPECIALIZE_TYPE_TRAITS_END()
