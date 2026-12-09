/*
 * Copyright (C) 2016-2022, 2026 Apple Inc. All rights reserved.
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
#include "CommonVM.h"

#include "JSDOMWindow.h"
#include "LocalDOMWindow.h"
#include "LocalFrame.h"
#include "NodeLink.h"
#include "OpportunisticTaskScheduler.h"
#include "ScriptController.h"
#include "WebCoreJSClientData.h"
#include <JavaScriptCore/EdenGCActivityCallback.h>
#include <JavaScriptCore/FullGCActivityCallback.h>
#include <JavaScriptCore/HeapCellInlines.h>
#include <JavaScriptCore/HeapInlines.h>
#include <JavaScriptCore/JSCellInlines.h>
#include <JavaScriptCore/MachineStackMarker.h>
#include <JavaScriptCore/VM.h>
#include <wtf/MainThread.h>
#include <wtf/RetainPtr.h>
#include <wtf/RunLoop.h>
#include <wtf/StackPointer.h>
#include <wtf/StdLibExtras.h>
#include <wtf/Threading.h>
#include <wtf/text/AtomString.h>

#if USE(CF)
#include <CoreFoundation/CoreFoundation.h>
#endif

#if PLATFORM(IOS_FAMILY)
#include "WebCoreThreadInternal.h"
#endif

namespace WebCore {

JSC::VM* g_commonVMOrNull;
JSC::Heap* nodeHeap;

static constexpr size_t deadStackSizeToClear = 16 * KB; // __CFRunLoopRun()'s frame is 3.4 KB on macOS 26.

NEVER_INLINE void clearDeadStackBelowCaller()
{
    auto* stackEnd = static_cast<uint8_t*>(Thread::currentSingleton().stack().end());
    if (static_cast<uint8_t*>(currentStackPointer()) - stackEnd < static_cast<ptrdiff_t>(4 * deadStackSizeToClear))
        return;
    std::array<uint8_t, deadStackSizeToClear> deadStack;
    zeroSpan(std::span { deadStack });
    asm volatile("" : : "r"(deadStack.data()) : "memory");
}

#if USE(CF)
static void clearDeadStackOnRunLoopEntry(CFRunLoopObserverRef, CFRunLoopActivity, void*)
{
    clearDeadStackBelowCaller();
}

static void clearDeadStackWhenCurrentRunLoopIsEntered()
{
    RetainPtr observer = adoptCF(CFRunLoopObserverCreate(kCFAllocatorDefault, kCFRunLoopEntry, true, std::numeric_limits<CFIndex>::max(), clearDeadStackOnRunLoopEntry, nullptr));
    CFRunLoopAddObserver(CFRunLoopGetCurrent(), observer.get(), kCFRunLoopCommonModes);
}
#endif

JSC::VM& commonVMSlow()
{
    ASSERT(isMainThread());
    ASSERT(!g_commonVMOrNull);

    // FIXME: Remove this call to ScriptController::initializeMainThread(). The
    // main thread should have been initialized by a WebKit entrypoint already.
    // Also, initializeMainThread() does nothing on iOS.
    ScriptController::initializeMainThread();

#if PLATFORM(IOS_FAMILY)
    RefPtr runLoop = RunLoop::webIfExists();
#else
    RunLoop* runLoop = nullptr;
#endif

    auto& vm = JSC::VM::create(JSC::HeapType::Large, runLoop).leakRef();
    vm.heap.setFullActivityCallback(OpportunisticTaskScheduler::FullGCActivityCallback::create(vm.heap));
    vm.heap.setEdenActivityCallback(OpportunisticTaskScheduler::EdenGCActivityCallback::create(vm.heap));
    vm.heap.disableStopIfNecessaryTimer(); // Because opportunistic task scheduler and GC timer exists, we do not need StopIfNecessaryTimer.

    g_commonVMOrNull = &vm;
    nodeHeap = &vm.heap;
    mainVMMutatorShouldBeFenced = vm.heap.addressOfMutatorShouldBeFenced();
#if OS(DARWIN) && !USE(WEB_THREAD)
    mainThreadForGCAllocation = &Thread::currentSingleton();
#if CPU(ARM64)
    mainThreadTSDBaseForGCAllocation = currentThreadTSDBaseForGCAllocation();
#endif
#endif

    vm.heap.acquireAccess(); // At any time, we may do things that affect the GC.

#if PLATFORM(IOS_FAMILY)
    if (WebThreadIsEnabled())
        vm.apiLock().makeWebThreadAware();
#endif

    registerCurrentThreadWithCommonVMHeapIfNeeded();
#if USE(CF)
    clearDeadStackWhenCurrentRunLoopIsEntered();
#endif

    JSVMClientData::initNormalWorld(&vm, WorkerThreadType::Main);

    return vm;
}

void registerCurrentThreadWithCommonVMHeapIfNeeded()
{
    static thread_local bool didRegisterCurrentThread;
    if (didRegisterCurrentThread)
        return;
    RefPtr vm = commonVMOrNull();
    if (!vm)
        return;
    vm->heap.machineThreads().addCurrentThread();
    didRegisterCurrentThread = true;
}

LocalFrame* lexicalFrameFromCommonVM()
{
    JSC::VM& vm = commonVM();
    if (auto* topCallFrame = vm.topCallFrame) {
        if (auto* globalObject = downcast<JSDOMGlobalObject>(topCallFrame->lexicalGlobalObject(vm))) {
            if (auto* window = dynamicDowncast<JSDOMWindow>(globalObject)) {
                if (auto* frame = window->wrapped().frame())
                    return dynamicDowncast<LocalFrame>(frame);
            }
        }
    }
    return nullptr;
}

void addImpureProperty(const AtomString& propertyName)
{
    commonVM().addImpureProperty(propertyName.impl());
}

} // namespace WebCore

