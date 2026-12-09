/*
 * Copyright (C) 2011 Apple Inc. All rights reserved.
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

#include "config.h"

#if ENABLE(VIDEO)

#include "TrackEvent.h"

#include "JSTrackEvent.h"

namespace WebCore {

WEBCORE_MAKE_GC_ALLOCATED_IMPL(TrackEvent);

TrackEvent::TrackEvent(const AtomString& type, CanBubble canBubble, IsCancelable cancelable, Ref<TrackBase>&& track)
    : Event(EventInterfaceType::TrackEvent, type, canBubble, cancelable)
{
    m_track.set(*this, WTF::move(track));
}

TrackEvent::TrackEvent(const AtomString& type, Init&& initializer, IsTrusted isTrusted)
    : Event(EventInterfaceType::TrackEvent, type, initializer, isTrusted)
{
    if (initializer.track) {
        WTF::switchOn(*initializer.track, [&](auto& track) {
            m_track.set(*this, track.get());
        });
    }
}

auto TrackEvent::track() const -> std::optional<TrackEventTrack>
{
    RefPtr track = m_track.get();
    if (!track)
        return std::nullopt;

    switch (track->type()) {
    case TrackBase::BaseTrack:
        return std::nullopt;
    case TrackBase::TextTrack:
        return TrackEventTrack { uncheckedDowncast<TextTrack>(track.releaseNonNull()) };
    case TrackBase::AudioTrack:
        return TrackEventTrack { uncheckedDowncast<AudioTrack>(track.releaseNonNull()) };
    case TrackBase::VideoTrack:
        return TrackEventTrack { uncheckedDowncast<VideoTrack>(track.releaseNonNull()) };
    }

    ASSERT_NOT_REACHED();
    return std::nullopt;
}

TrackEvent::~TrackEvent() = default;

} // namespace WebCore

#endif
