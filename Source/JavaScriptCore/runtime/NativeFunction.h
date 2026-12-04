/*
 * Copyright (C) 2018-2022 Apple Inc. All rights reserved.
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

#include <JavaScriptCore/CompileTimeHostFunctionList.h>
#include <JavaScriptCore/ImplementationVisibility.h>
#include <JavaScriptCore/Intrinsic.h>
#include <JavaScriptCore/JSCPtrTag.h>
#include <array>
#include <wtf/FunctionPtr.h>
#include <wtf/Hasher.h>
#include <wtf/text/ASCIILiteral.h>

namespace JSC {

class CallFrame;
class JSGlobalObject;

typedef int64_t EncodedJSValue;

using NativeFunction = FunctionPtr<CFunctionPtrTag, EncodedJSValue(JSGlobalObject*, CallFrame*), FunctionAttributes::JSCHostCall>;
using TaggedNativeFunction = FunctionPtr<HostFunctionPtrTag, EncodedJSValue(JSGlobalObject*, CallFrame*), FunctionAttributes::JSCHostCall>;

static_assert(sizeof(NativeFunction) == sizeof(void*));
static_assert(sizeof(TaggedNativeFunction) == sizeof(void*));

static inline TaggedNativeFunction toTagged(NativeFunction function)
{
    return function.retagged<HostFunctionPtrTag>();
}

using RawNativeFunction = NativeFunction::Ptr;

// Everything a CompileTimeHostFunction's NativeExecutable is made from, other than the function pointers that live in the
// CompileTimeHostFunction itself. The name is an offset into the registry's names, so that this table needs no
// relocations and stays in read-only memory shared between processes.
struct CompileTimeHostFunctionInfo {
    uint16_t nameOffset;
    uint8_t length;
    Intrinsic intrinsic;
    ImplementationVisibility implementationVisibility;
};

// A list of CompileTimeHostFunctions, made with JSC_DEFINE_COMPILE_TIME_HOST_FUNCTION_REGISTRY. JSC has one, and an
// embedder may have one more. Each VM caches the NativeExecutables of a registry's functions in an array indexed by ID.
enum class CompileTimeHostFunctionRegistryIndex : uint8_t { JavaScriptCore, Embedder, NumberOfRegistries };
static constexpr unsigned numberOfCompileTimeHostFunctionRegistries = static_cast<unsigned>(CompileTimeHostFunctionRegistryIndex::NumberOfRegistries);

struct CompileTimeHostFunctionRegistry {
    const CompileTimeHostFunctionInfo* infos;
    const char* names; // Every name, each followed by a NUL.
    uint32_t count;
    CompileTimeHostFunctionRegistryIndex index;
};

// Makes the ID enum, the names, the infos, and the registry for a list in the form of JSC_FOR_EACH_COMPILE_TIME_HOST_FUNCTION:
// macro(function, name, length, intrinsic, implementation visibility).
#define JSC_DEFINE_COMPILE_TIME_HOST_FUNCTION_REGISTRY(registryName, idEnumName, forEachFunction, registryIndex) \
    enum class idEnumName : uint16_t { \
        forEachFunction(JSC_DECLARE_COMPILE_TIME_HOST_FUNCTION_ID) \
    }; \
    inline constexpr char registryName##Names[] = forEachFunction(JSC_COMPILE_TIME_HOST_FUNCTION_NAME); \
    inline constexpr auto registryName##Infos = [] consteval { \
        struct Entry { \
            uint8_t length; \
            JSC::Intrinsic intrinsic; \
            JSC::ImplementationVisibility implementationVisibility; \
        }; \
        constexpr auto entries = WTF::toArray<Entry>({ \
            forEachFunction(JSC_COMPILE_TIME_HOST_FUNCTION_ENTRY) \
        }); \
        static_assert(sizeof(registryName##Names) <= std::numeric_limits<uint16_t>::max()); \
        static_assert(entries.size() <= std::numeric_limits<std::underlying_type_t<idEnumName>>::max()); \
        std::array<JSC::CompileTimeHostFunctionInfo, entries.size()> infos { }; \
        constexpr std::span<const char> names { registryName##Names }; \
        unsigned nameOffset = 0; \
        for (size_t i = 0; i < entries.size(); ++i) { \
            infos[i] = { static_cast<uint16_t>(nameOffset), entries[i].length, entries[i].intrinsic, entries[i].implementationVisibility }; \
            while (names[nameOffset]) \
                ++nameOffset; \
            ++nameOffset; \
        } \
        return infos; \
    }(); \
    inline constexpr JSC::CompileTimeHostFunctionRegistry registryName { registryName##Infos.data(), registryName##Names, static_cast<uint32_t>(registryName##Infos.size()), registryIndex };

#define JSC_DECLARE_COMPILE_TIME_HOST_FUNCTION_ID(functionName, name, length, intrinsic, implementationVisibility) functionName,
#define JSC_COMPILE_TIME_HOST_FUNCTION_NAME(functionName, name, length, intrinsic, implementationVisibility) name "\0"
#define JSC_COMPILE_TIME_HOST_FUNCTION_ENTRY(functionName, name, length, intrinsic, implementationVisibility) \
    { length, JSC::intrinsic, JSC::ImplementationVisibility::implementationVisibility },

JSC_DEFINE_COMPILE_TIME_HOST_FUNCTION_REGISTRY(compileTimeHostFunctionRegistry, CompileTimeHostFunctionID, JSC_FOR_EACH_COMPILE_TIME_HOST_FUNCTION, CompileTimeHostFunctionRegistryIndex::JavaScriptCore)

static constexpr unsigned numberOfCompileTimeHostFunctions = compileTimeHostFunctionRegistry.count;

// A host function declared with JSC_DECLARE_COMPILE_TIME_HOST_FUNCTION. Its NativeExecutable is made only from its
// entry in its registry's list and its declaration, and each VM caches it in the slot for its ID instead of in the table
// keyed by runtime function pointers. It deliberately does not convert to NativeFunction, so it can never end up in that
// table.
class CompileTimeHostFunction {
public:
    consteval CompileTimeHostFunction(RawNativeFunction function, const CompileTimeHostFunctionRegistry* registry, unsigned id, RawNativeFunction constructor = nullptr)
        : m_function(function)
        , m_constructor(constructor)
        , m_registry(registry)
        , m_id(static_cast<uint16_t>(id))
    {
        if (id >= registry->count)
            compileTimeHostFunctionIDIsOutOfRange();
    }

    TaggedNativeFunction taggedFunction() const { return toTagged(NativeFunction(m_function)); }
    // Null means callHostFunctionAsConstructor.
    RawNativeFunction constructor() const { return m_constructor; }
    constexpr const CompileTimeHostFunctionRegistry& registry() const { return *m_registry; }
    constexpr unsigned id() const { return m_id; }
    constexpr const CompileTimeHostFunctionInfo& info() const { return m_registry->infos[m_id]; }
    constexpr const char* nameCharacters() const { return m_registry->names + info().nameOffset; }
    ASCIILiteral name() const { return ASCIILiteral::fromLiteralUnsafe(nameCharacters()); }

    // Comparing against a runtime function pointer, e.g. to take a fast path, is fine.
    friend bool operator==(TaggedNativeFunction other, CompileTimeHostFunction function) { return other == function.taggedFunction(); }

private:
    static void compileTimeHostFunctionIDIsOutOfRange();

    RawNativeFunction m_function;
    RawNativeFunction m_constructor;
    const CompileTimeHostFunctionRegistry* m_registry;
    uint16_t m_id;
};

// This is what keeps CompileTimeHostFunctions out of the table keyed by runtime function pointers.
static_assert(!std::is_convertible_v<CompileTimeHostFunction, NativeFunction>);
static_assert(!std::is_convertible_v<CompileTimeHostFunction, TaggedNativeFunction>);

// Which of a static hash table entry's functions to get: see VM::getHostFunction.
enum class StaticHostFunctionKind : uint8_t { Function, Getter, Setter };

} // namespace JSC

namespace WTF {

inline void add(Hasher& hasher, JSC::NativeFunction key)
{
    add(hasher, key.taggedPtr());
}

inline void add(Hasher& hasher, JSC::TaggedNativeFunction key)
{
    add(hasher, key.taggedPtr());
}

} // namespace WTF

// Use these instead of JSC_DECLARE_HOST_FUNCTION / JSC_DEFINE_HOST_FUNCTION to make a host function a
// CompileTimeHostFunction. The function must also be listed in JSC_FOR_EACH_COMPILE_TIME_HOST_FUNCTION. An embedder
// uses the _IN_REGISTRY forms with its own registry and ID enum.
#define JSC_DECLARE_COMPILE_TIME_HOST_FUNCTION_IN_REGISTRY(registry, idEnum, functionName) \
    JSC_DECLARE_HOST_FUNCTION(functionName##CompileTimeImpl); \
    inline constexpr JSC::CompileTimeHostFunction functionName { functionName##CompileTimeImpl, &registry, static_cast<unsigned>(idEnum::functionName) }
#define JSC_DECLARE_COMPILE_TIME_HOST_FUNCTION(functionName) \
    JSC_DECLARE_COMPILE_TIME_HOST_FUNCTION_IN_REGISTRY(JSC::compileTimeHostFunctionRegistry, JSC::CompileTimeHostFunctionID, functionName)
#define JSC_DEFINE_COMPILE_TIME_HOST_FUNCTION(functionName, parameters) \
    JSC_DEFINE_HOST_FUNCTION(functionName##CompileTimeImpl, parameters)
#define JSC_DECLARE_COMPILE_TIME_HOST_FUNCTION_WITH_CONSTRUCTOR(functionName, constructorName) \
    JSC_DECLARE_HOST_FUNCTION(functionName##CompileTimeImpl); \
    inline constexpr JSC::CompileTimeHostFunction functionName { functionName##CompileTimeImpl, &JSC::compileTimeHostFunctionRegistry, static_cast<unsigned>(JSC::CompileTimeHostFunctionID::functionName), constructorName }
// A CompileTimeHostFunction for a host function declared with JSC_DECLARE_HOST_FUNCTION: one that is also an entry of a
// static hash table but is installed somewhere else under another name, length, or implementation visibility too, since
// the NativeExecutable carries those.
#define JSC_DECLARE_COMPILE_TIME_HOST_FUNCTION_FOR(compileTimeName, hostFunction) \
    inline constexpr JSC::CompileTimeHostFunction compileTimeName { hostFunction, &JSC::compileTimeHostFunctionRegistry, static_cast<unsigned>(JSC::CompileTimeHostFunctionID::compileTimeName) }
