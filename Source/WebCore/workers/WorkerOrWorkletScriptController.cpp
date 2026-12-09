/*
 * Copyright (C) 2008-2021 Apple Inc. All rights reserved.
 * Copyright (C) 2011, 2012 Google Inc. All rights reserved.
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
#include "WorkerOrWorkletScriptController.h"

#include "CommonVM.h"
#include "DedicatedWorkerGlobalScope.h"
#include "EventLoop.h"
#include "GCAllocation.h"
#include "InspectorInstrumentation.h"
#include "JSAudioWorkletGlobalScope.h"
#include "JSDOMBinding.h"
#include "JSDOMExceptionHandling.h"
#include "JSDedicatedWorkerGlobalScope.h"
#include "JSEventTarget.h"
#include "JSExecState.h"
#include "JSPaintWorkletGlobalScope.h"
#include "JSServiceWorkerGlobalScope.h"
#include "JSSharedWorkerGlobalScope.h"
#include "ModuleFetchFailureKind.h"
#include "ModuleFetchParameters.h"
#include "ScriptSourceCode.h"
#include "WebCoreJSClientData.h"
#include "WorkerConsoleClient.h"
#include "WorkerModuleScriptLoader.h"
#include "WorkerOrWorkletThread.h"
#include "WorkerRunLoop.h"
#include "WorkerScriptFetcher.h"
#include <JavaScriptCore/AbstractModuleRecord.h>
#include <JavaScriptCore/BuiltinNames.h>
#include <JavaScriptCore/Completion.h>
#include <JavaScriptCore/ConsoleMessage.h>
#include <JavaScriptCore/DeferTermination.h>
#include <JavaScriptCore/DeferredWorkTimer.h>
#include <JavaScriptCore/ErrorInstance.h>
#include <JavaScriptCore/Exception.h>
#include <JavaScriptCore/ExceptionHelpers.h>
#include <JavaScriptCore/GCActivityCallback.h>
#include <JavaScriptCore/JSCJSValuePropertyInlines.h>
#include <JavaScriptCore/JSGlobalProxyInlines.h>
#include <JavaScriptCore/JSLock.h>
#include <JavaScriptCore/JSModuleRecord.h>
#include <JavaScriptCore/JSNativeStdFunction.h>
#include <JavaScriptCore/ScriptCallStack.h>
#include <JavaScriptCore/ScriptCallStackFactory.h>
#include <JavaScriptCore/StrongInlines.h>
#include <JavaScriptCore/StructureInlines.h>
#include <JavaScriptCore/Symbol.h>
#include <JavaScriptCore/SyntheticModuleRecord.h>
#include <JavaScriptCore/VMTrapsInlines.h>
#include <JavaScriptCore/WebAssemblyModuleRecord.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(WorkerOrWorkletScriptController);

// SharedTask copies its functor, so this cannot be a move-only local.
// Heap allocation has to be TZone-allocated. The last ref calls the handler.
class ModuleLoadCompletion final : public RefCounted<ModuleLoadCompletion> {
    WTF_MAKE_TZONE_ALLOCATED(ModuleLoadCompletion);
public:
    static Ref<ModuleLoadCompletion> create(CompletionHandler<void(std::optional<Exception>&&)>&& completionHandler)
    {
        return adoptRef(*new ModuleLoadCompletion(WTF::move(completionHandler)));
    }

    ~ModuleLoadCompletion()
    {
        if (m_completionHandler)
            m_completionHandler(Exception { ExceptionCode::AbortError });
    }

    void complete(std::optional<Exception>&& exception)
    {
        if (m_completionHandler)
            m_completionHandler(WTF::move(exception));
    }

private:
    explicit ModuleLoadCompletion(CompletionHandler<void(std::optional<Exception>&&)>&& completionHandler)
        : m_completionHandler(WTF::move(completionHandler))
    {
    }

    CompletionHandler<void(std::optional<Exception>&&)> m_completionHandler;
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(ModuleLoadCompletion);

using namespace JSC;

WorkerOrWorkletScriptController::WorkerOrWorkletScriptController(WorkerThreadType type, Ref<VM>&& vm, WorkerOrWorkletGlobalScope* globalScope)
    : m_vm(WTF::move(vm))
    , m_globalScope(globalScope)
    , m_globalScopeWrapper(*m_vm)
{
    if (!isMainThread() || m_vm != &commonVM()) {
        m_vm->heap.acquireAccess(); // It's not clear that we have good discipline for heap access, so turn it on permanently.
        {
            JSLockHolder lock(m_vm.get());
            m_vm->ensureTerminationException();
            m_vm->forbidExecutionOnTermination();
        }

        JSVMClientData::initNormalWorld(m_vm.get(), type);

        // GC DOM objects (events) created on a worker or worklet thread are allocated in its VM. Paint
        // worklets run on the main thread in a VM of their own; their events use the VM of the global
        // object they are created for (EventAllocationScope, GCExposureScope).
        if (!isMainThread())
            setThreadDefaultDOMVM(m_vm.get());
    }
}

WorkerOrWorkletScriptController::~WorkerOrWorkletScriptController()
{
    JSLockHolder lock(vm());
    if (m_globalScopeWrapper) {
        m_globalScopeWrapper->clearDOMGuardedObjects();
        m_globalScopeWrapper->setConsoleClient(nullptr);

    }
    m_globalScopeWrapper.clear();
    m_vm = nullptr;
}

void WorkerOrWorkletScriptController::attachDebugger(JSC::Debugger* debugger)
{
    initScriptIfNeeded();
    debugger->attach(m_globalScopeWrapper.get());
}

void WorkerOrWorkletScriptController::detachDebugger(JSC::Debugger* debugger)
{
    debugger->detach(m_globalScopeWrapper.get(), JSC::Debugger::TerminatingDebuggingSession);
}

void WorkerOrWorkletScriptController::forbidExecution()
{
    ASSERT(m_globalScope->isContextThread());
    m_vm->setExecutionForbidden();
}

bool WorkerOrWorkletScriptController::isExecutionForbidden() const
{
    ASSERT(m_globalScope->isContextThread());
    return m_vm->executionForbidden();
}

void WorkerOrWorkletScriptController::scheduleExecutionTermination()
{
    {
        // The mutex provides a memory barrier to ensure that once
        // termination is scheduled, isTerminatingExecution() will
        // accurately reflect that lexicalGlobalObject when called from another thread.
        Locker locker { m_scheduledTerminationLock };
        if (m_isTerminatingExecution)
            return;

        m_isTerminatingExecution = true;
    }
    if (m_vm != &commonVM())
        m_vm->notifyNeedTermination();
}

bool WorkerOrWorkletScriptController::isTerminatingExecution() const
{
    // See comments in scheduleExecutionTermination regarding mutex usage.
    Locker locker { m_scheduledTerminationLock };
    return m_isTerminatingExecution;
}

void WorkerOrWorkletScriptController::releaseHeapAccess()
{
    m_vm->heap.releaseAccess();
}

void WorkerOrWorkletScriptController::acquireHeapAccess()
{
    m_vm->heap.acquireAccess();
}

void WorkerOrWorkletScriptController::addTimerSetNotification(JSC::JSRunLoopTimer::TimerNotificationCallback callback)
{
    auto processTimer = [&] (JSRunLoopTimer* timer) {
        if (!timer)
            return;
        timer->addTimerSetNotification(callback);
    };

    processTimer(protect(m_vm->heap.fullActivityCallback()).get());
    processTimer(protect(m_vm->heap.edenActivityCallback()).get());
    processTimer(m_vm->deferredWorkTimer.ptr());
}

void WorkerOrWorkletScriptController::removeTimerSetNotification(JSC::JSRunLoopTimer::TimerNotificationCallback callback)
{
    auto processTimer = [&] (JSRunLoopTimer* timer) {
        if (!timer)
            return;
        timer->removeTimerSetNotification(callback);
    };

    processTimer(protect(m_vm->heap.fullActivityCallback()).get());
    processTimer(protect(m_vm->heap.edenActivityCallback()).get());
    processTimer(m_vm->deferredWorkTimer.ptr());
}

void WorkerOrWorkletScriptController::setException(JSC::Exception* exception)
{
    JSC::JSGlobalObject* lexicalGlobalObject = m_globalScopeWrapper.get();
    VM& vm = lexicalGlobalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);
    throwException(lexicalGlobalObject, scope, exception);
}

void WorkerOrWorkletScriptController::disableEval(const String& errorMessage)
{
    initScriptIfNeeded();
    JSLockHolder lock { vm() };

    m_globalScopeWrapper->setEvalEnabled(false, errorMessage);
}

void WorkerOrWorkletScriptController::disableWebAssembly(const String& errorMessage)
{
    initScriptIfNeeded();
    JSLockHolder lock { vm() };

    m_globalScopeWrapper->setWebAssemblyEnabled(false, errorMessage);
}

void WorkerOrWorkletScriptController::setTrustedTypesEnforcement(JSC::TrustedTypesEnforcement enforcement)
{
    initScriptIfNeeded();
    JSLockHolder lock { vm() };

    m_globalScopeWrapper->setTrustedTypesEnforcement(enforcement);
}

void WorkerOrWorkletScriptController::evaluate(const ScriptSourceCode& sourceCode, String* returnedExceptionMessage)
{
    if (isExecutionForbidden())
        return;

    VM& vm = this->vm();
    NakedPtr<JSC::Exception> uncaughtException;
    evaluate(sourceCode, uncaughtException, returnedExceptionMessage);
    if ((uncaughtException && vm.isTerminationException(uncaughtException)) || isTerminatingExecution()) {
        forbidExecution();
        return;
    }
    if (uncaughtException) {
        JSLockHolder lock(vm);
        reportException(m_globalScopeWrapper.get(), uncaughtException);
    }
}

void WorkerOrWorkletScriptController::evaluateInspectorBootstrapScript(const String& source)
{
    JSC::VM& vm = this->vm();
    JSC::JSLockHolder lock { vm };
    NakedPtr<JSC::Exception> exception;
    evaluate(ScriptSourceCode(source, JSC::SourceTaintedOrigin::Untainted, URL { "web-inspector://bootstrap.js"_str }), exception, nullptr, ExceptionVisibility::InspectorOnly);
    if (!exception || isExecutionForbidden())
        return;

    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
    auto& globalObject = *m_globalScopeWrapper.get();
    auto callStack = Inspector::createScriptCallStackFromException(&globalObject, exception);
    auto message = retrieveErrorMessage(globalObject, vm, exception->value(), scope);
    RefPtr globalScope = m_globalScope;
    InspectorInstrumentation::addMessageToConsole(*globalScope, makeUnique<Inspector::ConsoleMessage>(MessageSource::JS, MessageType::Log, MessageLevel::Error, message, WTF::move(callStack)));
}

auto WorkerOrWorkletScriptController::evaluate(const ScriptSourceCode& sourceCode, NakedPtr<JSC::Exception>& returnedException, String* returnedExceptionMessage, ExceptionVisibility exceptionVisibility) -> ParseResult
{
    if (isExecutionForbidden())
        return ParseResult::Failed;

    initScriptIfNeeded();

    auto& globalObject = *m_globalScopeWrapper.get();
    VM& vm = globalObject.vm();
    JSLockHolder lock { vm };

    const SourceCode& jsSourceCode = sourceCode.jsSourceCode();
    const URL& sourceURL = jsSourceCode.provider()->sourceOrigin().url();

    RefPtr globalScope = m_globalScope.get();
    InspectorInstrumentation::willEvaluateScript(*globalScope, sourceURL.string(), sourceCode.startLine(), sourceCode.startColumn());

    JSExecState::profiledEvaluate(&globalObject, JSC::ProfilingReason::Other, jsSourceCode, m_globalScopeWrapper->globalThis(), returnedException);

    InspectorInstrumentation::didEvaluateScript(*globalScope);

    if ((returnedException && vm.isTerminationException(returnedException)) || isTerminatingExecution()) {
        forbidExecution();
        return ParseResult::Failed;
    }

    if (returnedException) {
        bool isParseErrorForThisSource = false;
        if (auto* errorInstance = dynamicDowncast<JSC::ErrorInstance>(returnedException->value())) {
            if (errorInstance->isParseError()) {
                JSValue errorSourceURL = errorInstance->getDirect(vm, JSC::Identifiers::sourceURLAtom());
                if (errorSourceURL && errorSourceURL.isString() && asString(errorSourceURL)->tryGetValue() == jsSourceCode.provider()->sourceURL())
                    isParseErrorForThisSource = true;
            }
        }

        if (exceptionVisibility == ExceptionVisibility::InspectorOnly)
            return isParseErrorForThisSource ? ParseResult::Failed : ParseResult::Succeeded;

        if (globalScope->canIncludeErrorDetails(protect(sourceCode.cachedScript()), sourceCode.url().string())) {
            // FIXME: It's not great that this can run arbitrary code to string-ify the value of the exception.
            // Do we need to do anything to handle that properly, if it, say, raises another exception?
            if (returnedExceptionMessage)
                *returnedExceptionMessage = returnedException->value().toWTFString(&globalObject);
        } else {
            // Overwrite the detailed error with a generic error.
            String genericErrorMessage { "Script error."_s };
            if (returnedExceptionMessage)
                *returnedExceptionMessage = genericErrorMessage;
            returnedException = JSC::Exception::create(vm, createError(&globalObject, genericErrorMessage));
        }

        return isParseErrorForThisSource ? ParseResult::Failed : ParseResult::Succeeded;
    }

    return ParseResult::Succeeded;
}

static Identifier jsValueToModuleKey(JSGlobalObject* lexicalGlobalObject, JSValue value)
{
    if (value.isSymbol())
        return Identifier::fromUid(uncheckedDowncast<Symbol>(value)->privateName());
    ASSERT(value.isString());
    return asString(value)->toIdentifier(lexicalGlobalObject);
}

JSC::JSValue WorkerOrWorkletScriptController::evaluateModule(const URL& sourceURL, JSC::AbstractModuleRecord& moduleRecord, JSC::JSValue awaitedValue, JSC::JSValue resumeMode)
{
    auto& globalObject = *m_globalScopeWrapper.get();
    VM& vm = globalObject.vm();
    JSLockHolder lock { vm };

#if ENABLE(WEBASSEMBLY)
    const bool isWasmModule = moduleRecord.inherits<WebAssemblyModuleRecord>();
#else
    constexpr bool isWasmModule = false;
#endif

    RefPtr globalScope = m_globalScope.get();
    if (isWasmModule) {
        // FIXME: Provide better inspector support for Wasm scripts.
        InspectorInstrumentation::willEvaluateScript(*globalScope, sourceURL.string(), 1, 1);
    } else if (moduleRecord.inherits<JSC::SyntheticModuleRecord>())
        InspectorInstrumentation::willEvaluateScript(*globalScope, sourceURL.string(), 1, 1);
    else {
        auto* jsModuleRecord = downcast<JSModuleRecord>(&moduleRecord);
        const auto& jsSourceCode = jsModuleRecord->sourceCode();
        InspectorInstrumentation::willEvaluateScript(*globalScope, sourceURL.string(), jsSourceCode.firstLine().oneBasedInt(), jsSourceCode.startColumn().oneBasedInt());
    }
    auto returnValue = moduleRecord.evaluate(&globalObject, awaitedValue, resumeMode);
    InspectorInstrumentation::didEvaluateScript(*globalScope);

    return returnValue;
}

bool WorkerOrWorkletScriptController::loadModuleSynchronously(WorkerScriptFetcher& scriptFetcher, const ScriptSourceCode& sourceCode)
{
    if (isExecutionForbidden())
        return false;

    initScriptIfNeeded();

    auto& globalObject = *m_globalScopeWrapper.get();
    VM& vm = globalObject.vm();
    JSLockHolder lock { vm };
    auto scope = DECLARE_THROW_SCOPE(vm);

    Ref protector { scriptFetcher };
    {
        JSC::JSPromise* promise;
        if (sourceCode.url().isValid()) {
            Identifier key = Identifier::fromString(vm, sourceCode.url().string());
            promise = JSExecState::loadModule(globalObject, key, sourceCode.jsSourceCode(), protector.ptr());
        } else
            promise = JSExecState::loadModule(globalObject, sourceCode.jsSourceCode(), protector.ptr());
        scope.assertNoExceptionExceptTermination();
        RETURN_IF_EXCEPTION(scope, false);

        auto& fulfillHandler = *JSNativeStdFunction::create(vm, &globalObject, 1, String(), [protector](JSGlobalObject* globalObject, CallFrame* callFrame) -> JSC::EncodedJSValue {
            VM& vm = globalObject->vm();
            JSLockHolder lock { vm };
            auto scope = DECLARE_THROW_SCOPE(vm);
            Identifier moduleKey = jsValueToModuleKey(globalObject, callFrame->argument(0));
            RETURN_IF_EXCEPTION(scope, { });
            protector->notifyLoadCompleted(*moduleKey.impl());
            return JSValue::encode(jsUndefined());
        });

        auto& rejectHandler = *JSNativeStdFunction::create(vm, &globalObject, 1, String(), [protector](JSGlobalObject* globalObject, CallFrame* callFrame) {
            VM& vm = globalObject->vm();
            JSLockHolder lock { vm };
            JSValue errorValue = callFrame->argument(0);
            auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
            if (errorValue.isObject()) {
                auto* object = JSC::asObject(errorValue);
                if (JSValue failureKindValue = object->getDirect(vm, JSC::Identifiers::moduleFetchFailureKindPrivateName())) {
                    // This is host propagated error in the module loader pipeline.
                    switch (static_cast<ModuleFetchFailureKind>(failureKindValue.asInt32())) {
                    case ModuleFetchFailureKind::WasPropagatedError:
                        protector->notifyLoadFailed(LoadableScript::Error {
                            LoadableScript::ErrorType::Fetch,
                            { },
                            { }
                        });
                        break;
                    // For a fetch error that was not propagated from further in the
                    // pipeline, we include the console error message but do not
                    // include an error value as it should not be reported.
                    case ModuleFetchFailureKind::WasFetchError:
                        protector->notifyLoadFailed(LoadableScript::Error {
                            LoadableScript::ErrorType::Fetch,
                            LoadableScript::ConsoleMessage {
                                MessageSource::JS,
                                MessageLevel::Error,
                                retrieveErrorMessage(*globalObject, vm, errorValue, scope),
                            },
                            { }
                        });
                        break;
                    case ModuleFetchFailureKind::WasResolveError:
                        protector->notifyLoadFailed(LoadableScript::Error {
                            LoadableScript::ErrorType::Resolve,
                            LoadableScript::ConsoleMessage {
                                MessageSource::JS,
                                MessageLevel::Error,
                                retrieveErrorMessage(*globalObject, vm, errorValue, scope),
                            },
                            // The error value may need to be propagated here as it is in
                            // ScriptController in the future.
                            { }
                        });
                        break;
                    case ModuleFetchFailureKind::WasCanceled:
                        protector->notifyLoadWasCanceled();
                        break;
                    }
                    return JSValue::encode(jsUndefined());
                }
            }

            protector->notifyLoadFailed(LoadableScript::Error {
                LoadableScript::ErrorType::Script,
                LoadableScript::ConsoleMessage {
                    MessageSource::JS,
                    MessageLevel::Error,
                    retrieveErrorMessage(*globalObject, vm, errorValue, scope),
                },
                // The error value may need to be propagated here as it is in
                // ScriptController in the future.
                { }
            });
            return JSValue::encode(jsUndefined());
        });

        promise->then(&globalObject, &fulfillHandler, &rejectHandler);
    }

    RefPtr globalScope = m_globalScope.get();
    globalScope->eventLoop().performMicrotaskCheckpoint(*m_vm);

    // Drive RunLoop until we get either of "Worker is terminated", "Loading is done", or "Loading is failed".
    RefPtr workerOrWorkletThread = globalScope->workerOrWorkletThread();
    auto& runLoop = workerOrWorkletThread->runLoop();

    // We do not want to receive messages that are not related to asynchronous resource loading.
    // Otherwise, a worker discards some messages from the main thread here in a racy way.
    // For example, the main thread can postMessage just after creating a Worker. In that case, postMessage's
    // task is queued in WorkerRunLoop before start running module scripts. This task should not be discarded
    // in the following driving of the RunLoop which mainly attempt to collect initial load of module scripts.
    String taskMode = WorkerModuleScriptLoader::taskMode();

    // Allow tasks scheduled from the WorkerEventLoop.
    constexpr bool allowEventLoopTasks = true;

    bool success = true;
    while ((!protector->isLoaded() && !protector->wasCanceled()) && success) {
        success = runLoop.runInMode(globalScope.get(), taskMode, allowEventLoopTasks);
        if (success)
            globalScope->eventLoop().performMicrotaskCheckpoint(*m_vm);
    }

    return success;
}

void WorkerOrWorkletScriptController::linkAndEvaluateModule(WorkerScriptFetcher& scriptFetcher, const ScriptSourceCode& sourceCode, String* returnedExceptionMessage)
{
    if (isExecutionForbidden())
        return;

    initScriptIfNeeded();

    auto& globalObject = *m_globalScopeWrapper.get();
    VM& vm = globalObject.vm();
    JSLockHolder lock { vm };

    NakedPtr<JSC::Exception> returnedException;
    JSC::JSPromise* promise = JSExecState::linkAndEvaluateModule(globalObject, Identifier::fromUid(vm, protect(scriptFetcher.moduleKey()).get()), nullptr, returnedException);
    if ((returnedException && vm.isTerminationException(returnedException)) || isTerminatingExecution()) {
        forbidExecution();
        return;
    }

    if (returnedException) {
        if (protect(globalScope())->canIncludeErrorDetails(protect(sourceCode.cachedScript()), sourceCode.url().string())) {
            // FIXME: It's not great that this can run arbitrary code to string-ify the value of the exception.
            // Do we need to do anything to handle that properly, if it, say, raises another exception?
            if (returnedExceptionMessage)
                *returnedExceptionMessage = returnedException->value().toWTFString(&globalObject);
        } else {
            String genericErrorMessage { "Script error."_s };
            if (returnedExceptionMessage)
                *returnedExceptionMessage = genericErrorMessage;
        }

        JSLockHolder lock(vm);
        reportException(m_globalScopeWrapper.get(), returnedException);
    }

    if (promise) {
        constexpr bool fromModule = true;

        JSC::JSValue onRejected = JSC::JSNativeStdFunction::create(vm, &globalObject, 1, { }, [](JSGlobalObject* globalObject, CallFrame* callFrame) -> EncodedJSValue {
            reportException(globalObject, callFrame->argument(0), nullptr, fromModule);
            return encodedJSUndefined();
        });

        auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
        promise->then(&globalObject, jsUndefined(), onRejected);

        if (scope.exception()) {
            reportException(&globalObject, scope.exception(), nullptr, fromModule);
            scope.clearException();
        }
    }
}

void WorkerOrWorkletScriptController::loadAndEvaluateModule(const URL& moduleURL, FetchOptions::Credentials credentials, CompletionHandler<void(std::optional<Exception>&&)>&& completionHandler)
{
    if (isExecutionForbidden()) {
        completionHandler(Exception { ExceptionCode::NotAllowedError });
        return;
    }

    initScriptIfNeeded();

    auto& globalObject = *m_globalScopeWrapper.get();
    VM& vm = globalObject.vm();
    JSLockHolder lock { vm };

    auto parameters = ModuleFetchParameters::create(JSC::ScriptFetchParameters::Type::JavaScript, emptyString(), /* isTopLevelModule */ true);
    RefPtr globalScope = m_globalScope;
    auto scriptFetcher = WorkerScriptFetcher::create(WTF::move(parameters), credentials, globalScope->destination(), globalScope->referrerPolicy());

    auto* promise = JSExecState::loadModule(globalObject, moduleURL, &scriptFetcher->parameters(), scriptFetcher.ptr());
    if (!promise) {
        completionHandler(Exception { ExceptionCode::AbortError });
        return;
    }

    Ref completion = ModuleLoadCompletion::create(WTF::move(completionHandler));
    auto task = createSharedTask<void(std::optional<Exception>&&)>([completion = WTF::move(completion)](std::optional<Exception>&& exception) mutable {
        completion->complete(WTF::move(exception));
    });

    auto& fulfillHandler = *JSNativeStdFunction::create(vm, &globalObject, 1, String(), [task, scriptFetcher](JSGlobalObject* globalObject, CallFrame* callFrame) -> JSC::EncodedJSValue {
        // task->run(std::nullopt);
        VM& vm = globalObject->vm();
        JSLockHolder lock { vm };
        auto scope = DECLARE_THROW_SCOPE(vm);

        Identifier moduleKey = jsValueToModuleKey(globalObject, callFrame->argument(0));
        RETURN_IF_EXCEPTION(scope, { });
        scriptFetcher->notifyLoadCompleted(*moduleKey.impl());

        RefPtr context = downcast<WorkerOrWorkletGlobalScope>(downcast<JSDOMGlobalObject>(globalObject)->scriptExecutionContext());
        if (!context || !context->script()) {
            task->run(std::nullopt);
            return JSValue::encode(jsUndefined());
        }

        NakedPtr<JSC::Exception> returnedException;
        JSPromise* promise = JSExecState::linkAndEvaluateModule(*globalObject, moduleKey, nullptr, returnedException);
        if ((returnedException && vm.isTerminationException(returnedException)) || context->script()->isTerminatingExecution()) {
            if (context->script())
                context->script()->forbidExecution();
            task->run(std::nullopt);
            return JSValue::encode(jsUndefined());
        }

        auto report = [context, moduleKey](JSGlobalObject* globalObject, JSValue error) {
            String message;
            if (context->canIncludeErrorDetails(nullptr, moduleKey.string())) {
                // FIXME: It's not great that this can run arbitrary code to string-ify the value of the exception.
                // Do we need to do anything to handle that properly, if it, say, raises another exception?
                message = error.toWTFString(globalObject);
            } else
                message = "Script error."_s;
            context->reportException(message, { }, { }, { }, { }, { }, nullptr, true);
        };

        if (returnedException) {
            report(globalObject, returnedException->value());
            task->run(std::nullopt);
        } else {
            JSC::JSValue onRejected = JSC::JSNativeStdFunction::create(vm, globalObject, 1, { }, [report](JSGlobalObject* globalObject, CallFrame* callFrame) -> JSC::EncodedJSValue {
                report(globalObject, callFrame->argument(0));
                return encodedJSUndefined();
            }, promise);

            promise->then(globalObject, jsUndefined(), onRejected);
            if (JSC::Exception* exception = scope.exception()) {
                report(globalObject, exception->value());
                task->run(std::nullopt);
                TRY_CLEAR_EXCEPTION(scope, { });
            } else
                task->run(std::nullopt);
        }

        return JSValue::encode(jsUndefined());
    });

    auto& rejectHandler = *JSNativeStdFunction::create(vm, &globalObject, 1, String(), [task](JSGlobalObject* globalObject, CallFrame* callFrame) {
        VM& vm = globalObject->vm();
        JSLockHolder lock { vm };
        JSValue errorValue = callFrame->argument(0);
        if (errorValue.isObject()) {
            auto* object = JSC::asObject(errorValue);
            if (JSValue failureKindValue = object->getDirect(vm, JSC::Identifiers::moduleFetchFailureKindPrivateName())) {
                auto catchScope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
                String message = retrieveErrorMessageWithoutName(*globalObject, vm, object, catchScope);
                switch (static_cast<ModuleFetchFailureKind>(failureKindValue.asInt32())) {
                case ModuleFetchFailureKind::WasFetchError:
                case ModuleFetchFailureKind::WasResolveError:
                    task->run(Exception { ExceptionCode::TypeError, WTF::move(message) });
                    break;
                case ModuleFetchFailureKind::WasPropagatedError:
                case ModuleFetchFailureKind::WasCanceled:
                    task->run(Exception { ExceptionCode::AbortError, WTF::move(message) });
                    break;
                }
                return JSValue::encode(jsUndefined());
            }
            if (object->inherits<ErrorInstance>()) {
                auto* error = uncheckedDowncast<ErrorInstance>(object);
                switch (error->errorType()) {
                case ErrorType::TypeError: {
                    auto catchScope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
                    String message = retrieveErrorMessageWithoutName(*globalObject, vm, error, catchScope);
                    task->run(Exception { ExceptionCode::TypeError, WTF::move(message) });
                    return JSValue::encode(jsUndefined());
                }
                case ErrorType::SyntaxError: {
                    auto catchScope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
                    String message = retrieveErrorMessageWithoutName(*globalObject, vm, error, catchScope);
                    task->run(Exception { ExceptionCode::JSSyntaxError, WTF::move(message) });
                    return JSValue::encode(jsUndefined());
                }
                default:
                    break;
                }
            }
        }

        auto catchScope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
        String message = retrieveErrorMessageWithoutName(*globalObject, vm, errorValue, catchScope);
        task->run(Exception { ExceptionCode::AbortError, WTF::move(message) });
        return JSValue::encode(jsUndefined());
    });

    promise->then(&globalObject, &fulfillHandler, &rejectHandler);
    globalScope->eventLoop().performMicrotaskCheckpoint(*m_vm);
}

template<typename JSGlobalScopePrototype, typename JSGlobalScope, typename GlobalScope>
void WorkerOrWorkletScriptController::initScriptWithSubclass()
{
    ASSERT(!m_globalScopeWrapper);

    JSLockHolder lock { vm() };

    // Explicitly protect the global object's prototype so it isn't collected
    // when we allocate the global object. (Once the global object is fully
    // constructed, it can mark its own prototype.)
    Structure* contextPrototypeStructure = JSGlobalScopePrototype::createStructure(*m_vm, nullptr, jsNull());
    auto* contextPrototype = JSGlobalScopePrototype::create(*m_vm, nullptr, contextPrototypeStructure);
    Structure* structure = JSGlobalScope::createStructure(*m_vm, nullptr, contextPrototype);
    auto* proxyStructure = JSGlobalProxy::createStructure(*m_vm, nullptr, jsNull());
    auto* proxy = JSGlobalProxy::create(*m_vm, proxyStructure);

    RefPtr globalScope = m_globalScope.get();
    SUPPRESS_MEMORY_UNSAFE_CAST auto& scope = static_cast<GlobalScope&>(*globalScope);
    m_globalScopeWrapper.set(*m_vm, JSGlobalScope::create(*m_vm, structure, scope, proxy));
    contextPrototypeStructure->setRealm(*m_vm, m_globalScopeWrapper.get());
    ASSERT(structure->realm() == m_globalScopeWrapper);
    ASSERT(m_globalScopeWrapper->realmMayBeNull() == m_globalScopeWrapper);
    contextPrototype->structure()->setRealm(*m_vm, m_globalScopeWrapper.get());
    auto* globalScopePrototype = JSGlobalScope::prototype(*m_vm, *m_globalScopeWrapper.get());
    globalScopePrototype->didBecomePrototype(*m_vm);
    contextPrototype->structure()->setPrototypeWithoutTransition(*m_vm, globalScopePrototype);

    proxy->setTarget(*m_vm, m_globalScopeWrapper.get());

    ASSERT(m_globalScopeWrapper->realmMayBeNull() == m_globalScopeWrapper);
    ASSERT(asObject(m_globalScopeWrapper->getPrototypeDirect())->realmMayBeNull() == m_globalScopeWrapper);

    lazyInitialize(m_consoleClient, makeUnique<WorkerConsoleClient>(*globalScope));
    m_globalScopeWrapper->setConsoleClient(*m_consoleClient);
    // Worklet global scopes previously routed microtasks to the VM's default queue
    // We preserve this behavior because AudioWorkletGlobalScope relies on DrainMicrotaskDelayScope to batch
    // microtask draining between render quanta, which only controls the VM's default
    // queue, not the event loop's queue.
    if (!is<WorkletGlobalScope>(m_globalScope))
        globalScope->addMicrotaskGlobalObject(m_globalScopeWrapper.get());
}

void WorkerOrWorkletScriptController::initScript()
{
    ASSERT(m_vm.get());
    JSC::DeferTermination deferTermination(*m_vm.get());

    if (is<DedicatedWorkerGlobalScope>(m_globalScope)) {
        initScriptWithSubclass<JSDedicatedWorkerGlobalScopePrototype, JSDedicatedWorkerGlobalScope, DedicatedWorkerGlobalScope>();
        return;
    }

    if (is<SharedWorkerGlobalScope>(m_globalScope)) {
        initScriptWithSubclass<JSSharedWorkerGlobalScopePrototype, JSSharedWorkerGlobalScope, SharedWorkerGlobalScope>();
        return;
    }

    if (is<ServiceWorkerGlobalScope>(m_globalScope)) {
        initScriptWithSubclass<JSServiceWorkerGlobalScopePrototype, JSServiceWorkerGlobalScope, ServiceWorkerGlobalScope>();
        return;
    }

    if (is<PaintWorkletGlobalScope>(m_globalScope)) {
        initScriptWithSubclass<JSPaintWorkletGlobalScopePrototype, JSPaintWorkletGlobalScope, PaintWorkletGlobalScope>();
        return;
    }

#if ENABLE(WEB_AUDIO)
    if (is<AudioWorkletGlobalScope>(m_globalScope)) {
        initScriptWithSubclass<JSAudioWorkletGlobalScopePrototype, JSAudioWorkletGlobalScope, AudioWorkletGlobalScope>();
        return;
    }
#endif

    ASSERT_NOT_REACHED();
}

} // namespace WebCore
