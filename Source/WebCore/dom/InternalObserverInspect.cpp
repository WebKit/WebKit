/*
 * Copyright (C) 2024 Marais Rossouw <me@marais.co>. All rights reserved.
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
#include "InternalObserverInspect.h"

#include "ContextDestructionObserverInlines.h"
#include "InternalObserver.h"
#include "JSSubscriptionObserverCallback.h"
#include "Observable.h"
#include "ObservableInspector.h"
#include "ScriptExecutionContext.h"
#include "SubscribeOptions.h"
#include "Subscriber.h"
#include "SubscriberCallback.h"
#include <JavaScriptCore/JSCJSValueInlines.h>
#include <JavaScriptCore/TopExceptionScope.h>

namespace WebCore {

class InternalObserverInspect final : public InternalObserver {
public:
    static Ref<InternalObserverInspect> create(ScriptExecutionContext& context, Ref<Subscriber>&& subscriber, ObservableInspector&& inspector)
    {
        Ref internalObserver = adoptRef(*new InternalObserverInspect(context, WTF::move(subscriber), WTF::move(inspector)));
        internalObserver->suspendIfNeeded();
        return internalObserver;
    }

    class SubscriberCallbackInspect final : public SubscriberCallback {
    public:
        static Ref<SubscriberCallbackInspect> create(ScriptExecutionContext& context, Ref<Observable>&& source, ObservableInspector&& inspector)
        {
            return adoptRef(*new SubscriberCallbackInspect(context, WTF::move(source), WTF::move(inspector)));
        }

        CallbackResult<void> invoke(Subscriber& subscriber) final
        {
            RefPtr context = scriptExecutionContext();

            if (!context) {
                subscriber.complete();
                return { };
            }

            if (RefPtr subscribe = m_inspector.subscribe) {
                auto* globalObject = protect(scriptExecutionContext())->globalObject();
                ASSERT(globalObject);

                Ref vm = globalObject->vm();

                JSC::JSLockHolder lock(vm);
                auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);

                subscribe->invokeRethrowingException();

                JSC::Exception* exception = scope.exception();
                if (exception) [[unlikely]] {
                    scope.clearException();
                    subscriber.error(exception->value());
                    return { };
                }
            }

            Ref inspect = InternalObserverInspect::create(*context, subscriber, ObservableInspector { m_inspector });
            Ref { m_sourceObservable }->subscribeInternal(*context, WTF::move(inspect), SubscribeOptions { &subscriber.signal() });

            return { };
        }

        CallbackResult<void> invokeRethrowingException(Subscriber& subscriber) final
        {
            return invoke(subscriber);
        }

    private:
        bool hasCallback() const final { return true; }

        SubscriberCallbackInspect(ScriptExecutionContext& context, Ref<Observable>&& source, ObservableInspector&& inspector)
            : SubscriberCallback(&context)
            , m_sourceObservable(WTF::move(source))
            , m_inspector(WTF::move(inspector))
        { }

        // Called by the wrapper of the Observable that owns this callback. The source Observable can
        // outlive its own wrapper, so its callbacks are visited from here.
        void visitJSFunctionInGCThread(JSC::AbstractSlotVisitor& visitor) final { visitInGCThread(visitor); }
        void visitJSFunctionInGCThread(JSC::SlotVisitor& visitor) final { visitInGCThread(visitor); }

        template<typename Visitor> void visitInGCThread(Visitor& visitor)
        {
            // Do not ref anything in this function, which runs in a GC thread concurrently to the main thread.
            SUPPRESS_UNRETAINED_ARG m_sourceObservable->visitAdditionalChildrenInGCThread(visitor);
            if (m_inspector.next)
                SUPPRESS_UNCOUNTED_ARG m_inspector.next->visitJSFunctionInGCThread(visitor);
            if (m_inspector.error)
                SUPPRESS_UNCOUNTED_ARG m_inspector.error->visitJSFunctionInGCThread(visitor);
            if (m_inspector.complete)
                SUPPRESS_UNCOUNTED_ARG m_inspector.complete->visitJSFunctionInGCThread(visitor);
            if (m_inspector.subscribe)
                SUPPRESS_UNCOUNTED_ARG m_inspector.subscribe->visitJSFunctionInGCThread(visitor);
            if (m_inspector.abort)
                SUPPRESS_UNCOUNTED_ARG m_inspector.abort->visitJSFunctionInGCThread(visitor);
        }

        const Ref<Observable> m_sourceObservable;
        const ObservableInspector m_inspector;
    };

private:
    void next(JSC::JSValue value) final
    {
        if (RefPtr next = m_inspector.next) {
            Ref vm = this->vm();
            JSC::JSLockHolder lock(vm);
            auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);

            next->invokeRethrowingException(value);

            JSC::Exception* exception = scope.exception();
            if (exception) [[unlikely]] {
                scope.clearException();
                protect(m_subscriber)->error(exception->value());
                return;
            }
        }

        protect(m_subscriber)->next(value);
    }

    void error(JSC::JSValue value) final
    {
        removeAbortHandler();

        if (RefPtr error = m_inspector.error) {
            Ref vm = this->vm();
            JSC::JSLockHolder lock(vm);
            auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);

            error->invokeRethrowingException(value);

            JSC::Exception* exception = scope.exception();
            if (exception) [[unlikely]] {
                scope.clearException();
                protect(m_subscriber)->error(exception->value());
                return;
            }
        }

        protect(m_subscriber)->error(value);
    }

    void complete() final
    {
        InternalObserver::complete();

        removeAbortHandler();

        if (RefPtr complete = m_inspector.complete) {
            Ref vm = this->vm();
            JSC::JSLockHolder lock(vm);
            auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);

            complete->invokeRethrowingException();

            JSC::Exception* exception = scope.exception();
            if (exception) [[unlikely]] {
                scope.clearException();
                protect(m_subscriber)->error(exception->value());
                return;
            }
        }

        protect(m_subscriber)->complete();
    }

    void visitAdditionalChildrenInGCThread(JSC::AbstractSlotVisitor& visitor) const final
    {
        m_subscriber->visitAdditionalChildrenInGCThread(visitor);
        if (m_inspector.next)
            SUPPRESS_UNCOUNTED_ARG m_inspector.next->visitJSFunctionInGCThread(visitor);
        if (m_inspector.error)
            SUPPRESS_UNCOUNTED_ARG m_inspector.error->visitJSFunctionInGCThread(visitor);
        if (m_inspector.complete)
            SUPPRESS_UNCOUNTED_ARG m_inspector.complete->visitJSFunctionInGCThread(visitor);
        if (m_inspector.subscribe)
            SUPPRESS_UNCOUNTED_ARG m_inspector.subscribe->visitJSFunctionInGCThread(visitor);
        if (m_inspector.abort)
            SUPPRESS_UNCOUNTED_ARG m_inspector.abort->visitJSFunctionInGCThread(visitor);
    }

    void removeAbortHandler()
    {
        if (!m_abortAlgorithmHandler)
            return;

        auto handle = std::exchange(m_abortAlgorithmHandler, std::nullopt);
        m_subscriber->signal().removeAlgorithm(*handle);
    }

    JSC::VM& vm() const
    {
        auto* globalObject = protect(scriptExecutionContext())->globalObject();
        ASSERT(globalObject);
        return globalObject->vm();
    }

    InternalObserverInspect(ScriptExecutionContext& context, Ref<Subscriber>&& subscriber, ObservableInspector&& inspector)
        : InternalObserver(context)
        , m_subscriber(WTF::move(subscriber))
        , m_inspector(WTF::move(inspector))
    {
        if (RefPtr abort = m_inspector.abort) {
            Ref signal = m_subscriber->signal();
            m_abortAlgorithmHandler = signal->addAlgorithm([abort = WTF::move(abort)](JSC::JSValue reason) {
                abort->invoke(reason);
            });
        }
    }

    const Ref<Subscriber> m_subscriber;
    const ObservableInspector m_inspector;
    std::optional<uint32_t> m_abortAlgorithmHandler;
};

Ref<SubscriberCallback> createSubscriberCallbackInspect(ScriptExecutionContext& context, Ref<Observable>&& observable, RefPtr<JSSubscriptionObserverCallback>&& next)
{
    return InternalObserverInspect::SubscriberCallbackInspect::create(context, WTF::move(observable), ObservableInspector { .next = WTF::move(next) });
}

Ref<SubscriberCallback> createSubscriberCallbackInspect(ScriptExecutionContext& context, Ref<Observable>&& observable, ObservableInspector&& inspector)
{
    return InternalObserverInspect::SubscriberCallbackInspect::create(context, WTF::move(observable), WTF::move(inspector));
}

} // namespace WebCore
