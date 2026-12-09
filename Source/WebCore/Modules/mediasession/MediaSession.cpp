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

#include "config.h"
#include "MediaSession.h"

#if ENABLE(MEDIA_SESSION)

#include "ContextDestructionObserverInlines.h"
#include "DocumentLoader.h"
#include "DocumentPage.h"
#include "DocumentQuirks.h"
#include "EventNames.h"
#include "GCWeak.h"
#include "HTMLMediaElement.h"
#include "JSDOMPromiseDeferred.h"
#include "JSMediaPositionState.h"
#include "JSMediaSessionAction.h"
#include "JSMediaSessionPlaybackState.h"
#include "LocalDOMWindow.h"
#include "Logging.h"
#include "MediaMetadata.h"
#include "MediaSessionCaptionTrack.h"
#include "MediaSessionCoordinator.h"
#include "Navigator.h"
#include "NowPlayingInfo.h"
#include "PageGroup.h"
#include "PlatformMediaSessionManager.h"
#include "Settings.h"
#include "TaskSource.h"
#include "UserMediaController.h"
#include <wtf/Borrow.h>
#include <wtf/CryptographicallyRandomNumber.h>
#include <wtf/JSONValues.h>
#include <wtf/SortedArrayMap.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

static uint64_t nextLogIdentifier()
{
    static uint64_t logIdentifier = cryptographicallyRandomNumber<uint32_t>();
    return ++logIdentifier;
}

#if !RELEASE_LOG_DISABLED
NODELETE static WTFLogChannel& logChannel()
{
    return LogMedia;
}

static ASCIILiteral logClassName()
{
    return "MediaSession"_s;
}
#endif

static PlatformMediaSession::RemoteControlCommandType platformCommandForMediaSessionAction(MediaSessionAction action)
{
    static constexpr SortedArrayMap map { WTF::toArray<std::pair<MediaSessionAction, PlatformMediaSession::RemoteControlCommandType>>({
        { MediaSessionAction::Play, PlatformMediaSession::RemoteControlCommandType::PlayCommand },
        { MediaSessionAction::Pause, PlatformMediaSession::RemoteControlCommandType::PauseCommand },
        { MediaSessionAction::Seekbackward, PlatformMediaSession::RemoteControlCommandType::SkipBackwardCommand },
        { MediaSessionAction::Seekforward, PlatformMediaSession::RemoteControlCommandType::SkipForwardCommand },
        { MediaSessionAction::Previoustrack, PlatformMediaSession::RemoteControlCommandType::PreviousTrackCommand },
        { MediaSessionAction::Nexttrack, PlatformMediaSession::RemoteControlCommandType::NextTrackCommand },
        { MediaSessionAction::Skipad, PlatformMediaSession::RemoteControlCommandType::NextTrackCommand },
        { MediaSessionAction::Stop, PlatformMediaSession::RemoteControlCommandType::StopCommand },
        { MediaSessionAction::Seekto, PlatformMediaSession::RemoteControlCommandType::SeekToPlaybackPositionCommand },
        { MediaSessionAction::Previousslide, PlatformMediaSession::RemoteControlCommandType::PreviousTrackCommand },
        { MediaSessionAction::Nextslide, PlatformMediaSession::RemoteControlCommandType::NextTrackCommand },
    }) };
    return map.get(action, PlatformMediaSession::RemoteControlCommandType::NoCommand);
}

NODELETE static std::optional<std::pair<PlatformMediaSession::RemoteControlCommandType, PlatformMediaSession::RemoteCommandArgument>> platformCommandForMediaSessionAction(const MediaSessionActionDetails& actionDetails)
{
    PlatformMediaSession::RemoteControlCommandType command = PlatformMediaSession::RemoteControlCommandType::NoCommand;
    PlatformMediaSession::RemoteCommandArgument argument;

    switch (actionDetails.action) {
    case MediaSessionAction::Play:
        command = PlatformMediaSession::RemoteControlCommandType::PlayCommand;
        break;
    case MediaSessionAction::Pause:
        command = PlatformMediaSession::RemoteControlCommandType::PauseCommand;
        break;
    case MediaSessionAction::Seekbackward:
        command = PlatformMediaSession::RemoteControlCommandType::SkipBackwardCommand;
        argument.time = actionDetails.seekOffset;
        break;
    case MediaSessionAction::Seekforward:
        command = PlatformMediaSession::RemoteControlCommandType::SkipForwardCommand;
        argument.time = actionDetails.seekOffset;
        break;
    case MediaSessionAction::Previoustrack:
        command = PlatformMediaSession::RemoteControlCommandType::PreviousTrackCommand;
        break;
    case MediaSessionAction::Nexttrack:
        command = PlatformMediaSession::RemoteControlCommandType::NextTrackCommand;
        break;
    case MediaSessionAction::Skipad:
        // Not supported at present.
        break;
    case MediaSessionAction::Stop:
        command = PlatformMediaSession::RemoteControlCommandType::StopCommand;
        break;
    case MediaSessionAction::Seekto:
        command = PlatformMediaSession::RemoteControlCommandType::SeekToPlaybackPositionCommand;
        argument.time = actionDetails.seekTime;
        argument.fastSeek = actionDetails.fastSeek;
        break;
    case MediaSessionAction::Previousslide:
        command = PlatformMediaSession::RemoteControlCommandType::PreviousTrackCommand;
        break;
    case MediaSessionAction::Nextslide:
        command = PlatformMediaSession::RemoteControlCommandType::NextTrackCommand;
        break;
    case MediaSessionAction::Settrack:
#if ENABLE(MEDIA_SESSION_CALL_TO_ACTION)
    case MediaSessionAction::CallToAction:
#endif
    case MediaSessionAction::Hangup:
    case MediaSessionAction::Enterpictureinpicture:
        // Not supported at present.
        break;
    case MediaSessionAction::Togglecamera:
    case MediaSessionAction::Togglemicrophone:
    case MediaSessionAction::Togglescreenshare:
    case MediaSessionAction::Voiceactivity:
    case MediaSessionAction::Togglecaptions:
    case MediaSessionAction::Selectcaptiontrack:
        break;
    }
    if (command == PlatformMediaSession::RemoteControlCommandType::NoCommand)
        return { };

    return std::make_pair(command, argument);
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(MediaSession);

Ref<MediaSession> MediaSession::create(Navigator& navigator)
{
    auto session = adoptRef(*new MediaSession(navigator));
    session->suspendIfNeeded();

#if ENABLE(MEDIA_SESSION_COORDINATOR)
    RefPtr frame = navigator.frame();
    RefPtr page = frame ? frame->page() : nullptr;
    if (page && page->mediaSessionCoordinator())
        session->m_coordinator->setMediaSessionCoordinatorPrivate(*page->mediaSessionCoordinator());
    session->m_coordinator->setMediaSession(session.ptr());
#endif

    return session;
}

MediaSession::MediaSession(Navigator& navigator)
    : ActiveDOMObject(protect(navigator.scriptExecutionContext()))
    , m_navigator(navigator)
    , m_platformSession { PlatformMediaSession::create(*this) }
    , m_logger(Document::sharedLogger())
#if ENABLE(MEDIA_SESSION_COORDINATOR)
    , m_coordinator(MediaSessionCoordinator::create(protect(navigator.scriptExecutionContext()).get()))
#endif
{
    if (auto* document = this->document())
        m_needsYouTubeCaptionsQuirk = document->quirks().needsYouTubeCaptionsQuirk();

    m_logIdentifier = nextLogIdentifier();
#if PLATFORM(COCOA)
    if (auto* document = navigator.document())
        m_shouldSuppressMediaSessionPauseActionOnInterruption = document->quirks().shouldSuppressMediaSessionPauseActionOnInterruption();
#endif

    ALWAYS_LOG(LOGIDENTIFIER);
}

MediaSession::~MediaSession()
{
    m_platformSession->invalidateClient();

    if (m_metadata)
        protect(m_metadata)->resetMediaSession();
    if (m_defaultMetadata)
        m_defaultMetadata->resetMediaSession();
}

void MediaSession::suspend(ReasonForSuspension reason)
{
#if ENABLE(MEDIA_SESSION_COORDINATOR)
    if (reason == ReasonForSuspension::BackForwardCache)
        m_coordinator->leave();
#else
    UNUSED_PARAM(reason);
#endif
}

void MediaSession::stop()
{
#if ENABLE(MEDIA_SESSION_COORDINATOR)
    m_coordinator->close();
#endif
}

bool MediaSession::virtualHasPendingActivity() const
{
    return hasActiveActionHandlers();
}

void MediaSession::setMetadata(RefPtr<MediaMetadata>&& metadata)
{
    ALWAYS_LOG(LOGIDENTIFIER);
    if (m_metadata)
        protect(m_metadata)->resetMediaSession();
    m_metadata = WTF::move(metadata);
    if (m_metadata)
        protect(m_metadata)->setMediaSession(*this);
    notifyMetadataObservers(m_metadata);
}

#if ENABLE(MEDIA_SESSION_COORDINATOR)
void MediaSession::setReadyState(MediaSessionReadyState state)
{
    if (m_readyState == state)
        return;

    ALWAYS_LOG(LOGIDENTIFIER, state);

    m_readyState = state;
    notifyReadyStateObservers();
}
#endif

#if ENABLE(MEDIA_SESSION_PLAYLIST)
ExceptionOr<void> MediaSession::setPlaylist(ScriptExecutionContext& context, Vector<Ref<MediaMetadata>>&& playlistMoveIn)
{
    const auto playlist = WTF::move(playlistMoveIn);
    ALWAYS_LOG(LOGIDENTIFIER);

    Vector<Ref<MediaMetadata>> resolvedPlaylist(ReserveCapacityTag { }, playlist.size());

    for (auto& entry : playlist) {
        auto resolvedEntry = MediaMetadata::create(context, { entry->metadata() });
        if (resolvedEntry.hasException())
            return resolvedEntry.releaseException();
        
        resolvedPlaylist.append(resolvedEntry.releaseReturnValue());
    }

    m_playlist = WTF::move(resolvedPlaylist);

    return { };
}
#endif

void MediaSession::setPlaybackState(MediaSessionPlaybackState state)
{
    if (m_playbackState == state)
        return;

    ALWAYS_LOG(LOGIDENTIFIER, state);

    updateReportedPosition();

    if (state == MediaSessionPlaybackState::Playing) {
        // Registers this session in the manager's sessions() set synchronously, the same way
        // HTMLMediaElement::playInternal() already does — independent of whether the admission below
        // ever completes, so beginInterruption()'s forEachSession() can find this session immediately,
        // not just once its (now always asynchronous) admission settles.
        m_platformSession->setActive(true);
        m_platformSession->clientWillBeginPlayback();
    } else if (m_playbackState == MediaSessionPlaybackState::Playing)
        m_platformSession->clientWillPausePlayback();

    m_playbackState = state;
    notifyPlaybackStateObservers();
}

#if ENABLE(MEDIA_SESSION_CALL_TO_ACTION)
ExceptionOr<void> MediaSession::setActionHandler(MediaSessionAction action, RefPtr<MediaSessionActionHandler>&& handler, MediaSessionActionHandlerOptions&& options)
#else
ExceptionOr<void> MediaSession::setActionHandler(MediaSessionAction action, RefPtr<MediaSessionActionHandler>&& handler)
#endif
{
    auto* document = this->document();
#if ENABLE(MEDIA_STREAM)
    if (document && !document->settings().mediaSessionCaptureToggleAPIEnabled() && (action == MediaSessionAction::Togglecamera || action == MediaSessionAction::Togglemicrophone || action == MediaSessionAction::Togglescreenshare || action == MediaSessionAction::Voiceactivity))
        return Exception { ExceptionCode::TypeError, makeString("Argument 1 ('action') to MediaSession.setActionHandler must be a value other than '"_s, convertEnumerationToString(action), "'"_s) };

#if PLATFORM(MAC) && !HAVE(VOICEACTIVITYDETECTION)
    if (document && action == MediaSessionAction::Voiceactivity)
        return Exception { ExceptionCode::TypeError, makeString("Argument 1 ('action') to MediaSession.setActionHandler must be a value other than '"_s, convertEnumerationToString(action), "'"_s) };
#endif

    if (document && action == MediaSessionAction::Voiceactivity)
        document->setShouldListenToVoiceActivity(!!handler);
#endif

    if (document && !document->settings().mediaSessionExtendedActionsEnabled() && (action == MediaSessionAction::Hangup || action == MediaSessionAction::Previousslide || action == MediaSessionAction::Nextslide || action == MediaSessionAction::Enterpictureinpicture))
        return Exception { ExceptionCode::TypeError, makeString("Argument 1 ('action') to MediaSession.setActionHandler must be a value other than '"_s, convertEnumerationToString(action), "'"_s) };

#if ENABLE(MEDIA_SESSION_CALL_TO_ACTION)
    if (document && !document->settings().mediaSessionCallToActionEnabled() && action == MediaSessionAction::CallToAction)
        return Exception { ExceptionCode::TypeError, makeString("Argument 1 ('action') to MediaSession.setActionHandler must be a value other than '"_s, convertEnumerationToString(action), "'"_s) };
#endif

    RefPtr sessionManager = this->sessionManager();
    if (!sessionManager)
        ERROR_LOG(LOGIDENTIFIER, "NULL session manager");
    if (handler) {
        ALWAYS_LOG(LOGIDENTIFIER, "adding ", action);
#if ENABLE(MEDIA_SESSION_CALL_TO_ACTION)
        if (action == MediaSessionAction::CallToAction) {
            m_callToActionLabel = options.label;
            ALWAYS_LOG(LOGIDENTIFIER, "call to action label ", m_callToActionLabel);
        }
#endif
        {
            Locker lock { m_actionHandlersLock };
            m_actionHandlers.set(action, handler.releaseNonNull());
        }

        if (sessionManager) {
            auto platformCommand = platformCommandForMediaSessionAction(action);
            if (platformCommand != PlatformMediaSession::RemoteControlCommandType::NoCommand) {
                ALWAYS_LOG(LOGIDENTIFIER, "adding ", action);
                sessionManager->addSupportedCommand(platformCommand);
            }
        }
    } else {
        bool containedAction = false;
        bool anotherActionNeedsCommand = false;
        auto platformCommand = platformCommandForMediaSessionAction(action);
        {
            Locker lock { m_actionHandlersLock };
            containedAction = m_actionHandlers.remove(action);
            if (containedAction) {
                for (auto registeredAction : m_actionHandlers.keys()) {
                    if (platformCommandForMediaSessionAction(registeredAction) == platformCommand) {
                        anotherActionNeedsCommand = true;
                        break;
                    }
                }
            }
        }

        if (sessionManager) {
            if (containedAction)
                ALWAYS_LOG(LOGIDENTIFIER, "removing ", action);
            if (!anotherActionNeedsCommand)
                sessionManager->removeSupportedCommand(platformCommand);
        }
    }

    notifyActionHandlerObservers();
    return { };
}

void MediaSession::callActionHandler(const MediaSessionActionDetails& actionDetails, DOMPromiseDeferred<void>&& promise)
{
    ALWAYS_LOG(LOGIDENTIFIER);

    if (auto* document = this->document(); document && !document->settings().mediaSessionExtendedActionsEnabled() && (actionDetails.action == MediaSessionAction::Hangup || actionDetails.action == MediaSessionAction::Previousslide || actionDetails.action == MediaSessionAction::Nextslide || actionDetails.action == MediaSessionAction::Enterpictureinpicture)) {
        promise.reject(ExceptionCode::TypeError);
        return;
    }

    if (!callActionHandler(actionDetails, TriggerGestureIndicator::No)) {
        promise.reject(ExceptionCode::InvalidStateError);
        return;
    }

    promise.resolve();
}

bool MediaSession::hasActionHandler(const MediaSessionAction action) const
{
    Locker lock { m_actionHandlersLock };
    return m_actionHandlers.contains(action);
}

bool MediaSession::callActionHandler(const MediaSessionActionDetails& actionDetails, TriggerGestureIndicator triggerGestureIndicator)
{
    RefPtr<MediaSessionActionHandler> handler;
    MediaSessionActionDetails effectiveActionDetails = actionDetails;
    {
        Locker lock { m_actionHandlersLock };
        handler = copy(m_actionHandlers.get(actionDetails.action));
        if (!handler) {
            if (actionDetails.action == MediaSessionAction::Nexttrack) {
                handler = copy(m_actionHandlers.get(MediaSessionAction::Nextslide));
                if (handler)
                    effectiveActionDetails.action = MediaSessionAction::Nextslide;
            } else if (actionDetails.action == MediaSessionAction::Previoustrack) {
                handler = copy(m_actionHandlers.get(MediaSessionAction::Previousslide));
                if (handler)
                    effectiveActionDetails.action = MediaSessionAction::Previousslide;
            }
        }
    }

    if (handler) {
        std::optional<UserGestureIndicator> maybeGestureIndicator;
        if (triggerGestureIndicator == TriggerGestureIndicator::Yes)
            maybeGestureIndicator.emplace(IsProcessingUserGesture::Yes, document());
        handler->invoke(effectiveActionDetails);
        return true;
    }
    auto* element = WTF::getPtr(activeMediaElement());
    if (!element)
        return false;

    auto platformCommand = platformCommandForMediaSessionAction(actionDetails);
    if (!platformCommand)
        return false;
    element->didReceiveRemoteControlCommand(platformCommand->first, platformCommand->second);
    return true;
}

ExceptionOr<void> MediaSession::setPositionState(std::optional<MediaPositionState>&& state)
{
    if (state)
        ALWAYS_LOG(LOGIDENTIFIER, state.value());
    else
        ALWAYS_LOG(LOGIDENTIFIER, "{ }");

    if (!state) {
        m_positionState = std::nullopt;
        notifyPositionStateObservers();
        return { };
    }

    if (!(state->duration >= 0
        && state->position >= 0
        && state->position <= state->duration
        && std::isfinite(state->playbackRate)
        && state->playbackRate))
        return Exception { ExceptionCode::TypeError };

    m_positionState = WTF::move(state);
    m_lastReportedPosition = m_positionState->position;
    m_timeAtLastPositionUpdate = MonotonicTime::now();
    notifyPositionStateObservers();

    return { };
}

std::optional<double> MediaSession::currentPosition() const
{
    if (!m_positionState || !m_lastReportedPosition)
        return std::nullopt;

    auto actualPlaybackRate = m_playbackState == MediaSessionPlaybackState::Playing ? m_positionState->playbackRate : 0;

    auto elapsedTime = (MonotonicTime::now() - m_timeAtLastPositionUpdate) * actualPlaybackRate;

    return std::max(0., std::min(*m_lastReportedPosition + elapsedTime.value(), m_positionState->duration));
}

Document* MediaSession::document() const
{
    if (!m_navigator || !m_navigator->window())
        return nullptr;
    return m_navigator->window()->document();
}

RefPtr<MediaSessionManagerInterface> MediaSession::sessionManager() const
{
    auto* document = this->document();
    if (!document)
        return nullptr;

    RefPtr page = document->page();
    if (!page)
        return nullptr;

    return page->mediaSessionManager();
}

void MediaSession::metadataUpdated(const MediaMetadata& metadata)
{
    notifyMetadataObservers(const_cast<MediaMetadata*>(&metadata));
}

bool MediaSession::hasObserver(MediaSessionObserver& observer) const
{
    RELEASE_ASSERT(isMainThread());
    return m_observers.contains(observer);
}

void MediaSession::addObserver(MediaSessionObserver& observer)
{
    RELEASE_ASSERT(isMainThread());
    m_observers.add(observer);
}

void MediaSession::removeObserver(MediaSessionObserver& observer)
{
    RELEASE_ASSERT(isMainThread());
    m_observers.remove(observer);
}

void MediaSession::forEachObserver(NOESCAPE const Function<void(MediaSessionObserver&)>& apply)
{
    RELEASE_ASSERT(isMainThread());
    Ref protectedThis { *this };
    m_observers.forEach(apply);
}

void MediaSession::notifyMetadataObservers(const RefPtr<MediaMetadata>& metadata)
{
    forEachObserver([&](auto& observer) {
        observer.metadataChanged(metadata);
    });
}

void MediaSession::notifyPositionStateObservers()
{
    forEachObserver([this](auto& observer) {
        observer.positionStateChanged(m_positionState);
    });
}

void MediaSession::notifyPlaybackStateObservers()
{
    forEachObserver([this](auto& observer) {
        observer.playbackStateChanged(m_playbackState);
    });
}

void MediaSession::notifyActionHandlerObservers()
{
    forEachObserver([](auto& observer) {
        observer.actionHandlersChanged();
    });
}

HTMLMediaElement* MediaSession::activeMediaElement() const
{
    auto* document = this->document();
    if (!document)
        return nullptr;

    RefPtr page = document->page();
    if (!page)
        return nullptr;

    // Each Now Playing eligibility check during one remote controls selection asks for this, and the answer cannot change
    // until the selection ends, so search the page once per selection instead of once per media element.
    RefPtr manager = page->mediaSessionManagerIfExists();
    auto selectionIdentifier = manager ? manager->remoteControlsSelectionIdentifier() : 0;
    if (selectionIdentifier && selectionIdentifier == m_activeMediaElementSelectionIdentifier)
        return m_activeMediaElementForSelection.get();

    if (manager)
        manager->didSearchPageForActiveMediaElement();
    auto* element = WTF::getPtr(page->bestMediaElementForRemoteControls(MediaElementSession::PlaybackControlsPurpose::MediaSession, document));
    if (selectionIdentifier) {
        m_activeMediaElementSelectionIdentifier = selectionIdentifier;
        m_activeMediaElementForSelection = element;
    }
    return element;
}

void MediaSession::updateReportedPosition()
{
    auto currentPosition = this->currentPosition();
    if (m_positionState && currentPosition) {
        m_lastReportedPosition = m_positionState->position = *currentPosition;
        m_timeAtLastPositionUpdate = MonotonicTime::now();
    }
}

void MediaSession::willBeginPlayback()
{
    updateReportedPosition();
    m_playbackState = MediaSessionPlaybackState::Playing;
    notifyPositionStateObservers();
}

void MediaSession::willPausePlayback()
{
    updateReportedPosition();
    m_playbackState = MediaSessionPlaybackState::Paused;
    notifyPositionStateObservers();
}

static Vector<URL> fallbackArtwork(DocumentLoader* loader)
{
    if (!loader)
        return { };
    size_t size = 0;
    for (const auto& icon : loader->linkIcons()) {
        if (icon.url.protocolIsInHTTPFamily())
            size++;
    }
    if (!size)
        return { };

    Vector<URL> images(ReserveCapacityTag { }, size);
    for (const auto& icon : loader->linkIcons()) {
        if (icon.url.protocolIsInHTTPFamily())
            images.append(icon.url);
    };
    return images;
}

void MediaSession::updateNowPlayingInfo(NowPlayingInfo& info)
{
    if (auto positionState = this->positionState()) {
        info.duration = positionState->duration;
        info.rate = positionState->playbackRate;
    }
    if (auto currentPosition = this->currentPosition())
        info.currentTime = *currentPosition;

    if (!m_defaultArtworkAttempted && (!m_metadata || m_metadata->artwork().isEmpty())) {
        m_defaultArtworkAttempted = true;
        if (auto images = fallbackArtwork(document() ? protect(document()->loader()) : nullptr); images.size())
            lazyInitialize(m_defaultMetadata, MediaMetadata::create(*this, WTF::move(images)));
    }

    if (RefPtr metadataWithImage = m_metadata && m_metadata->artworkImage() ? m_metadata : (m_defaultMetadata && m_defaultMetadata->artworkImage() ? m_defaultMetadata : nullptr)) {
        auto& artworkImage = *metadataWithImage->artworkImage();
        Ref image = artworkImage.image;
        ASSERT(image->data(), "An image must always have associated data");
        info.metadata.artwork = { {
            .src = metadataWithImage->artworkSrc(),
            .mimeType = image->mimeType(),
            .image = image->nativeImage(artworkImage.descriptor),
        } };
    }
    if (m_metadata) {
        info.metadata.title = m_metadata->title();
        info.metadata.artist = m_metadata->artist();
        info.metadata.album = m_metadata->album();
    }
}

#if ENABLE(MEDIA_STREAM)
void MediaSession::updateCaptureState(bool isActive, DOMPromiseDeferred<void>&& promise, MediaProducerMediaCaptureKind kind)
{
    auto* document = this->document();
    if (!document || !document->isFullyActive()) {
        promise.reject(Exception { ExceptionCode::InvalidStateError, "Document is not fully active or does not have focus"_s });
        return;
    }

    if (isActive && (document->hidden() || !UserGestureIndicator::currentUserGesture())) {
        promise.reject(Exception { ExceptionCode::InvalidStateError, "Activating capture must be called from a user gesture handler."_s });
        return;
    }

    auto* controller = UserMediaController::from(protect(document->page()));
    if (!controller) {
        promise.reject(Exception { ExceptionCode::InvalidStateError, "Unable to proceed with the request."_s });
        return;
    }

    if (!document->isCapturing()) {
        promise.resolve();
        return;
    }

    controller->updateCaptureState(*document, isActive, kind, [weakDocument = GCWeak { document }, promise = WTF::move(promise)](auto&& exception) mutable {
        auto* document = weakDocument.get();
        if (!document)
            return;
        document->queueTask(TaskSource::MediaElement, [promise = WTF::move(promise), exception = WTF::move(exception)] mutable {
            if (exception) {
                promise.reject(WTF::move(*exception));
                return;
            }

            promise.resolve();
        });
    });
}
#endif

#if ENABLE(MEDIA_SESSION_COORDINATOR)
void MediaSession::notifyReadyStateObservers()
{
    forEachObserver([this](auto& observer) {
        observer.readyStateChanged(m_readyState);
    });
}
#endif

RefPtr<StringImpl> MediaPositionState::toJSONString() const
{
    auto object = JSON::Object::create();

    object->setDouble("duration"_s, duration);
    object->setDouble("playbackRate"_s, playbackRate);
    object->setDouble("position"_s, position);

    return object->toJSONString().releaseImpl();
}

void MediaSession::mayResumePlayback(bool shouldResume)
{
    ALWAYS_LOG(LOGIDENTIFIER, "shouldResume: "_s, shouldResume);
    if (shouldResume)
        callActionHandler({ MediaSessionAction::Play });
}

void MediaSession::suspendPlayback()
{
#if PLATFORM(COCOA)
    if (m_shouldSuppressMediaSessionPauseActionOnInterruption)
        return;
#endif

    ALWAYS_LOG(LOGIDENTIFIER);
    callActionHandler({ MediaSessionAction::Pause });
}

bool MediaSession::isPlaying() const
{
    return m_playbackState == MediaSessionPlaybackState::Playing;
}

bool MediaSession::isEnded() const
{
    if (isPlaying() && m_positionState)
        return m_positionState->position >= m_positionState->duration;
    return false;
}

MediaTime MediaSession::mediaSessionDuration() const
{
    if (m_positionState)
        return MediaTime::createWithDouble(m_positionState->duration);
    return MediaTime::zeroTime();
}

std::optional<MediaSessionGroupIdentifier> MediaSession::mediaSessionGroupIdentifier() const
{
    auto* document = this->document();
    return document && document->page() ? document->page()->mediaSessionGroupIdentifier() : std::nullopt;
}

RefPtr<CaptionUserPreferences> MediaSession::captionPreferences()
{
    if (auto* document = this->document()) {
        if (RefPtr page = document->page())
            return &protect(page->group())->ensureCaptionPreferences();
    }

    return nullptr;
}

void MediaSession::captionPreferencesChanged()
{
    RefPtr captionPreferences = this->captionPreferences();
    if (!captionPreferences)
        return;

    auto newDisplayMode = captionPreferences->captionDisplayMode();
    if (newDisplayMode == m_captionDisplayMode)
        return;
    m_captionDisplayMode = newDisplayMode;

    if (!m_needsYouTubeCaptionsQuirk)
        return;

    switch (newDisplayMode) {
    case CaptionUserPreferencesDisplayMode::AlwaysOn:
        if (m_captionsEnabled)
            break;

        ALWAYS_LOG(LOGIDENTIFIER, "newMode: ", newDisplayMode, ", sending toggle action");
        callActionHandler({ .action = MediaSessionAction::Togglecaptions }, { });
        break;
    case CaptionUserPreferencesDisplayMode::ForcedOnly:
        if (!m_captionsEnabled)
            break;

        ALWAYS_LOG(LOGIDENTIFIER, "newMode: ", newDisplayMode, ", sending toggle action");
        callActionHandler({ .action = MediaSessionAction::Togglecaptions }, { });
        break;
    case CaptionUserPreferencesDisplayMode::Automatic:
    case CaptionUserPreferencesDisplayMode::Manual:
        // No-op
        break;
    }
}

CaptionUserPreferencesDisplayMode MediaSession::captionDisplayMode()
{
    if (m_captionDisplayMode)
        return *m_captionDisplayMode;

    if (RefPtr captionPreferences = this->captionPreferences()) {
        m_captionDisplayMode = captionPreferences->captionDisplayMode();
        return *m_captionDisplayMode;
    }

    return CaptionUserPreferencesDisplayMode::ForcedOnly;
}

void MediaSession::setCaptionTracks(Vector<MediaSessionCaptionTrack>&& tracks)
{
    ALWAYS_LOG(LOGIDENTIFIER, "count: ", tracks.size());
    m_captionTracks = WTF::move(tracks);
    if (auto* mediaElement = WTF::getPtr(activeMediaElement()))
        mediaElement->mediaSessionCaptionTracksChanged();
}

void MediaSession::setCaptionsEnabled(bool enabled)
{
    if (m_captionsEnabled == enabled)
        return;
    m_captionsEnabled = enabled;

    ALWAYS_LOG(LOGIDENTIFIER, enabled);

    if (auto* mediaElement = WTF::getPtr(activeMediaElement()))
        mediaElement->mediaSessionCaptionsEnabledChanged();
}

void MediaSession::presentationModeChanged()
{
    auto* mediaElement = WTF::getPtr(activeMediaElement());
    if (!mediaElement)
        return;

    auto fullscreenMode = mediaElement->fullscreenMode();
    if (fullscreenMode == MediaPlayerEnums::VideoFullscreenModeNone)
        return;

    if (captionDisplayMode() == CaptionUserPreferencesDisplayMode::AlwaysOn && !m_captionsEnabled) {
        ALWAYS_LOG(LOGIDENTIFIER, "newMode: ", fullscreenMode, ", sending toggle action");
        callActionHandler({ .action = MediaSessionAction::Togglecaptions }, { });
    } else if (captionDisplayMode() == CaptionUserPreferencesDisplayMode::ForcedOnly && !m_captionsEnabled) {
        ALWAYS_LOG(LOGIDENTIFIER, "newMode: ", fullscreenMode, ", sending toggle action");
        callActionHandler({ .action = MediaSessionAction::Togglecaptions }, { });
    }
}

}

#endif // ENABLE(MEDIA_SESSION)
