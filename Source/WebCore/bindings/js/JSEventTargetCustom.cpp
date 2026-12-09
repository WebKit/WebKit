/*
 * Copyright (C) 2008-2021 Apple Inc. All rights reserved.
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

#include "config.h"
#include "JSEventTarget.h"

#include "EventTarget.h"
#include "EventTargetHeaders.h"
#include "EventTargetInterfaces.h"
#include "GCObject.h"
#include "JSDOMGCWrapper.h"
#include "JSDOMGlobalObjectInlines.h"
#include "JSDOMWindow.h"
#include "JSEventListener.h"
#include "JSNode.h"
#include "JSWindowProxy.h"
#include "JSWorkerGlobalScope.h"
#include "LocalDOMWindow.h"
#include "WorkerGlobalScope.h"

#if ENABLE(OFFSCREEN_CANVAS)
#include "OffscreenCanvas.h"
#endif

namespace WebCore {
using namespace JSC;

JSValue toJSNewlyCreated(JSGlobalObject*, JSDOMGlobalObject* globalObject, Ref<EventTarget>&& value)
{
    return createWrapper<EventTarget>(globalObject, WTF::move(value));
}

// GC DOM: once Node is GC allocated, node JS classes derive from JSDOMGCWrapper<Node>, and their ClassInfo
// chain does not contain JSEventTarget (whose wrapped() would misread a node cell). Nodes then need their own
// branch; dynamicDowncast<JSNode> is a JSType range check. Before that, nodes are JSEventTargets.
NODELETE EventTarget* JSEventTarget::toWrapped(VM&, JSValue value)
{
    if constexpr (IsGCAllocated<Node>) {
        if (auto* node = dynamicDowncast<JSNode>(value))
            return &node->wrapped();
    }
    if (auto* windowProxy = dynamicDowncast<JSWindowProxy>(value))
        return &windowProxy->wrapped();
    if (auto* window = dynamicDowncast<JSDOMWindow>(value))
        return &window->wrapped();
    if (auto* workerGlobalScope = dynamicDowncast<JSWorkerGlobalScope>(value))
        return &workerGlobalScope->wrapped();
    if (auto* eventTarget = dynamicDowncast<JSEventTarget>(value))
        return &eventTarget->wrapped();
    // A GC-allocated non-node EventTarget (INTERFACE-CHANGES P3G-1). Last, so that other targets pay nothing.
    if (value.isObject())
        return gcEventTargetForWrapper(*asObject(value));
    return nullptr;
}

JSEventTargetWrapper jsEventTargetCast(VM& vm, JSValue thisValue)
{
    if constexpr (IsGCAllocated<Node>) {
        // See JSEventTarget::toWrapped.
        if (auto* node = dynamicDowncast<JSNode>(thisValue))
            return { node->wrapped(), *node };
    }
    if (auto* target = dynamicDowncast<JSEventTarget>(thisValue))
        return { target->wrapped(), *target };
    if (auto* window = toJSDOMGlobalObject<JSDOMWindow>(vm, thisValue))
        return { window->wrapped(), *window };
    if (auto* scope = toJSDOMGlobalObject<JSWorkerGlobalScope>(vm, thisValue))
        return { scope->wrapped(), *scope };
    // See JSEventTarget::toWrapped.
    if (thisValue.isObject()) {
        if (auto* target = gcEventTargetForWrapper(*asObject(thisValue)))
            return { *target, *asObject(thisValue) };
    }
    return { };
}

template<typename Visitor>
void JSEventTarget::visitAdditionalChildrenInGCThread(Visitor& visitor)
{
    wrapped().visitJSEventListenersInGCThread(visitor);
}

DEFINE_VISIT_ADDITIONAL_CHILDREN_IN_GC_THREAD(JSEventTarget);

} // namespace WebCore
