/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2001 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2004-2021 Apple Inc. All rights reserved.
 * Copyright (C) 2006 Alexey Proskuryakov (ap@webkit.org)
 *           (C) 2007, 2008 Nikolas Zimmermann <zimmermann@kde.org>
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

#include <WebCore/AddEventListenerOptions.h>
#include <WebCore/EventListenerMap.h>
#include <WebCore/EventListenerOptions.h>
#include <WebCore/PlatformExportMacros.h>
#include <WebCore/ScriptWrappable.h>
#include <wtf/CanMakeWeakPtr.h>
#include <wtf/CheckedPtr.h>
#include <wtf/Forward.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Variant.h>

namespace JSC {
class JSValue;
class JSObject;
}

namespace WebCore {

enum class EventTargetInterfaceType : uint8_t;
class DOMWrapperWorld;
class EventTarget;
class JSEventListener;
class WebCoreOpaqueRoot;
template<typename> class ExceptionOr;

struct EventTargetData {
    WTF_MAKE_TZONE_ALLOCATED(EventTargetData);
    WTF_MAKE_NONCOPYABLE(EventTargetData);
public:
    EventTargetData() = default;

    void clear(const EventTarget& owner)
    {
        eventListenerMap.clearEntriesForTearDown(owner);
    }

    EventListenerMap eventListenerMap;
};

// Do not make WeakPtrImplWithEventTargetData a derived class of DefaultWeakPtrImpl to catch the bug which uses incorrect impl class.
class WeakPtrImplWithEventTargetData final : public WTF::WeakPtrImplBase<WeakPtrImplWithEventTargetData> {
public:
    EventTargetData& eventTargetData() LIFETIME_BOUND { return m_eventTargetData; }
    const EventTargetData& eventTargetData() const LIFETIME_BOUND { return m_eventTargetData; }

    template<typename T> WeakPtrImplWithEventTargetData(T* ptr) : WTF::WeakPtrImplBase<WeakPtrImplWithEventTargetData>(ptr) { }

private:
    EventTargetData m_eventTargetData;
};

// EventTarget is not a ScriptWrappable (GC DOM Phase 3, spec §2.8), so that GC-allocated targets, nodes among
// them, carry no main-world wrapper slot: their wrapper is their own cell. Every other EventTarget derives from
// ScriptWrappableEventTarget below.
class WEBCORE_EXPORT EventTarget : public CanMakeWeakPtrWithBitField<EventTarget, WeakPtrFactoryInitialization::Lazy, WeakPtrImplWithEventTargetData> {
    WTF_MAKE_TZONE_ALLOCATED(EventTarget);
public:
    NODELETE static Ref<EventTarget> create(ScriptExecutionContext&);

    inline void ref(); // Defined in EventTargetInlines.h.
    inline void deref(); // Defined in EventTargetInlines.h.

    NODELETE virtual enum EventTargetInterfaceType eventTargetInterface() const = 0;
    virtual ScriptExecutionContext* scriptExecutionContext() const = 0;

    NODELETE virtual bool isPaymentRequest() const;

    using AddEventListenerOptionsOrBoolean = Variant<AddEventListenerOptions, bool>;
    void addEventListenerForBindings(const AtomString& eventType, RefPtr<EventListener>&&, AddEventListenerOptionsOrBoolean&&);
    using EventListenerOptionsOrBoolean = Variant<EventListenerOptions, bool>;
    void removeEventListenerForBindings(const AtomString& eventType, RefPtr<EventListener>&&, EventListenerOptionsOrBoolean&&);
    ExceptionOr<bool> dispatchEventForBindings(Event&);

    virtual bool addEventListener(const AtomString& eventType, Ref<EventListener>&&, const AddEventListenerOptions&);
    bool addEventListener(const AtomString& eventType, Ref<EventListener>&&);
    virtual bool removeEventListener(const AtomString& eventType, EventListener&, const EventListenerOptions& = { });

    virtual void removeAllEventListeners();
    virtual void dispatchEvent(Event&);
    virtual void uncaughtExceptionInEventHandler();

    static const AtomString& legacyTypeForEvent(const Event&);

    // Used for legacy "onevent" attributes.
    template<typename JSMaybeErrorEventListener>
    void setAttributeEventListener(const AtomString& eventType, JSC::JSValue listener, JSC::JSObject& jsEventTarget);
    bool setAttributeEventListener(const AtomString& eventType, RefPtr<EventListener>&&, DOMWrapperWorld&);
    RefPtr<JSEventListener> attributeEventListener(const AtomString& eventType, DOMWrapperWorld&);

    inline bool hasEventListeners() const; // Defined in EventTargetInlines.h
    inline bool hasEventListeners(const AtomString& eventType) const; // Defined in EventTargetInlines.h
    NODELETE bool hasAnyEventListeners(std::span<const AtomString> eventTypes) const;
    inline bool hasCapturingEventListeners(const AtomString& eventType); // Defined in EventTargetInlines.h
    NODELETE bool hasActiveEventListeners(const AtomString& eventType) const;

    Vector<AtomString> eventTypes() const;
    NODELETE const EventListenerVector& eventListeners(const AtomString& eventType);

    enum class EventInvokePhase { Capturing, Bubbling };
    void fireEventListeners(Event&, EventInvokePhase);

    template<typename Visitor>
    inline void visitJSEventListenersInGCThread(Visitor&); // Defined in EventTargetInlines.h
    void invalidateJSEventListeners(JSC::JSObject*);

    inline const EventTargetData* eventTargetData() const; // Defined in EventTargetInlines.h
    inline EventTargetData* eventTargetData(); // Defined in EventTargetInlines.h
    inline EventTargetData* eventTargetDataConcurrently(); // Defined in EventTargetInlines.h

    template<typename CallbackType>
    inline void enumerateEventListenerTypes(NOESCAPE const CallbackType&) const; // Defined in EventTargetInlines.h

    template<typename CallbackType>
    inline bool containsMatchingEventListener(NOESCAPE const CallbackType&) const; // Defined in EventTargetInlines.h

    bool hasEventTargetData() const { return hasEventTargetFlag(EventTargetFlag::HasEventTargetData); }
    bool isNode() const { return hasEventTargetFlag(EventTargetFlag::IsNode); }

    bool hasValidQuerySelectorResults() const { return hasEventTargetFlag(EventTargetFlag::HasValidQuerySelectorResults); }
    void setHasValidQuerySelectorResults(bool flag) { setEventTargetFlag(EventTargetFlag::HasValidQuerySelectorResults, flag); }

    bool hasInternalTouchEventHandling() const { return hasEventTargetFlag(EventTargetFlag::HasInternalTouchEventHandling); }
    void setHasInternalTouchEventHandling(bool flag) { setEventTargetFlag(EventTargetFlag::HasInternalTouchEventHandling, flag); }

    // GC DOM (bindings/js/GCMember.h): true for GC-allocated EventTargets: every node, and the non-node
    // GC subclasses that set IsGCAllocatedNonNode. Both have their EventTarget subobject at offset 0 of
    // their GC root (phase3-spec §2.9).
    bool isGCAllocatedEventTarget() const
    {
        auto bits = weakPtrFactory().bitfield();
        return (bits & std::to_underlying(EventTargetFlag::IsNode)) || (bits & std::to_underlying(EventTargetFlag::IsGCAllocatedNonNode));
    }

    // The ScriptWrappable that holds this target's main-world wrapper: the Node, or the ScriptWrappableEventTarget.
    // Null for GC-allocated targets, which are their own main-world wrapper. For bindings code that has only an
    // EventTarget (bindings/js/JSDOMWrapperCache.h); code that knows the concrete type converts statically.
    ScriptWrappable* scriptWrappable();

    // WTF/WeakPtrFactory.h hook: GC-allocated targets register for weak clearing at GC end.
    void weakPtrFactoryDidCreateImpl() const
    {
        // Nodes: non-virtually (phase3-spec §2.9); a node's factory can create its impl from a subclass
        // constructor, and every rendered node has one (RenderObject's WeakRef).
        if (isNode()) {
            nodeDidCreateWeakPtrImpl();
            return;
        }
        if (isGCAllocatedEventTarget()) [[unlikely]]
            gcAllocatedEventTargetDidCreateWeakPtrImpl();
    }

protected:
    enum ConstructNodeTag { ConstructNode };
    EventTarget() = default;
    EventTarget(ConstructNodeTag)
    {
        setEventTargetFlag(EventTargetFlag::IsNode, true);
    }

    virtual ~EventTarget();

    // GC-allocated EventTarget subclasses forward to GCObject::weakPtrFactoryDidCreateImpl().
    virtual void gcAllocatedEventTargetDidCreateWeakPtrImpl() const { }
    // GCObject::weakPtrFactoryDidCreateImpl() of the node; defined in Node.cpp.
    void nodeDidCreateWeakPtrImpl() const;

    // Flags for ownership & relationship.
    enum class EventTargetFlag : uint16_t {
        HasEventTargetData = 1 << 0,
        IsNode = 1 << 1,
        // 1 << 2 is free.
        // Non-node bits (only meaningful when !IsNode; they share bits with the node bits below)
        IsGCAllocatedNonNode = 1 << 3,
        // Node bits
        IsConnected = 1 << 3,
        IsInShadowTree = 1 << 4,
        HasBeenInUserAgentShadowTree = 1 << 5,
        HasValidQuerySelectorResults = 1 << 6,
        // Element bits
        HasSyntheticAttrChildNodes = 1 << 7,
        HasDuplicateAttribute = 1 << 8,
        HasLangAttr = 1 << 9,
        HasXMLLangAttr = 1 << 10,
        HasFormAssociatedCustomElementInterface = 1 << 11,
        HasShadowRootContainingSlots = 1 << 12,
        IsInTopLayer = 1 << 13,
        HasInternalTouchEventHandling = 1 << 14,
        // SVGElement bits
        HasPendingResources = 1 << 15,
    };

    EventTargetData& ensureEventTargetData() LIFETIME_BOUND;

    virtual void eventListenersDidChange() { }

    bool hasEventTargetFlag(EventTargetFlag flag) const { return weakPtrFactory().bitfield() & std::to_underlying(flag); }
    void setEventTargetFlag(EventTargetFlag, bool = true);
    void clearEventTargetFlag(EventTargetFlag flag) { setEventTargetFlag(flag, false); }

private:
    virtual void refEventTarget() = 0;
    virtual void derefEventTarget() = 0;

    void innerInvokeEventListeners(Event&, EventListenerVector, EventInvokePhase);
    void writeBarrierAfterListenerStoreIfGCAllocated();
};

inline void EventTarget::setEventTargetFlag(EventTargetFlag flag, bool value)
{
    auto flags = OptionSet<EventTargetFlag>::fromRaw(weakPtrFactory().bitfield());
    flags.set(flag, value);
    weakPtrFactory().setBitfield(flags.toRaw());
}

// The base of every refcounted EventTarget (GC DOM Phase 3, spec §2.8). EventTarget stays at
// offset 0, and the size and alignment are those of EventTarget when it was a ScriptWrappable, so the layout of
// every subclass after this base is unchanged (asserted in EventTarget.cpp).
class WEBCORE_EXPORT ScriptWrappableEventTarget : public EventTarget, public ScriptWrappable {
    WTF_MAKE_TZONE_ALLOCATED(ScriptWrappableEventTarget);
protected:
    ScriptWrappableEventTarget() = default;
    virtual ~ScriptWrappableEventTarget();
};

} // namespace WebCore

#define SPECIALIZE_TYPE_TRAITS_EVENTTARGET(ClassName) \
SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::ClassName) \
    static bool isType(const WebCore::EventTarget& target) { return target.eventTargetInterface() == WebCore::EventTargetInterfaceType::ClassName; } \
SPECIALIZE_TYPE_TRAITS_END()

extern template class mpark::variant<WebCore::AddEventListenerOptions, bool>;
extern template class mpark::variant<WebCore::EventListenerOptions, bool>;
