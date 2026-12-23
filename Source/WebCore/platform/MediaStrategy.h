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

#pragma once

#include <wtf/Platform.h>
#if PLATFORM(COCOA) && ENABLE(MEDIA_RECORDER)
#include <WebCore/MediaRecorderPrivateWriter.h>
#endif
#include <WebCore/FloatRect.h>
#include <WebCore/HTMLMediaElementIdentifier.h>
#include <WebCore/MediaPlayerEnums.h>
#include <WebCore/MediaPlayerIdentifier.h>
#include <WebCore/NativeImage.h>
#include <WebCore/NowPlayingManager.h>
#include <WebCore/PlatformMediaDecodingType.h>
#include <wtf/BitSet.h>
#include <wtf/CheckedRef.h>
#include <wtf/CompletionHandler.h>
#include <wtf/Forward.h>

namespace WebCore {

class AudioDestination;
class AudioIOCallback;
class AudioVideoRenderer;
class CDMFactory;
class MIMEType;
class MediaSamplesBlock;
class NowPlayingManager;
class VideoFrame;

struct AudioDestinationCreationOptions;

class WEBCORE_EXPORT MediaStrategy : public CanMakeThreadSafeCheckedPtr<MediaStrategy> {
    WTF_MAKE_TZONE_ALLOCATED(MediaStrategy);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(MediaStrategy);
public:
#if ENABLE(WEB_AUDIO)
    virtual Ref<AudioDestination> createAudioDestination(const AudioDestinationCreationOptions&) = 0;
#endif
#if ENABLE(VIDEO)
    virtual RefPtr<AudioVideoRenderer> createAudioVideoRenderer(WTF::LoggerHelper*, HTMLMediaElementIdentifier, MediaPlayerIdentifier) const;
#endif
    virtual std::unique_ptr<NowPlayingManager> createNowPlayingManager() const;

    virtual void isActiveNowPlayingSessionInGPUProcessForTesting(MediaSessionIdentifier, CompletionHandler<void(bool)>&&);
    virtual void isRemoteCommandTargetSessionInGPUProcessForTesting(MediaSessionIdentifier, CompletionHandler<void(bool)>&&);
    virtual bool postNowPlayingRemoteControlCommandToGPUProcessForTesting(PlatformMediaSession::RemoteControlCommandType, const PlatformMediaSession::RemoteCommandArgument&);
#if ENABLE(VIDEO)
    virtual void hostedVideoLayerBoundsInGPUProcessForTesting(HTMLMediaElementIdentifier, CompletionHandler<void(std::optional<FloatRect>)>&&);
    // Completes with the 0xAARRGGBB colour at the centre of each quadrant of the decoded frame, or nothing if it didn't decode.
    virtual void decodeWithVideoToolboxPluginInGPUProcessForTesting(MediaSamplesBlock&&, CompletionHandler<void(Vector<uint32_t>&&)>&&);
#endif
    void resetMediaEngines();
    virtual bool hasThreadSafeMediaSourceSupport() const;
#if ENABLE(MEDIA_SOURCE)
    virtual void enableMockMediaSource();
    NODELETE bool mockMediaSourceEnabled() const;
    static void addMockMediaSourceEngine();
#endif

#if ENABLE(VIDEO)
    virtual void nativeImageFromVideoFrame(const VideoFrame&, CompletionHandler<void(std::optional<RefPtr<NativeImage>>&&)>&&);
    virtual bool canDecodeExtendedType(PlatformMediaDecodingType, const MIMEType&) { return false; }
    virtual void ensureCodecsSupportChecksInitialized() { }
#endif

    virtual bool enableWebMMediaPlayer() const { return true; }
    virtual bool isWebMediaStrategy() const { return false; }

#if ENABLE(WIRELESS_PLAYBACK_MEDIA_PLAYER)
    void setWirelessPlaybackMediaPlayerEnabled(bool);
    bool wirelessPlaybackMediaPlayerEnabled() const;
#endif

protected:
    NODELETE MediaStrategy();
    virtual ~MediaStrategy();
    bool m_mockMediaSourceEnabled { false };

private:
#if ENABLE(WIRELESS_PLAYBACK_MEDIA_PLAYER)
    bool m_wirelessPlaybackMediaPlayerEnabled { false };
#endif
};

#if ENABLE(VIDEO)
inline void MediaStrategy::nativeImageFromVideoFrame(const VideoFrame&, CompletionHandler<void(std::optional<RefPtr<NativeImage>>&&)>&& completionHandler)
{
    completionHandler(std::nullopt);
}
#endif

inline bool MediaStrategy::postNowPlayingRemoteControlCommandToGPUProcessForTesting(PlatformMediaSession::RemoteControlCommandType, const PlatformMediaSession::RemoteCommandArgument&)
{
    return false;
}


} // namespace WebCore
