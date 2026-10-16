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

#if ENABLE(VIDEO)

#include <WebCore/PlatformVideoTrackConfiguration.h>
#include <WebCore/TrackPrivateBase.h>
#include <WebCore/VideoTrackPrivateClient.h>
#include <wtf/Function.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

class VideoInfo;

class VideoTrackPrivate : public TrackPrivateBase {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(VideoTrackPrivate);
public:
    virtual void setSelected(bool selected)
    {
        if (m_selected == selected)
            return;
        m_selected = selected;
        notifyClients([selected](auto& client) {
            downcast<VideoTrackPrivateClient>(client).selectedChanged(selected);
        });
#ifdef RC_REMOVE_SEC_ACCEL_3
        if (m_selectedChangedCallback)
            m_selectedChangedCallback(*this, m_selected);
#else
        RefPtr<SharedSelectedChangedCallback> selectedChangedCallback;
        {
            Locker locker { m_lock };
            selectedChangedCallback = m_selectedChangedCallback;
        }
        if (selectedChangedCallback)
            selectedChangedCallback->get()(*this, m_selected);
#endif // RC_REMOVE_SEC_ACCEL_3
    }
    virtual bool selected() const { return m_selected; }

    enum class Kind : uint8_t { Alternative, Captions, Main, Sign, Subtitles, Commentary, None };
    virtual Kind kind() const { return Kind::None; }

#if !RELEASE_LOG_DISABLED
    ASCIILiteral logClassName() const final { return "VideoTrackPrivate"_s; }
#endif

    using SelectedChangedCallback = Function<void(VideoTrackPrivate&, bool selected)>;
#ifdef RC_REMOVE_SEC_ACCEL_3
    void setSelectedChangedCallback(SelectedChangedCallback&& callback) { m_selectedChangedCallback = WTF::move(callback); }
#else
    void setSelectedChangedCallback(SelectedChangedCallback&& callback)
    {
        RefPtr<SharedSelectedChangedCallback> sharedCallback;
        if (callback)
            sharedCallback = SharedSelectedChangedCallback::create(WTF::move(callback));
        RefPtr<SharedSelectedChangedCallback> previousCallback;
        {
            Locker locker { m_lock };
            previousCallback = std::exchange(m_selectedChangedCallback, WTF::move(sharedCallback));
        }
        // Release the previous callback outside of m_lock; an in-flight setSelected() may still hold it.
    }
#endif // RC_REMOVE_SEC_ACCEL_3

#ifdef RC_REMOVE_SEC_ACCEL_4
    const PlatformVideoTrackConfiguration& configuration() const LIFETIME_BOUND { return m_configuration; }
    void setConfiguration(PlatformVideoTrackConfiguration&& configuration)
    {
        if (configuration == m_configuration)
            return;
        m_configuration = WTF::move(configuration);
        notifyClients([configuration = m_configuration](auto& client) {
            downcast<VideoTrackPrivateClient>(client).configurationChanged(configuration);
        });
    }
#else
    PlatformVideoTrackConfiguration configuration() const
    {
        Locker locker { m_lock };
        return m_configuration;
    }
    void setConfiguration(PlatformVideoTrackConfiguration&& configuration)
    {
        {
            Locker locker { m_lock };
            if (configuration == m_configuration)
                return;
            m_configuration = configuration;
        }
        notifyClients([configuration = WTF::move(configuration)](auto& client) {
            downcast<VideoTrackPrivateClient>(client).configurationChanged(configuration);
        });
    }
#endif // RC_REMOVE_SEC_ACCEL_4

    bool operator==(const VideoTrackPrivate& track) const
    {
        return TrackPrivateBase::operator==(track)
            && configuration() == track.configuration()
            && kind() == track.kind();
    }

    Type type() const final { return Type::Video; }

    virtual void setFormatDescription(Ref<VideoInfo>&&) { }

protected:
    VideoTrackPrivate() = default;

private:
    bool m_selected { false };
#ifdef RC_REMOVE_SEC_ACCEL_4
    PlatformVideoTrackConfiguration m_configuration;
#else
    PlatformVideoTrackConfiguration m_configuration WTF_GUARDED_BY_LOCK(m_lock);
#endif // RC_REMOVE_SEC_ACCEL_4

#ifdef RC_REMOVE_SEC_ACCEL_3
    SelectedChangedCallback m_selectedChangedCallback;
#else
    using SharedSelectedChangedCallback = Shared<SelectedChangedCallback>;
    RefPtr<SharedSelectedChangedCallback> m_selectedChangedCallback WTF_GUARDED_BY_LOCK(m_lock);
#endif // RC_REMOVE_SEC_ACCEL_3
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::VideoTrackPrivate)
static bool isType(const WebCore::TrackPrivateBase& track) { return track.type() == WebCore::TrackPrivateBase::Type::Video; }
SPECIALIZE_TYPE_TRAITS_END()

#endif
