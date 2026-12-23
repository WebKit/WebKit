/*
 * Copyright (C) 2011 Google Inc. All rights reserved.
 * Copyright (C) 2012-2020 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#if ENABLE(VIDEO)

#include <WebCore/ActiveDOMObject.h>
#include <WebCore/DocumentFragment.h>
#include <WebCore/EventTargetInterfaces.h>
#include <WebCore/GCAllocation.h>
#include <WebCore/GCMember.h>
#include <WebCore/GCObject.h>
#include <WebCore/GCWeak.h>
#include <WebCore/HTMLDivElement.h>
#include <wtf/JSONValues.h>
#include <wtf/MediaTime.h>

namespace JSC {

class AbstractSlotVisitor;

}

namespace WebCore {

class SpeechSynthesis;
class TextTrack;
class TextTrackCue;

class TextTrackCueBox : public HTMLDivElement {
    WEBCORE_MAKE_NODE_ALLOCATED(TextTrackCueBox);
public:
    static TextTrackCueBox& create(Document&, TextTrackCue&);

    NODELETE TextTrackCue* getCue() const;
    virtual void applyCSSProperties() { }

    bool isTextTrackCueBox() const final { return true; }

protected:
    void initialize();

    TextTrackCueBox(Document&, TextTrackCue&);
    ~TextTrackCueBox();

private:

    GCWeak<TextTrackCue, WeakPtrImplWithEventTargetData> m_cue;
};

class TextTrackCue : public EventTarget, public GCObject, public ActiveDOMObject {
    WEBCORE_MAKE_GC_ALLOCATED(TextTrackCue);
public:
    using GCRootType = TextTrackCue;
    using GCPrimaryWeakPtrBase = EventTarget;
    using GCWeakPtrBases = GCWeakPtrBaseList<ContextDestructionObserver>;

    static ExceptionOr<TextTrackCue&> create(Document&, double start, double end, DocumentFragment&);
    ~TextTrackCue();

    // ContextDestructionObserver.
    void ref() const final { }
    void deref() const final { }
    JSC::JSCell* gcCellForActiveDOMObject() const final { return std::bit_cast<JSC::JSCell*>(std::bit_cast<uintptr_t>(static_cast<const EventTarget*>(this)) - 16); }
    USING_CAN_MAKE_WEAKPTR(EventTarget);

    void didMoveToNewDocument(Document&);

    NODELETE TextTrack* track() const;
    NODELETE void setTrack(TextTrack*);

    template<typename Visitor> void visitGCMembers(Visitor&) const;

    const AtomString& id() const LIFETIME_BOUND { return m_id; }
    void setId(const AtomString&);

    double startTime() const { return startMediaTime().toDouble(); }
    void setStartTime(double);

    double endTime() const { return endMediaTime().toDouble(); }
    ExceptionOr<void> setEndTime(double);

    bool pauseOnExit() const { return m_pauseOnExit; }
    NODELETE void setPauseOnExit(bool);

    MediaTime startMediaTime() const { return m_startTime; }
    void setStartTime(const MediaTime&);

    MediaTime endMediaTime() const { return m_endTime; }
    void setEndTime(const MediaTime&);

    NODELETE bool isActive() const;
    virtual void setIsActive(bool);

    virtual bool isOrderedBefore(const TextTrackCue*) const;
    virtual bool isPositionedAbove(const TextTrackCue* cue) const { return isOrderedBefore(cue); }

    bool hasEquivalentStartTime(const TextTrackCue&) const;

    enum CueType { Generic, Data, ConvertedToWebVTT, WebVTT };
    virtual CueType cueType() const { return CueType::Generic; }
    NODELETE virtual bool isRenderable() const;

    enum CueMatchRules { MatchAllFields, IgnoreDuration };
    bool isEqual(const TextTrackCue&, CueMatchRules) const;

    void willChange();
    virtual void didChange(bool = false);

    virtual TextTrackCueBox* getDisplayTree();
    virtual void removeDisplayTree();

    virtual DocumentFragment* getCueAsHTML();
    virtual const String& text() const { return emptyString(); }

    RefPtr<StringImpl> toJSONString() const;

    virtual void recalculateStyles() { m_displayTreeNeedsUpdate = true; }
    NODELETE virtual void setFontSize(int fontSize, bool important);
    virtual void updateDisplayTree(const MediaTime&) { }

    unsigned cueIndex() const;

    using SpeakCueCompletionHandler = Function<void(const TextTrackCue&)>;
    virtual void prepareToSpeak(SpeechSynthesis&, double, double, SpeakCueCompletionHandler&&) { }
    virtual void beginSpeaking() { }
    virtual void pauseSpeaking() { }
    virtual void cancelSpeaking() { }

    virtual bool cueContentsMatch(const TextTrackCue&) const;

protected:
    TextTrackCue(Document&, const MediaTime& start, const MediaTime& end);

    Document* document() const;

    virtual void toJSON(JSON::Object&) const;

private:
    TextTrackCue(Document&, const MediaTime& start, const MediaTime& end, DocumentFragment&);

    // EventTarget
    void refEventTarget() final { }
    void derefEventTarget() final { }
    void gcAllocatedEventTargetDidCreateWeakPtrImpl() const final { GCObject::weakPtrFactoryDidCreateImpl(); }
    using EventTarget::dispatchEvent;
    enum EventTargetInterfaceType eventTargetInterface() const final { return EventTargetInterfaceType::TextTrackCue; }
    ScriptExecutionContext* scriptExecutionContext() const final;

    void rebuildDisplayTree();

    AtomString m_id;
    MediaTime m_startTime;
    MediaTime m_endTime;
    int m_processingCueChanges { 0 };

    GCMember<TextTrack> m_track;

    GCMember<DocumentFragment> m_cueNode;
    GCMember<TextTrackCueBox> m_displayTree;

    int m_fontSize { 0 };
    bool m_fontSizeIsImportant { false };

    bool m_isActive { false };
    bool m_pauseOnExit { false };
    bool m_displayTreeNeedsUpdate { true };
};

#ifndef NDEBUG
TextStream& operator<<(TextStream&, const TextTrackCue&);
#endif

} // namespace WebCore

namespace WTF {

template<typename> struct LogArgument;

template<> struct LogArgument<WebCore::TextTrackCue> {
    static RefPtr<StringImpl> toString(const WebCore::TextTrackCue& cue) { return cue.toJSONString(); }
};

} // namespace WTF

SPECIALIZE_TYPE_TRAITS_EVENTTARGET(TextTrackCue)

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::TextTrackCueBox)
    static bool isType(const WebCore::Node& node) { return node.isTextTrackCueBox(); }
SPECIALIZE_TYPE_TRAITS_END()

#endif
