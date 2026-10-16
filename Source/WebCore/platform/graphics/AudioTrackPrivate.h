/*
 * Copyright (C) 2012-2017 Apple Inc. All rights reserved.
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

#pragma once

#include <WebCore/AudioTrackPrivateClient.h>
#include <WebCore/PlatformAudioTrackConfiguration.h>
#include <WebCore/TrackPrivateBase.h>
#include <wtf/Function.h>
#include <wtf/TZoneMallocInlines.h>

#if ENABLE(VIDEO)

namespace WebCore {

class AudioInfo;

class AudioTrackPrivate : public TrackPrivateBase {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(AudioTrackPrivate);
public:
    virtual void setEnabled(bool enabled)
    {
        if (m_enabled == enabled)
            return;
        m_enabled = enabled;
        notifyClients([enabled](auto& client) {
            downcast<AudioTrackPrivateClient>(client).enabledChanged(enabled);
        });
#ifdef RC_REMOVE_SEC_ACCEL_3
        if (m_enabledChangedCallback)
            m_enabledChangedCallback(*this, m_enabled);
#else
        RefPtr<SharedEnabledChangedCallback> enabledChangedCallback;
        {
            Locker locker { m_lock };
            enabledChangedCallback = m_enabledChangedCallback;
        }
        if (enabledChangedCallback)
            enabledChangedCallback->get()(*this, m_enabled);
#endif // RC_REMOVE_SEC_ACCEL_3
    }

    bool enabled() const { return m_enabled; }

    enum class Kind : uint8_t { Alternative, Description, Main, MainDesc, Translation, Commentary, None };
    virtual Kind kind() const { return Kind::None; }

    virtual bool isBackedByMediaStreamTrack() const { return false; }

    using EnabledChangedCallback = Function<void(AudioTrackPrivate&, bool enabled)>;
#ifdef RC_REMOVE_SEC_ACCEL_3
    void setEnabledChangedCallback(EnabledChangedCallback&& callback) { m_enabledChangedCallback = WTF::move(callback); }
#else
    void setEnabledChangedCallback(EnabledChangedCallback&& callback)
    {
        RefPtr<SharedEnabledChangedCallback> sharedCallback;
        if (callback)
            sharedCallback = SharedEnabledChangedCallback::create(WTF::move(callback));
        RefPtr<SharedEnabledChangedCallback> previousCallback;
        {
            Locker locker { m_lock };
            previousCallback = std::exchange(m_enabledChangedCallback, WTF::move(sharedCallback));
        }
        // Release the previous callback outside of m_lock; an in-flight setEnabled() may still hold it.
    }
#endif // RC_REMOVE_SEC_ACCEL_3

#ifdef RC_REMOVE_SEC_ACCEL_4
    const PlatformAudioTrackConfiguration& configuration() const LIFETIME_BOUND { return m_configuration; }
    void setConfiguration(PlatformAudioTrackConfiguration&& configuration)
    {
        if (configuration == m_configuration)
            return;
        m_configuration = WTF::move(configuration);
        notifyClients([configuration = m_configuration](auto& client) {
            downcast<AudioTrackPrivateClient>(client).configurationChanged(configuration);
        });
    }
#else
    PlatformAudioTrackConfiguration configuration() const
    {
        Locker locker { m_lock };
        return m_configuration;
    }
    void setConfiguration(PlatformAudioTrackConfiguration&& configuration)
    {
        {
            Locker locker { m_lock };
            if (configuration == m_configuration)
                return;
            m_configuration = configuration;
        }
        notifyClients([configuration = WTF::move(configuration)](auto& client) {
            downcast<AudioTrackPrivateClient>(client).configurationChanged(configuration);
        });
    }
#endif // RC_REMOVE_SEC_ACCEL_4

    virtual void setFormatDescription(Ref<AudioInfo>&&) { }

    bool operator==(const AudioTrackPrivate& track) const
    {
        return TrackPrivateBase::operator==(track)
            && configuration() == track.configuration()
            && kind() == track.kind();
    }

#if !RELEASE_LOG_DISABLED
    ASCIILiteral logClassName() const override { return "AudioTrackPrivate"_s; }
#endif

    Type type() const final { return Type::Audio; }

protected:
    AudioTrackPrivate() = default;

private:
    bool m_enabled { false };
#ifdef RC_REMOVE_SEC_ACCEL_4
    PlatformAudioTrackConfiguration m_configuration;
#else
    PlatformAudioTrackConfiguration m_configuration WTF_GUARDED_BY_LOCK(m_lock);
#endif // RC_REMOVE_SEC_ACCEL_4
#ifdef RC_REMOVE_SEC_ACCEL_3
    EnabledChangedCallback m_enabledChangedCallback;
#else
    using SharedEnabledChangedCallback = Shared<EnabledChangedCallback>;
    RefPtr<SharedEnabledChangedCallback> m_enabledChangedCallback WTF_GUARDED_BY_LOCK(m_lock);
#endif // RC_REMOVE_SEC_ACCEL_3
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::AudioTrackPrivate)
static bool isType(const WebCore::TrackPrivateBase& track) { return track.type() == WebCore::TrackPrivateBase::Type::Audio; }
SPECIALIZE_TYPE_TRAITS_END()

#endif
