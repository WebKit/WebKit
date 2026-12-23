/*
 * Copyright (C) 2026 Marais Rossouw <me@marais.co>. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "ObservableEventTarget.h"

#include "AbortSignal.h"
#include "DOMWrapperWorld.h"
#include "EventTargetInlines.h"
#include "JSEvent.h"
#include "Observable.h"
#include "ObservableEventListenerOptions.h"
#include "ScriptExecutionContext.h"
#include "Subscriber.h"

namespace WebCore {

class ObservableEventListener final : public EventListener {
public:
    static Ref<ObservableEventListener> create(Subscriber& subscriber, DOMWrapperWorld& world)
    {
        return adoptRef(*new ObservableEventListener(subscriber, world));
    }

private:
    ObservableEventListener(Subscriber& subscriber, DOMWrapperWorld& world)
        : EventListener(CPPEventListenerType)
        , m_subscriber(subscriber)
        , m_world(world)
    {
    }

    void handleEvent(ScriptExecutionContext& context, Event& event) final
    {
        RefPtr world = m_world;
        if (!world || context.isJSExecutionForbidden())
            return;

        JSC::JSLockHolder lock(context.vm());
        auto* globalObject = toJSDOMGlobalObject(context, *world);
        if (!globalObject)
            return;

        m_subscriber->next(toJS(globalObject, globalObject, event));
    }

    // This Subscriber has no JS wrapper, so nothing else keeps its observer's callbacks alive.
    void visitJSFunctionInGCThread(JSC::AbstractSlotVisitor& visitor) final { m_subscriber->visitAdditionalChildrenInGCThread(visitor); }
    void visitJSFunctionInGCThread(JSC::SlotVisitor& visitor) final { m_subscriber->visitAdditionalChildrenInGCThread(visitor); }

    const Ref<Subscriber> m_subscriber;
    // Weak because nothing may hold on to a worker's world once its VM is destroyed.
    const SingleThreadWeakPtr<DOMWrapperWorld> m_world;
};

class SubscriberCallbackEventTarget final : public SubscriberCallback {
public:
    static Ref<SubscriberCallbackEventTarget> create(JSDOMGlobalObject& globalObject, EventTarget& eventTarget, const AtomString& type, const ObservableEventListenerOptions& options)
    {
        return adoptRef(*new SubscriberCallbackEventTarget(globalObject, eventTarget, type, options));
    }

private:
    SubscriberCallbackEventTarget(JSDOMGlobalObject& globalObject, EventTarget& eventTarget, const AtomString& type, const ObservableEventListenerOptions& options)
        : SubscriberCallback(protect(globalObject.scriptExecutionContext()))
        , m_eventTarget(eventTarget)
        , m_world(globalObject.world())
        , m_type(type)
        , m_options(options)
    {
    }

    CallbackResult<void> invoke(Subscriber& subscriber) final
    {
        RefPtr eventTarget = m_eventTarget;
        RefPtr world = m_world;
        if (!eventTarget || !world || subscriber.signal().aborted())
            return { };

        AddEventListenerOptions options;
        options.capture = m_options.capture;
        options.passive = m_options.passive;
        options.signal = subscriber.signal();
        eventTarget->addEventListener(m_type, ObservableEventListener::create(subscriber, *world), options);

        return { };
    }

    CallbackResult<void> invokeRethrowingException(Subscriber& subscriber) final { return invoke(subscriber); }

    bool hasCallback() const final { return true; }

    const WeakPtr<EventTarget, WeakPtrImplWithEventTargetData> m_eventTarget;
    const SingleThreadWeakPtr<DOMWrapperWorld> m_world;
    const AtomString m_type;
    const ObservableEventListenerOptions m_options;
};

Ref<Observable> ObservableEventTarget::when(EventTarget& eventTarget, JSDOMGlobalObject& globalObject, const AtomString& type, const ObservableEventListenerOptions& options)
{
    return Observable::create(SubscriberCallbackEventTarget::create(globalObject, eventTarget, type, options));
}

} // namespace WebCore
