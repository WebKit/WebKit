/*
 * Copyright (C) 2017-2023 Apple Inc. All rights reserved.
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
#include "AbortSignal.h"

#include "AbortAlgorithm.h"
#include "ContextDestructionObserverInlines.h"
#include "DOMException.h"
#include "DOMTimer.h"
#include "Event.h"
#include "EventNames.h"
#include "EventTargetInlines.h"
#include "JSAbortSignal.h"
#include "JSDOMException.h"
#include "JSValueInWrappedObjectInlines.h"
#include "ScriptExecutionContext.h"
#include "ScriptWrappableInlines.h"
#include "WebCoreOpaqueRoot.h"
#include <JavaScriptCore/Exception.h>
#include <JavaScriptCore/JSCast.h>
#include <wtf/Scope.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(AbortSignal);

Ref<AbortSignal> AbortSignal::create(ScriptExecutionContext* context)
{
    return adoptRef(*new AbortSignal(context));
}

// https://dom.spec.whatwg.org/#dom-abortsignal-abort
Ref<AbortSignal> AbortSignal::abort(JSDOMGlobalObject& globalObject, ScriptExecutionContext& context, JSC::JSValue reason)
{
    ASSERT(reason);
    if (reason.isUndefined())
        reason = toJS(&globalObject, &globalObject, DOMException::create(ExceptionCode::AbortError));
    Ref signal = adoptRef(*new AbortSignal(&context, Aborted::Yes));
    // Only the wrapper visits the reason, and nothing else references a reason created above, so create the wrapper
    // before storing the reason: creating it can collect garbage. (So the IDL operation is not [NewObject].)
    auto* wrapper = toJS(&globalObject, &globalObject, signal.get()).asCell();
    signal->m_reason.set(globalObject, wrapper, reason);
    return signal;
}

// https://dom.spec.whatwg.org/#dom-abortsignal-timeout
Ref<AbortSignal> AbortSignal::timeout(ScriptExecutionContext& context, uint64_t milliseconds)
{
    Ref signal = AbortSignal::create(&context);
    // The flag means that the timeout can still fire, so clear it whenever the timer's action is destroyed, including
    // without running: DOMTimer::stop() destroys it when the context stops (e.g. when a frame's document is detached),
    // and the signal must not stay reachable for a timeout that will never fire.
    signal->setHasActiveTimeoutTimer(true);
    auto clearActiveTimeoutTimer = makeScopeExit([signal] {
        signal->setHasActiveTimeoutTimer(false);
    });
    auto action = [signal, clearActiveTimeoutTimer = WTF::move(clearActiveTimeoutTimer)](ScriptExecutionContext& context) {
        auto* globalObject = downcast<JSDOMGlobalObject>(context.globalObject());
        if (!globalObject)
            return;

        // Clear the flag only after signaling abort: creating the reason can collect garbage, and the signal must
        // stay reachable until then. signalAbort() keeps it reachable from then until its abort steps ran.
        JSC::JSLockHolder locker(globalObject->vm());
        signal->signalAbort(toJS(globalObject, globalObject, DOMException::create(ExceptionCode::TimeoutError)));
        signal->setHasActiveTimeoutTimer(false);
    };
    DOMTimer::install(context, WTF::move(action), Seconds::fromMilliseconds(milliseconds), DOMTimer::Type::SingleShot);
    return signal;
}

Ref<AbortSignal> AbortSignal::any(ScriptExecutionContext& context, const Vector<Ref<AbortSignal>>& signals)
{
    Ref resultSignal = AbortSignal::create(&context);

    auto abortedSignalIndex = signals.findIf([](auto& signal) {
        return signal->aborted();
    });
    if (abortedSignalIndex != notFound) {
        resultSignal->signalAbort(signals[abortedSignalIndex]->reason().getValue());
        return resultSignal;
    }

    resultSignal->markAsDependent();
    for (auto& signal : signals)
        resultSignal->addSourceSignal(signal);

    return resultSignal;
}

AbortSignal::AbortSignal(ScriptExecutionContext* context, Aborted aborted)
    : ContextDestructionObserver(context)
    , m_aborted(aborted == Aborted::Yes)
{
}

AbortSignal::~AbortSignal() = default;

void AbortSignal::addSourceSignal(AbortSignal& signal)
{
    if (signal.isDependent()) {
        for (auto& sourceSignal : signal.sourceSignals())
            addSourceSignal(sourceSignal);
        return;
    }
    ASSERT(!signal.aborted());
    ASSERT(signal.sourceSignals().computeIsEmpty());
    m_sourceSignals.add(signal);
    signal.addDependentSignal(*this);
}

void AbortSignal::addDependentSignal(AbortSignal& signal)
{
    m_dependentSignals.add(signal);
}

// https://dom.spec.whatwg.org/#abortsignal-signal-abort
void AbortSignal::signalAbort(JSC::JSValue reason)
{
    // 1. If signal’s aborted flag is set, then return.
    if (m_aborted)
        return;

    RefPtr context = scriptExecutionContext();
    if (!context)
        return;

    auto* globalObject = downcast<JSDOMGlobalObject>(context->globalObject());
    if (!globalObject)
        return;

    // 2. ... if the reason is not given, set it to a new "AbortError" DOMException.
    ASSERT(reason);
    if (reason.isUndefined())
        reason = toJS(globalObject, globalObject, DOMException::create(ExceptionCode::AbortError));

    // 2. Set signal’s abort reason to reason if it is given; otherwise to a new "AbortError" DOMException.
    markAborted(*globalObject, reason);

    Vector<Ref<AbortSignal>> dependentSignalsToAbort;

    for (Ref dependentSignal : std::exchange(m_dependentSignals, { })) {
        if (!dependentSignal->aborted()) {
            dependentSignal->markAborted(*globalObject, reason);
            dependentSignalsToAbort.append(WTF::move(dependentSignal));
        }
    }

    // 5. Run the abort steps
    runAbortSteps();

    // 6. For each dependentSignal of dependentSignalsToAbort, run the abort steps for dependentSignal.
    for (auto& dependentSignal : dependentSignalsToAbort)
        dependentSignal->runAbortSteps();
}

void AbortSignal::markAborted(JSC::JSGlobalObject& globalObject, JSC::JSValue reason)
{
    m_aborted = true;
    m_hasPendingAbortSteps = true;
    m_sourceSignals.clear();

    ASSERT(reason);
    m_reason.set(globalObject, wrapper(), reason);
}

void AbortSignal::runAbortSteps()
{
    auto reason = m_reason.getValue();
    ASSERT(reason);

    // 1. For each algorithm of signal's abort algorithms: run algorithm.
    //    2. Empty signal's abort algorithms. (std::exchange empties)
    m_removedAlgorithmCount = 0;
    for (auto& algorithm : std::exchange(m_algorithms, { })) {
        if (algorithm.second)
            algorithm.second(reason);
    }

    // 3. Fire an event named abort at signal.
    dispatchEvent(Event::create(eventNames().abortEvent, Event::CanBubble::No, Event::IsCancelable::No));

    m_hasPendingAbortSteps = false;
}

// https://dom.spec.whatwg.org/#abortsignal-follow
void AbortSignal::signalFollow(AbortSignal& signal)
{
    if (aborted())
        return;

    if (signal.aborted()) {
        signalAbort(signal.reason().getValue());
        return;
    }

    ASSERT(!m_followingSignal);
    m_followingSignal = signal;
    signal.addAlgorithm([weakThis = WeakPtr { *this }](JSC::JSValue reason) {
        if (RefPtr signal = weakThis.get())
            signal->signalAbort(reason);
    });
}

void AbortSignal::eventListenersDidChange()
{
    m_hasAbortEventListener = hasEventListeners(eventNames().abortEvent);
}

uint32_t AbortSignal::addAbortAlgorithmToSignal(AbortSignal& signal, Ref<AbortAlgorithm>&& algorithm)
{
    if (signal.aborted()) {
        algorithm->invoke(signal.m_reason.getValue());
        return 0;
    }
    return signal.addAlgorithm([algorithm = WTF::move(algorithm)](JSC::JSValue value) mutable {
        algorithm->invoke(value);
    });
}

void AbortSignal::removeAbortAlgorithmFromSignal(AbortSignal& signal, uint32_t algorithmIdentifier)
{
    signal.removeAlgorithm(algorithmIdentifier);
}

uint32_t AbortSignal::addAlgorithm(Algorithm&& algorithm)
{
    m_algorithms.append(std::make_pair(++m_algorithmIdentifier, WTF::move(algorithm)));
    return m_algorithmIdentifier;
}

void AbortSignal::removeAlgorithm(uint32_t algorithmIdentifier)
{
    // Identifiers only increase, so m_algorithms is sorted by them. Erasing an algorithm would be linear, which makes
    // removing many algorithms one by one quadratic, so clear it, and compact m_algorithms once most of it is cleared.
    auto* entry = std::lower_bound(m_algorithms.begin(), m_algorithms.end(), algorithmIdentifier, [](auto& pair, uint32_t identifier) {
        return pair.first < identifier;
    });
    if (entry == m_algorithms.end() || entry->first != algorithmIdentifier || !entry->second)
        return;

    // Destroy the algorithm only after updating m_algorithms, in case that removes more algorithms.
    auto algorithm = std::exchange(entry->second, nullptr);
    if (++m_removedAlgorithmCount > m_algorithms.size() / 2) {
        m_algorithms.removeAllMatching([](auto& pair) {
            return !pair.second;
        });
        m_removedAlgorithmCount = 0;
    }
}

void AbortSignal::throwIfAborted(JSC::JSGlobalObject& lexicalGlobalObject)
{
    if (!aborted())
        return;

    Ref vm = lexicalGlobalObject.vm();
    auto scope = DECLARE_THROW_SCOPE(vm);
    throwException(&lexicalGlobalObject, scope, m_reason.getValue());
}

ScriptExecutionContext* AbortSignal::scriptExecutionContext() const
{
    return ContextDestructionObserver::scriptExecutionContext();
}

WebCoreOpaqueRoot root(AbortSignal* signal)
{
    return WebCoreOpaqueRoot { signal };
}

} // namespace WebCore
