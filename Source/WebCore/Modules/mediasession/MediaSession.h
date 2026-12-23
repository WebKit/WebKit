/*
 * Copyright (C) 2020-2021 Apple Inc. All rights reserved.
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

#if ENABLE(MEDIA_SESSION)

#include <WebCore/ActiveDOMObject.h>
#include <WebCore/GCWeak.h>
#include <WebCore/MediaPositionState.h>
#include <WebCore/MediaProducer.h>
#include <WebCore/MediaSessionAction.h>
#include <WebCore/MediaSessionActionHandler.h>
#include <WebCore/MediaSessionActionHandlerOptions.h>
#include <WebCore/MediaSessionPlaybackState.h>
#include <WebCore/MediaSessionReadyState.h>
#include <WebCore/PlatformMediaSessionInterface.h>
#include <wtf/AbstractRefCountedAndCanMakeWeakPtr.h>
#include <wtf/Logger.h>
#include <wtf/MonotonicTime.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/UniqueRef.h>
#include <wtf/WeakHashSet.h>

namespace WebCore {

class CaptionUserPreferences;
class Document;
class HTMLMediaElement;
class MediaMetadata;
class MediaSessionCoordinator;
class MediaSessionCoordinatorPrivate;
class MediaSessionManagerInterface;
class Navigator;
class PlatformMediaSession;
struct MediaSessionCaptionTrack;
struct NowPlayingInfo;
template<typename> class DOMPromiseDeferred;
template<typename> class ExceptionOr;

enum class CaptionUserPreferencesDisplayMode : uint8_t;

class MediaSessionObserver : public AbstractRefCountedAndCanMakeWeakPtr<MediaSessionObserver> {
public:
    virtual ~MediaSessionObserver() = default;

    virtual void metadataChanged(const RefPtr<MediaMetadata>&) { }
    virtual void positionStateChanged(const std::optional<MediaPositionState>&) { }
    virtual void playbackStateChanged(MediaSessionPlaybackState) { }
    virtual void actionHandlersChanged() { }

#if ENABLE(MEDIA_SESSION_COORDINATOR)
    virtual void readyStateChanged(MediaSessionReadyState) { }
#endif
};

class MediaSession final
    : public RefCounted<MediaSession>
    , public PlatformMediaSessionClient
    , public ActiveDOMObject {
    WTF_MAKE_TZONE_ALLOCATED(MediaSession);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(MediaSession);
public:
    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

    static Ref<MediaSession> create(Navigator&);
    WEBCORE_EXPORT virtual ~MediaSession();

    MediaMetadata* metadata() const LIFETIME_BOUND { return m_metadata.get(); };
    void setMetadata(RefPtr<MediaMetadata>&&);
    void metadataUpdated(const MediaMetadata&);

    MediaSessionPlaybackState playbackState() const { return m_playbackState; };
    void setPlaybackState(MediaSessionPlaybackState);

#if ENABLE(MEDIA_SESSION_CALL_TO_ACTION)
    ExceptionOr<void> setActionHandler(MediaSessionAction, RefPtr<MediaSessionActionHandler>&&, MediaSessionActionHandlerOptions&& = { });
#else
    ExceptionOr<void> setActionHandler(MediaSessionAction, RefPtr<MediaSessionActionHandler>&&);
#endif

    void callActionHandler(const MediaSessionActionDetails&, DOMPromiseDeferred<void>&&);

    template <typename Visitor> void visitActionHandlersInGCThread(Visitor&) const;

    ExceptionOr<void> setPositionState(std::optional<MediaPositionState>&&);
    std::optional<MediaPositionState> positionState() const { return m_positionState; }

    WEBCORE_EXPORT std::optional<double> currentPosition() const;
    void willBeginPlayback();
    void willPausePlayback();

    NODELETE WEBCORE_EXPORT Document* document() const;

#if ENABLE(MEDIA_SESSION_COORDINATOR)
    MediaSessionReadyState readyState() const { return m_readyState; };
    void setReadyState(MediaSessionReadyState);

    MediaSessionCoordinator& coordinator() const LIFETIME_BOUND { return m_coordinator.get(); }
#endif

#if ENABLE(MEDIA_SESSION_PLAYLIST)
    const Vector<Ref<MediaMetadata>>& playlist() const LIFETIME_BOUND { return m_playlist; }
    ExceptionOr<void> setPlaylist(ScriptExecutionContext&, Vector<Ref<MediaMetadata>>&&);
#endif

    bool hasActiveActionHandlers() const;

    enum class TriggerGestureIndicator {
        No,
        Yes,
    };
    WEBCORE_EXPORT bool callActionHandler(const MediaSessionActionDetails&, TriggerGestureIndicator = TriggerGestureIndicator::Yes);

#if !RELEASE_LOG_DISABLED
    const Logger& logger() const LIFETIME_BOUND { return *m_logger.get(); }
#endif

    NODELETE bool hasObserver(MediaSessionObserver&) const;
    WEBCORE_EXPORT void addObserver(MediaSessionObserver&);
    void removeObserver(MediaSessionObserver&);

    HTMLMediaElement* activeMediaElement() const;

    void updateNowPlayingInfo(NowPlayingInfo&);

#if ENABLE(MEDIA_STREAM)
    void setMicrophoneActive(bool isActive, DOMPromiseDeferred<void>&& promise) { updateCaptureState(isActive, WTF::move(promise), MediaProducerMediaCaptureKind::Microphone); }
    void setCameraActive(bool isActive, DOMPromiseDeferred<void>&& promise) { updateCaptureState(isActive, WTF::move(promise), MediaProducerMediaCaptureKind::Camera); }
    void setScreenshareActive(bool isActive, DOMPromiseDeferred<void>&& promise) { updateCaptureState(isActive, WTF::move(promise), MediaProducerMediaCaptureKind::Display); }
#endif

    NODELETE WEBCORE_EXPORT bool hasActionHandler(const MediaSessionAction) const;
#if ENABLE(MEDIA_SESSION_CALL_TO_ACTION)
    CallToActionLabel callToActionLabel() const { return m_callToActionLabel; }
#endif

    RefPtr<CaptionUserPreferences> captionPreferences();
    void captionPreferencesChanged();
    CaptionUserPreferencesDisplayMode captionDisplayMode();

    void setCaptionTracks(Vector<MediaSessionCaptionTrack>&&);
    const Vector<MediaSessionCaptionTrack>& captionTracks() const LIFETIME_BOUND { return m_captionTracks; }

    void setCaptionsEnabled(bool);
    bool captionsEnabled() const { return m_captionsEnabled; }

    void presentationModeChanged();

private:
    explicit MediaSession(Navigator&);

    uint64_t logIdentifier() const { return m_logIdentifier; }

    void updateReportedPosition();

    void forEachObserver(NOESCAPE const Function<void(MediaSessionObserver&)>&);
    void notifyMetadataObservers(const RefPtr<MediaMetadata>&);
    void notifyPositionStateObservers();
    void notifyPlaybackStateObservers();
    void notifyActionHandlerObservers();
    void notifyReadyStateObservers();

#if ENABLE(MEDIA_STREAM)
    void updateCaptureState(bool, DOMPromiseDeferred<void>&&, MediaProducerMediaCaptureKind);
#endif

    // ActiveDOMObject.
    void suspend(ReasonForSuspension) final;
    void stop() final;
    bool virtualHasPendingActivity() const final;

    // PlatformMediaSessionManagerInterface:
    RefPtr<MediaSessionManagerInterface> sessionManager() const final;
    PlatformMediaSessionMediaType mediaType() const final { return PlatformMediaSessionMediaType::DOMMediaSession; }
    PlatformMediaSessionMediaType presentationType() const final { return PlatformMediaSessionMediaType::DOMMediaSession; }
    void mayResumePlayback(bool shouldResume) final;
    void suspendPlayback() final;
    NODELETE bool isPlaying() const final;
    bool isAudible() const final { return false; }
    bool isEnded() const final;
    MediaTime mediaSessionDuration() const final;
    bool canReceiveRemoteControlCommands() const final { return false; }
    void didReceiveRemoteControlCommand(PlatformMediaSessionRemoteControlCommandType, const PlatformMediaSessionRemoteCommandArgument&) final { }
    bool supportsSeeking() const final { return false; }
    bool shouldOverrideBackgroundPlaybackRestriction(PlatformMediaSessionInterruptionType) const final { return false; }
    std::optional<MediaSessionGroupIdentifier> mediaSessionGroupIdentifier() const final;

    WeakPtr<Navigator> m_navigator;
    const Ref<PlatformMediaSession> m_platformSession;
    RefPtr<MediaMetadata> m_metadata;
    const RefPtr<MediaMetadata> m_defaultMetadata;
    MediaSessionPlaybackState m_playbackState { MediaSessionPlaybackState::None };
    std::optional<MediaPositionState> m_positionState;
    std::optional<double> m_lastReportedPosition;
    MonotonicTime m_timeAtLastPositionUpdate;
    HashMap<MediaSessionAction, Ref<MediaSessionActionHandler>, IntHash<MediaSessionAction>> m_actionHandlers WTF_GUARDED_BY_LOCK(m_actionHandlersLock);
#if ENABLE(MEDIA_SESSION_CALL_TO_ACTION)
    CallToActionLabel m_callToActionLabel { CallToActionLabel::VisitWebsite };
#endif
    const RefPtr<const Logger> m_logger;
    uint64_t m_logIdentifier { 0 };
    mutable GCWeak<HTMLMediaElement> m_activeMediaElementForSelection;
    mutable uint64_t m_activeMediaElementSelectionIdentifier { 0 };

    WeakHashSet<MediaSessionObserver> m_observers;

#if ENABLE(MEDIA_SESSION_COORDINATOR)
    MediaSessionReadyState m_readyState { MediaSessionReadyState::Havenothing };
    const Ref<MediaSessionCoordinator> m_coordinator;
#endif

#if ENABLE(MEDIA_SESSION_PLAYLIST)
    Vector<Ref<MediaMetadata>> m_playlist;
#endif
    mutable Lock m_actionHandlersLock;
    mutable bool m_defaultArtworkAttempted { false };

    std::optional<CaptionUserPreferencesDisplayMode> m_captionDisplayMode;
    Vector<MediaSessionCaptionTrack> m_captionTracks;
    bool m_captionsEnabled { false };
#if PLATFORM(COCOA)
    bool m_shouldSuppressMediaSessionPauseActionOnInterruption { false };
#endif
    bool m_needsYouTubeCaptionsQuirk { false };
};

String convertEnumerationToString(MediaSessionPlaybackState);
String convertEnumerationToString(MediaSessionAction);

inline bool MediaSession::hasActiveActionHandlers() const
{
    Locker lock { m_actionHandlersLock };
    return !m_actionHandlers.isEmpty();
}

template <typename Visitor>
void MediaSession::visitActionHandlersInGCThread(Visitor& visitor) const
{
    Locker lock { m_actionHandlersLock };
    for (auto& actionHandler : m_actionHandlers) {
        // We are not ref'ing here as this function may get called from a GC thread.
        SUPPRESS_UNCOUNTED_ARG actionHandler.value->visitJSFunctionInGCThread(visitor);
    }
}

}

namespace WTF {

template<> struct LogArgument<WebCore::MediaSessionPlaybackState> {
    static RefPtr<StringImpl> toString(WebCore::MediaSessionPlaybackState state) { return convertEnumerationToString(state).releaseImpl(); }
};

template<> struct LogArgument<WebCore::MediaSessionAction> {
    static RefPtr<StringImpl> toString(WebCore::MediaSessionAction action) { return convertEnumerationToString(action).releaseImpl(); }
};

}

#endif // ENABLE(MEDIA_SESSION)
