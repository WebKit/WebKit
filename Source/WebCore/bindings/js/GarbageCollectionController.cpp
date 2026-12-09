/*
 * Copyright (C) 2007-2021 Apple Inc. All rights reserved.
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
#include "GarbageCollectionController.h"

#include "CommonVM.h"
#include "DOMWindow.h"
#include "GCAllocation.h"
#include "GCDOMHeap.h"
#include "JSHTMLDocument.h"
#include "Location.h"
#include "WorkerGlobalScope.h"
#include <JavaScriptCore/DeferGCInlines.h>
#include <JavaScriptCore/Heap.h>
#include <JavaScriptCore/HeapInlines.h>
#include <JavaScriptCore/HeapProfiler.h>
#include <JavaScriptCore/HeapSnapshotBuilder.h>
#include <JavaScriptCore/JSLock.h>
#include <JavaScriptCore/VM.h>
#include <pal/Logging.h>
#include <wtf/FileHandle.h>
#include <wtf/FileSystem.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {
using namespace JSC;

WTF_MAKE_TZONE_ALLOCATED_IMPL(GarbageCollectionController);

GarbageCollectionController& GarbageCollectionController::singleton()
{
    static NeverDestroyed<GarbageCollectionController> controller;
    return controller;
}

GarbageCollectionController::GarbageCollectionController()
    : m_GCTimer(*this, &GarbageCollectionController::gcTimerFired)
{
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [] {
        PAL::registerNotifyCallback("com.apple.WebKit.dumpGCHeap"_s, [] {
            GarbageCollectionController::singleton().dumpHeap();
        });
    });
}

void GarbageCollectionController::garbageCollectSoon()
{
    JSLockHolder lock(commonVM());
    commonVM().heap.reportAbandonedObjectGraph();
}

void GarbageCollectionController::garbageCollectOnNextRunLoop()
{
    if (!m_GCTimer.isActive())
        m_GCTimer.startOneShot(0_s);
}

void GarbageCollectionController::gcTimerFired()
{
    JSLockHolder lock(commonVM());
    commonVM().heap.collectNow(Async, CollectionScope::Full);
}

NEVER_INLINE static void collectNowAndRunDeferredWork()
{
    JSLockHolder lock(commonVM());
    if (!commonVM().heap.currentThreadIsDoingGCWork()) {
        commonVM().heap.collectNow(Sync, CollectionScope::Full);
        // A synchronous collection also sweeps. GC DOM destructors that ran in that sweep
        // deferred their refcounted releases; run them now, as a refcounted wrapper's
        // destructor would have, so that callers (tests) see the released objects gone.
        auto& domHeap = gcDOMHeap(commonVM());
        domHeap.moveDeathCallbacksOfDeadObjectsToDeferredWork();
        drainDeferredGCWork(commonVM());
        // The sweep and the deferred work released pins; drop their entries and give back the lists' unused
        // capacity before the free memory goes back to the system.
        domHeap.runListUpkeep(GCDOMHeap::ListUpkeep::All);
        WTF::releaseFastMallocFreeMemory();
    }
}

void GarbageCollectionController::garbageCollectNow()
{
    // The collection scans this thread's stack conservatively, and its frames land on the dead stack below this
    // one. Clear it first: what the caller's earlier calls left there (their loops over nodes, documents and media
    // elements) must not be a root of a collection that is meant to free everything unreachable (tests, the
    // --world-leaks check, releaseMemory()). Callers must not keep such pointers in their own frame either.
    clearDeadStackBelowCaller();
    collectNowAndRunDeferredWork();
}

void GarbageCollectionController::garbageCollectNowIfNotDoneRecently()
{
    JSLockHolder lock(commonVM());
    if (!commonVM().heap.currentThreadIsDoingGCWork())
        commonVM().heap.collectNowFullIfNotDoneRecently(Async);
}

void GarbageCollectionController::setJavaScriptGarbageCollectorTimerEnabled(bool enable)
{
    commonVM().heap.setGarbageCollectionTimerEnabled(enable);
}

void GarbageCollectionController::deleteAllCode(DeleteAllCodeEffort effort)
{
    JSLockHolder lock(commonVM());
    commonVM().deleteAllCode(effort);
}

void GarbageCollectionController::deleteAllLinkedCode(DeleteAllCodeEffort effort)
{
    JSLockHolder lock(commonVM());
    commonVM().deleteAllLinkedCode(effort);
}

void GarbageCollectionController::dumpHeapForVM(VM& vm)
{
    auto [tempFilePath, fileHandle] = FileSystem::openTemporaryFile("GCHeap"_s);
    if (!fileHandle) {
        WTFLogAlways("Dumping GC heap failed to open temporary file");
        return;
    }

    JSLockHolder lock(vm);
    sanitizeStackForVM(vm);

    String jsonData;
    {
        DeferGCForAWhile deferGC(vm); // Prevent concurrent GC from interfering with the full GC that the snapshot does.

        HeapSnapshotBuilder snapshotBuilder(vm.ensureHeapProfiler(), HeapSnapshotBuilder::SnapshotType::GCDebuggingSnapshot);
        snapshotBuilder.buildSnapshot();

        jsonData = snapshotBuilder.json();
    }

    auto utf8String = makeUTF8CString(jsonData);

    fileHandle.write(byteCast<uint8_t>(utf8String.span()));
    SAFE_WTFLOGALWAYS("Dumped GC heap to %s%s", makeUTF8CString(tempFilePath), isMainThread() ? ""_s : " for Worker"_s);
}

void GarbageCollectionController::dumpHeap()
{
    dumpHeapForVM(commonVM());
    WorkerGlobalScope::dumpGCHeapForWorkers();
}

} // namespace WebCore
