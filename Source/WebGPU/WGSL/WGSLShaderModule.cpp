/*
 * Copyright (c) 2024 Apple Inc. All rights reserved.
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
#include "WGSLShaderModule.h"

#include "AST.h"
#include "ConstantFunctions.h"
#include "WGSL.h"
#include <mutex>
#include <wtf/Borrow.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/TZoneMallocInlines.h>

namespace WGSL {

WTF_MAKE_TZONE_ALLOCATED_IMPL(ShaderModule);

static AST::Function& sharedSwiftPlaceholderFunction()
{
    static LazyNeverDestroyed<AST::Builder> s_builder;
    static AST::Function* s_dummyFunction = nullptr;
    static std::once_flag s_once;
    std::call_once(s_once, [] {
        s_builder.construct();
        auto& dummyBody = s_builder.get().construct<AST::CompoundStatement>(SourceSpan::empty(), AST::Attribute::List { }, AST::Statement::List { });
        s_dummyFunction = &s_builder.get().construct<AST::Function>(
            SourceSpan::empty(),
            AST::Identifier::make("__swift_placeholder"_s),
            AST::Parameter::List { },
            nullptr,
            dummyBody,
            AST::Attribute::List { },
            AST::Attribute::List { }
        );
    });
    return *s_dummyFunction;
}

void ShaderModule::attachSwiftModule(void* swiftModule, Vector<SwiftEntryPointStaticMetadata>&& entryPoints)
{
    m_swiftModule = SwiftModuleHandle(swiftModule);
    m_swiftEntryPointMetadata = WTF::move(entryPoints);

    CallGraph callGraph;
    if (!m_swiftEntryPointMetadata.isEmpty()) {
        auto& dummyFunction = sharedSwiftPlaceholderFunction();
        callGraph.m_entrypoints.reserveInitialCapacity(m_swiftEntryPointMetadata.size());
        for (const auto& ep : borrow(m_swiftEntryPointMetadata))
            callGraph.m_entrypoints.append(CallGraph::EntryPoint { dummyFunction, ep.stage, ep.originalName.impl() });
    }
    m_callGraph = WTF::move(callGraph);
}

Result<ConstantValue> ShaderModule::ensureOverrideValue(const AST::Expression& expression, const HashMap<RefPtr<StringImpl>, ConstantValue>& overrideValues) const
{
    auto maybeValue = evaluate(*this, expression, overrideValues);
    if (!maybeValue)
        return makeUnexpected(Error("Failed to evaluate override value"_s, expression.span()));
    return { *maybeValue };
}

std::optional<Error> ShaderModule::validateOverrides(const PrepareResult& prepareResult, HashMap<RefPtr<StringImpl>, ConstantValue>& overrideValues)
{
    for (auto* variable : borrow(m_overrides)) {
        RefPtr<StringImpl> name = variable->id().has_value() ? String::number(*variable->id()).releaseImpl() : RefPtr<StringImpl> { variable->originalName().id() };
        auto userDefinedValue = overrideValues.find(name);
        if (userDefinedValue != overrideValues.end()) {
            auto value = userDefinedValue->value;
            overrideValues.remove(name);
            overrideValues.add(variable->name().id(), value);
            continue;
        }

        bool isUsed = false;
        for (const auto& [_, entryPoint] : prepareResult.entryPoints) {
            if (entryPoint.specializationConstants.contains(name)) {
                isUsed = true;
                break;
            }
        }

        if (!isUsed)
            continue;

        auto* initializer = variable->maybeInitializer();
        if (!initializer) {
            if (isUsed)
                return { Error(makeString("override "_s, variable->originalName(), " is used in shader but not provided"_s).releaseImpl(), variable->span()) };
            continue;
        }

        auto maybeValue = ensureOverrideValue(*initializer, overrideValues);
        if (!maybeValue)
            return maybeValue.error();

        overrideValues.add(variable->name().id(), *maybeValue);
    }

    for (const auto& validator : borrow(m_overrideValidations)) {
        if (auto maybeError = validator(overrideValues))
            return maybeError;
    }

    return std::nullopt;
}

bool ShaderModule::containsOverride(StringImpl* key) const
{
#if ENABLE(WEBGPU_SWIFT)
    if (m_swiftModule)
        return SwiftBridge::containsOverride(m_swiftModule.get(), key);
#endif
    for (auto* variable : borrow(m_overrides)) {
        RefPtr<StringImpl> name = variable->id().has_value() ? String::number(*variable->id()).releaseImpl() : RefPtr<StringImpl> { variable->originalName().id() };
        if (equal(name, key))
            return true;
    }
    return false;
}

static const HashMap<RefPtr<StringImpl>, OverloadedDeclaration>& sharedOverloadedOperations()
{
    static LazyNeverDestroyed<HashMap<RefPtr<StringImpl>, OverloadedDeclaration>> s_overloadedOperations;
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [] {
        HashMap<RefPtr<StringImpl>, OverloadedDeclaration> m_overloadedOperations;
        // This file contains the overloads generated from `TypeDeclarations.rb`
        #include "TypeOverloads.h" // NOLINT
        auto& builtinTypes = TypeStore::sharedBuiltinTypes();
        for (auto& entry : m_overloadedOperations) {
            (void)hash(entry.key);
            entry.value.overloads = entry.value.buildOverloads(builtinTypes);
        }
        s_overloadedOperations.construct(WTF::move(m_overloadedOperations));
    });
    return s_overloadedOperations.get();
}

const OverloadedDeclaration* ShaderModule::lookupOverload(StringImpl* name) const
{
    const auto& operations = sharedOverloadedOperations();
    auto it = operations.find(name);
    if (it == operations.end())
        return nullptr;
    return &it->value;
}

const Vector<OverloadCandidate>& ShaderModule::overloadCandidates(const OverloadedDeclaration& declaration) const
{
    return declaration.overloads;
}

std::optional<Error> ShaderModule::validateBufferViewBounds(const BufferViewCheck& check, std::optional<uint64_t> bufferSize, std::optional<int64_t> rawOffset, std::optional<int64_t> rawSize)
{
    if (check.minBytes > std::numeric_limits<uint32_t>::max()) [[unlikely]]
        return Error("buffer view minimum type size overflows u32"_s, check.span);

    if (bufferSize && *bufferSize < check.minBytes) [[unlikely]]
        return Error(makeString("buffer size ("_s, *bufferSize, ") is smaller than minimum view size ("_s, check.minBytes, ')').releaseImpl(), check.span);

    std::optional<uint64_t> validatedOffset;
    if (rawOffset) {
        if (*rawOffset < 0 || *rawOffset > std::numeric_limits<uint32_t>::max()) [[unlikely]]
            return Error(makeString("buffer view offset ("_s, *rawOffset, ") is out of range"_s).releaseImpl(), check.span);
        uint64_t uOffset = static_cast<uint64_t>(*rawOffset);
        if (uOffset % check.requiredAlign) [[unlikely]]
            return Error(makeString("buffer view offset ("_s, uOffset, ") must be a multiple of "_s, check.requiredAlign).releaseImpl(), check.span);
        if (uOffset + check.minBytes > std::numeric_limits<uint32_t>::max()) [[unlikely]]
            return Error("buffer view offset + type size overflows u32"_s, check.span);
        if (bufferSize && uOffset + check.minBytes > *bufferSize) [[unlikely]]
            return Error("buffer view offset + type size exceeds buffer size"_s, check.span);
        validatedOffset = uOffset;
    }

    if (check.isArrayView && rawSize) {
        if (*rawSize < static_cast<int64_t>(check.minBytes) || *rawSize > std::numeric_limits<uint32_t>::max()) [[unlikely]]
            return Error(makeString("bufferArrayView size ("_s, *rawSize, ") is out of range"_s).releaseImpl(), check.span);
        uint64_t uSize = static_cast<uint64_t>(*rawSize);
        if ((uSize - check.arrayOffset) % check.arrayStride) [[unlikely]]
            return Error(makeString("bufferArrayView trailing array byte size must be a multiple of stride ("_s, check.arrayStride, ')').releaseImpl(), check.span);
        if (bufferSize && uSize > *bufferSize) [[unlikely]]
            return Error("bufferArrayView size exceeds buffer size"_s, check.span);
        if (validatedOffset) {
            if (*validatedOffset + uSize > std::numeric_limits<uint32_t>::max()) [[unlikely]]
                return Error("bufferArrayView offset + size overflows u32"_s, check.span);
            if (bufferSize && *validatedOffset + uSize > *bufferSize) [[unlikely]]
                return Error("bufferArrayView offset + size exceeds buffer size"_s, check.span);
        }
    }

    return std::nullopt;
}

size_t ShaderModule::memoryFootprint() const
{
#if ENABLE(WEBGPU_SWIFT)
    if (m_swiftModule)
        return sizeof(ShaderModule) + SwiftBridge::memoryFootprint(m_swiftModule.get());
#endif
    size_t total = sizeof(ShaderModule);
    total += m_astBuilder.memoryFootprint();
    total += m_types.memoryFootprint();
    total += m_declarations.capacity() * sizeof(void*);
    total += m_directives.capacity() * sizeof(void*);
    total += m_overrideValidations.capacity() * sizeof(OverrideValidator);
    total += m_overrides.capacity() * sizeof(AST::Variable*);
    total += m_pipelineOverrideIds.capacity() * sizeof(uint32_t);
    if (m_callGraph)
        total += m_callGraph->entrypoints().capacity() * sizeof(CallGraph::EntryPoint);
    return total;
}

} // namespace WGSL
