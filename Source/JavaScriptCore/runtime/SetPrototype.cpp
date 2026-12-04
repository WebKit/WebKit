/*
 * Copyright (C) 2013-2019 Apple Inc. All rights reserved.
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
#include "SetPrototype.h"

#include "CachedCallInlines.h"
#include "InterpreterInlines.h"
#include "BuiltinNames.h"
#include "GetterSetter.h"
#include "IteratorOperations.h"
#include "JSCInlines.h"
#include "JSSet.h"
#include "JSSetIterator.h"
#include "SetPrototypeInlines.h"
#include "VMEntryScopeInlines.h"

namespace JSC {

static JSC_DECLARE_HOST_FUNCTION(setProtoFuncAdd);
static JSC_DECLARE_HOST_FUNCTION(setProtoFuncClear);
static JSC_DECLARE_HOST_FUNCTION(setProtoFuncDelete);
static JSC_DECLARE_HOST_FUNCTION(setProtoFuncHas);
static JSC_DECLARE_HOST_FUNCTION(setProtoFuncEntries);
static JSC_DECLARE_HOST_FUNCTION(setProtoFuncIntersection);
static JSC_DECLARE_HOST_FUNCTION(setProtoFuncUnion);
static JSC_DECLARE_HOST_FUNCTION(setProtoFuncDifference);
static JSC_DECLARE_HOST_FUNCTION(setProtoFuncSymmetricDifference);
static JSC_DECLARE_HOST_FUNCTION(setProtoFuncIsSubsetOf);
static JSC_DECLARE_HOST_FUNCTION(setProtoFuncIsSupersetOf);
static JSC_DECLARE_HOST_FUNCTION(setProtoFuncIsDisjointFrom);

static JSC_DECLARE_HOST_FUNCTION(setProtoFuncSize);

// Set.prototype.values is also Set.prototype.keys and Set.prototype[Symbol.iterator], and the global object keeps it for for-of.
static JSValue createSetPrototypeValues(VM&, JSObject* object)
{
    return object->realm()->setProtoValuesFunction();
}

} // namespace JSC

/* Source for SetPrototype.lut.h
@begin setPrototypeTable
  add                   setProtoFuncAdd                  DontEnum|Function 1 JSSetAddIntrinsic
  clear                 setProtoFuncClear                DontEnum|Function 0
  delete                setProtoFuncDelete               DontEnum|Function 1 JSSetDeleteIntrinsic
  entries               setProtoFuncEntries              DontEnum|Function 0 JSSetEntriesIntrinsic
  forEach               JSBuiltin                        DontEnum|Function 1
  has                   setProtoFuncHas                  DontEnum|Function 1 JSSetHasIntrinsic
  keys                  createSetPrototypeValues         DontEnum|PropertyCallback
  size                  setProtoFuncSize                 DontEnum|Accessor 0 JSSetSizeIntrinsic
  values                createSetPrototypeValues         DontEnum|PropertyCallback
  union                 setProtoFuncUnion                DontEnum|Function 1
  intersection          setProtoFuncIntersection         DontEnum|Function 1
  difference            setProtoFuncDifference           DontEnum|Function 1
  symmetricDifference   setProtoFuncSymmetricDifference  DontEnum|Function 1
  isSubsetOf            setProtoFuncIsSubsetOf           DontEnum|Function 1
  isSupersetOf          setProtoFuncIsSupersetOf         DontEnum|Function 1
  isDisjointFrom        setProtoFuncIsDisjointFrom       DontEnum|Function 1
@end
*/

#include "SetPrototype.lut.h"

namespace JSC {

const ClassInfo SetPrototype::s_info = { "Set"_s, &Base::s_info, &setPrototypeTable, nullptr, CREATE_METHOD_TABLE(SetPrototype) };

void SetPrototype::finishCreation(VM& vm, JSGlobalObject* globalObject)
{
    Base::finishCreation(vm);
    ASSERT(inherits(info()));

    JSC_REIFY_STATIC_PROPERTIES_EAGERLY();

    // Builtins use the same functions through private names.
    putDirectStaticPropertyAliasWithoutTransition(vm, *this, Identifiers::addAtom(), Identifiers::addPrivateName(), static_cast<unsigned>(PropertyAttribute::DontEnum));
    putDirectStaticPropertyAliasWithoutTransition(vm, *this, Identifiers::clearAtom(), Identifiers::clearPrivateName(), static_cast<unsigned>(PropertyAttribute::DontEnum));
    putDirectStaticPropertyAliasWithoutTransition(vm, *this, Identifiers::deleteAtom(), Identifiers::deletePrivateName(), static_cast<unsigned>(PropertyAttribute::DontEnum));
    putDirectStaticPropertyAliasWithoutTransition(vm, *this, Identifiers::entriesAtom(), Identifiers::entriesPrivateName(), static_cast<unsigned>(PropertyAttribute::DontEnum));
    putDirectStaticPropertyAliasWithoutTransition(vm, *this, Identifiers::forEachAtom(), Identifiers::forEachPrivateName(), static_cast<unsigned>(PropertyAttribute::DontEnum));
    putDirectStaticPropertyAliasWithoutTransition(vm, *this, Identifiers::hasAtom(), Identifiers::hasPrivateName(), static_cast<unsigned>(PropertyAttribute::DontEnum));
    putDirectStaticPropertyAliasWithoutTransition(vm, *this, Identifiers::keysAtom(), Identifiers::keysPrivateName(), static_cast<unsigned>(PropertyAttribute::DontEnum));
    putDirectStaticPropertyAliasWithoutTransition(vm, *this, Identifiers::sizeAtom(), Identifiers::sizePrivateName(), static_cast<unsigned>(PropertyAttribute::DontEnum));
    putDirectStaticPropertyAliasWithoutTransition(vm, *this, Identifiers::valuesAtom(), Identifiers::valuesPrivateName(), static_cast<unsigned>(PropertyAttribute::DontEnum));

    putDirectWithoutTransition(vm, Identifiers::iteratorSymbol(), ensureStaticPropertyWithoutTransition(vm, *this, Identifiers::valuesAtom()), static_cast<unsigned>(PropertyAttribute::DontEnum));
    JSC_TO_STRING_TAG_WITHOUT_TRANSITION();

    globalObject->installSetPrototypeWatchpoint(this);
}

ALWAYS_INLINE static JSSet* getSet(JSGlobalObject* globalObject, JSValue thisValue)
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    if (!thisValue.isCell()) [[unlikely]] {
        throwVMError(globalObject, scope, createNotAnObjectError(globalObject, thisValue));
        return nullptr;
    }
    if (auto* set = dynamicDowncast<JSSet>(thisValue.asCell())) [[likely]]
        return set;
    throwTypeError(globalObject, scope, "Set operation called on non-Set object"_s);
    return nullptr;
}

JSC_DEFINE_HOST_FUNCTION(setProtoFuncAdd, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSValue thisValue = callFrame->thisValue();
    JSSet* set = getSet(globalObject, thisValue);
    RETURN_IF_EXCEPTION(scope, JSValue::encode(jsUndefined()));

    set->add(globalObject, callFrame->argument(0));
    RETURN_IF_EXCEPTION(scope, JSValue::encode(jsUndefined()));
    return JSValue::encode(thisValue);
}

JSC_DEFINE_HOST_FUNCTION(setProtoFuncClear, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSSet* set = getSet(globalObject, callFrame->thisValue());
    RETURN_IF_EXCEPTION(scope, JSValue::encode(jsUndefined()));

    scope.release();
    set->clear(globalObject);
    return JSValue::encode(jsUndefined());
}

JSC_DEFINE_HOST_FUNCTION(setProtoFuncDelete, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSSet* set = getSet(globalObject, callFrame->thisValue());
    RETURN_IF_EXCEPTION(scope, JSValue::encode(jsUndefined()));

    RELEASE_AND_RETURN(scope, JSValue::encode(jsBoolean(set->remove(globalObject, callFrame->argument(0)))));
}

JSC_DEFINE_HOST_FUNCTION(setProtoFuncHas, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSSet* set = getSet(globalObject, callFrame->thisValue());
    RETURN_IF_EXCEPTION(scope, JSValue::encode(jsUndefined()));

    RELEASE_AND_RETURN(scope, JSValue::encode(jsBoolean(set->has(globalObject, callFrame->argument(0)))));
}

JSC_DEFINE_HOST_FUNCTION(setProtoFuncSize, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSSet* set = getSet(globalObject, callFrame->thisValue());
    RETURN_IF_EXCEPTION(scope, JSValue::encode(jsUndefined()));

    return JSValue::encode(jsNumber(set->size()));
}

// https://tc39.es/ecma262/#sec-getsetrecord ( Step 1 ~ Step 7 )
static uint32_t getSetSizeAsInt(JSGlobalObject* globalObject, JSValue value)
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    if (!value.isObject()) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "Set operation expects first argument to be an object");

    JSObject* obj = asObject(value);

    JSValue rawSize = obj->get(globalObject, Identifiers::sizeAtom());
    RETURN_IF_EXCEPTION(scope, 0);

    double numSize = rawSize.toNumber(globalObject);
    RETURN_IF_EXCEPTION(scope, 0);

    if (std::isnan(numSize)) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "Set operation expects first argument to have non-NaN 'size' property"_s);

    double intOrInfSize = jsNumber(numSize).toIntegerOrInfinity(globalObject);

    if (intOrInfSize < 0) [[unlikely]]
        return throwVMRangeError(globalObject, scope, "Set operation expects first argument to have non-negative 'size' property"_s);

    if (std::isinf(intOrInfSize)) [[unlikely]]
        return std::numeric_limits<uint32_t>::max();
    return static_cast<uint32_t>(intOrInfSize);
}

static EncodedJSValue fastSetIntersection(JSGlobalObject* globalObject, JSSet* thisSet, JSSet* otherSet)
{
    VM& vm = globalObject->vm();

    JSSet* result = JSSet::create(vm, globalObject->setStructure());

    JSSet* sourceSet = thisSet->size() <= otherSet->size() ? thisSet : otherSet;
    JSSet* targetSet = thisSet->size() <= otherSet->size() ? otherSet : thisSet;

    JSCell* sourceStorageCell = sourceSet->storageOrSentinel(vm);
    if (sourceStorageCell == vm.orderedHashTableSentinel())
        return JSValue::encode(result);

    forEachInSetStorage(vm, globalObject, sourceStorageCell, 0, [&](VM&, JSGlobalObject* globalObject, JSValue entryKey) {
        auto scope = DECLARE_THROW_SCOPE(vm);

        bool targetHasEntry = targetSet->has(globalObject, entryKey);
        RETURN_IF_EXCEPTION(scope, void());
        if (targetHasEntry) {
            result->add(globalObject, entryKey);
            RETURN_IF_EXCEPTION(scope, void());
        }
    });

    return JSValue::encode(result);
}

JSC_DEFINE_HOST_FUNCTION(setProtoFuncIntersection, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSSet* thisSet = getSet(globalObject, callFrame->thisValue());
    RETURN_IF_EXCEPTION(scope, { });

    JSValue otherValue = callFrame->argument(0);

    if (otherValue.isCell()) [[likely]] {
        if (auto* otherSet = dynamicDowncast<JSSet>(otherValue.asCell())) [[likely]] {
            if (setPrimordialWatchpointIsValid(vm, otherSet)) [[likely]]
                RELEASE_AND_RETURN(scope, fastSetIntersection(globalObject, thisSet, otherSet));
        }
    }

    uint32_t size = getSetSizeAsInt(globalObject, otherValue);
    RETURN_IF_EXCEPTION(scope, { });

    ASSERT(otherValue.isObject());
    JSObject* otherObject = asObject(otherValue);

    JSValue has = otherObject->get(globalObject, Identifiers::hasAtom());
    RETURN_IF_EXCEPTION(scope, { });
    if (!has.isCallable()) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "Set.prototype.intersection expects other.has to be callable");

    JSValue keys = otherObject->get(globalObject, Identifiers::keysAtom());
    RETURN_IF_EXCEPTION(scope, { });
    if (!keys.isCallable()) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "Set.prototype.intersection expects other.keys to be callable");

    JSSet* result = JSSet::create(vm, globalObject->setStructure());
    if (thisSet->size() <= size) {
        JSCell* storageCell = thisSet->storageOrSentinel(vm);
        if (storageCell == vm.orderedHashTableSentinel())
            return JSValue::encode(result);

        CallData hasCallData = JSC::getCallDataInline(has);
        std::optional<CachedCall> cachedHasCall;
        if (hasCallData.type == CallData::Type::JS) [[likely]] {
            cachedHasCall.emplace(globalObject, uncheckedDowncast<JSFunction>(has), 1);
            RETURN_IF_EXCEPTION(scope, { });
        }

        scope.release();
        forEachInSetStorage(vm, globalObject, storageCell, 0, [&](VM&, JSGlobalObject* globalObject, JSValue entryKey) {
            auto scope = DECLARE_THROW_SCOPE(vm);

            JSValue hasResult;
            if (cachedHasCall) [[likely]] {
                hasResult = cachedHasCall->callWithArguments(globalObject, otherValue, entryKey);
                RETURN_IF_EXCEPTION(scope, void());
            } else {
                auto args = WTF::toArray<EncodedJSValue>({
                    JSValue::encode(entryKey),
                });
                hasResult = call(globalObject, has, hasCallData, otherValue, ArgList { args.data(), args.size() });
                RETURN_IF_EXCEPTION(scope, void());
            }

            bool hasResultBool = hasResult.toBoolean(globalObject);
            RETURN_IF_EXCEPTION(scope, void());
            if (hasResultBool) {
                result->add(globalObject, entryKey);
                RETURN_IF_EXCEPTION(scope, void());
            }
        });
        return JSValue::encode(result);
    }

    CallData keysCallData = JSC::getCallDataInline(keys);
    JSValue iterator = call(globalObject, keys, keysCallData, otherValue, ArgList { });
    RETURN_IF_EXCEPTION(scope, { });

    scope.release();
    forEachInIteratorProtocol(globalObject, iterator, [&](VM&, JSGlobalObject* globalObject, JSValue key) -> void {
        auto scope = DECLARE_THROW_SCOPE(vm);

        bool thisSetHasKey = thisSet->has(globalObject, key);
        RETURN_IF_EXCEPTION(scope, void());
        if (thisSetHasKey) {
            result->add(globalObject, key);
            RETURN_IF_EXCEPTION(scope, void());
        }
    });
    return JSValue::encode(result);
}

static EncodedJSValue fastSetUnion(JSGlobalObject* globalObject, JSSet* thisSet, JSSet* otherSet)
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSSet* result = thisSet->clone(globalObject, vm, globalObject->setStructure());
    RETURN_IF_EXCEPTION(scope, { });

    JSCell* otherStorageCell = otherSet->storageOrSentinel(vm);
    if (otherStorageCell == vm.orderedHashTableSentinel())
        return JSValue::encode(result);

    scope.release();
    forEachInSetStorage(vm, globalObject, otherStorageCell, 0, [&](VM&, JSGlobalObject* globalObject, JSValue entryKey) {
        result->add(globalObject, entryKey);
    });
    return JSValue::encode(result);
}

JSC_DEFINE_HOST_FUNCTION(setProtoFuncUnion, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSSet* thisSet = getSet(globalObject, callFrame->thisValue());
    RETURN_IF_EXCEPTION(scope, { });

    JSValue otherValue = callFrame->argument(0);

    if (otherValue.isCell()) [[likely]] {
        if (auto* otherSet = dynamicDowncast<JSSet>(otherValue.asCell())) [[likely]] {
            if (setPrimordialWatchpointIsValid(vm, otherSet)) [[likely]]
                RELEASE_AND_RETURN(scope, fastSetUnion(globalObject, thisSet, otherSet));
        }
    }

    // unused but getSetSizeAsInt call is observable
    getSetSizeAsInt(globalObject, otherValue);
    RETURN_IF_EXCEPTION(scope, { });

    ASSERT(otherValue.isObject());
    JSObject* otherObject = asObject(otherValue);

    JSValue has = otherObject->get(globalObject, Identifiers::hasAtom());
    RETURN_IF_EXCEPTION(scope, { });
    if (!has.isCallable()) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "Set.prototype.union expects other.has to be callable"_s);

    JSValue keys = otherObject->get(globalObject, Identifiers::keysAtom());
    RETURN_IF_EXCEPTION(scope, { });
    if (!keys.isCallable()) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "Set.prototype.union expects other.keys to be callable"_s);

    CallData keysCallData = JSC::getCallDataInline(keys);
    JSValue iterator = call(globalObject, keys, keysCallData, otherValue, ArgList { });
    RETURN_IF_EXCEPTION(scope, { });

    IterationRecord iterationRecord = iteratorDirect(globalObject, iterator);
    RETURN_IF_EXCEPTION(scope, { });

    JSSet* result = thisSet->clone(globalObject, vm, globalObject->setStructure());
    RETURN_IF_EXCEPTION(scope, { });

    scope.release();
    forEachInIterationRecord(globalObject, iterationRecord, [&](VM&, JSGlobalObject* globalObject, JSValue key) -> void {
        result->add(globalObject, key);
    });
    return JSValue::encode(result);
}

static EncodedJSValue fastSetIsSubsetOf(JSGlobalObject* globalObject, JSSet* thisSet, JSSet* otherSet)
{
    VM& vm = globalObject->vm();

    if (thisSet->size() > otherSet->size())
        return JSValue::encode(jsBoolean(false));

    JSCell* thisStorageCell = thisSet->storageOrSentinel(vm);
    if (thisStorageCell == vm.orderedHashTableSentinel())
        return JSValue::encode(jsBoolean(true));

    bool isSubset = true;
    forEachInSetStorage(vm, globalObject, thisStorageCell, 0, [&](VM&, JSGlobalObject* globalObject, JSValue entryKey) -> IterationStatus {
        auto scope = DECLARE_THROW_SCOPE(vm);

        bool otherHasEntry = otherSet->has(globalObject, entryKey);
        RETURN_IF_EXCEPTION(scope, IterationStatus::Done);

        if (!otherHasEntry) {
            isSubset = false;
            return IterationStatus::Done;
        }
        return IterationStatus::Continue;
    });
    return JSValue::encode(jsBoolean(isSubset));
}

static EncodedJSValue fastSetDifference(JSGlobalObject* globalObject, JSSet* thisSet, JSSet* otherSet)
{
    VM& vm = globalObject->vm();

    JSSet* result = JSSet::create(vm, globalObject->setStructure());

    JSCell* thisStorageCell = thisSet->storageOrSentinel(vm);
    if (thisStorageCell == vm.orderedHashTableSentinel())
        return JSValue::encode(result);

    forEachInSetStorage(vm, globalObject, thisStorageCell, 0, [&](VM&, JSGlobalObject* globalObject, JSValue entryKey) {
        auto scope = DECLARE_THROW_SCOPE(vm);

        bool otherHasEntry = otherSet->has(globalObject, entryKey);
        RETURN_IF_EXCEPTION(scope, void());
        if (!otherHasEntry) {
            result->add(globalObject, entryKey);
            RETURN_IF_EXCEPTION(scope, void());
        }
    });
    return JSValue::encode(result);
}

JSC_DEFINE_HOST_FUNCTION(setProtoFuncDifference, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSSet* thisSet = getSet(globalObject, callFrame->thisValue());
    RETURN_IF_EXCEPTION(scope, { });

    JSValue otherValue = callFrame->argument(0);

    if (otherValue.isCell()) [[likely]] {
        if (auto* otherSet = dynamicDowncast<JSSet>(otherValue.asCell())) [[likely]] {
            if (setPrimordialWatchpointIsValid(vm, otherSet)) [[likely]]
                RELEASE_AND_RETURN(scope, fastSetDifference(globalObject, thisSet, otherSet));
        }
    }

    uint32_t otherSize = getSetSizeAsInt(globalObject, otherValue);
    RETURN_IF_EXCEPTION(scope, { });

    ASSERT(otherValue.isObject());
    JSObject* otherObject = asObject(otherValue);

    JSValue has = otherObject->get(globalObject, Identifiers::hasAtom());
    RETURN_IF_EXCEPTION(scope, { });
    if (!has.isCallable()) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "Set.prototype.difference expects other.has to be callable"_s);

    JSValue keys = otherObject->get(globalObject, Identifiers::keysAtom());
    RETURN_IF_EXCEPTION(scope, { });
    if (!keys.isCallable()) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "Set.prototype.difference expects other.keys to be callable"_s);

    JSSet* result = thisSet->clone(globalObject, vm, globalObject->setStructure());
    RETURN_IF_EXCEPTION(scope, { });

    if (result->size() <= otherSize) {
        JSCell* resultStorageCell = result->storageOrSentinel(vm);
        if (resultStorageCell == vm.orderedHashTableSentinel())
            return JSValue::encode(result);

        CallData hasCallData = JSC::getCallDataInline(has);
        std::optional<CachedCall> cachedHasCall;
        if (hasCallData.type == CallData::Type::JS) [[likely]] {
            cachedHasCall.emplace(globalObject, uncheckedDowncast<JSFunction>(has), 1);
            RETURN_IF_EXCEPTION(scope, { });
        }

        scope.release();
        forEachInSetStorage(vm, globalObject, resultStorageCell, 0, [&](VM&, JSGlobalObject* globalObject, JSValue entryKey) {
            auto scope = DECLARE_THROW_SCOPE(vm);

            JSValue hasResult;
            if (cachedHasCall) [[likely]] {
                hasResult = cachedHasCall->callWithArguments(globalObject, otherValue, entryKey);
                RETURN_IF_EXCEPTION(scope, void());
            } else {
                auto hasArgs = WTF::toArray<EncodedJSValue>({
                    JSValue::encode(entryKey),
                });
                hasResult = call(globalObject, has, hasCallData, otherValue, ArgList { hasArgs.data(), hasArgs.size() });
                RETURN_IF_EXCEPTION(scope, void());
            }

            bool otherHasValue = hasResult.toBoolean(globalObject);
            RETURN_IF_EXCEPTION(scope, void());
            if (otherHasValue) {
                result->remove(globalObject, entryKey);
                RETURN_IF_EXCEPTION(scope, void());
            }
        });
        return JSValue::encode(result);
    }

    CallData keysCallData = JSC::getCallDataInline(keys);
    JSValue keysResult = call(globalObject, keys, keysCallData, otherValue, ArgList { });
    RETURN_IF_EXCEPTION(scope, { });

    JSValue nextMethod = keysResult.get(globalObject, Identifiers::nextAtom());
    RETURN_IF_EXCEPTION(scope, { });
    if (!nextMethod.isCallable()) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "Set.prototype.difference expects other.keys().next to be callable"_s);

    CallData nextCallData = JSC::getCallDataInline(nextMethod);

    std::optional<CachedCall> cachedNextCall;
    if (nextCallData.type == CallData::Type::JS) [[likely]] {
        cachedNextCall.emplace(globalObject, uncheckedDowncast<JSFunction>(nextMethod), 0);
        RETURN_IF_EXCEPTION(scope, { });
    }

    while (true) {
        JSValue nextResult;
        if (cachedNextCall) [[likely]] {
            nextResult = cachedNextCall->callWithArguments(globalObject, keysResult);
            RETURN_IF_EXCEPTION(scope, { });
        } else {
            nextResult = call(globalObject, nextMethod, nextCallData, keysResult, ArgList { });
            RETURN_IF_EXCEPTION(scope, { });
        }

        if (!nextResult.isObject()) [[unlikely]]
            return throwVMTypeError(globalObject, scope, "Iterator result interface is not an object."_s);

        JSValue doneValue = nextResult.get(globalObject, Identifiers::doneAtom());
        RETURN_IF_EXCEPTION(scope, { });

        bool done = doneValue.toBoolean(globalObject);
        RETURN_IF_EXCEPTION(scope, { });
        if (done)
            break;

        JSValue value = nextResult.get(globalObject, Identifiers::valueAtom());
        RETURN_IF_EXCEPTION(scope, { });

        bool resultHasValue = result->has(globalObject, value);
        RETURN_IF_EXCEPTION(scope, { });
        if (resultHasValue) {
            result->remove(globalObject, value);
            RETURN_IF_EXCEPTION(scope, { });
        }
    }

    return JSValue::encode(result);
}

static EncodedJSValue fastSetSymmetricDifference(JSGlobalObject* globalObject, JSSet* thisSet, JSSet* otherSet)
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSSet* result = thisSet->clone(globalObject, vm, globalObject->setStructure());
    RETURN_IF_EXCEPTION(scope, { });

    JSCell* otherStorageCell = otherSet->storageOrSentinel(vm);
    if (otherStorageCell == vm.orderedHashTableSentinel())
        return JSValue::encode(result);

    scope.release();
    forEachInSetStorage(vm, globalObject, otherStorageCell, 0, [&](VM&, JSGlobalObject* globalObject, JSValue entryKey) {
        auto scope = DECLARE_THROW_SCOPE(vm);

        bool thisHasEntry = thisSet->has(globalObject, entryKey);
        RETURN_IF_EXCEPTION(scope, void());

        if (thisHasEntry) {
            result->remove(globalObject, entryKey);
            RETURN_IF_EXCEPTION(scope, void());
        } else {
            result->add(globalObject, entryKey);
            RETURN_IF_EXCEPTION(scope, void());
        }
    });
    return JSValue::encode(result);
}

JSC_DEFINE_HOST_FUNCTION(setProtoFuncSymmetricDifference, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSSet* thisSet = getSet(globalObject, callFrame->thisValue());
    RETURN_IF_EXCEPTION(scope, { });

    JSValue otherValue = callFrame->argument(0);

    if (otherValue.isCell()) [[likely]] {
        if (auto* otherSet = dynamicDowncast<JSSet>(otherValue.asCell())) [[likely]] {
            if (setPrimordialWatchpointIsValid(vm, otherSet)) [[likely]]
                RELEASE_AND_RETURN(scope, fastSetSymmetricDifference(globalObject, thisSet, otherSet));
        }
    }

    getSetSizeAsInt(globalObject, otherValue);
    RETURN_IF_EXCEPTION(scope, { });

    ASSERT(otherValue.isObject());
    JSObject* otherObject = asObject(otherValue);

    JSValue has = otherObject->get(globalObject, Identifiers::hasAtom());
    RETURN_IF_EXCEPTION(scope, { });
    if (!has.isCallable()) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "Set.prototype.symmetricDifference expects other.has to be callable"_s);

    JSValue keys = otherObject->get(globalObject, Identifiers::keysAtom());
    RETURN_IF_EXCEPTION(scope, { });
    if (!keys.isCallable()) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "Set.prototype.symmetricDifference expects other.keys to be callable"_s);

    CallData keysCallData = JSC::getCallDataInline(keys);
    JSValue keysResult = call(globalObject, keys, keysCallData, otherValue, ArgList { });
    RETURN_IF_EXCEPTION(scope, { });

    JSValue nextMethod = keysResult.get(globalObject, Identifiers::nextAtom());
    RETURN_IF_EXCEPTION(scope, { });
    if (!nextMethod.isCallable()) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "Set.prototype.symmetricDifference expects other.keys().next to be callable"_s);

    JSSet* result = thisSet->clone(globalObject, vm, globalObject->setStructure());
    RETURN_IF_EXCEPTION(scope, { });

    CallData nextCallData = JSC::getCallDataInline(nextMethod);

    std::optional<CachedCall> cachedNextCall;
    if (nextCallData.type == CallData::Type::JS) [[likely]] {
        cachedNextCall.emplace(globalObject, uncheckedDowncast<JSFunction>(nextMethod), 0);
        RETURN_IF_EXCEPTION(scope, { });
    }

    while (true) {
        JSValue nextResult;
        if (cachedNextCall) [[likely]] {
            nextResult = cachedNextCall->callWithArguments(globalObject, keysResult);
            RETURN_IF_EXCEPTION(scope, { });
        } else {
            nextResult = call(globalObject, nextMethod, nextCallData, keysResult, ArgList { });
            RETURN_IF_EXCEPTION(scope, { });
        }

        if (!nextResult.isObject()) [[unlikely]]
            return throwVMTypeError(globalObject, scope, "Iterator result interface is not an object."_s);

        JSValue doneValue = nextResult.get(globalObject, Identifiers::doneAtom());
        RETURN_IF_EXCEPTION(scope, { });

        bool done = doneValue.toBoolean(globalObject);
        RETURN_IF_EXCEPTION(scope, { });
        if (done)
            break;

        JSValue value = nextResult.get(globalObject, Identifiers::valueAtom());
        RETURN_IF_EXCEPTION(scope, { });

        bool thisHasValue = thisSet->has(globalObject, value);
        RETURN_IF_EXCEPTION(scope, { });

        if (thisHasValue) {
            result->remove(globalObject, value);
            RETURN_IF_EXCEPTION(scope, { });
        } else {
            result->add(globalObject, value);
            RETURN_IF_EXCEPTION(scope, { });
        }
    }

    return JSValue::encode(result);
}

JSC_DEFINE_HOST_FUNCTION(setProtoFuncIsSubsetOf, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSSet* thisSet = getSet(globalObject, callFrame->thisValue());
    RETURN_IF_EXCEPTION(scope, { });

    JSValue otherValue = callFrame->argument(0);

    if (otherValue.isCell()) [[likely]] {
        if (auto* otherSet = dynamicDowncast<JSSet>(otherValue.asCell())) [[likely]] {
            if (setPrimordialWatchpointIsValid(vm, otherSet)) [[likely]]
                RELEASE_AND_RETURN(scope, fastSetIsSubsetOf(globalObject, thisSet, otherSet));
        }
    }

    uint32_t otherSize = getSetSizeAsInt(globalObject, otherValue);
    RETURN_IF_EXCEPTION(scope, { });

    ASSERT(otherValue.isObject());
    JSObject* otherObject = asObject(otherValue);

    JSValue has = otherObject->get(globalObject, Identifiers::hasAtom());
    RETURN_IF_EXCEPTION(scope, { });
    if (!has.isCallable()) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "Set.prototype.isSubsetOf expects other.has to be callable"_s);

    JSValue keys = otherObject->get(globalObject, Identifiers::keysAtom());
    RETURN_IF_EXCEPTION(scope, { });
    if (!keys.isCallable()) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "Set.prototype.isSubsetOf expects other.keys to be callable"_s);

    if (thisSet->size() > otherSize)
        return JSValue::encode(jsBoolean(false));

    CallData hasCallData = JSC::getCallDataInline(has);
    JSCell* thisStorageCell = thisSet->storageOrSentinel(vm);
    if (thisStorageCell == vm.orderedHashTableSentinel())
        return JSValue::encode(jsBoolean(true));

    std::optional<CachedCall> cachedHasCall;
    if (hasCallData.type == CallData::Type::JS) [[likely]] {
        cachedHasCall.emplace(globalObject, uncheckedDowncast<JSFunction>(has), 1);
        RETURN_IF_EXCEPTION(scope, { });
    }

    scope.release();
    bool isSubset = true;
    forEachInSetStorage(vm, globalObject, thisStorageCell, 0, [&](VM&, JSGlobalObject* globalObject, JSValue entryKey) -> IterationStatus {
        auto scope = DECLARE_THROW_SCOPE(vm);

        JSValue hasResult;
        if (cachedHasCall) [[likely]] {
            hasResult = cachedHasCall->callWithArguments(globalObject, otherValue, entryKey);
            RETURN_IF_EXCEPTION(scope, IterationStatus::Done);
        } else {
            auto args = WTF::toArray<EncodedJSValue>({
                JSValue::encode(entryKey),
            });
            hasResult = call(globalObject, has, hasCallData, otherValue, ArgList { args.data(), args.size() });
            RETURN_IF_EXCEPTION(scope, IterationStatus::Done);
        }

        bool hasResultBool = hasResult.toBoolean(globalObject);
        RETURN_IF_EXCEPTION(scope, IterationStatus::Done);
        if (!hasResultBool) {
            isSubset = false;
            return IterationStatus::Done;
        }
        return IterationStatus::Continue;
    });
    return JSValue::encode(jsBoolean(isSubset));
}

static EncodedJSValue fastSetIsSupersetOf(JSGlobalObject* globalObject, JSSet* thisSet, JSSet* otherSet)
{
    VM& vm = globalObject->vm();

    if (thisSet->size() < otherSet->size())
        return JSValue::encode(jsBoolean(false));

    JSCell* otherStorageCell = otherSet->storageOrSentinel(vm);
    if (otherStorageCell == vm.orderedHashTableSentinel())
        return JSValue::encode(jsBoolean(true));

    bool isSuperset = true;
    forEachInSetStorage(vm, globalObject, otherStorageCell, 0, [&](VM&, JSGlobalObject* globalObject, JSValue entryKey) -> IterationStatus {
        auto scope = DECLARE_THROW_SCOPE(vm);

        bool thisHasEntry = thisSet->has(globalObject, entryKey);
        RETURN_IF_EXCEPTION(scope, IterationStatus::Done);
        if (!thisHasEntry) {
            isSuperset = false;
            return IterationStatus::Done;
        }
        return IterationStatus::Continue;
    });
    return JSValue::encode(jsBoolean(isSuperset));
}

JSC_DEFINE_HOST_FUNCTION(setProtoFuncIsSupersetOf, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSSet* thisSet = getSet(globalObject, callFrame->thisValue());
    RETURN_IF_EXCEPTION(scope, { });

    JSValue otherValue = callFrame->argument(0);

    if (otherValue.isCell()) [[likely]] {
        if (auto* otherSet = dynamicDowncast<JSSet>(otherValue.asCell())) [[likely]] {
            if (setPrimordialWatchpointIsValid(vm, otherSet)) [[likely]]
                RELEASE_AND_RETURN(scope, fastSetIsSupersetOf(globalObject, thisSet, otherSet));
        }
    }

    uint32_t otherSize = getSetSizeAsInt(globalObject, otherValue);
    RETURN_IF_EXCEPTION(scope, { });

    ASSERT(otherValue.isObject());
    JSObject* otherObject = asObject(otherValue);

    JSValue has = otherObject->get(globalObject, Identifiers::hasAtom());
    RETURN_IF_EXCEPTION(scope, { });
    if (!has.isCallable()) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "Set.prototype.isSupersetOf expects other.has to be callable"_s);

    JSValue keys = otherObject->get(globalObject, Identifiers::keysAtom());
    RETURN_IF_EXCEPTION(scope, { });
    if (!keys.isCallable()) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "Set.prototype.isSupersetOf expects other.keys to be callable"_s);

    if (thisSet->size() < otherSize)
        return JSValue::encode(jsBoolean(false));

    CallData keysCallData = JSC::getCallDataInline(keys);
    JSValue keysResult = call(globalObject, keys, keysCallData, otherValue, ArgList { });
    RETURN_IF_EXCEPTION(scope, { });

    JSValue nextMethod = keysResult.get(globalObject, Identifiers::nextAtom());
    RETURN_IF_EXCEPTION(scope, { });
    if (!nextMethod.isCallable()) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "Set.prototype.isSupersetOf expects other.keys().next to be callable"_s);

    CallData nextCallData = JSC::getCallDataInline(nextMethod);

    std::optional<CachedCall> cachedNextCall;
    if (nextCallData.type == CallData::Type::JS) [[likely]] {
        cachedNextCall.emplace(globalObject, uncheckedDowncast<JSFunction>(nextMethod), 0);
        RETURN_IF_EXCEPTION(scope, { });
    }

    while (true) {
        JSValue nextResult;
        if (cachedNextCall) [[likely]] {
            nextResult = cachedNextCall->callWithArguments(globalObject, keysResult);
            RETURN_IF_EXCEPTION(scope, { });
        } else {
            nextResult = call(globalObject, nextMethod, nextCallData, keysResult, ArgList { });
            RETURN_IF_EXCEPTION(scope, { });
        }

        if (!nextResult.isObject()) [[unlikely]]
            return throwVMTypeError(globalObject, scope, "Iterator result interface is not an object."_s);

        JSValue doneValue = nextResult.get(globalObject, Identifiers::doneAtom());
        RETURN_IF_EXCEPTION(scope, { });

        bool done = doneValue.toBoolean(globalObject);
        RETURN_IF_EXCEPTION(scope, { });
        if (done)
            break;

        JSValue value = nextResult.get(globalObject, Identifiers::valueAtom());
        RETURN_IF_EXCEPTION(scope, { });

        bool thisHasValue = thisSet->has(globalObject, value);
        RETURN_IF_EXCEPTION(scope, { });
        if (!thisHasValue) {
            scope.release();
            iteratorClose(globalObject, keysResult);
            return JSValue::encode(jsBoolean(false));
        }
    }

    return JSValue::encode(jsBoolean(true));
}

static EncodedJSValue fastSetIsDisjointFrom(JSGlobalObject* globalObject, JSSet* thisSet, JSSet* otherSet)
{
    VM& vm = globalObject->vm();

    JSSet* smallerSet = otherSet;
    JSSet* largerSet = thisSet;
    if (thisSet->size() <= otherSet->size()) {
        smallerSet = thisSet;
        largerSet = otherSet;
    }

    JSCell* smallerStorageCell = smallerSet->storageOrSentinel(vm);
    if (smallerStorageCell == vm.orderedHashTableSentinel())
        return JSValue::encode(jsBoolean(true));

    bool isDisjoint = true;
    forEachInSetStorage(vm, globalObject, smallerStorageCell, 0, [&](VM&, JSGlobalObject* globalObject, JSValue entryKey) -> IterationStatus {
        auto scope = DECLARE_THROW_SCOPE(vm);

        bool largerHasEntry = largerSet->has(globalObject, entryKey);
        RETURN_IF_EXCEPTION(scope, IterationStatus::Done);
        if (largerHasEntry) {
            isDisjoint = false;
            return IterationStatus::Done;
        }
        return IterationStatus::Continue;
    });
    return JSValue::encode(jsBoolean(isDisjoint));
}

JSC_DEFINE_HOST_FUNCTION(setProtoFuncIsDisjointFrom, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSSet* thisSet = getSet(globalObject, callFrame->thisValue());
    RETURN_IF_EXCEPTION(scope, { });

    JSValue otherValue = callFrame->argument(0);

    if (otherValue.isCell()) [[likely]] {
        if (auto* otherSet = dynamicDowncast<JSSet>(otherValue.asCell())) [[likely]] {
            if (setPrimordialWatchpointIsValid(vm, otherSet)) [[likely]]
                RELEASE_AND_RETURN(scope, fastSetIsDisjointFrom(globalObject, thisSet, otherSet));
        }
    }

    uint32_t otherSize = getSetSizeAsInt(globalObject, otherValue);
    RETURN_IF_EXCEPTION(scope, { });

    ASSERT(otherValue.isObject());
    JSObject* otherObject = asObject(otherValue);

    JSValue has = otherObject->get(globalObject, Identifiers::hasAtom());
    RETURN_IF_EXCEPTION(scope, { });
    if (!has.isCallable()) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "Set.prototype.isDisjointFrom expects other.has to be callable"_s);

    JSValue keys = otherObject->get(globalObject, Identifiers::keysAtom());
    RETURN_IF_EXCEPTION(scope, { });
    if (!keys.isCallable()) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "Set.prototype.isDisjointFrom expects other.keys to be callable"_s);

    if (thisSet->size() <= otherSize) {
        JSCell* thisStorageCell = thisSet->storageOrSentinel(vm);
        if (thisStorageCell == vm.orderedHashTableSentinel())
            return JSValue::encode(jsBoolean(true));

        CallData hasCallData = JSC::getCallDataInline(has);
        std::optional<CachedCall> cachedHasCall;
        if (hasCallData.type == CallData::Type::JS) [[likely]] {
            cachedHasCall.emplace(globalObject, uncheckedDowncast<JSFunction>(has), 1);
            RETURN_IF_EXCEPTION(scope, { });
        }

        scope.release();
        bool isDisjoint = true;
        forEachInSetStorage(vm, globalObject, thisStorageCell, 0, [&](VM&, JSGlobalObject* globalObject, JSValue entryKey) -> IterationStatus {
            auto scope = DECLARE_THROW_SCOPE(vm);

            JSValue hasResult;
            if (cachedHasCall) [[likely]] {
                hasResult = cachedHasCall->callWithArguments(globalObject, otherValue, entryKey);
                RETURN_IF_EXCEPTION(scope, IterationStatus::Done);
            } else {
                auto hasArgs = WTF::toArray<EncodedJSValue>({
                    JSValue::encode(entryKey),
                });
                hasResult = call(globalObject, has, hasCallData, otherValue, ArgList { hasArgs.data(), hasArgs.size() });
                RETURN_IF_EXCEPTION(scope, IterationStatus::Done);
            }

            bool otherHasValue = hasResult.toBoolean(globalObject);
            RETURN_IF_EXCEPTION(scope, IterationStatus::Done);
            if (otherHasValue) {
                isDisjoint = false;
                return IterationStatus::Done;
            }
            return IterationStatus::Continue;
        });
        return JSValue::encode(jsBoolean(isDisjoint));
    }

    CallData keysCallData = JSC::getCallDataInline(keys);
    JSValue keysResult = call(globalObject, keys, keysCallData, otherValue, ArgList { });
    RETURN_IF_EXCEPTION(scope, { });

    JSValue nextMethod = keysResult.get(globalObject, Identifiers::nextAtom());
    RETURN_IF_EXCEPTION(scope, { });
    if (!nextMethod.isCallable()) [[unlikely]]
        return throwVMTypeError(globalObject, scope, "Set.prototype.isDisjointFrom expects other.keys().next to be callable"_s);

    CallData nextCallData = JSC::getCallDataInline(nextMethod);

    std::optional<CachedCall> cachedNextCall;
    if (nextCallData.type == CallData::Type::JS) [[likely]] {
        cachedNextCall.emplace(globalObject, uncheckedDowncast<JSFunction>(nextMethod), 0);
        RETURN_IF_EXCEPTION(scope, { });
    }

    while (true) {
        JSValue nextResult;
        if (cachedNextCall) [[likely]] {
            nextResult = cachedNextCall->callWithArguments(globalObject, keysResult);
            RETURN_IF_EXCEPTION(scope, { });
        } else {
            nextResult = call(globalObject, nextMethod, nextCallData, keysResult, ArgList { });
            RETURN_IF_EXCEPTION(scope, { });
        }

        if (!nextResult.isObject()) [[unlikely]]
            return throwVMTypeError(globalObject, scope, "Iterator result interface is not an object."_s);

        JSValue doneValue = nextResult.get(globalObject, Identifiers::doneAtom());
        RETURN_IF_EXCEPTION(scope, { });

        bool done = doneValue.toBoolean(globalObject);
        RETURN_IF_EXCEPTION(scope, { });
        if (done)
            break;

        JSValue value = nextResult.get(globalObject, Identifiers::valueAtom());
        RETURN_IF_EXCEPTION(scope, { });

        bool thisHasValue = thisSet->has(globalObject, value);
        RETURN_IF_EXCEPTION(scope, { });
        if (thisHasValue) {
            scope.release();
            iteratorClose(globalObject, keysResult);
            return JSValue::encode(jsBoolean(false));
        }
    }

    return JSValue::encode(jsBoolean(true));
}

inline JSValue createSetIteratorObject(JSGlobalObject* globalObject, CallFrame* callFrame, IterationKind kind)
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    JSValue thisValue = callFrame->thisValue();
    JSSet* set = getSet(globalObject, thisValue);
    RETURN_IF_EXCEPTION(scope, jsUndefined());

    RELEASE_AND_RETURN(scope, JSSetIterator::create(vm, globalObject->setIteratorStructure(), set, kind));
}

JSC_DEFINE_COMPILE_TIME_HOST_FUNCTION(setProtoFuncValues, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(createSetIteratorObject(globalObject, callFrame, IterationKind::Values));
}

JSC_DEFINE_HOST_FUNCTION(setProtoFuncEntries, (JSGlobalObject* globalObject, CallFrame* callFrame))
{
    return JSValue::encode(createSetIteratorObject(globalObject, callFrame, IterationKind::Entries));
}

}
