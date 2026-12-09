/*
 * Copyright (C) 2010 Google Inc. All rights reserved.
 * Copyright (C) 2017 Apple Inc. All rights reserved.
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
 *
 */

#pragma once

#include "HTMLFormElement.h"
#include "TouchList.h"
#include <wtf/ForbidHeapAllocation.h>
#include <wtf/RefPtr.h>

namespace JSC {
class AbstractSlotVisitor;
}

namespace WebCore {

// GC DOM: a context lives only in the vector of an EventPath, which is a local (EventPath.h). The EventPath roots the
// nodes and GC targets its contexts point to, so a context holds raw pointers to them, without pins. A target that is
// not a GC object is also ref'd, by m_currentTargetRef or m_targetRef: the window of a window context, and the
// refcounted targets of a node-less path (IndexedDB objects, OffscreenCanvas). So a target without a ref is a GC object.
class EventContext {
    // Vector constructs its elements with placement new.
    WTF_FORBID_HEAP_ALLOCATION_ALLOWING_PLACEMENT_NEW;
public:
    using EventInvokePhase = EventTarget::EventInvokePhase;

    enum class Type : uint8_t {
        Normal = 0,
        MouseOrFocus,
        Touch,
        Window,
    };

    // A node of a node path (EventPath::buildPath()): the current target is a node.
    EventContext(Type, Node&, Node* currentTarget, EventTarget* origin, int closedShadowDepth);
    // The window context of a node path (`node` is the document), or a context of a node-less path (`node` is null).
    EventContext(Type, Node*, EventTarget* currentTarget, EventTarget* origin, int closedShadowDepth);

    Node* node() const LIFETIME_BOUND { return m_node; }
    EventTarget* currentTarget() const LIFETIME_BOUND { return m_currentTarget; }
    bool isCurrentTargetInShadowTree() const { return m_currentTargetIsInShadowTree; }
    EventTarget* target() const LIFETIME_BOUND { return m_target; }
    int closedShadowDepth() const { return m_closedShadowDepth; }

    void handleLocalEvents(Event&, EventInvokePhase) const;

    bool isNormalEventContext() const { return m_type == Type::Normal; }
    bool isMouseOrFocusEventContext() const { return m_type == Type::MouseOrFocus; }
    bool isTouchEventContext() const { return m_type == Type::Touch; }
    bool isWindowContext() const { return m_type == Type::Window; }

    Node* relatedTarget() const { return m_relatedTarget; }
    void setRelatedTarget(Node*);

    // EventPath::visitContexts(), with the world stopped: appends the cells of the nodes and GC targets.
    void visitGCReferences(JSC::AbstractSlotVisitor&) const;

#if ENABLE(TOUCH_EVENTS)
    enum class TouchListType : uint8_t { Touches, TargetTouches, ChangedTouches };
    TouchList& touchList(TouchListType);
#endif

private:
    static RefPtr<EventTarget> refIfNotGCObject(EventTarget*);

#if ENABLE(TOUCH_EVENTS)
    void initializeTouchLists();
#endif

#if ASSERT_ENABLED
    bool isUnreachableNode(EventTarget*) const;
#endif

    Node* m_node { nullptr };
    EventTarget* m_currentTarget { nullptr };
    EventTarget* m_target { nullptr };
    Node* m_relatedTarget { nullptr };
    RefPtr<EventTarget> m_currentTargetRef; // Null if m_currentTarget is a GC object or null.
    RefPtr<EventTarget> m_targetRef; // Null if m_target is a GC object or null.
#if ENABLE(TOUCH_EVENTS)
    RefPtr<TouchList> m_touches;
    RefPtr<TouchList> m_targetTouches;
    RefPtr<TouchList> m_changedTouches;
#endif
    int m_closedShadowDepth { 0 };
    bool m_currentTargetIsInShadowTree { false };
    bool m_contextNodeIsFormElement { false };
    bool m_relatedTargetIsSet { false };
    Type m_type { Type::Normal };
};

inline RefPtr<EventTarget> EventContext::refIfNotGCObject(EventTarget* target)
{
    if (!target || target->isGCAllocatedEventTarget())
        return nullptr;
    return target;
}

inline EventContext::EventContext(Type type, Node& node, Node* currentTarget, EventTarget* origin, int closedShadowDepth)
    : m_node { &node }
    , m_currentTarget { currentTarget }
    , m_target { origin }
    , m_closedShadowDepth { closedShadowDepth }
    , m_currentTargetIsInShadowTree { currentTarget && currentTarget->isInShadowTree() }
    , m_contextNodeIsFormElement { is<HTMLFormElement>(node) }
    , m_type { type }
{
    ASSERT(type != Type::Window);
    ASSERT(!m_target || m_target->isGCAllocatedEventTarget());
    ASSERT(!isUnreachableNode(m_target));
#if ENABLE(TOUCH_EVENTS)
    if (m_type == Type::Touch)
        initializeTouchLists();
#else
    ASSERT(m_type != Type::Touch);
#endif
}

inline EventContext::EventContext(Type type, Node* node, EventTarget* currentTarget, EventTarget* origin, int closedShadowDepth)
    : m_node { node }
    , m_currentTarget { currentTarget }
    , m_target { origin }
    , m_currentTargetRef { refIfNotGCObject(currentTarget) }
    , m_targetRef { refIfNotGCObject(origin) }
    , m_closedShadowDepth { closedShadowDepth }
    , m_type { type }
{
    ASSERT(node ? type == Type::Window : type == Type::Normal);
    ASSERT(!isUnreachableNode(m_target));
}

inline void EventContext::setRelatedTarget(Node* relatedTarget)
{
    ASSERT(!isUnreachableNode(relatedTarget));
    m_relatedTarget = relatedTarget;
    m_relatedTargetIsSet = true;
}

#if ENABLE(TOUCH_EVENTS)

inline TouchList& EventContext::touchList(TouchListType type)
{
    switch (type) {
    case TouchListType::Touches:
        return *m_touches;
    case TouchListType::TargetTouches:
        return *m_targetTouches;
    case TouchListType::ChangedTouches:
        return *m_changedTouches;
    }
    ASSERT_NOT_REACHED();
    return *m_touches;
}

#endif

} // namespace WebCore
