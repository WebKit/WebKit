/*
 * Copyright (C) 2014-2024 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#import "config.h"
#import "PlaybackSessionInterfaceCocoa.h"

#if PLATFORM(COCOA) && HAVE(AVKIT)

#import "Logging.h"
#import "MediaSelectionOption.h"
#import "PlaybackSessionModel.h"
#import "TimeRanges.h"
#import "VideoPresentationInterfaceCocoa.h"
#import <AVFoundation/AVTime.h>
#import <wtf/LoggerHelper.h>
#import <wtf/RetainPtr.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/text/CString.h>
#import <wtf/text/WTFString.h>

#import <pal/cf/CoreMediaSoftLink.h>
#import <pal/cocoa/AVFoundationSoftLink.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(PlaybackSessionInterfaceCocoa);

PlaybackSessionInterfaceCocoa::PlaybackSessionInterfaceCocoa(PlaybackSessionModel& model)
    : m_playbackSessionModel(&model)
{
    model.addClient(*this);
}

PlaybackSessionInterfaceCocoa::~PlaybackSessionInterfaceCocoa()
{
    ASSERT(isMainThread());
}

void PlaybackSessionInterfaceCocoa::initialize()
{
    CheckedRef model = *m_playbackSessionModel;

    durationChanged(model->duration());
    currentTimeChanged(model->currentTime(), [[NSProcessInfo processInfo] systemUptime]);
    bufferedTimeChanged(model->bufferedTime());
    OptionSet<PlaybackSessionModel::PlaybackState> playbackState;
    if (model->isPlaying())
        playbackState.add(PlaybackSessionModel::PlaybackState::Playing);
    if (model->isStalled())
        playbackState.add(PlaybackSessionModel::PlaybackState::Stalled);
    rateChanged(playbackState, model->playbackRate(), model->defaultPlaybackRate());
    seekableRangesChanged(model->seekableRanges(), model->seekableTimeRangesLastModifiedTime(), model->liveUpdateInterval());
    canPlayFastReverseChanged(model->canPlayFastReverse());
    audioMediaSelectionOptionsChanged(model->audioMediaSelectionOptions(), model->audioMediaSelectedIndex());
    legibleMediaSelectionOptionsChanged(model->legibleMediaSelectionOptions(), model->legibleMediaSelectedIndex());
    externalPlaybackChanged(model->externalPlaybackEnabled(), model->externalPlaybackTargetType(), model->externalPlaybackLocalizedDeviceName(), model->externalPlaybackLocalizedRouteName());
    wirelessVideoPlaybackDisabledChanged(model->wirelessVideoPlaybackDisabled());
}

void PlaybackSessionInterfaceCocoa::invalidate()
{
    if (!m_playbackSessionModel)
        return;
    protect(m_playbackSessionModel)->removeClient(*this);
    m_playbackSessionModel = nullptr;
}

PlaybackSessionModel* PlaybackSessionInterfaceCocoa::playbackSessionModel() const
{
    return m_playbackSessionModel.get();
}

void PlaybackSessionInterfaceCocoa::modelDestroyed()
{
    RELEASE_ASSERT(isMainThread());
    invalidate();
    ASSERT(!m_playbackSessionModel);
}

std::optional<MediaPlayerIdentifier> PlaybackSessionInterfaceCocoa::playerIdentifier() const
{
    return m_playerIdentifier;
}

void PlaybackSessionInterfaceCocoa::setPlayerIdentifier(std::optional<MediaPlayerIdentifier> identifier)
{
    m_playerIdentifier = WTF::move(identifier);
}

bool PlaybackSessionInterfaceCocoa::isInWindowFullscreenActive() const
{
    CheckedPtr model = playbackSessionModel();
    return model && model->isInWindowFullscreenActive();
}

void PlaybackSessionInterfaceCocoa::enterInWindowFullscreen()
{
    if (CheckedPtr model = playbackSessionModel())
        model->enterInWindowFullscreen();
}

void PlaybackSessionInterfaceCocoa::exitInWindowFullscreen()
{
    if (CheckedPtr model = playbackSessionModel())
        model->exitInWindowFullscreen();
}

void PlaybackSessionInterfaceCocoa::setVideoPresentationInterface(VideoPresentationInterfaceCocoa& videoPresentationInterface)
{
    m_videoPresentationInterface = videoPresentationInterface;
}

void PlaybackSessionInterfaceCocoa::startObservingNowPlayingMetadata()
{
}

void PlaybackSessionInterfaceCocoa::stopObservingNowPlayingMetadata()
{
}

#if HAVE(AVEXPERIENCECONTROLLER)
WKAVContentSource *PlaybackSessionInterfaceCocoa::contentSource() const
{
    return nullptr;
}
#endif

#if !RELEASE_LOG_DISABLED
uint64_t PlaybackSessionInterfaceCocoa::logIdentifier() const
{
    return m_playbackSessionModel ? protect(m_playbackSessionModel)->logIdentifier() : 0;
}

const Logger* PlaybackSessionInterfaceCocoa::loggerPtr() const
{
    return m_playbackSessionModel ? protect(m_playbackSessionModel)->loggerPtr() : nullptr;
}

WTFLogChannel& PlaybackSessionInterfaceCocoa::logChannel() const
{
    return LogMedia;
}
#endif

} // namespace WebCore

#endif // PLATFORM(COCOA) && HAVE(AVKIT)
