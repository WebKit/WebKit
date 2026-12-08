/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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
#include "Scheduler.h"

#include "AbortSignal.h"
#include "ContextDestructionObserverInlines.h"
#include "EventLoop.h"
#include "JSDOMConvertAny.h"
#include "JSDOMGlobalObject.h"
#include "JSDOMPromiseDeferred.h"
#include "JSValueInWrappedObjectInlines.h"
#include "SchedulerPostTaskCallback.h"
#include "SchedulerPostTaskOptions.h"
#include "ScriptExecutionContext.h"
#include <JavaScriptCore/JSCJSValueInlines.h>
#include <JavaScriptCore/TopExceptionScope.h>
#include <wtf/RefCounted.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(Scheduler);

Ref<Scheduler> Scheduler::create(ScriptExecutionContext* context)
{
    return adoptRef(*new Scheduler(context));
}

Scheduler::Scheduler(ScriptExecutionContext* context)
    : ContextDestructionObserver(context)
{
}

Scheduler::~Scheduler() = default;

// Single owner of SchedulerPostTaskCallback, owned by both the queued task and
// the abort signal through lambda captures. Ensures both are able to release
// SchedulerPostTaskCallback. See https://wicg.github.io/scheduling-apis/#task-handle
class SchedulerTaskHandle final : public RefCounted<SchedulerTaskHandle> {
    WTF_MAKE_TZONE_ALLOCATED(SchedulerTaskHandle);
public:
    static Ref<SchedulerTaskHandle> create(Ref<SchedulerPostTaskCallback>&& callback, Ref<DeferredPromise>&& promise, AbortSignal* signal)
    {
        Ref handle = adoptRef(*new SchedulerTaskHandle(WTF::move(callback), WTF::move(promise)));
        if (signal) {
            handle->m_signal = *signal;
            handle->m_abortAlgorithmIdentifier = signal->addAlgorithm([handle = handle.copyRef()](JSC::JSValue reason) {
                handle->abort(reason);
            });
        }
        return handle;
    }

    void run()
    {
        RefPtr callback = std::exchange(m_callback, nullptr);
        RefPtr promise = m_promise;
        if (!callback)
            return;

        if (auto* globalObject = promise->globalObject()) {
            Ref vm = globalObject->vm();
            JSC::JSLockHolder lock(vm);
            auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);

            auto result = callback->invokeRethrowingException();

            if (auto* exception = scope.exception()) [[unlikely]] {
                scope.clearException();
                promise->reject<IDLAny>(exception->value());
            } else if (result.type() == CallbackResultType::Success)
                promise->resolve<IDLAny>(result.releaseReturnValue());
        }
        m_promise = nullptr;

        if (RefPtr signal = m_signal)
            signal->removeAlgorithm(m_abortAlgorithmIdentifier);
    }

private:
    SchedulerTaskHandle(Ref<SchedulerPostTaskCallback>&& callback, Ref<DeferredPromise>&& promise)
        : m_callback(WTF::move(callback))
        , m_promise(WTF::move(promise))
    {
    }

    void abort(JSC::JSValue reason)
    {
        // FIXME: Remove the task from its queue
        m_callback = nullptr;
        if (RefPtr promise = std::exchange(m_promise, nullptr))
            promise->reject<IDLAny>(reason);
    }

    RefPtr<SchedulerPostTaskCallback> m_callback;
    RefPtr<DeferredPromise> m_promise;
    WeakPtr<AbortSignal, WeakPtrImplWithEventTargetData> m_signal;
    uint32_t m_abortAlgorithmIdentifier { 0 };
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(SchedulerTaskHandle);

// https://wicg.github.io/scheduling-apis/#dom-scheduler-posttask
void Scheduler::postTask(Ref<SchedulerPostTaskCallback>&& callback, SchedulerPostTaskOptions&& options, Ref<DeferredPromise>&& promise)
{
    RefPtr context = scriptExecutionContext();
    if (!context)
        return;

    RefPtr signal = WTF::move(options.signal);
    if (signal && signal->aborted()) {
        promise->reject<IDLAny>(signal->reason().getValue());
        return;
    }

    auto priority = options.priority.value_or(TaskPriority::UserVisible);

    // FIXME: Support options.delay.
    protect(context->eventLoop())->queueTask(TaskSource::PostedTask, [handle = SchedulerTaskHandle::create(WTF::move(callback), WTF::move(promise), signal.get())] {
        handle->run();
    }, priority);
}

// https://wicg.github.io/scheduling-apis/#dom-scheduler-yield
void Scheduler::yield(DOMPromiseDeferred<void>&& promise)
{
    // FIXME: Implement yielding to the event loop.
    promise.reject(ExceptionCode::NotSupportedError, "scheduler.yield() is not implemented yet"_s);
}

} // namespace WebCore
