/*
 * Copyright (C) 2013-2017 Apple Inc. All rights reserved.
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
#include "JSMicrotask.h"

#include "AggregateError.h"
#include "BuiltinNames.h"
#include "Debugger.h"
#include "DeferTermination.h"
#include "FunctionCodeBlock.h"
#include "FunctionExecutable.h"
#include "GlobalObjectMethodTable.h"
#include "Interpreter.h"
#include "InterpreterInlines.h"
#include "IteratorOperations.h"
#include "MicrotaskCallInlines.h"
#include "JSArray.h"
#include "JSAsyncFromSyncIterator.h"
#include "JSAsyncFunctionGenerator.h"
#include "JSAsyncGenerator.h"
#include "JSAsyncGeneratorInlines.h"
#include "JSFunction.h"
#include "JSGenerator.h"
#include "JSGlobalObject.h"
#include "JSObjectInlines.h"
#include "JSModuleLoader.h"
#include "JSModuleNamespaceObject.h"
#include "JSModuleRecord.h"
#include "JSPromise.h"
#include "JSPromiseCombinatorsGlobalContext.h"
#include "JSPromiseConstructor.h"
#include "JSPromisePrototype.h"
#include "JSPromiseReaction.h"
#include "JSSentinel.h"
#include "LLIntThunks.h"
#include "Microtask.h"
#include "MicrotaskQueueInlines.h"
#include "ModuleGraphLoadingState.h"
#include "ModuleLoaderPayload.h"
#include "ModuleLoadingContext.h"
#include "ModuleRegistryEntry.h"
#include "ObjectConstructor.h"
#include "ScriptFetcher.h"
#include "ThrowScope.h"
#include "TopExceptionScope.h"
#include "VMEntryRecord.h"
#include "VMTrapsInlines.h"
#if ENABLE(WEBASSEMBLY)
#include "JSWebAssemblyStreamingContext.h"
#include "WebAssemblyCompileOptions.h"
#endif
#include <wtf/NoTailCalls.h>

WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN

namespace JSC {

NODELETE static ALWAYS_INLINE JSCell* dynamicCastToCell(JSValue value)
{
    if (value.isCell())
        return value.asCell();
    return nullptr;
}

template<typename... Args> requires (std::is_convertible_v<Args, JSValue> && ...)
static NEVER_INLINE JSValue callMicrotaskGeneric(JSGlobalObject*, JSValue functionObject, JSValue thisValue, JSCell* context, ASCIILiteral message, MicrotaskCallCache*, Args...);

template<typename... Args> requires (std::is_convertible_v<Args, JSValue> && ...)
static ALWAYS_INLINE JSValue callMicrotask(JSGlobalObject* globalObject, JSValue functionObject, JSValue thisValue, JSCell* context, ASCIILiteral message, MicrotaskCallCache* microtaskCallCache, Args... args)
{
    NO_TAIL_CALLS();

    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);
    static_assert(sizeof...(args) <= MicrotaskCall::maxCallArguments);

    if (microtaskCallCache) [[likely]] {
        auto* microtaskCall = microtaskCallCache->find(functionObject);
        if (microtaskCall && microtaskCall->canCallWithArgumentCount(1 + sizeof...(args))) [[likely]] {
            if (!vm.isSafeToRecurseSoft()) [[unlikely]]
                return throwStackOverflowError(globalObject, scope);
            scope.release();
            return microtaskCall->tryCallWithArguments(vm, uncheckedDowncast<JSFunction>(functionObject.asCell()), thisValue, context, args...);
        }
    }

    scope.release();
    return callMicrotaskGeneric(globalObject, functionObject, thisValue, context, message, microtaskCallCache, args...);
}

template<typename... Args> requires (std::is_convertible_v<Args, JSValue> && ...)
static NEVER_INLINE JSValue callMicrotaskGeneric(JSGlobalObject* globalObject, JSValue functionObject, JSValue thisValue, JSCell* context, ASCIILiteral message, MicrotaskCallCache* microtaskCallCache, Args... args)
{
    NO_TAIL_CALLS();

    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    auto callData = JSC::getCallDataInline(functionObject);
    if (callData.type == CallData::Type::None)
        return throwTypeError(globalObject, scope, message);

    ASSERT_WITH_MESSAGE(callData.type == CallData::Type::JS || callData.type == CallData::Type::Native, "Expected object to be callable but received %d", static_cast<int>(callData.type));
    ASSERT_WITH_MESSAGE(!thisValue.isEmpty(), "Expected thisValue to be non-empty. Use jsUndefined() if you meant to use undefined.");

    scope.assertNoException();

    ASSERT(!vm.isCollectorBusyOnCurrentThread());

    bool isJSCall = callData.type == CallData::Type::JS;
    JSScope* functionScope = nullptr;
    FunctionExecutable* functionExecutable = nullptr;
    TaggedNativeFunction nativeFunction;
    JSGlobalObject* calleeGlobalObject = nullptr;

    RefPtr<JSC::JITCode> jitCode;
    CodeBlock* newCodeBlock = nullptr;
    if (isJSCall) {
        functionScope = callData.js.scope;
        functionExecutable = callData.js.functionExecutable;
        if (!vm.isSafeToRecurseSoft()) [[unlikely]]
            return throwStackOverflowError(functionScope->realm(), scope);

        {
            DeferTraps deferTraps(vm); // We can't jettison this code if we're about to run it.

            // Compile the callee:
            functionExecutable->prepareForExecution<FunctionExecutable>(vm, uncheckedDowncast<JSFunction>(functionObject.asCell()), functionScope, CodeSpecializationKind::CodeForCall, newCodeBlock);
            RETURN_IF_EXCEPTION_WITH_TRAPS_DEFERRED(scope, scope.exception());
            ASSERT(newCodeBlock);
        }

        if (microtaskCallCache) {
            auto* jsFunction = uncheckedDowncast<JSFunction>(functionObject.asCell());
            auto* microtaskCall = microtaskCallCache->find(functionObject);
            if (!microtaskCall)
                microtaskCall = microtaskCallCache->nextEntryToReplace();
            microtaskCall->initialize(vm, jsFunction);
            RETURN_IF_EXCEPTION_WITH_TRAPS_DEFERRED(scope, scope.exception());

            if (auto result = microtaskCall->tryCallWithArguments(vm, jsFunction, thisValue, context, args...)) [[likely]] {
                scope.release();
                return result;
            }
            RETURN_IF_EXCEPTION_WITH_TRAPS_DEFERRED(scope, scope.exception());
        }

#if (CPU(ARM64) || CPU(X86_64)) && CPU(ADDRESS64) && !ENABLE(C_LOOP)
        if ((sizeof...(args) + 1) >= newCodeBlock->numParameters()) [[likely]] {
            auto* entry = functionExecutable->generatedJITCodeAddressForCall();
            auto* callee = asObject(functionObject.asCell());
            if constexpr (!sizeof...(args))
                return JSValue::decode(vmEntryToJavaScriptWith0Arguments(entry, &vm, newCodeBlock, callee, thisValue, context));
            else if constexpr (sizeof...(args) == 1)
                return JSValue::decode(vmEntryToJavaScriptWith1Arguments(entry, &vm, newCodeBlock, callee, thisValue, context, args...));
            else if constexpr (sizeof...(args) == 2)
                return JSValue::decode(vmEntryToJavaScriptWith2Arguments(entry, &vm, newCodeBlock, callee, thisValue, context, args...));
            else if constexpr (sizeof...(args) == 3)
                return JSValue::decode(vmEntryToJavaScriptWith3Arguments(entry, &vm, newCodeBlock, callee, thisValue, context, args...));
            else if constexpr (sizeof...(args) == 4)
                return JSValue::decode(vmEntryToJavaScriptWith4Arguments(entry, &vm, newCodeBlock, callee, thisValue, context, args...));
            else if constexpr (sizeof...(args) == 5)
                return JSValue::decode(vmEntryToJavaScriptWith5Arguments(entry, &vm, newCodeBlock, callee, thisValue, context, args...));
            else if constexpr (sizeof...(args) == 6)
                return JSValue::decode(vmEntryToJavaScriptWith6Arguments(entry, &vm, newCodeBlock, callee, thisValue, context, args...));
            else
                return { };
        }
#endif

        calleeGlobalObject = functionScope->realm();
        {
            AssertNoGC assertNoGC; // Ensure no GC happens. GC can replace CodeBlock in Executable.
            jitCode = functionExecutable->generatedJITCodeForCall();
        }
    } else {
        ASSERT(callData.type == CallData::Type::Native);
        nativeFunction = callData.native.function;
        calleeGlobalObject = asObject(functionObject)->realm();
        if (!vm.isSafeToRecurseSoft()) [[unlikely]]
            return throwStackOverflowError(calleeGlobalObject, scope);
    }

    // For native calls, fall back to the regular path
    scope.release();
    ProtoCallFrame protoCallFrame;
    std::array<EncodedJSValue, sizeof...(args)> argArray = { { JSValue::encode(args)... } };
    protoCallFrame.init(newCodeBlock, calleeGlobalObject, asObject(functionObject), thisValue, context, sizeof...(args) + 1, argArray.data());

    if (isJSCall) {
        ASSERT(jitCode == functionExecutable->generatedJITCodeForCall().ptr());
        return JSValue::decode(vmEntryToJavaScript(jitCode->addressForCall(), &vm, &protoCallFrame));
    }

#if ENABLE(WEBASSEMBLY)
    if (callData.native.isWasm)
        return JSValue::decode(vmEntryToWasm(uncheckedDowncast<WebAssemblyFunction>(functionObject)->jsToWasm(ArityCheckMode::MustCheckArity).taggedPtr(), &vm, &protoCallFrame));
#endif

    return JSValue::decode(vmEntryToNative(nativeFunction.taggedPtr(), &vm, &protoCallFrame));
}

// runInternalMicrotask dispatches with a tail call per job, which requires every job to share its
// exact signature. NEVER_INLINE keeps (PGO) inlining from growing the dispatcher's stack frame, since
// a larger frame and its stack check would be paid by every microtask, not just the inlined one.
#define JSC_DECLARE_INTERNAL_MICROTASK_JOB(name) \
    static NEVER_INLINE void run##name(JSGlobalObject*, VM&, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue argument2, MicrotaskCallCache*);
JSC_FOR_EACH_INTERNAL_MICROTASK(JSC_DECLARE_INTERNAL_MICROTASK_JOB)
#undef JSC_DECLARE_INTERNAL_MICROTASK_JOB

static void promiseResolveThenableJobFastSlow(JSGlobalObject* globalObject, JSPromise* promise, JSPromise* promiseToResolve)
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);

    // https://tc39.es/ecma262/#sec-newpromiseresolvethenablejob
    // NewPromiseResolveThenableJob step a: create resolving functions first so
    // an abrupt completion of the inlined `then` (SpeciesConstructor or
    // NewPromiseCapability throwing) routes to reject(error) per step c.
    auto [resolve, reject] = promiseToResolve->createResolvingFunctions(vm, globalObject);

    JSObject* constructor = promiseSpeciesConstructor(globalObject, promise);
    if (!scope.exception()) [[likely]] {
        auto capability = JSPromise::createNewPromiseCapability(globalObject, constructor);
        if (!scope.exception()) [[likely]] {
            promise->performPromiseThen(vm, globalObject, resolve, reject, capability);
            return;
        }
    }

    JSValue error = scope.exception()->value();
    if (!scope.clearExceptionExceptTermination()) [[unlikely]]
        return;

    auto arguments = WTF::toArray<EncodedJSValue>({
        JSValue::encode(error),
    });
    auto callData = JSC::getCallDataInline(reject);
    call(globalObject, reject, callData, jsUndefined(), ArgList { arguments.data(), arguments.size() });
    EXCEPTION_ASSERT(scope.exception() || true);
}

static void promiseResolveThenableJobWithInternalMicrotaskFastSlow(JSGlobalObject* globalObject, JSPromise* promise, InternalMicrotask task, JSValue context)
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);

    auto [resolve, reject] = JSPromise::createResolvingFunctionsWithInternalMicrotask(vm, globalObject, task, context);

    JSObject* constructor = promiseSpeciesConstructor(globalObject, promise);
    if (!scope.exception()) [[likely]] {
        auto capability = JSPromise::createNewPromiseCapability(globalObject, constructor);
        if (!scope.exception()) [[likely]] {
            promise->performPromiseThen(vm, globalObject, resolve, reject, capability);
            return;
        }
    }

    JSValue error = scope.exception()->value();
    if (!scope.clearExceptionExceptTermination()) [[unlikely]]
        return;

    auto arguments = WTF::toArray<EncodedJSValue>({
        JSValue::encode(error),
    });
    auto callData = JSC::getCallDataInline(reject);
    call(globalObject, reject, callData, jsUndefined(), ArgList { arguments.data(), arguments.size() });
    EXCEPTION_ASSERT(scope.exception() || true);
}

static void promiseResolveThenableJob(JSGlobalObject* globalObject, JSValue promise, JSValue then, JSValue resolve, JSValue reject, MicrotaskCallCache* microtaskCallCache = nullptr)
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);

    {
        callMicrotask(globalObject, then, promise, dynamicCastToCell(then), "|then| is not a function"_s, microtaskCallCache, resolve, reject);
        if (!scope.exception()) [[likely]]
            return;
    }

    JSValue error = scope.exception()->value();
    if (!scope.clearExceptionExceptTermination()) [[unlikely]]
        return;

    auto arguments = WTF::toArray<EncodedJSValue>({
        JSValue::encode(error),
    });
    call(globalObject, reject, jsUndefined(), ArgList { arguments.data(), arguments.size() }, "|reject| is not a function"_s);
    EXCEPTION_ASSERT(scope.exception() || true);
}

// Settle a cooperative-driver request (target is a driver, not a real .next() JSPromise). The iterator
// result belongs to the producer's realm (for an async generator that is the generator's realm even when
// driven cross-realm; for an AsyncFromSyncIterator it is the wrapper's realm), so use it for the object and
// the promise-then watchpoint. While the watchpoint holds the result is delivered internally and never
// escapes, so reuse the producer's cached result object; on invalidation `.then` becomes observable, so
// create a fresh object and take the full resolve path.
template<typename Producer>
static ALWAYS_INLINE void settleDriverWithIteratorResult(VM& vm, Producer* producer, JSValue value, bool done, JSValue target)
{
    JSGlobalObject* realm = producer->realm();
    if (realm->promiseThenWatchpointSet().isStillValid()) [[likely]] {
        JSObject* iteratorResult;
        JSValue cached = producer->cachedDriverResult();

        // The cached object is handed to `target` inside a fulfillment microtask and its value/done are only read
        // when that microtask runs. A single driver consumes serially (one outstanding request at a time), so it is
        // safe to mutate-and-reuse the cached object as long as the previous delivery was already consumed.
        // A JSAsyncGenerator is user-visible and can be driven by several consumers at once (two `for await` loops
        // over one generator, or two drivers hitting the completed fast path in the same turn). Its result may still
        // be in flight for one driver when we settle another. So reuse is only safe when this settlement targets the
        // same driver the object was last handed to.
        bool canReuse = cached.isObject();
        if constexpr (std::is_same_v<Producer, JSAsyncGenerator>)
            canReuse = canReuse && producer->cachedDriverResultTarget() == target;
        if (canReuse) [[likely]] {
            iteratorResult = asObject(cached);
            iteratorResult->putDirectOffset(vm, iteratorResultObjectValuePropertyOffset, value);
            iteratorResult->putDirectOffset(vm, iteratorResultObjectDonePropertyOffset, jsBoolean(done));
        } else {
            iteratorResult = createIteratorResultObject(realm, value, done);
            producer->setCachedDriverResult(vm, iteratorResult);
            if constexpr (std::is_same_v<Producer, JSAsyncGenerator>)
                producer->setCachedDriverResultTarget(vm, target);
        }
        JSPromise::fulfillWithInternalMicrotask(vm, realm, iteratorResult, InternalMicrotask::AsyncGeneratorDriverResume, target);
        return;
    }

    auto* iteratorResult = createIteratorResultObject(realm, value, done);
    JSPromise::resolveWithInternalMicrotask(realm, vm, iteratorResult, InternalMicrotask::AsyncGeneratorDriverResume, target);
}

static void asyncFromSyncIteratorContinueOrDone(JSGlobalObject* globalObject, VM& vm, JSAsyncFromSyncIterator* iterator, JSValue result, JSPromise::Status status, bool done, MicrotaskCallCache* microtaskCallCache)
{
    auto scope = DECLARE_THROW_SCOPE(vm);

    auto [target, closeSyncIteratorOnRejection] = iterator->extractTarget();

    switch (status) {
    case JSPromise::Status::Pending: {
        RELEASE_ASSERT_NOT_REACHED();
        break;
    }
    case JSPromise::Status::Rejected: {
        if (!done && closeSyncIteratorOnRejection) {
            JSObject* syncIterator = iterator->syncIterator();
            auto catchScope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
            JSValue returnMethod = syncIterator->get(globalObject, Identifiers::returnAtom());
            if (!catchScope.exception() && returnMethod.isCallable())
                callMicrotask(globalObject, returnMethod, syncIterator, dynamicCastToCell(returnMethod), "return is not a function"_s, microtaskCallCache);
            if (!catchScope.clearExceptionExceptTermination()) [[unlikely]] {
                scope.release();
                return;
            }
        }
        scope.release();
        if (auto* promise = dynamicDowncast<JSPromise>(target))
            promise->reject(vm, result);
        else
            JSPromise::rejectWithInternalMicrotask(vm, globalObject, result, InternalMicrotask::AsyncGeneratorDriverResume, target);
        break;
    }
    case JSPromise::Status::Fulfilled: {
        // A real .next()/.return()/.throw() settles its result JSPromise; the result object is created
        // fresh (it is observable by user code).
        if (auto* promise = dynamicDowncast<JSPromise>(target)) {
            auto* resultObject = createIteratorResultObject(globalObject, result, done);
            scope.release();
            promise->resolve(globalObject, vm, resultObject);
            break;
        }

        scope.release();
        settleDriverWithIteratorResult(vm, iterator, result, done, target);
        break;
    }
    }
}

static void runPromiseRaceResolveJob(JSGlobalObject*, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue, MicrotaskCallCache*)
{
    auto* promise = uncheckedDowncast<JSPromise>(argument0);
    JSGlobalObject* globalObject = promise->realm();
    JSValue resolution = argument1;
    auto status = static_cast<JSPromise::Status>(payload);

    if (promise->status() != JSPromise::Status::Pending)
        return;

    switch (status) {
    case JSPromise::Status::Pending: {
        RELEASE_ASSERT_NOT_REACHED();
        break;
    }
    case JSPromise::Status::Fulfilled: {
        promise->resolve(globalObject, vm, resolution);
        break;
    }
    case JSPromise::Status::Rejected: {
        promise->reject(vm, resolution);
        break;
    }
    }
}

static void runPromiseAllResolveJob(JSGlobalObject*, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    auto scope = DECLARE_THROW_SCOPE(vm);

    auto* globalContext = uncheckedDowncast<JSPromiseCombinatorsGlobalContext>(argument0);
    JSGlobalObject* globalObject = uncheckedDowncast<JSPromise>(globalContext->promise())->realm();
    JSValue resolution = argument1;
    uint64_t index = static_cast<uint64_t>(argument2.asAnyInt());
    auto status = static_cast<JSPromise::Status>(payload);

    switch (status) {
    case JSPromise::Status::Pending: {
        RELEASE_ASSERT_NOT_REACHED();
        break;
    }
    case JSPromise::Status::Fulfilled: {
        auto* values = uncheckedDowncast<JSArray>(globalContext->values());

        values->putDirectIndex(globalObject, index, resolution);
        RETURN_IF_EXCEPTION(scope, void());

        uint64_t count = globalContext->remainingElementsCount() - 1;
        globalContext->setRemainingElementsCount(count);
        if (!count) {
            auto* promise = uncheckedDowncast<JSPromise>(globalContext->promise());
            scope.release();
            promise->resolve(globalObject, vm, values);
        }
        break;
    }
    case JSPromise::Status::Rejected: {
        auto* promise = uncheckedDowncast<JSPromise>(globalContext->promise());
        scope.release();
        promise->reject(vm, resolution);
        break;
    }
    }
}

static void runPromiseAllSettledResolveJob(JSGlobalObject*, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    auto scope = DECLARE_THROW_SCOPE(vm);

    auto* globalContext = uncheckedDowncast<JSPromiseCombinatorsGlobalContext>(argument0);
    JSGlobalObject* globalObject = uncheckedDowncast<JSPromise>(globalContext->promise())->realm();
    JSValue resolution = argument1;
    uint64_t index = static_cast<uint64_t>(argument2.asAnyInt());
    auto status = static_cast<JSPromise::Status>(payload);

    auto* values = uncheckedDowncast<JSArray>(globalContext->values());

    JSObject* resultObject = nullptr;
    switch (status) {
    case JSPromise::Status::Pending: {
        RELEASE_ASSERT_NOT_REACHED();
        break;
    }
    case JSPromise::Status::Fulfilled: {
        resultObject = createPromiseAllSettledFulfilledResult(globalObject, resolution);
        break;
    }
    case JSPromise::Status::Rejected: {
        resultObject = createPromiseAllSettledRejectedResult(globalObject, resolution);
        break;
    }
    }

    values->putDirectIndex(globalObject, index, resultObject);
    RETURN_IF_EXCEPTION(scope, void());

    uint64_t count = globalContext->remainingElementsCount() - 1;
    globalContext->setRemainingElementsCount(count);
    if (!count) {
        auto* promise = uncheckedDowncast<JSPromise>(globalContext->promise());
        scope.release();
        promise->resolve(globalObject, vm, values);
    }
}

static void runPromiseAnyResolveJob(JSGlobalObject*, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    auto scope = DECLARE_THROW_SCOPE(vm);

    auto* globalContext = uncheckedDowncast<JSPromiseCombinatorsGlobalContext>(argument0);
    JSGlobalObject* globalObject = uncheckedDowncast<JSPromise>(globalContext->promise())->realm();
    JSValue resolution = argument1;
    uint64_t index = static_cast<uint64_t>(argument2.asAnyInt());
    auto status = static_cast<JSPromise::Status>(payload);

    switch (status) {
    case JSPromise::Status::Pending: {
        RELEASE_ASSERT_NOT_REACHED();
        break;
    }
    case JSPromise::Status::Fulfilled: {
        auto* promise = uncheckedDowncast<JSPromise>(globalContext->promise());
        scope.release();
        promise->resolve(globalObject, vm, resolution);
        break;
    }
    case JSPromise::Status::Rejected: {
        auto* errors = uncheckedDowncast<JSArray>(globalContext->values());

        errors->putDirectIndex(globalObject, index, resolution);
        RETURN_IF_EXCEPTION(scope, void());

        uint64_t count = globalContext->remainingElementsCount() - 1;
        globalContext->setRemainingElementsCount(count);
        if (!count) {
            auto* promise = uncheckedDowncast<JSPromise>(globalContext->promise());
            auto* aggregateError = createAggregateError(vm, globalObject->errorStructure(ErrorType::AggregateError), errors, String(), jsUndefined());
            scope.release();
            promise->reject(vm, aggregateError);
        }
        break;
    }
    }
}

static void asyncGeneratorBodyCall(JSGlobalObject*, JSAsyncGenerator*, JSValue resumeValue, int32_t resumeMode, MicrotaskCallCache*);
static void asyncGeneratorCompleteStep(JSGlobalObject*, JSAsyncGenerator*, JSValue, bool isThrow, bool done);
static void asyncGeneratorDrainQueue(JSGlobalObject*, JSAsyncGenerator*);
static void asyncGeneratorDispatchSuspend(JSGlobalObject*, JSAsyncGenerator*, JSValue value, MicrotaskCallCache*);

// https://tc39.es/ecma262/#sec-asyncgeneratorcompletestep
static void asyncGeneratorCompleteStep(JSGlobalObject* globalObject, JSAsyncGenerator* generator, JSValue value, bool isThrow, bool done)
{
    VM& vm = globalObject->vm();

    // 1-4. Remove the first request from the queue.
    auto* target = generator->dequeue(vm);
    ASSERT(target);

    // A real .next()/.throw()/.return() settles its result JSPromise directly.
    if (auto* promise = dynamicDowncast<JSPromise>(target)) {
        // 6. throw completion -> reject.
        if (isThrow) {
            promise->reject(vm, value);
            return;
        }

        // 7. normal completion -> resolve with CreateIteratorResultObject(value, done). The iterator
        // result object belongs to the generator's realm, not the realm of whoever called next().
        auto* iteratorResult = createIteratorResultObject(generator->realm(), value, done);
        promise->resolve(globalObject, vm, iteratorResult);
        return;
    }

    // resolveWithInternalMicrotask keeps resolvePromise's thenable check, matching a real Promise settlement.
    if (isThrow) {
        JSPromise::rejectWithInternalMicrotask(vm, globalObject, value, InternalMicrotask::AsyncGeneratorDriverResume, target);
        return;
    }

    settleDriverWithIteratorResult(vm, generator, value, done, target);
}

// https://tc39.es/ecma262/#sec-asyncgeneratorawaitreturn
void asyncGeneratorAwaitReturn(JSGlobalObject* globalObject, JSAsyncGenerator* generator)
{
    VM& vm = globalObject->vm();
    ASSERT(generator->state() == static_cast<int32_t>(JSAsyncGenerator::AsyncGeneratorState::DrainingQueue));
    JSPromise::resolveWithInternalMicrotaskForAsyncAwait(globalObject, vm, generator->resumeValue(), InternalMicrotask::AsyncGeneratorAwaitReturn, generator);
}

// https://tc39.es/ecma262/#sec-asyncgeneratordrainqueue
static void asyncGeneratorDrainQueue(JSGlobalObject* globalObject, JSAsyncGenerator* generator)
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    ASSERT(generator->state() == static_cast<int32_t>(JSAsyncGenerator::AsyncGeneratorState::DrainingQueue));

    // 3. Repeat, while the queue is not empty.
    while (!generator->isQueueEmpty()) {
        int32_t resumeMode = generator->resumeMode();

        // 5c. return completion -> AsyncGeneratorAwaitReturn and stop.
        if (resumeMode == static_cast<int32_t>(JSGenerator::ResumeMode::ReturnMode)) {
            scope.release();
            asyncGeneratorAwaitReturn(globalObject, generator);
            return;
        }

        // 5d. throw -> reject; normal -> resolve { undefined, true }.
        bool isThrow = resumeMode == static_cast<int32_t>(JSGenerator::ResumeMode::ThrowMode);
        asyncGeneratorCompleteStep(globalObject, generator, isThrow ? generator->resumeValue() : jsUndefined(), isThrow, /* done */ true);
        RETURN_IF_EXCEPTION(scope, void());
    }

    // 3a. queue empty -> completed.
    generator->setState(static_cast<int32_t>(JSAsyncGenerator::AsyncGeneratorState::Completed));
}

// https://tc39.es/ecma262/#sec-asyncgeneratorresume (then AsyncGeneratorStart's completion handling).
static void asyncGeneratorBodyCall(JSGlobalObject* globalObject, JSAsyncGenerator* generator, JSValue resumeValue, int32_t resumeMode, MicrotaskCallCache* microtaskCallCache)
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    int32_t state = generator->state();
    generator->setState(static_cast<int32_t>(JSAsyncGenerator::AsyncGeneratorState::Executing));

    JSValue generatorFunction = generator->next();
    JSValue generatorThis = generator->thisValue();

    JSValue value;
    JSValue error;
    {
        auto catchScope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
        value = callMicrotask(globalObject, generatorFunction, generatorThis, generator, "handler is not a function"_s, microtaskCallCache,
            generator, jsNumber(state >> JSAsyncGenerator::reasonShift), resumeValue, jsNumber(resumeMode));
        if (catchScope.exception()) [[unlikely]] {
            error = catchScope.exception()->value();
            if (!catchScope.clearExceptionExceptTermination()) [[unlikely]]
                return;
        }
    }

    state = generator->state();

    // The body suspended at an `await` or a `yield`/`yield*`.
    if (state > 0) {
        scope.release();
        asyncGeneratorDispatchSuspend(globalObject, generator, value, microtaskCallCache);
        return;
    }

    // https://tc39.es/ecma262/#sec-asyncgeneratorstart
    ASSERT(state == static_cast<int32_t>(JSAsyncGenerator::AsyncGeneratorState::Executing));
    // 4.g. Set acGen.[[AsyncGeneratorState]] to draining-queue.
    generator->setState(static_cast<int32_t>(JSAsyncGenerator::AsyncGeneratorState::DrainingQueue));
    // 4.h. If result is a normal completion, set result to NormalCompletion(undefined).
    // 4.i. If result is a return completion, set result to NormalCompletion(result.[[Value]]).
    // 4.j. Perform AsyncGeneratorCompleteStep(acGen, result, true).
    asyncGeneratorCompleteStep(globalObject, generator, error ? error : value, /* isThrow */ !!error, /* done */ true);
    RETURN_IF_EXCEPTION(scope, void());
    // 4.k. Perform AsyncGeneratorDrainQueue(acGen).
    RELEASE_AND_RETURN(scope, asyncGeneratorDrainQueue(globalObject, generator));
}

// https://tc39.es/ecma262/#sec-asyncgeneratorunwrapyieldresumption
static void asyncGeneratorUnwrapYieldResumption(JSGlobalObject* globalObject, JSAsyncGenerator* generator, JSValue resumeValue, int32_t resumeMode, MicrotaskCallCache* microtaskCallCache)
{
    VM& vm = globalObject->vm();
    int32_t state = generator->state();
    // A suspended-start (Init, state 0) generator may be resumed here -- e.g. the for-await driver
    // starting a fresh producer -- which is always a Normal-mode resume handled by asyncGeneratorBodyCall
    // below. Only the ReturnMode branch, which edits the suspend-reason bits, needs a positive state.
    ASSERT(state > 0 || (state == static_cast<int32_t>(JSAsyncGenerator::AsyncGeneratorState::Init) && resumeMode != static_cast<int32_t>(JSGenerator::ResumeMode::ReturnMode)));
    // 1. If resumptionValue is not a return completion, return ? resumptionValue.
    if (resumeMode != static_cast<int32_t>(JSGenerator::ResumeMode::ReturnMode)) {
        asyncGeneratorBodyCall(globalObject, generator, resumeValue, resumeMode, microtaskCallCache);
        return;
    }

    // 2. Let awaited be Completion(Await(resumptionValue.[[Value]])).
    // 3. If awaited is a throw completion, return ? awaited.
    // 4. Assert: awaited is a normal completion.
    // 5. Return ReturnCompletion(awaited.[[Value]]).
    generator->setState((state & ~JSAsyncGenerator::reasonMask) | static_cast<int32_t>(JSAsyncGenerator::AsyncGeneratorSuspendReason::Await));
    JSPromise::resolveWithInternalMicrotaskForAsyncAwait(globalObject, vm, resumeValue, InternalMicrotask::AsyncGeneratorBodyCallReturn, generator);
}

// https://tc39.es/ecma262/#sec-asyncgeneratorresume
void asyncGeneratorResume(JSGlobalObject* globalObject, JSAsyncGenerator* generator, MicrotaskCallCache* microtaskCallCache)
{
    // 1. Assert: gen.[[AsyncGeneratorState]] is either suspended-start or suspended-yield.
    ASSERT(generator->state() == static_cast<int32_t>(JSAsyncGenerator::AsyncGeneratorState::Init) || JSAsyncGenerator::isSuspendedYieldState(generator->state()));
    asyncGeneratorUnwrapYieldResumption(globalObject, generator, generator->resumeValue(), generator->resumeMode(), microtaskCallCache);
}

static JSValue resumeValueOrUndefined(JSValue resumeValue)
{
    return resumeValue.isEmpty() ? jsUndefined() : resumeValue;
}

void enqueueAsyncGeneratorDriver(JSGlobalObject* globalObject, JSAsyncGenerator* iterator, JSObject* driver, JSValue resumeValue, MicrotaskCallCache* microtaskCallCache)
{
    VM& vm = globalObject->vm();

    resumeValue = resumeValueOrUndefined(resumeValue);

    // Mirror AsyncGeneratorEnqueue's completed-state fast path: settle { undefined, true } without enqueuing.
    int32_t state = iterator->state();
    if (state == static_cast<int32_t>(JSAsyncGenerator::AsyncGeneratorState::Completed)) {
        settleDriverWithIteratorResult(vm, iterator, jsUndefined(), /* done */ true, driver);
        return;
    }

    iterator->enqueue(vm, resumeValue, static_cast<int32_t>(JSGenerator::ResumeMode::NormalMode), driver);

    // https://tc39.es/ecma262/#sec-asyncgeneratorenqueue step 6: a non-busy generator resumes immediately.
    if (state == static_cast<int32_t>(JSAsyncGenerator::AsyncGeneratorState::Init) || JSAsyncGenerator::isSuspendedYieldState(state))
        asyncGeneratorResume(globalObject, iterator, microtaskCallCache);
}

// If the Promise species is tampered after the fused open, fall back to the real next() so the consumer's Await
// still performs the observable PromiseResolve (Promise.prototype.constructor lookup) the fused driver would skip.
JSValue asyncIteratorNextWithDriver(JSGlobalObject* globalObject, JSObject* iterator, JSObject* driver, JSValue resumeValue, MicrotaskCallCache* microtaskCallCache)
{
    VM& vm = globalObject->vm();
    auto* generator = dynamicDowncast<JSAsyncGenerator>(iterator);

    if (globalObject->promiseSpeciesWatchpointSet().state() != IsWatched) [[unlikely]] {
        if (generator)
            return asyncGeneratorNext(globalObject, generator, resumeValueOrUndefined(resumeValue), microtaskCallCache);
        return asyncFromSyncIteratorNext(globalObject, uncheckedDowncast<JSAsyncFromSyncIterator>(iterator), resumeValue);
    }

    if (generator)
        enqueueAsyncGeneratorDriver(globalObject, generator, driver, resumeValue, microtaskCallCache);
    else
        driveAsyncFromSyncIteratorWithDriver(globalObject, uncheckedDowncast<JSAsyncFromSyncIterator>(iterator), driver, resumeValue);
    return vm.fastAsyncGeneratorSentinel();
}

// https://tc39.es/ecma262/#sec-asyncgeneratoryield
static void asyncGeneratorYield(JSGlobalObject* globalObject, JSAsyncGenerator* generator, JSValue value, MicrotaskCallCache* microtaskCallCache)
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    // Stay executing across CompleteStep so reentrant requests only enqueue.
    int32_t state = generator->state();
    generator->setState((state & ~JSAsyncGenerator::reasonMask) | static_cast<int32_t>(JSAsyncGenerator::AsyncGeneratorSuspendReason::Await));

    // 9. Perform AsyncGeneratorCompleteStep(gen, completion, false, previousRealm).
    asyncGeneratorCompleteStep(globalObject, generator, value, /* isThrow */ false, /* done */ false);
    RETURN_IF_EXCEPTION(scope, void());

    // 10. Let queue be gen.[[AsyncGeneratorQueue]].
    // 11. If queue is not empty, then
    if (!generator->isQueueEmpty()) {
        // 11.a. NOTE: Execution continues without suspending the generator.
        // 11.b. Let toYield be the first element of queue.
        // 11.c. Let resumptionValue be Completion(toYield.[[Completion]]).
        // 11.d. Return ? AsyncGeneratorUnwrapYieldResumption(resumptionValue).
        scope.release();
        asyncGeneratorUnwrapYieldResumption(globalObject, generator, generator->resumeValue(), generator->resumeMode(), microtaskCallCache);
        return;
    }
    // 12. Set gen.[[AsyncGeneratorState]] to suspended-yield.
    state = generator->state();
    generator->setState((state & ~JSAsyncGenerator::reasonMask) | static_cast<int32_t>(JSAsyncGenerator::AsyncGeneratorSuspendReason::Yield));
}

// Plain `yield`'s operand Await (AsyncGeneratorYield(? Await(value))) has settled.
static void runAsyncGeneratorYieldAwaited(JSGlobalObject*, VM&, InternalMicrotask, uint8_t payload, JSValue, JSValue argument1, JSValue argument2, MicrotaskCallCache* microtaskCallCache)
{
    auto* generator = uncheckedDowncast<JSAsyncGenerator>(argument2);
    JSGlobalObject* globalObject = generator->realm();
    JSValue result = argument1;
    auto status = static_cast<JSPromise::Status>(payload);

    switch (status) {
    case JSPromise::Status::Pending:
        RELEASE_ASSERT_NOT_REACHED();
        return;
    case JSPromise::Status::Rejected:
        // `? Await(value)` threw -> resume the body with a throw at the yield.
        asyncGeneratorBodyCall(globalObject, generator, result, static_cast<int32_t>(JSGenerator::ResumeMode::ThrowMode), microtaskCallCache);
        return;
    case JSPromise::Status::Fulfilled:
        asyncGeneratorYield(globalObject, generator, result, microtaskCallCache);
        return;
    }
}

// The body suspended (state > 0); dispatch on the suspend reason:
//   Await        `await x`   -> resume the body once x settles (AsyncGeneratorBodyCallNormal).
//   Yield        `yield x`   -> AsyncGeneratorYield(? Await(value)): Await first (AsyncGeneratorYieldAwaited).
//   YieldNoAwait `yield* x`  -> AsyncGeneratorYield(value): deliver directly.
static void asyncGeneratorDispatchSuspend(JSGlobalObject* globalObject, JSAsyncGenerator* generator, JSValue value, MicrotaskCallCache* microtaskCallCache)
{
    VM& vm = globalObject->vm();

    if (value == vm.fastAsyncGeneratorSentinel())
        return;

    int32_t state = generator->state();
    switch (static_cast<JSAsyncGenerator::AsyncGeneratorSuspendReason>(state & JSAsyncGenerator::reasonMask)) {
    case JSAsyncGenerator::AsyncGeneratorSuspendReason::Await: {
        JSPromise::resolveWithInternalMicrotaskForAsyncAwait(globalObject, vm, value, InternalMicrotask::AsyncGeneratorBodyCallNormal, generator);
        return;
    }
    case JSAsyncGenerator::AsyncGeneratorSuspendReason::Yield: {
        generator->setState((state & ~JSAsyncGenerator::reasonMask) | static_cast<int32_t>(JSAsyncGenerator::AsyncGeneratorSuspendReason::Await));
        JSPromise::resolveWithInternalMicrotaskForAsyncAwait(globalObject, vm, value, InternalMicrotask::AsyncGeneratorYieldAwaited, generator);
        return;
    }
    case JSAsyncGenerator::AsyncGeneratorSuspendReason::YieldNoAwait: {
        asyncGeneratorYield(globalObject, generator, value, microtaskCallCache);
        return;
    }
    }
}

static void runAsyncGeneratorBodyCallNormal(JSGlobalObject*, VM&, InternalMicrotask, uint8_t payload, JSValue, JSValue argument1, JSValue argument2, MicrotaskCallCache* microtaskCallCache)
{
    auto* generator = uncheckedDowncast<JSAsyncGenerator>(argument2);
    JSGlobalObject* globalObject = generator->realm();
    JSValue result = argument1;
    auto status = static_cast<JSPromise::Status>(payload);

    switch (status) {
    case JSPromise::Status::Pending:
        RELEASE_ASSERT_NOT_REACHED();
        break;
    case JSPromise::Status::Rejected:
        asyncGeneratorBodyCall(globalObject, generator, result, static_cast<int32_t>(JSGenerator::ResumeMode::ThrowMode), microtaskCallCache);
        return;
    case JSPromise::Status::Fulfilled:
        asyncGeneratorBodyCall(globalObject, generator, result, static_cast<int32_t>(JSGenerator::ResumeMode::NormalMode), microtaskCallCache);
        return;
    }
}

static void runAsyncGeneratorBodyCallReturn(JSGlobalObject*, VM&, InternalMicrotask, uint8_t payload, JSValue, JSValue argument1, JSValue argument2, MicrotaskCallCache* microtaskCallCache)
{
    auto* generator = uncheckedDowncast<JSAsyncGenerator>(argument2);
    JSGlobalObject* globalObject = generator->realm();
    JSValue result = argument1;
    auto status = static_cast<JSPromise::Status>(payload);

    switch (status) {
    case JSPromise::Status::Pending:
        RELEASE_ASSERT_NOT_REACHED();
        break;
    case JSPromise::Status::Rejected:
        asyncGeneratorBodyCall(globalObject, generator, result, static_cast<int32_t>(JSGenerator::ResumeMode::ThrowMode), microtaskCallCache);
        return;
    case JSPromise::Status::Fulfilled:
        asyncGeneratorBodyCall(globalObject, generator, result, static_cast<int32_t>(JSGenerator::ResumeMode::ReturnMode), microtaskCallCache);
        return;
    }
}

// https://tc39.es/ecma262/#sec-asyncgeneratorawaitreturn
static void runAsyncGeneratorAwaitReturn(JSGlobalObject*, VM&, InternalMicrotask, uint8_t payload, JSValue, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    auto* generator = uncheckedDowncast<JSAsyncGenerator>(argument2);
    JSGlobalObject* globalObject = generator->realm();
    JSValue result = argument1;
    auto status = static_cast<JSPromise::Status>(payload);

    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    ASSERT(generator->state() == static_cast<int32_t>(JSAsyncGenerator::AsyncGeneratorState::DrainingQueue));

    switch (status) {
    case JSPromise::Status::Pending:
        RELEASE_ASSERT_NOT_REACHED();
        return;
    case JSPromise::Status::Fulfilled:
        asyncGeneratorCompleteStep(globalObject, generator, result, /* isThrow */ false, /* done */ true);
        RETURN_IF_EXCEPTION(scope, void());
        break;
    case JSPromise::Status::Rejected:
        asyncGeneratorCompleteStep(globalObject, generator, result, /* isThrow */ true, /* done */ true);
        RETURN_IF_EXCEPTION(scope, void());
        break;
    }

    RELEASE_AND_RETURN(scope, asyncGeneratorDrainQueue(globalObject, generator));
}

static void promiseFinallyAwaitJob(JSGlobalObject* globalObject, VM& vm, JSValue settledValue, JSSlimPromiseReaction* context, JSPromise::Status status)
{
    auto* resultPromise = uncheckedDowncast<JSPromise>(context->promise());
    JSValue originalValue = context->handlerOrContext();
    bool wasFulfilled = context->isFulfillHandler();

    if (status == JSPromise::Status::Rejected) {
        resultPromise->rejectPromise(vm, settledValue);
        return;
    }

    if (wasFulfilled)
        resultPromise->resolvePromise(globalObject, vm, originalValue);
    else
        resultPromise->rejectPromise(vm, originalValue);
}

static void runPromiseFinallyReactionJob(JSGlobalObject*, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue argument2, MicrotaskCallCache* microtaskCallCache)
{
    auto scope = DECLARE_THROW_SCOPE(vm);

    auto* resultPromise = uncheckedDowncast<JSPromise>(argument0);
    JSGlobalObject* globalObject = resultPromise->realm();
    JSValue valueOrReason = argument1;
    auto* context = uncheckedDowncast<JSSlimPromiseReaction>(argument2);
    auto status = static_cast<JSPromise::Status>(payload);

    JSValue onFinally = context->handlerOrContext();

    JSValue result;
    JSValue error;
    {
        auto catchScope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
        result = callMicrotask(globalObject, onFinally, jsUndefined(), resultPromise, "onFinally is not a function"_s, microtaskCallCache);
        if (catchScope.exception()) {
            error = catchScope.exception()->value();
            if (!catchScope.clearExceptionExceptTermination()) [[unlikely]] {
                scope.release();
                return;
            }
        }
    }

    if (error) {
        resultPromise->rejectPromise(vm, error);
        return;
    }

    context->setHandlerOrContext(vm, valueOrReason);
    context->setPerCellBit(status == JSPromise::Status::Fulfilled);

    if (result.inherits<JSPromise>()) {
        auto* promise = uncheckedDowncast<JSPromise>(result);
        if (promise->realm() == globalObject && promise->isThenFastAndNonObservable()) {
            scope.release();
            promise->performPromiseThenWithInternalMicrotask(vm, InternalMicrotask::PromiseFinallyAwaitJob, resultPromise, context);
            return;
        }
    }

    if (!result.isObject()) {
        scope.release();
        promiseFinallyAwaitJob(globalObject, vm, result, context, JSPromise::Status::Fulfilled);
        return;
    }

    auto* resolutionObject = asObject(result);
    if (isDefinitelyNonThenable(resolutionObject, globalObject)) {
        scope.release();
        promiseFinallyAwaitJob(globalObject, vm, result, context, JSPromise::Status::Fulfilled);
        return;
    }

    JSValue then;
    {
        auto catchScope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
        then = resolutionObject->get(globalObject, Identifiers::thenAtom());
        if (catchScope.exception()) [[unlikely]] {
            error = catchScope.exception()->value();
            if (!catchScope.clearExceptionExceptTermination()) [[unlikely]] {
                scope.release();
                return;
            }
        }
    }
    if (error) [[unlikely]] {
        scope.release();
        promiseFinallyAwaitJob(globalObject, vm, error, context, JSPromise::Status::Rejected);
        return;
    }

    if (!then.isCallable()) [[likely]] {
        scope.release();
        promiseFinallyAwaitJob(globalObject, vm, result, context, JSPromise::Status::Fulfilled);
        return;
    }

    auto [resolve, reject] = JSPromise::createResolvingFunctionsWithInternalMicrotask(vm, globalObject, InternalMicrotask::PromiseFinallyAwaitJob, context);
    scope.release();
    promiseResolveThenableJob(globalObject, resolutionObject, then, resolve, reject, microtaskCallCache);
}

static void runAsyncModuleExecutionDone(JSGlobalObject*, VM&, InternalMicrotask, uint8_t payload, JSValue, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    auto* module = uncheckedDowncast<JSModuleRecord>(argument2);
    JSGlobalObject* globalObject = module->realm();
    JSValue value = argument1;
    auto status = static_cast<JSPromise::Status>(payload);

    if (status == JSPromise::Status::Fulfilled) {
        module->asyncExecutionFulfilled(globalObject);
        return;
    }

    ASSERT(status == JSPromise::Status::Rejected);
    module->asyncExecutionRejected(globalObject, value);
}

void asyncModuleResolveEvaluation(JSGlobalObject* globalObject, VM& vm, ThrowScope& scope, JSModuleRecord* module, JSValue result)
{
    auto* capability = module->asyncCapability();

    if (scope.exception()) [[unlikely]] {
        capability->rejectWithCaughtException(vm, scope);
        return;
    }

    if (result == vm.fastAsyncGeneratorSentinel()) {
        // The module suspended cooperatively driving an async generator, which
        // already holds this module in its queue as the driver. Do not schedule our own resume.
        return;
    }

    if (module->isTopLevelExecutionFinished())
        RELEASE_AND_RETURN(scope, capability->resolve(globalObject, vm, result));
    RELEASE_AND_RETURN(scope, JSPromise::resolveWithInternalMicrotaskForAsyncAwait(globalObject, vm, result, InternalMicrotask::AsyncModuleExecutionResume, module));
}

static void asyncModuleExecutionResume(JSGlobalObject* globalObject, VM& vm, JSModuleRecord* module, JSValue resolution, JSPromise::Status status)
{
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSValue resumeMode = jsNumber(status == JSPromise::Status::Fulfilled
        ? static_cast<int32_t>(JSGenerator::ResumeMode::NormalMode)
        : static_cast<int32_t>(JSGenerator::ResumeMode::ThrowMode));

    JSValue result = module->evaluate(globalObject, resolution, resumeMode);
    asyncModuleResolveEvaluation(globalObject, vm, scope, module, result);
}

static void runModuleRegistryFetchSettled(JSGlobalObject* globalObject, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    auto scope = DECLARE_THROW_SCOPE(vm);

    // argument0 = pre-created modulePromise
    // argument1 = resolution (JSSourceCode* for JS/WASM/JSON/text, JSValue for anything else) or rejection (error)
    // argument2 = ModuleRegistryEntry*
    auto* entry = uncheckedDowncast<ModuleRegistryEntry>(argument2);
    auto* modulePromise = uncheckedDowncast<JSPromise>(argument0);
    auto status = static_cast<JSPromise::Status>(payload);
    if (status == JSPromise::Status::Fulfilled) {
        auto moduleData = argument1;
        JSPromise* makeModulePromise = JSModuleLoader::makeModule(globalObject, entry->key(), moduleData);
        if (scope.exception()) {
            modulePromise->rejectWithCaughtException(vm, scope);
            return;
        }
        makeModulePromise->performPromiseThenWithInternalMicrotask(vm, InternalMicrotask::ModuleRegistryModuleSettled, modulePromise, entry);
    } else {
        JSValue errorValue = argument1;
        if (auto* error = dynamicDowncast<ErrorInstance>(errorValue))
            JSModuleLoader::attachErrorInfo(globalObject, error, nullptr, entry->key(), entry->moduleType(), JSModuleLoader::ModuleFailure::Kind::Instantiation);
        entry->setFetchError(globalObject, errorValue);
        modulePromise->reject(vm, errorValue);
    }
}

static void runModuleRegistryModuleSettled(JSGlobalObject* globalObject, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    // argument0 = pre-created modulePromise
    // argument1 = resolution (AbstractModuleRecord*) or rejection (error)
    // argument2 = ModuleRegistryEntry*
    auto* entry = uncheckedDowncast<ModuleRegistryEntry>(argument2);
    auto* modulePromise = uncheckedDowncast<JSPromise>(argument0);
    auto status = static_cast<JSPromise::Status>(payload);
    if (status == JSPromise::Status::Fulfilled) {
        auto* moduleRecord = downcast<AbstractModuleRecord>(argument1);
        entry->fetchComplete(globalObject, moduleRecord);
        modulePromise->fulfill(vm, moduleRecord);
    } else {
        JSValue errorValue = argument1;
        entry->setEvaluationError(globalObject, errorValue);
        modulePromise->reject(vm, errorValue);
    }
}

static void runModuleGraphLoadingError(JSGlobalObject* globalObject, VM& vm, InternalMicrotask, uint8_t payload, JSValue, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    auto scope = DECLARE_THROW_SCOPE(vm);

    // argument0 = unused (jsUndefined)
    // argument1 = resolution value or error
    // argument2 = ModuleGraphLoadingState*
    auto status = static_cast<JSPromise::Status>(payload);
    if (status == JSPromise::Status::Rejected) {
        auto* state = uncheckedDowncast<ModuleGraphLoadingState>(argument2);
        JSValue errorValue = argument1;
        if (auto* error = dynamicDowncast<ErrorInstance>(errorValue)) {
            errorValue = JSModuleLoader::maybeDuplicateFetchError(globalObject, error);
            RETURN_IF_EXCEPTION(scope, void());
        }
        state->promise()->reject(vm, errorValue);
    }
}

static void runModuleLoadStep(JSGlobalObject* globalObject, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    auto scope = DECLARE_THROW_SCOPE(vm);

    // argument0 = pre-created loadPromise
    // argument1 = resolution value or error
    // argument2 = ModuleLoadingContext*
    auto* context = uncheckedDowncast<ModuleLoadingContext>(argument2);
    auto* loadPromise = uncheckedDowncast<JSPromise>(argument0);
    auto status = static_cast<JSPromise::Status>(payload);

    switch (context->step()) {
    case ModuleLoadingContext::Step::Main: {
        // modulePromise settled: on fulfillment, call loadRequestedModules and chain next step
        if (status == JSPromise::Status::Fulfilled) {
            auto* module = downcast<AbstractModuleRecord>(argument1);
            context->module(vm, module);
            JSPromise* requestedPromise = globalObject->moduleLoader()->loadRequestedModules(globalObject, module, context->scriptFetcher());
            if (scope.exception()) {
                loadPromise->rejectWithCaughtException(vm, scope);
                return;
            }
            context->setStep(ModuleLoadingContext::Step::Requested);
            requestedPromise->performPromiseThenWithInternalMicrotask(vm, InternalMicrotask::ModuleLoadStep, loadPromise, context);
        } else
            loadPromise->reject(vm, argument1);
        return;
    }
    case ModuleLoadingContext::Step::Requested: {
        // loadRequestedModules settled: on fulfillment, call finishLoading and update entry
        if (status == JSPromise::Status::Fulfilled) {
            auto* module = context->module();
            globalObject->moduleLoader()->finishLoadingImportedModule(globalObject, context->referrer(), context->moduleRequest(), context->payload(), module, context->scriptFetcher());
            if (scope.exception()) {
                loadPromise->rejectWithCaughtException(vm, scope);
                return;
            }

            // setEntryRecord logic
            auto* entry = context->entry();
            if (auto* cyclic = dynamicDowncast<CyclicModuleRecord>(module); cyclic && cyclic->status() != CyclicModuleRecord::Status::Unlinked) {
                ASSERT(cyclic->status() != CyclicModuleRecord::Status::Linking);
                loadPromise->fulfill(vm, entry->record());
            } else {
                entry->setRecord(vm, module);
                entry->setStatus(ModuleRegistryEntry::Status::Fetched);
                loadPromise->fulfill(vm, entry->record());
            }
        } else {
            // onRejected logic: store evaluation error on entry
            auto* entry = context->entry();
            JSValue errorValue = argument1;
            entry->setEvaluationError(globalObject, errorValue);
            loadPromise->reject(vm, errorValue);
        }
        return;
    }
    case ModuleLoadingContext::Step::Cached: {
        // Cached loadPromise settled: on fulfillment, call finishLoading
        if (status == JSPromise::Status::Fulfilled) {
            auto* module = downcast<AbstractModuleRecord>(argument1);
            globalObject->moduleLoader()->finishLoadingImportedModule(globalObject, context->referrer(), context->moduleRequest(), context->payload(), module, context->scriptFetcher());
            if (scope.exception()) {
                loadPromise->rejectWithCaughtException(vm, scope);
                return;
            }
            loadPromise->fulfill(vm, module);
        } else {
            auto* entry = context->entry();
            JSValue errorValue = argument1;
            entry->setEvaluationError(globalObject, errorValue);
            loadPromise->reject(vm, errorValue);
        }
        return;
    }
    }

    RELEASE_ASSERT_NOT_REACHED();
}

static void runModuleLoadTopSettled(JSGlobalObject* globalObject, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    auto scope = DECLARE_THROW_SCOPE(vm);

    // loadModule first overload: fetch promise settled
    // argument0 = pre-created intermediatePromise
    // argument1 = resolution (JSSourceCode* for JS/WASM/JSON/text, JSValue for anything else) or error
    // argument2 = ModuleLoadingContext*
    auto* context = uncheckedDowncast<ModuleLoadingContext>(argument2);
    auto* intermediatePromise = uncheckedDowncast<JSPromise>(argument0);
    auto status = static_cast<JSPromise::Status>(payload);
    if (status == JSPromise::Status::Fulfilled) {
        auto moduleData = argument1;

        const Identifier& specifier = context->moduleRequest().m_specifier;
        auto type = context->moduleRequest().type();
        ScriptFetcher* scriptFetcher = context->scriptFetcher();

        globalObject->moduleLoader()->provideFetch(globalObject, specifier, type, moduleData);
        if (scope.exception()) {
            intermediatePromise->rejectWithCaughtException(vm, scope);
            return;
        }

        JSPromise* statePromise = JSPromise::create(vm, globalObject->promiseStructure());
        statePromise->markAsHandled();
        AbstractModuleRecord::ModuleRequest request { specifier, ScriptFetchParameters::create(type) };
        // combinedCell is the host-defined payload AND the AND-join state for loadPromise+statePromise.
        // For dynamic import we wrap statePromise; for graph load we use the ModuleGraphLoadingState directly.
        JSCell* combinedCell;
        JSPromise* loadPromise;

        OptionSet<ModuleLoadFlag> innerLoadFlags;
        if (context->useImportMap())
            innerLoadFlags.add(ModuleLoadFlag::UseImportMap);
        if (context->dynamic()) {
            combinedCell = ModuleLoaderPayload::create(vm, statePromise, context->deferred());
            loadPromise = globalObject->moduleLoader()->loadModule(globalObject, globalObject, request, combinedCell, scriptFetcher, innerLoadFlags);
        } else {
            combinedCell = ModuleGraphLoadingState::create(vm, statePromise, scriptFetcher);
            if (context->evaluate())
                innerLoadFlags.add(ModuleLoadFlag::Evaluate);
            loadPromise = globalObject->moduleLoader()->loadModule(globalObject, globalObject, request, combinedCell, scriptFetcher, innerLoadFlags);
            if (scope.exception()) {
                intermediatePromise->rejectWithCaughtException(vm, scope);
                return;
            }
            // Specifier transform: instead of creating a closure, use a microtask
            JSPromise* transformedStatePromise = JSPromise::create(vm, globalObject->promiseStructure());
            transformedStatePromise->markAsHandled();
            statePromise->performPromiseThenWithInternalMicrotask(vm, InternalMicrotask::ModuleLoadSpecifierTransform, transformedStatePromise, context);
            statePromise = transformedStatePromise;
        }

        if (scope.exception()) {
            intermediatePromise->rejectWithCaughtException(vm, scope);
            return;
        }

        JSPromise* combinedPromise = JSPromise::create(vm, globalObject->promiseStructure());
        combinedPromise->markAsHandled();

        loadPromise->performPromiseThenWithInternalMicrotask(vm, InternalMicrotask::ModuleLoadCombinedLoadSettled, combinedPromise, combinedCell);
        statePromise->performPromiseThenWithInternalMicrotask(vm, InternalMicrotask::ModuleLoadCombinedStateSettled, combinedPromise, combinedCell);

        intermediatePromise->pipeFrom(vm, combinedPromise);
    } else {
        // onFetchRejected logic
        const Identifier& specifier = context->moduleRequest().m_specifier;
        auto type = context->moduleRequest().type();
        JSValue errorValue = argument1;
        if (auto* error = dynamicDowncast<ErrorInstance>(errorValue)) {
            auto failure = JSModuleLoader::getErrorInfo(globalObject, error);
            // https://html.spec.whatwg.org/multipage/webappapis.html#fetch-a-single-module-script step 13.1
            // Don't register the module unless it's an evaluation error.
            if (failure.isEvaluationError(specifier, type)) {
                ModuleRegistryEntry* entry = globalObject->moduleLoader()->ensureRegistered(globalObject, specifier, type);
                if (scope.exception()) {
                    intermediatePromise->rejectWithCaughtException(vm, scope);
                    return;
                }
                entry->setEvaluationError(globalObject, error);
            }
        }
        intermediatePromise->reject(vm, errorValue);
    }
}

static void runModuleLoadTopRejected(JSGlobalObject* globalObject, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    // loadModule first overload: onLoadRejected
    // argument0 = pre-created resultPromise
    // argument1 = resolution or error
    // argument2 = ModuleLoadingContext*
    auto* context = uncheckedDowncast<ModuleLoadingContext>(argument2);
    auto* resultPromise = uncheckedDowncast<JSPromise>(argument0);
    auto status = static_cast<JSPromise::Status>(payload);
    if (status == JSPromise::Status::Fulfilled)
        resultPromise->fulfill(vm, argument1);
    else {
        const Identifier& specifier = context->moduleRequest().m_specifier;
        auto type = context->moduleRequest().type();
        // https://html.spec.whatwg.org/multipage/webappapis.html#fetch-a-single-module-script step 13.1
        // Only set an error if the entry already exists.
        if (ModuleRegistryEntry* entry = globalObject->moduleLoader()->getRegisteredMayBeNull(specifier, type))
            entry->setEvaluationError(globalObject, argument1);
        resultPromise->reject(vm, argument1);
    }
}

static void runModuleLoadSpecifierTransform(JSGlobalObject*, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    // Transforms resolution to specifier identifier
    // argument0 = pre-created transformedStatePromise
    // argument1 = resolution
    // argument2 = ModuleLoadingContext*
    auto* transformedPromise = uncheckedDowncast<JSPromise>(argument0);
    auto status = static_cast<JSPromise::Status>(payload);
    if (status == JSPromise::Status::Fulfilled) {
        auto* context = uncheckedDowncast<ModuleLoadingContext>(argument2);
        transformedPromise->fulfill(vm, identifierToJSValue(vm, context->moduleRequest().m_specifier));
    } else
        transformedPromise->reject(vm, argument1);
}

static void runModuleLoadCombinedLoadSettled(JSGlobalObject*, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    // Combined promise: load side settled
    // argument0 = combinedPromise
    // argument1 = resolution or error
    // argument2 = ModuleGraphLoadingState* (graph load) or ModuleLoaderPayload* (dynamic import)
    auto* combinedPromise = uncheckedDowncast<JSPromise>(argument0);
    auto* combinedCell = argument2.asCell();
    ASSERT(isModuleLoaderHostDefinedPayload(combinedCell));
    auto status = static_cast<JSPromise::Status>(payload);
    bool fullySettled;
    if (auto* state = dynamicDowncast<ModuleGraphLoadingState>(combinedCell))
        fullySettled = state->decrementRemaining();
    else
        fullySettled = uncheckedDowncast<ModuleLoaderPayload>(combinedCell)->decrementRemaining();
    switch (combinedPromise->status()) {
    case JSPromise::Status::Pending: {
        if (status == JSPromise::Status::Fulfilled) {
            if (!fullySettled)
                return;
            JSValue fulfillmentValue;
            if (auto* state = dynamicDowncast<ModuleGraphLoadingState>(combinedCell))
                fulfillmentValue = state->fulfillment();
            else
                fulfillmentValue = uncheckedDowncast<ModuleLoaderPayload>(combinedCell)->fulfillment();
            ASSERT(fulfillmentValue);
            combinedPromise->fulfill(vm, fulfillmentValue);
        } else
            combinedPromise->reject(vm, argument1);
        return;
    }
    default:
        return;
    }
}

static void runModuleLoadCombinedStateSettled(JSGlobalObject*, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    // Combined promise: state side settled
    // argument0 = combinedPromise
    // argument1 = resolution or error
    // argument2 = ModuleGraphLoadingState* (graph load) or ModuleLoaderPayload* (dynamic import)
    auto* combinedPromise = uncheckedDowncast<JSPromise>(argument0);
    auto* combinedCell = argument2.asCell();
    ASSERT(isModuleLoaderHostDefinedPayload(combinedCell));
    auto status = static_cast<JSPromise::Status>(payload);
    bool fullySettled;
    if (auto* state = dynamicDowncast<ModuleGraphLoadingState>(combinedCell)) {
        fullySettled = state->decrementRemaining();
        if (status == JSPromise::Status::Fulfilled && !fullySettled)
            state->setFulfillment(vm, argument1);
    } else {
        auto* p = uncheckedDowncast<ModuleLoaderPayload>(combinedCell);
        fullySettled = p->decrementRemaining();
        if (status == JSPromise::Status::Fulfilled && !fullySettled)
            p->setFulfillment(vm, argument1);
    }
    switch (combinedPromise->status()) {
    case JSPromise::Status::Pending:
        if (status == JSPromise::Status::Fulfilled) {
            if (fullySettled)
                combinedPromise->fulfill(vm, argument1);
        } else
            combinedPromise->reject(vm, argument1);
        return;
    default:
        return;
    }
}

static void runModuleLoadLinkEvaluateSettled(JSGlobalObject* globalObject, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    auto scope = DECLARE_THROW_SCOPE(vm);

    // loadModule second overload: onFulfilled
    // argument0 = pre-created resultPromise
    // argument1 = resolution (AbstractModuleRecord*) or error
    // argument2 = ModuleLoadingContext*
    auto* context = uncheckedDowncast<ModuleLoadingContext>(argument2);
    auto* resultPromise = uncheckedDowncast<JSPromise>(argument0);
    auto status = static_cast<JSPromise::Status>(payload);
    if (status == JSPromise::Status::Fulfilled) {
        auto* record = downcast<AbstractModuleRecord>(argument1);
        if (context->evaluate()) {
            record->link(globalObject, context->scriptFetcher());
            JSModuleLoader::attachErrorInfo(globalObject, scope, record, record->moduleKey(), record->moduleType(), JSModuleLoader::ModuleFailure::Kind::Instantiation);
            if (scope.exception()) {
                resultPromise->rejectWithCaughtException(vm, scope);
                return;
            }
            JSPromise* evaluatePromise = record->evaluate(globalObject);
            JSModuleLoader::attachErrorInfo(globalObject, scope, record, record->moduleKey(), record->moduleType(), JSModuleLoader::ModuleFailure::Kind::Evaluation);
            if (scope.exception()) {
                resultPromise->rejectWithCaughtException(vm, scope);
                return;
            }
            // Chain: when evaluation completes, resolve resultPromise with record
            evaluatePromise->performPromiseThenWithInternalMicrotask(vm, InternalMicrotask::ModuleLoadReturnRecord, resultPromise, record);
        } else
            resultPromise->fulfill(vm, identifierToJSValue(vm, record->moduleKey()));
    } else
        resultPromise->reject(vm, argument1);
}

static void runModuleLoadReturnRecord(JSGlobalObject*, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    // Resolves promise with the record after evaluation completes
    // argument0 = resultPromise
    // argument1 = resolution or error
    // argument2 = AbstractModuleRecord*
    auto* resultPromise = uncheckedDowncast<JSPromise>(argument0);
    auto status = static_cast<JSPromise::Status>(payload);
    if (status == JSPromise::Status::Fulfilled)
        resultPromise->fulfill(vm, argument2);
    else
        resultPromise->reject(vm, argument1);
}

static void runModuleLoadStoreError(JSGlobalObject* globalObject, VM&, InternalMicrotask, uint8_t payload, JSValue, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    // loadModule second overload: fire-and-forget error categorization
    // argument0 = unused
    // argument1 = resolution or error
    // argument2 = ModuleLoadingContext*
    auto status = static_cast<JSPromise::Status>(payload);
    if (status == JSPromise::Status::Rejected) {
        auto* context = uncheckedDowncast<ModuleLoadingContext>(argument2);
        JSValue errorValue = argument1;
        const Identifier& specifier = context->moduleRequest().m_specifier;
        auto type = context->moduleRequest().type();
        // https://html.spec.whatwg.org/multipage/webappapis.html#fetch-a-single-module-script step 13.1
        // Only set an error if the entry already exists.
        ModuleRegistryEntry* entry = globalObject->moduleLoader()->getRegisteredMayBeNull(specifier, type);
        if (!entry)
            return;
        if (auto* error = dynamicDowncast<ErrorInstance>(errorValue)) {
            auto failure = JSModuleLoader::getErrorInfo(globalObject, error);
            if (failure.isEvaluationError(specifier, type))
                entry->setEvaluationError(globalObject, error);
            else if (JSModuleLoader::isFetchError(globalObject, error))
                entry->setFetchError(globalObject, error);
            else
                entry->setInstantiationError(globalObject, error);
        } else
            entry->setEvaluationError(globalObject, errorValue);
    }
}

static void resolveDeferredImportNamespace(JSGlobalObject* globalObject, VM& vm, ThrowScope& scope, JSPromise* capabilityPromise, AbstractModuleRecord* module)
{
    // ContinueDynamicImport, fulfilledClosure with phase = defer
    // https://tc39.es/proposal-defer-import-eval/#sec-ContinueDynamicImport
    // Let namespace be GetModuleNamespace(module, phase).
    JSModuleNamespaceObject* moduleNamespace = module->getModuleNamespace(globalObject, AbstractModuleRecord::ModulePhase::Defer);
    if (scope.exception()) [[unlikely]] {
        capabilityPromise->rejectWithCaughtException(vm, scope);
        return;
    }
    // Perform ! Call(promiseCapability.[[Resolve]], undefined, « namespace »).
    // (See dynamicImportEvaluateSettled for why fulfill is used on this internal promise.)
    capabilityPromise->fulfill(vm, moduleNamespace);
}

static void dynamicImportLoadSettled(JSGlobalObject* globalObject, VM& vm, JSValue argument0, JSValue argument1, JSValue argument2, uint8_t payload, bool deferred)
{
    // https://tc39.es/ecma262/#sec-ContinueDynamicImport
    // https://tc39.es/proposal-defer-import-eval/#sec-ContinueDynamicImport (deferred)
    // Step-4 rejectedClosure or Step-6 linkAndEvaluateClosure
    //
    // continueDynamicImport: loadPromise settled
    // argument0 = capabilityPromise
    // argument1 = resolution or error
    // argument2 = AbstractModuleRecord*

    auto scope = DECLARE_THROW_SCOPE(vm);

    auto* capabilityPromise = uncheckedDowncast<JSPromise>(argument0);
    auto* module = uncheckedDowncast<AbstractModuleRecord>(argument2);
    auto status = static_cast<JSPromise::Status>(payload);
    if (status != JSPromise::Status::Fulfilled) {
        // Step-4 rejectedClosure
        // 4.a. Perform ! Call(promiseCapability.[[Reject]], undefined, « reason »).
        capabilityPromise->reject(vm, argument1);
        return;
    }

    // Step-6 linkAndEvaluateClosure
    // 6.a. Let link be Completion(module.Link()).
    module->link(globalObject, nullptr);

    // 6.b. If link is an abrupt completion, then
    if (Exception* exception = scope.exception()) [[unlikely]] {
        // 6.b.i. Perform ! Call(promiseCapability.[[Reject]], undefined, « link.[[Value]] »).
        JSModuleLoader::attachErrorInfo(globalObject, exception, module, module->moduleKey(), module->moduleType(), JSModuleLoader::ModuleFailure::Kind::Instantiation);
        capabilityPromise->rejectWithCaughtException(vm, scope);
        return;
    }

    if (!deferred) {
        // 6.c. Let evaluatePromise be module.Evaluate().
        JSPromise* evaluatePromise = module->evaluate(globalObject);
        if (scope.exception()) [[unlikely]] {
            capabilityPromise->rejectWithCaughtException(vm, scope);
            return;
        }

        // 6.d-f. Perform PerformPromiseThen(evaluatePromise, onFulfilled, onRejected).
        evaluatePromise->performPromiseThenWithInternalMicrotask(vm, InternalMicrotask::DynamicImportEvaluateSettled, capabilityPromise, module);
        return;
    }

    // Deferred phase: do not evaluate the deferred root. Eagerly evaluate only the
    // post-order list of unexecuted top-level-await modules in the graph; once they
    // all settle, hand back the deferred namespace.
    //
    // Let evaluationList be GatherAsynchronousTransitiveDependencies(module).
    OrderedHashSet<AbstractModuleRecord*> evaluationList;
    HashSet<AbstractModuleRecord*> seen;
    module->gatherAsynchronousTransitiveDependencies(evaluationList, seen);

    // If evaluationList is empty, perform fulfilledClosure() and return.
    if (evaluationList.isEmpty()) {
        resolveDeferredImportNamespace(globalObject, vm, scope, capabilityPromise, module);
        return;
    }

    // For each Module Record dep of evaluationList, append dep.Evaluate() to asyncDepsEvaluationPromises.
    MarkedArgumentBuffer asyncDepsEvaluationPromises;
    for (AbstractModuleRecord* dep : evaluationList) {
        JSPromise* depPromise = dep->evaluate(globalObject);
        if (scope.exception()) [[unlikely]] {
            capabilityPromise->rejectWithCaughtException(vm, scope);
            return;
        }
        ASSERT(depPromise);
        asyncDepsEvaluationPromises.append(depPromise);
    }
    if (asyncDepsEvaluationPromises.hasOverflowed()) [[unlikely]] {
        throwOutOfMemoryError(globalObject, scope);
        capabilityPromise->rejectWithCaughtException(vm, scope);
        return;
    }

    // Let evaluatePromise be ! SafePerformPromiseAll(asyncDepsEvaluationPromises);
    // PerformPromiseThen(evaluatePromise, onFulfilled, onRejected).
    // We inline the AND-join: each dep promise either rejects capabilityPromise (idempotent),
    // or decrements the join count; the last dep to fulfill resolves the deferred namespace.
    auto* joinContext = JSPromiseCombinatorsGlobalContext::create(vm, capabilityPromise, module, asyncDepsEvaluationPromises.size());
    for (unsigned i = 0; i < asyncDepsEvaluationPromises.size(); ++i) {
        auto* depPromise = uncheckedDowncast<JSPromise>(asyncDepsEvaluationPromises.at(i));
        depPromise->performPromiseThenWithInternalMicrotask(vm, InternalMicrotask::DynamicImportDeferDependencySettled, capabilityPromise, joinContext);
    }
}

static void runDynamicImportDeferDependencySettled(JSGlobalObject* globalObject, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    auto scope = DECLARE_THROW_SCOPE(vm);

    // SafePerformPromiseAll AND-join for the deferred-phase ContinueDynamicImport.
    // argument0 = capabilityPromise
    // argument1 = resolution or error
    // argument2 = JSPromiseCombinatorsGlobalContext* (m_promise = capabilityPromise, m_values = module, m_remainingElementsCount = count)
    auto* capabilityPromise = uncheckedDowncast<JSPromise>(argument0);
    auto* joinContext = uncheckedDowncast<JSPromiseCombinatorsGlobalContext>(argument2);
    auto status = static_cast<JSPromise::Status>(payload);
    if (status != JSPromise::Status::Fulfilled) {
        // First rejection wins; reject() on a settled promise is a no-op.
        capabilityPromise->reject(vm, argument1);
        return;
    }
    uint64_t count = joinContext->remainingElementsCount();
    ASSERT(count > 0);
    uint64_t remaining = count - 1;
    joinContext->setRemainingElementsCount(remaining);
    if (remaining)
        return;
    auto* module = uncheckedDowncast<AbstractModuleRecord>(joinContext->values());
    resolveDeferredImportNamespace(globalObject, vm, scope, capabilityPromise, module);
}

static void runDynamicImportEvaluateSettled(JSGlobalObject* globalObject, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    auto scope = DECLARE_THROW_SCOPE(vm);

    // https://tc39.es/ecma262/#sec-ContinueDynamicImport
    // Step-4 rejectedClosure or Step-6.c fulfilledClosure
    //
    // continueDynamicImport: evaluate settled
    // argument0 = capabilityPromise
    // argument1 = resolution or error
    // argument2 = AbstractModuleRecord*
    auto* capabilityPromise = uncheckedDowncast<JSPromise>(argument0);
    auto* module = uncheckedDowncast<AbstractModuleRecord>(argument2);
    auto status = static_cast<JSPromise::Status>(payload);
    if (status == JSPromise::Status::Fulfilled) {
        // 6.d.i. Let namespace be GetModuleNamespace(module).
        JSModuleNamespaceObject* moduleNamespace = module->getModuleNamespace(globalObject);
        if (scope.exception()) [[unlikely]] {
            capabilityPromise->rejectWithCaughtException(vm, scope);
            return;
        }

        // 6.d.ii. Perform ! Call(promiseCapability.[[Resolve]], undefined, « namespace »).
        // This step resolves the promiseCapability with the namespace. However,
        // capabilityPromise here is the internal statePromise from moduleLoadTopSettled,
        // not the user-visible import() promise. The actual spec-required resolve()
        // happens in importModuleNamespace. Use fulfill here to avoid unnecessary
        // thenable unwrapping on internal pipeline.
        //
        // FIXME: This is different from the spec while user-observable behavior is correctly
        // aligned (as "resolve" will happen in resultPromise side from dynamic import).
        // But ideally, this carried capabilityPromise should be the last user-observable
        // promise and we should do "resolve" here. This requires some clean up.
        capabilityPromise->fulfill(vm, moduleNamespace);
    } else
        capabilityPromise->reject(vm, argument1);
}

static void runImportModuleNamespace(JSGlobalObject* globalObject, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue, MicrotaskCallCache*)
{
    // requestImportModule: namespace getter
    // argument0 = resultPromise
    // argument1 = module namespace (from dynamic import pipeline) or error
    // argument2 = unused
    auto* resultPromise = uncheckedDowncast<JSPromise>(argument0);
    auto status = static_cast<JSPromise::Status>(payload);
    if (status == JSPromise::Status::Fulfilled) {
        // The value is a JSModuleNamespaceObject forwarded from the internal
        // pipeline (dynamicImportEvaluateSettled → combinedPromise → here).
        // resultPromise is the user-visible import() promise. Must use resolve() per spec:
        // ContinueDynamicImport https://tc39.es/ecma262/#sec-ContinueDynamicImport
        // Step 6.d.ii: Call(promiseCapability.[[Resolve]], undefined, « namespace »).
        // A module namespace that exports "then" is a thenable per spec.
        auto* moduleNamespace = downcast<JSModuleNamespaceObject>(argument1);
        resultPromise->resolve(globalObject, vm, moduleNamespace);
    } else
        resultPromise->reject(vm, argument1);
    return;
}

static NEVER_INLINE void promiseResolveWithoutHandlerJobSlow(JSGlobalObject* globalObject, VM& vm, JSValue capability, JSValue resolution, JSPromise::Status status)
{
    auto scope = DECLARE_THROW_SCOPE(vm);

    if (status == JSPromise::Status::Rejected) {
        JSValue reject = capability.get(globalObject, Identifiers::rejectAtom());
        RETURN_IF_EXCEPTION(scope, void());

        auto arguments = WTF::toArray<EncodedJSValue>({
            JSValue::encode(resolution),
        });
        scope.release();
        call(globalObject, reject, jsUndefined(), ArgList { arguments.data(), arguments.size() }, "reject is not a function"_s);
        return;
    }

    JSValue resolve = capability.get(globalObject, Identifiers::resolveAtom());
    RETURN_IF_EXCEPTION(scope, void());

    auto arguments = WTF::toArray<EncodedJSValue>({
        JSValue::encode(resolution),
    });
    scope.release();
    call(globalObject, resolve, jsUndefined(), ArgList { arguments.data(), arguments.size() }, "resolve is not a function"_s);
}

static void runPromiseResolveWithoutHandlerJob(JSGlobalObject* globalObject, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue, MicrotaskCallCache*)
{
    JSValue promiseOrCapability = argument0;
    JSValue resolution = argument1;
    auto status = static_cast<JSPromise::Status>(payload);
    globalObject->microtaskQueue().prefetchUpcomingJobs();

    if (auto* promise = dynamicDowncast<JSPromise>(promiseOrCapability)) [[likely]] {
        switch (status) {
        case JSPromise::Status::Pending:
            RELEASE_ASSERT_NOT_REACHED();
            break;
        case JSPromise::Status::Fulfilled:
            if (!resolution.isObject()) [[likely]] {
                promise->fulfillPromise(vm, resolution);
                break;
            }
            promise->resolvePromise(promise->realm(), vm, resolution);
            break;
        case JSPromise::Status::Rejected:
            promise->rejectPromise(vm, resolution);
            break;
        }
        return;
    }

    promiseResolveWithoutHandlerJobSlow(globalObject, vm, promiseOrCapability, resolution, status);
}

#if ENABLE(WEBASSEMBLY)
static void runWebAssemblyCompileStreaming(JSGlobalObject* globalObject, VM& vm, InternalMicrotask, uint8_t payload, JSValue, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    JSValue resolution = argument1;
    auto* context = uncheckedDowncast<JSWebAssemblyStreamingContext>(argument2.asCell());
    auto status = static_cast<JSPromise::Status>(payload);

    JSPromise* outerPromise = context->promise();
    if (status == JSPromise::Status::Rejected) {
        outerPromise->reject(vm, resolution);
        return;
    }
    ASSERT(globalObject->globalObjectMethodTable()->compileStreaming);
    globalObject->globalObjectMethodTable()->compileStreaming(globalObject, outerPromise, resolution, context->takeCompileOptions());
}

static void runWebAssemblyInstantiateStreaming(JSGlobalObject* globalObject, VM& vm, InternalMicrotask, uint8_t payload, JSValue, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    JSValue resolution = argument1;
    auto* context = uncheckedDowncast<JSWebAssemblyStreamingContext>(argument2.asCell());
    auto status = static_cast<JSPromise::Status>(payload);

    JSPromise* outerPromise = context->promise();
    if (status == JSPromise::Status::Rejected) {
        outerPromise->reject(vm, resolution);
        return;
    }

    // FIXME: <http://webkit.org/b/184888> if there's an importObject and it contains a Memory, then we can compile the module with the right memory type (fast or not) by looking at the memory's type.
    ASSERT(globalObject->globalObjectMethodTable()->instantiateStreaming);
    globalObject->globalObjectMethodTable()->instantiateStreaming(globalObject, outerPromise, resolution, context->importObject(), context->takeCompileOptions());
}
#endif

static void asyncFunctionArrangeAwaitResume(JSGlobalObject* globalObject, VM& vm, JSAsyncFunctionGenerator* generator, JSValue value)
{
    if (value.isCell() && value.asCell()->structureID() == globalObject->promiseStructure()->id() && globalObject->promiseSpeciesWatchpointSet().state() == IsWatched) [[likely]] {
        auto* promise = uncheckedDowncast<JSPromise>(value);
        if (promise->status() == JSPromise::Status::Fulfilled) [[likely]] {
            globalObject->queueMicrotask(vm, InternalMicrotask::AsyncFunctionResume, static_cast<uint8_t>(JSPromise::Status::Fulfilled), jsUndefined(), promise->settlementValue(), generator);
            return;
        }
        promise->performPromiseThenWithInternalMicrotask(vm, InternalMicrotask::AsyncFunctionResume, nullptr, generator);
        return;
    }
    // The body suspended at op_async_iterator_next's fast branch + op_yield, and the producer it
    // consumes has already enqueued this driver.
    if (value == vm.fastAsyncGeneratorSentinel())
        return;
    JSPromise::resolveWithInternalMicrotaskForAsyncAwait(globalObject, vm, value, InternalMicrotask::AsyncFunctionResume, generator);
}

// Settles the async function's promise, or arranges its next await, after its body returned |value| or threw |error|.
static void asyncFunctionSettleOrAwait(JSGlobalObject* generatorGlobalObject, VM& vm, JSAsyncFunctionGenerator* generator, JSValue value, JSValue error)
{
    if (error) {
        uncheckedDowncast<JSPromise>(generator->context())->reject(vm, error);
        return;
    }
    if (generator->state() == static_cast<int32_t>(JSGenerator::State::Executing)) {
        uncheckedDowncast<JSPromise>(generator->context())->resolve(generatorGlobalObject, vm, value);
        return;
    }
    asyncFunctionArrangeAwaitResume(generatorGlobalObject, vm, generator, value);
}

// Drives one step of a suspended async function's continuation.
static void asyncFunctionGeneratorBodyCall(JSGlobalObject* generatorGlobalObject, VM& vm, JSAsyncFunctionGenerator* generator, JSValue resolution, JSGenerator::ResumeMode resumeMode, MicrotaskCallCache* microtaskCallCache)
{
    auto scope = DECLARE_THROW_SCOPE(vm);

    int32_t state = generator->state();
    generator->setState(static_cast<int32_t>(JSGenerator::State::Executing));
    JSValue next = generator->next();
    JSValue thisValue = generator->thisValue();
    JSValue value;
    JSValue error;
    {
        auto catchScope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
        value = callMicrotask(generatorGlobalObject, next, thisValue, generator, "handler is not a function"_s, microtaskCallCache,
            generator, jsNumber(state), resolution, jsNumber(static_cast<int32_t>(resumeMode)));
        if (catchScope.exception()) {
            error = catchScope.exception()->value();
            if (!catchScope.clearExceptionExceptTermination()) [[unlikely]] {
                scope.release();
                return;
            }
        }
    }

    scope.release();
    asyncFunctionSettleOrAwait(generatorGlobalObject, vm, generator, value, error);
}

JSC_DEFINE_HOST_FUNCTION(asyncFunctionDrive, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    JSValue resolution = callFrame->uncheckedArgument(0);
    auto* generator = uncheckedDowncast<JSAsyncFunctionGenerator>(callFrame->uncheckedArgument(1));
    asyncFunctionArrangeAwaitResume(globalObject, vm, generator, resolution);
    return encodedJSUndefined();
}

static JSGenerator::ResumeMode resumeModeForStatus(JSPromise::Status status)
{
    RELEASE_ASSERT(status != JSPromise::Status::Pending);
    return status == JSPromise::Status::Rejected ? JSGenerator::ResumeMode::ThrowMode : JSGenerator::ResumeMode::NormalMode;
}

// Settles the async function's promise or arranges its next await, then returns whether it dequeued the next
// resumption into |resumption| as [generator, resolution, resumeMode], which happens only if the drain would run it next.
bool asyncFunctionResumeLoopContinue(VM& vm, JSAsyncFunctionGenerator* generator, JSValue value, bool threw, JSArray* resumption)
{
    auto scope = DECLARE_THROW_SCOPE(vm);
    asyncFunctionSettleOrAwait(generator->realm(), vm, generator, threw ? JSValue() : value, threw ? value : JSValue());
    RETURN_IF_EXCEPTION(scope, false);

    auto drain = vm.internalMicrotaskDrain;
    // @asyncFunctionResumeLoop creates this array from three values, so it is contiguous unless every array uses ArrayStorage.
    if (!drain.queue || vm.isMicrotaskTickCallbackRequested() || resumption->indexingMode() != ArrayWithContiguous)
        return false;
    JSValue resolution;
    JSValue nextGenerator;
    uint8_t payload;
    if (!drain.queue->tryDequeueAsyncFunctionResume(drain.globalObject, resolution, nextGenerator, payload))
        return false;

    vmEntryRecord(vm.topEntryFrame)->m_context = nextGenerator.asCell();
    auto slots = resumption->butterfly()->contiguous();
    slots.at(resumption, 0).setWithoutWriteBarrier(nextGenerator);
    slots.at(resumption, 1).setWithoutWriteBarrier(resolution);
    slots.at(resumption, 2).setWithoutWriteBarrier(jsNumber(static_cast<int32_t>(resumeModeForStatus(static_cast<JSPromise::Status>(payload)))));
    vm.writeBarrier(resumption);
    return true;
}

JSC_DEFINE_HOST_FUNCTION(asyncFunctionResumeNext, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto* generator = uncheckedDowncast<JSAsyncFunctionGenerator>(callFrame->uncheckedArgument(0));
    auto* resumption = uncheckedDowncast<JSArray>(callFrame->uncheckedArgument(2));
    return JSValue::encode(jsBoolean(asyncFunctionResumeLoopContinue(vm, generator, callFrame->uncheckedArgument(1), false, resumption)));
}

JSC_DEFINE_HOST_FUNCTION(asyncFunctionResumeNextAfterThrow, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto* generator = uncheckedDowncast<JSAsyncFunctionGenerator>(callFrame->uncheckedArgument(0));
    auto* resumption = uncheckedDowncast<JSArray>(callFrame->uncheckedArgument(2));
    return JSValue::encode(jsBoolean(asyncFunctionResumeLoopContinue(vm, generator, callFrame->uncheckedArgument(1), true, resumption)));
}

// A for-await driver (op_async_iterator_next's fast branch) resumed directly by the producer it is
// consuming. `context` is the driver.
static void runAsyncGeneratorDriverResume(JSGlobalObject*, VM& vm, InternalMicrotask, uint8_t payload, JSValue, JSValue argument1, JSValue argument2, MicrotaskCallCache* microtaskCallCache)
{
    JSValue context = argument2;
    JSValue resolution = argument1;
    auto status = static_cast<JSPromise::Status>(payload);

    JSGenerator::ResumeMode resumeMode = resumeModeForStatus(status);
    if (auto* asyncFunctionGenerator = dynamicDowncast<JSAsyncFunctionGenerator>(context)) {
        asyncFunctionGeneratorBodyCall(asyncFunctionGenerator->realm(), vm, asyncFunctionGenerator, resolution, resumeMode, microtaskCallCache);
        return;
    }

    if (auto* generator = dynamicDowncast<JSAsyncGenerator>(context)) {
        asyncGeneratorBodyCall(generator->realm(), generator, resolution, static_cast<int32_t>(resumeMode), microtaskCallCache);
        return;
    }

    // The only remaining for-await driver kind is a top-level-await module. Any other context type
    // reaching here means a new driver was wired up without a branch above.
    auto* module = dynamicDowncast<JSModuleRecord>(context);
    RELEASE_ASSERT(module);
    asyncModuleExecutionResume(module->realm(), vm, module, resolution, status);
}

// These must not be noreturn: a [[clang::musttail]] call to a noreturn function cannot be lowered.
IGNORE_WARNINGS_BEGIN("missing-noreturn")
static void runNone(JSGlobalObject*, VM&, InternalMicrotask, uint8_t, JSValue, JSValue, JSValue, MicrotaskCallCache*)
{
    RELEASE_ASSERT_NOT_REACHED();
}

static void runOpaque(JSGlobalObject*, VM&, InternalMicrotask, uint8_t, JSValue, JSValue, JSValue, MicrotaskCallCache*)
{
    RELEASE_ASSERT_NOT_REACHED();
}
IGNORE_WARNINGS_END

static NEVER_INLINE void promiseResolveThenableJobFastGeneric(JSGlobalObject* globalObject, VM& vm, JSPromise* promise, JSPromise* promiseToResolve)
{
    if (!promiseSpeciesWatchpointIsValid(vm, promise)) [[unlikely]]
        return promiseResolveThenableJobFastSlow(globalObject, promise, promiseToResolve);

    promise->performPromiseThenWithInternalMicrotask(vm, InternalMicrotask::PromiseResolveWithoutHandlerJob, promiseToResolve, jsUndefined());
}

static void runPromiseResolveThenableJobFast(JSGlobalObject* globalObject, VM& vm, InternalMicrotask, uint8_t, JSValue argument0, JSValue argument1, JSValue, MicrotaskCallCache*)
{
    auto* promise = uncheckedDowncast<JSPromise>(argument0);
    auto* promiseToResolve = uncheckedDowncast<JSPromise>(argument1);
    globalObject->microtaskQueue().prefetchUpcomingJobs();

    if (promise->structureID() == globalObject->promiseStructure()->id() && globalObject->promiseSpeciesWatchpointSet().state() == IsWatched && promise->status() == JSPromise::Status::Fulfilled) [[likely]] {
        globalObject->queueMicrotask(vm, InternalMicrotask::PromiseResolveWithoutHandlerJob, static_cast<uint8_t>(JSPromise::Status::Fulfilled), promiseToResolve, promise->settlementValue(), jsUndefined());
        return;
    }

    promiseResolveThenableJobFastGeneric(globalObject, vm, promise, promiseToResolve);
}

static void runPromiseResolveThenableJobWithInternalMicrotaskFast(JSGlobalObject* globalObject, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue, MicrotaskCallCache*)
{
    auto* promise = uncheckedDowncast<JSPromise>(argument0);
    JSValue context = argument1;
    auto task = static_cast<InternalMicrotask>(payload);

    if (!promiseSpeciesWatchpointIsValid(vm, promise)) [[unlikely]]
        return promiseResolveThenableJobWithInternalMicrotaskFastSlow(globalObject, promise, task, context);

    promise->performPromiseThenWithInternalMicrotask(vm, task, nullptr, context);
}

static void runPromiseResolveThenableJob(JSGlobalObject* globalObject, VM& vm, InternalMicrotask, uint8_t, JSValue argument0, JSValue argument1, JSValue argument2, MicrotaskCallCache* microtaskCallCache)
{
    JSValue promise = argument0;
    JSValue then = argument1;
    JSPromise* promiseToResolve = uncheckedDowncast<JSPromise>(argument2);
    auto [resolve, reject] = promiseToResolve->createResolvingFunctions(vm, globalObject);
    promiseResolveThenableJob(globalObject, promise, then, resolve, reject, microtaskCallCache);
}

static void runPromiseResolveThenableJobWithInternalMicrotask(JSGlobalObject* globalObject, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue argument2, MicrotaskCallCache* microtaskCallCache)
{
    auto task = static_cast<InternalMicrotask>(payload);
    JSValue promise = argument0;
    JSValue then = argument1;
    JSValue context = argument2;
    auto [resolve, reject] = JSPromise::createResolvingFunctionsWithInternalMicrotask(vm, globalObject, task, context);
    promiseResolveThenableJob(globalObject, promise, then, resolve, reject, microtaskCallCache);
}

static void runPromiseFulfillWithoutHandlerJob(JSGlobalObject*, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue, MicrotaskCallCache*)
{
    auto* promise = uncheckedDowncast<JSPromise>(argument0);
    JSValue resolution = argument1;
    switch (static_cast<JSPromise::Status>(payload)) {
    case JSPromise::Status::Pending:
        RELEASE_ASSERT_NOT_REACHED();
        break;
    case JSPromise::Status::Fulfilled:
        promise->fulfillPromise(vm, resolution);
        break;
    case JSPromise::Status::Rejected:
        promise->rejectPromise(vm, resolution);
        break;
    }
}

static void runPromiseReactionJob(JSGlobalObject* globalObject, VM& vm, InternalMicrotask, uint8_t, JSValue argument0, JSValue argument1, JSValue argument2, MicrotaskCallCache* microtaskCallCache)
{
    auto scope = DECLARE_THROW_SCOPE(vm);
    JSValue promiseOrCapability = argument0;
    JSValue handler = argument1;
    globalObject->microtaskQueue().prefetchUpcomingJobs();

    JSCell* exceptionContext = dynamicDowncast<JSPromise>(promiseOrCapability);
    if (!exceptionContext)
        exceptionContext = dynamicCastToCell(handler);

    JSValue result;
    JSValue error;
    {
        auto catchScope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
        result = callMicrotask(globalObject, handler, jsUndefined(), exceptionContext, "handler is not a function"_s, microtaskCallCache, argument2);
        if (catchScope.exception()) {
            if (promiseOrCapability.isUndefinedOrNull()) {
                scope.release();
                return;
            }
            error = catchScope.exception()->value();
            if (!catchScope.clearExceptionExceptTermination()) [[unlikely]] {
                scope.release();
                return;
            }
        }

        if (promiseOrCapability.isUndefinedOrNull()) {
            scope.release();
            return;
        }

        ASSERT(result || error);
    }

    if (error) {
        if (auto* promise = dynamicDowncast<JSPromise>(promiseOrCapability))
            RELEASE_AND_RETURN(scope, promise->rejectPromise(vm, error));

        JSValue reject = promiseOrCapability.get(globalObject, Identifiers::rejectAtom());
        RETURN_IF_EXCEPTION(scope, void());

        auto arguments = WTF::toArray<EncodedJSValue>({
            JSValue::encode(error),
        });
        scope.release();
        call(globalObject, reject, jsUndefined(), ArgList { arguments.data(), arguments.size() }, "reject is not a function"_s);
        return;
    }

    if (auto* promise = dynamicDowncast<JSPromise>(promiseOrCapability)) {
        scope.release();
        if (result.isCell() && result.asCell()->structureID() == globalObject->promiseStructure()->id() && result != promise && globalObject->promiseThenWatchpointSet().isStillValid()) [[likely]] {
            globalObject->queueMicrotask(vm, InternalMicrotask::PromiseResolveThenableJobFast, 0, result, promise, jsUndefined());
            return;
        }
        if (!result.isObject()) {
            promise->fulfillPromise(vm, result);
            return;
        }
        promise->resolvePromise(promise->realm(), vm, result);
        return;
    }

    JSValue resolve = promiseOrCapability.get(globalObject, Identifiers::resolveAtom());
    RETURN_IF_EXCEPTION(scope, void());

    auto arguments = WTF::toArray<EncodedJSValue>({
        JSValue::encode(result),
    });
    scope.release();
    call(globalObject, resolve, jsUndefined(), ArgList { arguments.data(), arguments.size() }, "resolve is not a function"_s);
}

static void runInvokeFunctionJob(JSGlobalObject* globalObject, VM&, InternalMicrotask, uint8_t, JSValue argument0, JSValue, JSValue, MicrotaskCallCache* microtaskCallCache)
{
    JSValue handler = argument0;
    callMicrotask(globalObject, handler, jsUndefined(), nullptr, "handler is not a function"_s, microtaskCallCache);
}

static void runAsyncFunctionResume(JSGlobalObject*, VM& vm, InternalMicrotask, uint8_t payload, JSValue, JSValue argument1, JSValue argument2, MicrotaskCallCache* microtaskCallCache)
{
    JSValue resolution = argument1;
    auto* generator = uncheckedDowncast<JSAsyncFunctionGenerator>(argument2);
    JSGlobalObject* generatorGlobalObject = generator->realm();
    JSGenerator::ResumeMode resumeMode = resumeModeForStatus(static_cast<JSPromise::Status>(payload));
    // Running further resumptions from JS pays off once another one is queued right behind this one.
    auto drain = vm.internalMicrotaskDrain;
    if (drain.queue && drain.entryFrame == vm.topEntryFrame && drain.queue->frontIsAsyncFunctionResume(drain.globalObject) && !generatorGlobalObject->debugger()) {
        JSValue loop = generatorGlobalObject->linkTimeConstant(LinkTimeConstant::asyncFunctionResumeLoop);
        callMicrotask(generatorGlobalObject, loop, jsUndefined(), generator, "handler is not a function"_s, microtaskCallCache,
            generator, resolution, jsNumber(static_cast<int32_t>(resumeMode)));
        return;
    }
    asyncFunctionGeneratorBodyCall(generatorGlobalObject, vm, generator, resolution, resumeMode, microtaskCallCache);
}

static void runAsyncFromSyncIteratorContinue(JSGlobalObject*, VM& vm, InternalMicrotask, uint8_t payload, JSValue, JSValue argument1, JSValue argument2, MicrotaskCallCache* microtaskCallCache)
{
    auto* iterator = uncheckedDowncast<JSAsyncFromSyncIterator>(argument2);
    asyncFromSyncIteratorContinueOrDone(iterator->realm(), vm, iterator, argument1, static_cast<JSPromise::Status>(payload), /* done */ false, microtaskCallCache);
}

static void runAsyncFromSyncIteratorDone(JSGlobalObject*, VM& vm, InternalMicrotask, uint8_t payload, JSValue, JSValue argument1, JSValue argument2, MicrotaskCallCache* microtaskCallCache)
{
    auto* iterator = uncheckedDowncast<JSAsyncFromSyncIterator>(argument2);
    asyncFromSyncIteratorContinueOrDone(iterator->realm(), vm, iterator, argument1, static_cast<JSPromise::Status>(payload), /* done */ true, microtaskCallCache);
}

static void runPromiseFinallyAwaitJob(JSGlobalObject*, VM& vm, InternalMicrotask, uint8_t payload, JSValue, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    // Phase 2: onFinally's result settled
    // argument0 = unused (we get resultPromise from context)
    // argument1 = settled value from onFinally's result
    // argument2 = context (JSSlimPromiseReaction: promise=resultPromise, handlerOrContext=originalValue, perCellBit=wasFulfilled)
    // payload = status of onFinally's result
    auto* context = uncheckedDowncast<JSSlimPromiseReaction>(argument2);
    auto* resultPromise = uncheckedDowncast<JSPromise>(context->promise());
    promiseFinallyAwaitJob(resultPromise->realm(), vm,
        argument1,
        context,
        static_cast<JSPromise::Status>(payload));
}

static void runAsyncModuleExecutionResume(JSGlobalObject*, VM& vm, InternalMicrotask, uint8_t payload, JSValue, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    auto* module = uncheckedDowncast<JSModuleRecord>(argument2);
    asyncModuleExecutionResume(module->realm(), vm, module, argument1, static_cast<JSPromise::Status>(payload));
}

static void runModuleLoadReturnModuleKey(JSGlobalObject*, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue, MicrotaskCallCache*)
{
    // loadAndEvaluateModule: extract module key from AbstractModuleRecord
    // argument0 = resultPromise
    // argument1 = resolution (AbstractModuleRecord*) or error
    auto* resultPromise = uncheckedDowncast<JSPromise>(argument0);
    auto status = static_cast<JSPromise::Status>(payload);
    if (status == JSPromise::Status::Fulfilled) {
        auto* module = downcast<AbstractModuleRecord>(argument1);
        resultPromise->fulfillPromise(vm, identifierToJSValue(vm, module->moduleKey()));
    } else
        resultPromise->rejectPromise(vm, argument1);
}

static void runDynamicImportLoadSettled(JSGlobalObject* globalObject, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    dynamicImportLoadSettled(globalObject, vm, argument0, argument1, argument2, payload, /* deferred */ false);
}

static void runDynamicImportDeferLoadSettled(JSGlobalObject* globalObject, VM& vm, InternalMicrotask, uint8_t payload, JSValue argument0, JSValue argument1, JSValue argument2, MicrotaskCallCache*)
{
    dynamicImportLoadSettled(globalObject, vm, argument0, argument1, argument2, payload, /* deferred */ true);
}

void runInternalMicrotask(JSGlobalObject* globalObject, VM& vm, InternalMicrotask task, uint8_t payload, JSValue argument0, JSValue argument1, JSValue argument2, MicrotaskCallCache* microtaskCallCache)
{
    switch (task) {
#define JSC_DISPATCH_INTERNAL_MICROTASK_JOB(name) \
    case InternalMicrotask::name: \
        MUST_TAIL_CALL return run##name(globalObject, vm, task, payload, argument0, argument1, argument2, microtaskCallCache);
        JSC_FOR_EACH_INTERNAL_MICROTASK(JSC_DISPATCH_INTERNAL_MICROTASK_JOB)
#undef JSC_DISPATCH_INTERNAL_MICROTASK_JOB
    }
}

} // namespace JSC

WTF_ALLOW_UNSAFE_BUFFER_USAGE_END
