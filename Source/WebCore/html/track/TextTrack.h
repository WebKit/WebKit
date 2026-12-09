/*
 * Copyright (C) 2011 Google Inc. All rights reserved.
 * Copyright (C) 2011-2021 Apple Inc. All rights reserved.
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

#include <WebCore/ActiveDOMObject.h>
#include <WebCore/EventTarget.h>
#include <WebCore/EventTargetInterfaces.h>
#include <WebCore/GCAllocation.h>
#include <WebCore/GCMember.h>
#include <WebCore/PlatformTimeRanges.h>
#include <WebCore/TextTrackCue.h>
#include <WebCore/TrackBase.h>
#include <wtf/WeakHashSet.h>

namespace WebCore {

class ScriptExecutionContext;
class StyleSheetContents;
class TextTrack;
class TextTrackList;
class TextTrackClient;
class TextTrackCueList;
class VTTRegionList;

namespace Style {
class RuleSet;
}

// GC allocated (GC DOM Phase 5, INTERFACE-CHANGES P5-L1T): the GC root of LoadableTextTrack and the in-band
// tracks, an EventTarget at offset 0 of its cell body (as TextTrackCue). Ref<TextTrack> is a pin. A track
// traces its cue list (which traces its cues and its active-cue list) and its region list; its cues trace it
// back. So a track and its cues live exactly as long as one of them is reachable, and the cues of a reachable
// track never change because of a GC. The track is kept by what traces it (TrackBase.h).
class TextTrack : public EventTarget, public TrackBase, public ActiveDOMObject {
    WEBCORE_MAKE_GC_ALLOCATED(TextTrack);
public:
    using GCRootType = TextTrack;
    // WeakPtr<TextTrack, WeakPtrImplWithEventTargetData> uses EventTarget's factory; ActiveDOMObject's is
    // created while the ActiveDOMObject base is constructed.
    using GCPrimaryWeakPtrBase = EventTarget;
    using GCWeakPtrBases = GCWeakPtrBaseList<ContextDestructionObserver>;

    static Ref<TextTrack> create(ScriptExecutionContext*, const AtomString& kind, TrackID, const AtomString& label, const AtomString& language);
    static Ref<TextTrack> create(ScriptExecutionContext*, const AtomString& kind, const AtomString& id, const AtomString& label, const AtomString& language);
    virtual ~TextTrack(); // Runs at sweep (destroyGCObject).

    // ContextDestructionObserver. Pin/unpin.
    void ref() const override { TrackBase::ref(); }
    void deref() const override { TrackBase::deref(); }
    USING_CAN_MAKE_WEAKPTR(EventTarget);

    void didMoveToNewDocument(Document& newDocument) final;

    // GC thread (bound into s_gcTypeInfo of every class of the family). Reads only zero-valid fields.
    template<typename Visitor> void visitGCMembers(Visitor&) const;

    static TextTrack& captionMenuOffItemSingleton();
    static TextTrack& captionMenuOnItemSingleton();
    static TextTrack& captionMenuAutomaticItemSingleton();

    static bool isValidKindKeyword(const AtomString&);

    NODELETE TextTrackList* textTrackList() const;

    enum class Kind { Subtitles, Captions, Descriptions, Chapters, Metadata, Forced };
    Kind kind() const;

    Kind kindForBindings() const;
    void setKindForBindings(Kind);

    const AtomString& kindKeyword() const;
    void setKindKeywordIgnoringASCIICase(StringView);

    virtual String inBandMetadataTrackDispatchType() const { return emptyString(); }

    enum class Mode { Disabled, Hidden, Showing };
    Mode mode() const;

    enum class ModeChangeType { AutomaticSelection, JavascriptAPI };
    virtual void setMode(Mode, ModeChangeType = ModeChangeType::JavascriptAPI);

    enum ReadinessState { NotLoaded = 0, Loading = 1, Loaded = 2, FailedToLoad = 3 };
    ReadinessState readinessState() const { return m_readinessState; }
    void setReadinessState(ReadinessState state) { m_readinessState = state; }

    TextTrackCueList* cues();
    TextTrackCueList* activeCues() const LIFETIME_BOUND;

    TextTrackCueList* cuesInternal() const LIFETIME_BOUND { return m_cues.get(); }
    VTTRegionList* regionsInternal() const LIFETIME_BOUND { return m_regions.get(); }

    void addClient(TextTrackClient&);
    void clearClient(TextTrackClient&);

    ExceptionOr<void> addCue(Ref<TextTrackCue>&&);
    virtual ExceptionOr<void> removeCue(TextTrackCue&);

    VTTRegionList* regions();

    void cueWillChange(TextTrackCue&);
    void cueDidChange(TextTrackCue&, bool);

    enum TextTrackType { TrackElement, AddTrack, InBand };
    TextTrackType trackType() const { return m_trackType; }

    virtual bool isClosedCaptions() const { return false; }
    virtual bool isSDH() const { return false; }
    virtual bool containsOnlyForcedSubtitles() const;
    virtual bool isMainProgramContent() const;
    virtual bool isEasyToRead() const { return false; }
    virtual bool isMachineGenerated() const { return false; }

    int trackIndex();
    void invalidateTrackIndex()
    {
        m_trackIndex = std::nullopt;
        m_renderedTrackIndex = std::nullopt;
    }

    NODELETE bool isRendered();
    NODELETE bool isSpoken();
    NODELETE int trackIndexRelativeToRenderedTracks();

    enum class ConfigurationState { Unconfigured, ConfiguredByJavascript, ConfiguredAutomatically };
    ConfigurationState configurationState() const { return m_configurationState; }
    void setConfigurationState(ConfigurationState state) { m_configurationState = state; }

    virtual bool isDefault() const { return false; }

    void removeAllCues();

    void setLanguage(const AtomString&) final;

    void setId(TrackID) override;
    void setLabel(const AtomString&) override;

    virtual bool isInband() const { return false; }

    virtual MediaTime startTimeVariance() const { return MediaTime::zeroTime(); }

    // The rules of the STYLE blocks of a WebVTT file, which only apply to the cues of this track.
    const Style::RuleSet* embeddedStyleRuleSet();

    virtual bool shouldPurgeCuesFromUnbufferedRanges() const { return false; }
    virtual void removeCuesNotInTimeRanges(const PlatformTimeRanges&);

    ScriptExecutionContext* scriptExecutionContext() const final;

protected:
    TextTrack(ScriptExecutionContext*, const AtomString& kind, TrackID, const AtomString& label, const AtomString& language, TextTrackType);
    TextTrack(ScriptExecutionContext*, const AtomString& kind, const AtomString& id, const AtomString& label, const AtomString& language, TextTrackType);

    RefPtr<TextTrackCue> matchCue(TextTrackCue&, TextTrackCue::CueMatchRules = TextTrackCue::MatchAllFields);
    bool hasCue(TextTrackCue& cue, TextTrackCue::CueMatchRules rules = TextTrackCue::MatchAllFields) { return matchCue(cue, rules); }
    void setKind(Kind);

    void newCuesAvailable(const TextTrackCueList&);
    void addStyleSheets(Vector<Ref<StyleSheetContents>>&&);

    TextTrackCueList& ensureTextTrackCueList();

    // Traced (visitGCMembers()).
    GCMember<TextTrackCueList> m_cues;
    Vector<Ref<StyleSheetContents>> m_styleSheets;
    RefPtr<Style::RuleSet> m_embeddedStyleRuleSet;
    WeakHashSet<TextTrackClient> m_clients;

private:
    enum EventTargetInterfaceType eventTargetInterface() const final { return EventTargetInterfaceType::TextTrack; }

    bool enabled() const override;

    void refEventTarget() final { ref(); }
    void derefEventTarget() final { deref(); }
    void gcAllocatedEventTargetDidCreateWeakPtrImpl() const final { GCObject::weakPtrFactoryDidCreateImpl(); }

#if !RELEASE_LOG_DISABLED
    ASCIILiteral logClassName() const override { return "TextTrack"_s; }
#endif

    void didConstructTextTrackGCRoot();

    VTTRegionList& ensureVTTRegionList();
    GCMember<VTTRegionList> m_regions; // Traced.

    Kind convertKind(const AtomString&);

    Mode m_mode { Mode::Disabled };
    Kind m_kind;
    TextTrackType m_trackType;
    ReadinessState m_readinessState { NotLoaded };
    std::optional<int> m_trackIndex;
    std::optional<int> m_renderedTrackIndex;
    ConfigurationState m_configurationState { ConfigurationState::Unconfigured };
};

inline auto TextTrack::mode() const -> Mode
{
    return m_mode;
}

inline auto TextTrack::kind() const -> Kind
{
    return m_kind;
}

inline auto TextTrack::kindForBindings() const -> Kind
{
    return kind();
}

#if !ENABLE(MEDIA_SOURCE)

inline void TextTrack::setKindForBindings(Kind)
{
    // FIXME: We are using kindForBindings only to implement this empty function, preserving the
    // behavior of doing nothing when trying to set the kind, originally implemented in a custom setter.
    // Once we no longer need this special case, we should remove kindForBindings and setKindForBindings.
}

#else

inline void TextTrack::setKindForBindings(Kind kind)
{
    setKind(kind);
}

#endif

String convertEnumerationToString(TextTrack::Mode); // Defined in JSTextTrack.cpp
String convertEnumerationToString(TextTrack::Kind);

} // namespace WebCore

namespace WTF {

template<typename Type>
struct LogArgument;

template <>
struct LogArgument<WebCore::TextTrack::Kind> {
    static String toString(const WebCore::TextTrack::Kind kind)
    {
        return convertEnumerationToString(kind);
    }
};

template <>
struct LogArgument<WebCore::TextTrack::Mode> {
    static String toString(const WebCore::TextTrack::Mode mode)
    {
        return convertEnumerationToString(mode);
    }
};

template<> struct DefaultHash<WebCore::TextTrack::Kind> : IntHash<WebCore::TextTrack::Kind> { };
template<> struct HashTraits<WebCore::TextTrack::Kind> : StrongEnumHashTraits<WebCore::TextTrack::Kind> { };

} // namespace WTF

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::TextTrack)
    static bool isType(const WebCore::TrackBase& track) { return track.type() == WebCore::TrackBase::TextTrack; }
    static bool isType(const WebCore::EventTarget& context) { return context.eventTargetInterface() == WebCore::EventTargetInterfaceType::TextTrack; }
SPECIALIZE_TYPE_TRAITS_END()

#endif
