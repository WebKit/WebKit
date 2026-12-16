/*
 * Copyright (C) 2016-2025 Apple Inc. All rights reserved.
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

#if PLATFORM(IOS_FAMILY) || (PLATFORM(MAC) && ENABLE(VIDEO_PRESENTATION_MODE))

#include "MessageReceiver.h"
#include "PlaybackSessionContextIdentifier.h"
#include <WebCore/CallToActionLabel.h>
#include <WebCore/ImmersiveVideoMetadata.h>
#include <WebCore/MediaSelectionOption.h>
#include <WebCore/PlatformPlaybackSessionInterface.h>
#include <WebCore/PlaybackSessionModel.h>
#include <WebCore/TimeRanges.h>
#include <WebCore/VideoReceiverEndpoint.h>
#include <wtf/CheckedPtr.h>
#include <wtf/HashCountedSet.h>
#include <wtf/HashMap.h>
#include <wtf/HashSet.h>
#include <wtf/RefCounted.h>
#include <wtf/RefPtr.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakHashSet.h>

namespace WebKit {

class WebPageProxy;
class PlaybackSessionManagerProxy;
class RemotePagePlaybackSessionManagerProxy;
class VideoReceiverEndpointMessage;
class VideoReceiverSwapEndpointMessage;
struct SharedPreferencesForWebProcess;

class PlaybackSessionModelContext final
    : public RefCounted<PlaybackSessionModelContext>
    , public WebCore::PlaybackSessionModel
    , public CanMakeCheckedPtr<PlaybackSessionModelContext> {
    WTF_MAKE_TZONE_ALLOCATED(PlaybackSessionModelContext);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(PlaybackSessionModelContext);
public:
    static Ref<PlaybackSessionModelContext> create(PlaybackSessionManagerProxy& manager, PlaybackSessionContextIdentifier contextId)
    {
        return adoptRef(*new PlaybackSessionModelContext(manager, contextId));
    }
    virtual ~PlaybackSessionModelContext();

    static bool persistedPrefersAutoDimming();
    static void setPersistedPrefersAutoDimming(bool);

    // CheckedPtr interface
    uint32_t checkedPtrCount() const final { return CanMakeCheckedPtr::checkedPtrCount(); }
    uint32_t checkedPtrCountWithoutThreadCheck() const final { return CanMakeCheckedPtr::checkedPtrCountWithoutThreadCheck(); }
    void incrementCheckedPtrCount() const final { CanMakeCheckedPtr::incrementCheckedPtrCount(); }
    void decrementCheckedPtrCount() const final { CanMakeCheckedPtr::decrementCheckedPtrCount(); }
    void setDidBeginCheckedPtrDeletion() final { CanMakeCheckedPtr::setDidBeginCheckedPtrDeletion(); }

    // PlaybackSessionModel
    void addClient(WebCore::PlaybackSessionModelClient&) final;
    void removeClient(WebCore::PlaybackSessionModelClient&)final;

    void durationChanged(double);
    void currentTimeChanged(double);
    void bufferedTimeChanged(double);
    void playbackStartedTimeChanged(double);
    void rateChanged(OptionSet<WebCore::PlaybackSessionModel::PlaybackState>, double playbackRate, double defaultPlaybackRate);
    void seekableRangesChanged(const WebCore::PlatformTimeRanges&, double lastModifiedTime, double liveUpdateInterval);
    void canPlayFastReverseChanged(bool);
    void audioMediaSelectionOptionsChanged(const Vector<WebCore::MediaSelectionOption>& options, uint64_t index);
    void legibleMediaSelectionOptionsChanged(const Vector<WebCore::MediaSelectionOption>& options, uint64_t index);
    void audioMediaSelectionIndexChanged(uint64_t selectedIndex);
    void legibleMediaSelectionIndexChanged(uint64_t selectedIndex);
    void externalPlaybackChanged(bool, PlaybackSessionModel::ExternalPlaybackTargetType, const String&, const String&);
    void wirelessVideoPlaybackDisabledChanged(bool);
    void mutedChanged(bool);
    void volumeChanged(double);
    void pictureInPictureSupportedChanged(bool);
    void pictureInPictureActiveChanged(bool);
    void isInWindowFullscreenActiveChanged(bool);
#if HAVE(PIP_SKIP_PREROLL)
    void canSkipAdChnged(bool);
#endif
#if ENABLE(LINEAR_MEDIA_PLAYER)
    void supportsLinearMediaPlayerChanged(bool);
#endif

    void immersiveVideoMetadataChanged(const std::optional<WebCore::ImmersiveVideoMetadata>&);

    bool wirelessVideoPlaybackDisabled() const final { return m_wirelessVideoPlaybackDisabled; }
    const WebCore::VideoReceiverEndpoint& videoReceiverEndpoint() LIFETIME_BOUND { return m_videoReceiverEndpoint; }

    NODELETE void invalidate();

private:
    friend class PlaybackSessionManagerProxy;
    friend class VideoPresentationModelContext;

    PlaybackSessionModelContext(PlaybackSessionManagerProxy&, PlaybackSessionContextIdentifier);

    // PlaybackSessionModel
    void play() final;
    void pause() final;
    void togglePlayState() final;
    void beginScrubbing() final;
    void endScrubbing() final;
#if HAVE(PIP_SKIP_PREROLL)
    void skipAd() final;
    void canSkipAdChanged(bool);
#endif
#if ENABLE(MEDIA_SESSION_CALL_TO_ACTION)
    void triggerCallToAction() final;
#endif
    void seekToTime(double, double, double) final;
    void fastSeek(double time) final;
    void beginScanningForward() final;
    void beginScanningBackward() final;
    void endScanning() final;
    void setDefaultPlaybackRate(double) final;
    void setPlaybackRate(double) final;
    void selectAudioMediaOption(uint64_t) final;
    void selectLegibleMediaOption(uint64_t) final;
    void togglePictureInPicture() final;
    void enterInWindowFullscreen() final;
    void exitInWindowFullscreen() final;
    void enterFullscreen() final;
    void setPlayerIdentifierForVideoElement() final;
    void exitFullscreen() final;
    void toggleMuted() final;
    void setMuted(bool) final;
    void setVolume(double) final;
    void setPlayingOnSecondScreen(bool) final;
    void sendRemoteCommand(WebCore::PlatformMediaSession::RemoteControlCommandType, const WebCore::PlatformMediaSession::RemoteCommandArgument&) final;
    NODELETE void setVideoReceiverEndpoint(const WebCore::VideoReceiverEndpoint&) final;
#if ENABLE(VIDEO_TARGET)
    void didSetVideoReceiverEndpoint();
#endif
    const WebCore::VideoReceiverEndpoint& videoReceiverEndpoint() const LIFETIME_BOUND { return m_videoReceiverEndpoint; }
    const std::optional<WebCore::VideoReceiverEndpointIdentifier>& videoReceiverEndpointIdentifier() const LIFETIME_BOUND { return m_videoReceiverEndpointIdentifier; }

#if HAVE(SPATIAL_TRACKING_LABEL)
    void setSpatialTrackingLabel(const String&) final;
#endif
    void addNowPlayingMetadataObserver(const WebCore::NowPlayingMetadataObserver&) final;
    void removeNowPlayingMetadataObserver(const WebCore::NowPlayingMetadataObserver&) final;

    double playbackStartedTime() const final { return m_playbackStartedTime; }
    double duration() const final { return m_duration; }
    double currentTime() const final { return m_currentTime; }
    double bufferedTime() const final { return m_bufferedTime; }
    OptionSet<PlaybackState> playbackState() const final { return m_playbackState; }
    bool isPlaying() const final { return m_playbackState.contains(PlaybackState::Playing); }
    bool isStalled() const final { return m_playbackState.contains(PlaybackState::Stalled); }
    bool isScrubbing() const final { return m_isScrubbing; }
    double defaultPlaybackRate() const final { return m_defaultPlaybackRate; }
    double playbackRate() const final { return m_playbackRate; }
    WebCore::PlatformTimeRanges seekableRanges() const final { return m_seekableRanges; }
    double seekableTimeRangesLastModifiedTime() const final { return m_seekableTimeRangesLastModifiedTime; }
    double liveUpdateInterval() const { return m_liveUpdateInterval; }
    bool canPlayFastReverse() const final { return m_canPlayFastReverse; }
    Vector<WebCore::MediaSelectionOption> audioMediaSelectionOptions() const final { return m_audioMediaSelectionOptions; }
    uint64_t audioMediaSelectedIndex() const final { return m_audioMediaSelectedIndex; }
    Vector<WebCore::MediaSelectionOption> legibleMediaSelectionOptions() const final { return m_legibleMediaSelectionOptions; }
    uint64_t legibleMediaSelectedIndex() const final { return m_legibleMediaSelectedIndex; }
    bool externalPlaybackEnabled() const final { return m_externalPlaybackEnabled; }
    PlaybackSessionModel::ExternalPlaybackTargetType externalPlaybackTargetType() const final { return m_externalPlaybackTargetType; }
    String externalPlaybackLocalizedDeviceName() const final { return m_externalPlaybackLocalizedDeviceName; }
    String externalPlaybackLocalizedRouteName() const final { return m_externalPlaybackLocalizedRouteName; }
    bool isMuted() const final { return m_muted; }
    double volume() const final { return m_volume; }
    bool isPictureInPictureSupported() const final { return m_pictureInPictureSupported; }
    bool isPictureInPictureActive() const final { return m_pictureInPictureActive; }
    bool isInWindowFullscreenActive() const final { return m_isInWindowFullscreenActive; }
#if ENABLE(LINEAR_MEDIA_PLAYER)
    bool supportsLinearMediaPlayer() const final { return m_supportsLinearMediaPlayer; }
#endif

    WebCore::AudioSessionSoundStageSize soundStageSize() const final { return m_soundStageSize; }
    void setSoundStageSize(WebCore::AudioSessionSoundStageSize) final;

    bool prefersAutoDimming() const final { return persistedPrefersAutoDimming(); }
    void setPrefersAutoDimming(bool) final;

    NODELETE void swapVideoReceiverEndpointsWith(PlaybackSessionModelContext&);

#if !RELEASE_LOG_DISABLED
    void setLogIdentifier(uint64_t identifier) { m_logIdentifier = identifier; }
    uint64_t logIdentifier() const final { return m_logIdentifier; }
    const Logger* loggerPtr() const;

    ASCIILiteral logClassName() const { return "PlaybackSessionModelContext"_s; };
    NODELETE WTFLogChannel& logChannel() const;
#endif

    WeakPtr<PlaybackSessionManagerProxy> m_manager;
    PlaybackSessionContextIdentifier m_contextId;
    WeakHashSet<WebCore::PlaybackSessionModelClient> m_clients;
    double m_playbackStartedTime { 0 };
    bool m_playbackStartedTimeNeedsUpdate { false };
    double m_duration { 0 };
    double m_currentTime { 0 };
    double m_bufferedTime { 0 };
    OptionSet<PlaybackSessionModel::PlaybackState> m_playbackState;
    bool m_isScrubbing { false };
    double m_defaultPlaybackRate { 0 };
    double m_playbackRate { 0 };
    WebCore::PlatformTimeRanges m_seekableRanges;
    double m_seekableTimeRangesLastModifiedTime { 0 };
    double m_liveUpdateInterval { 0 };
    bool m_canPlayFastReverse { false };
    Vector<WebCore::MediaSelectionOption> m_audioMediaSelectionOptions;
    uint64_t m_audioMediaSelectedIndex { 0 };
    Vector<WebCore::MediaSelectionOption> m_legibleMediaSelectionOptions;
    uint64_t m_legibleMediaSelectedIndex { 0 };
    bool m_externalPlaybackEnabled { false };
    PlaybackSessionModel::ExternalPlaybackTargetType m_externalPlaybackTargetType { PlaybackSessionModel::ExternalPlaybackTargetType::TargetTypeNone };
    String m_externalPlaybackLocalizedDeviceName;
    String m_externalPlaybackLocalizedRouteName;
    bool m_wirelessVideoPlaybackDisabled { false };
    bool m_muted { false };
    double m_volume { 0 };
    bool m_pictureInPictureSupported { false };
    bool m_pictureInPictureActive { false };
    bool m_isInWindowFullscreenActive { false };
    WebCore::VideoReceiverEndpoint m_videoReceiverEndpoint;
    std::optional<WebCore::VideoReceiverEndpointIdentifier> m_videoReceiverEndpointIdentifier;
    WebCore::AudioSessionSoundStageSize m_soundStageSize { 0 };
#if ENABLE(LINEAR_MEDIA_PLAYER)
    bool m_supportsLinearMediaPlayer { false };
#endif
    std::optional<WebCore::ImmersiveVideoMetadata> m_immersiveVideoMetadata;

#if !RELEASE_LOG_DISABLED
    uint64_t m_logIdentifier { 0 };
#endif
};

class PlaybackSessionManagerProxy
    : public RefCounted<PlaybackSessionManagerProxy>
    , public CanMakeWeakPtr<PlaybackSessionManagerProxy>
    , private IPC::MessageReceiver {
public:
    USING_CAN_MAKE_WEAKPTR(CanMakeWeakPtr<PlaybackSessionManagerProxy>);

    static Ref<PlaybackSessionManagerProxy> create(WebPageProxy&);
    virtual ~PlaybackSessionManagerProxy();

    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

    void invalidate();

    bool canEnterVideoFullscreen() const { return !!m_controlsManagerContextId && m_controlsManagerContextIsVideo; }
    WebCore::PlatformPlaybackSessionInterface* controlsManagerInterface();
    void requestControlledElementID();

    bool isPaused(PlaybackSessionContextIdentifier) const;
    std::optional<SharedPreferencesForWebProcess> sharedPreferencesForWebProcess(IPC::Connection&) const;

    // For testing.
    bool wirelessVideoPlaybackDisabled();
    WebCore::PlatformTimeRanges seekableRanges();
    RefPtr<PlaybackSessionModelContext> controlsManagerModel();

private:
    friend class PlaybackSessionModelContext;
    friend class RemotePagePlaybackSessionManagerProxy;
    friend class VideoPresentationManagerProxy;

    explicit PlaybackSessionManagerProxy(WebPageProxy&);
    void didReceiveMessage(IPC::Connection&, IPC::Decoder&) final;

    template <typename Message> void sendToWebProcess(PlaybackSessionContextIdentifier, Message&&);

    typedef std::tuple<Ref<PlaybackSessionModelContext>, Ref<WebCore::PlatformPlaybackSessionInterface>> ModelInterfaceTuple;
    ModelInterfaceTuple createModelAndInterface(PlaybackSessionContextIdentifier);
    const ModelInterfaceTuple& ensureModelAndInterface(PlaybackSessionContextIdentifier) LIFETIME_BOUND;
    Ref<PlaybackSessionModelContext> ensureModel(PlaybackSessionContextIdentifier);
    WebCore::PlatformPlaybackSessionInterface& ensureInterface(PlaybackSessionContextIdentifier) LIFETIME_BOUND;

    // Qualifies an identifier from IPC with the sending process rather than trusting the sender.
    PlaybackSessionContextIdentifier contextIdForConnection(IPC::Connection&, WebCore::HTMLMediaElementIdentifier) const;
    Ref<PlaybackSessionModelContext> ensureModel(IPC::Connection&, WebCore::HTMLMediaElementIdentifier);
    void addClientForContext(PlaybackSessionContextIdentifier);
    void removeClientForContext(PlaybackSessionContextIdentifier);

    std::optional<PlaybackSessionContextIdentifier> controlsManagerContextId() const { return m_controlsManagerContextId; }

    // Messages from PlaybackSessionManager
    void setUpPlaybackControlsManagerWithID(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, bool isVideo);
    void clearPlaybackControlsManager();
    void swapFullscreenModes(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, WebCore::HTMLMediaElementIdentifier);
    void currentTimeChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, double currentTime, double hostTime);
    void bufferedTimeChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, double bufferedTime);
    void seekableRangesVectorChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, const WebCore::PlatformTimeRanges&, double lastModifiedTime, double liveUpdateInterval);
    void canPlayFastReverseChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, bool value);
    void audioMediaSelectionOptionsChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, Vector<WebCore::MediaSelectionOption> options, uint64_t selectedIndex);
    void legibleMediaSelectionOptionsChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, Vector<WebCore::MediaSelectionOption> options, uint64_t selectedIndex);
    void audioMediaSelectionIndexChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, uint64_t selectedIndex);
    void legibleMediaSelectionIndexChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, uint64_t selectedIndex);
    void externalPlaybackPropertiesChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, bool enabled, WebCore::PlaybackSessionModel::ExternalPlaybackTargetType, const String& localizedDeviceName, const String& localizedRouteName);
    void wirelessVideoPlaybackDisabledChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, bool);
    void durationChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, double duration);
    void playbackStartedTimeChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, double playbackStartedTime);
    void rateChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, OptionSet<WebCore::PlaybackSessionModel::PlaybackState>, double rate, double defaultPlaybackRate);
    void handleControlledElementIDResponse(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, const String&) const;
    void mutedChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, bool muted);
    void volumeChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, double volume);
    void pictureInPictureSupportedChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, bool pictureInPictureSupported);
    void isInWindowFullscreenActiveChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, bool isInWindow);
#if HAVE(PIP_SKIP_PREROLL)
    void canSkipAdChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, bool value);
#endif
#if ENABLE(MEDIA_SESSION_CALL_TO_ACTION)
    void callToActionChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, std::optional<WebCore::CallToActionLabel>);
#endif
#if ENABLE(LINEAR_MEDIA_PLAYER)
    void supportsLinearMediaPlayerChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, bool);
#endif
    void immersiveVideoMetadataChanged(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, const std::optional<WebCore::ImmersiveVideoMetadata>&);

    // Messages to PlaybackSessionManager
#if HAVE(PIP_SKIP_PREROLL)
    void skipAd(PlaybackSessionContextIdentifier);
#endif
#if ENABLE(MEDIA_SESSION_CALL_TO_ACTION)
    void triggerCallToAction(PlaybackSessionContextIdentifier);
#endif
    void play(PlaybackSessionContextIdentifier);
    void pause(PlaybackSessionContextIdentifier);
    void togglePlayState(PlaybackSessionContextIdentifier);
    void beginScrubbing(PlaybackSessionContextIdentifier);
    void endScrubbing(PlaybackSessionContextIdentifier);
    void seekToTime(PlaybackSessionContextIdentifier, double time, double before, double after);
    void fastSeek(PlaybackSessionContextIdentifier, double time);
    void beginScanningForward(PlaybackSessionContextIdentifier);
    void beginScanningBackward(PlaybackSessionContextIdentifier);
    void endScanning(PlaybackSessionContextIdentifier);
    void setDefaultPlaybackRate(PlaybackSessionContextIdentifier, double);
    void setPlaybackRate(PlaybackSessionContextIdentifier, double);
    void selectAudioMediaOption(PlaybackSessionContextIdentifier, uint64_t index);
    void selectLegibleMediaOption(PlaybackSessionContextIdentifier, uint64_t index);
    void togglePictureInPicture(PlaybackSessionContextIdentifier);
    void enterFullscreen(PlaybackSessionContextIdentifier);
    void setPlayerIdentifierForVideoElement(PlaybackSessionContextIdentifier);
    void exitFullscreen(PlaybackSessionContextIdentifier);
    void enterInWindow(PlaybackSessionContextIdentifier);
    void exitInWindow(PlaybackSessionContextIdentifier);
    void toggleMuted(PlaybackSessionContextIdentifier);
    void setMuted(PlaybackSessionContextIdentifier, bool);
    void setVolume(PlaybackSessionContextIdentifier, double);
    void setPlayingOnSecondScreen(PlaybackSessionContextIdentifier, bool);
    void sendRemoteCommand(PlaybackSessionContextIdentifier, WebCore::PlatformMediaSession::RemoteControlCommandType, const WebCore::PlatformMediaSession::RemoteCommandArgument&);
    NODELETE void setVideoReceiverEndpoint(PlaybackSessionContextIdentifier, const WebCore::VideoReceiverEndpoint&, WebCore::VideoReceiverEndpointIdentifier);
    NODELETE void swapVideoReceiverEndpoints(PlaybackSessionContextIdentifier, PlaybackSessionContextIdentifier);
#if HAVE(SPATIAL_TRACKING_LABEL)
    void setSpatialTrackingLabel(PlaybackSessionContextIdentifier, const String&);
#endif
    void addNowPlayingMetadataObserver(PlaybackSessionContextIdentifier, const WebCore::NowPlayingMetadataObserver&);
    void removeNowPlayingMetadataObserver(PlaybackSessionContextIdentifier, const WebCore::NowPlayingMetadataObserver&);
    void setSoundStageSize(PlaybackSessionContextIdentifier, WebCore::AudioSessionSoundStageSize);

    void updateVideoControlsManager(PlaybackSessionContextIdentifier);

#if !RELEASE_LOG_DISABLED
    void setLogIdentifier(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, uint64_t);

    const Logger& logger() const LIFETIME_BOUND { return m_logger; }
    uint64_t logIdentifier() const { return m_logIdentifier; }
    ASCIILiteral logClassName() const { return "PlaybackSessionManagerProxy"_s; }
    NODELETE WTFLogChannel& logChannel() const;
#endif

    WeakPtr<WebPageProxy> m_page;
    HashMap<PlaybackSessionContextIdentifier, ModelInterfaceTuple> m_contextMap;
    Markable<PlaybackSessionContextIdentifier> m_controlsManagerContextId;
    bool m_controlsManagerContextIsVideo { false };
    HashCountedSet<PlaybackSessionContextIdentifier> m_clientCounts;

#if !RELEASE_LOG_DISABLED
    const Ref<const Logger> m_logger;
    const uint64_t m_logIdentifier;
#endif
};

} // namespace WebKit

#endif // PLATFORM(IOS_FAMILY) || (PLATFORM(MAC) && ENABLE(VIDEO_PRESENTATION_MODE))
