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
#include "Subscriber.h"

#include "AbortSignal.h"
#include "ContextDestructionObserverInlines.h"
#include "Document.h"
#include "InternalObserver.h"
#include "JSDOMExceptionHandling.h"
#include "JSValueInWrappedObjectInlines.h"
#include "ScriptWrappableInlines.h"
#include "SubscriberCallback.h"
#include "SubscriptionObserverCallback.h"
#include "WebCoreOpaqueRootInlines.h"
#include <JavaScriptCore/Exception.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

Ref<Subscriber> Subscriber::create(ScriptExecutionContext& context, Ref<InternalObserver>&& observer, const SubscribeOptions& options)
{
    return adoptRef(*new Subscriber(context, WTF::move(observer), options));
}

Subscriber::Subscriber(ScriptExecutionContext& context, Ref<InternalObserver>&& observer, const SubscribeOptions& options)
    : ActiveDOMObject(&context)
    , m_signal(AbortSignal::create(&context))
    , m_observer(observer)
    , m_options(options)
{
    m_observer->setSubscriber(*this);
    followSignal(m_signal);
    if (RefPtr signal = options.signal)
        followSignal(*signal);
    suspendIfNeeded();
}

void Subscriber::next(JSC::JSValue value)
{
    if (!isActive())
        return;

    m_observer->next(value);
}

void Subscriber::error(JSC::JSValue error)
{
    if (!m_active) {
        reportErrorObject(error);
        return;
    }

    if (isInactiveDocument())
        return;

    close(error);

    m_observer->error(error);
}

void Subscriber::complete()
{
    if (!isActive())
        return;

    close(JSC::jsUndefined());

    m_observer->complete();
}

void Subscriber::addTeardown(Ref<VoidCallback> callback)
{
    if (isInactiveDocument())
        return;

    if (m_active) {
        Locker locker { m_teardownsLock };
        m_teardowns.append(callback);
    } else
        callback->invoke();
}

void Subscriber::followSignal(AbortSignal& signal)
{
    if (signal.aborted())
        close(signal.reason().getValue());
    else {
        signal.addAlgorithm([weakThis = WeakPtr { *this }](JSC::JSValue reason) {
            if (RefPtr subscriber = weakThis.get())
                subscriber->close(reason);
        });
    }
}

void Subscriber::close(JSC::JSValue reason)
{
    if (!m_active || !scriptExecutionContext())
        return;

    m_active = false;

    m_signal->signalAbort(reason);

    // The teardowns run script, which can collect garbage, and the GC visits m_teardowns under m_teardownsLock
    // (visitAdditionalChildrenInGCThread), so they must not run with the lock held: the collection would wait for
    // the lock forever. They stay in m_teardowns while they run, so the ones that have not run yet stay visited.
    // addTeardown() does not append once the subscriber is inactive.
    Vector<Ref<VoidCallback>> teardowns;
    {
        Locker locker { m_teardownsLock };
        teardowns = m_teardowns;
    }
    for (Ref teardown : teardowns | std::views::reverse) {
        if (!isInactiveDocument())
            teardown->invoke();
    }

    stop();
}

bool Subscriber::isInactiveDocument() const
{
    auto* document = dynamicDowncast<Document>(scriptExecutionContext());
    return (document && !document->isFullyActive());
}

void Subscriber::reportErrorObject(JSC::JSValue value)
{
    RefPtr context = scriptExecutionContext();
    if (!context)
        return;

    auto* globalObject = context->globalObject();
    if (!globalObject)
        return;

    Ref vm = globalObject->vm();
    JSC::JSLockHolder lock(vm);

    reportException(globalObject, JSC::Exception::create(vm, value));
}

template<typename Visitor>
void Subscriber::visitAdditionalChildrenInGCThread(Visitor& visitor)
{
    // Do not ref anything in this function, which runs in a GC thread concurrently to the main thread.
    {
        Locker locker { m_teardownsLock };
        SUPPRESS_UNCOUNTED_LOCAL for (auto& teardown : m_teardowns)
            SUPPRESS_UNCOUNTED_ARG teardown->visitJSFunctionInGCThread(visitor);
    }

    SUPPRESS_UNRETAINED_ARG m_observer->visitAdditionalChildrenInGCThread(visitor);

    // Keeps the wrapper of `signal` (and so its abort event listeners) alive while this Subscriber is.
    SUPPRESS_UNRETAINED_ARG addWebCoreOpaqueRoot(visitor, m_signal.get());
}

DEFINE_VISIT_ADDITIONAL_CHILDREN_IN_GC_THREAD(Subscriber);

Subscriber::~Subscriber() = default;

WTF_MAKE_TZONE_ALLOCATED_IMPL(Subscriber);

} // namespace WebCore
