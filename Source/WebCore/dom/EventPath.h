/*
 * Copyright (C) 2013 Google Inc. All rights reserved.
 * Copyright (C) 2013-2017 Apple Inc. All rights reserved.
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
 */

#pragma once

#include "EventContext.h"
#include "GCDOMHeap.h"
#include "PseudoElement.h"
#include "SVGElement.h"
#include "SVGUseElement.h"
#include <wtf/Forward.h>
#include <wtf/Vector.h>
#include <wtf/WeakPtr.h>

namespace WebCore {

class Touch;

// GC DOM: an EventPath is a local, and it roots the nodes and GC targets its contexts point to (EventContext.h), without
// pins:
//  - While the contexts are in m_path's inline buffer (in this object, on the stack), the conservative scan finds them.
//  - The append that goes past the inline capacity moves them to a heap buffer, and registers the path with the node
//    heap before anything can collect (append()).
//  - From then until ~EventPath(), visitContexts() marks them at every GC (GCRootedStackObjectBase, GCDOMHeap.h).
// It cannot be CanMakeCheckedPtr (upstream 328528@main heap-allocated it with makeUniqueRef() for that), because
// CheckedPtr requires TZone heap allocation, and WeakPtr now requires RefPtr or CheckedPtr; so Event::m_eventPath
// is a raw pointer, cleared by Event::resetAfterDispatch() before the path goes out of scope.
class EventPath : private GCRootedStackObjectBase {
    WTF_FORBID_HEAP_ALLOCATION;
public:
    EventPath(Node& origin, Event&);
    explicit EventPath(std::span<EventTarget* const>);
    explicit EventPath(EventTarget&);
    ~EventPath();

    bool isEmpty() const { return m_path.isEmpty(); }
    size_t size() const { return m_path.size(); }
    const EventContext& contextAt(size_t i) const LIFETIME_BOUND { return m_path[i]; }
    EventContext& contextAt(size_t i) LIFETIME_BOUND { return m_path[i]; }
    const EventContext& last() const LIFETIME_BOUND { return m_path.last(); }
    EventContext& last() LIFETIME_BOUND { return m_path.last(); }

    void adjustForDisabledFormControl();

    Vector<Ref<EventTarget>> computePathUnclosedToTarget(const EventTarget&) const;
    Vector<Ref<EventTarget>> computePathTreatingAllShadowRootsAsOpen() const;

    static Node* eventTargetRespectingTargetRules(Node&);

private:
    static constexpr size_t inlineCapacity = 32;

    void append(EventContext&&);
    static void visitContexts(const GCRootedStackObjectBase&, JSC::AbstractSlotVisitor&);

    void buildPath(Node& origin, Event&);
    void setRelatedTarget(Node& origin, Node&);

#if ENABLE(TOUCH_EVENTS)
    void retargetTouch(EventContext::TouchListType, const Touch&);
    void retargetTouchList(EventContext::TouchListType, const TouchList*);
    void retargetTouchLists(const TouchEvent&);
#endif

    Vector<EventContext, inlineCapacity> m_path;
};

inline EventPath::~EventPath()
{
    unregisterIfRegistered(); // Before m_path's buffer is freed.
}

inline Node* EventPath::eventTargetRespectingTargetRules(Node& referenceNode)
{
    if (auto* pseudoElement = dynamicDowncast<PseudoElement>(referenceNode))
        return pseudoElement->hostElement();

    // Events sent to elements inside an SVG use element's shadow tree go to the use element.
    if (auto* svgElement = dynamicDowncast<SVGElement>(referenceNode)) {
        if (auto* useElement = svgElement->correspondingUseElement())
            return useElement;
    }

    return &referenceNode;
}

} // namespace WebCore
