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

#include "config.h"
#include "EventContext.h"

#include "Document.h"
#include "EventNames.h"
#include "FocusEvent.h"
#include "GCMember.h"
#include "HTMLFieldSetElement.h"
#include "HTMLFormElement.h"
#include "LocalDOMWindow.h"
#include "MouseEvent.h"
#include "NodeLink.h"
#include "TouchEvent.h"
#include <JavaScriptCore/AbstractSlotVisitor.h>

namespace WebCore {

void EventContext::handleLocalEvents(Event& event, EventInvokePhase phase) const
{
    // GC DOM: no pins. The EventPath roots the nodes and GC targets of its contexts (EventPath.h), and the event's
    // GCMembers keep them alive from the store on.
    event.setTarget(m_target);

    // GC DOM: event.currentTarget is a GCMember, so each store is a write barrier on the event's cell (and a ref for a
    // refcounted target). Only a listener of this context can observe it: nothing else reads it during the dispatch,
    // and resetAfterDispatch() clears it. So a node context whose node has no listeners skips the store.
    //  - hasEventTargetData() is read when the context is reached, so a listener that an earlier listener added to this
    //    node fires, and sees the right currentTarget.
    //  - The listeners that fire are m_node's. For an SVG <use> instance that is the instance, which holds the copied
    //    listeners, not the <use> element that is currentTarget.
    //  - Every other context still sets currentTarget: a form element (the nested submit/reset check below runs without
    //    listeners), and touch, window and node-less contexts.
    //  - event.target and relatedTarget are still set at every context, because they stay observable after the
    //    dispatch.
    bool isNodeContextWithoutListeners = m_node && (m_type == Type::Normal || m_type == Type::MouseOrFocus)
        && !m_contextNodeIsFormElement && !m_node->hasEventTargetData();
    if (!isNodeContextWithoutListeners)
        event.setCurrentTarget(m_currentTarget, m_currentTargetIsInShadowTree);

    if (m_relatedTargetIsSet) {
        ASSERT(!m_relatedTarget || isMouseOrFocusEventContext() || isWindowContext());
        event.setRelatedTarget(m_relatedTarget);
    }

#if ENABLE(TOUCH_EVENTS)
    if (m_type == Type::Touch) {

#if ASSERT_ENABLED
        auto checkReachability = [&](const Ref<TouchList>& touchList) {
            size_t length = touchList->length();
            for (size_t i = 0; i < length; ++i)
                ASSERT(!isUnreachableNode(downcast<Node>(touchList->item(i)->target())));
        };
        checkReachability(*m_touches);
        checkReachability(*m_targetTouches);
        checkReachability(*m_changedTouches);
#endif

        auto& touchEvent = downcast<TouchEvent>(event);
        touchEvent.setTouches(m_touches.get());
        touchEvent.setTargetTouches(m_targetTouches.get());
        touchEvent.setChangedTouches(m_changedTouches.get());
    }
#endif

    if (isNodeContextWithoutListeners)
        return;

    if (!m_node) {
        protect(currentTarget())->fireEventListeners(event, phase);
        return;
    }

    if (m_type == Type::Window) [[unlikely]] {
        protect(currentTarget())->fireEventListeners(event, phase);
        return;
    }

    if (m_contextNodeIsFormElement) [[unlikely]] {
        ASSERT(is<HTMLFormElement>(*m_node));
        auto& eventNames = WebCore::eventNames();
        if ((event.type() == eventNames.submitEvent || event.type() == eventNames.resetEvent)
            && event.eventPhase() != Event::CAPTURING_PHASE && event.target() != m_node && is<Node>(event.target())) {
            event.stopPropagation();
            return;
        }
    }

    if (!m_node->hasEventTargetData())
        return;

    node()->fireEventListeners(event, phase);
}

void EventContext::visitGCReferences(JSC::AbstractSlotVisitor& visitor) const
{
    // Reads only this context's fields, never the referents. A target without a ref is a GC object (EventContext.h).
    if (m_node)
        visitor.appendUnbarriered(gcCellForNode(*m_node));
    if (m_currentTarget && !m_currentTargetRef)
        visitor.appendUnbarriered(GCMemberTraits<EventTarget>::gcCellForGCObject(*m_currentTarget));
    if (m_target && !m_targetRef)
        visitor.appendUnbarriered(GCMemberTraits<EventTarget>::gcCellForGCObject(*m_target));
    if (m_relatedTarget)
        visitor.appendUnbarriered(gcCellForNode(*m_relatedTarget));
}

#if ENABLE(TOUCH_EVENTS)

void EventContext::initializeTouchLists()
{
    m_touches = TouchList::create();
    m_targetTouches = TouchList::create();
    m_changedTouches = TouchList::create();
}

#endif // ENABLE(TOUCH_EVENTS)

#if ASSERT_ENABLED

bool EventContext::isUnreachableNode(EventTarget* target) const
{
    // FIXME: Checks also for SVG elements.
    auto* node = dynamicDowncast<Node>(target);
    return node && !node->isSVGElement() && m_node && m_node->isClosedShadowHidden(*node);
}

#endif

}
