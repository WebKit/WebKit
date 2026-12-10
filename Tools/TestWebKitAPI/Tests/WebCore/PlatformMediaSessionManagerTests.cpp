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

#include <WebCore/PlatformMediaSession.h>
#include <WebCore/PlatformMediaSessionManager.h>
#include <wtf/Logger.h>
#include <wtf/TZoneMallocInlines.h>

#if PLATFORM(MAC)
#include <WebCore/AudioHardwareListener.h>
#include <WebCore/AudioSession.h>
#include <WebCore/DeprecatedGlobalSettings.h>
#include <WebCore/MediaSessionManagerCocoa.h>
#include <wtf/RefCounted.h>
#endif

namespace TestWebKitAPI {
using namespace WebCore;

class TestMediaSessionManager final : public PlatformMediaSessionManager {
public:
    static Ref<TestMediaSessionManager> create() { return adoptRef(*new TestMediaSessionManager()); }

    using PlatformMediaSessionManager::currentSession;

private:
    TestMediaSessionManager()
        : PlatformMediaSessionManager(std::nullopt)
    {
    }
};

class TestMediaSessionClient final : public PlatformMediaSessionClient {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(TestMediaSessionClient);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(TestMediaSessionClient);
public:
    explicit TestMediaSessionClient(MediaSessionManagerInterface& manager, PlatformMediaSessionMediaType mediaType = PlatformMediaSessionMediaType::Video)
        : m_manager(manager)
        , m_mediaType(mediaType)
    {
    }

    RefPtr<MediaSessionManagerInterface> sessionManager() const final { return m_manager.ptr(); }

    PlatformMediaSessionMediaType mediaType() const final { return m_mediaType; }
    PlatformMediaSessionMediaType presentationType() const final { return m_mediaType; }
    bool canProduceAudio() const final { return m_mediaType != PlatformMediaSessionMediaType::Video; }

    void mayResumePlayback(bool) final { }
    void suspendPlayback() final { }

    bool canReceiveRemoteControlCommands() const final { return false; }
    void didReceiveRemoteControlCommand(PlatformMediaSessionRemoteControlCommandType, const PlatformMediaSessionRemoteCommandArgument&) final { }
    bool supportsSeeking() const final { return false; }

    bool shouldOverrideBackgroundPlaybackRestriction(PlatformMediaSessionInterruptionType) const final { return false; }

    std::optional<MediaSessionGroupIdentifier> mediaSessionGroupIdentifier() const final { return std::nullopt; }

    bool isPlaying() const final { return m_isPlaying; }
    void setIsPlaying(bool isPlaying) { m_isPlaying = isPlaying; }

#if !RELEASE_LOG_DISABLED
    const Logger& logger() const final { return m_logger.get(); }
    uint64_t logIdentifier() const final { return 0; }
#endif

private:
    Ref<MediaSessionManagerInterface> m_manager;
    PlatformMediaSessionMediaType m_mediaType;
    bool m_isPlaying { false };
#if !RELEASE_LOG_DISABLED
    const Ref<Logger> m_logger { Logger::create(this) };
#endif
};

TEST(PlatformMediaSessionManager, PausingFrontSessionDemotesItInCurrentSession)
{
    auto manager = TestMediaSessionManager::create();

    auto clientA = makeUnique<TestMediaSessionClient>(manager.get());
    auto clientB = makeUnique<TestMediaSessionClient>(manager.get());

    auto sessionA = PlatformMediaSession::create(*clientA);
    auto sessionB = PlatformMediaSession::create(*clientB);

    // setActive(true) registers the session with the manager (appended), giving
    // the order [A, B]. Both are playing.
    sessionA->setActive(true);
    sessionB->setActive(true);
    sessionA->setState(PlatformMediaSession::State::Playing);
    sessionB->setState(PlatformMediaSession::State::Playing);

    EXPECT_EQ(manager->currentSession().get(), static_cast<PlatformMediaSessionInterface*>(sessionA.ptr()));

    // A pauses. Since no other session is paused, A must be moved to the back,
    // so B becomes the current session.
    manager->sessionWillEndPlayback(sessionA.get(), DelayCallingUpdateNowPlaying::No);

    // With the bug, the reorder hits a copy and currentSession() is still A.
    EXPECT_EQ(manager->currentSession().get(), static_cast<PlatformMediaSessionInterface*>(sessionB.ptr()));
}

#if PLATFORM(MAC)

// Stands in for the audio-hardware listener the UI-process proxy retains under site isolation:
// kept alive by the test and fired manually after the manager has dropped its own reference.
class TestFiringAudioHardwareListener final : public AudioHardwareListener, public RefCounted<TestFiringAudioHardwareListener> {
public:
    static Ref<TestFiringAudioHardwareListener> create(Client& client) { return adoptRef(*new TestFiringAudioHardwareListener(client)); }

    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

    using AudioHardwareListener::setSupportedBufferSizes;

    void fireOutputDeviceChanged()
    {
        if (RefPtr client = this->client())
            client->audioOutputDeviceChanged();
    }

private:
    explicit TestFiringAudioHardwareListener(Client& client)
        : AudioHardwareListener(client)
    {
    }
};

class TestMediaSessionManagerCocoa final : public MediaSessionManagerCocoa {
public:
    static Ref<TestMediaSessionManagerCocoa> create() { return adoptRef(*new TestMediaSessionManagerCocoa()); }

    using MediaSessionManagerCocoa::updateSessionState;

private:
    TestMediaSessionManagerCocoa()
        : MediaSessionManagerCocoa(std::nullopt)
    {
    }
};

TEST(PlatformMediaSessionManager, AudioOutputDeviceChangeAfterLastSessionRemovedDoesNotCrash)
{
    RefPtr<TestFiringAudioHardwareListener> listener;
    AudioHardwareListener::setCreationFunction([&](AudioHardwareListener::Client& client) -> Ref<AudioHardwareListener> {
        Ref newListener = TestFiringAudioHardwareListener::create(client);
        listener = newListener.ptr();
        return newListener;
    });

    auto manager = TestMediaSessionManagerCocoa::create();
    auto client = makeUnique<TestMediaSessionClient>(manager.get());
    auto session = PlatformMediaSession::create(*client);

    // Registering the first session creates MediaSessionManagerCocoa::m_audioHardwareListener.
    session->setActive(true);
    ASSERT_TRUE(listener);

    // Removing the last session clears m_audioHardwareListener; the listener object survives here
    // (as the proxy keeps it alive under site isolation) and can still deliver a device change.
    session->setActive(false);

    // Before the fix this dereferenced the now-null m_audioHardwareListener and crashed.
    listener->fireOutputDeviceChanged();

    AudioHardwareListener::resetCreationFunction();
}

// Records the preferred buffer size instead of changing the audio hardware's.
class TestAudioSession final : public AudioSession, public ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr<TestAudioSession> {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(TestAudioSession);
public:
    static Ref<TestAudioSession> create() { return adoptRef(*new TestAudioSession()); }

    WTF_ABSTRACT_THREAD_SAFE_REF_COUNTED_AND_CAN_MAKE_WEAK_PTR_IMPL;

    size_t preferredBufferSize() const final { return m_preferredBufferSize; }
    void setPreferredBufferSize(size_t size) final { m_preferredBufferSize = size; }
    size_t defaultBufferSize() const final { return 512; }

private:
    TestAudioSession() = default;

    size_t m_preferredBufferSize { 0 };
};

TEST(PlatformMediaSessionManager, AudiblePlaybackAsksForDefaultBufferSize)
{
    AudioHardwareListener::setCreationFunction([](AudioHardwareListener::Client& client) -> Ref<AudioHardwareListener> {
        Ref listener = TestFiringAudioHardwareListener::create(client);
        listener->setSupportedBufferSizes({ 32, 4096 });
        return listener;
    });
    AudioSession::enableMediaPlayback();
    Ref audioSession = TestAudioSession::create();
    AudioSession::setSharedSession(audioSession.copyRef());
    DeprecatedGlobalSettings::setLowPowerVideoAudioBufferSizeEnabled(true);

    auto manager = TestMediaSessionManagerCocoa::create();
    auto videoClient = makeUnique<TestMediaSessionClient>(manager.get());
    auto videoSession = PlatformMediaSession::create(*videoClient);
    videoSession->setActive(true);
    auto audioClient = makeUnique<TestMediaSessionClient>(manager.get(), PlatformMediaSessionMediaType::Audio);
    auto audioElementSession = PlatformMediaSession::create(*audioClient);
    audioElementSession->setActive(true);

    // Nothing playing leaves the size to the audio session's default (0, no preference).
    manager->updateSessionState();
    EXPECT_EQ(0u, audioSession->preferredBufferSize());

    // Silent video asks for the low power size as soon as it plays.
    videoClient->setIsPlaying(true);
    manager->updateSessionState();
    EXPECT_EQ(4096u, audioSession->preferredBufferSize());

    // Audible playback asks for the default, even next to silent video, and the video gets the low power size back when the
    // audio stops.
    audioClient->setIsPlaying(true);
    manager->updateSessionState();
    EXPECT_EQ(512u, audioSession->preferredBufferSize());
    audioClient->setIsPlaying(false);
    manager->updateSessionState();
    EXPECT_EQ(4096u, audioSession->preferredBufferSize());

    // Audible playback on its own asks for the default too.
    videoClient->setIsPlaying(false);
    audioClient->setIsPlaying(true);
    manager->updateSessionState();
    EXPECT_EQ(512u, audioSession->preferredBufferSize());

    audioElementSession->setActive(false);
    videoSession->setActive(false);
    DeprecatedGlobalSettings::setLowPowerVideoAudioBufferSizeEnabled(false);
    AudioSession::setSharedSession(AudioSession::create());
    AudioHardwareListener::resetCreationFunction();
}

#endif // PLATFORM(MAC)

} // namespace TestWebKitAPI
