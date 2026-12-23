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
#include "InternalObserverToArray.h"

#include "AbortSignal.h"
#include "Exception.h"
#include "ExceptionCode.h"
#include "InternalObserver.h"
#include "JSDOMConvertAny.h"
#include "JSDOMConvertSequences.h"
#include "JSDOMPromiseDeferred.h"
#include "JSValueInWrappedObjectInlines.h"
#include "Observable.h"
#include "ScriptWrappableInlines.h"
#include "SubscribeOptions.h"
#include "Subscriber.h"
#include <JavaScriptCore/JSArray.h>
#include <JavaScriptCore/JSGlobalObjectInlines.h>

namespace WebCore {

class InternalObserverToArray final : public InternalObserver {
public:
    static Ref<InternalObserverToArray> create(ScriptExecutionContext& context, Ref<DeferredPromise>&& promise)
    {
        Ref internalObserver = adoptRef(*new InternalObserverToArray(context, WTF::move(promise)));
        internalObserver->suspendIfNeeded();
        return internalObserver;
    }

private:
    void next(JSC::JSValue value) final
    {
        auto* globalObject = m_promise->globalObject();
        if (!globalObject)
            return;

        Ref vm = globalObject->vm();
        JSC::JSLockHolder lock(vm);
        auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);

        if (!m_values) {
            auto* values = JSC::constructEmptyArray(globalObject, nullptr);
            if (scope.exception()) [[unlikely]]
                return m_promise->reject(Exception { ExceptionCode::ExistingExceptionError });

            auto* owner = subscriber() ? subscriber()->wrapper() : nullptr;
            m_values.set(*globalObject, owner, values);
        }

        auto* values = uncheckedDowncast<JSC::JSArray>(m_values.getValue());
        values->putDirectIndex(globalObject, values->length(), value);
        if (scope.exception()) [[unlikely]]
            m_promise->reject(Exception { ExceptionCode::ExistingExceptionError });
    }

    void error(JSC::JSValue value) final
    {
        m_promise->reject<IDLAny>(value);
    }

    void complete() final
    {
        InternalObserver::complete();

        if (!m_values)
            return m_promise->resolve<IDLSequence<IDLAny>>({ });

        m_promise->resolve<IDLAny>(m_values.getValue());
    }

    void visitAdditionalChildrenInGCThread(JSC::AbstractSlotVisitor& visitor) const final
    {
        m_values.visitInGCThread(visitor);
    }

    InternalObserverToArray(ScriptExecutionContext& context, Ref<DeferredPromise>&& promise)
        : InternalObserver(context)
        , m_promise(WTF::move(promise))
    {
    }

    JSValueInWrappedObject m_values;
    const Ref<DeferredPromise> m_promise;
};

void createInternalObserverOperatorToArray(ScriptExecutionContext& context, Observable& observable, SubscribeOptions&& options, Ref<DeferredPromise>&& promiseMoveIn)
{
    Ref promise = WTF::move(promiseMoveIn);
    if (RefPtr signal = options.signal) {
        if (signal->aborted())
            return promise->reject<IDLAny>(signal->reason().getValue());

        signal->addAlgorithm([promise](JSC::JSValue reason) {
            promise->reject<IDLAny>(reason);
        });
    }

    Ref observer = InternalObserverToArray::create(context, WTF::move(promise));

    observable.subscribeInternal(context, WTF::move(observer), WTF::move(options));
}

} // namespace WebCore
