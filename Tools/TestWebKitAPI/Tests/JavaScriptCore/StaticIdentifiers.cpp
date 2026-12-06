/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#include <JavaScriptCore/APICast.h>
#include <JavaScriptCore/BuiltinNames.h>
#include <JavaScriptCore/JSContextRef.h>
#include <JavaScriptCore/JSGlobalObject.h>
#include <JavaScriptCore/JSStringRef.h>
#include <JavaScriptCore/JSValueRef.h>
#include <JavaScriptCore/VM.h>
#include <wtf/Threading.h>
#include <wtf/text/AtomStringImpl.h>
#include <wtf/text/AtomStrings.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/WTFString.h>

namespace TestWebKitAPI {

static RefPtr<StringImpl> toString(JSGlobalContextRef context, JSValueRef value)
{
    JSStringRef string = JSValueToStringCopy(context, value, nullptr);
    if (!string)
        return nullptr;
    size_t bufferSize = JSStringGetMaximumUTF8CStringSize(string);
    Vector<char> buffer(bufferSize);
    JSStringGetUTF8CString(string, buffer.mutableSpan().data(), bufferSize);
    JSStringRelease(string);
    return StringImpl::fromUTF8(buffer.span().data());
}

static RefPtr<StringImpl> evaluate(JSGlobalContextRef context, const char* script)
{
    JSStringRef scriptString = JSStringCreateWithUTF8CString(script);
    JSValueRef exception = nullptr;
    JSValueRef result = JSEvaluateScript(context, scriptString, nullptr, nullptr, 0, &exception);
    JSStringRelease(scriptString);
    if (exception)
        return makeString("Exception: "_s, toString(context, exception));
    return toString(context, result);
}

static constexpr auto builtinsScript = "[3, 1, 2].sort().map(x => x * 2).join() + Array.from(new Set([1, 1, 2])).length + Promise.resolve(1).constructor.name";
static constexpr auto builtinsScriptResult = "2,4,62Promise"_s;

// Only JavaScriptCore names this string, so it is in the atom table only because it is a static atom.
static bool isStaticAtomInTable()
{
    RefPtr atom = AtomStringImpl::lookUp("__dumpAndClearSamplingProfilerSamples"_span8);
    return atom && atom.get() == WTF::AtomStrings::__dumpAndClearSamplingProfilerSamplesAtom().get() && atom->isStatic();
}

TEST(JavaScriptCore_StaticIdentifiers, ExistWithoutAnyVM)
{
    EXPECT_TRUE(isStaticAtomInTable());
    EXPECT_EQ(static_cast<const void*>(&JSC::Identifiers::lengthAtom().string()), static_cast<const void*>(&WTF::AtomStrings::lengthAtom()));
    EXPECT_EQ(JSC::BuiltinNames::singleton().lookUpWellKnownSymbol("iterator"_si), JSC::Identifiers::iteratorSymbol().impl());
}

TEST(JavaScriptCore_StaticIdentifiers, SharedByAllVMs)
{
    JSGlobalContextRef first = JSGlobalContextCreate(nullptr);
    JSGlobalContextRef second = JSGlobalContextCreate(nullptr);
    EXPECT_NE(&toJS(first)->vm(), &toJS(second)->vm());
    JSGlobalContextRelease(first);
    EXPECT_TRUE(equal(evaluate(second, builtinsScript), builtinsScriptResult));
    JSGlobalContextRelease(second);
}

TEST(JavaScriptCore_StaticIdentifiers, SurviveVMTeardown)
{
    for (unsigned i = 0; i < 3; ++i) {
        JSGlobalContextRef context = JSGlobalContextCreate(nullptr);
        EXPECT_TRUE(equal(evaluate(context, builtinsScript), builtinsScriptResult));
        JSGlobalContextRelease(context);
        EXPECT_TRUE(isStaticAtomInTable());
    }
}

TEST(JavaScriptCore_StaticIdentifiers, VMsCreatedAndDestroyedConcurrently)
{
    Vector<Ref<Thread>> threads;
    for (unsigned i = 0; i < 4; ++i) {
        threads.append(Thread::create("StaticIdentifiers test"_s, [] {
            for (unsigned j = 0; j < 10; ++j) {
                JSGlobalContextRef context = JSGlobalContextCreate(nullptr);
                EXPECT_TRUE(equal(evaluate(context, builtinsScript), builtinsScriptResult));
                JSGlobalContextRelease(context);
            }
        }));
    }
    for (auto& thread : threads)
        thread->waitForCompletion();
}

} // namespace TestWebKitAPI
