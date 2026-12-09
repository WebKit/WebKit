/*
 * Copyright (C) 2008-2025 Apple Inc. All rights reserved.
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
#include "WorkerOrWorkletThread.h"

#include "GCAllocation.h"
#include "GCDOMHeap.h"
#include "ThreadGlobalData.h"
#include "WorkerEventLoop.h"
#include "WorkerLoaderProxy.h"
#include "WorkerOrWorkletGlobalScope.h"
#include "WorkerOrWorkletScriptController.h"
#include <JavaScriptCore/JSLock.h>
#include <JavaScriptCore/VM.h>

#if ENABLE(WEBDRIVER_BIDI)
#include "SecurityOrigin.h"
#endif

#if PLATFORM(IOS_FAMILY)
#include "FloatingPointEnvironment.h"
#endif

#if USE(GLIB)
#include <wtf/glib/GRefPtr.h>
#endif

namespace WebCore {

ThreadSafeWeakHashSet<WorkerOrWorkletThread>& WorkerOrWorkletThread::workerOrWorkletThreads()
{
    static NeverDestroyed<ThreadSafeWeakHashSet<WorkerOrWorkletThread>> workerOrWorkletThreads;
    return workerOrWorkletThreads;
}

static UniqueRef<WorkerRunLoop> constructRunLoop(WorkerThreadMode workerThreadMode)
{
    switch (workerThreadMode) {
    case WorkerThreadMode::UseMainThread:
        return makeUniqueRef<WorkerMainRunLoop>();
    case WorkerThreadMode::CreateNewThread:
        break;
    }
    return makeUniqueRef<WorkerDedicatedRunLoop>();
}

WorkerOrWorkletThread::WorkerOrWorkletThread(const String& inspectorIdentifier, WorkerThreadMode workerThreadMode)
    : m_inspectorIdentifier(inspectorIdentifier)
    , m_runLoop(constructRunLoop(workerThreadMode))
{
    workerOrWorkletThreads().add(*this);
}

WorkerOrWorkletThread::~WorkerOrWorkletThread()
{
    workerOrWorkletThreads().remove(*this);
}

void WorkerOrWorkletThread::dispatch(Function<void()>&& func)
{
    runLoop().postTask([func = WTF::move(func)](auto&) mutable {
        func();
    });
}

bool WorkerOrWorkletThread::isCurrent() const
{
    return thread() ? thread()->uid() == Thread::currentSingleton().uid() : false;
}

void WorkerOrWorkletThread::startRunningDebuggerTasks()
{
    ASSERT(!m_pausedForDebugger);
    m_pausedForDebugger = true;

    // FIXME: Add support for debugging workers running on the main thread.
    if (!is<WorkerDedicatedRunLoop>(m_runLoop))
        return;

    MessageQueueWaitResult result;
    do {
        result = downcast<WorkerDedicatedRunLoop>(m_runLoop).runInDebuggerMode(*protect(globalScope()));
    } while (result != MessageQueueTerminated && m_pausedForDebugger);
}

void WorkerOrWorkletThread::stopRunningDebuggerTasks()
{
    m_pausedForDebugger = false;
}

void WorkerOrWorkletThread::runEventLoop()
{
    // Does not return until terminated.
    if (auto* runLoop = dynamicDowncast<WorkerDedicatedRunLoop>(m_runLoop))
        runLoop->run(protect(globalScope()).get());
}

void WorkerOrWorkletThread::workerOrWorkletThread()
{
    Ref protectedThis { *this };

    if (isMainThread()) {
        m_globalScope = createGlobalScope();
        if (!m_globalScope) {
#if ENABLE(WEBDRIVER_BIDI)
            m_globalScopeCreatedCallback = nullptr;
#endif
            return;
        }

        downcast<WorkerMainRunLoop>(m_runLoop).setGlobalScope(*globalScope());

#if ENABLE(WEBDRIVER_BIDI)
        if (auto callback = WTF::move(m_globalScopeCreatedCallback))
            callback(protect(globalScope())->securityOrigin()->data().isolatedCopy());
#endif

        String exceptionMessage;
        evaluateScriptIfNecessary(exceptionMessage);

        callOnMainThread([evaluateCallback = WTF::move(m_evaluateCallback), message = WTF::move(exceptionMessage)] {
            if (evaluateCallback)
                evaluateCallback(message);
        });
        return;
    }

    // Propagate the mainThread's fenv to workers.
#if PLATFORM(IOS_FAMILY)
    FloatingPointEnvironment::singleton().propagateMainThreadEnvironment();
#endif

#if USE(GLIB)
    GRefPtr<GMainContext> mainContext = adoptGRef(g_main_context_new());
    g_main_context_push_thread_default(mainContext.get());
#endif

    {
        // Mutex protection is necessary to ensure that we don't change m_globalScope
        // while WorkerThread::stop() is accessing it. Note that WorkerThread::stop() can
        // be called before we've finished creating the WorkerGlobalScope.
        Locker locker { m_threadCreationAndGlobalScopeLock };
        m_globalScope = createGlobalScope();

        // When running out of memory, createGlobalScope() may return null because we could not allocate a JSC::VM.
        if (!m_globalScope) {
#if ENABLE(WEBDRIVER_BIDI)
            m_globalScopeCreatedCallback = nullptr;
#endif
            WTFLogAlways("Error: Failed to create a WorkerOrWorkerGlobalScope.");
            return;
        }

        CheckedPtr scriptController = m_globalScope->script();

        // The thread holds the last reference to the VM, so that the VM's lifetime is decided here
        // rather than by the script controller. See releaseVM().
        m_vm = &scriptController->vm();

        if (m_runLoop->terminated()) {
            // The worker was terminated before the thread had a chance to run. Since the context didn't exist yet,
            // forbidExecution() couldn't be called from stop().
            scriptController->scheduleExecutionTermination();
            scriptController->forbidExecution();
        }
    }

#if ENABLE(WEBDRIVER_BIDI)
    if (auto callback = WTF::move(m_globalScopeCreatedCallback))
        callback(protect(globalScope())->securityOrigin()->data().isolatedCopy());
#endif

    if (shouldWaitForWebInspectorOnStartup()) {
        startRunningDebuggerTasks();

        // If the worker was somehow terminated while processing debugger commands.
        if (m_runLoop->terminated())
            protect(m_globalScope->script())->forbidExecution();
    }

    String exceptionMessage;
    evaluateScriptIfNecessary(exceptionMessage);

    callOnMainThread([evaluateCallback = WTF::move(m_evaluateCallback), message = exceptionMessage.isolatedCopy()] {
        if (evaluateCallback)
            evaluateCallback(message);
    });

    runEventLoop();

#if USE(GLIB)
    g_main_context_pop_thread_default(mainContext.get());
#endif

    if (!m_childThreads.computeIsEmpty()) {
        m_runWhenLastChildThreadIsGone = [this, protectedThis = Ref { *this }]() mutable {
            destroyWorkerGlobalScope(WTF::move(protectedThis));
        };
        return;
    }
    destroyWorkerGlobalScope(WTF::move(protectedThis));
}

void WorkerOrWorkletThread::destroyWorkerGlobalScope(Ref<WorkerOrWorkletThread>&& protectedThis)
{
    ASSERT(m_childThreads.computeIsEmpty());

    RefPtr<Thread> protector = m_thread;

    ASSERT(m_globalScope->hasOneRef());

    // If clearScript() never ran, the script controller still references the VM and destroys it
    // along with the global scope. Drop our reference so that this keeps happening there.
    if (m_globalScope->script())
        m_vm = nullptr;

    RefPtr<WorkerOrWorkletGlobalScope> workerGlobalScopeToDelete;
    Function<void()> stoppedCallback;
    {
        // Mutex protection is necessary to ensure that we don't change m_globalScope
        // while WorkerThread::stop is accessing it.
        Locker locker { m_threadCreationAndGlobalScopeLock };

        // Delay the destruction of the WorkerGlobalScope context until after we've unlocked the
        // m_threadCreationAndWorkerGlobalScopeMutex. This is needed because destructing the
        // context will trigger the main thread to race against us to delete the WorkerThread
        // object, and the WorkerThread object owns the mutex we need to unlock after this.
        workerGlobalScopeToDelete = std::exchange(m_globalScope, nullptr);
        stoppedCallback = std::exchange(m_stoppedCallback, nullptr);
    }

    // The below assignment will destroy the context, which will in turn notify messaging proxy.
    // We cannot let any objects survive past thread exit, because no other thread will run GC or otherwise destroy them.
    workerGlobalScopeToDelete = nullptr;

    ASSERT(!m_vm);
    releaseVM();

    // Make sure we don't call the stoppedCallback before the WorkerGlobalScope has been destroyed.
    if (stoppedCallback)
        callOnMainThread(WTF::move(stoppedCallback));

    // Clean up WebCore::ThreadGlobalData before WTF::Thread goes away!
    threadGlobalDataSingleton().destroy();

    // Send the last WorkerThread Ref to be Deref'ed on the main thread.
    callOnMainThread([protectedThis = WTF::move(protectedThis)] { });

    // The thread object may be already destroyed from notification now, don't try to access "this".
    protector->detach();
}

#if ENABLE(WEBDRIVER_BIDI)
void WorkerOrWorkletThread::start(Function<void(const String&)>&& evaluateCallback, Function<void(SecurityOriginData&&)>&& globalScopeCreatedCallback)
#else
void WorkerOrWorkletThread::start(Function<void(const String&)>&& evaluateCallback)
#endif
{
    // Mutex protection is necessary to ensure that m_thread is initialized when the thread starts.
    Locker locker { m_threadCreationAndGlobalScopeLock };

    if (m_thread)
        return;

    m_evaluateCallback = WTF::move(evaluateCallback);
#if ENABLE(WEBDRIVER_BIDI)
    m_globalScopeCreatedCallback = WTF::move(globalScopeCreatedCallback);
#endif

    auto thread = createThread();

    // Force the Thread object to be initialized fully before storing it to m_thread (and becoming visible to other threads).
    WTF::storeStoreFence();

    lazyInitialize(m_thread, WTF::move(thread));
}

void WorkerOrWorkletThread::stop(Function<void()>&& stoppedCallback)
{
    // Mutex protection is necessary to ensure that m_workerGlobalScope isn't changed by
    // WorkerThread::workerThread() while we're accessing it. Note also that stop() can
    // be called before m_workerGlobalScope is fully created.
    if (!m_threadCreationAndGlobalScopeLock.tryLock()) {
        // The thread is still starting, spin the runloop and try again to avoid deadlocks if the worker thread
        // needs to interact with the main thread during startup.
        callOnMainThread([this, protectedThis = Ref { *this }, stoppedCallback = WTF::move(stoppedCallback)]() mutable {
            stop(WTF::move(stoppedCallback));
        });
        return;
    }
    Locker locker { AdoptLock, m_threadCreationAndGlobalScopeLock };

    // If the thread is suspended, resume it now so that we can dispatch the cleanup tasks below.
    if (m_isSuspended)
        resume();

    ASSERT(!m_stoppedCallback);
    m_stoppedCallback = WTF::move(stoppedCallback);

    // Ensure that tasks are being handled by thread event loop. If script execution weren't forbidden, a while(1) loop in JS could keep the thread alive forever.
    if (globalScope()) {
        if (CheckedPtr script = globalScope()->script())
            script->scheduleExecutionTermination();

        if (is<WorkerMainRunLoop>(m_runLoop)) {
            auto globalScope = std::exchange(m_globalScope, nullptr);
            globalScope->prepareForDestruction();
            globalScope->clearScript();
            m_runLoop->terminate();

            if (m_stoppedCallback)
                callOnMainThread(std::exchange(m_stoppedCallback, nullptr));
            return;
        }

        m_runLoop->postTaskAndTerminate({ ScriptExecutionContext::Task::CleanupTask, [] (ScriptExecutionContext& context ) {
            auto& globalScope = downcast<WorkerOrWorkletGlobalScope>(context);

            globalScope.prepareForDestruction();

            // Stick a shutdown command at the end of the queue, so that we deal
            // with all the cleanup tasks the databases post first.
            globalScope.postTask({ ScriptExecutionContext::Task::CleanupTask, [] (ScriptExecutionContext& context) {
                auto& globalScope = downcast<WorkerOrWorkletGlobalScope>(context);
                // It's not safe to call clearScript until all the cleanup tasks posted by functions initiated by WorkerThreadShutdownStartTask have completed.
                globalScope.clearScript();
            } });

        } });
        return;
    }
    m_runLoop->terminate();
}

void WorkerOrWorkletThread::suspend()
{
    m_isSuspended = true;
    if (is<WorkerMainRunLoop>(m_runLoop))
        return;

    m_runLoop->postTask([protectedThis = Ref { *this }](ScriptExecutionContext&) {
        if (RefPtr globalScope = protectedThis->m_globalScope)
            globalScope->suspend();

        protectedThis->m_suspensionSemaphore.wait();

        if (RefPtr globalScope = protectedThis->m_globalScope)
            globalScope->resume();
    });
}

void WorkerOrWorkletThread::resume()
{
    ASSERT(m_isSuspended);
    m_isSuspended = false;
    if (is<WorkerMainRunLoop>(m_runLoop))
        return;

    m_suspensionSemaphore.signal();
}

void WorkerOrWorkletThread::releaseVM()
{
    // The VM is destroyed here, when the script is cleared, before destroyWorkerGlobalScope() destroys
    // the global scope. It cannot outlive the scope: the JS global object, the events that target the
    // scope and AudioWorkletProcessor wrappers are cells that hold references to the scope, which only
    // VM destruction releases.
    //
    // Destroying the VM destroys every GC DOM object (events) in it, so none may be pinned by memory
    // that outlives the VM (the scope and what it owns, or tasks), or that pin would dangle. By now
    // prepareForDestruction() has stopped the scope's event loop task group (which discards the queued
    // tasks that hold events), stopped its active DOM objects and cleared the service worker's pending
    // events. releasePinsBeforeVMDestruction() collects the remaining garbage, which releases the pins
    // held by dead wrappers, and RELEASE_ASSERTs that no pin is left (INTERFACE-CHANGES.md, "D2: worker
    // teardown").
    RefPtr vm = std::exchange(m_vm, nullptr);
    if (vm) {
        // Destroy the VM with its API lock held, as ~WorkerOrWorkletScriptController used to.
        JSC::JSLockHolder lock(*vm);
        // Our reference and the lock's: the VM dies when the lock is released. This runs from a
        // cleanup task of the worker's run loop, a shallow frame, as releasePinsBeforeVMDestruction() needs.
        if (vm->refCount() == 2 && !isMainThread()) {
            if (!gcDOMHeap(*vm).releasePinsBeforeVMDestruction()) {
                // useGC=false: destroying the VM would free pinned cells.
                SUPPRESS_UNCOUNTED_LOCAL auto* leakedVM = vm.leakRef();
                UNUSED_VARIABLE(leakedVM);
            }
        }
        vm = nullptr;
    }

    // Events can no longer be allocated on this thread.
    if (!isMainThread())
        setThreadDefaultDOMVM(nullptr);
}

void WorkerOrWorkletThread::releaseFastMallocFreeMemoryInAllThreads()
{
    for (Ref workerOrWorkletThread : workerOrWorkletThreads()) {
        workerOrWorkletThread->runLoop().postTask([](ScriptExecutionContext&) {
            WTF::releaseFastMallocFreeMemory();
        });
    }
}

void WorkerOrWorkletThread::addChildThread(WorkerOrWorkletThread& childThread)
{
    m_childThreads.add(childThread);
}

void WorkerOrWorkletThread::removeChildThread(WorkerOrWorkletThread& childThread)
{
    m_childThreads.remove(childThread);
    if (m_childThreads.computeIsEmpty() && m_runWhenLastChildThreadIsGone)
        std::exchange(m_runWhenLastChildThreadIsGone, nullptr)();
}

} // namespace WebCore
