/*
 * Copyright (C) 2011 Google Inc. All rights reserved.
 * Copyright (C) 2011, 2015 Ericsson AB. All rights reserved.
 * Copyright (C) 2013-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2013 Nokia Corporation and/or its subsidiary(-ies).
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "MediaStreamTrack.h"

#if ENABLE(MEDIA_STREAM)

#include "CommonAtomStrings.h"
#include "ContextDestructionObserverInlines.h"
#include "Document.h"
#include "DocumentPage.h"
#include "DocumentQuirks.h"
#include "Event.h"
#include "EventNames.h"
#include "EventTargetInlines.h"
#include "ExceptionCode.h"
#include "FrameLoader.h"
#include "GCAllocation.h"
#include "JSDOMConvertInterface.h"
#include "JSDOMPromiseDeferred.h"
#include "JSMeteringMode.h"
#include "JSOverconstrainedError.h"
#include "JSPhotoCapabilities.h"
#include "JSPhotoSettings.h"
#include "LocalFrame.h"
#include "Logging.h"
#include "MediaConstraints.h"
#include "MediaDevices.h"
#include "MediaSessionManagerInterface.h"
#include "MediaStream.h"
#include "MediaStreamPrivate.h"
#include "NavigatorMediaDevices.h"
#include "NetworkingContext.h"
#include "NotImplemented.h"
#include "OverconstrainedError.h"
#include "Page.h"
#include "PhotoCapabilities.h"
#include "PlatformMediaSessionManager.h"
#include "Quirks.h"
#include "RealtimeMediaSourceCenter.h"
#include "ScriptExecutionContext.h"
#include "ScriptExecutionContextInlines.h"
#include "Settings.h"
#include "WebAudioSourceProvider.h"
#include <JavaScriptCore/ConsoleTypes.h>
#include <wtf/Borrow.h>
#include <wtf/CompletionHandler.h>
#include <wtf/NativePromise.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(MediaStreamTrack);

Ref<MediaStreamTrack> MediaStreamTrack::create(ScriptExecutionContext& context, Ref<MediaStreamTrackPrivate>&& privateTrack, RegisterCaptureTrackToOwner registerCaptureTrackToOwner)
{
    auto track = adoptRef(*new MediaStreamTrack(context, WTF::move(privateTrack)));
    track->suspendIfNeeded();

    if (track->isCaptureTrack() && !track->ended() && registerCaptureTrackToOwner == RegisterCaptureTrackToOwner::Yes)
        downcast<Document>(context).addCaptureSource(track->privateTrack().source());

    return track;
}

MediaStreamTrack::MediaStreamTrack(ScriptExecutionContext& context, Ref<MediaStreamTrackPrivate>&& privateTrack)
    : ActiveDOMObject(&context)
    , m_private(WTF::move(privateTrack))
    , m_muted(m_private->muted())
    , m_isCaptureTrack(is<Document>(context) && m_private->isCaptureTrack())
{
    ALWAYS_LOG(LOGIDENTIFIER);

    m_private->addObserver(*this);

    if (!isCaptureTrack()) {
        auto* document = dynamicDowncast<Document>(context);
        if (document && document->quirks().shouldEnableRemoteTrackLabelQuirk())
            m_private->updateLabelIfRemoteTrack();
        return;
    }

    ASSERT(isMainThread());
    ASSERT(is<Document>(context));

    m_isInterrupted = m_private->interrupted();

    if (m_private->isAudio())
        if (RefPtr manager = mediaSessionManager())
            manager->addAudioCaptureSource(*this);
}

MediaStreamTrack::~MediaStreamTrack()
{
    if (isCaptureTrack() && !ended()) {
        if (RefPtr context = scriptExecutionContext()) {
            context->postTask([](auto& context) {
                context.addConsoleMessage(MessageSource::Media, MessageLevel::Warning, "A capture MediaStreamTrack was destroyed without having been stopped explicitly"_s);
            });
        }
    }

    m_private->removeObserver(*this);
    stopTrack();

    if (!isCaptureTrack())
        return;

    if (m_private->isAudio())
        if (RefPtr manager = mediaSessionManager())
            manager->removeAudioCaptureSource(*this);
}

void MediaStreamTrack::deref() const
{
    // A GC destructor (e.g. a track event being swept) may drop the last reference. ~MediaStreamTrack
    // must not run then since it needs to dereference its GCWeak script execution context.
    if (isInGCDestructor()) [[unlikely]] {
        deferDeref(const_cast<MediaStreamTrack*>(this), [](void* track) {
            static_cast<MediaStreamTrack*>(track)->RefCounted::deref();
        });
        return;
    }
    RefCounted::deref();
}

const AtomString& MediaStreamTrack::kind() const
{
    if (m_kind.isNull())
        m_kind = m_private->isAudio() ? "audio"_s : "video"_s;
    return m_kind;
}

const String& MediaStreamTrack::label() const
{
    return m_private->label();
}

static AtomString contentHintToAtomString(MediaStreamTrackHintValue hint)
{
    switch (hint) {
    case MediaStreamTrackHintValue::Empty:
        return emptyAtom();
    case MediaStreamTrackHintValue::Speech:
        return "speech"_s;
    case MediaStreamTrackHintValue::Music:
        return "music"_s;
    case MediaStreamTrackHintValue::Motion:
        return "motion"_s;
    case MediaStreamTrackHintValue::Detail:
        return detailAtom();
    case MediaStreamTrackHintValue::Text:
        return textAtom();
    default:
        return emptyAtom();
    }
}

const AtomString& MediaStreamTrack::contentHint() const
{
    if (m_contentHint.isNull())
        m_contentHint = contentHintToAtomString(m_private->contentHint());

    return m_contentHint;
}

void MediaStreamTrack::setContentHint(const String& hintValue)
{
    MediaStreamTrackHintValue value;
    if (m_private->isAudio()) {
        if (hintValue.isEmpty())
            value = MediaStreamTrackHintValue::Empty;
        else if (hintValue == "speech"_s)
            value = MediaStreamTrackHintValue::Speech;
        else if (hintValue == "music"_s)
            value = MediaStreamTrackHintValue::Music;
        else
            return;
    } else {
        if (hintValue.isEmpty())
            value = MediaStreamTrackHintValue::Empty;
        else if (hintValue == "detail"_s)
            value = MediaStreamTrackHintValue::Detail;
        else if (hintValue == "motion"_s)
            value = MediaStreamTrackHintValue::Motion;
        else if (hintValue == "text"_s)
            value = MediaStreamTrackHintValue::Text;
        else
            return;
    }
    m_contentHint = { };
    m_private->setContentHint(value);
}

bool MediaStreamTrack::enabled() const
{
    return m_private->enabled();
}

void MediaStreamTrack::setEnabled(bool enabled)
{
    if (RefPtr keeper = m_keeper.get())
        keeper->setEnabled(enabled);
    m_private->setEnabled(enabled);
}

bool MediaStreamTrack::muted() const
{
    return m_private->muted();
}

bool MediaStreamTrack::mutedForBindings() const
{
    return m_muted;
}

bool MediaStreamTrack::ended() const
{
    return m_ended || m_private->ended();
}

RefPtr<MediaStreamTrack> MediaStreamTrack::clone()
{
    if (!scriptExecutionContext())
        return nullptr;

    ALWAYS_LOG(LOGIDENTIFIER);

    auto clone = MediaStreamTrack::create(*protect(scriptExecutionContext()), m_private->clone(), RegisterCaptureTrackToOwner::No);

    clone->m_readyState = m_readyState;
    if (clone->ended() && clone->m_readyState == State::Live)
        trackEnded(clone->m_private);

    return clone;
}

void MediaStreamTrack::stopTrack(StopMode mode)
{
    // NOTE: this method is called when the "stop" method is called from JS, using the "ImplementedAs" IDL attribute.
    // This is done because ActiveDOMObject requires a "stop" method.

    if (ended())
        return;

    ALWAYS_LOG(LOGIDENTIFIER, static_cast<int>(mode));

    // An 'ended' event is not posted if m_ended is true when trackEnded is called, so set it now if we are
    // not supposed to post the event.
    if (mode == StopMode::Silently) {
        m_ended = true;
        m_readyState = State::Ended;
    }

    m_private->endTrack();
    m_ended = true;

    if (isAudio() && isCaptureTrack())
        if (RefPtr manager = mediaSessionManager())
            manager->audioCaptureSourceStateChanged(MediaSessionManagerInterface::IsCaptureStarting::No);

    configureTrackRendering();
}

MediaStreamTrack::TrackSettings MediaStreamTrack::getSettings() const
{
    auto& settings = m_private->settings();
    TrackSettings result;

    // https://w3c.github.io/mediacapture-main/#dom-mediastreamtrack-getsettings
    if (m_readyState == State::Ended) {
        if (settings.supportsFacingMode())
            result.facingMode = convertEnumerationToString(settings.facingMode());
        if (settings.supportsDeviceId())
            result.deviceId = settings.deviceId();
        if (settings.supportsGroupId())
            result.groupId = settings.groupId();
        return result;
    }

    if (settings.supportsWidth() && settings.width())
        result.width = settings.width();
    if (settings.supportsHeight() && settings.height())
        result.height = settings.height();
    if (settings.supportsAspectRatio() && result.height && result.width)
        result.aspectRatio = *result.width / static_cast<double>(*result.height);
    if (settings.supportsFrameRate())
        result.frameRate = settings.frameRate();
    if (settings.supportsFacingMode())
        result.facingMode = convertEnumerationToString(settings.facingMode());
    if (settings.supportsVolume())
        result.volume = settings.volume();
    if (settings.supportsSampleRate())
        result.sampleRate = settings.sampleRate();
    if (settings.supportsSampleSize())
        result.sampleSize = settings.sampleSize();
    if (settings.supportsEchoCancellation())
        result.echoCancellation = settings.echoCancellation();
    if (settings.supportsDeviceId())
        result.deviceId = settings.deviceId();
    if (settings.supportsGroupId())
        result.groupId = settings.groupId();
    if (settings.supportsDisplaySurface() && settings.displaySurface() != DisplaySurfaceType::Invalid)
        result.displaySurface = RealtimeMediaSourceSettings::displaySurface(settings.displaySurface());

    if (settings.supportsWhiteBalanceMode())
        result.whiteBalanceMode = convertEnumerationToString(settings.whiteBalanceMode());
    if (settings.supportsZoom())
        result.zoom = settings.zoom();
    if (settings.supportsTorch())
        result.torch = settings.torch();

    if (settings.supportsBackgroundBlur())
        result.backgroundBlur = settings.backgroundBlur();

    if (settings.supportsPowerEfficient())
        result.powerEfficient = settings.powerEfficient();

    return result;
}

MediaStreamTrack::TrackCapabilities MediaStreamTrack::getCapabilities() const
{
    auto result = toMediaTrackCapabilities(m_private->capabilities());

    auto settings = m_private->settings();
    if (settings.supportsDisplaySurface() && settings.displaySurface() != DisplaySurfaceType::Invalid)
        result.displaySurface = RealtimeMediaSourceSettings::displaySurface(settings.displaySurface());

    return result;
}

auto MediaStreamTrack::takePhoto(PhotoSettings&& settings) -> Ref<TakePhotoPromise>
{
    ASSERT(!m_ended);

    return m_private->takePhoto(WTF::move(settings))->whenSettled(RunLoop::mainSingleton(), [protectedThis = Ref { *this }] (auto&& result) mutable {

        // https://w3c.github.io/mediacapture-image/#dom-imagecapture-takephoto
        // If the operation cannot be completed for any reason (for example, upon
        // invocation of multiple takePhoto() method calls in rapid succession),
        // then reject p with a new DOMException whose name is UnknownError, and
        // abort these steps.
        if (!result)
            return TakePhotoPromise::createAndReject(Exception { ExceptionCode::UnknownError, WTF::move(result.error()) });

        RefPtr context = protectedThis->scriptExecutionContext();
        if (!context || context->activeDOMObjectsAreStopped() || protectedThis->m_ended)
            return TakePhotoPromise::createAndReject(Exception { ExceptionCode::OperationError, "Track has ended"_s });

        return TakePhotoPromise::createAndResolve(WTF::move(result.value()));
    });
}

auto MediaStreamTrack::getPhotoCapabilities() -> Ref<PhotoCapabilitiesPromise>
{
    ASSERT(!m_ended);

    return m_private->getPhotoCapabilities()->whenSettled(RunLoop::mainSingleton(), [protectedThis = Ref { *this }] (auto&& result) mutable {

        // https://w3c.github.io/mediacapture-image/#ref-for-dom-imagecapture-getphotocapabilities②
        // If the data cannot be gathered for any reason (for example, the MediaStreamTrack being ended
        // asynchronously), then reject p with a new DOMException whose name is OperationError, and
        // abort these steps.
        if (!result)
            return PhotoCapabilitiesPromise::createAndReject(Exception { ExceptionCode::UnknownError, WTF::move(result.error()) });

        RefPtr context = protectedThis->scriptExecutionContext();
        if (!context || context->activeDOMObjectsAreStopped() || protectedThis->m_ended)
            return PhotoCapabilitiesPromise::createAndReject(Exception { ExceptionCode::OperationError, "Track has ended"_s });

        return PhotoCapabilitiesPromise::createAndResolve(WTF::move(result.value()));
    });
}

auto MediaStreamTrack::getPhotoSettings() -> Ref<PhotoSettingsPromise>
{
    ASSERT(!m_ended);

    return m_private->getPhotoSettings()->whenSettled(RunLoop::mainSingleton(), [protectedThis = Ref { *this }] (auto&& result) mutable {

        // https://w3c.github.io/mediacapture-image/#ref-for-dom-imagecapture-getphotosettings②
        // If the data cannot be gathered for any reason (for example, the MediaStreamTrack being ended
        // asynchronously), then reject p with a new DOMException whose name is OperationError, and
        // abort these steps.
        if (!result)
            return PhotoSettingsPromise::createAndReject(Exception { ExceptionCode::UnknownError, WTF::move(result.error()) });

        RefPtr context = protectedThis->scriptExecutionContext();
        if (!context || context->activeDOMObjectsAreStopped() || protectedThis->m_ended)
            return PhotoSettingsPromise::createAndReject(Exception { ExceptionCode::OperationError, "Track has ended"_s });

        return PhotoSettingsPromise::createAndResolve(WTF::move(result.value()));
    });
}

static MediaConstraints createMediaConstraints(const std::optional<MediaTrackConstraints>& constraints)
{
    if (!constraints) {
        MediaConstraints validConstraints;
        validConstraints.isValid = true;
        return validConstraints;
    }
    return createMediaConstraints(constraints.value());
}

void MediaStreamTrack::applyConstraints(const std::optional<MediaTrackConstraints>& constraints, DOMPromiseDeferred<void>&& promise)
{
    if (m_ended) {
        promise.resolve();
        return;
    }

    m_private->applyConstraints(createMediaConstraints(constraints), [this, protectedThis = Ref { *this }, constraints, promise = WTF::move(promise)](auto&& error) mutable {
        queueTaskKeepingObjectAlive(*this, TaskSource::Networking, [error = WTF::move(error), constraints, promise = WTF::move(promise)](auto& track) mutable {
            if (error) {
                promise.rejectType<IDLInterface<OverconstrainedError>>(OverconstrainedError::create(error->invalidConstraint, WTF::move(error->message)));
                return;
            }

            track.m_constraints = valueOrDefault(constraints);
            promise.resolve();
        });
    });
}

void MediaStreamTrack::addObserver(Observer& observer)
{
    m_observers.append(&observer);
}

void MediaStreamTrack::removeObserver(Observer& observer)
{
    m_observers.removeFirst(&observer);
}

MediaProducerMediaStateFlags MediaStreamTrack::captureState(const RealtimeMediaSource& source)
{
    switch (source.deviceType()) {
    case CaptureDevice::DeviceType::Microphone:
        if (source.muted())
            return MediaProducerMediaState::HasMutedAudioCaptureDevice;
        if (source.interrupted())
            return MediaProducerMediaState::HasInterruptedAudioCaptureDevice;
        if (source.isProducingData())
            return MediaProducerMediaState::HasActiveAudioCaptureDevice;
        break;
    case CaptureDevice::DeviceType::Camera:
        if (source.muted())
            return MediaProducerMediaState::HasMutedVideoCaptureDevice;
        if (source.interrupted())
            return MediaProducerMediaState::HasInterruptedVideoCaptureDevice;
        if (source.isProducingData())
            return MediaProducerMediaState::HasActiveVideoCaptureDevice;
        break;
    case CaptureDevice::DeviceType::Canvas:
        if (source.muted())
            return MediaProducerMediaState::HasMutedVideoCaptureDevice;
        if (source.interrupted())
            return MediaProducerMediaState::HasInterruptedVideoCaptureDevice;
        if (source.isProducingData())
            return MediaProducerMediaState::HasActiveVideoCaptureDevice;
        break;
    case CaptureDevice::DeviceType::Screen:
        if (source.muted())
            return MediaProducerMediaState::HasMutedScreenCaptureDevice;
        if (source.interrupted())
            return MediaProducerMediaState::HasInterruptedScreenCaptureDevice;
        if (source.isProducingData())
            return MediaProducerMediaState::HasActiveScreenCaptureDevice;
        break;
    case CaptureDevice::DeviceType::Window:
    case CaptureDevice::DeviceType::BrowserTab:
        if (source.muted())
            return MediaProducerMediaState::HasMutedWindowCaptureDevice;
        if (source.interrupted())
            return MediaProducerMediaState::HasInterruptedWindowCaptureDevice;
        if (source.isProducingData())
            return MediaProducerMediaState::HasActiveWindowCaptureDevice;
        break;
    case CaptureDevice::DeviceType::SystemAudio:
    case CaptureDevice::DeviceType::Speaker:
    case CaptureDevice::DeviceType::Unknown:
        ASSERT_NOT_REACHED();
    }

    return MediaProducer::IsNotPlaying;
}

MediaProducerMediaStateFlags MediaStreamTrack::mediaState() const
{
    if (m_ended || !isCaptureTrack())
        return MediaProducer::IsNotPlaying;

    auto* document = dynamicDowncast<Document>(scriptExecutionContext());
    if (!document || !document->page())
        return MediaProducer::IsNotPlaying;

    return captureState(protect(privateTrack().source()));
}

void MediaStreamTrack::trackStarted(MediaStreamTrackPrivate&)
{
    ALWAYS_LOG(LOGIDENTIFIER);
    configureTrackRendering();
}

void MediaStreamTrack::trackEnded(MediaStreamTrackPrivate&)
{
    if (m_isCaptureTrack && m_private->isAudio())
        if (RefPtr manager = mediaSessionManager())
            manager->removeAudioCaptureSource(*this);

    ALWAYS_LOG(LOGIDENTIFIER);

    if (m_isCaptureTrack && m_private->captureDidFail() && m_readyState != State::Ended)
        protect(scriptExecutionContext())->addConsoleMessage(MessageSource::Media, MessageLevel::Error, "A MediaStreamTrack ended due to a capture failure"_s);

    // http://w3c.github.io/mediacapture-main/#life-cycle
    // When a MediaStreamTrack track ends for any reason other than the stop() method being invoked, the User Agent must
    // queue a task that runs the following steps:
    queueTaskKeepingObjectAlive(*this, TaskSource::Networking, [muted = m_private->muted()](auto& track) {
        // 1. If the track's readyState attribute has the value ended already, then abort these steps.
        if (!track.isAllowedToRunScript() || track.m_readyState == State::Ended)
            return;

        // 2. Set track's readyState attribute to ended.
        track.m_readyState = State::Ended;

        ALWAYS_LOG_WITH_THIS(&track, LOGIDENTIFIER_WITH_THIS(&track), "firing 'ended' event");

        // 3. Notify track's source that track is ended so that the source may be stopped, unless other MediaStreamTrack objects depend on it.
        // 4. Fire a simple event named ended at the object.
        track.dispatchEvent(Event::create(eventNames().endedEvent, Event::CanBubble::No, Event::IsCancelable::No));
    });

    if (m_ended)
        return;

    for (auto& observer : borrow(m_observers))
        observer->trackDidEnd();

    configureTrackRendering();
}
    
void MediaStreamTrack::trackMutedChanged(MediaStreamTrackPrivate&)
{
    RefPtr context = scriptExecutionContext();
    if (scriptExecutionContext()->activeDOMObjectsAreStopped() || m_ended)
        return;

    bool muted = m_private->muted();
    RefPtr<GenericPromise> sessionActivated;
    if (isAudio() && isCaptureTrack()) {
        if (RefPtr manager = mediaSessionManager()) {
            Ref stateChanged = manager->audioCaptureSourceStateChanged(muted ? MediaSessionManagerInterface::IsCaptureStarting::No : MediaSessionManagerInterface::IsCaptureStarting::Yes);
            // Only unmuting has something to wait for: muting requests deactivation without waiting.
            if (!muted)
                sessionActivated = WTF::move(stateChanged);
        }
    }

    Function<void()> updateMuted = [this, protectedThis = Ref { *this }, muted] {
        RefPtr context = scriptExecutionContext();
        if (!context || context->activeDOMObjectsAreStopped())
            return;

        if (m_muted == muted)
            return;

        m_muted = muted;

        dispatchEvent(Event::create(muted ? eventNames().muteEvent : eventNames().unmuteEvent, Event::CanBubble::No, Event::IsCancelable::No));

        if (!muted && m_isConfigurationChangePending) {
            m_isConfigurationChangePending = false;
            dispatchEvent(Event::create(eventNames().configurationchangeEvent, Event::CanBubble::No, Event::IsCancelable::No));
        }
    };

    if (m_shouldFireMuteEventImmediately)
        updateMuted();
    else if (sessionActivated) {
        // Unmuting an audio capture track activates the audio session asynchronously. Delay the event
        // until it has, so listeners observe an active session.
        context->enqueueTaskWhenSettled(sessionActivated.releaseNonNull(), TaskSource::Networking, [updateMuted = WTF::move(updateMuted)](auto&&) mutable {
            updateMuted();
        });
    } else {
        queueTaskKeepingObjectAlive(*this, TaskSource::Networking, [updateMuted = WTF::move(updateMuted)](auto&) {
            updateMuted();
        });
    }

    configureTrackRendering();

    bool wasInterrupted = m_isInterrupted;
    m_isInterrupted = m_private->interrupted();
    if (isCaptureTrack() && wasInterrupted != m_isInterrupted && m_private->type() == RealtimeMediaSource::Type::Audio && context->settingsValues().muteCameraOnMicrophoneInterruptionEnabled)
        downcast<Document>(context)->updateVideoCaptureStateForMicrophoneInterruption(m_isInterrupted);
}

void MediaStreamTrack::trackSettingsChanged(MediaStreamTrackPrivate&)
{
    configureTrackRendering();
}

void MediaStreamTrack::trackConfigurationChanged(MediaStreamTrackPrivate&)
{
    queueTaskKeepingObjectAlive(*this, TaskSource::Networking, [](auto& track) {
        if (!track.scriptExecutionContext() || track.scriptExecutionContext()->activeDOMObjectsAreStopped() || track.ended())
            return;

        if (track.m_private->muted()) {
            track.m_isConfigurationChangePending = true;
            return;
        }

        track.dispatchEvent(Event::create(eventNames().configurationchangeEvent, Event::CanBubble::No, Event::IsCancelable::No));
    });
}

void MediaStreamTrack::trackEnabledChanged(MediaStreamTrackPrivate&)
{
    configureTrackRendering();
}

void MediaStreamTrack::configureTrackRendering()
{
    auto* document = dynamicDowncast<Document>(scriptExecutionContext());
    if (!document)
        return;

    document->updateIsPlayingMedia();

    // 4.3.1
    // ... media from the source only flows when a MediaStreamTrack object is both unmuted and enabled
}

void MediaStreamTrack::suspend(ReasonForSuspension reason)
{
    if (reason != ReasonForSuspension::BackForwardCache)
        return;

    // We only end capture tracks, other tracks (capture canvas, remote tracks) can still continue working.
    if (m_ended || !isCaptureTrack())
        return;

    stopTrack();

    queueTaskToDispatchEvent(*this, TaskSource::Networking, Event::create(eventNames().endedEvent, Event::CanBubble::No, Event::IsCancelable::No));
}

bool MediaStreamTrack::virtualHasPendingActivity() const
{
    return !m_ended && (hasEventListeners() || m_keeper.get());
}

#if ENABLE(WEB_AUDIO)
RefPtr<WebAudioSourceProvider> MediaStreamTrack::createAudioSourceProvider()
{
    return m_private->createAudioSourceProvider();
}
#endif

bool MediaStreamTrack::needsActiveAudioSession() const
{
    ASSERT(isCaptureTrack() && m_private->isAudio());
    return !ended() && (!m_private->muted() || isListeningToVoiceActivity());
}

bool MediaStreamTrack::wantsToCaptureAudio() const
{
    ASSERT(isCaptureTrack() && m_private->isAudio());
    return !ended() && (!m_private->muted() || m_private->interrupted() || isListeningToVoiceActivity());
}

bool MediaStreamTrack::isListeningToVoiceActivity() const
{
#if ENABLE(MEDIA_SESSION)
    auto* document = dynamicDowncast<Document>(scriptExecutionContext());
    return document && document->shouldListenToVoiceActivity();
#else
    return false;
#endif
}

UniqueRef<MediaStreamTrackDataHolder> MediaStreamTrack::detach()
{
    m_isDetached = true;
    return m_private->toDataHolder();
}

Ref<MediaStreamTrack> MediaStreamTrack::create(ScriptExecutionContext& context, UniqueRef<MediaStreamTrackDataHolder>&& dataHolder)
{
    auto privateTrack = MediaStreamTrackPrivate::create(Logger::create(&context), WTF::move(dataHolder), [identifier = context.identifier()](Function<void()>&& task) {
        ScriptExecutionContext::postTaskTo(identifier, [task = WTF::move(task)] (auto&) mutable {
            task();
        });
    });

    bool isEnded = privateTrack->ended();
    Ref track = MediaStreamTrack::create(context, WTF::move(privateTrack), RegisterCaptureTrackToOwner::No);
    if (isEnded) {
        track->m_ended = true;
        track->m_readyState = State::Ended;
    }

    return track;
}

RefPtr<MediaSessionManagerInterface> MediaStreamTrack::mediaSessionManager() const
{
    auto* document = dynamicDowncast<Document>(scriptExecutionContext());
    if (!document)
        return nullptr;

    RefPtr page = document->page();
    if (!page)
        return nullptr;

    return page->mediaSessionManager();
}

ScriptExecutionContext* MediaStreamTrack::scriptExecutionContext() const
{
    return ActiveDOMObject::scriptExecutionContext();
}

Ref<MediaStreamTrack::Keeper> MediaStreamTrack::keeper()
{
    RefPtr keeper = m_keeper.get();
    if (!keeper) {
        keeper = Keeper::create(enabled());
        m_keeper = *keeper;
    }

    return keeper.releaseNonNull();
}

#if !RELEASE_LOG_DISABLED
WTFLogChannel& MediaStreamTrack::logChannel() const
{
    return LogWebRTC;
}
#endif

} // namespace WebCore

#endif // ENABLE(MEDIA_STREAM)
