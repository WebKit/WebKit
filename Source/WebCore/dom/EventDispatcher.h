/*
 * Copyright (C) 2011-2013 Google Inc. All rights reserved.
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

#include "Node.h"
#include <WebCore/GCRootedContainers.h>
#include <concepts>
#include <wtf/Borrow.h>
#include <wtf/Forward.h>

namespace WebCore {

class Element;
class Event;
class EventTarget;

class EventDispatcher {
public:
    // https://dom.spec.whatwg.org/#concept-event-dispatch
    // Targets with a parent, such as IDBRequest, expose DOM's "get the parent" as eventParent().
    template<typename Target>
    static void dispatchEvent(Target&, Event&, EventTarget* legacyTargetOverride = nullptr);

    static void dispatchScopedEvent(Node&, Event&);

private:
    static void dispatchEventToNode(Node&, Event&);
    static void dispatchEventToTarget(EventTarget&, Event&, EventTarget* legacyTargetOverride);
    static void dispatchEventToTargets(std::span<EventTarget* const>, Event&);

    template<typename Target>
    static void appendTargetAndParents(GCRootedVector<EventTarget*, 3>&, Target*, const Event&);
};

template<typename Target>
void EventDispatcher::dispatchEvent(Target& target, Event& event, EventTarget* legacyTargetOverride)
{
    if constexpr (std::derived_from<Target, Node>) {
        ASSERT(!legacyTargetOverride);
        dispatchEventToNode(target, event);
    } else if constexpr (requires { target.eventParent(event); }) {
        ASSERT(!legacyTargetOverride);
        GCRootedVector<EventTarget*, 3> path;
        appendTargetAndParents(path, &target, event);
        dispatchEventToTargets(path.span(), event);
    } else {
        if constexpr (std::same_as<Target, EventTarget>) {
            if (is<Node>(target)) {
                ASSERT(!legacyTargetOverride);
                dispatchEventToNode(downcast<Node>(target), event);
                return;
            }
        }
        dispatchEventToTarget(target, event, legacyTargetOverride);
    }
}

template<typename Target>
void EventDispatcher::appendTargetAndParents(GCRootedVector<EventTarget*, 3>& path, Target* target, const Event& event)
{
    if (!target)
        return;
    path.append(target);
    if constexpr (requires { target->eventParent(event); })
        appendTargetAndParents(path, protect(target->eventParent(event)).get(), event);
}

} // namespace WebCore
