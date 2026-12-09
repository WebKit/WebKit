/*
 * Copyright (C) 2026 Igalia S.L.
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
#include "TypeinfoTest.h"

#if ENABLE(LIB_JSC_TOOLS_HEAP) && OS(DARWIN) && !defined(BUILDING_WITH_CMAKE)
// Xcode has no optional dependencies, so liblldb is linked only when its headers are found.
__asm__(".linker_option \"-llldb\"");
#endif

#if ENABLE(LIB_JSC_TOOLS)

#include "LibJSCToolsTestUtilities.h"

#if ENABLE(LIB_JSC_TOOLS_HEAP)
#include <JavaScriptCore/VM.h>
#include <dlfcn.h>
#include <lldb/API/LLDB.h>
#include <string_view>
#include <wtf/Scope.h>
#endif

namespace JSCToolsTest {

#if ENABLE(LIB_JSC_TOOLS_HEAP)

// A global root, as a heap walk finds one: by its mangled name. JSC::VM's code is
// in JavaScriptCore, not in this image.
JSC::VM* typeinfoVM = nullptr;
static constexpr const char* typeinfoVMLinkageName = "_ZN12JSCToolsTest10typeinfoVME";

void testTypeinfo()
{
    SuiteTracer tracer("Typeinfo");
    if (!tracer.shouldRun())
        return;

    // The linker drops an unreferenced global (--gc-sections).
    TEST_ASSERT(!typeinfoVM, "the global root is null");

    Dl_info info { };
    bool foundPath = dladdr(reinterpret_cast<void*>(&testTypeinfo), &info) && info.dli_fname;
    TEST_ASSERT(foundPath, "the test's own path is known");
    if (!foundPath)
        return;

    lldb::SBDebugger::Initialize();
    auto terminate = makeScopeExit([] {
        lldb::SBDebugger::Terminate();
    });
    lldb::SBDebugger debugger = lldb::SBDebugger::Create();
    auto destroy = makeScopeExit([&] {
        lldb::SBDebugger::Destroy(debugger);
    });
    // Only the test's own module: a target's dependent modules would be parsed too, which is
    // slow, and a worker thread of liblldb overflows its stack on JavaScriptCore's exports trie.
    lldb::SBError error;
    lldb::SBTarget target = debugger.CreateTarget(info.dli_fname, nullptr, nullptr, false, error);
    TEST_ASSERT(target.IsValid(), "liblldb opens the test's executable");
    if (!target.IsValid())
        return;
    lldb::SBModule module = target.GetModuleAtIndex(0);

#if OS(DARWIN)
    // Xcode: DEBUG_INFORMATION_FORMAT = dwarf-with-dsym. CMake: dsymutil after linking.
    const char* symbolFileDirectory = module.GetSymbolFileSpec().GetDirectory();
    TEST_ASSERT(symbolFileDirectory && std::string_view { symbolFileDirectory }.find(".dSYM/") != std::string_view::npos,
        "liblldb reads the test's debug info from its dSYM");
#else
    // --build-id
    TEST_ASSERT(module.FindSection(".note.gnu.build-id").IsValid(), "the test's executable has a build-id");
#endif

    // Without -dwarf-linkage-names=Abstract.
    lldb::SBValueList globals = module.FindGlobalVariables(target, typeinfoVMLinkageName, 1);
    TEST_ASSERT_EQ(globals.GetSize(), 1u, "liblldb finds a global variable by its mangled name");
    if (!globals.GetSize())
        return;

    // -fstandalone-debug
    lldb::SBType vm = globals.GetValueAtIndex(0).GetType().GetPointeeType();
    TEST_ASSERT(vm.IsTypeComplete(), "the test's debug info defines JSC::VM");
    TEST_ASSERT_EQ(static_cast<size_t>(vm.GetByteSize()), sizeof(JSC::VM), "the test's debug info gives JSC::VM its size");
}

#else

void testTypeinfo()
{
    SuiteTracer tracer("Typeinfo");
    if (!tracer.shouldRun())
        return;

    skipSuite("Typeinfo", "ENABLE_JAVASCRIPTCORE_TOOLS_HEAP is off, or liblldb's headers were not found");
}

#endif // ENABLE(LIB_JSC_TOOLS_HEAP)

} // namespace JSCToolsTest

#endif // ENABLE(LIB_JSC_TOOLS)
