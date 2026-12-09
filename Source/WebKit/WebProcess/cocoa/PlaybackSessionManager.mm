/*
 * Copyright (C) 2016-2021 Apple Inc. All rights reserved.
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

#import "config.h"
#import "PlaybackSessionManager.h"

#if PLATFORM(IOS_FAMILY) || (PLATFORM(MAC) && ENABLE(VIDEO_PRESENTATION_MODE))

#import "Attachment.h"
#import "Logging.h"
#import "MessageSenderInlines.h"
#import "PlaybackSessionManagerMessages.h"
#import "PlaybackSessionManagerProxyMessages.h"
#import "TextRecognitionRequest.h"
#import "VideoPresentationManager.h"
#import "WebPage.h"
#import "WebProcess.h"
#import <WebCore/Color.h>
#import <WebCore/DocumentPage.h>
#import <WebCore/DocumentQuirks.h>
#import <WebCore/DocumentView.h>
#import <WebCore/ElementInlines.h>
#import <WebCore/Event.h>
#import <WebCore/EventNames.h>
#import <WebCore/HTMLMediaElement.h>
#import <WebCore/HTMLVideoElement.h>
#import <WebCore/MediaSelectionOption.h>
#import <WebCore/Navigator.h>
#import <WebCore/NavigatorMediaSession.h>
#import <WebCore/Quirks.h>
#import <WebCore/Settings.h>
#import <WebCore/TimeRanges.h>
#import <WebCore/UserGestureIndicator.h>
#import <mach/mach_port.h>
#import <wtf/LoggerHelper.h>
#import <wtf/TZoneMallocInlines.h>

namespace WebKit {
using namespace WebCore;

#pragma mark - PlaybackSessionInterfaceContext

WTF_MAKE_TZONE_ALLOCATED_IMPL(PlaybackSessionInterfaceContext);

PlaybackSessionInterfaceContext::PlaybackSessionInterfaceContext(PlaybackSessionManager& manager, WebCore::HTMLMediaElementIdentifier contextId)
    : m_manager(manager)
    , m_contextId(contextId)
{
}

PlaybackSessionInterfaceContext::~PlaybackSessionInterfaceContext() = default;

void PlaybackSessionInterfaceContext::durationChanged(double duration)
{
    if (RefPtr manager = m_manager.get())
        manager->durationChanged(m_contextId, duration);
}

void PlaybackSessionInterfaceContext::currentTimeChanged(double currentTime, double anchorTime)
{
    if (RefPtr manager = m_manager.get())
        manager->currentTimeChanged(m_contextId, currentTime, anchorTime);
}

void PlaybackSessionInterfaceContext::bufferedTimeChanged(double bufferedTime)
{
    if (RefPtr manager = m_manager.get())
        manager->bufferedTimeChanged(m_contextId, bufferedTime);
}

void PlaybackSessionInterfaceContext::rateChanged(OptionSet<PlaybackSessionModel::PlaybackState> playbackState, double playbackRate, double defaultPlaybackRate)
{
    if (RefPtr manager = m_manager.get())
        manager->rateChanged(m_contextId, playbackState, playbackRate, defaultPlaybackRate);
}

void PlaybackSessionInterfaceContext::playbackStartedTimeChanged(double playbackStartedTime)
{
    if (RefPtr manager = m_manager.get())
        manager->playbackStartedTimeChanged(m_contextId, playbackStartedTime);
}

void PlaybackSessionInterfaceContext::seekableRangesChanged(const WebCore::PlatformTimeRanges& ranges, double lastModifiedTime, double liveUpdateInterval)
{
    if (RefPtr manager = m_manager.get())
        manager->seekableRangesChanged(m_contextId, ranges, lastModifiedTime, liveUpdateInterval);
}

void PlaybackSessionInterfaceContext::canPlayFastReverseChanged(bool value)
{
    if (RefPtr manager = m_manager.get())
        manager->canPlayFastReverseChanged(m_contextId, value);
}

void PlaybackSessionInterfaceContext::audioMediaSelectionOptionsChanged(const Vector<MediaSelectionOption>& options, uint64_t selectedIndex)
{
    if (RefPtr manager = m_manager.get())
        manager->audioMediaSelectionOptionsChanged(m_contextId, options, selectedIndex);
}

void PlaybackSessionInterfaceContext::legibleMediaSelectionOptionsChanged(const Vector<MediaSelectionOption>& options, uint64_t selectedIndex)
{
    if (RefPtr manager = m_manager.get())
        manager->legibleMediaSelectionOptionsChanged(m_contextId, options, selectedIndex);
}

void PlaybackSessionInterfaceContext::audioMediaSelectionIndexChanged(uint64_t selectedIndex)
{
    if (RefPtr manager = m_manager.get())
        manager->audioMediaSelectionIndexChanged(m_contextId, selectedIndex);
}

void PlaybackSessionInterfaceContext::legibleMediaSelectionIndexChanged(uint64_t selectedIndex)
{
    if (RefPtr manager = m_manager.get())
        manager->legibleMediaSelectionIndexChanged(m_contextId, selectedIndex);
}

void PlaybackSessionInterfaceContext::externalPlaybackChanged(bool enabled, PlaybackSessionModel::ExternalPlaybackTargetType type, const String& localizedDeviceName, const String& localizedRouteName)
{
    if (RefPtr manager = m_manager.get())
        manager->externalPlaybackChanged(m_contextId, enabled, type, localizedDeviceName, localizedRouteName);
}

void PlaybackSessionInterfaceContext::wirelessVideoPlaybackDisabledChanged(bool disabled)
{
    if (RefPtr manager = m_manager.get())
        manager->wirelessVideoPlaybackDisabledChanged(m_contextId, disabled);
}

void PlaybackSessionInterfaceContext::mutedChanged(bool muted)
{
    if (RefPtr manager = m_manager.get())
        manager->mutedChanged(m_contextId, muted);
}

void PlaybackSessionInterfaceContext::isPictureInPictureSupportedChanged(bool supported)
{
    if (RefPtr manager = m_manager.get())
        manager->isPictureInPictureSupportedChanged(m_contextId, supported);
}

void PlaybackSessionInterfaceContext::volumeChanged(double volume)
{
    if (RefPtr manager = m_manager.get())
        manager->volumeChanged(m_contextId, volume);
}

void PlaybackSessionInterfaceContext::isInWindowFullscreenActiveChanged(bool isInWindow)
{
    if (RefPtr manager = m_manager.get())
        manager->isInWindowFullscreenActiveChanged(m_contextId, isInWindow);
}

void PlaybackSessionInterfaceContext::immersiveVideoMetadataChanged(const std::optional<WebCore::ImmersiveVideoMetadata>& metadata)
{
    if (RefPtr manager = m_manager.get())
        manager->immersiveVideoMetadataChanged(m_contextId, metadata);
}

#pragma mark - PlaybackSessionManager

Ref<PlaybackSessionManager> PlaybackSessionManager::create(WebPage& page)
{
    return adoptRef(*new PlaybackSessionManager(page));
}

PlaybackSessionManager::PlaybackSessionManager(WebPage& page)
    : m_page(&page)
#if !RELEASE_LOG_DISABLED
    , m_logger(page.logger())
    , m_logIdentifier(page.logIdentifier())
#endif
#if ENABLE(IMAGE_ANALYSIS)
    , m_textRecognitionRequest(makeUniqueRef<TextRecognitionRequest>(page, *this))
#endif
{
    ALWAYS_LOG(LOGIDENTIFIER);
    WebProcess::singleton().addMessageReceiver(Messages::PlaybackSessionManager::messageReceiverName(), page.identifier(), *this);
}

PlaybackSessionManager::~PlaybackSessionManager()
{
    ALWAYS_LOG(LOGIDENTIFIER);
    for (auto [model, interface] : m_contextMap.values()) {
        model->removeClient(interface);
        model->setMediaElement(nullptr);

        interface->invalidate();
    }

    m_contextMap.clear();
    m_mediaElements.clear();
    m_clientCounts.clear();

    if (m_page)
        WebProcess::singleton().removeMessageReceiver(Messages::PlaybackSessionManager::messageReceiverName(), m_page->identifier());
}

void PlaybackSessionManager::invalidate()
{
    ALWAYS_LOG(LOGIDENTIFIER);
    ASSERT(m_page);
    WebProcess::singleton().removeMessageReceiver(Messages::PlaybackSessionManager::messageReceiverName(), m_page->identifier());
    m_page = nullptr;
}

PlaybackSessionManager::ModelInterfaceTuple PlaybackSessionManager::createModelAndInterface(WebCore::HTMLMediaElementIdentifier contextId)
{
    auto model = PlaybackSessionModelMediaElement::create();
    auto interface = PlaybackSessionInterfaceContext::create(*this, contextId);
    model->addClient(interface.get());

    return std::make_tuple(WTF::move(model), WTF::move(interface));
}

const PlaybackSessionManager::ModelInterfaceTuple& PlaybackSessionManager::ensureModelAndInterface(WebCore::HTMLMediaElementIdentifier contextId) LIFETIME_BOUND
{
    return m_contextMap.ensure(contextId, [&] {
        return createModelAndInterface(contextId);
    }).iterator->value;
}

Ref<WebCore::PlaybackSessionModelMediaElement> PlaybackSessionManager::ensureModel(WebCore::HTMLMediaElementIdentifier contextId)
{
    return std::get<0>(ensureModelAndInterface(contextId));
}

Ref<PlaybackSessionInterfaceContext> PlaybackSessionManager::ensureInterface(WebCore::HTMLMediaElementIdentifier contextId)
{
    return std::get<1>(ensureModelAndInterface(contextId));
}

void PlaybackSessionManager::removeContext(WebCore::HTMLMediaElementIdentifier contextId)
{
    auto modelAndInterface = m_contextMap.takeOptional(contextId);
    if (!modelAndInterface)
        return;
    auto [model, interface] = WTF::move(*modelAndInterface);

    model->removeClient(interface);
    interface->invalidate();

    auto* mediaElement = model->mediaElement();
    ASSERT(mediaElement);
    if (!mediaElement)
        return;

    model->setMediaElement(nullptr);
    m_mediaElements.remove(*mediaElement);
}

void PlaybackSessionManager::addClientForContext(WebCore::HTMLMediaElementIdentifier contextId)
{
    m_clientCounts.add(contextId);
}

void PlaybackSessionManager::removeClientForContext(WebCore::HTMLMediaElementIdentifier contextId)
{
    ASSERT(m_clientCounts.contains(contextId));
    if (m_clientCounts.remove(contextId))
        removeContext(contextId);
}

void PlaybackSessionManager::setUpPlaybackControlsManager(WebCore::HTMLMediaElement& mediaElement)
{
    auto contextId = mediaElement.identifier();
    auto result = m_mediaElements.add(mediaElement);
    if (result.isNewEntry) {
        ensureModel(contextId)->setMediaElement(&mediaElement);
#if !RELEASE_LOG_DISABLED
        sendLogIdentifierForMediaElement(mediaElement);
#endif
    }

    if (m_controlsManagerContextId == contextId)
        return;

    Ref page = *m_page;
    if (auto previousContextId = std::exchange(m_controlsManagerContextId, contextId)) {
        if (mediaElement.document().quirks().needsNowPlayingFullscreenSwapQuirk()) {
            auto* previousElement = dynamicDowncast<HTMLVideoElement>(mediaElementWithContextId(*previousContextId));
            if (auto* videoElement = dynamicDowncast<HTMLVideoElement>(mediaElement); videoElement && previousElement
                && previousElement->fullscreenMode() != HTMLMediaElement::VideoFullscreenModeNone) {
                protect(page->videoPresentationManager())->swapFullscreenModes(*videoElement, *previousElement);

                page->send(Messages::PlaybackSessionManagerProxy::SwapFullscreenModes(contextId, *previousContextId));

                ensureModel(*previousContextId)->updateAll();
                ensureModel(contextId)->updateAll();
            }
        }
        removeClientForContext(*previousContextId);
    }

    addClientForContext(*m_controlsManagerContextId);

    page->videoControlsManagerDidChange();
    page->send(Messages::PlaybackSessionManagerProxy::SetUpPlaybackControlsManagerWithID(*m_controlsManagerContextId, mediaElement.isVideo()));
#if HAVE(PIP_SKIP_PREROLL) || ENABLE(MEDIA_SESSION_CALL_TO_ACTION)
    setMediaSessionAndRegisterAsObserver();
#endif
}

void PlaybackSessionManager::clearPlaybackControlsManager()
{
    if (!m_controlsManagerContextId)
        return;

    removeClientForContext(*m_controlsManagerContextId);
    m_controlsManagerContextId = std::nullopt;

    Ref page = *m_page;
    page->videoControlsManagerDidChange();
    page->send(Messages::PlaybackSessionManagerProxy::ClearPlaybackControlsManager());
}

void PlaybackSessionManager::didRestoreFromBackForwardCache()
{
    // After a process swap back to this page, the UI process has a new proxy with none of this state.
    for (auto& [contextId, modelAndInterface] : copyToVector(m_contextMap)) {
        Ref model = std::get<0>(modelAndInterface);
#if !RELEASE_LOG_DISABLED
        m_page->send(Messages::PlaybackSessionManagerProxy::SetLogIdentifier(contextId, static_cast<PlaybackSessionModel&>(model.get()).logIdentifier()));
#endif
        model->updateAll();
    }
}

void PlaybackSessionManager::mediaEngineChanged(HTMLMediaElement& mediaElement)
{
#if ENABLE(LINEAR_MEDIA_PLAYER)
    RefPtr player = mediaElement.player();
    bool supportsLinearMediaPlayer = player && player->supportsLinearMediaPlayer();
    Ref { *m_page }->send(Messages::PlaybackSessionManagerProxy::SupportsLinearMediaPlayerChanged(mediaElement.identifier(), supportsLinearMediaPlayer));
#else
    UNUSED_PARAM(mediaElement);
#endif

    // FIXME: mediaEngineChanged is called whenever an HTMLMediaElement's media engine changes, but
    // that element's identifier may not match m_controlsManagerContextId. That means that (a) the
    // current playback controls element's PlaybackSessionModel is notified whenever *any* element
    // changes its media engine, and (b) mediaElement's PlaybackSessionModel is *never* notified if
    // it's not the current playback controls element.

    if (!m_controlsManagerContextId)
        return;

    auto modelAndInterface = m_contextMap.getOptional(*m_controlsManagerContextId);
    if (!modelAndInterface)
        return;

    Ref { std::get<0>(*modelAndInterface) }->mediaEngineChanged();
}

WebCore::HTMLMediaElementIdentifier PlaybackSessionManager::contextIdForMediaElement(WebCore::HTMLMediaElement& mediaElement)
{
    auto contextId = mediaElement.identifier();
    ensureModel(contextId)->setMediaElement(&mediaElement);
    return contextId;
}

WebCore::HTMLMediaElement* PlaybackSessionManager::mediaElementWithContextId(WebCore::HTMLMediaElementIdentifier contextId) const
{
    auto iter = m_contextMap.find(contextId);
    if (iter == m_contextMap.end())
        return nullptr;

    return std::get<0>(iter->value)->mediaElement();
}

WebCore::HTMLMediaElement* PlaybackSessionManager::currentPlaybackControlsElement() const
{
    if (m_controlsManagerContextId)
        return mediaElementWithContextId(*m_controlsManagerContextId);
    return nullptr;
}

#pragma mark Interface to PlaybackSessionInterfaceContext:

void PlaybackSessionManager::durationChanged(WebCore::HTMLMediaElementIdentifier contextId, double duration)
{
    m_page->send(Messages::PlaybackSessionManagerProxy::DurationChanged(contextId, duration));
}

void PlaybackSessionManager::currentTimeChanged(WebCore::HTMLMediaElementIdentifier contextId, double currentTime, double anchorTime)
{
    m_page->send(Messages::PlaybackSessionManagerProxy::CurrentTimeChanged(contextId, currentTime, anchorTime));
#if ENABLE(IMAGE_ANALYSIS)
    m_textRecognitionRequest->requestTextRecognitionFor(contextId);
#endif
}

void PlaybackSessionManager::bufferedTimeChanged(WebCore::HTMLMediaElementIdentifier contextId, double bufferedTime)
{
    m_page->send(Messages::PlaybackSessionManagerProxy::BufferedTimeChanged(contextId, bufferedTime));
}

void PlaybackSessionManager::playbackStartedTimeChanged(WebCore::HTMLMediaElementIdentifier contextId, double playbackStartedTime)
{
    m_page->send(Messages::PlaybackSessionManagerProxy::PlaybackStartedTimeChanged(contextId, playbackStartedTime));
}

void PlaybackSessionManager::rateChanged(WebCore::HTMLMediaElementIdentifier contextId, OptionSet<PlaybackSessionModel::PlaybackState> playbackState, double playbackRate, double defaultPlaybackRate)
{
    m_page->send(Messages::PlaybackSessionManagerProxy::RateChanged(contextId, playbackState, playbackRate, defaultPlaybackRate));
#if ENABLE(IMAGE_ANALYSIS)
    m_textRecognitionRequest->requestTextRecognitionFor(contextId);
#endif
}

#if ENABLE(IMAGE_ANALYSIS)
void PlaybackSessionManager::cancelTextRecognition()
{
    m_textRecognitionRequest->cancel();
}
#endif

void PlaybackSessionManager::seekableRangesChanged(WebCore::HTMLMediaElementIdentifier contextId, const WebCore::PlatformTimeRanges& timeRanges, double lastModifiedTime, double liveUpdateInterval)
{
    m_page->send(Messages::PlaybackSessionManagerProxy::SeekableRangesVectorChanged(contextId, timeRanges, lastModifiedTime, liveUpdateInterval));
}

void PlaybackSessionManager::canPlayFastReverseChanged(WebCore::HTMLMediaElementIdentifier contextId, bool value)
{
    m_page->send(Messages::PlaybackSessionManagerProxy::CanPlayFastReverseChanged(contextId, value));
}

void PlaybackSessionManager::audioMediaSelectionOptionsChanged(WebCore::HTMLMediaElementIdentifier contextId, const Vector<MediaSelectionOption>& options, uint64_t selectedIndex)
{
    m_page->send(Messages::PlaybackSessionManagerProxy::AudioMediaSelectionOptionsChanged(contextId, options, selectedIndex));
}

void PlaybackSessionManager::legibleMediaSelectionOptionsChanged(WebCore::HTMLMediaElementIdentifier contextId, const Vector<MediaSelectionOption>& options, uint64_t selectedIndex)
{
    m_page->send(Messages::PlaybackSessionManagerProxy::LegibleMediaSelectionOptionsChanged(contextId, options, selectedIndex));
}

void PlaybackSessionManager::externalPlaybackChanged(WebCore::HTMLMediaElementIdentifier contextId, bool enabled, PlaybackSessionModel::ExternalPlaybackTargetType targetType, const String& localizedDeviceName, const String& localizedRouteName)
{
    m_page->send(Messages::PlaybackSessionManagerProxy::ExternalPlaybackPropertiesChanged(contextId, enabled, targetType, localizedDeviceName, localizedRouteName));
}

void PlaybackSessionManager::audioMediaSelectionIndexChanged(WebCore::HTMLMediaElementIdentifier contextId, uint64_t selectedIndex)
{
    m_page->send(Messages::PlaybackSessionManagerProxy::AudioMediaSelectionIndexChanged(contextId, selectedIndex));
}

void PlaybackSessionManager::legibleMediaSelectionIndexChanged(WebCore::HTMLMediaElementIdentifier contextId, uint64_t selectedIndex)
{
    m_page->send(Messages::PlaybackSessionManagerProxy::LegibleMediaSelectionIndexChanged(contextId, selectedIndex));
}

void PlaybackSessionManager::wirelessVideoPlaybackDisabledChanged(WebCore::HTMLMediaElementIdentifier contextId, bool disabled)
{
    m_page->send(Messages::PlaybackSessionManagerProxy::WirelessVideoPlaybackDisabledChanged(contextId, disabled));
}

void PlaybackSessionManager::mutedChanged(WebCore::HTMLMediaElementIdentifier contextId, bool muted)
{
    m_page->send(Messages::PlaybackSessionManagerProxy::MutedChanged(contextId, muted));
}

void PlaybackSessionManager::volumeChanged(WebCore::HTMLMediaElementIdentifier contextId, double volume)
{
    m_page->send(Messages::PlaybackSessionManagerProxy::VolumeChanged(contextId, volume));
}

void PlaybackSessionManager::isPictureInPictureSupportedChanged(WebCore::HTMLMediaElementIdentifier contextId, bool supported)
{
    m_page->send(Messages::PlaybackSessionManagerProxy::PictureInPictureSupportedChanged(contextId, supported));
}

void PlaybackSessionManager::isInWindowFullscreenActiveChanged(WebCore::HTMLMediaElementIdentifier contextId, bool inWindow)
{
    m_page->send(Messages::PlaybackSessionManagerProxy::IsInWindowFullscreenActiveChanged(contextId, inWindow));
}

void PlaybackSessionManager::immersiveVideoMetadataChanged(WebCore::HTMLMediaElementIdentifier contextId, const std::optional<WebCore::ImmersiveVideoMetadata>& metadata)
{
    m_page->send(Messages::PlaybackSessionManagerProxy::ImmersiveVideoMetadataChanged(contextId, metadata));
}

#pragma mark Messages from PlaybackSessionManagerProxy:

void PlaybackSessionManager::play(WebCore::HTMLMediaElementIdentifier contextId)
{
    UserGestureIndicator indicator(IsProcessingUserGesture::Yes);
    ensureModel(contextId)->play();
}

void PlaybackSessionManager::pause(WebCore::HTMLMediaElementIdentifier contextId)
{
    UserGestureIndicator indicator(IsProcessingUserGesture::Yes);
    ensureModel(contextId)->pause();
}

void PlaybackSessionManager::togglePlayState(WebCore::HTMLMediaElementIdentifier contextId)
{
    UserGestureIndicator indicator(IsProcessingUserGesture::Yes);
    ensureModel(contextId)->togglePlayState();
}

void PlaybackSessionManager::beginScrubbing(WebCore::HTMLMediaElementIdentifier contextId)
{
    UserGestureIndicator indicator(IsProcessingUserGesture::Yes);
    ensureModel(contextId)->beginScrubbing();
}

void PlaybackSessionManager::endScrubbing(WebCore::HTMLMediaElementIdentifier contextId)
{
    UserGestureIndicator indicator(IsProcessingUserGesture::Yes);
    ensureModel(contextId)->endScrubbing();
}

void PlaybackSessionManager::seekToTime(WebCore::HTMLMediaElementIdentifier contextId, double time, double toleranceBefore, double toleranceAfter)
{
    UserGestureIndicator indicator(IsProcessingUserGesture::Yes);
    ensureModel(contextId)->seekToTime(time, toleranceBefore, toleranceAfter);
}

void PlaybackSessionManager::fastSeek(WebCore::HTMLMediaElementIdentifier contextId, double time)
{
    UserGestureIndicator indicator(IsProcessingUserGesture::Yes);
    ensureModel(contextId)->fastSeek(time);
}

void PlaybackSessionManager::beginScanningForward(WebCore::HTMLMediaElementIdentifier contextId)
{
    UserGestureIndicator indicator(IsProcessingUserGesture::Yes);
    ensureModel(contextId)->beginScanningForward();
}

void PlaybackSessionManager::beginScanningBackward(WebCore::HTMLMediaElementIdentifier contextId)
{
    UserGestureIndicator indicator(IsProcessingUserGesture::Yes);
    ensureModel(contextId)->beginScanningBackward();
}

void PlaybackSessionManager::endScanning(WebCore::HTMLMediaElementIdentifier contextId)
{
    UserGestureIndicator indicator(IsProcessingUserGesture::Yes);
    ensureModel(contextId)->endScanning();
}

void PlaybackSessionManager::setDefaultPlaybackRate(WebCore::HTMLMediaElementIdentifier contextId, float defaultPlaybackRate)
{
    UserGestureIndicator indicator(IsProcessingUserGesture::Yes);
    ensureModel(contextId)->setDefaultPlaybackRate(defaultPlaybackRate);
}

void PlaybackSessionManager::setPlaybackRate(WebCore::HTMLMediaElementIdentifier contextId, float playbackRate)
{
    UserGestureIndicator indicator(IsProcessingUserGesture::Yes);
    ensureModel(contextId)->setPlaybackRate(playbackRate);
}

void PlaybackSessionManager::selectAudioMediaOption(WebCore::HTMLMediaElementIdentifier contextId, uint64_t index)
{
    UserGestureIndicator indicator(IsProcessingUserGesture::Yes);
    ensureModel(contextId)->selectAudioMediaOption(index);
}

void PlaybackSessionManager::selectLegibleMediaOption(WebCore::HTMLMediaElementIdentifier contextId, uint64_t index)
{
    UserGestureIndicator indicator(IsProcessingUserGesture::Yes);
    Ref model = ensureModel(contextId);
    model->selectLegibleMediaOption(index);

    // Selecting a text track may not result in a call to legibleMediaSelectionIndexChanged(), so just
    // artificially trigger it here:
    legibleMediaSelectionIndexChanged(contextId, model->legibleMediaSelectedIndex());
}

#if HAVE(PIP_SKIP_PREROLL) || ENABLE(MEDIA_SESSION_CALL_TO_ACTION)
void PlaybackSessionManager::setMediaSessionAndRegisterAsObserver()
{
    if (!m_controlsManagerContextId) {
        m_mediaSession = nullptr;
        return;
    }

    Ref model = ensureModel(*m_controlsManagerContextId);
    auto* mediaElement = model->mediaElement();
    if (!mediaElement) {
        m_mediaSession = nullptr;
        return;
    }

    RefPtr window = mediaElement->document().window();
    if (!window) {
        m_mediaSession = nullptr;
        return;
    }

    auto mediaSession = NavigatorMediaSession::mediaSessionIfExists(protect(window->navigator()).get());
    if (!mediaSession) {
        m_mediaSession = nullptr;
        return;
    }

    if (mediaSession.get() != m_mediaSession.get()) {
        m_mediaSession = mediaSession;
        mediaSession->addObserver(*this);
        actionHandlersChanged();
    }
}

void PlaybackSessionManager::actionHandlersChanged()
{
    if (!m_mediaSession)
        return;

    if (!m_controlsManagerContextId)
        return;

#if HAVE(PIP_SKIP_PREROLL)
    bool skipAdHasHandler = m_mediaSession->hasActionHandler(MediaSessionAction::Skipad);

    bool skipAdIsDisabledQuirk = false;
    if (auto* document = m_mediaSession->document(); document && document->quirks().shouldDisableAdSkippingInPip())
        skipAdIsDisabledQuirk = true;

    if (RefPtr page = m_page.get(); page && !skipAdIsDisabledQuirk)
        page->send(Messages::PlaybackSessionManagerProxy::CanSkipAdChanged(*m_controlsManagerContextId, skipAdHasHandler));
#endif

#if ENABLE(MEDIA_SESSION_CALL_TO_ACTION)
    std::optional<CallToActionLabel> callToActionLabel;
    if (m_mediaSession->hasActionHandler(MediaSessionAction::CallToAction))
        callToActionLabel = m_mediaSession->callToActionLabel();

    ALWAYS_LOG(LOGIDENTIFIER, "label: ", callToActionLabel);
    if (RefPtr page = m_page)
        page->send(Messages::PlaybackSessionManagerProxy::CallToActionChanged(*m_controlsManagerContextId, callToActionLabel));
#endif
}
#endif // HAVE(PIP_SKIP_PREROLL) || ENABLE(MEDIA_SESSION_CALL_TO_ACTION)

#if HAVE(PIP_SKIP_PREROLL)
void PlaybackSessionManager::skipAd(WebCore::HTMLMediaElementIdentifier contextId)
{
    RefPtr mediaSession = m_mediaSession;
    if (!mediaSession)
        return;

    mediaSession->callActionHandler({ .action = MediaSessionAction::Skipad });
}
#endif

#if ENABLE(MEDIA_SESSION_CALL_TO_ACTION)
void PlaybackSessionManager::triggerCallToAction(WebCore::HTMLMediaElementIdentifier contextId)
{
    ALWAYS_LOG(LOGIDENTIFIER);
    RefPtr mediaSession = m_mediaSession;
    if (!mediaSession)
        return;

    mediaSession->callActionHandler({ .action = MediaSessionAction::CallToAction });
}
#endif

void PlaybackSessionManager::handleControlledElementIDRequest(WebCore::HTMLMediaElementIdentifier contextId)
{
    Ref model = ensureModel(contextId);
    if (auto* element = model->mediaElement())
        m_page->send(Messages::PlaybackSessionManagerProxy::HandleControlledElementIDResponse(contextId, element->getIdAttribute()));
}

void PlaybackSessionManager::togglePictureInPicture(WebCore::HTMLMediaElementIdentifier contextId)
{
    UserGestureIndicator indicator(IsProcessingUserGesture::Yes);
    ensureModel(contextId)->togglePictureInPicture();
}

void PlaybackSessionManager::enterFullscreen(WebCore::HTMLMediaElementIdentifier contextId)
{
    ensureModel(contextId)->enterFullscreen();
}

void PlaybackSessionManager::setPlayerIdentifierForVideoElement(WebCore::HTMLMediaElementIdentifier contextId)
{
    ensureModel(contextId)->setPlayerIdentifierForVideoElement();
}

void PlaybackSessionManager::exitFullscreen(WebCore::HTMLMediaElementIdentifier contextId)
{
    ensureModel(contextId)->exitFullscreen();
}

void PlaybackSessionManager::enterInWindow(WebCore::HTMLMediaElementIdentifier contextId)
{
    ensureModel(contextId)->enterInWindowFullscreen();
}

void PlaybackSessionManager::exitInWindow(WebCore::HTMLMediaElementIdentifier contextId)
{
    ensureModel(contextId)->exitInWindowFullscreen();
}

void PlaybackSessionManager::toggleMuted(WebCore::HTMLMediaElementIdentifier contextId)
{
    UserGestureIndicator indicator(IsProcessingUserGesture::Yes);
    ensureModel(contextId)->toggleMuted();
}

void PlaybackSessionManager::setMuted(WebCore::HTMLMediaElementIdentifier contextId, bool muted)
{
    UserGestureIndicator indicator(IsProcessingUserGesture::Yes);
    ensureModel(contextId)->setMuted(muted);
}

void PlaybackSessionManager::setVolume(WebCore::HTMLMediaElementIdentifier contextId, double volume)
{
    UserGestureIndicator indicator(IsProcessingUserGesture::Yes);
    ensureModel(contextId)->setVolume(volume);
}

void PlaybackSessionManager::setPlayingOnSecondScreen(WebCore::HTMLMediaElementIdentifier contextId, bool value)
{
    UserGestureIndicator indicator(IsProcessingUserGesture::Yes);
    ensureModel(contextId)->setPlayingOnSecondScreen(value);
}

void PlaybackSessionManager::sendRemoteCommand(WebCore::HTMLMediaElementIdentifier contextId, WebCore::PlatformMediaSession::RemoteControlCommandType command, const WebCore::PlatformMediaSession::RemoteCommandArgument& argument)
{
    UserGestureIndicator indicator(IsProcessingUserGesture::Yes);
    ensureModel(contextId)->sendRemoteCommand(command, argument);
}

void PlaybackSessionManager::setSoundStageSize(WebCore::HTMLMediaElementIdentifier contextId, WebCore::AudioSessionSoundStageSize size)
{
    ensureModel(contextId)->setSoundStageSize(size);
    auto maxSize = size;
    forEachModel([&] (auto& model) {
        if (model.soundStageSize() > maxSize)
            maxSize = model.soundStageSize();
    });
    AudioSession::singleton().setSoundStageSize(maxSize);
}

#if HAVE(SPATIAL_TRACKING_LABEL)
void PlaybackSessionManager::setSpatialTrackingLabel(WebCore::HTMLMediaElementIdentifier contextId, const String& label)
{
    ensureModel(contextId)->setSpatialTrackingLabel(label);
}
#endif

void PlaybackSessionManager::forEachModel(NOESCAPE const Function<void(PlaybackSessionModel&)>& callback)
{
    for (auto [model, interface] : m_contextMap.values()) {
        UNUSED_PARAM(interface);
        callback(model);
    }
}

#if !RELEASE_LOG_DISABLED
void PlaybackSessionManager::sendLogIdentifierForMediaElement(HTMLMediaElement& mediaElement)
{
    auto contextId = contextIdForMediaElement(mediaElement);
    m_page->send(Messages::PlaybackSessionManagerProxy::SetLogIdentifier(contextId, reinterpret_cast<uint64_t>(mediaElement.logIdentifier())));
}

WTFLogChannel& PlaybackSessionManager::logChannel() const
{
    return WebKit2LogFullscreen;
}
#endif

} // namespace WebKit

#endif // PLATFORM(IOS_FAMILY) || (PLATFORM(MAC) && ENABLE(VIDEO_PRESENTATION_MODE))
