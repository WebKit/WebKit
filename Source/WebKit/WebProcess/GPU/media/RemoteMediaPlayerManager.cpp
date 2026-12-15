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
#include "RemoteMediaPlayerManager.h"

#if ENABLE(GPU_PROCESS) && ENABLE(VIDEO)

#include "Logging.h"
#include "MediaPlayerPrivateRemote.h"
#include "RemoteMediaPlayerConfiguration.h"
#include "RemoteMediaPlayerManagerProxyMessages.h"
#include "RemoteMediaPlayerProxyConfiguration.h"
#include "SampleBufferDisplayLayer.h"
#include "WebProcess.h"
#include "WebProcessCreationParameters.h"
#include <WebCore/MIMETypeUtilities.h>
#include <WebCore/MediaPlayer.h>
#include <wtf/HashFunctions.h>
#include <wtf/HashMap.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>

#if PLATFORM(COCOA)
#include <WebCore/MediaPlayerPrivateMediaStreamAVFObjC.h>
#endif

namespace WebKit {

using namespace WebCore;

class MediaPlayerRemoteFactory final : public MediaPlayerFactory {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(MediaPlayerRemoteFactory);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(MediaPlayerRemoteFactory);
public:
    MediaPlayerRemoteFactory(MediaPlayerEnums::MediaEngineIdentifier remoteEngineIdentifier, PlatformMediaDecodingType platformType, RemoteMediaPlayerManager& manager)
        : m_remoteEngineIdentifier(remoteEngineIdentifier)
        , m_platformType(platformType)
        , m_manager(manager)
    {
    }

    MediaPlayerEnums::MediaEngineIdentifier identifier() const final { return m_remoteEngineIdentifier; };

    Ref<MediaPlayerPrivateInterface> createMediaEnginePlayer(MediaPlayer& player) const final
    {
        return manager()->createRemoteMediaPlayer(player, m_remoteEngineIdentifier);
    }

    void getSupportedTypes(HashSet<String>& types) const final
    {
        return manager()->getSupportedTypes(m_remoteEngineIdentifier, types);
    }

    MediaPlayer::SupportsType supportsTypeAndCodecs(const MediaEngineSupportParameters& parameters) const final
    {
        if (parameters.platformType != m_platformType)
            return MediaPlayer::SupportsType::IsNotSupported;
        return manager()->supportsTypeAndCodecs(m_remoteEngineIdentifier, parameters);
    }

    HashSet<SecurityOriginData> originsInMediaCache(const String& path) const final
    {
        ASSERT_NOT_REACHED_WITH_MESSAGE("RemoteMediaPlayerManager does not support cache management");
        return { };
    }

    void clearMediaCache(const String& path, WallTime modifiedSince) const final
    {
        ASSERT_NOT_REACHED_WITH_MESSAGE("RemoteMediaPlayerManager does not support cache management");
    }

    void clearMediaCacheForOrigins(const String& path, const HashSet<SecurityOriginData>& origins) const final
    {
        ASSERT_NOT_REACHED_WITH_MESSAGE("RemoteMediaPlayerManager does not support cache management");
    }

    bool supportsKeySystem(const String& keySystem, const String& mimeType) const final
    {
        return manager()->supportsKeySystem(m_remoteEngineIdentifier, keySystem, mimeType);
    }

private:
    Ref<RemoteMediaPlayerManager> manager() const { return m_manager.get(); }

    MediaPlayerEnums::MediaEngineIdentifier m_remoteEngineIdentifier;
    const PlatformMediaDecodingType m_platformType;
    ThreadSafeWeakRef<RemoteMediaPlayerManager> m_manager;
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(RemoteMediaPlayerManager);

Ref<RemoteMediaPlayerManager> RemoteMediaPlayerManager::create()
{
    return adoptRef(*new RemoteMediaPlayerManager);
}

RemoteMediaPlayerManager::RemoteMediaPlayerManager() = default;

RemoteMediaPlayerManager::~RemoteMediaPlayerManager() = default;

void RemoteMediaPlayerManager::initialize(const WebProcessCreationParameters& parameters)
{
#if PLATFORM(COCOA)
    if (parameters.mediaMIMETypes.isEmpty())
        return;

    m_supportedTypes.ensure(MediaPlayerEnums::MediaEngineIdentifier::AVFoundation, [&] {
        HashSet<String> supportedTypes;
        supportedTypes.addAll(parameters.mediaMIMETypes);
        return supportedTypes;
    });
#else
    UNUSED_PARAM(parameters);
#endif
}

Ref<MediaPlayerPrivateInterface> RemoteMediaPlayerManager::createRemoteMediaPlayer(MediaPlayer& player, MediaPlayerEnums::MediaEngineIdentifier remoteEngineIdentifier)
{
    RemoteMediaPlayerProxyConfiguration proxyConfiguration;
    proxyConfiguration.referrer = player.referrer();
    proxyConfiguration.userAgent = player.userAgent();
    proxyConfiguration.sourceApplicationIdentifier = player.sourceApplicationIdentifier();
#if PLATFORM(IOS_FAMILY)
    proxyConfiguration.networkInterfaceName = player.mediaPlayerNetworkInterfaceName();
#endif
    proxyConfiguration.audioOutputDeviceId = player.audioOutputDeviceId();
    proxyConfiguration.mediaContentTypesRequiringHardwareSupport = player.mediaContentTypesRequiringHardwareSupport();
    proxyConfiguration.renderingCanBeAccelerated = player.renderingCanBeAccelerated();
    proxyConfiguration.preferredAudioCharacteristics = player.preferredAudioCharacteristics();
#if !RELEASE_LOG_DISABLED
    proxyConfiguration.logIdentifier = reinterpret_cast<uint64_t>(player.mediaPlayerLogIdentifier());
#endif
    proxyConfiguration.shouldUsePersistentCache = player.shouldUsePersistentCache();
    proxyConfiguration.isVideo = player.isVideoPlayer();

#if PLATFORM(COCOA)
    proxyConfiguration.outOfBandTrackData = player.outOfBandTrackSources().map([](auto& track) {
        return track->data();
    });
#endif

    auto documentSecurityOrigin = player.documentSecurityOrigin();
    proxyConfiguration.documentSecurityOrigin = documentSecurityOrigin;

    proxyConfiguration.presentationSize = player.presentationSize();
    proxyConfiguration.videoLayerSize = player.videoLayerSize();

    proxyConfiguration.allowedMediaContainerTypes = player.allowedMediaContainerTypes();
    proxyConfiguration.allowedMediaCodecTypes = player.allowedMediaCodecTypes();
    proxyConfiguration.allowedMediaVideoCodecIDs = player.allowedMediaVideoCodecIDs();
    proxyConfiguration.allowedMediaAudioCodecIDs = player.allowedMediaAudioCodecIDs();
    proxyConfiguration.allowedMediaCaptionFormatTypes = player.allowedMediaCaptionFormatTypes();
    proxyConfiguration.playerContentBoxRect = player.playerContentBoxRect();

#if PLATFORM(IOS_FAMILY)
    proxyConfiguration.canShowWhileLocked = player.canShowWhileLocked();
#endif
#if HAVE(SPATIAL_AUDIO_EXPERIENCE)
    proxyConfiguration.prefersSpatialAudioExperience = player.prefersSpatialAudioExperience();
#endif

    auto identifier = MediaPlayerIdentifier::generate();
    auto clientIdentifier = player.clientIdentifier();
    ensureConnection()->send(Messages::RemoteMediaPlayerManagerProxy::CreateMediaPlayer(identifier, clientIdentifier, remoteEngineIdentifier, proxyConfiguration), 0);

    auto remotePlayer = MediaPlayerPrivateRemote::create(player, remoteEngineIdentifier, identifier, *this);
    m_players.add(identifier, remotePlayer.get());

    return remotePlayer;
}

void RemoteMediaPlayerManager::deleteRemoteMediaPlayer(MediaPlayerIdentifier identifier)
{
    m_players.remove(identifier);
    ensureConnection()->send(Messages::RemoteMediaPlayerManagerProxy::DeleteMediaPlayer(identifier), 0);
}

std::optional<MediaPlayerIdentifier> RemoteMediaPlayerManager::findRemotePlayerId(const MediaPlayerPrivateInterface* player)
{
    for (auto pair : m_players) {
        if (pair.value.get() == player)
            return pair.key;
    }

    return std::nullopt;
}

void RemoteMediaPlayerManager::getSupportedTypes(MediaPlayerEnums::MediaEngineIdentifier remoteEngineIdentifier, HashSet<String>& result)
{
    ASSERT(isMainRunLoop());
    if (!m_supportedTypes.contains(remoteEngineIdentifier)) {
        auto sendResult = ensureConnection()->sendSync(Messages::RemoteMediaPlayerManagerProxy::GetSupportedTypes(remoteEngineIdentifier), 0);
        if (sendResult.succeeded()) {
            auto& [types] = sendResult.reply();
            HashSet<String> supportedTypes;
            supportedTypes.addAll(types);
            m_supportedTypes.set(remoteEngineIdentifier, WTF::move(supportedTypes));
        } else
            RELEASE_LOG_ERROR(Media, "RemoteMediaPlayerManager::getSupportedTypes: Sync IPC to the GPUProcess failed with error %" PUBLIC_LOG_STRING, IPC::errorAsString(sendResult.error()));
    }
    result = m_supportedTypes.get(remoteEngineIdentifier);
}

MediaPlayer::SupportsType RemoteMediaPlayerManager::supportsTypeAndCodecs(MediaPlayerEnums::MediaEngineIdentifier remoteEngineIdentifier, const MediaEngineSupportParameters& parameters)
{
    if (!parameters.type) {
        if (parameters.allowedMediaContainerTypes)
            return MediaPlayer::SupportsType::IsNotSupported;
    } else if (!mimeTypeMeetsContainerAndCodecTypeRequirements(*parameters.type, parameters.allowedMediaContainerTypes, parameters.allowedMediaCodecTypes))
        return MediaPlayer::SupportsType::IsNotSupported;

    if (!parameters.type)
        return MediaPlayer::SupportsType::MayBeSupported;

#if ENABLE(WIRELESS_PLAYBACK_TARGET)
    MediaPlaybackTargetType targetType = parameters.playbackTargetType;
#else
    MediaPlaybackTargetType targetType = MediaPlaybackTargetType::None;
#endif

    SupportedTypesAndCodecsKey searchKey { remoteEngineIdentifier, parameters.type->serialize(), parameters.platformType, parameters.requiresRemotePlayback, targetType };
    if (auto supportsType = m_supportsTypeAndCodecs.getOptional(searchKey))
        return *supportsType;

    auto sendResult = ensureConnection()->sendSync(Messages::RemoteMediaPlayerManagerProxy::SupportsTypeAndCodecs(remoteEngineIdentifier, parameters), 0);
    auto [result] = sendResult.takeReplyOr(MediaPlayer::SupportsType::IsNotSupported);
    if (sendResult.succeeded())
        m_supportsTypeAndCodecs.add(searchKey, result);

    return result;
}

bool RemoteMediaPlayerManager::supportsKeySystem(MediaPlayerEnums::MediaEngineIdentifier, const String& keySystem, const String& mimeType)
{
    return false;
}

void RemoteMediaPlayerManager::didReceivePlayerMessage(IPC::Connection& connection, IPC::Decoder& decoder)
{
    if (ObjectIdentifier<MediaPlayerIdentifierType>::isValidIdentifier(decoder.destinationID())) {
        if (RefPtr player = m_players.get(ObjectIdentifier<MediaPlayerIdentifierType>(decoder.destinationID())).get())
            player->didReceiveMessage(connection, decoder);
    }
}

void RemoteMediaPlayerManager::setUseGPUProcess(bool useGPUProcess)
{
    auto registerEngine = [weakThis = ThreadSafeWeakPtr { *this }](MediaEngineRegistrar registrar, MediaPlayerEnums::MediaEngineIdentifier remoteEngineIdentifier, PlatformMediaDecodingType platformType) {
        registrar(makeUnique<MediaPlayerRemoteFactory>(remoteEngineIdentifier, platformType, *weakThis.get()));
    };

    RemoteMediaPlayerSupport::setRegisterRemotePlayerCallback(useGPUProcess ? WTF::move(registerEngine) : RemoteMediaPlayerSupport::RegisterRemotePlayerCallback());

#if PLATFORM(COCOA) && ENABLE(MEDIA_STREAM)
    if (useGPUProcess) {
        WebCore::SampleBufferDisplayLayer::setCreator([](auto& client) -> RefPtr<WebCore::SampleBufferDisplayLayer> {
            return WebKit::SampleBufferDisplayLayer::create(protect(WebProcess::singleton().ensureGPUProcessConnection()), client);
        });
        WebCore::MediaPlayerPrivateMediaStreamAVFObjC::setNativeImageCreator([](auto& videoFrame) {
            return protect(protect(WebProcess::singleton().ensureGPUProcessConnection())->videoFrameObjectHeapProxy())->getNativeImage(videoFrame);
        });
    }
#endif
}

Ref<GPUProcessConnection> RemoteMediaPlayerManager::gpuProcessConnection()
{
    assertIsMainRunLoop();
    if (RefPtr gpuProcessConnection = m_gpuProcessConnection)
        return gpuProcessConnection.releaseNonNull();
    Ref gpuProcessConnection = WebProcess::singleton().ensureGPUProcessConnection();
    m_gpuProcessConnection = gpuProcessConnection.get();
    gpuProcessConnection->addClient(*this);
    return gpuProcessConnection;
}

Ref<IPC::Connection> RemoteMediaPlayerManager::ensureConnection()
{
    return gpuProcessConnection()->connection();
}

void RemoteMediaPlayerManager::gpuProcessConnectionDidClose(GPUProcessConnection& connection)
{
    ASSERT(m_gpuProcessConnection.get() == &connection);

    m_gpuProcessConnection = nullptr;
#if PLATFORM(COCOA)
    m_supportedTypes.removeIf([](auto& entry) {
        return entry.key != MediaPlayerEnums::MediaEngineIdentifier::AVFoundation;
    });
#else
    m_supportedTypes.clear();
#endif
    m_supportsTypeAndCodecs.clear();

    for (auto& player : copyToVector(m_players.values())) {
        if (RefPtr protectedPlayer = player.get()) {
            protectedPlayer->gpuProcessConnectionDidClose();
            protectedPlayer->player()->reloadAndResumePlaybackIfNeeded();
        }
        ASSERT_WITH_MESSAGE(!player.get(), "reloadAndResumePlaybackIfNeeded should destroy this player and construct a new one");
    }
}

} // namespace WebKit

#endif // ENABLE(GPU_PROCESS) && ENABLE(VIDEO)
