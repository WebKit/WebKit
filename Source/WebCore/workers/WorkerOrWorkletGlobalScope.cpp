/*
 * Copyright (C) 2020-2025 Apple Inc. All rights reserved.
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
#include "WorkerOrWorkletGlobalScope.h"

#include "CommonVM.h"
#include "ContentSecurityPolicy.h"
#include "GCDOMHeap.h"
#include "NoiseInjectionPolicy.h"
#include "ScriptModuleLoader.h"
#include "ServiceWorkerGlobalScope.h"
#include "WorkerEventLoop.h"
#include "WorkerInspectorController.h"
#include "WorkerOrWorkletScriptController.h"
#include "WorkerOrWorkletThread.h"
#include "WorkerRunLoop.h"
#include "WorkletGlobalScope.h"
#include <JavaScriptCore/JSGlobalObject.h>
#include <JavaScriptCore/JSLock.h>
#include <JavaScriptCore/WeakInlines.h>
#include <wtf/RunLoop.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(WorkerOrWorkletGlobalScope);

WorkerOrWorkletGlobalScope::WorkerOrWorkletGlobalScope(WorkerThreadType type, PAL::SessionID sessionID, Ref<JSC::VM>&& vm, ReferrerPolicy referrerPolicy, WorkerOrWorkletThread* thread, std::optional<uint64_t> noiseInjectionHashSalt, OptionSet<AdvancedPrivacyProtections> advancedPrivacyProtections, std::optional<ScriptExecutionContextIdentifier> contextIdentifier)
    : ScriptExecutionContext(Type::WorkerOrWorkletGlobalScope, contextIdentifier)
    , m_contextThreadUID(Thread::currentSingleton().uid())
    , m_script(makeUnique<WorkerOrWorkletScriptController>(type, WTF::move(vm), this))
    , m_moduleLoader(makeUniqueRef<ScriptModuleLoader>(*this, ScriptModuleLoader::OwnerType::WorkerOrWorklet))
    , m_thread(thread)
    , m_inspectorController(makeUniqueRef<WorkerInspectorController>(*this))
    , m_sessionID(sessionID)
    , m_referrerPolicy(referrerPolicy)
    , m_noiseInjectionHashSalt(noiseInjectionHashSalt)
    , m_advancedPrivacyProtections(advancedPrivacyProtections)
{
}

WorkerOrWorkletGlobalScope::~WorkerOrWorkletGlobalScope()
{
    // RejectedPromiseTracker holds a CheckedRef to us, so it must be destroyed while the CheckedPtr counter is still alive.
    // This is normally already done in prepareForDestruction().
    removeRejectedPromiseTracker();
}

void WorkerOrWorkletGlobalScope::prepareForDestruction()
{
    if (m_defaultTaskGroup) {
        m_defaultTaskGroup->markAsReadyToStop();
        ASSERT(m_defaultTaskGroup->isStoppedPermanently());
    }

    stopActiveDOMObjects();
    clearMicrotaskGlobalObjects();

    // Event listeners would keep DOMWrapperWorld objects alive for too long. Also, they have references to JS objects,
    // which become dangling once Heap is destroyed.
    removeAllEventListeners();

    // MicrotaskQueue and RejectedPromiseTracker reference Heap.
    if (m_eventLoop)
        m_eventLoop->clearMicrotaskQueue();
    removeRejectedPromiseTracker();

    m_inspectorController->workerTerminating();
}

void WorkerOrWorkletGlobalScope::clearScript()
{
    RefPtr thread = workerOrWorkletThread();

    // A worklet without a thread of its own (a paint worklet) has a VM of its own on the main thread,
    // which the script controller holds the last reference to.
    RefPtr<JSC::VM> workletVM;
    if (!thread && m_script && &m_script->vm() != commonVMOrNull())
        workletVM = &m_script->vm();

    m_script = nullptr;

    // The thread holds the last reference to the VM. Releasing it here keeps the VM's
    // destruction at the point where the script controller used to destroy it.
    if (thread) {
        thread->releaseVM();
        return;
    }

    if (!workletVM)
        return;

    // As in WorkerOrWorkletThread::releaseVM(): no GC DOM object may be pinned when the VM is destroyed.
    // The collections that release the pins scan this thread's stack conservatively, and this can be
    // deep in document teardown, where stale pointers into the worklet's heap may sit in old frames. So
    // the VM is destroyed from a run loop task of its own. Nothing runs in it meanwhile: the script
    // controller is gone, and main-thread GC DOM objects are allocated in the main VM.
    RunLoop::mainSingleton().dispatch([workletVM = WTF::move(workletVM)]() mutable {
        JSC::JSLockHolder lock(*workletVM);
        // Our reference and the lock's.
        if (workletVM->refCount() == 2 && !gcDOMHeap(*workletVM).releasePinsBeforeVMDestruction()) {
            // useGC=false: destroying the VM would free pinned cells.
            SUPPRESS_UNCOUNTED_LOCAL auto* leakedVM = workletVM.leakRef();
            UNUSED_VARIABLE(leakedVM);
        }
        workletVM = nullptr;
    });
}

JSC::VM& WorkerOrWorkletGlobalScope::vm()
{
    return script()->vm();
}

JSC::VM* WorkerOrWorkletGlobalScope::vmIfExists() const
{
    return &script()->vm();
}

void WorkerOrWorkletGlobalScope::disableEval(const String& errorMessage)
{
    protect(m_script)->disableEval(errorMessage);
}

void WorkerOrWorkletGlobalScope::disableWebAssembly(const String& errorMessage)
{
    protect(m_script)->disableWebAssembly(errorMessage);
}

void WorkerOrWorkletGlobalScope::setTrustedTypesEnforcement(JSC::TrustedTypesEnforcement enforcement)
{
    protect(m_script)->setTrustedTypesEnforcement(enforcement);
}

bool WorkerOrWorkletGlobalScope::isJSExecutionForbidden() const
{
    return !m_script || m_script->isExecutionForbidden();
}

EventLoopTaskGroup& WorkerOrWorkletGlobalScope::eventLoop()
{
    RELEASE_ASSERT(isContextThread());
    if (!m_defaultTaskGroup) [[unlikely]] {
        lazyInitialize(m_eventLoop, WorkerEventLoop::create(*this));
        lazyInitialize(m_defaultTaskGroup, makeUnique<EventLoopTaskGroup>(*m_eventLoop));
        m_defaultTaskGroup->setScriptExecutionContext(*this);
        if (activeDOMObjectsAreStopped())
            m_defaultTaskGroup->stopAndDiscardAllTasks();
    }
    return *m_defaultTaskGroup;
}

bool WorkerOrWorkletGlobalScope::isContextThread() const
{
    return m_contextThreadUID == Thread::currentSingleton().uid();
}

bool WorkerOrWorkletGlobalScope::isEventLoopGroupStoppedPermanently() const
{
    return m_defaultTaskGroup && m_defaultTaskGroup->isStoppedPermanently();
}

void WorkerOrWorkletGlobalScope::postTask(Task&& task)
{
    RefPtr thread = workerOrWorkletThread();
    ASSERT(thread);
    if (thread)
        thread->runLoop().postTask(WTF::move(task));
}

void WorkerOrWorkletGlobalScope::postTaskForMode(Task&& task, const String& mode)
{
    RefPtr thread = workerOrWorkletThread();
    ASSERT(thread);
    if (thread)
        thread->runLoop().postTaskForMode(WTF::move(task), mode);
}

OptionSet<NoiseInjectionPolicy> WorkerOrWorkletGlobalScope::noiseInjectionPolicies() const
{
    OptionSet<NoiseInjectionPolicy> policies;
    if (m_advancedPrivacyProtections.contains(AdvancedPrivacyProtections::FingerprintingProtections))
        policies.add(NoiseInjectionPolicy::Minimal);
    if (m_advancedPrivacyProtections.contains(AdvancedPrivacyProtections::ScriptTrackingPrivacy))
        policies.add(NoiseInjectionPolicy::Enhanced);
    return policies;
}

RefPtr<WorkerOrWorkletThread> WorkerOrWorkletGlobalScope::workerOrWorkletThread() const
{
    return m_thread.get();
}

void WorkerOrWorkletGlobalScope::applyContentSecurityPolicyResponseHeaders(const ContentSecurityPolicyResponseHeaders& contentSecurityPolicyResponseHeaders)
{
    protect(contentSecurityPolicy())->didReceiveHeaders(contentSecurityPolicyResponseHeaders, String { });
}

} // namespace WebCore
