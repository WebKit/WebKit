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

#include <JavaScriptCore/NativeFunction.h>

namespace WebCore {

// WebCore's host functions whose NativeExecutable is made at compile time, in the form of JSC_FOR_EACH_COMPILE_TIME_HOST_FUNCTION:
// macro(function, name, length, intrinsic, implementation visibility). Each VM caches the NativeExecutable for one of
// these in the slot for its ID, like JSC's own. Declare them with WEBCORE_DECLARE_COMPILE_TIME_HOST_FUNCTION.
#define WEBCORE_FOR_EACH_COMPILE_TIME_HOST_FUNCTION(macro) \
    macro(addAbortAlgorithmToSignal, "", 2, NoIntrinsic, Public) \
    macro(byteLengthQueuingStrategySize, "size", 1, NoIntrinsic, Public) \
    macro(cloneArrayBuffer, "", 3, NoIntrinsic, Public) \
    macro(convertObjCFallbackObjectToPrimitive, "[Symbol.toPrimitive]", 1, NoIntrinsic, Public) \
    macro(convertRuntimeObjectToPrimitive, "[Symbol.toPrimitive]", 1, NoIntrinsic, Public) \
    macro(createAbortSignal, "", 0, NoIntrinsic, Public) \
    macro(createWritableStreamFromInternal, "", 1, NoIntrinsic, Public) \
    macro(getGlobalObject, "", 1, NoIntrinsic, Public) \
    macro(getInternalReadableStream, "", 1, NoIntrinsic, Public) \
    macro(getInternalWritableStream, "", 1, NoIntrinsic, Public) \
    macro(isAbortSignal, "", 1, NoIntrinsic, Public) \
    macro(makeDOMExceptionForBuiltins, "", 2, NoIntrinsic, Public) \
    macro(makeGetterTypeErrorForBuiltins, "", 2, NoIntrinsic, Public) \
    macro(makeThisTypeErrorForBuiltins, "", 2, NoIntrinsic, Public) \
    macro(removeAbortAlgorithmFromSignal, "", 2, NoIntrinsic, Public) \
    macro(showModalDialog, "showModalDialog", 1, NoIntrinsic, Public) \
    macro(signalAbort, "", 2, NoIntrinsic, Public) \
    macro(structuredCloneForStream, "", 1, NoIntrinsic, Public)

JSC_DEFINE_COMPILE_TIME_HOST_FUNCTION_REGISTRY(compileTimeHostFunctionRegistry, CompileTimeHostFunctionID, WEBCORE_FOR_EACH_COMPILE_TIME_HOST_FUNCTION, JSC::CompileTimeHostFunctionRegistryIndex::Embedder)

} // namespace WebCore

#define WEBCORE_DECLARE_COMPILE_TIME_HOST_FUNCTION(functionName) \
    JSC_DECLARE_COMPILE_TIME_HOST_FUNCTION_IN_REGISTRY(WebCore::compileTimeHostFunctionRegistry, WebCore::CompileTimeHostFunctionID, functionName)
#define WEBCORE_DEFINE_COMPILE_TIME_HOST_FUNCTION(functionName, parameters) \
    JSC_DEFINE_COMPILE_TIME_HOST_FUNCTION(functionName, parameters)
