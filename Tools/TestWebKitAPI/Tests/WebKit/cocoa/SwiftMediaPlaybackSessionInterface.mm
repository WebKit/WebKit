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

#include "config.h"

#if HAVE(SWIFT_MEDIA_FRAMEWORK)

#include "Helpers/Test.h"
#include "PlaybackSessionInterfaceSwiftMedia.h"
#include "WebPlaybackSessionTypes.h"
#include <Foundation/Foundation.h>
#include <WebCore/AudioSession.h>
#include <WebCore/MediaSelectionOption.h>
#include <WebCore/PlatformTimeRanges.h>
#include <WebCore/PlaybackSessionModel.h>
#include <limits>
#include <wtf/CheckedPtr.h>
#include <wtf/MediaTime.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/UniqueRef.h>
#include <wtf/WeakHashSet.h>

namespace TestWebKitAPI {

using WebCore::MediaSelectionOption;

// A PlaybackSessionModel with no media element behind it. The tests set its state and it tells its clients, as PlaybackSessionModelMediaElement does.
class MockPlaybackSessionModel final : public WebCore::PlaybackSessionModel, public CanMakeCheckedPtr<MockPlaybackSessionModel> {
    WTF_MAKE_TZONE_ALLOCATED(MockPlaybackSessionModel);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(MockPlaybackSessionModel);
public:
    uint32_t checkedPtrCount() const final { return CanMakeCheckedPtr::checkedPtrCount(); }
    uint32_t checkedPtrCountWithoutThreadCheck() const final { return CanMakeCheckedPtr::checkedPtrCountWithoutThreadCheck(); }
    void incrementCheckedPtrCount() const final { CanMakeCheckedPtr::incrementCheckedPtrCount(); }
    void decrementCheckedPtrCount() const final { CanMakeCheckedPtr::decrementCheckedPtrCount(); }
    void setDidBeginCheckedPtrDeletion() final { CanMakeCheckedPtr::setDidBeginCheckedPtrDeletion(); }

    ~MockPlaybackSessionModel() final
    {
        forEachClient([](auto& client) { client.modelDestroyed(); });
    }

    void setDuration(double duration)
    {
        m_duration = duration;
        forEachClient([&](auto& client) { client.durationChanged(duration); });
    }

    void setCurrentTime(double currentTime)
    {
        m_currentTime = currentTime;
        forEachClient([&](auto& client) { client.currentTimeChanged(currentTime, [[NSProcessInfo processInfo] systemUptime]); });
    }

    void setPlayback(bool playing, bool stalled, double rate)
    {
        m_playing = playing;
        m_stalled = stalled;
        m_playbackRate = rate;
        forEachClient([&](auto& client) { client.rateChanged(playbackState(), rate, 1); });
    }

    void setSeekableRanges(WebCore::PlatformTimeRanges&& ranges, double liveUpdateInterval)
    {
        m_seekableRanges = WTF::move(ranges);
        m_liveUpdateInterval = liveUpdateInterval;
        forEachClient([&](auto& client) { client.seekableRangesChanged(m_seekableRanges, 0, liveUpdateInterval); });
    }

    void setCanPlayFastReverse(bool canPlayFastReverse)
    {
        m_canPlayFastReverse = canPlayFastReverse;
        forEachClient([&](auto& client) { client.canPlayFastReverseChanged(canPlayFastReverse); });
    }

    void setMuted(bool muted) final
    {
        m_muted = muted;
        forEachClient([&](auto& client) { client.mutedChanged(muted); });
    }

    void setVolume(double volume) final
    {
        m_volume = volume;
        forEachClient([&](auto& client) { client.volumeChanged(volume); });
    }

    void setAudioOptions(Vector<MediaSelectionOption>&& options, uint64_t selectedIndex)
    {
        m_audioOptions = WTF::move(options);
        m_audioIndex = selectedIndex;
        forEachClient([&](auto& client) { client.audioMediaSelectionOptionsChanged(m_audioOptions, selectedIndex); });
    }

    void setLegibleOptions(Vector<MediaSelectionOption>&& options, uint64_t selectedIndex)
    {
        m_legibleOptions = WTF::move(options);
        m_legibleIndex = selectedIndex;
        forEachClient([&](auto& client) { client.legibleMediaSelectionOptionsChanged(m_legibleOptions, selectedIndex); });
    }

    void selectAudioMediaOption(uint64_t index) final
    {
        m_audioIndex = index;
        forEachClient([&](auto& client) { client.audioMediaSelectionIndexChanged(index); });
    }

    void selectLegibleMediaOption(uint64_t index) final
    {
        m_legibleIndex = index;
        forEachClient([&](auto& client) { client.legibleMediaSelectionIndexChanged(index); });
    }

    // PlaybackSessionModel
    void addClient(WebCore::PlaybackSessionModelClient& client) final { m_clients.add(client); }
    void removeClient(WebCore::PlaybackSessionModelClient& client) final { m_clients.remove(client); }
    void play() final { }
    void pause() final { }
    void togglePlayState() final { }
    void beginScrubbing() final { }
    void endScrubbing() final { }
    void seekToTime(double, double, double) final { }
    void fastSeek(double) final { }
    void beginScanningForward() final { }
    void beginScanningBackward() final { }
    void endScanning() final { }
    void setDefaultPlaybackRate(double) final { }
    void setPlaybackRate(double) final { }
    void togglePictureInPicture() final { }
    void enterInWindowFullscreen() final { }
    void exitInWindowFullscreen() final { }
    void setPlayerIdentifierForVideoElement() final { }
    void enterFullscreen() final { }
    void exitFullscreen() final { }
    void toggleMuted() final { }
    void setPlayingOnSecondScreen(bool) final { }
    void setVideoReceiverEndpoint(const WebCore::VideoReceiverEndpoint&) final { }
    void sendRemoteCommand(WebCore::PlatformMediaSession::RemoteControlCommandType, const WebCore::PlatformMediaSession::RemoteCommandArgument&) final { }

    double playbackStartedTime() const final { return 0; }
    double duration() const final { return m_duration; }
    double currentTime() const final { return m_currentTime; }
    double bufferedTime() const final { return m_duration; }
    OptionSet<PlaybackState> playbackState() const final
    {
        OptionSet<PlaybackState> state;
        if (m_playing)
            state.add(PlaybackState::Playing);
        if (m_stalled)
            state.add(PlaybackState::Stalled);
        return state;
    }
    bool isPlaying() const final { return m_playing; }
    bool isStalled() const final { return m_stalled; }
    bool isScrubbing() const final { return false; }
    double defaultPlaybackRate() const final { return 1; }
    double playbackRate() const final { return m_playbackRate; }
    WebCore::PlatformTimeRanges seekableRanges() const final { return m_seekableRanges; }
    double seekableTimeRangesLastModifiedTime() const final { return 0; }
    double liveUpdateInterval() const final { return m_liveUpdateInterval; }
    bool canPlayFastReverse() const final { return m_canPlayFastReverse; }
    Vector<MediaSelectionOption> audioMediaSelectionOptions() const final { return m_audioOptions; }
    uint64_t audioMediaSelectedIndex() const final { return m_audioIndex; }
    Vector<MediaSelectionOption> legibleMediaSelectionOptions() const final { return m_legibleOptions; }
    uint64_t legibleMediaSelectedIndex() const final { return m_legibleIndex; }
    bool externalPlaybackEnabled() const final { return false; }
    ExternalPlaybackTargetType externalPlaybackTargetType() const final { return ExternalPlaybackTargetType::TargetTypeNone; }
    String externalPlaybackLocalizedDeviceName() const final { return emptyString(); }
    String externalPlaybackLocalizedRouteName() const final { return emptyString(); }
    bool wirelessVideoPlaybackDisabled() const final { return false; }
    bool isMuted() const final { return m_muted; }
    double volume() const final { return m_volume; }
    bool isPictureInPictureSupported() const final { return true; }
    bool isPictureInPictureActive() const final { return false; }
    WebCore::AudioSessionSoundStageSize soundStageSize() const final { return WebCore::AudioSessionSoundStageSize::Automatic; }
    void setSoundStageSize(WebCore::AudioSessionSoundStageSize) final { }

private:
    template<typename F> void forEachClient(NOESCAPE F&& function)
    {
        for (auto& client : m_clients)
            function(client);
    }

    WeakHashSet<WebCore::PlaybackSessionModelClient> m_clients;
    double m_duration { 0 };
    double m_currentTime { 0 };
    double m_playbackRate { 1 };
    double m_volume { 1 };
    double m_liveUpdateInterval { 0 };
    bool m_playing { false };
    bool m_stalled { false };
    bool m_muted { false };
    bool m_canPlayFastReverse { false };
    uint64_t m_audioIndex { 0 };
    uint64_t m_legibleIndex { 0 };
    WebCore::PlatformTimeRanges m_seekableRanges;
    Vector<MediaSelectionOption> m_audioOptions;
    Vector<MediaSelectionOption> m_legibleOptions;
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(MockPlaybackSessionModel);

// The model is declared first so that it outlives the interface, which the managers invalidate before they release it.
class SwiftMediaPlaybackSessionInterfaceTest : public testing::Test {
protected:
    // On the heap, because CanMakeCheckedPtr asserts that it is deleted through operator delete.
    UniqueRef<MockPlaybackSessionModel> modelStorage { makeUniqueRef<MockPlaybackSessionModel>() };
    MockPlaybackSessionModel& model { modelStorage.get() };
    Ref<WebKit::PlaybackSessionInterfaceSwiftMedia> interface { WebKit::PlaybackSessionInterfaceSwiftMedia::create(model) };

    void TearDown() override { invalidateInterface(); }

    // invalidate() is private to the SwiftMedia interface; the managers call it through the base class.
    void invalidateInterface() { static_cast<WebCore::PlaybackSessionInterfaceCocoa&>(interface.get()).invalidate(); }

    WebKit::WebPlaybackSessionState state() const
    {
        assertIsMainThread();
        return interface->stateForTesting();
    }
};

static MediaSelectionOption audioOption(const char* displayName, const char* language)
{
    return { MediaSelectionOption::MediaType::Audio, String::fromLatin1(displayName), MediaSelectionOption::LegibleType::Regular, String::fromLatin1(language) };
}

static MediaSelectionOption legibleOption(MediaSelectionOption::LegibleType type, const char* displayName, const char* language)
{
    return { MediaSelectionOption::MediaType::Subtitles, String::fromLatin1(displayName), type, String::fromLatin1(language) };
}

TEST_F(SwiftMediaPlaybackSessionInterfaceTest, StartsWithAnEmptyIdleState)
{
    auto state = this->state();
    EXPECT_FALSE(state.isPlaying);
    EXPECT_FALSE(state.isBuffering);
    EXPECT_FALSE(state.isMuted);
    EXPECT_EQ(1, state.volume);
    EXPECT_EQ(1, state.playbackSpeed);
    EXPECT_EQ(0, state.timeRangeStart);
    EXPECT_EQ(0, state.timeRangeEnd);
    EXPECT_EQ(0, state.normalizedPlaybackPosition);
    EXPECT_FALSE(state.isLive);
    EXPECT_EQ(0, state.audioOptionCount);
    EXPECT_EQ(0, state.legibleOptionCount);
}

TEST_F(SwiftMediaPlaybackSessionInterfaceTest, DurationBecomesTheTimeRange)
{
    model.setDuration(120);

    auto state = this->state();
    EXPECT_EQ(0, state.timeRangeStart);
    EXPECT_EQ(120, state.timeRangeEnd);
    EXPECT_FALSE(state.isLive);
}

TEST_F(SwiftMediaPlaybackSessionInterfaceTest, CurrentTimePositionsThePlayheadWithinTheDuration)
{
    model.setDuration(100);
    model.setCurrentTime(25);

    auto state = this->state();
    EXPECT_DOUBLE_EQ(0.25, state.normalizedPlaybackPosition);
    EXPECT_DOUBLE_EQ(25, state.playheadTime);
    EXPECT_EQ(0, state.playheadRate);
}

TEST_F(SwiftMediaPlaybackSessionInterfaceTest, CurrentTimeBeyondTheDurationClampsThePosition)
{
    model.setDuration(100);
    model.setCurrentTime(250);

    EXPECT_EQ(1, state().normalizedPlaybackPosition);
}

TEST_F(SwiftMediaPlaybackSessionInterfaceTest, PlayingAdvancesThePlayheadAtTheRate)
{
    model.setDuration(100);
    model.setCurrentTime(10);
    model.setPlayback(true, false, 2);

    auto state = this->state();
    EXPECT_TRUE(state.isPlaying);
    EXPECT_FALSE(state.isBuffering);
    EXPECT_EQ(2, state.playbackSpeed);
    EXPECT_EQ(2, state.playheadRate);
}

TEST_F(SwiftMediaPlaybackSessionInterfaceTest, StallingStopsThePlayheadAndReportsBuffering)
{
    model.setPlayback(true, true, 1);

    auto state = this->state();
    EXPECT_TRUE(state.isPlaying);
    EXPECT_TRUE(state.isBuffering);
    EXPECT_EQ(1, state.playbackSpeed);
    EXPECT_EQ(0, state.playheadRate);
}

TEST_F(SwiftMediaPlaybackSessionInterfaceTest, PausingStopsThePlayhead)
{
    model.setPlayback(true, false, 1);
    model.setPlayback(false, false, 1);

    auto state = this->state();
    EXPECT_FALSE(state.isPlaying);
    EXPECT_EQ(0, state.playheadRate);
}

TEST_F(SwiftMediaPlaybackSessionInterfaceTest, MutedAndVolumeFollowTheModel)
{
    model.setMuted(true);
    model.setVolume(0.25);

    auto state = this->state();
    EXPECT_TRUE(state.isMuted);
    EXPECT_EQ(0.25, state.volume);

    model.setMuted(false);
    EXPECT_FALSE(this->state().isMuted);
}

TEST_F(SwiftMediaPlaybackSessionInterfaceTest, SeekableRangesAreCounted)
{
    WebCore::PlatformTimeRanges ranges;
    ranges.add(MediaTime::createWithDouble(0), MediaTime::createWithDouble(30));
    ranges.add(MediaTime::createWithDouble(60), MediaTime::createWithDouble(90));
    model.setDuration(100);
    model.setSeekableRanges(WTF::move(ranges), 0);

    EXPECT_EQ(2, state().seekableRangeCount);
}

TEST_F(SwiftMediaPlaybackSessionInterfaceTest, LiveContentUsesTheSeekableWindowAsTheTimeRange)
{
    WebCore::PlatformTimeRanges ranges;
    ranges.add(MediaTime::createWithDouble(0), MediaTime::createWithDouble(100));
    model.setDuration(std::numeric_limits<double>::infinity());
    model.setSeekableRanges(WTF::move(ranges), 10);
    model.setCurrentTime(100);

    auto state = this->state();
    EXPECT_EQ(70, state.timeRangeStart);
    EXPECT_EQ(100, state.timeRangeEnd);
    EXPECT_TRUE(state.isLive);
    EXPECT_TRUE(state.isLiveAtEdge);
}

TEST_F(SwiftMediaPlaybackSessionInterfaceTest, LiveContentFarFromTheEdgeIsNotAtTheEdge)
{
    WebCore::PlatformTimeRanges ranges;
    ranges.add(MediaTime::createWithDouble(0), MediaTime::createWithDouble(100));
    model.setDuration(std::numeric_limits<double>::infinity());
    model.setSeekableRanges(WTF::move(ranges), 10);
    model.setCurrentTime(40);

    auto state = this->state();
    EXPECT_TRUE(state.isLive);
    EXPECT_FALSE(state.isLiveAtEdge);
}

TEST_F(SwiftMediaPlaybackSessionInterfaceTest, AFiniteDurationEndsLiveState)
{
    WebCore::PlatformTimeRanges ranges;
    ranges.add(MediaTime::createWithDouble(0), MediaTime::createWithDouble(100));
    model.setDuration(std::numeric_limits<double>::infinity());
    model.setSeekableRanges(WTF::move(ranges), 10);
    model.setCurrentTime(100);
    ASSERT_TRUE(state().isLive);

    model.setDuration(100);

    EXPECT_FALSE(state().isLive);
    EXPECT_EQ(100, state().timeRangeEnd);
}

TEST_F(SwiftMediaPlaybackSessionInterfaceTest, NonFiniteTimesAreIgnored)
{
    model.setDuration(100);
    model.setCurrentTime(25);
    model.setCurrentTime(std::numeric_limits<double>::quiet_NaN());

    EXPECT_DOUBLE_EQ(0.25, state().normalizedPlaybackPosition);
}

TEST_F(SwiftMediaPlaybackSessionInterfaceTest, CanPlayFastReverseFollowsTheModel)
{
    EXPECT_FALSE(state().canPlayFastReverse);

    model.setCanPlayFastReverse(true);

    EXPECT_TRUE(state().canPlayFastReverse);
}

TEST_F(SwiftMediaPlaybackSessionInterfaceTest, AudioOptionsAndSelectionAreMappedToWebKitIndexes)
{
    model.setAudioOptions({ audioOption("English", "en"), audioOption("French", "fr") }, 1);

    auto state = this->state();
    EXPECT_EQ(2, state.audioOptionCount);
    EXPECT_EQ(1, state.audioSelectedIndex);

    model.selectAudioMediaOption(0);

    EXPECT_EQ(0, this->state().audioSelectedIndex);
}

TEST_F(SwiftMediaPlaybackSessionInterfaceTest, NoAudioSelectionIsIgnored)
{
    model.setAudioOptions({ audioOption("English", "en"), audioOption("French", "fr") }, 1);

    model.selectAudioMediaOption(std::numeric_limits<uint64_t>::max());

    EXPECT_EQ(1, state().audioSelectedIndex);
}

TEST_F(SwiftMediaPlaybackSessionInterfaceTest, LegibleGroupHasTheRegularOptionsAndAnOffEntryButNoAutoEntry)
{
    model.setLegibleOptions({
        legibleOption(MediaSelectionOption::LegibleType::LegibleOff, "Off", ""),
        legibleOption(MediaSelectionOption::LegibleType::LegibleAuto, "Auto", ""),
        legibleOption(MediaSelectionOption::LegibleType::Regular, "English", "en"),
        legibleOption(MediaSelectionOption::LegibleType::Regular, "French", "fr"),
    }, 2);

    auto state = this->state();
    // The group allows an empty selection, so it ends with an entry that stands for WebKit's "Off"; WebKit's "Auto" has no entry.
    EXPECT_EQ(3, state.legibleOptionCount);
    EXPECT_EQ(2, state.legibleSelectedIndex);
    EXPECT_FALSE(state.legibleSelectionIsAutomatic);
}

TEST_F(SwiftMediaPlaybackSessionInterfaceTest, SelectingOffSelectsTheOffIndex)
{
    model.setLegibleOptions({
        legibleOption(MediaSelectionOption::LegibleType::LegibleOff, "Off", ""),
        legibleOption(MediaSelectionOption::LegibleType::Regular, "English", "en"),
    }, 1);

    model.selectLegibleMediaOption(0);

    auto state = this->state();
    EXPECT_EQ(0, state.legibleSelectedIndex);
    EXPECT_FALSE(state.legibleSelectionIsAutomatic);
}

TEST_F(SwiftMediaPlaybackSessionInterfaceTest, SelectingAutoLeavesNoTrackSelected)
{
    model.setLegibleOptions({
        legibleOption(MediaSelectionOption::LegibleType::LegibleOff, "Off", ""),
        legibleOption(MediaSelectionOption::LegibleType::LegibleAuto, "Auto", ""),
        legibleOption(MediaSelectionOption::LegibleType::Regular, "English", "en"),
    }, 2);

    model.selectLegibleMediaOption(1);

    EXPECT_TRUE(state().legibleSelectionIsAutomatic);
}

TEST_F(SwiftMediaPlaybackSessionInterfaceTest, NoLegibleSelectionIsIgnored)
{
    model.setLegibleOptions({
        legibleOption(MediaSelectionOption::LegibleType::LegibleOff, "Off", ""),
        legibleOption(MediaSelectionOption::LegibleType::Regular, "English", "en"),
    }, 1);

    model.selectLegibleMediaOption(std::numeric_limits<uint64_t>::max());

    EXPECT_EQ(1, state().legibleSelectedIndex);
}

TEST_F(SwiftMediaPlaybackSessionInterfaceTest, ChangesAfterInvalidationDoNotReachTheEngine)
{
    model.setVolume(0.5);
    invalidateInterface();

    model.setVolume(0.75);
    model.setMuted(true);

    auto state = this->state();
    EXPECT_EQ(0.5, state.volume);
    EXPECT_FALSE(state.isMuted);
}

} // namespace TestWebKitAPI

#endif // HAVE(SWIFT_MEDIA_FRAMEWORK)
