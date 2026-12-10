/*
 * Copyright (C) 2013-2021 Apple Inc. All rights reserved.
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
#include "MapPrototype.h"

#include "BuiltinNames.h"
#include "CachedCallInlines.h"
#include "GetterSetter.h"
#include "InterpreterInlines.h"
#include "JSCInlines.h"
#include "JSMapInlines.h"
#include "JSMapIterator.h"
#include "VMEntryScopeInlines.h"

namespace JSC {

static JSC_DECLARE_HOST_FUNCTION(mapProtoFuncClear);
static JSC_DECLARE_HOST_FUNCTION(mapProtoFuncDelete);
static JSC_DECLARE_HOST_FUNCTION(mapProtoFuncGet);
static JSC_DECLARE_HOST_FUNCTION(mapProtoFuncHas);
static JSC_DECLARE_HOST_FUNCTION(mapProtoFuncSet);
static JSC_DECLARE_HOST_FUNCTION(mapProtoFuncGetOrInsert);
static JSC_DECLARE_HOST_FUNCTION(mapProtoFuncGetOrInsertComputed);
static JSC_DECLARE_HOST_FUNCTION(mapProtoFuncValues);
static JSC_DECLARE_HOST_FUNCTION(mapProtoFuncKeys);

static JSC_DECLARE_HOST_FUNCTION(mapProtoFuncSize);

// Map.prototype.entries is also Map.prototype[Symbol.iterator], and the global object keeps it for for-of.
static JSValue createMapPrototypeEntries(VM&, JSObject* object)
{
    return object->realm()->mapProtoEntriesFunction();
}

} // namespace JSC

/* Source for MapPrototype.lut.h
@begin mapPrototypeTable
  clear                 mapProtoFuncClear                DontEnum|Function 0
  delete                mapProtoFuncDelete               DontEnum|Function 1 JSMapDeleteIntrinsic
  entries               createMapPrototypeEntries        DontEnum|PropertyCallback
  forEach               JSBuiltin                        DontEnum|Function 1
  get                   mapProtoFuncGet                  DontEnum|Function 1 JSMapGetIntrinsic
  has                   mapProtoFuncHas                  DontEnum|Function 1 JSMapHasIntrinsic
  keys                  mapProtoFuncKeys                 DontEnum|Function 0 JSMapKeysIntrinsic
  set                   mapProtoFuncSet                  DontEnum|Function 2 JSMapSetIntrinsic
  getOrInsert           mapProtoFuncGetOrInsert          DontEnum|Function 2
  getOrInsertComputed   mapProtoFuncGetOrInsertComputed  DontEnum|Function 2
  size                  mapProtoFuncSize                 DontEnum|Accessor 0 JSMapSizeIntrinsic
  values                mapProtoFuncValues               DontEnum|Function 0 JSMapValuesIntrinsic
@end
*/

#include "MapPrototype.lut.h"

namespace JSC {

const ClassInfo MapPrototype::s_info = { "Map"_s, &Base::s_info, &mapPrototypeTable, nullptr, CREATE_METHOD_TABLE(MapPrototype) };
    
void MapPrototype::finishCreation(VM& vm, JSGlobalObject* globalObject)
{
    Base::finishCreation(vm);
    ASSERT(inherits(info()));

    JSC_REIFY_STATIC_PROPERTIES_EAGERLY();

    // Builtins use the same functions through private names.
    putDirectStaticPropertyAliasWithoutTransition(vm, *this, Identifiers::clearAtom(), Identifiers::clearPrivateName(), static_cast<unsigned>(PropertyAttribute::DontEnum));
    putDirectStaticPropertyAliasWithoutTransition(vm, *this, Identifiers::deleteAtom(), Identifiers::deletePrivateName(), static_cast<unsigned>(PropertyAttribute::DontEnum));
    putDirectStaticPropertyAliasWithoutTransition(vm, *this, Identifiers::entriesAtom(), Identifiers::entriesPrivateName(), static_cast<unsigned>(PropertyAttribute::DontEnum));
    putDirectStaticPropertyAliasWithoutTransition(vm, *this, Identifiers::forEachAtom(), Identifiers::forEachPrivateName(), static_cast<unsigned>(PropertyAttribute::DontEnum));
    putDirectStaticPropertyAliasWithoutTransition(vm, *this, Identifiers::getAtom(), Identifiers::getPrivateName(), static_cast<unsigned>(PropertyAttribute::DontEnum));
    putDirectStaticPropertyAliasWithoutTransition(vm, *this, Identifiers::hasAtom(), Identifiers::hasPrivateName(), static_cast<unsigned>(PropertyAttribute::DontEnum));
    putDirectStaticPropertyAliasWithoutTransition(vm, *this, Identifiers::keysAtom(), Identifiers::keysPrivateName(), static_cast<unsigned>(PropertyAttribute::DontEnum));
    putDirectStaticPropertyAliasWithoutTransition(vm, *this, Identifiers::setAtom(), Identifiers::setPrivateName(), static_cast<unsigned>(PropertyAttribute::DontEnum));
    putDirectStaticPropertyAliasWithoutTransition(vm, *this, Identifiers::sizeAtom(), Identifiers::sizePrivateName(), static_cast<unsigned>(PropertyAttribute::DontEnum));
    putDirectStaticPropertyAliasWithoutTransition(vm, *this, Identifiers::valuesAtom(), Identifiers::valuesPrivateName(), static_cast<unsigned>(PropertyAttribute::DontEnum));

    putDirectWithoutTransition(vm, Identifiers::iteratorSymbol(), ensureStaticPropertyWithoutTransition(vm, *this, Identifiers::entriesAtom()), static_cast<unsigned>(PropertyAttribute::DontEnum));
    JSC_TO_STRING_TAG_WITHOUT_TRANSITION();

    globalObject->installMapPrototypeWatchpoint(this);
}

ALWAYS_INLINE static JSMap* getMap(JSGlobalObject* globalObject, JSValue thisValue)
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    if (!thisValue.isCell()) [[unlikely]] {
        throwVMError(globalObject, scope, createNotAnObjectError(globalObject, thisValue));
        return nullptr;
    }

    if (auto* map = dynamicDowncast<JSMap>(thisValue.asCell())) [[likely]]
        return map;
    throwTypeError(globalObject, scope, "Map operation called on non-Map object"_s);
    return nullptr;
}

JSC_DEFINE_HOST_FUNCTION(mapProtoFuncClear, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSMap* map = getMap(globalObject, callFrame->thisValue());
    RETURN_IF_EXCEPTION(scope, JSValue::encode(jsUndefined()));

    scope.release();
    map->clear(globalObject);
    return JSValue::encode(jsUndefined());
}

JSC_DEFINE_HOST_FUNCTION(mapProtoFuncDelete, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSMap* map = getMap(globalObject, callFrame->thisValue());
    RETURN_IF_EXCEPTION(scope, JSValue::encode(jsUndefined()));

    RELEASE_AND_RETURN(scope, JSValue::encode(jsBoolean(map->remove(globalObject, callFrame->argument(0)))));
}

JSC_DEFINE_HOST_FUNCTION(mapProtoFuncGet, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSMap* map = getMap(globalObject, callFrame->thisValue());
    RETURN_IF_EXCEPTION(scope, JSValue::encode(jsUndefined()));

    RELEASE_AND_RETURN(scope, JSValue::encode(map->get(globalObject, callFrame->argument(0))));
}

JSC_DEFINE_HOST_FUNCTION(mapProtoFuncHas, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSMap* map = getMap(globalObject, callFrame->thisValue());
    RETURN_IF_EXCEPTION(scope, JSValue::encode(jsUndefined()));

    RELEASE_AND_RETURN(scope, JSValue::encode(jsBoolean(map->has(globalObject, callFrame->argument(0)))));
}

JSC_DEFINE_HOST_FUNCTION(mapProtoFuncSet, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSValue thisValue = callFrame->thisValue();
    JSMap* map = getMap(globalObject, thisValue);
    RETURN_IF_EXCEPTION(scope, JSValue::encode(jsUndefined()));

    map->set(globalObject, callFrame->argument(0), callFrame->argument(1));
    RETURN_IF_EXCEPTION(scope, JSValue::encode(jsUndefined()));
    return JSValue::encode(thisValue);
}

JSC_DEFINE_HOST_FUNCTION(mapProtoFuncGetOrInsert, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSMap* map = getMap(globalObject, callFrame->thisValue());
    RETURN_IF_EXCEPTION(scope, JSValue::encode(jsUndefined()));

    JSValue key = callFrame->argument(0);

    RELEASE_AND_RETURN(scope, JSValue::encode(map->getOrInsert(globalObject, key, [&] {
        return callFrame->argument(1);
    })));
}

JSC_DEFINE_HOST_FUNCTION(mapProtoFuncGetOrInsertComputed, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSMap* map = getMap(globalObject, callFrame->thisValue());
    RETURN_IF_EXCEPTION(scope, JSValue::encode(jsUndefined()));

    map->materializeIfNeeded(globalObject);
    RETURN_IF_EXCEPTION(scope, JSValue::encode(jsUndefined()));

    JSValue key = callFrame->argument(0);

    JSValue valueCallback = callFrame->argument(1);
    if (!valueCallback.isCallable())
        return throwVMTypeError(globalObject, scope, "Map.prototype.getOrInsertComputed requires the callback argument to be callable."_s);

    key = normalizeMapKey(key);
    RELEASE_AND_RETURN(scope, JSValue::encode(map->getOrInsert(globalObject, key, [&] {
        auto callData = JSC::getCallDataInline(valueCallback);
        ASSERT(callData.type != CallData::Type::None);

        if (callData.type == CallData::Type::JS) [[likely]] {
            CachedCall cachedCall(globalObject, uncheckedDowncast<JSFunction>(valueCallback), 1);
            RETURN_IF_EXCEPTION(scope, JSValue());

            return cachedCall.callWithArguments(globalObject, jsUndefined(), key);
        }

        auto args = WTF::toArray<EncodedJSValue>({
            JSValue::encode(key),
        });

        return call(globalObject, valueCallback, callData, jsUndefined(), ArgList { args.data(), args.size() });
    })));
}

inline JSValue createMapIteratorObject(JSGlobalObject* globalObject, CallFrame* callFrame, IterationKind kind)
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSValue thisValue = callFrame->thisValue();
    JSMap* map = getMap(globalObject, thisValue);
    RETURN_IF_EXCEPTION(scope, jsUndefined());

    RELEASE_AND_RETURN(scope, JSMapIterator::create(vm, globalObject->mapIteratorStructure(), map, kind));
}

JSC_DEFINE_HOST_FUNCTION(mapProtoFuncValues, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(createMapIteratorObject(globalObject, callFrame, IterationKind::Values));
}

JSC_DEFINE_HOST_FUNCTION(mapProtoFuncKeys, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(createMapIteratorObject(globalObject, callFrame, IterationKind::Keys));
}

JSC_DEFINE_COMPILE_TIME_HOST_FUNCTION(mapProtoFuncEntries, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(createMapIteratorObject(globalObject, callFrame, IterationKind::Entries));
}

JSC_DEFINE_HOST_FUNCTION(mapProtoFuncSize, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSMap* map = getMap(globalObject, callFrame->thisValue());
    RETURN_IF_EXCEPTION(scope, JSValue::encode(jsUndefined()));

    return JSValue::encode(jsNumber(map->size()));
}

}
