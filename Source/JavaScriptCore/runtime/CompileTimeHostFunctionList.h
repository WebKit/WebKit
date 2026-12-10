/*
 * Copyright (C) 2026 Igalia S.L. All rights reserved.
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

#pragma once

// Every host function declared with JSC_DECLARE_COMPILE_TIME_HOST_FUNCTION, with everything its NativeExecutable is made
// from: macro(function, name, length, intrinsic, implementation visibility). Each VM caches the NativeExecutable for
// one of these in the slot for its CompileTimeHostFunctionID. The constructor comes from its declaration, and there is
// no DOMJIT::Signature. One installed as a property is named after it: see JSObject::putDirectNativeFunctionWithoutTransition.
#define JSC_FOR_EACH_COMPILE_TIME_HOST_FUNCTION(macro) \
    macro(arrayBufferFuncIsView, "isView", 1, ArrayBufferIsViewIntrinsic, Public) \
    macro(arrayBufferProtoFuncResize, "resize", 1, NoIntrinsic, Public) \
    macro(arrayBufferProtoFuncSlice, "slice", 2, NoIntrinsic, Public) \
    macro(arrayBufferProtoFuncTransfer, "transfer", 0, NoIntrinsic, Public) \
    macro(arrayBufferProtoFuncTransferToFixedLength, "transferToFixedLength", 0, NoIntrinsic, Public) \
    macro(arrayBufferProtoGetterFuncByteLength, "get byteLength", 0, NoIntrinsic, Public) \
    macro(arrayBufferProtoGetterFuncDetached, "get detached", 0, NoIntrinsic, Public) \
    macro(arrayBufferProtoGetterFuncMaxByteLength, "get maxByteLength", 0, NoIntrinsic, Public) \
    macro(arrayBufferProtoGetterFuncResizable, "get resizable", 0, NoIntrinsic, Public) \
    macro(arrayConstructorPrivateFromFastWithoutMapFn, "arrayFromFastWithoutMapFn", 2, NoIntrinsic, Private) \
    macro(arrayProtoFuncToString, "toString", 0, NoIntrinsic, Public) \
    macro(arrayProtoFuncValues, "values", 0, ArrayValuesIntrinsic, Public) \
    macro(assertCall, "", 1, NoIntrinsic, Public) \
    macro(asyncDisposableStackProtoDisposedGetter, "get disposed", 0, NoIntrinsic, Public) \
    macro(asyncFromSyncIteratorCreatePrivate, "asyncFromSyncIteratorCreate", 1, NoIntrinsic, Private) \
    macro(asyncFromSyncIteratorPrototypeFuncNext, "next", 1, NoIntrinsic, Public) \
    macro(asyncFunctionDrive, "asyncFunctionDrive", 2, NoIntrinsic, Private) \
    macro(asyncGeneratorPrototypeNext, "next", 1, NoIntrinsic, Public) \
    macro(asyncIteratorProtoFuncAsyncIterator, "[Symbol.asyncIterator]", 0, AsyncIteratorIntrinsic, Public) \
    macro(atomicsFuncWaitAsync, "waitAsync", 4, AtomicsWaitAsyncIntrinsic, Public) \
    macro(bigIntConstructorAbs, "abs", 1, NoIntrinsic, Public) \
    macro(bigIntConstructorCbrt, "cbrt", 1, NoIntrinsic, Public) \
    macro(bigIntConstructorMax, "max", 2, NoIntrinsic, Public) \
    macro(bigIntConstructorMin, "min", 2, NoIntrinsic, Public) \
    macro(bigIntConstructorPow, "pow", 2, NoIntrinsic, Public) \
    macro(bigIntConstructorSign, "sign", 1, NoIntrinsic, Public) \
    macro(bigIntConstructorSqrt, "sqrt", 1, NoIntrinsic, Public) \
    macro(builtinStringIncludesInternal, "stringIncludesInternal", 1, NoIntrinsic, Private) \
    macro(builtinStringIndexOfInternal, "stringIndexOfInternal", 1, NoIntrinsic, Private) \
    macro(callBooleanConstructor, "Boolean", 1, BooleanConstructorIntrinsic, Public) \
    macro(callNumberConstructor, "Number", 1, NumberConstructorIntrinsic, Public) \
    macro(callStringConstructor, "String", 1, StringConstructorIntrinsic, Public) \
    macro(callWebAssemblyFunction, "", 0, WasmFunctionIntrinsic, Public) \
    macro(createPrivateSymbol, "createPrivateSymbol", 1, NoIntrinsic, Private) \
    macro(dateProtoFuncToPrimitiveSymbol, "[Symbol.toPrimitive]", 1, NoIntrinsic, Public) \
    macro(dateProtoFuncToTemporalInstant, "toTemporalInstant", 0, NoIntrinsic, Public) \
    macro(disableSamplingProfiler, "disableSamplingProfiler", 1, NoIntrinsic, Public) \
    macro(disposableStackProtoDisposedGetter, "get disposed", 0, NoIntrinsic, Public) \
    macro(dumpAndClearSamplingProfilerSamples, "dumpAndClearSamplingProfilerSamples", 1, NoIntrinsic, Public) \
    macro(enableSamplingProfiler, "enableSamplingProfiler", 1, NoIntrinsic, Public) \
    macro(esSpecIsRegExp, "esSpecIsRegExp", 1, NoIntrinsic, Private) \
    macro(esSpecRegExpCreate, "esSpecRegExpCreate", 2, NoIntrinsic, Private) \
    macro(fulfillPromise, "fulfillPromise", 2, NoIntrinsic, Private) \
    macro(fulfillPromiseWithFirstResolvingFunctionCallCheck, "fulfillPromiseWithFirstResolvingFunctionCallCheck", 2, FulfillPromiseWithFirstResolvingFunctionCallCheckIntrinsic, Private) \
    macro(functionProtoFuncSymbolHasInstance, "[Symbol.hasInstance]", 1, NoIntrinsic, Public) \
    macro(globalFuncBuiltinDescribe, "BuiltinDescribe", 1, NoIntrinsic, Private) \
    macro(globalFuncBuiltinLog, "BuiltinLog", 1, NoIntrinsic, Private) \
    macro(globalFuncCloneObject, "cloneObject", 0, NoIntrinsic, Private) \
    macro(globalFuncCopyDataProperties, "copyDataProperties", 2, NoIntrinsic, Private) \
    macro(globalFuncDisableSuperSampler, "disableSuperSampler", 1, NoIntrinsic, Public) \
    macro(globalFuncEnableSuperSampler, "enableSuperSampler", 1, NoIntrinsic, Public) \
    macro(globalFuncEval, "eval", 1, NoIntrinsic, Public) \
    macro(globalFuncHandleNegativeProxyHasTrapResult, "handleNegativeProxyHasTrapResult", 2, NoIntrinsic, Private) \
    macro(globalFuncHandlePositiveProxySetTrapResult, "handlePositiveProxySetTrapResult", 3, NoIntrinsic, Private) \
    macro(globalFuncHandleProxyGetTrapResult, "handleProxyGetTrapResult", 3, NoIntrinsic, Private) \
    macro(globalFuncImportModule, "importModule", 0, NoIntrinsic, Private) \
    macro(globalFuncMakeTypeError, "makeTypeError", 0, NoIntrinsic, Private) \
    macro(globalFuncParseFloat, "parseFloat", 1, NoIntrinsic, Public) \
    macro(globalFuncParseInt, "parseInt", 2, ParseIntIntrinsic, Public) \
    macro(globalFuncProtoGetter, "get __proto__", 0, UnderscoreProtoIntrinsic, Public) \
    macro(globalFuncProtoSetter, "set __proto__", 0, NoIntrinsic, Public) \
    macro(globalFuncSetPrototypeDirect, "setPrototypeDirect", 2, NoIntrinsic, Private) \
    macro(globalFuncSetPrototypeDirectOrThrow, "setPrototypeDirectOrThrow", 2, NoIntrinsic, Private) \
    macro(globalFuncSpeciesGetter, "get [Symbol.species]", 0, SpeciesGetterIntrinsic, Public) \
    macro(globalFuncThrowTypeError, "", 0, NoIntrinsic, Public) \
    macro(globalFuncThrowTypeErrorArgumentsCalleeAndCaller, "", 0, NoIntrinsic, Public) \
    macro(globalFuncToIntegerOrInfinity, "toIntegerOrInfinity", 1, ToIntegerOrInfinityIntrinsic, Private) \
    macro(globalFuncToLength, "toLength", 1, ToLengthIntrinsic, Private) \
    macro(globalPrivateFuncIsFinite, "isFinite", 1, GlobalIsFiniteIntrinsic, Private) \
    macro(intlCollatorFuncCompare, "compare", 2, NoIntrinsic, Public) \
    macro(intlDateTimeFormatFuncFormatDateTime, "format", 1, NoIntrinsic, Public) \
    macro(intlNumberFormatFuncFormat, "format", 1, NoIntrinsic, Public) \
    macro(intlSegmentsPrototypeFuncIterator, "[Symbol.iterator]", 0, NoIntrinsic, Public) \
    macro(isPromiseStatePending, "isPromiseStatePending", 1, NoIntrinsic, Private) \
    macro(iteratorHelperPrivateFuncCreate, "iteratorHelperCreate", 2, IteratorHelperCreateIntrinsic, Private) \
    macro(iteratorProtoFuncForEach, "forEach", 1, NoIntrinsic, Private) \
    macro(iteratorProtoFuncIncludes, "includes", 1, NoIntrinsic, Public) \
    macro(iteratorProtoFuncIterator, "[Symbol.iterator]", 0, IteratorIntrinsic, Public) \
    macro(iteratorProtoFuncJoin, "join", 1, NoIntrinsic, Public) \
    macro(iteratorProtoFuncToArray, "toArray", 0, NoIntrinsic, Private) \
    macro(jsInjectedScriptHostPrototypeAttributeEvaluate, "get evaluate", 0, NoIntrinsic, Public) \
    macro(jsInjectedScriptHostPrototypeAttributeSavedResultAlias, "get savedResultAlias", 0, NoIntrinsic, Public) \
    macro(jsInjectedScriptHostPrototypeFunctionEvaluateWithScopeExtension, "evaluateWithScopeExtension", 1, NoIntrinsic, Private) \
    macro(jsInjectedScriptHostPrototypeFunctionFunctionDetails, "functionDetails", 1, NoIntrinsic, Private) \
    macro(jsInjectedScriptHostPrototypeFunctionGetInternalProperties, "getInternalProperties", 1, NoIntrinsic, Private) \
    macro(jsInjectedScriptHostPrototypeFunctionGetOwnPrivatePropertyMethods, "getOwnPrivatePropertyMethods", 2, NoIntrinsic, Private) \
    macro(jsInjectedScriptHostPrototypeFunctionGetOwnPrivatePropertySymbols, "getOwnPrivatePropertySymbols", 1, NoIntrinsic, Private) \
    macro(jsInjectedScriptHostPrototypeFunctionInternalConstructorName, "internalConstructorName", 1, NoIntrinsic, Private) \
    macro(jsInjectedScriptHostPrototypeFunctionIsHTMLAllCollection, "isHTMLAllCollection", 1, NoIntrinsic, Private) \
    macro(jsInjectedScriptHostPrototypeFunctionIsNativeFunction, "isNativeFunction", 1, NoIntrinsic, Private) \
    macro(jsInjectedScriptHostPrototypeFunctionIsPromiseRejectedWithNativeGetterTypeError, "isPromiseRejectedWithNativeGetterTypeError", 1, NoIntrinsic, Private) \
    macro(jsInjectedScriptHostPrototypeFunctionIteratorEntries, "iteratorEntries", 1, NoIntrinsic, Private) \
    macro(jsInjectedScriptHostPrototypeFunctionProxyTargetValue, "proxyTargetValue", 1, NoIntrinsic, Private) \
    macro(jsInjectedScriptHostPrototypeFunctionQueryHolders, "queryHolders", 1, NoIntrinsic, Public) \
    macro(jsInjectedScriptHostPrototypeFunctionQueryInstances, "queryInstances", 1, NoIntrinsic, Public) \
    macro(jsInjectedScriptHostPrototypeFunctionSubtype, "subtype", 1, NoIntrinsic, Private) \
    macro(jsInjectedScriptHostPrototypeFunctionWeakMapEntries, "weakMapEntries", 1, NoIntrinsic, Private) \
    macro(jsInjectedScriptHostPrototypeFunctionWeakMapSize, "weakMapSize", 1, NoIntrinsic, Private) \
    macro(jsInjectedScriptHostPrototypeFunctionWeakRefTargetValue, "weakRefTargetValue", 1, NoIntrinsic, Private) \
    macro(jsInjectedScriptHostPrototypeFunctionWeakSetEntries, "weakSetEntries", 1, NoIntrinsic, Private) \
    macro(jsInjectedScriptHostPrototypeFunctionWeakSetSize, "weakSetSize", 1, NoIntrinsic, Private) \
    macro(jsJavaScriptCallFrameAttributeCaller, "get caller", 0, NoIntrinsic, Public) \
    macro(jsJavaScriptCallFrameAttributeColumn, "get column", 0, NoIntrinsic, Public) \
    macro(jsJavaScriptCallFrameAttributeFunctionName, "get functionName", 0, NoIntrinsic, Public) \
    macro(jsJavaScriptCallFrameAttributeLine, "get line", 0, NoIntrinsic, Public) \
    macro(jsJavaScriptCallFrameAttributeScopeChain, "get scopeChain", 0, NoIntrinsic, Public) \
    macro(jsJavaScriptCallFrameAttributeSourceID, "get sourceID", 0, NoIntrinsic, Public) \
    macro(jsJavaScriptCallFrameAttributeThisObject, "get thisObject", 0, NoIntrinsic, Public) \
    macro(jsJavaScriptCallFrameAttributeType, "get type", 0, NoIntrinsic, Public) \
    macro(jsJavaScriptCallFrameIsTailDeleted, "get isTailDeleted", 0, NoIntrinsic, Public) \
    macro(jsJavaScriptCallFramePrototypeFunctionEvaluateWithScopeExtension, "evaluateWithScopeExtension", 1, NoIntrinsic, Private) \
    macro(jsJavaScriptCallFramePrototypeFunctionScopeDescriptions, "scopeDescriptions", 0, NoIntrinsic, Private) \
    macro(jsonParse, "parse", 1, NoIntrinsic, Private) \
    macro(jsonProtoFuncIsRawJSON, "isRawJSON", 1, NoIntrinsic, Public) \
    macro(jsonProtoFuncRawJSON, "rawJSON", 1, NoIntrinsic, Public) \
    macro(jsonStringify, "stringify", 2, NoIntrinsic, Private) \
    macro(mapPrivateFuncMapIterationEntry, "mapIterationEntry", 0, JSMapIterationEntryIntrinsic, Private) \
    macro(mapPrivateFuncMapIterationEntryKey, "mapIterationEntryKey", 0, JSMapIterationEntryKeyIntrinsic, Private) \
    macro(mapPrivateFuncMapIterationEntryValue, "mapIterationEntryValue", 0, JSMapIterationEntryValueIntrinsic, Private) \
    macro(mapPrivateFuncMapIterationNext, "mapIterationNext", 0, JSMapIterationNextIntrinsic, Private) \
    macro(mapPrivateFuncMapStorage, "mapStorage", 0, JSMapStorageIntrinsic, Private) \
    macro(mapProtoFuncEntries, "entries", 0, JSMapEntriesIntrinsic, Public) \
    macro(markPromiseAsHandledHostFunction, "markPromiseAsHandled", 1, NoIntrinsic, Private) \
    macro(mathPrivateFuncMin, "min", 0, MinIntrinsic, Private) \
    macro(newHandledRejectedPromise, "newHandledRejectedPromise", 1, NoIntrinsic, Private) \
    macro(newRejectedPromise, "newRejectedPromise", 1, NewRejectedPromiseIntrinsic, Private) \
    macro(newResolvedPromise, "newResolvedPromise", 1, NewResolvedPromiseIntrinsic, Private) \
    macro(numberProtoFuncToString, "toString", 1, NumberPrototypeToStringIntrinsic, Public) \
    macro(objectPrivateFuncInstanceOf, "instanceOf", 0, NoIntrinsic, Private) \
    macro(objectPrivateFuncIs, "is", 2, ObjectIsIntrinsic, Private) \
    macro(objectProtoFuncToString, "toString", 0, ObjectToStringIntrinsic, Public) \
    macro(performPromiseThen, "performPromiseThen", 4, NoIntrinsic, Private) \
    macro(promiseConstructorFuncIsPromise, "isPromise", 1, NoIntrinsic, Public) \
    macro(promiseFinallyCatchFinallyFunc, "", 1, NoIntrinsic, Public) \
    macro(promiseFinallyThenFinallyFunc, "", 1, NoIntrinsic, Public) \
    macro(promiseFinallyThrowerFunc, "", 0, NoIntrinsic, Public) \
    macro(promiseFinallyValueThunkFunc, "", 0, NoIntrinsic, Public) \
    macro(promiseProtoFuncThen, "then", 2, PromisePrototypeThenIntrinsic, Public) \
    macro(promiseReject, "promiseReject", 2, PromiseRejectIntrinsic, Private) \
    macro(promiseResolve, "promiseResolve", 2, PromiseResolveIntrinsic, Private) \
    macro(promiseReturnUndefinedOnFulfilled, "promiseReturnUndefinedOnFulfilled", 1, NoIntrinsic, Private) \
    macro(reflectObjectConstruct, "construct", 2, NoIntrinsic, Public) \
    macro(reflectPrivateFuncOwnKeys, "ownKeys", 1, ReflectOwnKeysIntrinsic, Private) \
    macro(regExpProtoFuncMatch, "[Symbol.match]", 1, RegExpMatchIntrinsic, Public) \
    macro(regExpProtoFuncMatchAll, "[Symbol.matchAll]", 1, NoIntrinsic, Public) \
    macro(regExpProtoFuncReplace, "[Symbol.replace]", 2, NoIntrinsic, Public) \
    macro(regExpProtoFuncSearch, "[Symbol.search]", 1, RegExpSearchIntrinsic, Public) \
    macro(regExpProtoFuncSplit, "[Symbol.split]", 2, RegExpSplitIntrinsic, Public) \
    macro(regExpStringIteratorPrivateFuncCreate, "regExpStringIteratorCreate", 4, RegExpStringIteratorCreateIntrinsic, Private) \
    macro(rejectPromise, "rejectPromise", 2, NoIntrinsic, Private) \
    macro(rejectPromiseWithFirstResolvingFunctionCallCheck, "rejectPromiseWithFirstResolvingFunctionCallCheck", 2, RejectPromiseWithFirstResolvingFunctionCallCheckIntrinsic, Private) \
    macro(resolvePromise, "resolvePromise", 2, NoIntrinsic, Private) \
    macro(resolvePromiseWithFirstResolvingFunctionCallCheck, "resolvePromiseWithFirstResolvingFunctionCallCheck", 2, ResolvePromiseWithFirstResolvingFunctionCallCheckIntrinsic, Private) \
    macro(resolveWithInternalMicrotaskForAsyncAwait, "resolveWithInternalMicrotaskForAsyncAwait", 3, NoIntrinsic, Private) \
    macro(setPrivateFuncSetIterationEntry, "setIterationEntry", 0, JSSetIterationEntryIntrinsic, Private) \
    macro(setPrivateFuncSetIterationEntryKey, "setIterationEntryKey", 0, JSSetIterationEntryKeyIntrinsic, Private) \
    macro(setPrivateFuncSetIterationNext, "setIterationNext", 0, JSSetIterationNextIntrinsic, Private) \
    macro(setPrivateFuncSetStorage, "setStorage", 0, JSSetStorageIntrinsic, Private) \
    macro(setProtoFuncValues, "values", 0, JSSetValuesIntrinsic, Public) \
    macro(sharedArrayBufferProtoFuncGrow, "grow", 1, NoIntrinsic, Public) \
    macro(sharedArrayBufferProtoFuncSlice, "slice", 2, NoIntrinsic, Public) \
    macro(sharedArrayBufferProtoGetterFuncByteLength, "get byteLength", 0, NoIntrinsic, Public) \
    macro(sharedArrayBufferProtoGetterFuncGrowable, "get growable", 0, NoIntrinsic, Public) \
    macro(sharedArrayBufferProtoGetterFuncMaxByteLength, "get maxByteLength", 0, NoIntrinsic, Public) \
    macro(signpostStart, "signpostStart", 1, NoIntrinsic, Public) \
    macro(signpostStop, "signpostStop", 1, NoIntrinsic, Public) \
    macro(stringProtoFuncIterator, "[Symbol.iterator]", 0, JSStringIteratorIntrinsic, Public) \
    macro(stringProtoFuncRepeatCharacter, "repeatCharacter", 2, NoIntrinsic, Private) \
    macro(stringProtoFuncSubstring, "substring", 2, StringPrototypeSubstringIntrinsic, Public) \
    macro(symbolProtoFuncToPrimitive, "[Symbol.toPrimitive]", 1, NoIntrinsic, Public) \
    macro(tracePointStart, "tracePointStart", 4, NoIntrinsic, Public) \
    macro(tracePointStop, "tracePointStop", 4, NoIntrinsic, Public) \
    macro(typedArrayViewPrivateFuncIsDetached, "typedArrayViewIsDetached", 1, NoIntrinsic, Private) \
    macro(typedArrayViewPrivateFuncIsOutOfBounds, "typedArrayViewIsOutOfBounds", 1, NoIntrinsic, Private) \
    macro(typedArrayViewPrivateFuncIsResizableOrGrowableSharedTypedArrayView, "typedArrayViewPrivateFuncIsResizableOrGrowableSharedTypedArrayView", 1, NoIntrinsic, Private) \
    macro(typedArrayViewPrivateFuncIsSharedTypedArrayView, "typedArrayViewIsSharedTypedArrayView", 1, NoIntrinsic, Private) \
    macro(typedArrayViewPrivateFuncIsTypedArrayView, "typedArrayViewIsTypedArrayView", 1, IsTypedArrayViewIntrinsic, Private) \
    macro(typedArrayViewPrivateFuncLength, "typedArrayViewLength", 0, NoIntrinsic, Private) \
    macro(typedArrayViewPrivateFuncTypedArrayFromFast, "typedArrayViewTypedArrayFromFast", 2, NoIntrinsic, Private) \
    macro(typedArrayViewProtoGetterFuncBufferWithIntrinsic, "get buffer", 0, TypedArrayBufferIntrinsic, Public) \
    macro(typedArrayViewProtoGetterFuncBufferWithoutIntrinsic, "get buffer", 0, NoIntrinsic, Public) \
    macro(typedArrayViewProtoGetterFuncToStringTag, "get [Symbol.toStringTag]", 0, NoIntrinsic, Public) \
    macro(uint8ArrayConstructorFromBase64, "fromBase64", 1, NoIntrinsic, Public) \
    macro(uint8ArrayConstructorFromHex, "fromHex", 1, NoIntrinsic, Public) \
    macro(uint8ArrayPrototypeSetFromBase64, "setFromBase64", 1, NoIntrinsic, Public) \
    macro(uint8ArrayPrototypeSetFromHex, "setFromHex", 1, NoIntrinsic, Public) \
    macro(uint8ArrayPrototypeToBase64, "toBase64", 0, NoIntrinsic, Public) \
    macro(uint8ArrayPrototypeToHex, "toHex", 0, NoIntrinsic, Public) \
    macro(webAssemblyCompileStreamingFunc, "compileStreaming", 1, NoIntrinsic, Public) \
    macro(webAssemblyGetterJSTag, "get JSTag", 0, NoIntrinsic, Public) \
    macro(webAssemblyGlobalProtoFuncType, "type", 0, NoIntrinsic, Public) \
    macro(webAssemblyInstanceProtoGetterExports, "get exports", 0, WebAssemblyInstanceExportsIntrinsic, Public) \
    macro(webAssemblyInstantiateStreamingFunc, "instantiateStreaming", 1, NoIntrinsic, Public) \
    macro(webAssemblyMemoryProtoFuncToFixedLengthBuffer, "toFixedLengthBuffer", 0, NoIntrinsic, Public) \
    macro(webAssemblyMemoryProtoFuncToResizableBuffer, "toResizableBuffer", 0, NoIntrinsic, Public) \
    macro(webAssemblyMemoryProtoFuncType, "type", 0, NoIntrinsic, Public) \
    macro(webAssemblyPromisingFunc, "promising", 0, NoIntrinsic, Public) \
    macro(webAssemblyTableProtoFuncType, "type", 0, NoIntrinsic, Public) \
    macro(webAssemblyTagProtoFuncType, "type", 0, NoIntrinsic, Public) \
    macro(wrapForValidIteratorPrivateFuncCreate, "wrapForValidIteratorCreate", 2, WrapForValidIteratorCreateIntrinsic, Private)
