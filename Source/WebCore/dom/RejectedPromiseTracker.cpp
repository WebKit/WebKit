/*
 * Copyright (C) 2017-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2017 Yusuke Suzuki <utatane.tea@gmail.com>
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
#include "RejectedPromiseTracker.h"

#include "EventLoop.h"
#include "EventNames.h"
#include "EventTarget.h"
#include "EventTargetInlines.h"
#include "JSDOMGlobalObject.h"
#include "JSDOMPromise.h"
#include "Microtasks.h"
#include "Node.h"
#include "PromiseRejectionEvent.h"
#include "ScriptExecutionContext.h"
#include "WebCoreJSClientData.h"
#include <JavaScriptCore/Exception.h>
#include <JavaScriptCore/HeapInlines.h>
#include <JavaScriptCore/JSCJSValueInlines.h>
#include <JavaScriptCore/JSGlobalObject.h>
#include <JavaScriptCore/JSPromise.h>
#include <JavaScriptCore/ScriptCallStack.h>
#include <JavaScriptCore/ScriptCallStackFactory.h>
#include <JavaScriptCore/Strong.h>
#include <JavaScriptCore/StrongInlines.h>
#include <JavaScriptCore/Weak.h>
#include <JavaScriptCore/WeakGCMapInlines.h>
#include <JavaScriptCore/WeakInlines.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {
using namespace JSC;
using namespace Inspector;

WTF_MAKE_TZONE_ALLOCATED_IMPL(RejectedPromiseTracker);

class UnhandledPromise {
    WTF_MAKE_NONCOPYABLE(UnhandledPromise);
public:
    UnhandledPromise(JSDOMGlobalObject& globalObject, JSPromise& promise, RefPtr<ScriptCallStack>&& stack, String&& unmaskedSourceURL)
        : m_promise(DOMPromise::create(globalObject, promise))
        , m_stack(WTF::move(stack))
        , m_unmaskedSourceURL(WTF::move(unmaskedSourceURL))
    {
    }

    UnhandledPromise(UnhandledPromise&&) = default;

    NODELETE ScriptCallStack* callStack()
    {
        return m_stack.get();
    }

    NODELETE DOMPromise& promise()
    {
        return m_promise.get();
    }

    bool isPendingFor(const JSPromise& promise) const
    {
        return !m_promise->isSuspended() && m_promise->promise() == &promise;
    }

    NODELETE const String& unmaskedSourceURL() const LIFETIME_BOUND { return m_unmaskedSourceURL; }

private:
    const Ref<DOMPromise> m_promise;
    const RefPtr<ScriptCallStack> m_stack;
    String m_unmaskedSourceURL;
};


RejectedPromiseTracker::RejectedPromiseTracker(ScriptExecutionContext& context, JSC::VM& vm)
    : m_context(context)
    , m_outstandingRejectedPromises(vm)
{
}

RejectedPromiseTracker::~RejectedPromiseTracker() = default;

static RefPtr<ScriptCallStack> createScriptCallStackFromReason(JSGlobalObject& lexicalGlobalObject, JSValue reason)
{
    // Always capture a stack from the exception if this rejection was an exception.
    if (auto* exception = lexicalGlobalObject.vm().lastException()) {
        if (exception->value() == reason)
            return createScriptCallStackFromException(&lexicalGlobalObject, exception);
    }

    // Otherwise, only capture a stack if a debugger is open.
    if (lexicalGlobalObject.debugger())
        return createScriptCallStack(&lexicalGlobalObject);

    return nullptr;
}

void RejectedPromiseTracker::promiseRejected(JSDOMGlobalObject& globalObject, JSPromise& promise)
{
    // https://html.spec.whatwg.org/multipage/webappapis.html#the-hostpromiserejectiontracker-implementation

    JSValue reason = promise.result();

    String unmaskedURL;
    if (globalObject.hasScriptErrorCallbacks()) {
        // Capture the unmasked source URL now while vm.lastException() is still set.
        // The JSC::Exception is not kept alive past this point, so it won't be available
        // when reportUnhandledRejections runs asynchronously via a posted task.
        if (auto* exception = globalObject.vm().lastException(); exception && exception->value() == reason)
            unmaskedURL = unmaskedSourceURLFromException(*exception, globalObject.vm());
    }

    // A stale entry can share this address if its promise was collected after its DOMPromise was cleared.
    // Remove it first so that the new entry is ordered by its own rejection.
    m_aboutToBeNotifiedRejectedPromises.remove(&promise);
    m_aboutToBeNotifiedRejectedPromises.add(&promise, UnhandledPromise { globalObject, promise, createScriptCallStackFromReason(globalObject, reason), WTF::move(unmaskedURL) });
    m_context->eventLoop().microtaskQueue().didQueueRejectedPromiseNotification();
}

void RejectedPromiseTracker::promiseHandled(JSDOMGlobalObject& globalObject, JSPromise& promise)
{
    // https://html.spec.whatwg.org/multipage/webappapis.html#the-hostpromiserejectiontracker-implementation

    if (auto it = m_aboutToBeNotifiedRejectedPromises.find(&promise); it != m_aboutToBeNotifiedRejectedPromises.end() && it->value.isPendingFor(promise)) {
        m_aboutToBeNotifiedRejectedPromises.remove(it);
        return;
    }

    if (!m_outstandingRejectedPromises.remove(&promise))
        return;

    m_context->postTask([rejectedPromise = DOMPromise::create(globalObject, promise)](ScriptExecutionContext& context) mutable {
        if (CheckedPtr tracker = context.rejectedPromiseTracker())
            tracker->reportRejectionHandled(WTF::move(rejectedPromise));
    });
}

void RejectedPromiseTracker::processQueueSoon()
{
    // https://html.spec.whatwg.org/multipage/webappapis.html#notify-about-rejected-promises

    if (m_aboutToBeNotifiedRejectedPromises.isEmpty())
        return;

    m_context->postTask([items = std::exchange(m_aboutToBeNotifiedRejectedPromises, { })](ScriptExecutionContext& context) mutable {
        if (CheckedPtr tracker = context.rejectedPromiseTracker())
            tracker->reportUnhandledRejections(WTF::move(items));
    });
}

void RejectedPromiseTracker::reportUnhandledRejections(UnhandledPromiseMap&& unhandledPromises)
{
    // https://html.spec.whatwg.org/multipage/webappapis.html#unhandled-promise-rejections

    Ref vm = m_context->vm();
    JSC::JSLockHolder lock(vm);

    for (auto& unhandledPromise : unhandledPromises.values()) {
        Ref domPromise = unhandledPromise.promise();
        if (domPromise->isSuspended())
            continue;
        auto& lexicalGlobalObject = *domPromise->globalObject();
        auto& promise = *domPromise->promise();

        if (promise.isHandled())
            continue;

        auto initializer = PromiseRejectionEvent::Init {
            { false, true, false },
            WTF::move(domPromise),
            promise.result(),
        };
        auto& event = PromiseRejectionEvent::create(lexicalGlobalObject, eventNames().unhandledrejectionEvent, WTF::move(initializer));
        RefPtr target = m_context->errorEventTarget();
        target->dispatchEvent(event);

        if (!event.defaultPrevented())
            m_context->reportUnhandledPromiseRejection(lexicalGlobalObject, promise, unhandledPromise.callStack(), unhandledPromise.unmaskedSourceURL());

        if (!promise.isHandled())
            m_outstandingRejectedPromises.set(&promise, &promise);
    }
}

void RejectedPromiseTracker::reportRejectionHandled(Ref<DOMPromise>&& rejectedPromise)
{
    // https://html.spec.whatwg.org/multipage/webappapis.html#the-hostpromiserejectiontracker-implementation

    Ref vm = m_context->vm();
    JSC::JSLockHolder lock(vm);

    if (rejectedPromise->isSuspended())
        return;

    auto* globalObject = rejectedPromise->globalObject();
    if (!globalObject)
        return;

    auto& promise = *rejectedPromise->promise();

    auto initializer = PromiseRejectionEvent::Init {
        { false, false, false },
        WTF::move(rejectedPromise),
        promise.result(),
    };
    auto& event = PromiseRejectionEvent::create(*globalObject, eventNames().rejectionhandledEvent, WTF::move(initializer));
    RefPtr target = m_context->errorEventTarget();
    target->dispatchEvent(event);
}

} // namespace WebCore
