/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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
#import "PlaybackSessionInterfaceSwiftMedia.h"

#if HAVE(SWIFT_MEDIA_FRAMEWORK)

#import "WebKit-Swift.h"
#import "WebPlaybackSessionTypes.h"
#import <WebCore/Image.h>
#import <WebCore/MediaSelectionOption.h>
#import <WebCore/NativeImageCocoa.h>
#import <WebCore/NowPlayingInfo.h>
#import <WebCore/NowPlayingMetadataObserver.h>
#import <WebCore/TimeRanges.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/cocoa/TypeCastsCocoa.h>

#import <pal/cf/CoreMediaSoftLink.h>

namespace WebKit {

WTF_MAKE_TZONE_ALLOCATED_IMPL(PlaybackSessionInterfaceSwiftMedia);

WeakPlaybackSessionInterface::WeakPlaybackSessionInterface(PlaybackSessionInterfaceSwiftMedia& interface)
    : m_interface { interface }
{
}

PlaybackSessionInterfaceSwiftMedia* WeakPlaybackSessionInterface::get() const
{
    return m_interface.get();
}

Ref<PlaybackSessionInterfaceSwiftMedia> PlaybackSessionInterfaceSwiftMedia::create(WebCore::PlaybackSessionModel& model)
{
    Ref interface = adoptRef(*new PlaybackSessionInterfaceSwiftMedia(model));
    interface->initialize();
    return interface;
}

static Ref<WebCore::NowPlayingMetadataObserver> nowPlayingMetadataObserver(PlaybackSessionInterfaceSwiftMedia& interface)
{
    return WebCore::NowPlayingMetadataObserver::create({
        [weakInterface = WeakPtr { interface }](auto& metadata) {
            assertIsMainThread();
            if (RefPtr interface = weakInterface)
                interface->nowPlayingMetadataChanged(metadata);
        }
    });
}

static RetainPtr<CMTimebaseRef> createPlayheadTimebase()
{
    CMTimebaseRef timebase = nullptr;
    PAL::CMTimebaseCreateWithSourceClock(kCFAllocatorDefault, PAL::CMClockGetHostTimeClock(), &timebase);
    // With the host time clock, creation fails only when allocation does.
    RELEASE_ASSERT(timebase);
    return adoptCF(timebase);
}

static UniqueRef<WebPlaybackSession> createWebPlaybackSession(PlaybackSessionInterfaceSwiftMedia& interface)
{
    RetainPtr timebase = createPlayheadTimebase();
    auto session = WebPlaybackSession::init(WeakPlaybackSessionInterface { interface }, timebase.get());
    return makeUniqueRefWithoutFastMallocCheck<WebPlaybackSession>(session);
}

PlaybackSessionInterfaceSwiftMedia::PlaybackSessionInterfaceSwiftMedia(WebCore::PlaybackSessionModel& model)
    : PlaybackSessionInterfaceCocoa { model }
    , m_session { createWebPlaybackSession(*this) }
    , m_nowPlayingMetadataObserver { nowPlayingMetadataObserver(*this) }
{
}

PlaybackSessionInterfaceSwiftMedia::~PlaybackSessionInterfaceSwiftMedia()
{
    invalidate();
}

void PlaybackSessionInterfaceSwiftMedia::invalidate()
{
    assertIsMainThread();
    playbackSession().invalidate();
    PlaybackSessionInterfaceCocoa::invalidate();
}

WebPlaybackSessionState PlaybackSessionInterfaceSwiftMedia::stateForTesting() const
{
    return playbackSession().stateForTesting();
}

void PlaybackSessionInterfaceSwiftMedia::play()
{
    if (CheckedPtr model = playbackSessionModel())
        model->play();
}

void PlaybackSessionInterfaceSwiftMedia::pause()
{
    if (CheckedPtr model = playbackSessionModel())
        model->pause();
}

void PlaybackSessionInterfaceSwiftMedia::setPlaybackRate(double rate)
{
    if (CheckedPtr model = playbackSessionModel())
        model->setPlaybackRate(rate);
}

void PlaybackSessionInterfaceSwiftMedia::seekToTime(double time)
{
    if (CheckedPtr model = playbackSessionModel())
        model->seekToTime(time);
}

void PlaybackSessionInterfaceSwiftMedia::fastSeekToTime(double time)
{
    if (CheckedPtr model = playbackSessionModel())
        model->fastSeek(time);
}

void PlaybackSessionInterfaceSwiftMedia::beginScrubbing()
{
    if (CheckedPtr model = playbackSessionModel())
        model->beginScrubbing();
}

void PlaybackSessionInterfaceSwiftMedia::endScrubbing()
{
    if (CheckedPtr model = playbackSessionModel())
        model->endScrubbing();
}

void PlaybackSessionInterfaceSwiftMedia::beginScanningForward()
{
    if (CheckedPtr model = playbackSessionModel())
        model->beginScanningForward();
}

void PlaybackSessionInterfaceSwiftMedia::beginScanningBackward()
{
    if (CheckedPtr model = playbackSessionModel())
        model->beginScanningBackward();
}

void PlaybackSessionInterfaceSwiftMedia::endScanning()
{
    if (CheckedPtr model = playbackSessionModel())
        model->endScanning();
}

void PlaybackSessionInterfaceSwiftMedia::setVolume(double volume)
{
    if (CheckedPtr model = playbackSessionModel())
        model->setVolume(volume);
}

void PlaybackSessionInterfaceSwiftMedia::setMuted(bool muted)
{
    if (CheckedPtr model = playbackSessionModel())
        model->setMuted(muted);
}

void PlaybackSessionInterfaceSwiftMedia::selectAudioMediaOption(uint64_t index)
{
    if (CheckedPtr model = playbackSessionModel())
        model->selectAudioMediaOption(index);
}

void PlaybackSessionInterfaceSwiftMedia::selectLegibleMediaOption(uint64_t index)
{
    if (CheckedPtr model = playbackSessionModel())
        model->selectLegibleMediaOption(index);
}

void PlaybackSessionInterfaceSwiftMedia::skipAd()
{
#if HAVE(PIP_SKIP_PREROLL)
    if (CheckedPtr model = playbackSessionModel())
        model->skipAd();
#endif
}

void PlaybackSessionInterfaceSwiftMedia::durationChanged(double duration)
{
    assertIsMainThread();
    playbackSession().durationChanged(duration);
}

void PlaybackSessionInterfaceSwiftMedia::currentTimeChanged(double currentTime, double anchorTime)
{
    assertIsMainThread();
    playbackSession().currentTimeChanged(currentTime, anchorTime);
}

void PlaybackSessionInterfaceSwiftMedia::rateChanged(OptionSet<WebCore::PlaybackSessionModel::PlaybackState> playbackState, double playbackRate, double)
{
    assertIsMainThread();
    // FIXME: PlaybackModel.State has no counterpart for the default playback rate.
    playbackSession().rateChanged(playbackState.contains(WebCore::PlaybackSessionModel::PlaybackState::Playing), playbackState.contains(WebCore::PlaybackSessionModel::PlaybackState::Stalled), playbackRate);
}

void PlaybackSessionInterfaceSwiftMedia::seekableRangesChanged(const WebCore::PlatformTimeRanges& timeRanges, double, double liveUpdateInterval)
{
    assertIsMainThread();
    WebPlaybackSessionTimeRanges ranges;
    for (auto& range : timeRanges.span())
        ranges.append({ range.start.toDouble(), range.end.toDouble() });
    playbackSession().seekableRangesChanged(ranges, liveUpdateInterval);
}

void PlaybackSessionInterfaceSwiftMedia::canPlayFastReverseChanged(bool canPlayFastReverse)
{
    assertIsMainThread();
    playbackSession().canPlayFastReverseChanged(canPlayFastReverse);
}

static WebPlaybackSessionMediaOptions toMediaOptions(const Vector<WebCore::MediaSelectionOption>& options)
{
    return options.map([](auto& option) {
        return WebPlaybackSessionMediaOption { static_cast<uint8_t>(option.mediaType), static_cast<uint8_t>(option.legibleType), option.languageTag };
    });
}

void PlaybackSessionInterfaceSwiftMedia::audioMediaSelectionOptionsChanged(const Vector<WebCore::MediaSelectionOption>& options, uint64_t selectedIndex)
{
    assertIsMainThread();
    playbackSession().audioOptionsChanged(toMediaOptions(options), selectedIndex);
}

void PlaybackSessionInterfaceSwiftMedia::legibleMediaSelectionOptionsChanged(const Vector<WebCore::MediaSelectionOption>& options, uint64_t selectedIndex)
{
    assertIsMainThread();
    playbackSession().legibleOptionsChanged(toMediaOptions(options), selectedIndex);
}

void PlaybackSessionInterfaceSwiftMedia::audioMediaSelectionIndexChanged(uint64_t selectedIndex)
{
    assertIsMainThread();
    playbackSession().audioSelectionChanged(selectedIndex);
}

void PlaybackSessionInterfaceSwiftMedia::legibleMediaSelectionIndexChanged(uint64_t selectedIndex)
{
    assertIsMainThread();
    playbackSession().legibleSelectionChanged(selectedIndex);
}

void PlaybackSessionInterfaceSwiftMedia::mutedChanged(bool muted)
{
    assertIsMainThread();
    playbackSession().mutedChanged(muted);
}

void PlaybackSessionInterfaceSwiftMedia::volumeChanged(double volume)
{
    assertIsMainThread();
    playbackSession().volumeChanged(volume);
}

#if HAVE(PIP_SKIP_PREROLL)
void PlaybackSessionInterfaceSwiftMedia::canSkipAdChanged(bool canSkipAd)
{
    assertIsMainThread();
    playbackSession().canSkipAdChanged(canSkipAd);
}
#endif

void PlaybackSessionInterfaceSwiftMedia::startObservingNowPlayingMetadata()
{
    if (CheckedPtr model = playbackSessionModel())
        model->addNowPlayingMetadataObserver(m_nowPlayingMetadataObserver);
}

void PlaybackSessionInterfaceSwiftMedia::stopObservingNowPlayingMetadata()
{
    if (CheckedPtr model = playbackSessionModel())
        model->removeNowPlayingMetadataObserver(m_nowPlayingMetadataObserver);
}

void PlaybackSessionInterfaceSwiftMedia::nowPlayingMetadataChanged(const WebCore::NowPlayingMetadata& metadata)
{
    RetainPtr<CFDataRef> artwork;
    if (metadata.artwork) {
        if (RefPtr image = metadata.artwork->image)
            artwork = WebCore::tiffRepresentation(*image);
    }
    playbackSession().metadataChanged(metadata.title, metadata.artist, artwork.get());
}

} // namespace WebKit

#endif // HAVE(SWIFT_MEDIA_FRAMEWORK)
