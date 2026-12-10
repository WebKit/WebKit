/*
 * Copyright (C) 2015-2026 Apple Inc. All rights reserved.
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
#include "JSTypedArrayViewPrototype.h"

#include "BuiltinNames.h"
#include "GetterSetter.h"
#include "JSArrayIterator.h"
#include "JSCInlines.h"
#include "JSTypedArrayViewPrototypeInternal.h"
#include "TypedArrayController.h"
#include "VMTrapsInlines.h"

namespace JSC {

// %TypedArray%.prototype.toString is Array.prototype.toString, kept by the global object.
static JSValue createTypedArrayPrototypeToString(VM&, JSObject* object)
{
    return object->realm()->arrayProtoToStringFunction();
}

// The buffer getter has an intrinsic only when the controller caches the wrapper in the ArrayBuffer, and the
// NativeExecutable carries the intrinsic, so there is one of these for each case.
JSC_DECLARE_COMPILE_TIME_HOST_FUNCTION_FOR(typedArrayViewProtoGetterFuncBufferWithIntrinsic, typedArrayViewProtoGetterFuncBuffer);
JSC_DECLARE_COMPILE_TIME_HOST_FUNCTION_FOR(typedArrayViewProtoGetterFuncBufferWithoutIntrinsic, typedArrayViewProtoGetterFuncBuffer);

} // namespace JSC

/* Source for JSTypedArrayViewPrototype.lut.h
@begin typedArrayPrototypeTable
  toString        createTypedArrayPrototypeToString    DontEnum|PropertyCallback
  byteLength      typedArrayViewProtoGetterFuncByteLength DontEnum|ReadOnly|Accessor 0 TypedArrayByteLengthIntrinsic
  byteOffset      typedArrayViewProtoGetterFuncByteOffset DontEnum|ReadOnly|Accessor 0 TypedArrayByteOffsetIntrinsic
  copyWithin      typedArrayViewProtoFuncCopyWithin    DontEnum|Function 2
  sort            typedArrayViewProtoFuncSort          DontEnum|Function 1
  every           typedArrayViewProtoFuncEvery         DontEnum|Function 1
  filter          typedArrayViewProtoFuncFilter        DontEnum|Function 1
  entries         typedArrayProtoViewFuncEntries       DontEnum|Function 0 TypedArrayEntriesIntrinsic
  includes        typedArrayViewProtoFuncIncludes      DontEnum|Function 1
  fill            typedArrayViewProtoFuncFill          DontEnum|Function 1
  find            typedArrayViewProtoFuncFind          DontEnum|Function 1
  findLast        typedArrayViewProtoFuncFindLast      DontEnum|Function 1
  findIndex       typedArrayViewProtoFuncFindIndex     DontEnum|Function 1
  findLastIndex   typedArrayViewProtoFuncFindLastIndex DontEnum|Function 1
  forEach         typedArrayViewProtoFuncForEach       DontEnum|Function 1
  indexOf         typedArrayViewProtoFuncIndexOf       DontEnum|Function 1
  join            typedArrayViewProtoFuncJoin          DontEnum|Function 1
  keys            typedArrayViewProtoFuncKeys          DontEnum|Function 0 TypedArrayKeysIntrinsic
  lastIndexOf     typedArrayViewProtoFuncLastIndexOf   DontEnum|Function 1
  length          typedArrayViewProtoGetterFuncLength  DontEnum|ReadOnly|Accessor 0 TypedArrayLengthIntrinsic
  map             typedArrayViewProtoFuncMap           DontEnum|Function 1
  reduce          typedArrayViewProtoFuncReduce        DontEnum|Function 1
  reduceRight     typedArrayViewProtoFuncReduceRight   DontEnum|Function 1
  reverse         typedArrayViewProtoFuncReverse       DontEnum|Function 0
  set             typedArrayViewProtoFuncSet           DontEnum|Function 1 TypedArraySetIntrinsic
  slice           typedArrayViewProtoFuncSlice         DontEnum|Function 2
  some            typedArrayViewProtoFuncSome          DontEnum|Function 1
  subarray        typedArrayViewProtoFuncSubarray      DontEnum|Function 2
  toLocaleString  JSBuiltin                            DontEnum|Function 0
  toReversed      typedArrayViewProtoFuncToReversed    DontEnum|Function 0
  toSorted        typedArrayViewProtoFuncToSorted      DontEnum|Function 1
  with            typedArrayViewProtoFuncWith          DontEnum|Function 2
  at              JSBuiltin                            DontEnum|Function 1
  values          typedArrayViewProtoFuncValues        DontEnum|Function 0 TypedArrayValuesIntrinsic
@end
*/

#include "JSTypedArrayViewPrototype.lut.h"

namespace JSC {

const ClassInfo JSTypedArrayViewPrototype::s_info = { "Prototype"_s, &JSTypedArrayViewPrototype::Base::s_info, &typedArrayPrototypeTable, nullptr, CREATE_METHOD_TABLE(JSTypedArrayViewPrototype) };

JSC_DEFINE_COMPILE_TIME_HOST_FUNCTION(typedArrayViewPrivateFuncIsTypedArrayView, (JSGlobalObject*, CallFrame* callFrame))
{
    JSValue value = callFrame->uncheckedArgument(0);
    return JSValue::encode(jsBoolean(value.isCell() && isTypedView(value.asCell()->type())));
}

JSC_DEFINE_COMPILE_TIME_HOST_FUNCTION(typedArrayViewPrivateFuncIsSharedTypedArrayView, (JSGlobalObject*, CallFrame* callFrame))
{
    JSValue value = callFrame->uncheckedArgument(0);
    if (!value.isCell())
        return JSValue::encode(jsBoolean(false));
    if (!isTypedView(value.asCell()->type()))
        return JSValue::encode(jsBoolean(false));
    return JSValue::encode(jsBoolean(uncheckedDowncast<JSArrayBufferView>(value)->isShared()));
}

JSC_DEFINE_COMPILE_TIME_HOST_FUNCTION(typedArrayViewPrivateFuncIsResizableOrGrowableSharedTypedArrayView, (JSGlobalObject*, CallFrame* callFrame))
{
    JSValue value = callFrame->uncheckedArgument(0);
    if (!value.isCell())
        return JSValue::encode(jsBoolean(false));
    if (!isTypedView(value.asCell()->type()))
        return JSValue::encode(jsBoolean(false));
    return JSValue::encode(jsBoolean(uncheckedDowncast<JSArrayBufferView>(value)->isResizableOrGrowableShared()));
}

JSC_DEFINE_COMPILE_TIME_HOST_FUNCTION(typedArrayViewPrivateFuncIsDetached, (JSGlobalObject*, CallFrame* callFrame))
{
    JSValue argument = callFrame->uncheckedArgument(0);
    ASSERT(argument.isCell() && isTypedView(argument.asCell()->type()));
    return JSValue::encode(jsBoolean(uncheckedDowncast<JSArrayBufferView>(argument)->isDetached()));
}

JSC_DEFINE_COMPILE_TIME_HOST_FUNCTION(typedArrayViewPrivateFuncIsOutOfBounds, (JSGlobalObject*, CallFrame* callFrame))
{
    JSValue argument = callFrame->uncheckedArgument(0);
    ASSERT(argument.isCell() && isTypedView(argument.asCell()->type()));
    return JSValue::encode(jsBoolean(uncheckedDowncast<JSArrayBufferView>(argument)->isOutOfBounds()));
}

JSC_DEFINE_COMPILE_TIME_HOST_FUNCTION(typedArrayViewPrivateFuncLength, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);
    JSValue argument = callFrame->argument(0);
    if (!argument.isCell() || !isTypedView(argument.asCell()->type())) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "Receiver should be a typed array view"_s);

    JSArrayBufferView* thisObject = uncheckedDowncast<JSArrayBufferView>(argument);
    validateTypedArray(globalObject, thisObject);
    RETURN_IF_EXCEPTION(scope, { });

    return JSValue::encode(jsNumber(thisObject->length()));
}

inline EncodedJSValue createTypedArrayIteratorObject(JSGlobalObject* globalObject, CallFrame* callFrame, IterationKind kind)
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    if (!callFrame->thisValue().isCell() || !isTypedArrayType(callFrame->thisValue().asCell()->type())) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "Receiver should be a typed array view"_s);

    JSArrayBufferView* thisObject = uncheckedDowncast<JSArrayBufferView>(callFrame->thisValue());
    validateTypedArray(globalObject, thisObject);
    RETURN_IF_EXCEPTION(scope, { });

    return JSValue::encode(JSArrayIterator::create(vm, globalObject->arrayIteratorStructure(), thisObject, jsNumber(static_cast<unsigned>(kind))));
}

JSC_DEFINE_HOST_FUNCTION(typedArrayViewProtoFuncValues, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return createTypedArrayIteratorObject(globalObject, callFrame, IterationKind::Values);
}

JSC_DEFINE_HOST_FUNCTION(typedArrayProtoViewFuncEntries, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return createTypedArrayIteratorObject(globalObject, callFrame, IterationKind::Entries);
}

JSC_DEFINE_HOST_FUNCTION(typedArrayViewProtoFuncKeys, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return createTypedArrayIteratorObject(globalObject, callFrame, IterationKind::Keys);
}

JSC_DEFINE_COMPILE_TIME_HOST_FUNCTION(typedArrayViewProtoGetterFuncToStringTag, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    JSValue thisValue = callFrame->thisValue();
    if (!thisValue.isObject())
        return JSValue::encode(jsUndefined());

    VM& vm = globalObject->vm();
    switch (thisValue.getObject()->type()) {
    case Uint8ClampedArrayType:
        return JSValue::encode(jsNontrivialString(vm, "Uint8ClampedArray"_s));
    case Int32ArrayType:
        return JSValue::encode(jsNontrivialString(vm, "Int32Array"_s));
    case Uint32ArrayType:
        return JSValue::encode(jsNontrivialString(vm, "Uint32Array"_s));
    case Float64ArrayType:
        return JSValue::encode(jsNontrivialString(vm, "Float64Array"_s));
    case Float32ArrayType:
        return JSValue::encode(jsNontrivialString(vm, "Float32Array"_s));
    case Float16ArrayType:
        return JSValue::encode(jsNontrivialString(vm, "Float16Array"_s));
    case Int8ArrayType:
        return JSValue::encode(jsNontrivialString(vm, "Int8Array"_s));
    case Uint8ArrayType:
        return JSValue::encode(jsNontrivialString(vm, "Uint8Array"_s));
    case Int16ArrayType:
        return JSValue::encode(jsNontrivialString(vm, "Int16Array"_s));
    case Uint16ArrayType:
        return JSValue::encode(jsNontrivialString(vm, "Uint16Array"_s));
    case BigInt64ArrayType:
        return JSValue::encode(jsNontrivialString(vm, "BigInt64Array"_s));
    case BigUint64ArrayType:
        return JSValue::encode(jsNontrivialString(vm, "BigUint64Array"_s));
    default:
        return JSValue::encode(jsUndefined());
    }
    RELEASE_ASSERT_NOT_REACHED();
}

JSTypedArrayViewPrototype::JSTypedArrayViewPrototype(VM& vm, Structure* structure)
    : Base(vm, structure)
{
}

void JSTypedArrayViewPrototype::finishCreation(VM& vm, JSGlobalObject* globalObject)
{
    Base::finishCreation(vm);

    ASSERT(inherits(info()));

    JSC_REIFY_STATIC_PROPERTIES_EAGERLY();

    // FIXME: Enable TypedArrayBufferIntrinsic for WebCoreTypedArrayController too.
    putDirectNativeAccessorWithoutTransition(vm, globalObject, Identifiers::bufferAtom(), protect(vm.m_typedArrayController)->isWrapperCachedInArrayBuffer() ? typedArrayViewProtoGetterFuncBufferWithIntrinsic : typedArrayViewProtoGetterFuncBufferWithoutIntrinsic, PropertyAttribute::DontEnum | PropertyAttribute::ReadOnly);
    JSC_COMPILE_TIME_NATIVE_GETTER_WITHOUT_TRANSITION(Identifiers::toStringTagSymbol(), typedArrayViewProtoGetterFuncToStringTag, PropertyAttribute::DontEnum | PropertyAttribute::ReadOnly | PropertyAttribute::Accessor);
    putDirectWithoutTransition(vm, Identifiers::iteratorSymbol(), ensureStaticPropertyWithoutTransition(vm, *this, Identifiers::valuesAtom()), static_cast<unsigned>(PropertyAttribute::DontEnum));

    globalObject->installTypedArrayPrototypeIteratorProtocolWatchpoint(this);
}

JSTypedArrayViewPrototype* JSTypedArrayViewPrototype::create(
    VM& vm, JSGlobalObject* globalObject, Structure* structure)
{
    JSTypedArrayViewPrototype* prototype =
        new (NotNull, allocateCell<JSTypedArrayViewPrototype>(vm))
        JSTypedArrayViewPrototype(vm, structure);
    prototype->finishCreation(vm, globalObject);
    return prototype;
}

Structure* JSTypedArrayViewPrototype::createStructure(
    VM& vm, JSGlobalObject* globalObject, JSValue prototype)
{
    return Structure::create(vm, globalObject, prototype, TypeInfo(ObjectType, StructureFlags), info());
}

} // namespace JSC
