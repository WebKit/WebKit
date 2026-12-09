/*
 * Copyright (C) 2011-2020 Apple Inc. All rights reserved.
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

#include <WebCore/ContextDestructionObserver.h>
#include <WebCore/GCMember.h>
#include <WebCore/GCObject.h>
#include <atomic>
#include <wtf/LoggerHelper.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/AtomString.h>

namespace WebCore {

class AudioTrackList;
class Document;
class ScriptExecutionContext;
class TextTrackList;
class VideoTrackList;
class SourceBuffer;
class TrackListBase;
class WeakPtrImplWithEventTargetData;
class TrackPrivateBase;
class TrackPrivateBaseClient;
using TrackID = uint64_t;

// GC allocated (GC DOM Phase 5, INTERFACE-CHANGES P5-L1T): the shared base of TextTrack, AudioTrack and
// VideoTrack, whose GC roots differ (TextTrack's is the EventTarget at offset 0 of its cell body, AudioTrack's
// and VideoTrack's is the track itself), so this base records its own offset in its root for
// GCMemberTraits<TrackBase>. Ref<TrackBase> is a pin. Who keeps a track:
//  - traced: its track lists (TrackListBase), a TrackEvent, the cues of a text track (TextTrackCue::m_track),
//    a <track> element (HTMLTrackElement::m_track), the media element's resource-selection snapshot;
//  - pinned: untraced C++ owners (a SourceBuffer's lists, the menus of the media controls and of the playback
//    session model, tasks, the caption menu singletons).
class TrackBase
    : public GCObject
#if !RELEASE_LOG_DISABLED
    , private LoggerHelper
#endif
{
public:
    virtual ~TrackBase(); // Runs at sweep.

    // Pin/unpin (GCObject).
    void ref() const { GCObject::ref(); }
    void deref() const { GCObject::deref(); }

    virtual void didMoveToNewDocument(Document&) = 0;
    virtual ScriptExecutionContext* scriptExecutionContext() const = 0;

    enum Type { BaseTrack, TextTrack, AudioTrack, VideoTrack };
    Type type() const { return m_type; }

    virtual AtomString id() const { return m_id; }
    TrackID trackId() const { return m_trackId; }
    AtomString label() const { return m_label; }
    AtomString validBCP47Language() const { return m_validBCP47Language; }
    AtomString language() const { return m_language; }

    virtual int uniqueId() const { return m_uniqueId; }

#if ENABLE(MEDIA_SOURCE)
    NODELETE SourceBuffer* sourceBuffer() const;
    NODELETE void setSourceBuffer(SourceBuffer*);
#endif

    void setTrackList(TrackListBase&);
    void clearTrackList();

    NODELETE TrackListBase* trackList() const;

    virtual bool enabled() const = 0;

#if !RELEASE_LOG_DISABLED
    virtual void setLogger(const Logger&, uint64_t);
    const Logger& logger() const final { ASSERT(m_logger); return *m_logger.get(); }
    uint64_t logIdentifier() const final { return m_logIdentifier; }
    WTFLogChannel& logChannel() const final;
#endif

    // Any thread (GCMemberTraits<TrackBase>). Valid after didConstructTrackGCRoot().
    JSC::JSCell* gcCellForTrack() const
    {
        return std::bit_cast<JSC::JSCell*>(std::bit_cast<uintptr_t>(this) - m_offsetInGCRoot - 16);
    }

protected:
    TrackBase(Type, const std::optional<AtomString>& id, TrackID, const AtomString& label, const AtomString& language);

    // Called once, from the body of the GC root class's constructor, with its `this`.
    void didConstructTrackGCRoot(const void* rootThis)
    {
        auto offset = std::bit_cast<uintptr_t>(this) - std::bit_cast<uintptr_t>(rootThis);
        RELEASE_ASSERT(offset <= std::numeric_limits<uint8_t>::max());
        m_offsetInGCRoot = offset;
        didConstructGCRoot(rootThis);
    }

    virtual void setId(TrackID id)
    {
        m_id = AtomString::number(id);
        m_trackId = id;
    }
    virtual void setLabel(const AtomString& label) { m_label = label; }
    virtual void setLanguage(const AtomString&);

#if ENABLE(MEDIA_SOURCE)
    WeakPtr<SourceBuffer> m_sourceBuffer;
#endif

    void addClientToTrackPrivateBase(TrackPrivateBaseClient&, TrackPrivateBase&);
    void removeClientFromTrackPrivateBase(TrackPrivateBase&);

private:
    Type m_type;
    uint8_t m_offsetInGCRoot { 0 };
    int m_uniqueId;
    AtomString m_id;
    TrackID m_trackId { 0 };
    AtomString m_label;
    AtomString m_language;
    AtomString m_validBCP47Language;
#if !RELEASE_LOG_DISABLED
    RefPtr<const Logger> m_logger;
    uint64_t m_logIdentifier { 0 };
#endif
    // Weak: a track does not keep its list (a list keeps its tracks).
    WeakPtr<TrackListBase, WeakPtrImplWithEventTargetData> m_trackList;
    size_t m_clientRegistrationId { 0 };
};

// The shared base of AudioTrack and VideoTrack (TextTrack is an ActiveDOMObject, which observes its context).
class MediaTrackBase : public TrackBase, public ContextDestructionObserver {
public:
    const AtomString& kind() const LIFETIME_BOUND { return m_kind; }
    virtual void setKind(const AtomString&);

    // ContextDestructionObserver.
    void ref() const override { TrackBase::ref(); }
    void deref() const override { TrackBase::deref(); }

    // TrackBase.
    ScriptExecutionContext* scriptExecutionContext() const final;
    void didMoveToNewDocument(Document&) final;

protected:
    MediaTrackBase(ScriptExecutionContext*, Type, const std::optional<String>& id, TrackID, const String& label, const String& language);

    void setKindInternal(const AtomString&);

private:
    virtual bool isValidKind(const AtomString&) const = 0;

    AtomString m_kind;
};

template<> struct GCMemberTraits<TrackBase> {
    static constexpr GCMemberKind kind = GCMemberKind::GC;
    static JSC::JSCell* gcCellForGCObject(const TrackBase& track) { return track.gcCellForTrack(); }
};

// The track lists (TrackListBase.h) are GC objects whose GC root, TrackListBase, is at offset 0. Declared here, with
// the lists incomplete, for the media element's members (HTMLMediaElement.h, an exported header that cannot include
// the lists' headers): a GCMember<T> of an incomplete T would otherwise be taken for a refcounted one.
template<typename List> struct GCTrackListMemberTraits {
    static constexpr GCMemberKind kind = GCMemberKind::GC;
    static JSC::JSCell* gcCellForGCObject(const List& list) { return std::bit_cast<JSC::JSCell*>(std::bit_cast<uintptr_t>(&list) - 16); }
};
template<> struct GCMemberTraits<AudioTrackList> : GCTrackListMemberTraits<AudioTrackList> { };
template<> struct GCMemberTraits<TextTrackList> : GCTrackListMemberTraits<TextTrackList> { };
template<> struct GCMemberTraits<VideoTrackList> : GCTrackListMemberTraits<VideoTrackList> { };

} // namespace WebCore

#endif
