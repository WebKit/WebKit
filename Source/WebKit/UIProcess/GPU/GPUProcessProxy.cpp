/*
 * Copyright (C) 2019-2024 Apple Inc. All rights reserved.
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
#include "GPUProcessProxy.h"
#include <wtf/Borrow.h>

#if ENABLE(GPU_PROCESS)

#include "DrawingAreaProxy.h"
#include "GPUProcessConnectionParameters.h"
#include "GPUProcessCreationParameters.h"
#include "GPUProcessMessages.h"
#include "GPUProcessPreferences.h"
#include "GPUProcessPreferencesUIProcess.h"
#include "GPUProcessProxyMessages.h"
#include "GPUProcessSessionParameters.h"
#include "Logging.h"
#if ENABLE(MODEL_PROCESS)
#include "ModelProcessProxy.h"
#endif
#include "OverrideLanguages.h"
#include "ProcessTerminationReason.h"
#include "ProvisionalPageProxy.h"
#include "RemoteMediaSessionManagerProxy.h"
#include "SecurityFlagsController.h"
#include "SharedFileHandle.h"
#include "WebKitServiceNames.h"
#include "WebPageGroup.h"
#include "WebPageMessages.h"
#include "WebPageProxy.h"
#include "WebPreferences.h"
#include "WebProcessMessages.h"
#include "WebProcessPool.h"
#include "WebProcessProxy.h"
#include "WebProcessProxyMessages.h"
#include <WebCore/DisplayCapturePromptType.h>
#include <WebCore/LogInitialization.h>
#include <WebCore/MockRealtimeMediaSourceCenter.h>
#include <WebCore/ScreenProperties.h>
#include <algorithm>
#include <wtf/CompletionHandler.h>
#include <wtf/LogInitialization.h>
#include <wtf/MachSendRight.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/TranslatedProcess.h>

#if PLATFORM(IOS_FAMILY)
#include <wtf/spi/darwin/XPCSPI.h>
#endif

#if USE(SANDBOX_EXTENSIONS_FOR_CACHE_AND_TEMP_DIRECTORY_ACCESS)
#include "SandboxUtilities.h"
#include <wtf/FileSystem.h>
#endif

#if PLATFORM(COCOA)
#include <wtf/BlockPtr.h>
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#endif

#if HAVE(SCREEN_CAPTURE_KIT)
#include "DisplayCaptureSessionManager.h"
#endif

#if USE(GBM)
#include "DRMMainDevice.h"
#endif

#if ENABLE(EXTENSION_MEDIA_CAPABILITIES)
#include "ExtensionCapabilityGrant.h"
#include "ExtensionCapabilityGranter.h"
#include "MediaCapability.h"
#endif

#if HAVE(POWERLOG_TASK_MODE_QUERY)
#include <wtf/darwin/DispatchExtras.h>
#endif

namespace WebKit {
using namespace WebCore;

#if ENABLE(MEDIA_STREAM) && HAVE(AUDIT_TOKEN)
NODELETE static bool shouldCreateAppleCameraServiceSandboxExtension()
{
#if !PLATFORM(MAC) && !PLATFORM(MACCATALYST)
    return false;
#elif CPU(ARM64)
    return true;
#else
    return WTF::isX86BinaryRunningOnARM();
#endif
}
#endif

NODELETE static WeakPtr<GPUProcessProxy>& singleton()
{
    static NeverDestroyed<WeakPtr<GPUProcessProxy>> singleton;
    return singleton;
}

NODELETE static RefPtr<GPUProcessProxy>& keptAliveGPUProcessProxy()
{
    static MainRunLoopNeverDestroyed<RefPtr<GPUProcessProxy>> keptAliveGPUProcessProxy;
    return keptAliveGPUProcessProxy.get();
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(GPUProcessProxy);

void GPUProcessProxy::keepProcessAliveTemporarily()
{
    RELEASE_ASSERT(isMainRunLoop());
    static constexpr auto durationToKeepGPUProcessAliveAfterDestruction = 1_min;

    if (!singleton())
        return;

    keptAliveGPUProcessProxy() = singleton().get();
    static NeverDestroyed<RunLoop::Timer> releaseGPUProcessTimer(RunLoop::mainSingleton(), "GPUProcessProxy::KeepProcessAliveTemporarily::ReleaseGPUProcessTimer"_s, [] {
        keptAliveGPUProcessProxy() = nullptr;
    });
    releaseGPUProcessTimer.get().startOneShot(durationToKeepGPUProcessAliveAfterDestruction);
}

Ref<GPUProcessProxy> GPUProcessProxy::getOrCreate()
{
    RELEASE_ASSERT(RunLoop::isMain());
    if (auto& existingGPUProcess = singleton()) {
        ASSERT(existingGPUProcess->state() != State::Terminated);
        return *existingGPUProcess;
    }
    Ref gpuProcess = adoptRef(*new GPUProcessProxy);
    singleton() = gpuProcess;
    return gpuProcess;
}

GPUProcessProxy* GPUProcessProxy::singletonIfCreated()
{
    return singleton().get();
}

#if USE(SANDBOX_EXTENSIONS_FOR_CACHE_AND_TEMP_DIRECTORY_ACCESS)
static String gpuProcessCachesDirectory()
{
    constexpr ASCIILiteral cacheDirectory = "/Library/Caches/com.apple.WebKit.GPU/"_s;

    String path = WebsiteDataStore::cacheDirectoryInContainerOrHomeDirectory(cacheDirectory);

    FileSystem::makeAllDirectories(path.impl());
    
    return path;
}
#endif

GPUProcessProxy::GPUProcessProxy()
    : AuxiliaryProcessProxy("GPUProcess"_s, WebProcessPool::anyProcessPoolNeedsUIBackgroundAssertion() ? ShouldTakeUIBackgroundAssertion::Yes : ShouldTakeUIBackgroundAssertion::No)
    , m_shutdownPreventingScopeCounter([weakThis = WeakPtr { *this }](RefCounterEvent event) {
        if (RefPtr protectedThis = weakThis)
            protectedThis->shutdownPreventingScopeCountDidChange(event);
    })
#if ENABLE(MEDIA_STREAM)
    , m_useMockCaptureDevices(MockRealtimeMediaSourceCenter::mockRealtimeMediaSourceCenterEnabled())
#endif
{
    connect();

    GPUProcessCreationParameters parameters;
    parameters.auxiliaryProcessParameters = auxiliaryProcessParameters();
    parameters.securityFlags.replaceWith(securityFlags());
    parameters.overrideLanguages = overrideLanguages();

#if ENABLE(MEDIA_STREAM)
    parameters.useMockCaptureDevices = m_useMockCaptureDevices;
#if PLATFORM(MAC)
    // FIXME: Remove this and related parameter when <rdar://problem/29448368> is fixed.
    if (WTF::MacApplication::isSafari()) {
        if (auto handle = SandboxExtension::createHandleForGenericExtension("com.apple.webkit.microphone"_s))
            parameters.microphoneSandboxExtensionHandle = WTF::move(*handle);
        m_hasSentMicrophoneSandboxExtension = true;
    }
#endif
#endif // ENABLE(MEDIA_STREAM)

#if USE(SANDBOX_EXTENSIONS_FOR_CACHE_AND_TEMP_DIRECTORY_ACCESS)
    parameters.containerCachesDirectory = resolveAndCreateReadWriteDirectoryForSandboxExtension(gpuProcessCachesDirectory());
    auto containerTemporaryDirectory = WebsiteDataStore::defaultResolvedContainerTemporaryDirectory();

    if (!parameters.containerCachesDirectory.isEmpty()) {
        if (auto handle = SandboxExtension::createHandleWithoutResolvingPath(parameters.containerCachesDirectory, SandboxExtension::Type::ReadWrite))
            parameters.containerCachesDirectoryExtensionHandle = WTF::move(*handle);
    }

    if (!containerTemporaryDirectory.isEmpty()) {
        auto tempDirectory = resolveAndCreateReadWriteDirectoryForSandboxExtension(FileSystem::pathByAppendingComponent(containerTemporaryDirectory, gpuServiceName));
        if (auto handle = SandboxExtension::createHandleWithoutResolvingPath(tempDirectory, SandboxExtension::Type::ReadWrite))
            parameters.containerTemporaryDirectoryExtensionHandle = WTF::move(*handle);
    }
#endif

#if USE(GBM)
    parameters.drmDevice = drmMainDevice();
#endif

#if ENABLE(VIDEO) || ENABLE(WEB_AUDIO)
    if (RefPtr mediaSessionManagerProxy = RemoteMediaSessionManagerProxy::singletonIfCreated())
        parameters.nowPlayingFallbackSession = mediaSessionManagerProxy->computeNowPlayingFallbackSession();
#endif

#if PLATFORM(COCOA)
    m_isMetalDebugDeviceEnabledForTesting = s_enableMetalDebugDeviceInNewGPUProcessesForTesting;
    m_isMetalShaderValidationEnabledForTesting = s_enableMetalShaderValidationInNewGPUProcessesForTesting;
    if (s_gpuProcessMediaCodecCapabilities) {
#if ENABLE(VP9)
        parameters.hasVP9HardwareDecoder = s_gpuProcessMediaCodecCapabilities->hasVP9HardwareDecoder;
#endif
#if ENABLE(AV1)
        parameters.hasAV1HardwareDecoder = s_gpuProcessMediaCodecCapabilities->hasAV1HardwareDecoder;
#endif
    }
#endif

    platformInitializeGPUProcessParameters(parameters);

#if PLATFORM(COCOA)
    m_hasSentGPUToolsSandboxExtensions = !parameters.gpuToolsExtensionHandles.isEmpty();
#endif

    // Initialize the GPU process.
    sendWithAsyncReply(Messages::GPUProcess::InitializeGPUProcess(WTF::move(parameters)), [weakThis = WeakPtr { *this }, initializationActivityAndGrant = initializationActivityAndGrant()](IPC::Connection* connection) {
        if (!connection)
            return;
        if (RefPtr protectedThis = weakThis)
            protectedThis->beginResponsivenessChecks();
    });

#if HAVE(AUDIO_COMPONENT_SERVER_REGISTRATIONS) && ENABLE(AUDIO_COMPONENT_SERVER_REGISTRATIONS_IN_GPU_PROCESS)
    auto registrations = fetchAudioComponentServerRegistrations();
    RELEASE_ASSERT(registrations);
    send(Messages::GPUProcess::ConsumeAudioComponentRegistrations(IPC::SharedBufferReference(WTF::move(registrations))), 0);
#endif

    updateProcessAssertion();
}

GPUProcessProxy::~GPUProcessProxy() = default;

#if ENABLE(MEDIA_STREAM)
void GPUProcessProxy::setUseMockCaptureDevices(bool value)
{
    if (value == m_useMockCaptureDevices)
        return;
    m_useMockCaptureDevices = value;
    send(Messages::GPUProcess::SetMockCaptureDevicesEnabled { m_useMockCaptureDevices }, 0);
}

void GPUProcessProxy::enableMicrophoneMuteStatusAPI()
{
    if (m_isMicrophoneMuteStatusAPIEnabled)
        return;
    m_isMicrophoneMuteStatusAPIEnabled = true;
    send(Messages::GPUProcess::EnableMicrophoneMuteStatusAPI { }, 0);
}

void GPUProcessProxy::setOrientationForMediaCapture(WebCore::IntDegrees orientation)
{
    if (m_orientation == orientation)
        return;
    m_orientation = orientation;
    send(Messages::GPUProcess::SetOrientationForMediaCapture { orientation }, 0);
}

#if HAVE(APPLE_CAMERA_USER_CLIENT)
static const ASCIILiteral appleCameraUserClientPath { "com.apple.aneuserd"_s };
static const ASCIILiteral appleCameraUserClientIOKitClientClass { "H11ANEInDirectPathClient"_s };
// FIXME: Remove the "H11ANEIn" extension. See rdar://144622656.
static const ASCIILiteral appleCameraUserClientIOKitServiceClass { "H11ANEIn"_s };
static const ASCIILiteral appleCameraUserClientIOKitServiceClassLoadBalancer { "H1xANELoadBalancer"_s };
#endif

#if PLATFORM(COCOA)
static inline bool addCameraSandboxExtensions(Vector<SandboxExtension::Handle>& extensions)
{
    auto sandboxExtensionHandle = SandboxExtension::createHandleForGenericExtension("com.apple.webkit.camera"_s);
    if (!sandboxExtensionHandle) {
        RELEASE_LOG_ERROR(WebRTC, "Unable to create com.apple.webkit.camera sandbox extension");
        return false;
    }
#if HAVE(AUDIT_TOKEN)
        if (shouldCreateAppleCameraServiceSandboxExtension()) {
            auto appleCameraServicePathSandboxExtensionHandle = SandboxExtension::createHandleForMachLookup("com.apple.applecamerad"_s, std::nullopt);
            if (!appleCameraServicePathSandboxExtensionHandle) {
                RELEASE_LOG_ERROR(WebRTC, "Unable to create com.apple.applecamerad sandbox extension");
                return false;
            }
            extensions.append(WTF::move(*appleCameraServicePathSandboxExtensionHandle));
#if HAVE(ADDITIONAL_APPLE_CAMERA_SERVICE)
            auto additionalAppleCameraServicePathSandboxExtensionHandle = SandboxExtension::createHandleForMachLookup("com.apple.appleh13camerad"_s, std::nullopt);
            if (!additionalAppleCameraServicePathSandboxExtensionHandle) {
                RELEASE_LOG_ERROR(WebRTC, "Unable to create com.apple.appleh13camerad sandbox extension");
                return false;
            }
            extensions.append(WTF::move(*additionalAppleCameraServicePathSandboxExtensionHandle));
#endif
#if HAVE(APPLE_CAMERA_USER_CLIENT)
            // Needed for rdar://108282689:
            auto appleCameraUserClientExtensionHandle = SandboxExtension::createHandleForMachLookup(appleCameraUserClientPath, std::nullopt);
            if (!appleCameraUserClientExtensionHandle) {
                RELEASE_LOG_ERROR(WebRTC, "Unable to create %s sandbox extension", appleCameraUserClientPath);
                return false;
            }
            extensions.append(WTF::move(*appleCameraUserClientExtensionHandle));

            auto appleCameraUserClientIOKitClientClassExtensionHandle = SandboxExtension::createHandleForIOKitClassExtension(appleCameraUserClientIOKitClientClass, std::nullopt);
            if (!appleCameraUserClientIOKitClientClassExtensionHandle) {
                RELEASE_LOG_ERROR(WebRTC, "Unable to create %s sandbox extension", appleCameraUserClientIOKitClientClass);
                return false;
            }
            extensions.append(WTF::move(*appleCameraUserClientIOKitClientClassExtensionHandle));

            auto appleCameraUserClientIOKitServiceClassExtensionHandle = SandboxExtension::createHandleForIOKitClassExtension(appleCameraUserClientIOKitServiceClass, std::nullopt);
            if (!appleCameraUserClientIOKitServiceClassExtensionHandle) {
                RELEASE_LOG_ERROR(WebRTC, "Unable to create %s sandbox extension", appleCameraUserClientIOKitServiceClass);
                return false;
            }
            extensions.append(WTF::move(*appleCameraUserClientIOKitServiceClassExtensionHandle));

            auto appleCameraUserClientIOKitServiceClassLoadBalancerExtensionHandle = SandboxExtension::createHandleForIOKitClassExtension(appleCameraUserClientIOKitServiceClassLoadBalancer, std::nullopt);
            if (!appleCameraUserClientIOKitServiceClassLoadBalancerExtensionHandle) {
                RELEASE_LOG_ERROR(WebRTC, "Unable to create %s sandbox extension", appleCameraUserClientIOKitServiceClassLoadBalancer);
                return false;
            }
            extensions.append(WTF::move(*appleCameraUserClientIOKitServiceClassLoadBalancerExtensionHandle));

#endif
        }
#endif // HAVE(AUDIT_TOKEN)

    extensions.append(WTF::move(*sandboxExtensionHandle));
    return true;
}

static inline bool addMicrophoneSandboxExtension(Vector<SandboxExtension::Handle>& extensions)
{
    auto sandboxExtensionHandle = SandboxExtension::createHandleForGenericExtension("com.apple.webkit.microphone"_s);
    if (!sandboxExtensionHandle) {
        RELEASE_LOG_ERROR(WebRTC, "Unable to create com.apple.webkit.microphone sandbox extension");
        return false;
    }
    extensions.append(WTF::move(*sandboxExtensionHandle));
    return true;
}
#endif // PLATFORM(COCOA)

#if HAVE(SCREEN_CAPTURE_KIT)
static inline bool addDisplayCaptureSandboxExtension(std::optional<audit_token_t> auditToken, Vector<SandboxExtension::Handle>& extensions)
{
    if (!auditToken) {
        RELEASE_LOG_ERROR(WebRTC, "NULL audit token");
        return false;
    }

    auto handle = SandboxExtension::createHandleForMachLookup("com.apple.replaykit.sharingsession.notification"_s, *auditToken);
    if (!handle)
        return false;
    extensions.append(WTF::move(*handle));

    handle = SandboxExtension::createHandleForMachLookup("com.apple.replaykit.sharingsession"_s, *auditToken);
    if (!handle)
        return false;
    extensions.append(WTF::move(*handle));

    handle = SandboxExtension::createHandleForMachLookup("com.apple.tccd.system"_s, *auditToken);
    if (!handle)
        return false;
    extensions.append(WTF::move(*handle));

    handle = SandboxExtension::createHandleForMachLookup("com.apple.replayd"_s, *auditToken);
    if (!handle)
        return false;
    extensions.append(WTF::move(*handle));

    return true;
}
#endif

#if PLATFORM(IOS) || PLATFORM(VISION)
static inline bool addTCCDSandboxExtension(Vector<SandboxExtension::Handle>& extensions)
{
    auto handle = SandboxExtension::createHandleForMachLookup("com.apple.tccd"_s, std::nullopt);
    if (!handle) {
        RELEASE_LOG_ERROR(WebRTC, "Unable to create com.apple.tccd sandbox extension");
        return false;
    }
    extensions.append(WTF::move(*handle));
    return true;
}
#endif

void GPUProcessProxy::updateSandboxAccess(OptionSet<CaptureSandboxAccess> access)
{
    if (m_useMockCaptureDevices)
        return;

#if PLATFORM(COCOA)
    Vector<SandboxExtension::Handle> extensions;

    if (access.contains(CaptureSandboxAccess::Video) && !m_hasSentCameraSandboxExtension && addCameraSandboxExtensions(extensions))
        m_hasSentCameraSandboxExtension = true;

    if (access.contains(CaptureSandboxAccess::Audio) && !m_hasSentMicrophoneSandboxExtension && addMicrophoneSandboxExtension(extensions))
        m_hasSentMicrophoneSandboxExtension = true;

#if HAVE(SCREEN_CAPTURE_KIT)
    if (access.contains(CaptureSandboxAccess::Display) && !m_hasSentDisplayCaptureSandboxExtension && addDisplayCaptureSandboxExtension(protect(connection())->getAuditToken(), extensions))
        m_hasSentDisplayCaptureSandboxExtension = true;
#endif

#if PLATFORM(IOS) || PLATFORM(VISION)
    if (access.containsAny({ CaptureSandboxAccess::Audio, CaptureSandboxAccess::Video }) && !m_hasSentTCCDSandboxExtension && addTCCDSandboxExtension(extensions))
        m_hasSentTCCDSandboxExtension = true;
#endif // PLATFORM(IOS) || PLATFORM(VISION)

    if (!extensions.isEmpty())
        send(Messages::GPUProcess::UpdateSandboxAccess { WTF::move(extensions) }, 0);
#endif // PLATFORM(COCOA)
}

void GPUProcessProxy::updateCaptureAccess(bool allowAudioCapture, bool allowVideoCapture, bool allowDisplayCapture, bool willUseEchoCancellation, WebCore::ProcessIdentifier processID, WebPageProxyIdentifier pageIdentifier, CompletionHandler<void()>&& completionHandler)
{
    if (allowAudioCapture)
        m_lastPageUsingMicrophone = pageIdentifier;

    OptionSet<CaptureSandboxAccess> access;
    if (allowAudioCapture)
        access.add(CaptureSandboxAccess::Audio);
    if (allowVideoCapture)
        access.add(CaptureSandboxAccess::Video);
    if (allowDisplayCapture)
        access.add(CaptureSandboxAccess::Display);
    updateSandboxAccess(access);
    sendWithAsyncReply(Messages::GPUProcess::UpdateCaptureAccess { allowAudioCapture, allowVideoCapture, allowDisplayCapture, willUseEchoCancellation, processID }, WTF::move(completionHandler));
}

void GPUProcessProxy::updateCaptureOrigin(const WebCore::SecurityOriginData& originData, WebCore::ProcessIdentifier processID)
{
    send(Messages::GPUProcess::UpdateCaptureOrigin { originData, processID }, 0);
}

void GPUProcessProxy::addMockMediaDevice(const WebCore::MockMediaDevice& device)
{
    send(Messages::GPUProcess::AddMockMediaDevice { device }, 0);
}

void GPUProcessProxy::clearMockMediaDevices()
{
    send(Messages::GPUProcess::ClearMockMediaDevices { }, 0);
}

void GPUProcessProxy::removeMockMediaDevice(const String& persistentId)
{
    send(Messages::GPUProcess::RemoveMockMediaDevice { persistentId }, 0);
}

void GPUProcessProxy::setMockMediaDeviceIsEphemeral(const String& persistentId, bool isEphemeral)
{
    send(Messages::GPUProcess::SetMockMediaDeviceIsEphemeral { persistentId, isEphemeral }, 0);
}

void GPUProcessProxy::resetMockMediaDevices()
{
    send(Messages::GPUProcess::ResetMockMediaDevices { }, 0);
}

void GPUProcessProxy::setMockCaptureDevicesInterrupted(bool isCameraInterrupted, bool isMicrophoneInterrupted)
{
    send(Messages::GPUProcess::SetMockCaptureDevicesInterrupted { isCameraInterrupted, isMicrophoneInterrupted }, 0);
}

void GPUProcessProxy::triggerMockCaptureConfigurationChange(bool forCamera, bool forMicrophone, bool forDisplay)
{
    send(Messages::GPUProcess::TriggerMockCaptureConfigurationChange { forCamera, forMicrophone, forDisplay }, 0);
}

void GPUProcessProxy::setShouldListenToVoiceActivity(const WebPageProxy& proxy, bool shouldListen)
{
    if (shouldListen) {
        m_pagesListeningToVoiceActivity.add(proxy);
        if (m_shouldListenToVoiceActivity)
            return;
    } else {
        m_pagesListeningToVoiceActivity.remove(proxy);
        if (!m_shouldListenToVoiceActivity)
            return;
    }

    bool shouldListenToVoiceActivity = std::ranges::any_of(m_pagesListeningToVoiceActivity, [](auto& page) {
        return page.shouldListenToVoiceActivity();
    });
    if (m_shouldListenToVoiceActivity == shouldListenToVoiceActivity)
        return;

    m_shouldListenToVoiceActivity = shouldListenToVoiceActivity;
    send(Messages::GPUProcess::SetShouldListenToVoiceActivity { shouldListenToVoiceActivity }, 0);
}
#endif // ENABLE(MEDIA_STREAM)

#if HAVE(SCREEN_CAPTURE_KIT)
void GPUProcessProxy::promptForGetDisplayMedia(WebCore::DisplayCapturePromptType type, CompletionHandler<void(std::optional<WebCore::CaptureDevice>)>&& completionHandler)
{
    sendWithAsyncReply(Messages::GPUProcess::PromptForGetDisplayMedia { type }, WTF::move(completionHandler));
}

void GPUProcessProxy::selectWindowForCapture(uint32_t windowID, TabCaptureWindowIdentifier tabCaptureWindowIdentifier, TabCaptureWindowConsumerIdentifier consumerIdentifier, CompletionHandler<void(std::optional<WebCore::CaptureDevice>)>&& completionHandler)
{
    sendWithAsyncReply(Messages::GPUProcess::SelectWindowForCapture { windowID, tabCaptureWindowIdentifier, consumerIdentifier }, [weakThis = WeakPtr { *this }, tabCaptureWindowIdentifier, consumerIdentifier, completionHandler = WTF::move(completionHandler)](auto&& device) mutable {
        if (RefPtr protectedThis = weakThis; protectedThis && device)
            protectedThis->m_tabCaptures.add(consumerIdentifier, tabCaptureWindowIdentifier);
        completionHandler(WTF::move(device));
    });
}

void GPUProcessProxy::cancelGetDisplayMediaPrompt()
{
    send(Messages::GPUProcess::CancelGetDisplayMediaPrompt { }, 0);
}

void GPUProcessProxy::tabCaptureMutedStateDidChange(TabCaptureWindowIdentifier identifier, TabCaptureWindowConsumerIdentifier consumerIdentifier, bool isMuted)
{
#if HAVE(WINDOW_CAPTURE)
    DisplayCaptureSessionManager::singleton().tabCaptureMutedStateDidChange(identifier, consumerIdentifier, isMuted);
#else
    UNUSED_PARAM(identifier);
    UNUSED_PARAM(consumerIdentifier);
    UNUSED_PARAM(isMuted);
#endif
}

void GPUProcessProxy::tabCaptureDidEnd(TabCaptureWindowIdentifier identifier, TabCaptureWindowConsumerIdentifier consumerIdentifier)
{
    m_tabCaptures.remove(consumerIdentifier);
#if HAVE(WINDOW_CAPTURE)
    DisplayCaptureSessionManager::singleton().tabCaptureDidEnd(identifier, consumerIdentifier);
#else
    UNUSED_PARAM(identifier);
    UNUSED_PARAM(consumerIdentifier);
#endif
}
#endif

void GPUProcessProxy::getLaunchOptions(ProcessLauncher::LaunchOptions& launchOptions)
{
    launchOptions.processType = ProcessLauncher::ProcessType::GPU;
    AuxiliaryProcessProxy::getLaunchOptions(launchOptions);
}

void GPUProcessProxy::connectionWillOpen(IPC::Connection&)
{
    RELEASE_LOG(Process, "%p - GPUProcessProxy::connectionWillOpen:", this);
}

void GPUProcessProxy::processWillShutDown(IPC::Connection& connection)
{
    RELEASE_LOG(Process, "%p - GPUProcessProxy::processWillShutDown:", this);
    ASSERT_UNUSED(connection, &this->connection() == &connection);
    if (singleton() == this)
        singleton() = nullptr;
}

std::optional<GPUProcessMediaCodecCapabilities> GPUProcessProxy::s_gpuProcessMediaCodecCapabilities;

void GPUProcessProxy::createGPUProcessConnection(WebProcessProxy& webProcessProxy, IPC::Connection::Handle&& connectionIdentifier, GPUProcessConnectionParameters&& parameters)
{
    parameters.mediaCodecCapabilities = s_gpuProcessMediaCodecCapabilities;

    if (RefPtr store = webProcessProxy.websiteDataStore())
        addSession(*store);

    RELEASE_LOG(ProcessSuspension, "%p - GPUProcessProxy is taking a background assertion because a web process is requesting a connection", this);
    startResponsivenessTimer(UseLazyStop::No);
    sendWithAsyncReply(Messages::GPUProcess::CreateGPUConnectionToWebProcess { webProcessProxy.coreProcessIdentifier(), webProcessProxy.sessionID(), WTF::move(connectionIdentifier), WTF::move(parameters) }, [weakThis = WeakPtr { *this }, weakWebProcess = WeakPtr { webProcessProxy }, scope = shutdownPreventingScope()] mutable {
        if (RefPtr protectedThis = weakThis)
            protectedThis->stopResponsivenessTimer();
        if (RefPtr webProcess = weakWebProcess)
            webProcess->didCreateGPUProcessConnection();
        scope = nullptr;
    }, 0, IPC::SendOption::DispatchMessageEvenWhenWaitingForSyncReply);
}

#if ENABLE(MODEL_PROCESS)
void GPUProcessProxy::createGPUConnectionToModelProcess(WebCore::ProcessIdentifier webProcessIdentifier, IPC::Connection::Handle&& connectionIdentifier)
{
    RELEASE_LOG(ProcessSuspension, "%p - GPUProcessProxy is taking a background assertion because the model process is requesting a connection", this);
    startResponsivenessTimer(UseLazyStop::No);
    sendWithAsyncReply(Messages::GPUProcess::CreateGPUConnectionToModelProcess { webProcessIdentifier, WTF::move(connectionIdentifier) }, [weakThis = WeakPtr { *this }, scope = shutdownPreventingScope()] mutable {
        if (RefPtr protectedThis = weakThis)
            protectedThis->stopResponsivenessTimer();
        scope = nullptr;
    }, 0, IPC::SendOption::DispatchMessageEvenWhenWaitingForSyncReply);
}
#endif

void GPUProcessProxy::sharedPreferencesForWebProcessDidChange(WebProcessProxy& webProcessProxy, SharedPreferencesForWebProcess&& sharedPreferencesForWebProcess, CompletionHandler<void()>&& completionHandler)
{
    sendWithAsyncReply(Messages::GPUProcess::SharedPreferencesForWebProcessDidChange { webProcessProxy.coreProcessIdentifier(), WTF::move(sharedPreferencesForWebProcess) }, WTF::move(completionHandler));
}

void GPUProcessProxy::securityFlagsDidChange(const SecurityFlags::Storage& securityFlags)
{
    send(Messages::GPUProcess::SecurityFlagsDidChange { securityFlags }, 0);
}

void GPUProcessProxy::gpuProcessExited(ProcessTerminationReason reason)
{
    Ref protectedThis { *this };

    protect(throttler())->didDisconnectFromProcess();
    m_needsIdleExitCheck = false;

    switch (reason) {
    case ProcessTerminationReason::ExceededMemoryLimit:
    case ProcessTerminationReason::ExceededCPULimit:
    case ProcessTerminationReason::RequestedByClient:
    case ProcessTerminationReason::IdleExit:
    case ProcessTerminationReason::Unresponsive:
    case ProcessTerminationReason::Crash:
        RELEASE_LOG_ERROR(Process, "%p - GPUProcessProxy::gpuProcessExited: reason=%" PUBLIC_LOG_STRING, this, processTerminationReasonToString(reason));
        break;
    case ProcessTerminationReason::ExceededProcessCountLimit:
    case ProcessTerminationReason::NavigationSwap:
    case ProcessTerminationReason::RequestedByNetworkProcess:
    case ProcessTerminationReason::RequestedByGPUProcess:
    case ProcessTerminationReason::RequestedByModelProcess:
    case ProcessTerminationReason::InvalidMessageToUIProcess:
    case ProcessTerminationReason::GPUProcessCrashedTooManyTimes:
    case ProcessTerminationReason::ModelProcessCrashedTooManyTimes:
    case ProcessTerminationReason::NonMainFrameWebContentProcessCrash:
        ASSERT_NOT_REACHED();
        break;
    }

#if ENABLE(EXTENSION_MEDIA_CAPABILITIES)
    ExtensionCapabilityGranter::invalidateGrants(moveToVector(std::exchange(extensionCapabilityGrants(), { }).values()));
#endif

#if ENABLE(VIDEO) || ENABLE(WEB_AUDIO)
    // The election dies with the process, and a replacement starts with no candidates, so it has no owner change
    // to report. Retire the current owner here or its page keeps claiming the NowPlaying session forever.
    nowPlayingOwnerDidChange(std::nullopt);
#endif

#if HAVE(WINDOW_CAPTURE)
    // FIXME: We should be able to restart screen capture, including tab capture.
    for (auto& [consumerIdentifier, identifier] : std::exchange(m_tabCaptures, { }))
        DisplayCaptureSessionManager::singleton().tabCaptureDidEnd(identifier, consumerIdentifier);
#endif

    if (keptAliveGPUProcessProxy() == this)
        keptAliveGPUProcessProxy() = nullptr;
    if (singleton() == this)
        singleton() = nullptr;

    for (auto& processPool : WebProcessPool::allProcessPools())
        processPool->gpuProcessExited(lastProcessID(), reason);
}

void GPUProcessProxy::processIsReadyToExit()
{
    RELEASE_LOG(Process, "%p - GPUProcessProxy::processIsReadyToExit: shutdownPreventingScopeCount=%zu", this, m_shutdownPreventingScopeCounter.value());
    if (m_shutdownPreventingScopeCounter.value()) {
        RELEASE_LOG(Process, "%p - GPUProcessProxy::processIsReadyToExit: deferring exit while shutdown-preventing scope is active", this);
        m_needsIdleExitCheck = true;
        return;
    }
    terminateIdleProcess();
}

void GPUProcessProxy::shutdownPreventingScopeCountDidChange(RefCounterEvent event)
{
    if (event != RefCounterEvent::Decrement || m_shutdownPreventingScopeCounter.value() || !m_needsIdleExitCheck)
        return;

    RELEASE_LOG(Process, "%p - GPUProcessProxy::shutdownPreventingScopeCountDidChange: re-checking if GPUProcess can idle-exit", this);
    m_needsIdleExitCheck = false;
    if (canSendMessage())
        send(Messages::GPUProcess::TryExitIfUnusedAndUnderMemoryPressure(), 0);
}

void GPUProcessProxy::terminateIdleProcess()
{
    m_needsIdleExitCheck = false;
    terminate();
    gpuProcessExited(ProcessTerminationReason::IdleExit); // May cause |this| to get deleted.
}

void GPUProcessProxy::childConnectionDidBecomeUnresponsive()
{
    RELEASE_LOG_ERROR(Process, "%p - GPUProcessProxy::childConnectionDidBecomeUnresponsive:", this);
    didBecomeUnresponsive();
}

void GPUProcessProxy::terminateForTesting()
{
    terminateIdleProcess();
}

void GPUProcessProxy::webProcessConnectionCountForTesting(CompletionHandler<void(uint64_t)>&& completionHandler)
{
    sendWithAsyncReply(Messages::GPUProcess::WebProcessConnectionCountForTesting(), WTF::move(completionHandler));
}

void GPUProcessProxy::runDisplayListDataTestsForTesting(Vector<Ref<WebCore::SharedBuffer>>&& webFonts, CompletionHandler<void(std::optional<Vector<String>>&&)>&& completionHandler)
{
    sendWithAsyncReply(Messages::GPUProcess::RunDisplayListDataTestsForTesting(WTF::move(webFonts)), WTF::move(completionHandler));
}

void GPUProcessProxy::didClose(IPC::Connection&)
{
    RELEASE_LOG_ERROR(Process, "%p - GPUProcessProxy::didClose:", this);
    gpuProcessExited(ProcessTerminationReason::Crash); // May cause |this| to get deleted.
}

void GPUProcessProxy::didReceiveInvalidMessage(IPC::Connection& connection, IPC::MessageName messageName, const Vector<uint32_t>&)
{
    logInvalidMessage(connection, messageName);

    WebProcessPool::didReceiveInvalidMessage(messageName);

    // Terminate the GPU process.
    terminate(messageName);

    // Since we've invalidated the connection we'll never get a IPC::Connection::Client::didClose
    // callback so we'll explicitly call it here instead.
    didClose(connection);
}

void GPUProcessProxy::didFinishLaunching(ProcessLauncher* launcher, IPC::Connection::Identifier&& connectionIdentifier)
{
    RELEASE_LOG(Process, "%p - GPUProcessProxy::didFinishLaunching:", this);

    bool didTerminate = !connectionIdentifier;

    AuxiliaryProcessProxy::didFinishLaunching(launcher, WTF::move(connectionIdentifier));

    if (didTerminate) {
        gpuProcessExited(ProcessTerminationReason::Crash);
        return;
    }

#if PLATFORM(COCOA)
    if (RefPtr networkProcess = NetworkProcessProxy::defaultNetworkProcess())
        networkProcess->sendXPCEndpointToProcess(*this);
#endif

    for (auto& processPool : WebProcessPool::allProcessPools())
        processPool->gpuProcessDidFinishLaunching(processID());

#if HAVE(POWERLOG_TASK_MODE_QUERY)
    dispatch_async(globalDispatchQueueSingleton(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), makeBlockPtr([weakThis = WeakPtr { *this }] () mutable {
        if (!isPowerLoggingInTaskMode())
            return;
        RunLoop::mainSingleton().dispatch([weakThis = WTF::move(weakThis)] () {
            if (RefPtr protectedThis = weakThis)
                protectedThis->enablePowerLogging();
        });
    }).get());
#endif

#if USE(EXTENSIONKIT)
    sendBookmarkDataForCacheDirectory();
#endif
}

#if ENABLE(WEBXR)
void GPUProcessProxy::webXRPromptAccepted(std::optional<WebCore::ProcessIdentity> processIdentity, CompletionHandler<void(bool)>&& completion)
{
    sendWithAsyncReply(Messages::GPUProcess::WebXRPromptAccepted(WTF::move(processIdentity)), WTF::move(completion));
}
#endif


void GPUProcessProxy::updateProcessAssertion()
{
    bool hasAnyForegroundWebProcesses = false;
    bool hasAnyBackgroundWebProcesses = false;

    for (auto& processPool : WebProcessPool::allProcessPools()) {
        hasAnyForegroundWebProcesses |= processPool->hasForegroundWebProcesses();
        hasAnyBackgroundWebProcesses |= processPool->hasBackgroundWebProcesses();
    }

    if (hasAnyForegroundWebProcesses) {
        if (!ProcessThrottler::isValidForegroundActivity(m_activityFromWebProcesses.get())) {
            m_activityFromWebProcesses = protect(throttler())->foregroundActivity("GPU for foreground view(s)"_s);
        }
        return;
    }
    if (hasAnyBackgroundWebProcesses) {
        if (!ProcessThrottler::isValidBackgroundActivity(m_activityFromWebProcesses.get())) {
            m_activityFromWebProcesses = protect(throttler())->backgroundActivity("GPU for background view(s)"_s);
        }
        return;
    }

    // Use std::exchange() instead of a simple nullptr assignment to avoid re-entering this
    // function during the destructor of the ProcessThrottler activity, before setting
    // m_activityFromWebProcesses.
    std::exchange(m_activityFromWebProcesses, nullptr);
}

static inline GPUProcessSessionParameters gpuProcessSessionParameters(const WebsiteDataStore& store)
{
    GPUProcessSessionParameters parameters;

    auto& resolvedDirectories = const_cast<WebsiteDataStore&>(store).resolvedDirectories();
    parameters.mediaCacheDirectory = resolvedDirectories.mediaCacheDirectory;
    SandboxExtension::Handle mediaCacheDirectoryExtensionHandle;
    if (!parameters.mediaCacheDirectory.isEmpty()) {
        if (auto handle = SandboxExtension::createHandleWithoutResolvingPath(parameters.mediaCacheDirectory, SandboxExtension::Type::ReadWrite))
            parameters.mediaCacheDirectorySandboxExtensionHandle = WTF::move(*handle);
    }

#if ENABLE(LEGACY_ENCRYPTED_MEDIA) || ENABLE(ENCRYPTED_MEDIA)
    parameters.mediaKeysStorageDirectory = resolvedDirectories.mediaKeysStorageDirectory;
    SandboxExtension::Handle mediaKeysStorageDirectorySandboxExtensionHandle;
    if (!parameters.mediaKeysStorageDirectory.isEmpty()) {
        if (auto handle = SandboxExtension::createHandleWithoutResolvingPath(parameters.mediaKeysStorageDirectory, SandboxExtension::Type::ReadWrite))
            parameters.mediaKeysStorageDirectorySandboxExtensionHandle = WTF::move(*handle);
    }
#endif

#if ENABLE(WEBGPU)
    parameters.webGPUPipelineCacheSalt = store.webGPUPipelineCacheSalt();
#endif

    return parameters;
}

void GPUProcessProxy::addSession(const WebsiteDataStore& store)
{
    if (!canSendMessage())
        return;

    if (m_sessionIDs.contains(store.sessionID()))
        return;

    send(Messages::GPUProcess::AddSession { store.sessionID(), gpuProcessSessionParameters(store) }, 0);
    m_sessionIDs.add(store.sessionID());
}

void GPUProcessProxy::removeSession(PAL::SessionID sessionID)
{
    if (!canSendMessage())
        return;

    if (m_sessionIDs.remove(sessionID))
        send(Messages::GPUProcess::RemoveSession { sessionID }, 0);
}

#if ENABLE(WEBGPU)
void GPUProcessProxy::updateWebGPUPipelineCacheSalt(PAL::SessionID sessionID, uint64_t salt)
{
    if (!canSendMessage() || !m_sessionIDs.contains(sessionID))
        return;

    send(Messages::GPUProcess::UpdateWebGPUPipelineCacheSalt { sessionID, salt }, 0);
}

void GPUProcessProxy::purgeWebGPUPipelineCaches(PAL::SessionID sessionID)
{
    if (!canSendMessage() || !m_sessionIDs.contains(sessionID))
        return;

    send(Messages::GPUProcess::PurgeWebGPUPipelineCaches { sessionID }, 0);
}
#endif

void GPUProcessProxy::sendPrepareToSuspend(IsSuspensionImminent isSuspensionImminent, double remainingRunTime, CompletionHandler<void()>&& completionHandler)
{
    RELEASE_LOG(ProcessSuspension, "%p - GPUProcessProxy::sendPrepareToSuspend:", this);
    sendWithAsyncReply(Messages::GPUProcess::PrepareToSuspend(isSuspensionImminent == IsSuspensionImminent::Yes, MonotonicTime::now() + Seconds(remainingRunTime)), WTF::move(completionHandler), 0, { }, ShouldStartProcessThrottlerActivity::No);
}

void GPUProcessProxy::sendProcessDidResume(ResumeReason)
{
    RELEASE_LOG(ProcessSuspension, "%p - GPUProcessProxy::sendProcessDidResume:", this);
    if (canSendMessage())
        send(Messages::GPUProcess::ProcessDidResume(), 0);
}

void GPUProcessProxy::terminateWebProcess(WebCore::ProcessIdentifier webProcessIdentifier, IPC::MessageName invalidMessageName)
{
    RELEASE_LOG_ERROR(Process, "GPUProcessProxy::terminateWebProcess: webProcessIdentifier=%" PRIu64, webProcessIdentifier.toUInt64());
    if (auto process = WebProcessProxy::processForIdentifier(webProcessIdentifier))
        process->requestTermination(ProcessTerminationReason::RequestedByGPUProcess, invalidMessageName);
}

#if ENABLE(MODEL_PROCESS)
void GPUProcessProxy::terminateModelProcess(IPC::MessageName invalidMessageName)
{
    RELEASE_LOG_ERROR(Process, "GPUProcessProxy::terminateModelProcess: invalidMessageName=%" PUBLIC_LOG_STRING, IPC::description(invalidMessageName).characters());
    if (RefPtr modelProcess = ModelProcessProxy::singletonIfCreated())
        modelProcess->terminateForInvalidMessage(invalidMessageName);
}
#endif

#if ENABLE(VIDEO) || ENABLE(WEB_AUDIO)
static RefPtr<WebPageProxy> pageForNowPlayingOwner(const WebCore::QualifiedPageIdentifier& owner)
{
    RefPtr process = WebProcessProxy::processForIdentifier(owner.processIdentifier());
    if (!process)
        return nullptr;

    // Under site isolation a page has a different WebCore::PageIdentifier in each of the processes hosting its
    // frames, so the identifier only resolves within the process the GPU process saw it in.
    for (Ref page : process->pages()) {
        if (page->webPageIDInProcess(*process) == owner.object())
            return page.ptr();
    }
    return nullptr;
}

void GPUProcessProxy::nowPlayingOwnerDidChange(std::optional<WebCore::QualifiedPageIdentifier> ownerPage)
{
    if (m_nowPlayingOwnerPage == ownerPage)
        return;

    if (auto previousOwnerPage = std::exchange(m_nowPlayingOwnerPage, ownerPage)) {
        if (RefPtr page = pageForNowPlayingOwner(*previousOwnerPage))
            page->hasActiveNowPlayingSessionChanged(false);
    }

    if (ownerPage) {
        if (RefPtr page = pageForNowPlayingOwner(*ownerPage))
            page->hasActiveNowPlayingSessionChanged(true);
    }
}

void GPUProcessProxy::withdrawNowPlayingCandidatesForPage(WebPageProxy& page)
{
    Ref protectedPage { page };

    bool wasOwner = false;
    page.forEachWebContentProcess([&](auto& process, auto pageID) {
        WebCore::QualifiedPageIdentifier identifier { pageID, process.coreProcessIdentifier() };
        wasOwner |= m_nowPlayingOwnerPage == identifier;
        send(Messages::GPUProcess::WithdrawNowPlayingCandidate(identifier), 0);
    });

    if (!wasOwner)
        return;

    // Forget the owner as well, so the election result that follows the withdrawal is reported rather than
    // dropped as unchanged.
    m_nowPlayingOwnerPage = std::nullopt;
    protectedPage->hasActiveNowPlayingSessionChanged(false);
}
#endif

#if HAVE(VISIBILITY_PROPAGATION_VIEW)
void GPUProcessProxy::didCreateContextForVisibilityPropagation(WebPageProxyIdentifier webPageProxyID, WebCore::PageIdentifier pageID, LayerHostingContextID contextID)
{
    RELEASE_LOG(Process, "%p - GPUProcessProxy::didCreateContextForVisibilityPropagation: webPageProxyID: %" PRIu64 ", pagePID: %" PRIu64 ", contextID: %u", this, webPageProxyID.toUInt64(), pageID.toUInt64(), contextID);
    RefPtr page = WebProcessProxy::webPage(webPageProxyID);
    if (!page) {
        RELEASE_LOG(Process, "%p - GPUProcessProxy::didCreateContextForVisibilityPropagation() No WebPageProxy with this identifier", this);
        return;
    }
    if (page->webPageIDInMainFrameProcess() == pageID) {
        page->didCreateContextInGPUProcessForVisibilityPropagation(contextID);
        return;
    }
    RefPtr provisionalPage = page->provisionalPageProxy();
    if (provisionalPage && provisionalPage->webPageID() == pageID) {
        provisionalPage->didCreateContextInGPUProcessForVisibilityPropagation(contextID);
        return;
    }
    RELEASE_LOG(Process, "%p - GPUProcessProxy::didCreateContextForVisibilityPropagation() There was a WebPageProxy for this identifier, but it had the wrong WebPage identifier.", this);
}
#endif

#if PLATFORM(MAC)
void GPUProcessProxy::setScreenProperties(const WebCore::ScreenProperties& properties)
{
    send(Messages::GPUProcess::SetScreenProperties { properties }, 0);
}
#endif

void GPUProcessProxy::updatePreferences(WebProcessProxy& webProcess)
{
    if (!canSendMessage())
        return;

    // FIXME (https://bugs.webkit.org/show_bug.cgi?id=241821): It's not ideal that these features are controlled by preferences-level feature flags (i.e. per-web view), but there is only
    // one GPU process and the runtime-enabled features backing these preferences are process-wide. We should refactor each of these features
    // so that they aren't process-global, and then reimplement this feature flag propagation to the GPU Process in a way that respects the
    // settings of the page that is hosting each media element.
    // For the time being, each of the below features are enabled in the GPU Process if it is enabled by at least one web page's preferences.
    // In practice, all web pages' preferences should agree on these feature flag values.
    GPUProcessPreferences gpuPreferences;
    for (Ref page : webProcess.pages()) {
        Ref webPreferences = page->preferences();
        if (!webPreferences->useGPUProcessForMediaEnabled())
            continue;
        copyEnabledWebPreferences(webPreferences, gpuPreferences);
    }
    
    send(Messages::GPUProcess::UpdateGPUProcessPreferences(gpuPreferences), 0);
}

void GPUProcessProxy::updateScreenPropertiesIfNeeded(WebProcessPool& processPool)
{
#if PLATFORM(MAC)
    if (!canSendMessage())
        return;

    setScreenProperties(processPool.cachedScreenProperties());
#else
    UNUSED_PARAM(processPool);
#endif
}

void GPUProcessProxy::didBecomeUnresponsive()
{
    RELEASE_LOG_ERROR(Process, "%p - GPUProcessProxy::didBecomeUnresponsive: GPUProcess with PID %d became unresponsive, terminating it", this, processID());
    terminate();
    gpuProcessExited(ProcessTerminationReason::Unresponsive);
}

#if !PLATFORM(COCOA)
void GPUProcessProxy::platformInitializeGPUProcessParameters(GPUProcessCreationParameters& parameters)
{
}
#endif

#if ENABLE(MEDIA_STREAM)
void GPUProcessProxy::voiceActivityDetected()
{
    for (Ref page : m_pagesListeningToVoiceActivity)
        page->voiceActivityDetected();
}

void GPUProcessProxy::startMonitoringCaptureDeviceRotation(PageIdentifier pageID, const String& persistentId, RotationMonitoringReason reason)
{
    if (auto* page = WebProcessProxy::webPage(pageID))
        page->startMonitoringCaptureDeviceRotation(persistentId, reason);
}

void GPUProcessProxy::stopMonitoringCaptureDeviceRotation(PageIdentifier pageID, const String& persistentId, RotationMonitoringReason reason)
{
    if (auto* page = WebProcessProxy::webPage(pageID))
        page->stopMonitoringCaptureDeviceRotation(persistentId, reason);
}

void GPUProcessProxy::rotationAngleForCaptureDeviceChanged(const String& persistentId, WebCore::VideoFrameRotation rotation)
{
    send(Messages::GPUProcess::RotationAngleForCaptureDeviceChanged(persistentId, rotation), 0);
}

#if PLATFORM(COCOA)
void GPUProcessProxy::startCapturePreview(std::optional<WebCore::CaptureDevice>&& videoDevice, std::optional<WebCore::CaptureDevice>&& audioDevice, WebCore::PageIdentifier pageIdentifier, WebCore::IntSize previewSize, WebCore::IntDegrees orientation, const WebCore::SecurityOriginData& origin, CompletionHandler<void(WebCore::HostingContext)>&& completionHandler)
{
    Vector<SandboxExtension::Handle> sandboxExtensions;
    if (!m_useMockCaptureDevices) {
        if (!m_capturePreviewSandboxAccess)
            m_capturePreviewSandboxAccess = CapturePreviewSandboxAccess { pageIdentifier };

        auto& access = *m_capturePreviewSandboxAccess;
        if (access.page == pageIdentifier) {
            if (videoDevice && !m_hasSentCameraSandboxExtension && !access.camera)
                access.camera = addCameraSandboxExtensions(sandboxExtensions);
            if (audioDevice && !m_hasSentMicrophoneSandboxExtension && !access.microphone)
                access.microphone = addMicrophoneSandboxExtension(sandboxExtensions);
#if PLATFORM(IOS) || PLATFORM(VISION)
            if ((videoDevice || audioDevice) && !m_hasSentTCCDSandboxExtension && !access.tccd)
                access.tccd = addTCCDSandboxExtension(sandboxExtensions);
#endif
        }
    }

    sendWithAsyncReply(Messages::GPUProcess::StartCapturePreview(WTF::move(videoDevice), WTF::move(audioDevice), pageIdentifier, previewSize, orientation, WTF::move(sandboxExtensions), applicationBundleIdentifier(), origin), WTF::move(completionHandler));
}

void GPUProcessProxy::capturePreviewAudioLevelChanged(WebCore::PageIdentifier pageIdentifier, float level)
{
    Borrow capturePreviewAudioLevelHandlers { m_capturePreviewAudioLevelHandlers };
    auto iterator = capturePreviewAudioLevelHandlers->find(pageIdentifier);
    if (iterator != capturePreviewAudioLevelHandlers->end())
        iterator->value(level);
}

void GPUProcessProxy::stopCapturePreview(WebCore::PageIdentifier pageIdentifier, CompletionHandler<void()>&& completionHandler)
{
    m_capturePreviewAudioLevelHandlers.remove(pageIdentifier);
    if (m_capturePreviewSandboxAccess && m_capturePreviewSandboxAccess->page == pageIdentifier)
        m_capturePreviewSandboxAccess = std::nullopt;
    sendWithAsyncReply(Messages::GPUProcess::StopCapturePreview(pageIdentifier), WTF::move(completionHandler));
}
#endif // PLATFORM(COCOA)

void GPUProcessProxy::microphoneMuteStatusChanged(bool isMuting)
{
    // FIXME: We are currently muting/unmuting the last capturing page. If all pages are muted, maybe we should favor the currently focused page if it has muted microphone capture.
    ASSERT(m_lastPageUsingMicrophone);
    if (!m_lastPageUsingMicrophone)
        return;
    if (RefPtr page = WebProcessProxy::webPage(*m_lastPageUsingMicrophone))
        page->microphoneMuteStatusChanged(isMuting);
}

#if PLATFORM(IOS_FAMILY)
void GPUProcessProxy::statusBarWasTapped(CompletionHandler<void()>&& completionHandler)
{
    if (RefPtr page = WebProcessProxy::audioCapturingWebPage())
        page->statusBarWasTapped();
    // Find the web page capturing audio and put focus on it.
    completionHandler();
}
#endif
#endif // ENABLE(MEDIA_STREAM)

#if HAVE(AUDIT_TOKEN)
void GPUProcessProxy::setPresentingApplicationAuditToken(WebCore::ProcessIdentifier processIdentifier, WebCore::PageIdentifier pageIdentifier, std::optional<CoreIPCAuditToken> auditToken)
{
    send(Messages::GPUProcess::SetPresentingApplicationAuditToken(processIdentifier, pageIdentifier, auditToken), 0);
}
#endif

#if PLATFORM(VISION) && ENABLE(MODEL_PROCESS)
#if HAVE(CORE_RE)
void GPUProcessProxy::requestSharedSimulationConnection(audit_token_t modelProcessAuditToken, CompletionHandler<void(std::optional<IPC::SharedFileHandle>)>&& completionHandler)
{
    sendWithAsyncReply(Messages::GPUProcess::RequestSharedSimulationConnection { modelProcessAuditToken }, WTF::move(completionHandler));
}
#endif

#if HAVE(TASK_IDENTITY_TOKEN)
void GPUProcessProxy::createMemoryAttributionIDForTask(WebCore::ProcessIdentity processIdentity, CompletionHandler<void(const std::optional<String>&)>&& completionHandler)
{
    sendWithAsyncReply(Messages::GPUProcess::CreateMemoryAttributionIDForTask { WTF::move(processIdentity) }, WTF::move(completionHandler));
}

void GPUProcessProxy::unregisterMemoryAttributionID(const String& attributionID, CompletionHandler<void()>&& completionHandler)
{
    sendWithAsyncReply(Messages::GPUProcess::UnregisterMemoryAttributionID { attributionID }, WTF::move(completionHandler));
}
#endif
#endif

std::optional<IPC::Connection::AsyncReplyID> GPUProcessProxy::sinkCompletedSnapshotToBitmap(RemoteSnapshotIdentifier identifier, WebCore::FrameIdentifier rootFrameIdentifier, CompletionHandler<void(std::optional<WebCore::ShareableBitmap::Handle>&&)>&& completionHandler)
{
    return sendWithAsyncReply(Messages::GPUProcess::SinkCompletedSnapshotToBitmap(identifier, rootFrameIdentifier), WTF::move(completionHandler));
}

void GPUProcessProxy::releaseSnapshot(RemoteSnapshotIdentifier identifier)
{
    send(Messages::GPUProcess::ReleaseSnapshot(identifier), 0);
}

void GPUProcessProxy::abandonSnapshotFrame(RemoteSnapshotIdentifier identifier, WebCore::FrameIdentifier frameIdentifier)
{
    send(Messages::GPUProcess::AbandonSnapshotFrame(identifier, frameIdentifier), 0);
}

void GPUProcessProxy::snapshotFrameWillBeDrawnByProcess(RemoteSnapshotIdentifier identifier, WebCore::FrameIdentifier frameIdentifier, WebCore::ProcessIdentifier processIdentifier)
{
    send(Messages::GPUProcess::SnapshotFrameWillBeDrawnByProcess(identifier, frameIdentifier, processIdentifier), 0);
}

void GPUProcessProxy::abandonSnapshotFramesOwnedBy(WebCore::ProcessIdentifier processIdentifier)
{
    send(Messages::GPUProcess::AbandonSnapshotFramesOwnedBy(processIdentifier), 0);
}

CompletionHandler<void(bool)> GPUProcessProxy::releaseSnapshotIfRootFails(RemoteSnapshotIdentifier identifier)
{
    return [weakThis = WeakPtr { *this }, identifier](bool success) {
        RefPtr protectedThis = weakThis.get();
        if (!success && protectedThis && protectedThis->hasConnection())
            protectedThis->releaseSnapshot(identifier);
    };
}

bool GPUProcessProxy::waitForSnapshot(RemoteSnapshotIdentifier identifier, Seconds timeout)
{
    // Synchronous rather than waiting for the sink's reply: a sync wait is what dispatches the
    // messages, from any web process, that ask the remaining frames to record. Kept behind the sink,
    // so that the sink's reply is sent first.
    return sendSync(Messages::GPUProcess::WaitForSnapshot(identifier), 0, timeout, IPC::SendSyncOption::MaintainOrderingWithAsyncMessages).succeeded();
}

#if HAVE(IOSURFACE)

void GPUProcessProxy::sinkCompletedSnapshotToIOSurface(RemoteSnapshotIdentifier identifier, float scale, const WebCore::ColorSpace& colorSpace, WebCore::FrameIdentifier rootFrameIdentifier, CompletionHandler<void(std::optional<ImageBufferBackendHandle>&&)>&& completionHandler)
{
    sendWithAsyncReply(Messages::GPUProcess::SinkCompletedSnapshotToIOSurface(identifier, scale, colorSpace, rootFrameIdentifier), WTF::move(completionHandler));
}

#endif

} // namespace WebKit

#endif // ENABLE(GPU_PROCESS)
