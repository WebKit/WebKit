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
JSC::Heap* g_nodeHeap;

static constexpr size_t deadStackSizeToClear = 16 * KB; // __CFRunLoopRun()'s frame is 3.4 KB on macOS 26.

NEVER_INLINE void clearDeadStackBelowCaller()
{
    // Leave room for the frames of whatever runs next when the stack is nearly used up.
    auto* stackEnd = static_cast<uint8_t*>(Thread::currentSingleton().stack().end());
    if (static_cast<uint8_t*>(currentStackPointer()) - stackEnd < static_cast<ptrdiff_t>(4 * deadStackSizeToClear))
        return;
    std::array<uint8_t, deadStackSizeToClear> deadStack;
    zeroSpan(std::span { deadStack });
    // The buffer is dead once this returns, so the compiler removes stores to it unless its address escapes (a
    // plain memory barrier, as in secureZeroSpan(), is not enough: this whole function compiled to a return).
    asm volatile("" : : "r"(deadStack.data()) : "memory");
}

#if USE(CF)
// The heap scans this thread's stack conservatively, from its stack pointer up: every word of a live frame is a root.
// CFRunLoopRunSpecific() pushes __CFRunLoopRun()'s frame for each run of the run loop, and that frame keeps a 3 KB mach
// message buffer that CF only writes the received message into, so most of it holds whatever the dead stack held
// where the frame landed, for the whole run (in an idle web process, until the next message). That dead stack is
// where the kCFRunLoopExit observers of the previous run ran (rendering updates, the opportunistic task scheduler's
// collections): they leave pointers to cells there, which then keep nodes, documents and windows alive across any
// number of collections. Clearing the dead stack below the last kCFRunLoopEntry observer, right before CF pushes the
// frame, makes every run start without them. It only writes below the stack pointer, so it cannot remove a root.
static void clearDeadStackOnRunLoopEntry(CFRunLoopObserverRef, CFRunLoopActivity, void*)
{
    clearDeadStackBelowCaller();
}

static void clearDeadStackWhenCurrentRunLoopIsEntered()
{
    // The last kCFRunLoopEntry observer: after it, CFRunLoopRunSpecific() only emits a kdebug trace point before it
    // calls __CFRunLoopRun(). (WebCore's run loop observers use orders below 3000000.)
    auto observer = adoptCF(CFRunLoopObserverCreate(kCFAllocatorDefault, kCFRunLoopEntry, true, std::numeric_limits<CFIndex>::max(), clearDeadStackOnRunLoopEntry, nullptr));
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
    g_nodeHeap = &vm.heap;
    g_mainVMMutatorShouldBeFenced = vm.heap.addressOfMutatorShouldBeFenced();
#if OS(DARWIN) && !USE(WEB_THREAD)
    g_mainThreadForGCAllocation = &Thread::currentSingleton();
#if CPU(ARM64)
    g_mainThreadTSDBaseForGCAllocation = currentThreadTSDBaseForGCAllocation();
#endif
#endif

    vm.heap.acquireAccess(); // At any time, we may do things that affect the GC.

#if PLATFORM(IOS_FAMILY)
    if (WebThreadIsEnabled())
        vm.apiLock().makeWebThreadAware();
#endif

    // GC-allocated DOM objects are created on this thread without the JSLock, so the conservative scan must cover
    // its stack before the first JSLock acquisition registers it.
    registerCurrentThreadWithCommonVMHeapIfNeeded();
#if USE(CF)
    clearDeadStackWhenCurrentRunLoopIsEntered();
#endif

    JSVMClientData::initNormalWorld(&vm, WorkerThreadType::Main);

    return vm;
}

void registerCurrentThreadWithCommonVMHeapIfNeeded()
{
    // Each thread that allocates GC cells in commonVM() without holding the JSLock has to be in the heap's thread
    // group, or the conservative scan misses the cells its stack points to. On iOS, the UI thread and the WebThread
    // both act as the main thread while holding the web lock, so whichever one did not create commonVM() registers
    // here when it acquires the web lock.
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

