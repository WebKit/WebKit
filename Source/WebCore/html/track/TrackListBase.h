/*
 * Copyright (C) 2011, 2012 Apple Inc. All rights reserved.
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

#include "ActiveDOMObject.h"
#include "EventTarget.h"
#include "GCAllocation.h"
#include "GCMember.h"
#include "GCObject.h"
#include "TrackBase.h"
#include <wtf/Vector.h>
#include <wtf/WeakPtr.h>

namespace WebCore {

using TrackID = uint64_t;

// GC allocated (GC DOM Phase 5, INTERFACE-CHANGES P5-L1T): the GC root of AudioTrackList, TextTrackList and
// VideoTrackList, an EventTarget at offset 0 of its cell body. A list traces its tracks; its owner (the media
// element) traces it, a SourceBuffer pins its own lists. A track holds its list weakly. Ref<TrackListBase> is a pin.
class TrackListBase : public EventTarget, public GCObject, public ActiveDOMObject {
public:
    using GCRootType = TrackListBase;
    using GCPrimaryWeakPtrBase = EventTarget;
    using GCWeakPtrBases = GCWeakPtrBaseList<ContextDestructionObserver>;

    virtual ~TrackListBase(); // Runs at sweep.

    // ContextDestructionObserver. Pin/unpin.
    void ref() const final { GCObject::ref(); }
    void deref() const final { GCObject::deref(); }
    USING_CAN_MAKE_WEAKPTR(EventTarget);

    NODELETE virtual unsigned length() const;
    virtual bool contains(TrackBase&) const;
    virtual bool contains(TrackID) const;
    virtual void remove(TrackBase&, bool scheduleEvent = true);
    virtual void remove(TrackID, bool scheduleEvent = true);
    virtual RefPtr<TrackBase> find(TrackID) const;

    // EventTarget
    enum EventTargetInterfaceType eventTargetInterface() const override = 0;
    ScriptExecutionContext* scriptExecutionContext() const final;

    void didMoveToNewDocument(Document&);

    // Needs to be public so tracks can call it
    void scheduleChangeEvent();
    bool isChangeEventScheduled() const { return m_isChangeEventScheduled; }

    bool isAnyTrackEnabled() const;

    // GC thread (bound into s_gcTypeInfo of the three list classes).
    template<typename Visitor> void visitGCMembers(Visitor&) const;

protected:
    explicit TrackListBase(ScriptExecutionContext*);

    void scheduleAddTrackEvent(Ref<TrackBase>&&);
    void scheduleRemoveTrackEvent(Ref<TrackBase>&&);

    // The concrete classes are IsGCAllocated (GCOwner { *this }); this abstract base is not.
    GCOwner gcOwner() const { return GCOwner { *std::bit_cast<JSC::JSCell*>(std::bit_cast<uintptr_t>(this) - 16) }; }

    GCMemberVector<TrackBase> m_inbandTracks; // Traced.

private:
    void scheduleTrackEvent(const AtomString& eventName, Ref<TrackBase>&&);

    // EventTarget
    void refEventTarget() final { ref(); }
    void derefEventTarget() final { deref(); }
    void gcAllocatedEventTargetDidCreateWeakPtrImpl() const final { GCObject::weakPtrFactoryDidCreateImpl(); }

    bool m_isChangeEventScheduled { false };
};

} // namespace WebCore

#endif // ENABLE(VIDEO)
