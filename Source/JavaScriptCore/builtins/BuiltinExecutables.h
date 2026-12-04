/*
 * Copyright (C) 2014-2025 Apple Inc. All rights reserved.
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

#include <JavaScriptCore/ExecutableInfo.h>
#include <JavaScriptCore/JSCBuiltins.h>
#include <JavaScriptCore/NativeFunction.h>
#include <JavaScriptCore/ParserModes.h>
#include <JavaScriptCore/SourceCode.h>
#include <JavaScriptCore/Weak.h>
#include <JavaScriptCore/WeakHandleOwner.h>
#include <wtf/HashMap.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/UniqueArray.h>
#include <wtf/text/AtomStringImpl.h>

namespace JSC {

class UnlinkedFunctionExecutable;
struct HashTableValue;
class Identifier;
class NativeExecutable;
class VM;

#define BUILTIN_NAME_ONLY(name, functionName, overriddenName, length) name,
enum class BuiltinCodeIndex {
    JSC_FOREACH_BUILTIN_CODE(BUILTIN_NAME_ONLY)
};
#undef BUILTIN_NAME_ONLY

#define COUNT_BUILTIN_CODE(name, functionName, overriddenName, length) + 1
static constexpr unsigned numberOfBuiltinCodes = 0 JSC_FOREACH_BUILTIN_CODE(COUNT_BUILTIN_CODE);
#undef COUNT_BUILTIN_CODE

// Every field is a function of the source characters alone, which is what lets the builtins generator
// compute these at build time.
struct BuiltinSourceMetadata {
    unsigned sourceLength { 0 };
    unsigned parametersStart { 0 };
    unsigned parameterCount { 0 };
    int closeBraceOffsetFromEnd { 0 };
    bool isAsyncFunction { false };
    bool isInStrictContext { false };
};

// Emitted by the builtins generator, indexed by BuiltinCodeIndex.
extern constinit const BuiltinSourceMetadata s_JSCBuiltinSourceMetadata[numberOfBuiltinCodes];

class BuiltinExecutables {
    WTF_MAKE_TZONE_ALLOCATED(BuiltinExecutables);
public:
    explicit BuiltinExecutables(VM&);

#define EXPOSE_BUILTIN_EXECUTABLES(name, functionName, overriddenName, length) \
UnlinkedFunctionExecutable* name##Executable(); \
SourceCode name##Source();
    
    JSC_FOREACH_BUILTIN_CODE(EXPOSE_BUILTIN_EXECUTABLES)
#undef EXPOSE_BUILTIN_EXECUTABLES

    static SourceCode defaultConstructorSourceCode(ConstructorKind);
    UnlinkedFunctionExecutable* createDefaultConstructor(ConstructorKind, UniquedStringImpl* name, NeedsClassFieldInitializer, PrivateBrandRequirement);

    static UnlinkedFunctionExecutable* createExecutable(VM&, const SourceCode&, UniquedStringImpl* name, ImplementationVisibility, ConstructorKind, ConstructAbility, InlineAttribute, NeedsClassFieldInitializer, PrivateBrandRequirement = PrivateBrandRequirement::None);

    DECLARE_VISIT_AGGREGATE;

    NODELETE void clear();

    // What this VM has made so far for host functions, kept here rather than in VM to leave sizeof(VM) alone. See
    // VM::getHostFunction.
    // For each CompileTimeHostFunctionRegistry, indexed by ID and allocated when the registry's first function is created.
    std::array<UniqueArray<Weak<NativeExecutable>>, numberOfCompileTimeHostFunctionRegistries> m_compileTimeHostFunctionExecutables;
    // What this VM has made from a static hash table, indexed like the table. Reifying a whole table looks it up once.
    struct StaticHashTableCache {
        WTF_MAKE_TZONE_ALLOCATED(StaticHashTableCache);
    public:
        UniqueArray<RefPtr<AtomStringImpl>> keys;
        // The function or getter of each entry, followed by the setter of each entry if the table has any.
        UniqueArray<Weak<NativeExecutable>> executables;
    };
    HashMap<const HashTableValue*, std::unique_ptr<StaticHashTableCache>> m_staticHashTableCaches;
    const HashTableValue* m_lastStaticHashTable { nullptr };
    StaticHashTableCache* m_lastStaticHashTableCache { nullptr };

private:
    VM& m_vm;

    static UnlinkedFunctionExecutable* createExecutable(VM&, const SourceCode&, const BuiltinSourceMetadata&, UniquedStringImpl* name, ImplementationVisibility, ConstructorKind, ConstructAbility, InlineAttribute, NeedsClassFieldInitializer, PrivateBrandRequirement);

    UnlinkedFunctionExecutable* createBuiltinExecutable(const SourceCode&, const BuiltinSourceMetadata&, const Identifier&, ImplementationVisibility, ConstructorKind, ConstructAbility, InlineAttribute);

    const Ref<StringSourceProvider> m_combinedSourceProvider;
    UnlinkedFunctionExecutable* m_unlinkedExecutables[numberOfBuiltinCodes] { };
};

}
