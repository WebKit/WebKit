/*
 * Copyright (C) 2020-2025 Apple Inc. All rights reserved.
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
#include "WebMediaStrategy.h"

#include "GPUConnectionToWebProcess.h"
#include "GPUProcessConnection.h"
#include "RemoteAudioDestinationProxy.h"
#include "RemoteCDMFactory.h"
#include "RemoteVideoFrameObjectHeapProxy.h"
#include "WebProcess.h"
#include <WebCore/AudioDestination.h>
#include <WebCore/AudioIOCallback.h>
#include <WebCore/CDMFactory.h>
#include <WebCore/MediaPlayer.h>
#include <WebCore/MediaSamplesBlock.h>
#include <WebCore/NowPlayingManager.h>
#include <WebCore/SharedAudioDestination.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/threads/BinarySemaphore.h>
#if PLATFORM(COCOA)
#include <WebCore/MediaSessionManagerCocoa.h>
#endif

#if ENABLE(MEDIA_SOURCE)
#include <WebCore/DeprecatedGlobalSettings.h>
#endif
#if ENABLE(VIDEO) && ENABLE(GPU_PROCESS)
#include "AudioVideoRendererRemote.h"
#endif

namespace WebKit {
using namespace WebCore;

WTF_MAKE_TZONE_ALLOCATED_IMPL(WebMediaStrategy);

WebMediaStrategy::~WebMediaStrategy() = default;

#if ENABLE(WEB_AUDIO)
Ref<WebCore::AudioDestination> WebMediaStrategy::createAudioDestination(const WebCore::AudioDestinationCreationOptions& options)
{
    ASSERT(isMainRunLoop());
#if ENABLE(GPU_PROCESS)
    if (m_useGPUProcess)
        return WebCore::SharedAudioDestination::create(options, [] (auto& options) {
            return RemoteAudioDestinationProxy::create(options);
        });
#endif
    return WebCore::AudioDestination::create(options);
}
#endif

#if ENABLE(VIDEO) && ENABLE(GPU_PROCESS)
RefPtr<AudioVideoRenderer> WebMediaStrategy::createAudioVideoRenderer(LoggerHelper* loggerHelper, WebCore::HTMLMediaElementIdentifier mediaElementIdentifier, WebCore::MediaPlayerIdentifier playerIdentifier) const
{
    return AudioVideoRendererRemote::create(loggerHelper, mediaElementIdentifier, playerIdentifier, protect(WebProcess::singleton().ensureGPUProcessConnection()));
}

static WorkQueue& webMediaStrategyQueueSingleton()
{
    static const NeverDestroyed<Ref<WorkQueue>> workQueue = WorkQueue::create("WebMediaStrategy"_s);
    return workQueue.get();
}

void WebMediaStrategy::ensureCodecsSupportChecksInitialized()
{
    callOnMainRunLoopAndWait([] {
        protect(WebProcess::singleton().ensureGPUProcessConnection())->waitForDidInitialize();
    });
}

bool WebMediaStrategy::canDecodeExtendedType(PlatformMediaDecodingType platformType, const MIMEType& mimeType)
{
    Ref connection = [&] {
        RefPtr connection = WebProcess::singleton().existingGPUProcessConnectionOffMainThread();
        if (connection)
            return connection.releaseNonNull();
        callOnMainRunLoopAndWait([&] {
            assertIsMainRunLoop();
            connection = &WebProcess::singleton().ensureGPUProcessConnection();
        });
        return connection.releaseNonNull();
    }();
    std::atomic<bool> isSupported = false;
    BinarySemaphore semaphore;
    webMediaStrategyQueueSingleton().dispatch([&, connection = WTF::move(connection)] {
        connection->connection().sendWithAsyncReplyOnDispatcher(Messages::GPUConnectionToWebProcess::CanDecodeExtendedType(platformType, mimeType), webMediaStrategyQueueSingleton(), [&semaphore, &isSupported](bool supported) {
            isSupported = supported;
            semaphore.signal();
        });
    });
    semaphore.wait();
    return isSupported;
}
#endif

std::unique_ptr<WebCore::NowPlayingManager> WebMediaStrategy::createNowPlayingManager() const
{
    ASSERT(isMainRunLoop());
#if ENABLE(GPU_PROCESS)
    if (m_useGPUProcess) {
        class NowPlayingInfoForGPUManager : public WebCore::NowPlayingManager {
            void clearNowPlayingInfoPrivate(std::optional<WebCore::PageIdentifier> pageIdentifier) final
            {
                assertIsMainRunLoop();
                if (RefPtr connection = WebProcess::singleton().existingGPUProcessConnection())
                    connection->connection().send(Messages::GPUConnectionToWebProcess::ClearNowPlayingInfoForPage { pageIdentifier }, 0);
            }

            void setNowPlayingInfoPrivate(const WebCore::NowPlayingInfo& nowPlayingInfo, bool, std::optional<WebCore::PageIdentifier> pageIdentifier) final
            {
                Ref connection = WebProcess::singleton().ensureGPUProcessConnection().connection();
                connection->send(Messages::GPUConnectionToWebProcess::SetNowPlayingInfoForPage { nowPlayingInfo, pageIdentifier }, 0);
            }

            void updateNowPlayingCandidateStatePrivate(const WebCore::NowPlayingCandidateState& candidateState) final
            {
                Ref connection = WebProcess::singleton().ensureGPUProcessConnection().connection();
                connection->send(Messages::GPUConnectionToWebProcess::SetNowPlayingCandidateState { candidateState }, 0);
            }
        };
        return makeUnique<NowPlayingInfoForGPUManager>();
    }
#endif
    return WebCore::MediaStrategy::createNowPlayingManager();
}

#if ENABLE(VIDEO)
void WebMediaStrategy::hostedVideoLayerBoundsInGPUProcessForTesting(WebCore::HTMLMediaElementIdentifier identifier, CompletionHandler<void(std::optional<WebCore::FloatRect>)>&& completion)
{
#if ENABLE(GPU_PROCESS) && PLATFORM(COCOA)
    assertIsMainRunLoop();
    if (m_useGPUProcess) {
        if (RefPtr gpuProcessConnection = WebProcess::singleton().existingGPUProcessConnection()) {
            gpuProcessConnection->connection().sendWithAsyncReply(Messages::GPUConnectionToWebProcess::HostedVideoLayerBoundsForTesting(identifier), WTF::move(completion), 0);
            return;
        }
    }
#else
    UNUSED_PARAM(identifier);
#endif
    completion(std::nullopt);
}

void WebMediaStrategy::decodeWithVideoToolboxPluginInGPUProcessForTesting(WebCore::MediaSamplesBlock&& block, CompletionHandler<void(Vector<uint32_t>&&)>&& completion)
{
#if ENABLE(GPU_PROCESS) && PLATFORM(MAC)
    assertIsMainRunLoop();
    if (m_useGPUProcess) {
        if (RefPtr gpuProcessConnection = WebProcess::singleton().existingGPUProcessConnection()) {
            gpuProcessConnection->connection().sendWithAsyncReply(Messages::GPUConnectionToWebProcess::DecodeWithVideoToolboxPluginForTesting(WTF::move(block)), [completion = WTF::move(completion)](bool decoded, uint32_t topLeft, uint32_t topRight, uint32_t bottomLeft, uint32_t bottomRight) mutable {
                if (!decoded) {
                    completion({ });
                    return;
                }
                completion({ topLeft, topRight, bottomLeft, bottomRight });
            }, 0);
            return;
        }
    }
#else
    UNUSED_PARAM(block);
#endif
    completion({ });
}
#endif

void WebMediaStrategy::isActiveNowPlayingSessionInGPUProcessForTesting(WebCore::MediaSessionIdentifier identifier, CompletionHandler<void(bool)>&& completion)
{
#if ENABLE(GPU_PROCESS)
    assertIsMainRunLoop();
    if (m_useGPUProcess) {
        RefPtr gpuProcessConnection = WebProcess::singleton().existingGPUProcessConnection();
        if (!gpuProcessConnection) {
            completion(false);
            return;
        }
        gpuProcessConnection->connection().sendWithAsyncReply(Messages::GPUConnectionToWebProcess::IsActiveNowPlayingSessionForTesting(identifier), WTF::move(completion), 0);
        return;
    }
#endif

    completion(false);
}

void WebMediaStrategy::isRemoteCommandTargetSessionInGPUProcessForTesting(WebCore::MediaSessionIdentifier identifier, CompletionHandler<void(bool)>&& completion)
{
#if ENABLE(GPU_PROCESS)
    assertIsMainRunLoop();
    if (m_useGPUProcess) {
        RefPtr gpuProcessConnection = WebProcess::singleton().existingGPUProcessConnection();
        if (!gpuProcessConnection) {
            completion(false);
            return;
        }
        gpuProcessConnection->connection().sendWithAsyncReply(Messages::GPUConnectionToWebProcess::IsRemoteCommandTargetSessionForTesting(identifier), WTF::move(completion), 0);
        return;
    }
#endif

    completion(false);
}

bool WebMediaStrategy::postNowPlayingRemoteControlCommandToGPUProcessForTesting(WebCore::PlatformMediaSession::RemoteControlCommandType type, const WebCore::PlatformMediaSession::RemoteCommandArgument& argument)
{
#if ENABLE(GPU_PROCESS)
    assertIsMainRunLoop();
    if (m_useGPUProcess) {
        if (RefPtr gpuProcessConnection = WebProcess::singleton().existingGPUProcessConnection()) {
            gpuProcessConnection->connection().send(Messages::GPUConnectionToWebProcess::PostNowPlayingRemoteControlCommandForTesting(type, argument), 0);
            return true;
        }
    }
#else
    UNUSED_PARAM(type);
    UNUSED_PARAM(argument);
#endif

    return false;
}

bool WebMediaStrategy::hasThreadSafeMediaSourceSupport() const
{
#if USE(AVFOUNDATION)
    return true;
#else
    return false;
#endif
}

#if ENABLE(MEDIA_SOURCE)
void WebMediaStrategy::enableMockMediaSource()
{
    ASSERT(isMainRunLoop());
#if USE(AVFOUNDATION)
    WebCore::DeprecatedGlobalSettings::setAVFoundationEnabled(false);
#endif
#if USE(GSTREAMER)
    WebCore::DeprecatedGlobalSettings::setGStreamerEnabled(false);
#endif
    m_mockMediaSourceEnabled = true;

    WebCore::MediaStrategy::addMockMediaSourceEngine();
}
#endif

#if PLATFORM(COCOA) && ENABLE(VIDEO)
void WebMediaStrategy::nativeImageFromVideoFrame(const WebCore::VideoFrame& frame, CompletionHandler<void(std::optional<RefPtr<WebCore::NativeImage>>&&)>&& completionHandler)
{
    // FIXME: Move out of sync IPC.
    completionHandler(protect(protect(WebProcess::singleton().ensureGPUProcessConnection())->videoFrameObjectHeapProxy())->getNativeImage(frame));
}
#endif

} // namespace WebKit
