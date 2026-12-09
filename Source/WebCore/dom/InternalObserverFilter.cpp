/*
 * Copyright (C) 2024 Keith Cirkel <webkit@keithcirkel.co.uk>. All rights reserved.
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
#include "InternalObserverFilter.h"

#include "ContextDestructionObserverInlines.h"
#include "InternalObserver.h"
#include "Observable.h"
#include "PredicateCallback.h"
#include "ScriptExecutionContext.h"
#include "SubscribeOptions.h"
#include "Subscriber.h"
#include "SubscriberCallback.h"
#include <JavaScriptCore/JSCJSValueInlines.h>
#include <JavaScriptCore/TopExceptionScope.h>

namespace WebCore {

class InternalObserverFilter final : public InternalObserver {
public:
    static Ref<InternalObserverFilter> create(ScriptExecutionContext& context, Ref<Subscriber> subscriber, Ref<PredicateCallback> predicate)
    {
        Ref internalObserver = adoptRef(*new InternalObserverFilter(context, subscriber, predicate));
        internalObserver->suspendIfNeeded();
        return internalObserver;
    }

    class SubscriberCallbackFilter final : public SubscriberCallback {
    public:
        static Ref<SubscriberCallbackFilter> create(ScriptExecutionContext& context, Ref<Observable> source, Ref<PredicateCallback> predicate)
        {
            return adoptRef(*new InternalObserverFilter::SubscriberCallbackFilter(context, source, predicate));
        }

        CallbackResult<void> invoke(Subscriber& subscriber) final
        {
            RefPtr context = scriptExecutionContext();

            if (!context) {
                subscriber.complete();
                return { };
            }

            SubscribeOptions options;
            options.signal = subscriber.signal();
            m_sourceObservable->subscribeInternal(*context, InternalObserverFilter::create(*context, subscriber, m_predicate), WTF::move(options));

            return { };
        }

        CallbackResult<void> invokeRethrowingException(Subscriber& subscriber) final
        {
            return invoke(subscriber);
        }

    private:
        SubscriberCallbackFilter(ScriptExecutionContext& context, Ref<Observable> source, Ref<PredicateCallback> predicate)
            : SubscriberCallback(&context)
            , m_sourceObservable(source)
            , m_predicate(predicate)
        { }

        bool hasCallback() const final { return true; }

        // Called by the wrapper of the Observable that owns this callback. The source Observable can
        // outlive its own wrapper, so its callbacks are visited from here.
        void visitJSFunctionInGCThread(JSC::AbstractSlotVisitor& visitor) final { visitInGCThread(visitor); }
        void visitJSFunctionInGCThread(JSC::SlotVisitor& visitor) final { visitInGCThread(visitor); }

        template<typename Visitor> void visitInGCThread(Visitor& visitor)
        {
            // Do not ref anything in this function, which runs in a GC thread concurrently to the main thread.
            SUPPRESS_UNRETAINED_ARG m_sourceObservable->visitAdditionalChildrenInGCThread(visitor);
            SUPPRESS_UNRETAINED_ARG m_predicate->visitJSFunctionInGCThread(visitor);
        }

        const Ref<Observable> m_sourceObservable;
        const Ref<PredicateCallback> m_predicate;
    };

private:
    void next(JSC::JSValue value) final
    {
        RefPtr context = scriptExecutionContext();
        if (!context)
            return;

        Ref vm = context->globalObject()->vm();
        JSC::JSLockHolder lock(vm);

        auto matches = false;

        // The exception is not reported, instead it is forwarded to the
        // error handler.
        JSC::Exception* previousException = nullptr;
        {
            auto catchScope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
            auto result = protect(m_predicate)->invokeRethrowingException(value, m_idx);
            previousException = catchScope.exception();
            if (previousException) {
                catchScope.clearException();
                protect(m_subscriber)->error(previousException->value());
                return;
            }

            if (result.type() == CallbackResultType::Success)
                matches = result.releaseReturnValue();
        }

        m_idx += 1;

        if (matches)
            protect(m_subscriber)->next(value);
    }

    void error(JSC::JSValue value) final
    {
        protect(m_subscriber)->error(value);
    }

    void complete() final
    {
        InternalObserver::complete();
        protect(m_subscriber)->complete();
    }

    void visitAdditionalChildrenInGCThread(JSC::AbstractSlotVisitor& visitor) const final
    {
        m_subscriber->visitAdditionalChildrenInGCThread(visitor);
        m_predicate->visitJSFunctionInGCThread(visitor);
    }

    InternalObserverFilter(ScriptExecutionContext& context, Ref<Subscriber> subscriber, Ref<PredicateCallback> predicate)
        : InternalObserver(context)
        , m_subscriber(subscriber)
        , m_predicate(predicate)
    { }

    const Ref<Subscriber> m_subscriber;
    const Ref<PredicateCallback> m_predicate;
    uint64_t m_idx { 0 };
};

Ref<SubscriberCallback> createSubscriberCallbackFilter(ScriptExecutionContext& context, Ref<Observable> observable, Ref<PredicateCallback> predicate)
{
    return InternalObserverFilter::SubscriberCallbackFilter::create(context, observable, predicate);
}

} // namespace WebCore
