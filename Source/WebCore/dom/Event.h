/*
 * Copyright (C) 2001 Peter Kelly (pmk@post.com)
 * Copyright (C) 2001 Tobias Anton (anton@stud.fbi.fh-darmstadt.de)
 * Copyright (C) 2006 Samuel Weinig (sam.weinig@gmail.com)
 * Copyright (C) 2003-2017 Apple Inc. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 *
 */

#pragma once

#include <WebCore/DOMHighResTimeStamp.h>
#include <WebCore/EventInit.h>
#include <WebCore/EventInterfaces.h>
#include <WebCore/EventOptions.h>
#include <WebCore/GCAllocation.h>
#include <WebCore/GCMember.h>
#include <WebCore/GCObject.h>
#include <wtf/MonotonicTime.h>
#include <wtf/TypeCasts.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/AtomString.h>

namespace WTF {
class TextStream;
}

namespace JSC {
class JSGlobalObject;
struct ClassInfo;
}

namespace WebCore {

class EventPath;
class EventTarget;
class ScriptExecutionContext;

// Events are garbage collected (GC DOM): each Event lives in its own JS cell, at cell + 16, and that
// cell is its main-world JS wrapper. Ref/RefPtr are pins (GCObject). Every Event subclass must use
// WEBCORE_MAKE_GC_ALLOCATED(Class), keep Event at offset 0 (single inheritance), and hold node,
// window and event references that JS can reach in GCMember/GCMemberVector, visited from
// visitGCMembers(). Destructors run at sweep (spec §3.9).
class Event : public GCObjectAndCanMakeWeakPtr<Event> {
    WEBCORE_MAKE_GC_ALLOCATED(Event);
public:
    using GCRootType = Event;

    using IsTrusted = EventIsTrusted;
    using CanBubble = EventCanBubble;
    using IsCancelable = EventIsCancelable;
    using IsComposed = EventIsComposed;

    enum PhaseType : uint8_t {
        NONE = 0,
        CAPTURING_PHASE = 1,
        AT_TARGET = 2,
        BUBBLING_PHASE = 3
    };

    WEBCORE_EXPORT static Ref<Event> create(const AtomString& type, CanBubble, IsCancelable, IsComposed = IsComposed::No);
    static Ref<Event> createForBindings();
    static Ref<Event> create(const AtomString& type, const EventInit&, IsTrusted = IsTrusted::No);

    virtual ~Event();

    WEBCORE_EXPORT void initEvent(const AtomString& type, bool canBubble, bool cancelable);

    bool isInitialized() const { return m_isInitialized; }

    const AtomString& type() const LIFETIME_BOUND { return m_type; }
    void setType(const AtomString& type) { m_type = type; }

    enum EventInterfaceType interfaceType() const { return static_cast<enum EventInterfaceType>(m_eventInterface); }

    // GC DOM: the target setters take raw pointers. m_target and m_currentTarget are GCMembers, which keep a GC
    // target alive from the store on (and ref a refcounted one), so a caller needs no pin.
    EventTarget* target() const LIFETIME_BOUND { return m_target.get(); }
    void setTarget(EventTarget*);
    void setTarget(Ref<EventTarget>&&); // For `Ref { *this }`, which does not convert to a pointer.

    EventTarget* currentTarget() const LIFETIME_BOUND { return m_currentTarget.get(); }
    void setCurrentTarget(EventTarget*, std::optional<bool> isInShadowTree = std::nullopt);
    bool currentTargetIsInShadowTree() const { return m_currentTargetIsInShadowTree; }

    unsigned short eventPhase() const { return m_eventPhase; }
    void setEventPhase(PhaseType phase) { m_eventPhase = phase; }

    bool bubbles() const { return m_canBubble; }
    bool cancelable() const { return m_cancelable; }
    bool composed() const { return m_composed; }

    DOMHighResTimeStamp timeStampForBindings(ScriptExecutionContext&) const;
    MonotonicTime timeStamp() const { return m_createTime; }

    NODELETE void setEventPath(const EventPath&);
    Vector<Ref<EventTarget>> composedPath(JSC::JSGlobalObject&) const;

    void stopPropagation() { m_propagationStopped = true; }
    void stopImmediatePropagation() { m_immediatePropagationStopped = true; }

    bool isTrusted() const { return m_isTrusted; }
    void setUntrusted() { m_isTrusted = false; }

    bool legacyReturnValue() const { return !m_wasCanceled; }
    void setLegacyReturnValue(bool);

    virtual bool isBeforeTextInsertedEvent() const { return false; }
    virtual bool isMouseEvent() const { return false; }
    virtual bool isProgressEvent() const { return false; }
    virtual bool isUIEvent() const { return false; }
    virtual bool isUIEventWithKeyState() const { return false; }

    bool propagationStopped() const { return m_propagationStopped || m_immediatePropagationStopped; }
    bool immediatePropagationStopped() const { return m_immediatePropagationStopped; }

    NODELETE void resetBeforeDispatch();
    void resetAfterDispatch();

    bool defaultPrevented() const { return m_wasCanceled; }
    void preventDefault();

    bool defaultHandled() const { return m_defaultHandled; }
    void setDefaultHandled() { m_defaultHandled = true; }

    bool isDefaultEventHandlerIgnored() const { return m_isDefaultEventHandlerIgnored; }
    void setIsDefaultEventHandlerIgnored() { m_isDefaultEventHandlerIgnored = true; }

    void setInPassiveListener(bool value) { m_isExecutingPassiveEventListener = value; }

    bool cancelBubble() const { return propagationStopped(); }
    void setCancelBubble(bool);

    Event* underlyingEvent() const LIFETIME_BOUND { return m_underlyingEvent.get(); }
    void setUnderlyingEvent(Event*);

    // Returns true if the dispatch flag is set.
    // https://dom.spec.whatwg.org/#dispatch-flag
    bool isBeingDispatched() const { return eventPhase(); }

    virtual EventTarget* relatedTarget() const { return nullptr; }
    virtual void setRelatedTarget(EventTarget*) { }

    virtual String debugDescription() const;

    bool isAutofillEvent() { return m_isAutofillEvent; }
    void setIsAutofillEvent() { m_isAutofillEvent = true; }

    bool isTrustedForBindings() const { return m_isTrusted || m_isTrustedForBindingsOnly; }

    // The GC trace function (non-virtual, selected through the cell's subspace). It runs on GC threads and
    // may run while the constructor still runs, so it reads only zero-valid fields. Subclasses with
    // traced members define their own, which calls Base::visitGCMembers() first.
    template<typename Visitor> void visitGCMembers(Visitor&) const;

protected:
    explicit Event(enum EventInterfaceType, IsTrusted = IsTrusted::No);
    Event(enum EventInterfaceType, const AtomString& type, CanBubble, IsCancelable, IsComposed = IsComposed::No);
    Event(enum EventInterfaceType, const AtomString& type, CanBubble, IsCancelable, IsComposed, MonotonicTime timestamp, IsTrusted isTrusted = IsTrusted::Yes);
    Event(enum EventInterfaceType, const AtomString& type, const EventInit&, IsTrusted);

    virtual void receivedTarget() { }

    bool isConstructedFromInitializer() const { return m_isConstructedFromInitializer; }

private:
    explicit Event(MonotonicTime createTime, enum EventInterfaceType, const AtomString& type, IsTrusted, CanBubble, IsCancelable, IsComposed);

    void setCanceledFlagIfPossible();

    unsigned m_isInitialized : 1;
    unsigned m_canBubble : 1;
    unsigned m_cancelable : 1;
    unsigned m_composed : 1;

    unsigned m_propagationStopped : 1;
    unsigned m_immediatePropagationStopped : 1;
    unsigned m_wasCanceled : 1;
    unsigned m_defaultHandled : 1;
    unsigned m_isDefaultEventHandlerIgnored : 1;
    unsigned m_isTrusted : 1;
    unsigned m_isTrustedForBindingsOnly : 1;
    unsigned m_isExecutingPassiveEventListener : 1;
    unsigned m_currentTargetIsInShadowTree : 1;
    unsigned m_isAutofillEvent : 1;

    unsigned m_eventPhase : 2;

    // We consult this flag since the EventInit dictionary takes priority in initializing event attribute values.
    // See step 4 of https://dom.spec.whatwg.org/#inner-event-creation-steps
    unsigned m_isConstructedFromInitializer : 1 { false };

    unsigned m_eventInterface : 7 { 0 };

    AtomString m_type;

    GCMember<EventTarget> m_currentTarget;
    // EventPath is a stack-only object (it roots its nodes through the conservative scan, EventPath.h), so it can be
    // neither CheckedPtr'd nor WeakPtr'd. Every setEventPath() is paired with resetAfterDispatch() in the frame that
    // owns the path, so this is null whenever the path is not alive.
    SUPPRESS_UNCOUNTED_MEMBER const EventPath* m_eventPath { nullptr };
    GCMember<EventTarget> m_target;
    MonotonicTime m_createTime;

    GCMember<Event> m_underlyingEvent;
};

// Debug and ASan builds (security assertions) have a larger WeakPtr.
#if !ASSERT_ENABLED && ASSERT_WITH_SECURITY_IMPLICATION_DISABLED
static_assert(sizeof(Event) <= 80, "Event should stay small: its cell is 16 + sizeof(Event), rounded up to 16");
#endif

template<typename Visitor>
void Event::visitGCMembers(Visitor& visitor) const
{
    m_target.visit(visitor, *this);
    m_currentTarget.visit(visitor, *this);
    m_underlyingEvent.visit(visitor, *this);
}

inline void Event::preventDefault()
{
    setCanceledFlagIfPossible();
}

inline void Event::setLegacyReturnValue(bool returnValue)
{
    if (!returnValue)
        setCanceledFlagIfPossible();
}

// https://dom.spec.whatwg.org/#set-the-canceled-flag
inline void Event::setCanceledFlagIfPossible()
{
    if (m_cancelable && !m_isExecutingPassiveEventListener)
        m_wasCanceled = true;
    // FIXME: Specification suggests we log something to the console when preventDefault is called but
    // doesn't do anything because the event is not cancelable or is executing passive event listeners.
}

inline void Event::setCancelBubble(bool cancel)
{
    if (cancel)
        m_propagationStopped = true;
}

WEBCORE_EXPORT WTF::TextStream& operator<<(WTF::TextStream&, const Event&);

// Allocates the events created while it is active in the given global object's VM, rather than in the
// current thread's default DOM VM (spec §2.3, D9). The create() functions that take a JSGlobalObject
// use it: paint worklets run on the main thread in a VM of their own.
class EventAllocationScope : public GCDOMVMScope {
public:
    WEBCORE_EXPORT explicit EventAllocationScope(JSC::JSGlobalObject&);
};

#if ASSERT_ENABLED
// The JS class that an event of this interface type is exposed as (generated by make_event_factory.pl).
WEBCORE_EXPORT const JSC::ClassInfo* expectedJSClassInfoForEventInterface(EventInterfaceType);
#endif

} // namespace WebCore

#define SPECIALIZE_TYPE_TRAITS_EVENT(ToValueTypeName) \
SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::ToValueTypeName) \
    static bool isType(const WebCore::Event& event) { return event.interfaceType() == WebCore::EventInterfaceType::ToValueTypeName; } \
SPECIALIZE_TYPE_TRAITS_END()

#define SPECIALIZE_TYPE_TRAITS_EVENT_POLYMORPHIC(ToValueTypeName) \
SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::ToValueTypeName) \
    static bool isType(const WebCore::Event& event) { return event.is##ToValueTypeName(); } \
SPECIALIZE_TYPE_TRAITS_END()
