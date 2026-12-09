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

class TrackListBase : public EventTarget, public GCObject, public ActiveDOMObject {
public:
    using GCRootType = TrackListBase;
    using GCPrimaryWeakPtrBase = EventTarget;
    using GCWeakPtrBases = GCWeakPtrBaseList<ContextDestructionObserver>;

    virtual ~TrackListBase();

    // ContextDestructionObserver.
    void ref() const final { }
    void deref() const final { }
    JSC::JSCell* gcCellForActiveDOMObject() const final { return std::bit_cast<JSC::JSCell*>(std::bit_cast<uintptr_t>(static_cast<const EventTarget*>(this)) - 16); }
    USING_CAN_MAKE_WEAKPTR(EventTarget);

    NODELETE virtual unsigned length() const;
    virtual bool contains(TrackBase&) const;
    virtual bool contains(TrackID) const;
    virtual void remove(TrackBase&, bool scheduleEvent = true);
    virtual void remove(TrackID, bool scheduleEvent = true);
    virtual TrackBase* find(TrackID) const;

    // EventTarget
    enum EventTargetInterfaceType eventTargetInterface() const override = 0;
    ScriptExecutionContext* scriptExecutionContext() const final;

    void didMoveToNewDocument(Document&);

    // Needs to be public so tracks can call it
    void scheduleChangeEvent();
    bool isChangeEventScheduled() const { return m_isChangeEventScheduled; }

    bool isAnyTrackEnabled() const;

    template<typename Visitor> void visitGCMembers(Visitor&) const;

protected:
    explicit TrackListBase(ScriptExecutionContext*);

    void scheduleAddTrackEvent(TrackBase&);
    void scheduleRemoveTrackEvent(TrackBase&);

    GCOwner gcOwner() const { return GCOwner { *std::bit_cast<JSC::JSCell*>(std::bit_cast<uintptr_t>(this) - 16) }; }

    GCMemberVector<TrackBase> m_inbandTracks;

private:
    void scheduleTrackEvent(const AtomString& eventName, TrackBase&);

    // EventTarget
    void refEventTarget() final { }
    void derefEventTarget() final { }
    void gcAllocatedEventTargetDidCreateWeakPtrImpl() const final { GCObject::weakPtrFactoryDidCreateImpl(); }

    bool m_isChangeEventScheduled { false };
};

} // namespace WebCore

namespace WTF {

template<>
struct IsGCAllocatedType<WebCore::TrackListBase> : std::true_type { };

} // namespace WTF

#endif // ENABLE(VIDEO)
