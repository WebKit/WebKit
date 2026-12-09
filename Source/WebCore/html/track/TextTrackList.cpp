/*
 * Copyright (C) 2011-2026 Apple Inc. All rights reserved.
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

#include "TextTrackList.h"

#include "EventTargetInterfaces.h"
#include "InbandTextTrack.h"
#include "InbandTextTrackPrivate.h"
#include "JSTextTrackList.h"
#include "LoadableTextTrack.h"

namespace WebCore {

WEBCORE_MAKE_GC_ALLOCATED_IMPL(TextTrackList);

TextTrackList::TextTrackList(ScriptExecutionContext* context)
    : TrackListBase(context)
{
}

TextTrackList::~TextTrackList() = default;

template<typename Visitor>
void TextTrackList::visitGCMembers(Visitor& visitor) const
{
    TrackListBase::visitGCMembers(visitor);
    m_addTrackTracks.visit(visitor, *this);
    m_elementTracks.visit(visitor, *this);
}

template void TextTrackList::visitGCMembers(JSC::AbstractSlotVisitor&) const;
template void TextTrackList::visitGCMembers(JSC::SlotVisitor&) const;

unsigned TextTrackList::length() const
{
    return m_addTrackTracks.size() + m_elementTracks.size() + m_inbandTracks.size();
}

int TextTrackList::getTrackIndex(TextTrack& textTrack)
{
    if (auto* loadableTextTrack = dynamicDowncast<LoadableTextTrack>(textTrack))
        return loadableTextTrack->trackElementIndex();

    if (textTrack.trackType() == TextTrack::AddTrack)
        return m_elementTracks.size() + m_addTrackTracks.find(textTrack);

    if (textTrack.trackType() == TextTrack::InBand)
        return m_elementTracks.size() + m_addTrackTracks.size() + m_inbandTracks.find(textTrack);

    ASSERT_NOT_REACHED();

    return -1;
}

int TextTrackList::getTrackIndexRelativeToRenderedTracks(TextTrack& textTrack)
{
    // Calculate the "Let n be the number of text tracks whose text track mode is showing and that are in the media element's list of text tracks before track."
    int trackIndex = 0;

    for (auto& elementTrack : m_elementTracks) {
        if (!downcast<TextTrack>(elementTrack).isRendered())
            continue;
        if (&elementTrack == &textTrack)
            return trackIndex;
        ++trackIndex;
    }

    for (auto& addTrack : m_addTrackTracks) {
        if (!downcast<TextTrack>(addTrack).isRendered())
            continue;
        if (&addTrack == &textTrack)
            return trackIndex;
        ++trackIndex;
    }

    for (auto& inbandTrack : m_inbandTracks) {
        if (!downcast<TextTrack>(inbandTrack).isRendered())
            continue;
        if (&inbandTrack == &textTrack)
            return trackIndex;
        ++trackIndex;
    }
    ASSERT_NOT_REACHED();
    return -1;
}

TextTrack* TextTrackList::item(unsigned index) const
{
    // 4.8.10.12.1 Text track model
    // The text tracks are sorted as follows:
    // 1. The text tracks corresponding to track element children of the media element, in tree order.
    // 2. Any text tracks added using the addTextTrack() method, in the order they were added, oldest first.
    // 3. Any media-resource-specific text tracks (text tracks corresponding to data in the media
    // resource), in the order defined by the media resource's format specification.

    if (index < m_elementTracks.size())
        return &downcast<TextTrack>(m_elementTracks[index]);

    index -= m_elementTracks.size();
    if (index < m_addTrackTracks.size())
        return &downcast<TextTrack>(m_addTrackTracks[index]);

    index -= m_addTrackTracks.size();
    if (index < m_inbandTracks.size())
        return &downcast<TextTrack>(m_inbandTracks[index]);

    return nullptr;
}

RefPtr<TextTrack> TextTrackList::getTrackById(const AtomString& id) const
{
    // 4.8.10.12.5 Text track API
    // The getTrackById(id) method must return the first TextTrack in the
    // TextTrackList object whose id IDL attribute would return a value equal
    // to the value of the id argument.
    // Iterate the member vectors in the same order as item(): element tracks,
    // then addTextTrack() tracks, then in-band tracks.
    for (auto* tracks : { &m_elementTracks, &m_addTrackTracks, &m_inbandTracks }) {
        for (auto& trackBase : *tracks) {
            Ref track = downcast<TextTrack>(trackBase);
            if (track->id() == id)
                return track;
        }
    }

    // When no tracks match the given argument, the method must return null.
    return nullptr;
}

RefPtr<TextTrack> TextTrackList::getTrackById(TrackID id) const
{
    for (auto* tracks : { &m_elementTracks, &m_addTrackTracks, &m_inbandTracks }) {
        for (auto& trackBase : *tracks) {
            Ref track = downcast<TextTrack>(trackBase);
            if (track->trackId() == id)
                return track;
        }
    }
    return nullptr;
}

void TextTrackList::invalidateTrackIndexesAfterTrack(TextTrack& track)
{
    const GCMemberVector<TrackBase>* tracks = nullptr;

    switch (track.trackType()) {
    case TextTrack::TrackElement:
        tracks = &m_elementTracks;
        for (auto& addTrack : m_addTrackTracks)
            downcast<TextTrack>(addTrack).invalidateTrackIndex();
        for (auto& inbandTrack : m_inbandTracks)
            downcast<TextTrack>(inbandTrack).invalidateTrackIndex();
        break;
    case TextTrack::AddTrack:
        tracks = &m_addTrackTracks;
        for (auto& inbandTrack : m_inbandTracks)
            downcast<TextTrack>(inbandTrack).invalidateTrackIndex();
        break;
    case TextTrack::InBand:
        tracks = &m_inbandTracks;
        break;
    default:
        ASSERT_NOT_REACHED();
    }

    size_t index = tracks->find(track);
    if (index == notFound)
        return;

    for (size_t i = index; i < tracks->size(); ++i)
        downcast<TextTrack>((*tracks)[i]).invalidateTrackIndex();
}

void TextTrackList::append(Ref<TextTrack>&& track)
{
    if (track->trackType() == TextTrack::AddTrack)
        m_addTrackTracks.append(*this, track.get());
    else if (RefPtr textTrack = dynamicDowncast<LoadableTextTrack>(track)) {
        // Insert tracks added for <track> element in tree order.
        size_t index = textTrack->trackElementIndex();
        m_elementTracks.insert(*this, index, track.get());
    } else if (track->trackType() == TextTrack::InBand) {
        // Insert tracks added for in-band in the media file order.
        size_t index = downcast<InbandTextTrack>(track.get()).inbandTrackIndex();
        m_inbandTracks.insert(*this, index, track.get());
    } else
        ASSERT_NOT_REACHED();

    invalidateTrackIndexesAfterTrack(track);

    if (!track->trackList())
        track->setTrackList(*this);

    scheduleAddTrackEvent(WTF::move(track));
}

void TextTrackList::remove(TrackBase& track, bool scheduleEvent)
{
    Ref textTrack = downcast<TextTrack>(track);
    GCMemberVector<TrackBase>* tracks = nullptr;
    switch (textTrack->trackType()) {
    case TextTrack::TrackElement:
        tracks = &m_elementTracks;
        break;
    case TextTrack::AddTrack:
        tracks = &m_addTrackTracks;
        break;
    case TextTrack::InBand:
        tracks = &m_inbandTracks;
        break;
    default:
        ASSERT_NOT_REACHED();
    }

    size_t index = tracks->find(track);
    if (index == notFound)
        return;

    invalidateTrackIndexesAfterTrack(textTrack);

    if (track.trackList() == this)
        track.clearTrackList();

    Ref trackRef = track;
    tracks->removeAt(*this, index);

    if (scheduleEvent)
        scheduleRemoveTrackEvent(WTF::move(trackRef));
}

bool TextTrackList::contains(TrackBase& track) const
{
    const GCMemberVector<TrackBase>* tracks = nullptr;
    switch (downcast<TextTrack>(track).trackType()) {
    case TextTrack::TrackElement:
        tracks = &m_elementTracks;
        break;
    case TextTrack::AddTrack:
        tracks = &m_addTrackTracks;
        break;
    case TextTrack::InBand:
        tracks = &m_inbandTracks;
        break;
    default:
        ASSERT_NOT_REACHED();
    }

    return tracks->contains(track);
}

enum EventTargetInterfaceType TextTrackList::eventTargetInterface() const
{
    return EventTargetInterfaceType::TextTrackList;
}

} // namespace WebCore
#endif
