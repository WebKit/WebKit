/*
 * Copyright (C) 2019-2025 Apple Inc. All rights reserved.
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
#include "GPUProcess.h"

#if ENABLE(GPU_PROCESS)

#include "ArgumentCoders.h"
#include "Attachment.h"
#include "AuxiliaryProcessMessages.h"
#include "DisplayListDataTester.h"
#if ENABLE(MODEL_PROCESS)
#include "GPUConnectionToModelProcess.h"
#endif
#include "GPUConnectionToWebProcess.h"
#include "GPUProcessConnectionParameters.h"
#include "GPUProcessCreationParameters.h"
#include "GPUProcessPreferences.h"
#include "GPUProcessProxyMessages.h"
#include "GPUProcessSessionParameters.h"
#include "LogInitialization.h"
#include "Logging.h"
#include "RemoteMediaPlayerManagerProxy.h"
#include "RemoteSnapshot.h"
#include "RemoteSnapshotPDFDrawingTask.h"
#include "SandboxExtension.h"
#include "WebPageProxyMessages.h"
#include "WebProcessPoolMessages.h"
#include <WebCore/ClientOrigin.h>
#include <WebCore/DeprecatedGlobalSettings.h>
#include <WebCore/FloatSize.h>
#include <WebCore/FrameIdentifier.h>
#include <WebCore/LogInitialization.h>
#include <WebCore/MediaPlayer.h>
#include <WebCore/MemoryRelease.h>
#include <WebCore/NowPlayingManager.h>
#include <WebCore/RegistrableDomain.h>
#include <pal/crypto/CryptoDigest.h>
#include <wtf/Borrow.h>
#include <wtf/CallbackAggregator.h>
#include <wtf/CryptographicallyRandomNumber.h>
#include <wtf/HexNumber.h>
#include <wtf/Language.h>
#include <wtf/LogInitialization.h>
#include <wtf/MemoryPressureHandler.h>
#include <wtf/OptionSet.h>
#include <wtf/ProcessPrivilege.h>
#include <wtf/RunLoop.h>
#include <wtf/RuntimeApplicationChecks.h>
#include <wtf/Scope.h>
#include <wtf/UniqueRef.h>
#include <wtf/text/AtomString.h>
#include <wtf/text/CString.h>

#if ENABLE(WEBGPU) && HAVE(WEBGPU_IMPLEMENTATION)
#include <WebCore/WebGPUCreateImpl.h>
#endif

#if USE(AUDIO_SESSION)
#include "RemoteAudioSessionProxyManager.h"
#endif

#if ENABLE(MEDIA_STREAM)
#include <WebCore/MockRealtimeMediaSourceCenter.h>
#endif

#if ENABLE(MEDIA_STREAM) && PLATFORM(COCOA)
#include "CapturePreviewManager.h"
#include <WebCore/RealtimeMediaSourceCenter.h>
#include <wtf/cocoa/Entitlements.h>
#if PLATFORM(IOS_FAMILY)
#include <WebCore/MediaSessionHelperIOS.h>
#endif
#endif

#if PLATFORM(COCOA)
#include "ArgumentCodersCocoa.h"
#include <WebCore/CoreAudioCaptureUnit.h>
#include <WebCore/IOSurface.h>
#include <WebCore/UTIUtilities.h>
#include <WebCore/VP9UtilitiesCocoa.h>
#endif

#if HAVE(SCREEN_CAPTURE_KIT)
#include <WebCore/ScreenCaptureKitCaptureSource.h>
#endif

namespace WebKit {

using namespace WebCore;

// We wouldn't want the GPUProcess to repeatedly exit then relaunch when under memory pressure. In particular, we need to make sure the
// WebProcess has a change to schedule work after the GPUProcess get launched. For this reason, we make sure that the GPUProcess never
// idle-exits less than 5 seconds after getting launched. This amount of time should be sufficient for the WebProcess to schedule work
// work in the GPUProcess.
constexpr Seconds minimumLifetimeBeforeIdleExit { 5_s };

GPUProcess::GPUProcess()
    : m_idleExitTimer(*this, &GPUProcess::tryExitIfUnused)
{
    RELEASE_LOG(Process, "%p - GPUProcess::GPUProcess:", this);
#if ASSERT_ENABLED && PLATFORM(COCOA) && ENABLE(MEDIA_STREAM)
    CoreAudioCaptureUnit::allowStarting();
#endif
}

GPUProcess::~GPUProcess() = default;

const IPC::MessageTable& GPUProcess::messageTable() const
{
    return IPC::gpuProcessMessageTable();
}

GPUProcess& GPUProcess::singleton()
{
    static NeverDestroyed<Ref<GPUProcess>> gpuProcess = adoptRef(*new GPUProcess);
    return gpuProcess.get().get();
}

void GPUProcess::createGPUConnectionToWebProcess(WebCore::ProcessIdentifier identifier, PAL::SessionID sessionID, IPC::Connection::Handle&& connectionHandle, GPUProcessConnectionParameters&& parameters, CompletionHandler<void()>&& completionHandler)
{
    RELEASE_LOG(Process, "%p - GPUProcess::createGPUConnectionToWebProcess: processIdentifier=%" PRIu64, this, identifier.toUInt64());

    auto reply = makeScopeExit(WTF::move(completionHandler));
    // If sender exited before we received the handle, the handle may not be valid.
    if (!connectionHandle)
        return;

    auto newConnection = GPUConnectionToWebProcess::create(*this, identifier, sessionID, WTF::move(connectionHandle), WTF::move(parameters));

#if ENABLE(MEDIA_STREAM)
    // FIXME: We should refactor code to go from WebProcess -> GPUProcess -> UIProcess when getUserMedia is called instead of going from WebProcess -> UIProcess directly.
    auto access = m_mediaCaptureAccessMap.take(identifier);
    newConnection->updateCaptureAccess(access.allowAudioCapture, access.allowVideoCapture, access.allowDisplayCapture, access.willUseEchoCancellation);
    newConnection->setOrientationForMediaCapture(m_orientation);
#endif

#if ENABLE(IPC_TESTING_API)
    if (parameters.ignoreInvalidMessageForTesting)
        newConnection->connection().setIgnoreInvalidMessageForTesting();
#endif

    ASSERT(!m_webProcessConnections.contains(identifier));
    m_webProcessConnections.add(identifier, WTF::move(newConnection));
}

#if ENABLE(MODEL_PROCESS)
void GPUProcess::createGPUConnectionToModelProcess(WebCore::ProcessIdentifier webProcessIdentifier, IPC::Connection::Handle&& connectionHandle, CompletionHandler<void()>&& completionHandler)
{
    RELEASE_LOG(Process, "%p - GPUProcess::createGPUConnectionToModelProcess: processIdentifier=%" PRIu64, this, webProcessIdentifier.toUInt64());

    auto reply = makeScopeExit(WTF::move(completionHandler));
    if (!connectionHandle)
        return;

    Ref newConnection = GPUConnectionToModelProcess::create(*this, webProcessIdentifier, WTF::move(connectionHandle));
#if ENABLE(IPC_TESTING_API)
    if (parentProcessConnection()->ignoreInvalidMessageForTesting())
        newConnection->connection().setIgnoreInvalidMessageForTesting();
#endif
    m_modelProcessConnections.set(webProcessIdentifier, WTF::move(newConnection));
}

void GPUProcess::removeGPUConnectionToModelProcess(GPUConnectionToModelProcess& connection)
{
    RELEASE_LOG(Process, "%p - GPUProcess::removeGPUConnectionToModelProcess: processIdentifier=%" PRIu64, this, connection.webProcessIdentifier().toUInt64());
    auto it = m_modelProcessConnections.find(connection.webProcessIdentifier());
    if (it != m_modelProcessConnections.end() && it->value.ptr() == &connection)
        m_modelProcessConnections.remove(it);
    tryExitIfUnusedAndUnderMemoryPressure();
}
#endif

void GPUProcess::sharedPreferencesForWebProcessDidChange(WebCore::ProcessIdentifier identifier, SharedPreferencesForWebProcess&& sharedPreferencesForWebProcess, CompletionHandler<void()>&& completionHandler)
{
    if (RefPtr connection = m_webProcessConnections.get(identifier))
        connection->updateSharedPreferencesForWebProcess(WTF::move(sharedPreferencesForWebProcess));
    completionHandler();
}

void GPUProcess::securityFlagsDidChange(SecurityFlags::Storage&& securityFlags)
{
    SecurityFlags::Storage::update(WTF::move(securityFlags));
}

void GPUProcess::removeGPUConnectionToWebProcess(GPUConnectionToWebProcess& connection)
{
    RELEASE_LOG(Process, "%p - GPUProcess::removeGPUConnectionToWebProcess: processIdentifier=%" PRIu64, this, connection.webProcessIdentifier().toUInt64());
    ASSERT(m_webProcessConnections.contains(connection.webProcessIdentifier()));
    m_webProcessConnections.remove(connection.webProcessIdentifier());
#if ENABLE(MODEL_PROCESS)
    m_modelProcessConnections.remove(connection.webProcessIdentifier());
#endif

    removeTransferredImageBuffersForProcess(connection.webProcessIdentifier());
    abandonSnapshotFramesOwnedBy(connection.webProcessIdentifier());
    removeSnapshotsForProcess(connection.webProcessIdentifier());

    recomputeNowPlayingOwner();

    tryExitIfUnusedAndUnderMemoryPressure();
}

void GPUProcess::connectionToWebProcessClosed(IPC::Connection& connection)
{
}

bool GPUProcess::shouldTerminate()
{
    return m_webProcessConnections.isEmpty();
}

bool GPUProcess::canExitUnderMemoryPressure() const
{
    RELEASE_ASSERT(isMainRunLoop());
#if ENABLE(MEDIA_STREAM) && PLATFORM(COCOA)
    if (m_capturePreviewManager)
        return false;
#endif
    for (Ref webProcessConnection : borrow(m_webProcessConnections).values()) {
        if (!webProcessConnection->allowsExitUnderMemoryPressure())
            return false;
    }
    return true;
}

void GPUProcess::tryExitIfUnusedAndUnderMemoryPressure()
{
    ASSERT(isMainRunLoop());
    if (!MemoryPressureHandler::singleton().isUnderMemoryPressure())
        return;

    tryExitIfUnused();
}

void GPUProcess::tryExitIfUnused()
{
    RELEASE_ASSERT(isMainRunLoop());
    if (!canExitUnderMemoryPressure()) {
        m_idleExitTimer.stop();
        return;
    }

    // To avoid exiting the GPUProcess too aggressively while under memory pressure and make sure the WebProcess gets a
    // change to schedule work, we don't exit if we've been running for less than |minimumLifetimeBeforeIdleExit|.
    // In case of simulated memory pressure, we ignore this rule to avoid flakiness in our benchmarks and tests.
    auto lifetime = MonotonicTime::now() - m_creationTime;
    if (lifetime < minimumLifetimeBeforeIdleExit && !MemoryPressureHandler::singleton().isSimulatingMemoryPressure()) {
        RELEASE_LOG(Process, "GPUProcess::tryExitIfUnused: GPUProcess is idle and under memory pressure but it is not exiting because it has just launched");
        // Check again after the process have lived long enough (minimumLifetimeBeforeIdleExit) to see if the GPUProcess
        // can idle-exit then.
        if (!m_idleExitTimer.isActive())
            m_idleExitTimer.startOneShot(minimumLifetimeBeforeIdleExit - lifetime);
        return;
    }
    m_idleExitTimer.stop();

    RELEASE_LOG(Process, "GPUProcess::tryExitIfUnused: GPUProcess is exiting because we are under memory pressure and the process is no longer useful.");
    protect(parentProcessConnection())->send(Messages::GPUProcessProxy::ProcessIsReadyToExit(), 0);
}

void GPUProcess::lowMemoryHandler(Critical critical, Synchronous synchronous)
{
    RELEASE_LOG(Process, "GPUProcess::lowMemoryHandler: critical=%d, synchronous=%d", critical == Critical::Yes, synchronous == Synchronous::Yes);
    tryExitIfUnused();

    for (Ref connection : borrow(m_webProcessConnections).values())
        connection->lowMemoryHandler(critical, synchronous);

    WebCore::releaseGraphicsMemory(critical, synchronous);

#if PLATFORM(COCOA)
    if (critical == Critical::Yes)
        WebCore::IOSurface::releaseCGIOSurfaceContextResources();
#endif
}

void GPUProcess::initializeGPUProcess(GPUProcessCreationParameters&& parameters, CompletionHandler<void()>&& completionHandler)
{
    CompletionHandlerCallingScope callCompletionHandler(WTF::move(completionHandler));

    applyProcessCreationParameters(WTF::move(parameters.auxiliaryProcessParameters));
    SecurityFlags::Storage::update(WTF::move(parameters.securityFlags));
    RELEASE_LOG(Process, "%p - GPUProcess::initializeGPUProcess:", this);
    WTF::Thread::setCurrentThreadIsUserInitiated();

    auto& memoryPressureHandler = MemoryPressureHandler::singleton();
    memoryPressureHandler.setLowMemoryHandler([weakThis = WeakPtr { *this }] (Critical critical, Synchronous synchronous) {
        if (RefPtr process = weakThis.get())
            process->lowMemoryHandler(critical, synchronous);
    });
    memoryPressureHandler.install();

#if PLATFORM(IOS_FAMILY) || ENABLE(ROUTING_ARBITRATION)
    DeprecatedGlobalSettings::setShouldManageAudioSessionCategory(true);
#endif

#if ENABLE(MEDIA_STREAM)
    setMockCaptureDevicesEnabled(parameters.useMockCaptureDevices);
#if PLATFORM(MAC)
    SandboxExtension::consumePermanently(parameters.microphoneSandboxExtensionHandle);
#endif
#if PLATFORM(IOS_FAMILY)
CoreAudioCaptureUnit::defaultSingleton().setStatusBarWasTappedCallback([weakProcess = WeakPtr { *this }] (auto completionHandler) {
        if (RefPtr process = weakProcess.get())
            process->parentProcessConnection()->sendWithAsyncReply(Messages::GPUProcessProxy::StatusBarWasTapped(), [] { }, 0);
        completionHandler();
    });
#endif
#endif // ENABLE(MEDIA_STREAM)

#if USE(SANDBOX_EXTENSIONS_FOR_CACHE_AND_TEMP_DIRECTORY_ACCESS)
    SandboxExtension::consumePermanently(parameters.containerCachesDirectoryExtensionHandle);
#if ENABLE(LLVM_PROFILE_GENERATION)
    WebKit::initializeLLVMProfiling();
    WebCore::initializeLLVMProfiling();
    JSC::initializeLLVMProfiling();
#endif // ENABLE(LLVM_PROFILE_GENERATION)
#endif

    populateMobileGestaltCache(WTF::move(parameters.mobileGestaltExtensionHandle));

#if PLATFORM(COCOA) && ENABLE(REMOTE_INSPECTOR)
    SandboxExtension::consumePermanently(parameters.gpuToolsExtensionHandles);
#endif

#if PLATFORM(COCOA)
    WebCore::setImageSourceAllowableTypes({ });
#endif

    m_applicationVisibleName = WTF::move(parameters.applicationVisibleName);

    // Match the QoS of the UIProcess since the GPU process is doing rendering on its behalf.
    WTF::Thread::setCurrentThreadIsUserInteractive(0);

    if (!parameters.overrideLanguages.isEmpty())
        overrideUserPreferredLanguages(WTF::map(parameters.overrideLanguages, [](auto& language) -> RefPtr<StringImpl> {
            return language.impl();
        }));

#if ENABLE(VIDEO) || ENABLE(WEB_AUDIO)
    m_nowPlayingFallbackSession = parameters.nowPlayingFallbackSession;
#endif

#if USE(OS_STATE)
    registerWithStateDumper("GPUProcess state"_s);
#endif

    platformInitializeGPUProcess(parameters);
}

void GPUProcess::updateGPUProcessPreferences(GPUProcessPreferences&& preferences)
{
#if PLATFORM(COCOA)
    if (preferences.mediaResourceLoadTimeoutForTesting != std::exchange(m_preferences.mediaResourceLoadTimeoutForTesting, preferences.mediaResourceLoadTimeoutForTesting))
        WebCore::DeprecatedGlobalSettings::setMediaResourceLoadTimeoutForTesting(m_preferences.mediaResourceLoadTimeoutForTesting.value_or(0));
#endif

#if ENABLE(VP9)
    if (updatePreference(m_preferences.vp9DecoderEnabled, preferences.vp9DecoderEnabled)) {
        VP9TestingOverrides::singleton().setShouldEnableVP9Decoder(*m_preferences.vp9DecoderEnabled);
#if PLATFORM(COCOA)
        if (!m_haveEnabledVP9Decoder && *m_preferences.vp9DecoderEnabled) {
            m_haveEnabledVP9Decoder = true;
            WebCore::registerSupplementalVP9Decoder();
        }
#endif
    }
#if PLATFORM(COCOA)
    if (preferences.swVPDecodersAlwaysEnabled != std::exchange(m_preferences.swVPDecodersAlwaysEnabled, preferences.swVPDecodersAlwaysEnabled))
        VP9TestingOverrides::singleton().setSWVPDecodersAlwaysEnabled(m_preferences.swVPDecodersAlwaysEnabled);

    if (!m_haveEnabledSWVP9Decoder && WebCore::shouldEnableSWVP9Decoder()) {
        WebCore::registerWebKitVP9Decoder();
        m_haveEnabledSWVP9Decoder = true;
    }
#endif
#endif
}

bool GPUProcess::updatePreference(std::optional<bool>& oldPreference, std::optional<bool>& newPreference)
{
    if (newPreference.has_value() && oldPreference != newPreference) {
        oldPreference = WTF::move(newPreference);
        return true;
    }
    
    if (!oldPreference.has_value()) {
        oldPreference = false;
        return true;
    }
    
    return false;
}

void GPUProcess::userPreferredLanguagesChanged(Vector<String>&& languages)
{
    overrideUserPreferredLanguages(WTF::map(languages, [](auto& language) -> RefPtr<StringImpl> {
        return language.impl();
    }));
}

void GPUProcess::prepareToSuspend(bool isSuspensionImminent, MonotonicTime, CompletionHandler<void()>&& completionHandler)
{
    RELEASE_LOG(ProcessSuspension, "%p - GPUProcess::prepareToSuspend(), isSuspensionImminent: %d", this, isSuspensionImminent);

    lowMemoryHandler(Critical::Yes, Synchronous::Yes);
    completionHandler();
}

void GPUProcess::processDidResume()
{
    RELEASE_LOG(ProcessSuspension, "%p - GPUProcess::processDidResume()", this);
    resume();
}

void GPUProcess::resume()
{
}

GPUConnectionToWebProcess* GPUProcess::webProcessConnection(WebCore::ProcessIdentifier identifier) const
{
    return m_webProcessConnections.get(identifier);
}

static bool isPreferredNowPlayingCandidate(const WebCore::NowPlayingCandidateState& candidate, const WebCore::NowPlayingCandidateState& incumbent)
{
    // Mirrors the logic in PlatformMediaSessionManager::bestEligibleSessionForRemoteControls +
    // HTMLMediaElement::selectBestMediaSession:
    bool candidateIsAudioVideo = candidate.presentationType != WebCore::PlatformMediaSessionMediaType::WebAudio;
    bool incumbentIsAudioVideo = incumbent.presentationType != WebCore::PlatformMediaSessionMediaType::WebAudio;
    if (candidateIsAudioVideo != incumbentIsAudioVideo)
        return candidateIsAudioVideo;

    if (candidateIsAudioVideo) {
        if (candidate.isLargeEnoughForMainContent != incumbent.isLargeEnoughForMainContent)
            return candidate.isLargeEnoughForMainContent;
        return candidate.mostRecentUserInteractionTime.value_or(WallTime { }) > incumbent.mostRecentUserInteractionTime.value_or(WallTime { });
    }

    if (candidate.isPlaying != incumbent.isPlaying)
        return candidate.isPlaying;
    return false;
}

namespace {

enum class NowPlayingSeatRole : bool { EligibleOwner, CommandOnly };

struct NowPlayingSeat {
    WebCore::ProcessIdentifier process;
    NowPlayingSeatRole role;

    friend bool operator==(const NowPlayingSeat&, const NowPlayingSeat&) = default;
};

}

void GPUProcess::recomputeNowPlayingOwner()
{
    RefPtr<GPUConnectionToWebProcess> winningConnection;
    std::optional<NowPlayingCandidateState> winnerState;
    std::optional<PageIdentifier> winnerPage;

    // Seed with the current owner so that equal candidates keep the incumbent, since the candidates are stored in
    // a HashMap whose iteration order is not stable.
    if (m_activeNowPlayingOwner) {
        if (RefPtr connection = webProcessConnection(m_activeNowPlayingOwner->process)) {
            auto it = connection->nowPlayingCandidates().find(m_activeNowPlayingOwner->page);
            if (it != connection->nowPlayingCandidates().end() && it->value->state) {
                winningConnection = connection;
                winnerState = *it->value->state;
                winnerPage = m_activeNowPlayingOwner->page;
            }
        }
    }

    for (Ref connection : m_webProcessConnections.values()) {
        for (auto& entry : connection->nowPlayingCandidates()) {
            if (!entry.value->state)
                continue;
            if (!winnerState || isPreferredNowPlayingCandidate(*entry.value->state, *winnerState)) {
                winningConnection = connection.ptr();
                winnerState = *entry.value->state;
                winnerPage = entry.key;
            }
        }
    }

    RefPtr<GPUConnectionToWebProcess> seatedConnection;
    std::optional<NowPlayingOwner> eligibleOwner;
    std::optional<QualifiedMediaSessionIdentifier> commandTarget;

    if (winnerState) {
        seatedConnection = winningConnection;
        eligibleOwner = NowPlayingOwner { winningConnection->webProcessIdentifier(), *winnerPage, winnerState->sessionIdentifier };
        commandTarget = QualifiedMediaSessionIdentifier { winnerState->sessionIdentifier, winningConnection->webProcessIdentifier() };
    } else if (m_nowPlayingFallbackSession) {
        if (RefPtr connection = webProcessConnection(m_nowPlayingFallbackSession->processIdentifier())) {
            seatedConnection = connection;
            commandTarget = m_nowPlayingFallbackSession;
        }
    }

    // A single connection is the NowPlayingManager client at a time: the elected owner (which also drives the
    // NowPlaying panel and audio session) or, when no session is eligible, a command-only fallback that receives
    // remote commands but shows no panel. Track the seated process and role so an unrelated recompute does not
    // churn a fallback client's remote-command listener.
    std::optional<NowPlayingSeat> previousSeat;
    if (m_remoteCommandTarget) {
        auto previousRole = m_activeNowPlayingOwner ? NowPlayingSeatRole::EligibleOwner : NowPlayingSeatRole::CommandOnly;
        previousSeat = NowPlayingSeat { m_remoteCommandTarget->processIdentifier(), previousRole };
    }
    std::optional<NowPlayingSeat> newSeat;
    if (seatedConnection) {
        auto newRole = eligibleOwner ? NowPlayingSeatRole::EligibleOwner : NowPlayingSeatRole::CommandOnly;
        newSeat = NowPlayingSeat { seatedConnection->webProcessIdentifier(), newRole };
    }

    if (eligibleOwner) {
        // Add the new owner as the client before resigning the previous one so the panel never blanks between
        // owners (NowPlayingManager::removeClient no-ops once m_client has been replaced). This also refreshes the
        // owner's NowPlayingInfo, so it runs even when the seat is unchanged.
        seatedConnection->becomeNowPlayingOwner(eligibleOwner->page);
        if (previousSeat && previousSeat->process != seatedConnection->webProcessIdentifier()) {
            if (RefPtr previous = webProcessConnection(previousSeat->process))
                previous->resignNowPlayingManagerClient();
        }
    } else if (newSeat != previousSeat) {
        // No eligible session. Resign the previous client first so an owner->fallback transition drops the stale
        // panel, then seat the UI process's current session (if any) as a command-only client. Skipped entirely
        // when it is already the command-only client, so its remote-command listener is not destroyed and recreated.
        if (previousSeat) {
            if (RefPtr previous = webProcessConnection(previousSeat->process))
                previous->resignNowPlayingManagerClient();
        }
        if (seatedConnection)
            seatedConnection->becomeRemoteCommandFallbackTarget();
    }

    auto ownerPage = [&]() -> std::optional<QualifiedPageIdentifier> {
        if (!eligibleOwner)
            return std::nullopt;
        return QualifiedPageIdentifier { eligibleOwner->page, eligibleOwner->process };
    }();
    auto previousOwnerPage = [&]() -> std::optional<QualifiedPageIdentifier> {
        if (!m_activeNowPlayingOwner)
            return std::nullopt;
        return QualifiedPageIdentifier { m_activeNowPlayingOwner->page, m_activeNowPlayingOwner->process };
    }();

    m_activeNowPlayingOwner = eligibleOwner;
    m_remoteCommandTarget = commandTarget;

#if ENABLE(VIDEO) || ENABLE(WEB_AUDIO)
    // The UI process owns the per-page "is the NowPlaying session" state, so it hears the election result
    // directly rather than through the content processes, none of which can see the whole picture.
    if (ownerPage != previousOwnerPage)
        protect(parentProcessConnection())->send(Messages::GPUProcessProxy::NowPlayingOwnerDidChange(ownerPage), 0);
#else
    UNUSED_VARIABLE(ownerPage);
    UNUSED_VARIABLE(previousOwnerPage);
#endif
}

void GPUProcess::setNowPlayingFallbackSession(std::optional<WebCore::QualifiedMediaSessionIdentifier> session)
{
    m_nowPlayingFallbackSession = session;

    // The fallback is only consulted when the election has no eligible owner, and every change to the candidates
    // recomputes on its own, so an owner means this cannot change the outcome.
    if (m_activeNowPlayingOwner)
        return;

    recomputeNowPlayingOwner();
}

void GPUProcess::withdrawNowPlayingCandidate(WebCore::QualifiedPageIdentifier page)
{
    // Sent by the UI process when a page commits a new main-frame load. The page re-enters the election on
    // its next candidate push if it still has an eligible session.
    if (RefPtr connection = webProcessConnection(page.processIdentifier()))
        connection->clearNowPlayingInfoForPage(page.object());
}

void GPUProcess::nowPlayingClientDidClose(WebCore::ProcessIdentifier process)
{
    if (m_nowPlayingFallbackSession && m_nowPlayingFallbackSession->processIdentifier() == process)
        m_nowPlayingFallbackSession = std::nullopt;
    if (m_remoteCommandTarget && m_remoteCommandTarget->processIdentifier() == process)
        m_remoteCommandTarget = std::nullopt;

    recomputeNowPlayingOwner();
}

std::optional<MediaSessionIdentifier> GPUProcess::remoteCommandTargetSessionInProcess(ProcessIdentifier process) const
{
    if (!m_remoteCommandTarget)
        return std::nullopt;

    // The caller is the NowPlayingManager client, which is always the target's own process; the bare
    // MediaSessionIdentifier is only meaningful there.
    ASSERT(m_remoteCommandTarget->processIdentifier() == process);
    if (m_remoteCommandTarget->processIdentifier() != process) {
        RELEASE_LOG_ERROR(Media, "GPUProcess::remoteCommandTargetSessionInProcess: command target belongs to another process; delivering nothing rather than a cross-process identifier");
        return std::nullopt;
    }

    return m_remoteCommandTarget->object();
}

void GPUProcess::updateSandboxAccess(const Vector<SandboxExtension::Handle>& extensions)
{
    RELEASE_LOG(WebRTC, "GPUProcess::updateSandboxAccess: Adding %zu extensions", extensions.size());
    for (auto& extension : borrow(extensions))
        SandboxExtension::consumePermanently(extension);
}

void GPUProcess::handOverTransferredImageBuffers(Vector<WebCore::ImageBufferTransferIdentifier>&& identifiers, WebCore::ProcessIdentifier destinationProcess)
{
    Locker locker(m_globalResourceLocker);
    // Not waited for, so the destination may already have claimed some of them.
    for (auto identifier : identifiers) {
        auto iterator = m_transferredImageBuffers.find(identifier);
        if (iterator != m_transferredImageBuffers.end())
            iterator->value.owner = destinationProcess;
    }
}

WebCore::ImageBufferTransferIdentifier GPUProcess::depositTransferredImageBuffer(WebCore::ProcessIdentifier owner, Ref<WebCore::ImageBuffer>&& imageBuffer)
{
    Locker locker(m_globalResourceLocker);
    auto identifier = WebCore::ImageBufferTransferIdentifier::createVersion4();
    RELEASE_ASSERT(m_transferredImageBuffers.add(identifier, TransferredImageBuffer { owner, WTF::move(imageBuffer) }).isNewEntry);
    return identifier;
}

RefPtr<WebCore::ImageBuffer> GPUProcess::takeTransferredImageBuffer(WebCore::ImageBufferTransferIdentifier identifier)
{
    Locker locker(m_globalResourceLocker);
    return m_transferredImageBuffers.take(identifier).imageBuffer;
}

void GPUProcess::removeTransferredImageBuffersForProcess(WebCore::ProcessIdentifier processIdentifier)
{
    Locker locker(m_globalResourceLocker);
    // Keyed on the owner: once ownership has moved on, the depositing process going away must not
    // take the buffer from the process it was handed to.
    m_transferredImageBuffers.removeIf([&](auto& entry) {
        return entry.value.owner == processIdentifier;
    });
}

// Long enough for any frame whose process is responsive. One whose process is not, or went away
// before connecting here, draws nothing rather than holding up whoever is waiting for the snapshot.
static constexpr Seconds snapshotDeadline = 10_s;

Ref<RemoteSnapshot> GPUProcess::ensureSnapshot(RemoteSnapshotIdentifier snapshotIdentifier, std::optional<FrameIdentifier> rootFrameIdentifier)
{
    RefPtr<RemoteSnapshot> snapshot;
    bool isNewEntry = false;
    {
        Locker locker(m_globalResourceLocker);
        snapshot = m_snapshots.ensure(snapshotIdentifier, [&] {
            isNewEntry = true;
            return RemoteSnapshot::create(rootFrameIdentifier);
        }).iterator->value.ptr();
    }
    // Only one frame can be the root.
    if (snapshot->rootFrameIdentifier() != rootFrameIdentifier)
        snapshot->fail();
    if (isNewEntry) {
        // Identifiers are never reused, so finding one when the deadline comes means it is this snapshot.
        callOnMainRunLoop([snapshotIdentifier] {
            RunLoop::mainSingleton().dispatchAfter(snapshotDeadline, [snapshotIdentifier] {
                GPUProcess::singleton().snapshotDeadlineExpired(snapshotIdentifier);
            });
        });
    }
    return snapshot.releaseNonNull();
}

void GPUProcess::snapshotDeadlineExpired(RemoteSnapshotIdentifier snapshotIdentifier)
{
    RefPtr snapshot = this->snapshot(snapshotIdentifier);
    if (!snapshot)
        return;
    bool isAwaited = snapshot->isAwaited();
    snapshot->abandonUnresolvedFrames();
    // Whoever is waiting takes it now. Anything else is not coming for it, such as a root whose
    // process went away after the snapshot was released, or a GPU process that was relaunched under
    // whoever asked for it.
    if (!isAwaited || snapshot->hasFailed())
        releaseSnapshot(snapshotIdentifier);
}

void GPUProcess::createSnapshot(RemoteSnapshotIdentifier snapshotIdentifier, FrameIdentifier rootFrameIdentifier, const FloatSize& size, ProcessIdentifier rootProcessIdentifier)
{
    // May already exist, if whoever draws it asked first.
    Ref snapshot = ensureSnapshot(snapshotIdentifier, rootFrameIdentifier);
    snapshot->setSize(size);
    snapshot->setFrameOwner(rootFrameIdentifier, rootProcessIdentifier);
}

void GPUProcess::failSnapshot(RemoteSnapshotIdentifier snapshotIdentifier)
{
    // Created failed if it does not exist yet, so that whoever asks to draw it afterwards does not
    // wait for it.
    ensureSnapshot(snapshotIdentifier, std::nullopt)->fail();
}

Ref<RemoteSnapshot> GPUProcess::snapshotForRecorder(RemoteSnapshotIdentifier snapshotIdentifier)
{
    if (RefPtr snapshot = this->snapshot(snapshotIdentifier))
        return snapshot.releaseNonNull();
    // Already released, so let the recorder fill a snapshot that is dropped with it.
    return RemoteSnapshot::create(std::nullopt);
}

RefPtr<RemoteSnapshot> GPUProcess::snapshot(RemoteSnapshotIdentifier snapshotIdentifier)
{
    Locker locker(m_globalResourceLocker);
    return m_snapshots.get(snapshotIdentifier);
}

void GPUProcess::abandonSnapshotFrame(RemoteSnapshotIdentifier snapshotIdentifier, FrameIdentifier frameIdentifier)
{
    if (RefPtr snapshot = this->snapshot(snapshotIdentifier))
        snapshot->abandonFrame(frameIdentifier);
}

void GPUProcess::snapshotFrameWillBeDrawnByProcess(RemoteSnapshotIdentifier snapshotIdentifier, FrameIdentifier frameIdentifier, ProcessIdentifier processIdentifier)
{
    // A process that has not connected yet may still do so to record the frame, so only its
    // going away abandons the frame. The UI process says so if it has not connected by then.
    if (RefPtr snapshot = this->snapshot(snapshotIdentifier))
        snapshot->setFrameOwner(frameIdentifier, processIdentifier);
}

void GPUProcess::abandonSnapshotFramesOwnedBy(ProcessIdentifier processIdentifier)
{
    Vector<Ref<RemoteSnapshot>> snapshots;
    {
        Locker locker(m_globalResourceLocker);
        snapshots = copyToVector(m_snapshots.values());
    }
    for (Ref snapshot : snapshots)
        snapshot->abandonFramesOwnedBy(processIdentifier);
}

void GPUProcess::takeSnapshotWhenComplete(RemoteSnapshotIdentifier identifier, FrameIdentifier rootFrameIdentifier, CompletionHandler<void(RefPtr<RemoteSnapshot>&&)>&& completionHandler)
{
    // May be asked for before its root has created it, since the UI process asks as soon as it
    // has asked for the root. Anything that went wrong since is reported as failure.
    Ref snapshot = ensureSnapshot(identifier, rootFrameIdentifier);
    snapshot->whenComplete([identifier, snapshot, completionHandler = WTF::move(completionHandler)](bool success) mutable {
        {
            Ref gpuProcess = GPUProcess::singleton();
            Locker locker(gpuProcess->m_globalResourceLocker);
            auto iterator = gpuProcess->m_snapshots.find(identifier);
            if (iterator != gpuProcess->m_snapshots.end() && iterator->value.ptr() == snapshot.ptr())
                gpuProcess->m_snapshots.remove(iterator);
        }
        completionHandler(success ? RefPtr { WTF::move(snapshot) } : nullptr);
    });
}

#if PLATFORM(COCOA)

void GPUProcess::sinkCompletedSnapshotToPDF(RemoteSnapshotIdentifier identifier, FrameIdentifier rootFrameIdentifier, std::optional<ProcessIdentifier> printProcessIdentifier, CompletionHandler<void(RefPtr<WebCore::SharedBuffer>&&)>&& completionHandler)
{
    takeSnapshotWhenComplete(identifier, rootFrameIdentifier, [rootFrameIdentifier, printProcessIdentifier, completionHandler = WTF::move(completionHandler)](RefPtr<RemoteSnapshot>&& snapshot) mutable {
        if (!snapshot) {
            completionHandler({ });
            return;
        }
        RemoteSnapshotPDFDrawingTask::create(snapshot.releaseNonNull(), rootFrameIdentifier, WTF::move(completionHandler))->start(printProcessIdentifier);
    });
}

#endif

void GPUProcess::sinkCompletedSnapshotToBitmap(RemoteSnapshotIdentifier identifier, FrameIdentifier rootFrameIdentifier, CompletionHandler<void(std::optional<WebCore::ShareableBitmap::Handle>&&)>&& completionHandler)
{
    takeSnapshotWhenComplete(identifier, rootFrameIdentifier, [rootFrameIdentifier, completionHandler = WTF::move(completionHandler)](RefPtr<RemoteSnapshot>&& snapshotMoveIn) mutable {
        const RefPtr snapshot = WTF::move(snapshotMoveIn);
        if (!snapshot) {
            completionHandler({ });
            return;
        }
        completionHandler(snapshot->drawToBitmap(snapshot->size(), rootFrameIdentifier));
    });
}

#if HAVE(IOSURFACE)

void GPUProcess::sinkCompletedSnapshotToIOSurface(RemoteSnapshotIdentifier identifier, float scale, const ColorSpace& colorSpace, FrameIdentifier rootFrameIdentifier, CompletionHandler<void(std::optional<ImageBufferBackendHandle>&&)>&& completionHandler)
{
    takeSnapshotWhenComplete(identifier, rootFrameIdentifier, [identifier, scale, colorSpace, rootFrameIdentifier, completionHandler = WTF::move(completionHandler)](RefPtr<RemoteSnapshot>&& snapshotMoveIn) mutable {
        const RefPtr snapshot = WTF::move(snapshotMoveIn);
        if (!snapshot) {
            completionHandler({ });
            return;
        }
        // The surface outlives this call in the UI process, so charge it to the process that asked for it.
        RefPtr connection = GPUProcess::singleton().webProcessConnection(identifier.processIdentifier());
        if (!connection) {
            completionHandler({ });
            return;
        }
        bool useIOSurfaceWebKitBehavior = false;
#if USE(APPLE_INTERNAL_SDK)
        useIOSurfaceWebKitBehavior = connection->sharedPreferencesForWebProcessValue().useIOSurfaceWebKitBehavior;
#endif
        completionHandler(snapshot->drawToIOSurface(snapshot->size(), scale, colorSpace, rootFrameIdentifier, connection->webProcessIdentity(), useIOSurfaceWebKitBehavior));
    });
}

#endif

void GPUProcess::releaseSnapshot(RemoteSnapshotIdentifier identifier)
{
    // Currently it's not possible to know if a snapshot exists, hence no ASSERT.
    RefPtr<RemoteSnapshot> snapshot;
    {
        Locker locker(m_globalResourceLocker);
        snapshot = m_snapshots.take(identifier);
    }
    // Anything still waiting for it would otherwise wait for frames that will never be asked for.
    if (snapshot)
        snapshot->fail();
}

void GPUProcess::waitForSnapshot(RemoteSnapshotIdentifier identifier, CompletionHandler<void()>&& completionHandler)
{
    // Sent after the sink, keeping its order, so a snapshot that is not here has already been drawn.
    RefPtr snapshot = this->snapshot(identifier);
    if (!snapshot) {
        completionHandler();
        return;
    }
    // After the sink waiting for it, so that its reply is sent first.
    snapshot->whenComplete([completionHandler = WTF::move(completionHandler)](bool) mutable {
        completionHandler();
    });
}

void GPUProcess::removeSnapshotsForProcess(WebCore::ProcessIdentifier processIdentifier)
{
    // Only the minting process can ask for a snapshot to be drawn.
    Vector<Ref<RemoteSnapshot>> snapshots;
    {
        Locker locker(m_globalResourceLocker);
        m_snapshots.removeIf([&](auto& entry) {
            if (entry.key.processIdentifier() != processIdentifier)
                return false;
            snapshots.append(entry.value);
            return true;
        });
    }
    for (Ref snapshot : snapshots)
        snapshot->fail();
}

#if ENABLE(MEDIA_STREAM)
void GPUProcess::setMockCaptureDevicesEnabled(bool isEnabled)
{
    WebCore::MockRealtimeMediaSourceCenter::setMockRealtimeMediaSourceCenterEnabled(isEnabled);
}

void GPUProcess::setOrientationForMediaCapture(WebCore::IntDegrees orientation)
{
    m_orientation = orientation;

#if PLATFORM(COCOA)
    if (RefPtr manager = m_capturePreviewManager)
        manager->setOrientation(orientation);
#endif

    for (Ref connection : borrow(m_webProcessConnections).values())
        connection->setOrientationForMediaCapture(orientation);
}

void GPUProcess::enableMicrophoneMuteStatusAPI()
{
#if PLATFORM(COCOA)
    CoreAudioCaptureUnit::defaultSingleton().setMuteStatusChangedCallback([weakProcess = WeakPtr { *this }] (bool isMuting) {
        if (RefPtr process = weakProcess.get())
            protect(process->parentProcessConnection())->send(Messages::GPUProcessProxy::MicrophoneMuteStatusChanged(isMuting), 0);
    });
#endif
}

void GPUProcess::rotationAngleForCaptureDeviceChanged(const String& persistentId, WebCore::VideoFrameRotation rotation)
{
#if PLATFORM(COCOA)
    if (RefPtr manager = m_capturePreviewManager)
        manager->rotationAngleForCaptureDeviceChanged(persistentId, rotation);
#endif
    for (Ref connection : borrow(m_webProcessConnections).values())
        connection->rotationAngleForCaptureDeviceChanged(persistentId, rotation);
}

#if ENABLE(MEDIA_STREAM) && PLATFORM(COCOA)
void GPUProcess::startCapturePreview(std::optional<WebCore::CaptureDevice>&& videoDevice, std::optional<WebCore::CaptureDevice>&& audioDevice, WebCore::PageIdentifier pageIdentifier, WebCore::IntSize previewSize, WebCore::IntDegrees orientation, Vector<SandboxExtension::Handle>&& sandboxExtensions, String&& applicationBundleIdentifier, WebCore::SecurityOriginData&& origin, CompletionHandler<void(WebCore::HostingContext)>&& completionHandler)
{
    // FIXME: The manager is per process while requests are per page, so for now fail a second page's
    // prompt while another is up until we figure out a better solution.
    if (m_capturePreviewPage && *m_capturePreviewPage != pageIdentifier) {
        RELEASE_LOG_ERROR(WebRTC, "GPUProcess::startCapturePreview: a preview is already running for another page");
        return completionHandler({ });
    }

    m_capturePreviewPage = pageIdentifier;

    // Do not consumePermanently(): the preview's extensions are revoked when the prompt is dismissed. If the user
    // gives permission to capture the sandbox will be extended as necessary.
    for (auto& handle : borrow(sandboxExtensions)) {
        if (RefPtr extension = SandboxExtension::create(WTF::move(handle)); extension && extension->consume())
            m_capturePreviewSandboxExtensions.append(extension.releaseNonNull());
    }

    ensureAVCaptureServerConnection();

#if ENABLE(APP_PRIVACY_REPORT) && !PLATFORM(MACCATALYST)
    bool hasCaptureIdentity = setCaptureTCCIdentity(applicationBundleIdentifier) || WebCore::RealtimeMediaSourceCenter::singleton().hasIdentity();

    // Fail immediately if we don't have a capture identity as -[AVCaptureSession init] will throw.
    if (!hasCaptureIdentity && videoDevice) {
        RELEASE_LOG_ERROR(WebRTC, "GPUProcess::startCapturePreview: no capture identity, refusing to preview");
        stopCapturePreviewManager();
        return completionHandler({ });
    }
#else
    UNUSED_PARAM(applicationBundleIdentifier);
#endif

    if (!setUpCapturePreviewEnvironment(pageIdentifier, origin, !!videoDevice)) {
        stopCapturePreviewManager();
        return completionHandler({ });
    }

    if (!m_capturePreviewManager) {
        m_capturePreviewManager = CapturePreviewManager::create(pageIdentifier, [pageIdentifier](float level) {
            if (RefPtr connection = GPUProcess::singleton().parentProcessConnection())
                connection->send(Messages::GPUProcessProxy::CapturePreviewAudioLevelChanged(pageIdentifier, level), 0);
        });
    }

    RefPtr manager = m_capturePreviewManager;
    manager->setOrientation(orientation);
    manager->start(WTF::move(videoDevice), WTF::move(audioDevice), previewSize, WTF::move(completionHandler));

    // Nothing could be started, so don't keep the manager, and the process, around for it.
    if (!manager->isRunning())
        stopCapturePreviewManager();
}

bool GPUProcess::setUpCapturePreviewEnvironment(WebCore::PageIdentifier pageIdentifier, const WebCore::SecurityOriginData& origin, bool hasCamera)
{
    if (!setCaptureAttributionString(origin)) {
        RELEASE_LOG_ERROR(WebRTC, "GPUProcess::startCapturePreview: unable to set capture attribution, refusing to preview");
        return false;
    }

#if PLATFORM(IOS_FAMILY) || ENABLE(EXTENSION_MEDIA_CAPABILITIES)
    auto isConnectionForPage = [&](GPUConnectionToWebProcess& connection) {
#if HAVE(AUDIT_TOKEN)
        if (connection.presentingApplicationAuditTokens().contains(pageIdentifier))
            return true;
#endif
#if ENABLE(EXTENSION_MEDIA_CAPABILITIES)
        if (connection.mediaPlaybackEnvironment(pageIdentifier))
            return true;
#endif
        UNUSED_PARAM(connection);
        return false;
    };
    RefPtr<GPUConnectionToWebProcess> pageConnection;
    for (Ref connection : m_webProcessConnections.values()) {
        if (isConnectionForPage(connection)) {
            pageConnection = connection.ptr();
            break;
        }
    }
#endif

#if ENABLE(EXTENSION_MEDIA_CAPABILITIES) && !PLATFORM(IOS_FAMILY_SIMULATOR)
    RetainPtr mediaEnvironment = pageConnection ? pageConnection->mediaPlaybackEnvironment(pageIdentifier) : nullptr;
    bool hasMediaEnvironment = !!mediaEnvironment;
    WebCore::RealtimeMediaSourceCenter::singleton().setCurrentMediaEnvironment(WTF::move(mediaEnvironment));
    if (!hasMediaEnvironment && !WebCore::RealtimeMediaSourceCenter::singleton().hasIdentity() && hasCamera
        && WTF::processHasEntitlement("com.apple.developer.web-browser-engine.rendering"_s)) {
        RELEASE_LOG_ERROR(WebRTC, "GPUProcess::startCapturePreview: no media environment, refusing to preview");
        return false;
    }
#else
    UNUSED_PARAM(hasCamera);
#endif

#if PLATFORM(IOS_FAMILY)
#if HAVE(AUDIT_TOKEN)
    bool hasPresentingApplication = pageConnection && pageConnection->presentingApplicationAuditTokens().contains(pageIdentifier);
#else
    bool hasPresentingApplication = false;
#endif
    if (hasPresentingApplication)
        pageConnection->providePresentingApplicationPID(pageIdentifier);
    else {
#if ENABLE(EXTENSION_MEDIA_CAPABILITIES)
        bool usesMediaCapabilityGrants = pageConnection && pageConnection->sharedPreferencesForWebProcessValue().mediaCapabilityGrantsEnabled;
#else
        bool usesMediaCapabilityGrants = false;
#endif
        if (!usesMediaCapabilityGrants) {
            if (RefPtr connection = parentProcessConnection())
                protect(MediaSessionHelper::sharedHelper())->providePresentingApplicationPID(connection->remoteProcessID());
        }
    }
#endif

    return true;
}

void GPUProcess::stopCapturePreview(WebCore::PageIdentifier pageIdentifier, CompletionHandler<void()>&& completionHandler)
{
    if (m_capturePreviewPage && *m_capturePreviewPage != pageIdentifier)
        return completionHandler();

    m_capturePreviewPage = { };
    stopCapturePreviewManager();

    if (m_lastCaptureEnvironment) {
        auto [processIdentifier, capturePageIdentifier] = *m_lastCaptureEnvironment;
        if (RefPtr connection = m_webProcessConnections.get(processIdentifier))
            connection->reapplyCaptureEnvironment(capturePageIdentifier);
    }

    for (auto& extension : std::exchange(m_capturePreviewSandboxExtensions, { }))
        extension->revoke();

    completionHandler();
}

void GPUProcess::didApplyCaptureEnvironment(WebCore::ProcessIdentifier processIdentifier, WebCore::PageIdentifier pageIdentifier)
{
    m_lastCaptureEnvironment = { processIdentifier, pageIdentifier };
}

void GPUProcess::stopCapturePreviewManager()
{
    if (RefPtr capturePreviewManager = WTF::move(m_capturePreviewManager))
        capturePreviewManager->stop();
}
#endif // ENABLE(MEDIA_STREAM) && PLATFORM(COCOA)

void GPUProcess::updateCaptureAccess(bool allowAudioCapture, bool allowVideoCapture, bool allowDisplayCapture, bool willUseEchoCancellation, WebCore::ProcessIdentifier processID, CompletionHandler<void()>&& completionHandler)
{
    RELEASE_LOG(WebRTC, "GPUProcess::updateCaptureAccess: Entering (audio=%d, video=%d, display=%d, echoCancellation=%d)", allowAudioCapture, allowVideoCapture, allowDisplayCapture, willUseEchoCancellation);

#if ENABLE(MEDIA_STREAM) && PLATFORM(COCOA)
    ensureAVCaptureServerConnection();
#endif

    if (RefPtr connection = webProcessConnection(processID)) {
        connection->updateCaptureAccess(allowAudioCapture, allowVideoCapture, allowDisplayCapture, willUseEchoCancellation);
        return completionHandler();
    }

    auto& access = m_mediaCaptureAccessMap.add(processID, MediaCaptureAccess { allowAudioCapture, allowVideoCapture, allowDisplayCapture, willUseEchoCancellation }).iterator->value;
    access.allowAudioCapture |= allowAudioCapture;
    access.allowVideoCapture |= allowVideoCapture;
    access.allowDisplayCapture |= allowDisplayCapture;
    access.willUseEchoCancellation = willUseEchoCancellation;

    completionHandler();
}

void GPUProcess::updateCaptureOrigin(const WebCore::SecurityOriginData& originData, WebCore::ProcessIdentifier processID)
{
    if (RefPtr connection = webProcessConnection(processID))
        connection->updateCaptureOrigin(originData);
}

void GPUProcess::addMockMediaDevice(const WebCore::MockMediaDevice& device)
{
    WebCore::MockRealtimeMediaSourceCenter::addDevice(device);
}

void GPUProcess::clearMockMediaDevices()
{
    WebCore::MockRealtimeMediaSourceCenter::setDevices({ });
}

void GPUProcess::removeMockMediaDevice(const String& persistentId)
{
    WebCore::MockRealtimeMediaSourceCenter::removeDevice(persistentId);
}

void GPUProcess::setMockMediaDeviceIsEphemeral(const String& persistentId, bool isEphemeral)
{
    WebCore::MockRealtimeMediaSourceCenter::setDeviceIsEphemeral(persistentId, isEphemeral);
}

void GPUProcess::resetMockMediaDevices()
{
    WebCore::MockRealtimeMediaSourceCenter::resetDevices();
}

void GPUProcess::setMockCaptureDevicesInterrupted(bool isCameraInterrupted, bool isMicrophoneInterrupted)
{
    WebCore::MockRealtimeMediaSourceCenter::setMockCaptureDevicesInterrupted(isCameraInterrupted, isMicrophoneInterrupted);
}

void GPUProcess::triggerMockCaptureConfigurationChange(bool forCamera, bool forMicrophone, bool forDisplay)
{
    WebCore::MockRealtimeMediaSourceCenter::singleton().triggerMockCaptureConfigurationChange(forCamera, forMicrophone, forDisplay);
}

void GPUProcess::setShouldListenToVoiceActivity(bool shouldListen)
{
#if PLATFORM(COCOA)
    if (!shouldListen) {
        RealtimeMediaSourceCenter::singleton().audioCaptureFactory().disableMutedSpeechActivityEventListener();
        return;
    }

    RealtimeMediaSourceCenter::singleton().audioCaptureFactory().enableMutedSpeechActivityEventListener([] {
        protect(GPUProcess::singleton().parentProcessConnection())->send(Messages::GPUProcessProxy::VoiceActivityDetected { }, 0);
    });
#endif
}
#endif // ENABLE(MEDIA_STREAM)

#if HAVE(SCREEN_CAPTURE_KIT)
void GPUProcess::promptForGetDisplayMedia(WebCore::DisplayCapturePromptType type, CompletionHandler<void(std::optional<WebCore::CaptureDevice>)>&& completionHandler)
{
    WebCore::ScreenCaptureKitSharingSessionManager::singleton().promptForGetDisplayMedia(type, WTF::move(completionHandler));
}

void GPUProcess::selectWindowForCapture(uint32_t windowID, TabCaptureWindowIdentifier tabCaptureWindowIdentifier, TabCaptureWindowConsumerIdentifier consumerIdentifier, CompletionHandler<void(std::optional<WebCore::CaptureDevice>)>&& completionHandler)
{
    auto stateChangeHandler = [tabCaptureWindowIdentifier, consumerIdentifier](auto state) {
        using State = WebCore::ScreenCaptureKitSelection::State;
        switch (state) {
        case State::Unmuted:
        case State::Muted:
            protect(GPUProcess::singleton().parentProcessConnection())->send(Messages::GPUProcessProxy::TabCaptureMutedStateDidChange { tabCaptureWindowIdentifier, consumerIdentifier, state == State::Muted }, 0);
            return;
        case State::Ended:
            protect(GPUProcess::singleton().parentProcessConnection())->send(Messages::GPUProcessProxy::TabCaptureDidEnd { tabCaptureWindowIdentifier, consumerIdentifier }, 0);
            return;
        }
    };
    WebCore::ScreenCaptureKitSharingSessionManager::singleton().selectWindowForCapture(windowID, WTF::move(completionHandler), WTF::move(stateChangeHandler));
}

void GPUProcess::cancelGetDisplayMediaPrompt()
{
    WebCore::ScreenCaptureKitSharingSessionManager::singleton().cancelGetDisplayMediaPrompt();
}

#endif // HAVE(SCREEN_CAPTURE_KIT)

void GPUProcess::addSession(PAL::SessionID sessionID, GPUProcessSessionParameters&& parameters)
{
    ASSERT(!m_sessions.contains(sessionID));
    SandboxExtension::consumePermanently(parameters.mediaCacheDirectorySandboxExtensionHandle);
#if ENABLE(LEGACY_ENCRYPTED_MEDIA)
    SandboxExtension::consumePermanently(parameters.mediaKeysStorageDirectorySandboxExtensionHandle);
#endif

    m_sessions.add(sessionID, GPUSession {
        WTF::move(parameters.mediaCacheDirectory)
#if ENABLE(LEGACY_ENCRYPTED_MEDIA) || ENABLE(ENCRYPTED_MEDIA)
        , WTF::move(parameters.mediaKeysStorageDirectory)
#endif
#if ENABLE(WEBGPU)
        , parameters.webGPUPipelineCacheSalt
#endif
    });
}

void GPUProcess::removeSession(PAL::SessionID sessionID)
{
    if (!m_sessions.remove(sessionID))
        ASSERT_NOT_REACHED("Invalid SessionID");
#if ENABLE(WEBGPU) && HAVE(WEBGPU_IMPLEMENTATION)
    WebCore::purgeWebGPUPipelineCachesForSession(sessionID.toUInt64());
#endif
}

#if ENABLE(WEBGPU)
void GPUProcess::updateWebGPUPipelineCacheSalt(PAL::SessionID sessionID, uint64_t salt)
{
    if (auto it = m_sessions.find(sessionID); it != m_sessions.end())
        it->value.webGPUPipelineCacheSalt = salt;
#if HAVE(WEBGPU_IMPLEMENTATION)
    WebCore::purgeWebGPUPipelineCachesForSession(sessionID.toUInt64());
#endif
}

void GPUProcess::purgeWebGPUPipelineCaches(PAL::SessionID sessionID)
{
#if HAVE(WEBGPU_IMPLEMENTATION)
    WebCore::purgeWebGPUPipelineCachesForSession(sessionID.toUInt64());
#else
    UNUSED_PARAM(sessionID);
#endif
}

String GPUProcess::webGPUPipelineCacheSalt(PAL::SessionID sessionID, const WebCore::ClientOrigin& clientOrigin) const
{
    auto crypto = PAL::Crypto::CryptoDigest::create(PAL::Crypto::CryptoDigest::Algorithm::SHA_256);

    uint64_t sessionSalt = 0;
    if (auto it = m_sessions.find(sessionID); it != m_sessions.end())
        sessionSalt = it->value.webGPUPipelineCacheSalt;
    else
        sessionSalt = cryptographicallyRandomNumber<uint64_t>();
    crypto->addBytes(asByteSpan(std::span { &sessionSalt, 1 }));

    auto hashOrigin = [&](const WebCore::SecurityOriginData& origin, bool useRegistrableDomain) {
        static constexpr std::array<uint8_t, 1> nullTag { 'N' };
        static constexpr std::array<uint8_t, 1> opaqueTag { 'O' };
        static constexpr std::array<uint8_t, 1> tupleTag { 'T' };
        static constexpr std::array<uint8_t, 1> separator { 0 };

        if (origin.isNull()) {
            std::array<uint8_t, 16> randomNonce;
            cryptographicallyRandomValues(randomNonce);
            crypto->addBytes(nullTag);
            crypto->addBytes(randomNonce);
            return;
        }
        if (auto opaqueID = origin.opaqueOriginIdentifier()) {
            crypto->addBytes(opaqueTag);
            std::array<uint64_t, 2> values { opaqueID->processIdentifier().toUInt64(), opaqueID->object().toUInt64() };
            crypto->addBytes(asByteSpan(std::span { values }));
            return;
        }
        crypto->addBytes(tupleTag);
        auto protocol = makeUTF8CString(origin.protocol());
        crypto->addBytes(std::as_bytes(protocol.span()));
        crypto->addBytes(separator);
        if (useRegistrableDomain) {
            auto domain = makeUTF8CString(WebCore::RegistrableDomain(origin).string());
            crypto->addBytes(std::as_bytes(domain.span()));
            crypto->addBytes(separator);
        } else {
            auto host = makeUTF8CString(origin.host());
            crypto->addBytes(std::as_bytes(host.span()));
            crypto->addBytes(separator);
            uint8_t hasPort = origin.port().has_value() ? 1 : 0;
            uint16_t port = origin.port().value_or(0);
            crypto->addBytes(std::span { &hasPort, 1 });
            crypto->addBytes(asByteSpan(std::span { &port, 1 }));
        }
    };

    hashOrigin(clientOrigin.topOrigin, true);
    hashOrigin(clientOrigin.clientOrigin, false);

    auto digest = crypto->computeHash();
    return String { WTF::toHexString(digest.span().first(8)) };
}
#endif

const String& GPUProcess::mediaCacheDirectory(PAL::SessionID sessionID) const
{
    auto findResult = m_sessions.find(sessionID);
    if (findResult == m_sessions.end()) {
        ASSERT_NOT_REACHED("Invalid SessionID");
        return nullString();
    }
    return findResult->value.mediaCacheDirectory;
}

#if ENABLE(LEGACY_ENCRYPTED_MEDIA) || ENABLE(ENCRYPTED_MEDIA)
const String& GPUProcess::mediaKeysStorageDirectory(PAL::SessionID sessionID) const
{
    auto findResult = m_sessions.find(sessionID);
    if (findResult == m_sessions.end()) {
        ASSERT_NOT_REACHED("Invalid SessionID");
        return nullString();
    }
    return findResult->value.mediaKeysStorageDirectory;
}
#endif

WebCore::NowPlayingManager& GPUProcess::nowPlayingManager()
{
    if (!m_nowPlayingManager)
        lazyInitialize(m_nowPlayingManager, makeUnique<WebCore::NowPlayingManager>());
    return *m_nowPlayingManager;
}

#if ENABLE(GPU_PROCESS) && USE(AUDIO_SESSION)
RemoteAudioSessionProxyManager& GPUProcess::audioSessionManager() LIFETIME_BOUND
{
    if (!m_audioSessionManager)
        m_audioSessionManager = RemoteAudioSessionProxyManager::create(*this);
    return *m_audioSessionManager;
}
#endif

#if ENABLE(MEDIA_STREAM) && PLATFORM(COCOA)
WorkQueue& GPUProcess::videoMediaStreamTrackRendererQueue() LIFETIME_BOUND
{
    if (!m_videoMediaStreamTrackRendererQueue)
        lazyInitialize(m_videoMediaStreamTrackRendererQueue, WorkQueue::create("RemoteVideoMediaStreamTrackRenderer"_s, WorkQueue::QOS::UserInitiated));
    return *m_videoMediaStreamTrackRendererQueue;
}
#endif

#if USE(LIBWEBRTC) && PLATFORM(COCOA)
WorkQueue& GPUProcess::libWebRTCCodecsQueue() LIFETIME_BOUND
{
    if (!m_libWebRTCCodecsQueue)
        lazyInitialize(m_libWebRTCCodecsQueue, WorkQueue::create("LibWebRTCCodecsQueue"_s, WorkQueue::QOS::UserInitiated));
    return *m_libWebRTCCodecsQueue;
}
#endif

void GPUProcess::webProcessConnectionCountForTesting(CompletionHandler<void(uint64_t)>&& completionHandler)
{
    completionHandler(GPUConnectionToWebProcess::objectCountForTesting());
}

void GPUProcess::runDisplayListDataTestsForTesting(Vector<Ref<WebCore::SharedBuffer>>&& webFonts, CompletionHandler<void(std::optional<Vector<String>>&&)>&& completionHandler)
{
    completionHandler(testDisplayListData(webFonts));
}

#if PLATFORM(COCOA)
void GPUProcess::printProcessDrawingCountsForTesting(CompletionHandler<void(uint64_t, uint64_t)>&& completionHandler)
{
    completionHandler(RemoteSnapshotPDFDrawingTask::drawnInPrintProcessCountForTesting(), RemoteSnapshotPDFDrawingTask::drawnAfterPrintProcessFailedCountForTesting());
}
#endif

void GPUProcess::terminateWebProcess(WebCore::ProcessIdentifier identifier, IPC::MessageName invalidMessageName)
{
    protect(parentProcessConnection())->send(Messages::GPUProcessProxy::TerminateWebProcess(identifier, invalidMessageName), 0);
}

#if ENABLE(MODEL_PROCESS)
void GPUProcess::terminateModelProcess(IPC::MessageName invalidMessageName)
{
    protect(parentProcessConnection())->send(Messages::GPUProcessProxy::TerminateModelProcess(invalidMessageName), 0);
}
#endif

#if PLATFORM(COCOA) && ENABLE(MEDIA_STREAM)
void GPUProcess::processIsStartingToCaptureAudio(GPUConnectionToWebProcess& process)
{
    for (Ref connection : borrow(m_webProcessConnections).values())
        connection->processIsStartingToCaptureAudio(process);
}
#endif

#if ENABLE(WEBXR)
std::optional<WebCore::ProcessIdentity> GPUProcess::immersiveModeProcessIdentity() const
{
    return m_processIdentity;
}

void GPUProcess::webXRPromptAccepted(std::optional<WebCore::ProcessIdentity> processIdentity, CompletionHandler<void(bool)>&& completionHandler)
{
    m_processIdentity = processIdentity;
    completionHandler(true);
}
#endif

#if HAVE(AUDIT_TOKEN)
void GPUProcess::setPresentingApplicationAuditToken(WebCore::ProcessIdentifier processIdentifier, WebCore::PageIdentifier pageIdentifier, std::optional<WebKit::CoreIPCAuditToken>&& auditToken)
{
    if (RefPtr connection = m_webProcessConnections.get(processIdentifier))
        connection->setPresentingApplicationAuditToken(pageIdentifier, WTF::move(auditToken));
}
#endif

} // namespace WebKit

#endif // ENABLE(GPU_PROCESS)
