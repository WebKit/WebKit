/*
 * Copyright (C) 2015 Yusuke Suzuki <utatane.tea@gmail.com>.
 * Copyright (C) 2016-2023 Apple Inc. All rights reserved.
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
#include "BytecodeIntrinsicRegistry.h"

#include "AbstractModuleRecord.h"
#include "BuiltinNames.h"
#include "BytecodeGenerator.h"
#include "GlobalObjectMethodTable.h"
#include "IdentifierInlines.h"
#include "IterationKind.h"
#include "JSArrayIterator.h"
#include "JSAsyncDisposableStack.h"
#include "JSAsyncFromSyncIterator.h"
#include "JSAsyncGenerator.h"
#include "JSDisposableStack.h"
#include "JSGenerator.h"
#include "JSGlobalObject.h"
#include "JSIteratorHelper.h"
#include "JSMapIterator.h"
#include "JSModuleLoader.h"
#include "JSPromise.h"
#include "JSSetIterator.h"
#include "JSStringIterator.h"
#include "JSWrapForValidIterator.h"
#include "LinkTimeConstant.h"
#include "Microtask.h"
#include "Nodes.h"
#include <wtf/NeverDestroyed.h>
#include <wtf/TZoneMallocInlines.h>

namespace JSC {

WTF_MAKE_TZONE_ALLOCATED_IMPL(BytecodeIntrinsicRegistry);

#define INITIALIZE_BYTECODE_INTRINSIC_NAMES_TO_SET(name) m_bytecodeIntrinsicMap.add(BuiltinNames::singleton().name##PrivateName().impl(), Entry(&BytecodeIntrinsicNode::emit_intrinsic_##name));
#define INITIALIZE_BYTECODE_INTRINSIC_NAMES_TO_SET_FOR_LINK_TIME_CONSTANT(name, code) m_bytecodeIntrinsicMap.add(BuiltinNames::singleton().name##PrivateName().impl(), JSC::LinkTimeConstant::name);

BytecodeIntrinsicRegistry::BytecodeIntrinsicRegistry()
    : m_bytecodeIntrinsicMap()
{
    JSC_COMMON_BYTECODE_INTRINSIC_FUNCTIONS_EACH_NAME(INITIALIZE_BYTECODE_INTRINSIC_NAMES_TO_SET)
    JSC_COMMON_BYTECODE_INTRINSIC_CONSTANTS_EACH_NAME(INITIALIZE_BYTECODE_INTRINSIC_NAMES_TO_SET)
    JSC_FOREACH_LINK_TIME_CONSTANTS(INITIALIZE_BYTECODE_INTRINSIC_NAMES_TO_SET_FOR_LINK_TIME_CONSTANT)

    m_undefined = jsUndefined();
    m_Infinity = jsDoubleNumber(std::numeric_limits<double>::infinity());
    m_iterationKindKey = jsNumber(static_cast<unsigned>(IterationKind::Keys));
    m_iterationKindValue = jsNumber(static_cast<unsigned>(IterationKind::Values));
    m_iterationKindEntries = jsNumber(static_cast<unsigned>(IterationKind::Entries));
    m_MAX_ARRAY_INDEX = jsNumber(MAX_ARRAY_INDEX);
    m_MAX_STRING_LENGTH = jsNumber(JSString::MaxLength);
    m_MAX_SAFE_INTEGER = jsDoubleNumber(maxSafeInteger());
    m_ModuleFetch = jsNumber(static_cast<unsigned>(JSModuleLoader::Status::Fetch));
    m_ModuleInstantiate = jsNumber(static_cast<unsigned>(JSModuleLoader::Status::Instantiate));
    m_ModuleSatisfy = jsNumber(static_cast<unsigned>(JSModuleLoader::Status::Satisfy));
    m_ModuleLink = jsNumber(static_cast<unsigned>(JSModuleLoader::Status::Link));
    m_ModuleReady = jsNumber(static_cast<unsigned>(JSModuleLoader::Status::Ready));
    m_generatorFieldState = jsNumber(static_cast<unsigned>(JSGenerator::Field::State));
    m_generatorFieldNext = jsNumber(static_cast<unsigned>(JSGenerator::Field::Next));
    m_generatorFieldThis = jsNumber(static_cast<unsigned>(JSGenerator::Field::This));
    m_GeneratorResumeModeNormal = jsNumber(static_cast<int32_t>(JSGenerator::ResumeMode::NormalMode));
    m_GeneratorResumeModeReturn = jsNumber(static_cast<int32_t>(JSGenerator::ResumeMode::ReturnMode));
    m_GeneratorStateCompleted = jsNumber(static_cast<int32_t>(JSGenerator::State::Completed));
    m_GeneratorStateExecuting = jsNumber(static_cast<int32_t>(JSGenerator::State::Executing));
    m_GeneratorStateInit = jsNumber(static_cast<int32_t>(JSGenerator::State::Init));
    m_arrayIteratorFieldIteratedObject = jsNumber(static_cast<int32_t>(JSArrayIterator::Field::IteratedObject));
    m_arrayIteratorFieldIndex = jsNumber(static_cast<int32_t>(JSArrayIterator::Field::Index));
    m_arrayIteratorFieldKind = jsNumber(static_cast<int32_t>(JSArrayIterator::Field::Kind));

    m_wrapForValidIteratorFieldIteratedIterator = jsNumber(static_cast<int32_t>(JSWrapForValidIterator::Field::IteratedIterator));
    m_wrapForValidIteratorFieldIteratedNextMethod = jsNumber(static_cast<int32_t>(JSWrapForValidIterator::Field::IteratedNextMethod));
    m_iteratorHelperFieldGenerator = jsNumber(static_cast<int32_t>(JSIteratorHelper::Field::Generator));
    m_iteratorHelperFieldUnderlyingIterator = jsNumber(static_cast<int32_t>(JSIteratorHelper::Field::UnderlyingIterator));
    m_disposableStackFieldState = jsNumber(static_cast<int32_t>(JSDisposableStack::Field::State));
    m_disposableStackFieldCapability = jsNumber(static_cast<int32_t>(JSDisposableStack::Field::Capability));
    m_DisposableStackStatePending = jsNumber(static_cast<int32_t>(JSDisposableStack::State::Pending));
    m_DisposableStackStateDisposed = jsNumber(static_cast<int32_t>(JSDisposableStack::State::Disposed));
    m_asyncDisposableStackFieldState = jsNumber(static_cast<int32_t>(JSAsyncDisposableStack::Field::State));
    m_asyncDisposableStackFieldCapability = jsNumber(static_cast<int32_t>(JSAsyncDisposableStack::Field::Capability));
    m_AsyncDisposableStackStatePending = jsNumber(static_cast<int32_t>(JSAsyncDisposableStack::State::Pending));
    m_AsyncDisposableStackStateDisposed = jsNumber(static_cast<int32_t>(JSAsyncDisposableStack::State::Disposed));
    m_InternalMicrotaskAsyncFromSyncIteratorContinue = jsNumber(static_cast<int32_t>(InternalMicrotask::AsyncFromSyncIteratorContinue));
    m_InternalMicrotaskAsyncFromSyncIteratorDone = jsNumber(static_cast<int32_t>(InternalMicrotask::AsyncFromSyncIteratorDone));
}

const BytecodeIntrinsicRegistry& BytecodeIntrinsicRegistry::singleton()
{
    static NeverDestroyed<const BytecodeIntrinsicRegistry> registry;
    return registry;
}

std::optional<BytecodeIntrinsicRegistry::Entry> BytecodeIntrinsicRegistry::lookup(UniquedStringImpl* uid) const
{
    if (!uid->isSymbol() || !static_cast<const SymbolImpl*>(uid)->isPrivate())
        return std::nullopt;
    auto iterator = m_bytecodeIntrinsicMap.find(uid);
    if (iterator == m_bytecodeIntrinsicMap.end())
        return std::nullopt;
    return iterator->value;
}

#define JSC_DECLARE_BYTECODE_INTRINSIC_CONSTANT_GENERATORS(name) \
    JSValue BytecodeIntrinsicRegistry::name##Value(BytecodeGenerator&) const \
    { \
        return m_##name; \
    }
    JSC_COMMON_BYTECODE_INTRINSIC_CONSTANTS_SIMPLE_EACH_NAME(JSC_DECLARE_BYTECODE_INTRINSIC_CONSTANT_GENERATORS)
#undef JSC_DECLARE_BYTECODE_INTRINSIC_CONSTANT_GENERATORS

JSValue BytecodeIntrinsicRegistry::orderedHashTableSentinelValue(BytecodeGenerator& generator) const
{
    return generator.vm().orderedHashTableSentinel();
}

} // namespace JSC

