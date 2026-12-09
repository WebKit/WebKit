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
#include "GCAllocation.h"

#include "CommonVM.h"
#include "EventTarget.h"
#include "EventTargetInlines.h"
#include "GCDOMHeap.h"
#include "GCFinalization.h"
#include "GCMember.h"
#include "JSDOMGlobalObject.h"
#include "JSDOMWrapperCache.h"
#include "Node.h"
#include <JavaScriptCore/DeferGC.h>
#include <JavaScriptCore/HeapCellInlines.h>
#include <JavaScriptCore/IsoHeapCellType.h>
#include <JavaScriptCore/IsoSubspaceInlines.h>
#include <JavaScriptCore/JSCInlines.h>
#include <JavaScriptCore/LocalAllocatorInlines.h>
#include <JavaScriptCore/MarkedBlockInlines.h>
#include <wtf/DataLog.h>
#include <wtf/HashMap.h>
#include <wtf/MainThread.h>
#include <wtf/MonotonicTime.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/RunLoop.h>
#include <wtf/ThreadSpecific.h>
#include <wtf/text/StringToIntegerConversion.h>

#if PLATFORM(IOS_FAMILY)
#include "WebCoreThread.h"
#endif

#include "ElementData.h"
#include "ElementRareData.h"
#include "GCNodeAllocation.h"
#include "GarbageCollectionController.h"
#include "NodeRareData.h"

namespace WebCore {

// Hot per-thread state: trivially destructible, so plain thread_local.
static thread_local JSC::VM* t_defaultDOMVM { nullptr };
static thread_local JSC::VM* t_overrideDOMVM { nullptr };
static thread_local GCExposureScope* t_exposureScope { nullptr };
// The GC-destructor scope of other VMs' cells (GCSweepScope; commonVM()'s is g_mainVMGCDestructorScope).
static thread_local unsigned t_gcDestructorDepth { 0 };
static thread_local JSC::VM* t_sweepingVM { nullptr };
// The subspaces of the cells whose GC destructors are running on this thread, outermost first.
static constexpr unsigned maxTrackedGCDestructorDepth = MainVMGCDestructorScope::maxTrackedDepth;
static thread_local std::array<const JSC::Subspace*, maxTrackedGCDestructorDepth> t_destroyingSubspaces { };
#if ASSERT_ENABLED
static thread_local std::array<const JSC::JSCell*, maxTrackedGCDestructorDepth> t_destroyingCells { };
#endif
static thread_local bool t_hasDeferredWork { false };

unsigned g_mainThreadGCAllocationSlowPathReasons;
Thread* g_mainThreadForGCAllocation;
#if OS(DARWIN) && !USE(WEB_THREAD) && CPU(ARM64)
uintptr_t g_mainThreadTSDBaseForGCAllocation;
#endif
JSC::JSCell* g_lastMainVMGCAllocationCell;
const GCTypeInfo* g_lastMainVMGCAllocationType;
static constexpr bool s_mainVMMutatorShouldBeFencedBeforeCommonVM = false;
const bool* g_mainVMMutatorShouldBeFenced = &s_mainVMMutatorShouldBeFencedBeforeCommonVM;
MainVMGCDestructorScope g_mainVMGCDestructorScope;
static bool s_mainThreadHasOtherDefaultDOMVM;

// The main thread allocates in commonVM(), with its inert Structures, and is not in the GC destructor of a
// commonVM() cell (allocateGCObject()'s inline path).
static ALWAYS_INLINE bool isPlainMainThreadForGCAllocation()
{
    return isMainThreadForGCAllocation() && !g_mainThreadGCAllocationSlowPathReasons;
}

static void addMainThreadGCAllocationSlowPathReason()
{
    ++g_mainThreadGCAllocationSlowPathReasons;
}

static void removeMainThreadGCAllocationSlowPathReason()
{
    ASSERT(g_mainThreadGCAllocationSlowPathReasons);
    --g_mainThreadGCAllocationSlowPathReasons;
}

namespace {

// One queue per VM: the work deferred by the GC destructors of that VM's cells. A thread can have
// several VMs (the main thread: the main VM and paint worklet VMs), and draining one VM's queue (paint
// worklet teardown) must not run another's (a main-world document's last deref).
struct DeferredGCWorkQueue {
    JSC::VM* vm { nullptr }; // null once the VM is destroyed with work left
    Vector<std::pair<void*, void (*)(void*)>> derefs;
    Vector<Function<void()>> work;
    bool isDraining { false };
    bool drainIsScheduled { false }; // on the VM's run loop

    bool isEmpty() const { return derefs.isEmpty() && work.isEmpty(); }
};

struct DeferredGCWork {
    // Few entries (one per VM on this thread), looked up by VM each time: running the work can add or
    // remove entries.
    Vector<DeferredGCWorkQueue> queues;
};

} // namespace

static DeferredGCWork& deferredGCWork()
{
    static LazyNeverDestroyed<ThreadSpecific<DeferredGCWork>> s_work;
    static std::once_flag s_onceFlag;
    std::call_once(s_onceFlag, [] {
        s_work.construct();
    });
    return *s_work.get();
}

// iOS WebKitLegacy (phase3-spec §14.3): the UI thread and the WebThread both act as the main thread while
// holding the web lock, and both sweep commonVM() cells (both allocate nodes). The drain runs on commonVM()'s
// run loop, which is the WebThread's. So commonVM()'s queue is one queue for the process, not one per thread;
// the web lock serializes every access to it. The per-thread queues stay for the other VMs (workers, paint
// worklets), which have one thread each.
static bool s_mainVMDeferredGCWorkIsSharedForTesting;

static bool mainVMDeferredGCWorkIsShared()
{
#if PLATFORM(IOS_FAMILY)
    if (WebThreadIsEnabled())
        return true;
#endif
    return s_mainVMDeferredGCWorkIsSharedForTesting;
}

void setMainVMDeferredGCWorkIsSharedForTesting(bool shared)
{
    s_mainVMDeferredGCWorkIsSharedForTesting = shared;
}

static DeferredGCWorkQueue& sharedMainVMDeferredGCWorkQueue()
{
    static NeverDestroyed<DeferredGCWorkQueue> queue;
    queue->vm = commonVMOrNull();
    return queue;
}

static bool isSharedMainVM(JSC::VM* vm)
{
    return vm && vm == commonVMOrNull() && mainVMDeferredGCWorkIsShared();
}

static DeferredGCWorkQueue* threadDeferredGCWorkQueueIfExists(JSC::VM* vm)
{
    for (auto& queue : deferredGCWork().queues) {
        if (queue.vm == vm)
            return &queue;
    }
    return nullptr;
}

static DeferredGCWorkQueue* deferredGCWorkQueueIfExists(JSC::VM* vm)
{
    if (isSharedMainVM(vm))
        return &sharedMainVMDeferredGCWorkQueue();
    return threadDeferredGCWorkQueueIfExists(vm);
}

static DeferredGCWorkQueue& deferredGCWorkQueue(JSC::VM* vm)
{
    if (auto* queue = deferredGCWorkQueueIfExists(vm))
        return *queue;
    auto& queues = deferredGCWork().queues;
    queues.append(DeferredGCWorkQueue { vm, { }, { }, false, false });
    return queues.last();
}

// MARK: - GCTypeInfo

const JSC::IsoHeapCellType& GCTypeInfo::heapCellType() const
{
    if (auto* type = lazyHeapCellType.load(std::memory_order_acquire))
        return *type;
    auto* newType = new JSC::IsoHeapCellType(JSC::NeedsDestruction, destroy, this);
    JSC::IsoHeapCellType* expected = nullptr;
    if (lazyHeapCellType.compare_exchange_strong(expected, newType, std::memory_order_acq_rel))
        return *newType;
    delete newType;
    return *expected;
}

const GCTypeInfo* GCTypeInfo::tryForCell(const JSC::JSCell* cell)
{
    auto* type = JSC::IsoHeapCellType::tryFrom(cell->subspace()->heapCellType());
    if (!type)
        return nullptr;
    return static_cast<const GCTypeInfo*>(type->clientData());
}

const GCTypeInfo& GCTypeInfo::forCell(const JSC::JSCell* cell)
{
    auto* info = tryForCell(cell);
    RELEASE_ASSERT(info);
    return *info;
}

JSC::Structure* getGCDOMStructure(JSDOMGlobalObject& globalObject, const JSC::ClassInfo* classInfo, JSC::Structure* (*createStructure)(JSC::VM&, JSC::JSGlobalObject*, JSC::JSValue), JSC::JSObject* (*createPrototype)(JSC::VM&, JSDOMGlobalObject&))
{
    if (auto* structure = getCachedDOMStructure(globalObject, classInfo))
        return structure;
    auto& vm = globalObject.vm();
    return cacheDOMStructure(globalObject, createStructure(vm, &globalObject, createPrototype(vm, globalObject)), classInfo);
}

// MARK: - VM selection (D9)

JSC::VM* currentThreadDOMVMIfExists()
{
    if (isPlainMainThreadForGCAllocation()) [[likely]]
        return &commonVM();
    if (auto* scope = t_exposureScope)
        return &scope->vm();
    if (auto* vm = t_overrideDOMVM)
        return vm;
    if (auto* vm = t_defaultDOMVM)
        return vm;
    if (isMainThread())
        return &commonVM();
    return nullptr;
}

JSC::VM& currentThreadDOMVM()
{
    auto* vm = currentThreadDOMVMIfExists();
    RELEASE_ASSERT_WITH_MESSAGE(vm, "This thread has no DOM VM: use setThreadDefaultDOMVM() or GCDOMVMScope");
    return *vm;
}

void setThreadDefaultDOMVM(JSC::VM* vm)
{
    t_defaultDOMVM = vm;
    if (!isMainThread())
        return;
    // Worker and worklet threads only, in practice. The main thread's default is commonVM().
    bool hasOtherDefaultDOMVM = vm && vm != commonVMOrNull();
    if (hasOtherDefaultDOMVM == s_mainThreadHasOtherDefaultDOMVM)
        return;
    s_mainThreadHasOtherDefaultDOMVM = hasOtherDefaultDOMVM;
    if (hasOtherDefaultDOMVM)
        addMainThreadGCAllocationSlowPathReason();
    else
        removeMainThreadGCAllocationSlowPathReason();
}

// A scope for commonVM() changes nothing (EventAllocationScope in a main-world global object). Another VM
// on the main thread is a paint worklet's.
GCDOMVMScope::GCDOMVMScope(JSC::VM& vm)
    : m_previous(t_overrideDOMVM)
    , m_disablesMainThreadFastPath(&vm != commonVMOrNull() && isMainThread())
{
    t_overrideDOMVM = &vm;
    if (m_disablesMainThreadFastPath)
        addMainThreadGCAllocationSlowPathReason();
}

GCDOMVMScope::~GCDOMVMScope()
{
    t_overrideDOMVM = m_previous;
    if (m_disablesMainThreadFastPath)
        removeMainThreadGCAllocationSlowPathReason();
}

// commonVM() is used on the main thread only.
GCExposureScope::GCExposureScope(JSC::VM& vm, JSC::Structure& structure)
    : m_vm(vm)
    , m_structure(structure)
    , m_previous(t_exposureScope)
    , m_disablesMainThreadFastPath(&vm == commonVMOrNull() || isMainThread())
{
    ASSERT(structure.realm());
    t_exposureScope = this;
    if (m_disablesMainThreadFastPath)
        addMainThreadGCAllocationSlowPathReason();
}

GCExposureScope::~GCExposureScope()
{
    ASSERT(t_exposureScope == this);
    t_exposureScope = m_previous;
    if (m_disablesMainThreadFastPath)
        removeMainThreadGCAllocationSlowPathReason();
}

JSC::Structure* GCExposureScope::consumeFor(const GCTypeInfo& info)
{
    if (m_consumed || m_structure.classInfoForCells() != info.jsClassInfo)
        return nullptr;
    m_consumed = true;
    return &m_structure;
}

// MARK: - Sweep time (P3XW)

// Sweep time is any code that runs inside the JS heap rather than as the mutator: a GC destructor, a JS
// wrapper's destructor or a weak handle finalizer run by a sweep (the lazy sweep inside an allocation, the
// incremental sweeper, the collection epilogue's eager sweep), or a collection's callbacks. JSC's allocator
// slow path cannot be entered there (AllocatingScope RELEASE_ASSERTs that the mutator is Running), so an
// allocation at sweep time crashes whenever the free list it pops is empty: GC-dependent, about 1 in 4 runs
// for the svg/as-image Page teardowns. Work that may allocate goes to deferUntilAfterSweep().
static bool isAtSweepTime(JSC::VM* vm)
{
    return isInGCDestructor() || (vm && vm->heap.mutatorState() != JSC::MutatorState::Running);
}

bool isAtSweepTime()
{
    if (isInGCDestructor())
        return true;
    // Never create commonVM() here.
    if (isMainThread() && !commonVMOrNull() && !t_overrideDOMVM && !t_defaultDOMVM)
        return false;
    return isAtSweepTime(currentThreadDOMVMIfExists());
}

// The deterministic check: every GC DOM allocation at sweep time crashes, not only those that find their
// free list empty. On in Debug, under --gc-stress (which sets JSC's forceGCSlowPaths), and with
// WEBKIT_GC_DOM_CHECK_SWEEP_ALLOCATION=1 (0 turns it off). The main thread's inline path cannot check, so
// while the check is on every main-thread allocation takes allocateGCObjectImpl().
static bool shouldCheckSweepTimeAllocation()
{
    static bool shouldCheck = [] {
        bool check = ASSERT_ENABLED || JSC::Options::forceGCSlowPaths();
        if (const char* value = getenv("WEBKIT_GC_DOM_CHECK_SWEEP_ALLOCATION")) {
            if (auto result = parseInteger<int>(StringView::fromLatin1(value)))
                check = *result;
        }
        return check;
    }();
    return shouldCheck;
}

static bool s_mainThreadHasSweepTimeAllocationCheckReason;

static ASCIILiteral mutatorStateName(JSC::MutatorState state)
{
    switch (state) {
    case JSC::MutatorState::Running:
        return "Running"_s;
    case JSC::MutatorState::Allocating:
        return "Allocating"_s;
    case JSC::MutatorState::Sweeping:
        return "Sweeping"_s;
    case JSC::MutatorState::Collecting:
        return "Collecting"_s;
    }
    return "?"_s;
}

static NEVER_INLINE void checkAllocationIsNotAtSweepTime(JSC::VM& vm, const GCTypeInfo& info)
{
    if (isMainThreadForGCAllocation() && !s_mainThreadHasSweepTimeAllocationCheckReason) {
        s_mainThreadHasSweepTimeAllocationCheckReason = true;
        addMainThreadGCAllocationSlowPathReason();
    }
    if (!isAtSweepTime(&vm)) [[likely]]
        return;
    WTFLogAlways("GC DOM: a %s is allocated at sweep time (mutator state %s%s). Sweep-time code must not allocate GC objects: move the work to deferUntilAfterSweep() (P3XW).",
        info.jsClassInfo->className.characters(), mutatorStateName(vm.heap.mutatorState()).characters(), isInGCDestructor() ? ", in a GC destructor" : "");
    WTFReportBacktrace();
    RELEASE_ASSERT_NOT_REACHED_WITH_MESSAGE("GC DOM object allocated at sweep time (P3XW)");
}

// MARK: - Allocation (§3.2)

// The inline path of allocateGCObject() pops this, as the JIT pops the LocalAllocator's free list.
static JSC::FreeList* freeListOf(JSC::GCClient::IsoSubspace& client, const GCTypeInfo& info)
{
    auto* localAllocator = client.allocatorFor(info.cellSize, JSC::AllocatorForMode::MustAlreadyHaveAllocator).localAllocator();
    return std::bit_cast<JSC::FreeList*>(std::bit_cast<uintptr_t>(localAllocator) + JSC::LocalAllocator::offsetOfFreeList());
}

// The first word that JSCell(VM&, Structure*) writes (GCTypeInfo::mainVMInertHeaderWord). The inert Structure never
// changes: Dpin roots it (GCDOMHeap::visitRoots()), and a Structure's type info blob is written only when the Structure
// is created.
static uint64_t inertCellHeaderWord(JSC::Structure& structure)
{
    static_assert(!JSC::JSCell::structureIDOffset() && sizeof(JSC::StructureID) == 4 && JSC::JSCell::indexingTypeAndMiscOffset() == 4 && JSC::JSCell::cellStateOffset() == 7);
    static_assert(JSC::JSObject::butterflyOffset() == 8);
    return static_cast<uint64_t>(structure.id().bits()) | static_cast<uint64_t>(structure.typeInfoBlob()) << 32;
}

void* allocateGCObjectImpl(const GCTypeInfo& info)
{
    // 1. VM selection and checks. The plain main thread is the common case: allocateGCObject() comes here
    // when the free list is empty or on the first allocation of the type.
    bool isPlainMainThread = isPlainMainThreadForGCAllocation();
    auto& vm = isPlainMainThread ? commonVM() : currentThreadDOMVM();
    ASSERT(vm.heap.currentThreadMayAllocate());
    RELEASE_ASSERT_WITH_MESSAGE(!vm.heap.isShuttingDown(), "GC DOM objects must not be allocated while their heap shuts down");
    ASSERT(!JSC::AssertNoGC::isInEffectOnCurrentThread());
    if (shouldCheckSweepTimeAllocation()) [[unlikely]]
        checkAllocationIsNotAtSweepTime(vm, info);

    // 2. Subspace (lazily created).
    auto& space = gcDOMHeap(vm).spaceFor(info);
    auto* client = space.client.get();

    // An allocation must not run while a block is being swept (P3XW, checked above when the check is on):
    // JSC's slow path RELEASE_ASSERTs then. Where one still does and finds its free list non-empty, it must
    // at least not re-enter the allocator of a subspace whose block is being swept on this thread (D11): the
    // sweep may be building that allocator's free list. Every cell of a GC DOM subspace is destroyed inside a GC destructor, so
    // the subspaces whose blocks are being swept are among the destroying ones. (A GC cannot start
    // while the heap is sweeping, and other subspaces' blocks are claimed by their sweeper.)
    // On the plain main thread, no commonVM() cell is being destroyed, and the cells of other VMs that may be
    // are in other subspaces.
    if (!isPlainMainThread && isInGCDestructor()) [[unlikely]] {
        RELEASE_ASSERT_WITH_MESSAGE(t_gcDestructorDepth <= maxTrackedGCDestructorDepth, "GC destructors nested too deeply to allocate GC DOM objects");
        for (unsigned i = 0; i < t_gcDestructorDepth; ++i)
            RELEASE_ASSERT_WITH_MESSAGE(t_destroyingSubspaces[i] != space.server.get(), "A GC DOM object must not be allocated in a subspace whose cell is being destroyed (D11)");
        // commonVM()'s scope names the classes: one subspace per class in a VM. Only the thread that acts as the main
        // thread allocates in commonVM().
        if (auto& mainScope = g_mainVMGCDestructorScope; &vm == commonVMOrNull() && mainScope.depth) {
            RELEASE_ASSERT_WITH_MESSAGE(mainScope.depth <= MainVMGCDestructorScope::maxTrackedDepth, "GC destructors nested too deeply to allocate GC DOM objects");
            for (unsigned i = 0; i < mainScope.depth; ++i)
                RELEASE_ASSERT_WITH_MESSAGE(mainScope.types[i] != &info, "A GC DOM object must not be allocated in a subspace whose cell is being destroyed (D11)");
        }
    }

    // 3. Structure: born exposed, or inert.
    JSC::Structure* structure = space.inertStructure;
    if (!isPlainMainThread) {
        if (auto* scope = t_exposureScope; scope && &scope->vm() == &vm) {
            if (auto* exposedStructure = scope->consumeFor(info))
                structure = exposedStructure;
        }
    }
    ASSERT(structure);

    // The inline path's slot (GCTypeInfo::mainVMFreeList). The subspace and its allocator live as long as
    // commonVM().
    if (!info.mainVMFreeList && &vm == commonVMOrNull()) [[unlikely]] {
        info.mainVMInertStructure = space.inertStructure;
        if (info.hasTrivialConstructCell) // Before the free list, which turns the inline path on.
            info.mainVMInertHeaderWord = inertCellHeaderWord(*space.inertStructure);
        info.mainVMFreeList = freeListOf(*client, info);
    }

    // 4. The safepoint: a GC, lazy sweep of this subspace or the epilogue may run here.
    auto* cell = static_cast<JSC::JSCell*>(client->allocate(vm, info.cellSize, nullptr, JSC::AllocationFailureMode::Assert));

    // 5. Install a valid header. No safepoint between 4 and 5.
#if ENABLE(GC_VALIDATION)
    ASSERT(!vm.isInitializingObject());
    vm.setInitializingObjectClass(info.jsClassInfo);
#endif
    info.constructJSCell(cell, vm, structure);
#if ASSERT_ENABLED
    // The inline path writes this header itself (constructInertMainVMCell()).
    if (info.mainVMInertHeaderWord && structure == info.mainVMInertStructure) {
        uint64_t header;
        memcpySpan(asMutableByteSpan(header), unsafeMakeSpan(std::bit_cast<const uint8_t*>(cell), sizeof(header)));
        ASSERT(header == info.mainVMInertHeaderWord);
        ASSERT(!static_cast<JSC::JSObject*>(cell)->butterfly());
    }
#endif
    if (&vm == commonVMOrNull()) {
        g_lastMainVMGCAllocationCell = cell;
        g_lastMainVMGCAllocationType = &info;
    }

    // 6. Zero the body.
    auto* body = cellBody(cell);
    unpoisonGCObjectMemory(body, info.cellSize);
    memsetSpan(unsafeMakeSpan(static_cast<uint8_t*>(body), info.cellSize - 16), 0);

    // 7. Deferred work queued by the sweep that may have run in step 4 is not drained here: it
    // runs destructors (a node's or a document's last deref), and an allocation site cannot
    // expect that. Code that creates an event while it iterates Document::allDocuments(), for
    // example, would see the set change under it. The work runs from the run loop.

    // 8.
    return body;
}

// MARK: - Destruction and deferred work (D11)

void enterGCDestructorOfOtherVMCell(JSC::JSCell* cell)
{
    ASSERT(!isMainVMGCCell(cell));
    if (t_gcDestructorDepth < maxTrackedGCDestructorDepth) {
        t_destroyingSubspaces[t_gcDestructorDepth] = cell->subspace();
#if ASSERT_ENABLED
        t_destroyingCells[t_gcDestructorDepth] = cell;
#endif
    }
    if (!t_gcDestructorDepth++)
        t_sweepingVM = &cell->vm();
}

void exitGCDestructorOfOtherVMCell()
{
    ASSERT(t_gcDestructorDepth);
    if (!--t_gcDestructorDepth)
        t_sweepingVM = nullptr;
}

// On the thread that acts as the main thread: the main thread, or on iOS the web lock holder (isMainThread()). The
// testing switch for the shared main VM queue lets another thread stand for the UI thread holding the web lock
// (not WebThreadIsEnabled(): that is true on every thread, workers included).
static bool isInMainVMGCDestructor()
{
    return (isMainThreadForGCAllocation() || s_mainVMDeferredGCWorkIsSharedForTesting) && g_mainVMGCDestructorScope.depth;
}

bool isInGCDestructor()
{
    return isInMainVMGCDestructor() || t_gcDestructorDepth;
}

#if ASSERT_ENABLED
bool isGCCellBeingDestroyedForDebugging(const JSC::JSCell* cell)
{
    for (unsigned i = 0; i < std::min(t_gcDestructorDepth, maxTrackedGCDestructorDepth); ++i) {
        if (t_destroyingCells[i] == cell)
            return true;
    }
    if (isInMainVMGCDestructor()) {
        auto& mainScope = g_mainVMGCDestructorScope;
        for (unsigned i = 0; i < std::min(mainScope.depth, MainVMGCDestructorScope::maxTrackedDepth); ++i) {
            if (mainScope.cells[i] == cell)
                return true;
        }
    }
    return false;
}
#endif

#if !ASSERT_ENABLED && ASAN_ENABLED
void reportGCObjectDestroyedWhilePinned(JSC::JSCell* cell, ASCIILiteral className, unsigned pinCount)
{
    // As assertGCObjectIsDestroyable(): only VM shutdown destroys pinned objects.
    if (cell->vm().heap.isShuttingDown())
        return;
    WTFLogAlways("GC DOM (ASan): a pinned %s (cell %p, %u pins) is destroyed by the GC; releasing a pin is a use after poison", className.characters(), cell, pinCount);
    WTFReportBacktrace();
}
#endif

#if ASSERT_ENABLED
void assertGCObjectIsDestroyable(JSC::JSCell* cell, unsigned pinCount)
{
    // At normal sweep an object is unmarked, so it has no pin. A pinned object is destroyed
    // only by VM shutdown (lastChanceToFinalize): a leaked pin (spec §3.6).
    ASSERT_WITH_MESSAGE(!pinCount || cell->vm().heap.isShuttingDown(), "Destroying a pinned GC DOM object");
}
#endif

// The VM whose cell's destructor is running. Only GC destructors defer work.
static JSC::VM* deferringVM()
{
    if (isInMainVMGCDestructor())
        return commonVMOrNull();
    if (auto* vm = t_sweepingVM)
        return vm;
    return currentThreadDOMVMIfExists();
}

// Per VM (R7): a thread that drains another thread's work (the WebThread, the shared main VM queue) must
// not suppress that thread's own drain.
static void scheduleDeferredGCWorkDrain(JSC::VM* vm)
{
    if (!isSharedMainVM(vm))
        t_hasDeferredWork = true;
    if (!vm)
        return;
    auto& queue = deferredGCWorkQueue(vm);
    if (queue.drainIsScheduled)
        return;
    queue.drainIsScheduled = true;
    // The VM pointer is only compared: the VM may be gone when the task runs. The task clears the flag of
    // the queue it was posted for, even if sharing was switched since (testing): otherwise that queue would
    // never post a drain again.
    vm->runLoop().dispatch([vm, isShared = isSharedMainVM(vm)] {
        if (auto* queue = isShared ? &sharedMainVMDeferredGCWorkQueue() : threadDeferredGCWorkQueueIfExists(vm))
            queue->drainIsScheduled = false;
        drainDeferredGCWorkFromRunLoop();
    });
}

static bool sharedMainVMQueueHasWork()
{
    return mainVMDeferredGCWorkIsShared() && isMainThread() && !sharedMainVMDeferredGCWorkQueue().isEmpty();
}

void deferDeref(void* object, void (*deref)(void*))
{
    auto* vm = deferringVM();
    deferredGCWorkQueue(vm).derefs.append({ object, deref });
    scheduleDeferredGCWorkDrain(vm);
}

void deferUntilAfterSweep(Function<void()>&& function)
{
    // At sweep time (a GC destructor, then t_sweepingVM names the run loop that drains the queue; or
    // a JS wrapper destructor, weak finalizer or GC callback inside the heap) the work waits for the run
    // loop. Anywhere else it can run now. Queuing it would also lose it on a thread that has no DOM VM
    // to schedule the drain on.
    if (!isAtSweepTime()) {
        function();
        return;
    }
    auto* vm = deferringVM();
    deferredGCWorkQueue(vm).work.append(WTF::move(function));
    scheduleDeferredGCWorkDrain(vm);
}

// MARK: - Draining

// A drain posted to the run loop (scheduleDeferredGCWorkDrain(), the death callbacks' task) stops after this
// long and posts a task for the rest, so that one drain cannot tear down an unbounded amount of DOM (a
// DOMParser document, a detached subtree) in a single run loop turn. Only commonVM()'s queue is sliced: it
// is the one that holds DOM teardown, its VM is never destroyed, and the rest runs from the next task. The
// other drains (drainDeferredGCWork(), garbageCollectNow(), VM teardown, the worker run loop) run to the end.
// A single deref is never split, so a drain can still exceed the slice by one teardown.
// WEBKIT_GC_DOM_DEFERRED_WORK_SLICE_MS overrides the default; 0 disables slicing.
static constexpr Seconds defaultDeferredGCWorkTimeSlice = 4_ms;
static std::optional<Seconds> s_deferredGCWorkTimeSliceForTesting;

static Seconds deferredGCWorkTimeSlice()
{
    if (s_deferredGCWorkTimeSliceForTesting) [[unlikely]]
        return *s_deferredGCWorkTimeSliceForTesting;
    static Seconds slice = [] {
        if (const char* value = getenv("WEBKIT_GC_DOM_DEFERRED_WORK_SLICE_MS")) {
            if (auto milliseconds = parseInteger<unsigned>(StringView::fromLatin1(value)))
                return Seconds::fromMilliseconds(*milliseconds);
        }
        return defaultDeferredGCWorkTimeSlice;
    }();
    return slice;
}

void setDeferredGCWorkTimeSliceForTesting(std::optional<Seconds> slice)
{
    s_deferredGCWorkTimeSliceForTesting = slice;
}

// WEBKIT_GC_DOM_LOG_DEFERRED_WORK=1 logs every drain of a queue (dataLog), with its duration: the main-thread
// jank that DOM teardown at sweep can cause (M2).
static bool shouldLogDeferredGCWork()
{
    static bool shouldLog = [] {
        if (const char* value = getenv("WEBKIT_GC_DOM_LOG_DEFERRED_WORK")) {
            if (auto result = parseInteger<int>(StringView::fromLatin1(value)); result && *result)
                return true;
        }
        return false;
    }();
    return shouldLog;
}

static unsigned s_deferredGCWorkSliceCountForTesting;

unsigned deferredGCWorkSliceCountForTesting()
{
    return s_deferredGCWorkSliceCountForTesting;
}

enum class DrainResult : uint8_t { NothingToDo, Drained, OutOfTime };

// Puts batch[begin...] back in front of what was queued while the batch ran.
template<typename T> static void requeueUnprocessed(Vector<T>& queued, Vector<T>& batch, size_t begin)
{
    if (begin == batch.size())
        return;
    Vector<T> merged;
    merged.reserveInitialCapacity(batch.size() - begin + queued.size());
    for (size_t index = begin; index < batch.size(); ++index)
        merged.append(WTF::move(batch[index]));
    for (auto& item : queued)
        merged.append(WTF::move(item));
    queued = WTF::move(merged);
}

// NothingToDo if the queue does not exist, is empty, or is being drained further up the stack. With a
// deadline, OutOfTime leaves the rest in the queue, in order.
static DrainResult drainDeferredGCWorkQueue(JSC::VM* vm, std::optional<MonotonicTime> deadline = std::nullopt)
{
    auto* queue = deferredGCWorkQueueIfExists(vm);
    if (!queue || queue->isDraining || queue->isEmpty())
        return DrainResult::NothingToDo;
    queue->isDraining = true;

    bool shouldLog = shouldLogDeferredGCWork();
    auto start = shouldLog ? MonotonicTime::now() : MonotonicTime { };
    size_t derefCount = 0;
    size_t functionCount = 0;
    // Checking the clock costs about as much as a cheap deref, so check every few items. Every drain
    // makes progress.
    static constexpr size_t itemsBetweenDeadlineChecks = 8;
    auto isOutOfTime = [&] {
        size_t processed = derefCount + functionCount;
        return deadline && processed && !(processed % itemsBetweenDeadlineChecks) && MonotonicTime::now() >= *deadline;
    };

    auto result = DrainResult::Drained;
    while (true) {
        // The work can add queues (moving this one) or destroy this queue's VM.
        queue = deferredGCWorkQueueIfExists(vm);
        if (!queue || queue->isEmpty())
            break;
        auto derefs = std::exchange(queue->derefs, { });
        auto work = std::exchange(queue->work, { });
        size_t derefIndex = 0;
        size_t workIndex = 0;
        for (; derefIndex < derefs.size() && !isOutOfTime(); ++derefIndex, ++derefCount)
            derefs[derefIndex].second(derefs[derefIndex].first);
        if (derefIndex == derefs.size()) {
            for (; workIndex < work.size() && !isOutOfTime(); ++workIndex, ++functionCount)
                work[workIndex]();
        }
        if (derefIndex == derefs.size() && workIndex == work.size())
            continue;
        // Out of time. Only commonVM()'s queue has a deadline, and that VM is never destroyed.
        queue = deferredGCWorkQueueIfExists(vm);
        RELEASE_ASSERT(queue);
        requeueUnprocessed(queue->derefs, derefs, derefIndex);
        requeueUnprocessed(queue->work, work, workIndex);
        result = DrainResult::OutOfTime;
        break;
    }
    if ((queue = deferredGCWorkQueueIfExists(vm)))
        queue->isDraining = false;

    if (shouldLog) [[unlikely]] {
        size_t left = queue ? queue->derefs.size() + queue->work.size() : 0;
        dataLogLn("GC DOM deferred work: ", (MonotonicTime::now() - start).milliseconds(), " ms, ", derefCount, " derefs, ", functionCount, " functions, ",
            vm && vm == commonVMOrNull() ? "main VM" : "other VM", deadline ? ", sliced" : "", result == DrainResult::OutOfTime ? ", out of time, " : ", ", left, " left");
    }
    return result;
}

void enqueueDeferredGCWork(JSC::VM& vm, Function<void()>&& function)
{
    deferredGCWorkQueue(&vm).work.append(WTF::move(function));
    scheduleDeferredGCWorkDrain(&vm);
}

// With a deadline, commonVM()'s queue stops there, and a task is posted for the rest.
static void drainAllDeferredGCWork(std::optional<MonotonicTime> mainVMDeadline)
{
    if ((!t_hasDeferredWork && !sharedMainVMQueueHasWork()) || isInGCDestructor())
        return;
    auto deadlineFor = [&](JSC::VM* vm) -> std::optional<MonotonicTime> {
        if (vm && vm == commonVMOrNull())
            return mainVMDeadline;
        return std::nullopt;
    };
    bool queueIsBusy = false;
    bool isOutOfTime = false;
    while (true) {
        if (sharedMainVMQueueHasWork()) {
            auto result = drainDeferredGCWorkQueue(commonVMOrNull(), mainVMDeadline);
            if (result == DrainResult::OutOfTime) {
                isOutOfTime = true;
                break;
            }
            if (result == DrainResult::Drained)
                continue;
            queueIsBusy = true;
        }
        JSC::VM* vmToDrain = nullptr;
        bool foundWork = false;
        queueIsBusy = false;
        for (auto& queue : deferredGCWork().queues) {
            if (queue.isEmpty())
                continue;
            if (queue.isDraining) {
                queueIsBusy = true;
                continue;
            }
            vmToDrain = queue.vm;
            foundWork = true;
            break;
        }
        if (!foundWork)
            break;
        if (drainDeferredGCWorkQueue(vmToDrain, deadlineFor(vmToDrain)) == DrainResult::OutOfTime) {
            isOutOfTime = true;
            break;
        }
    }
    if (isOutOfTime) {
        // The flag stays: the rest of commonVM()'s queue, and maybe other queues, wait for the next task.
        ++s_deferredGCWorkSliceCountForTesting;
        scheduleDeferredGCWorkDrain(commonVMOrNull());
        return;
    }
    // A queue that is being drained further up the stack keeps the flag: that drain empties it.
    if (!queueIsBusy)
        t_hasDeferredWork = false;
}

void drainDeferredGCWork()
{
    drainAllDeferredGCWork(std::nullopt);
}

void drainDeferredGCWorkFromRunLoop()
{
    auto slice = deferredGCWorkTimeSlice();
    drainAllDeferredGCWork(slice ? std::optional { MonotonicTime::now() + slice } : std::nullopt);
}

void drainDeferredGCWork(JSC::VM& vm)
{
    if ((!t_hasDeferredWork && !isSharedMainVM(&vm)) || isInGCDestructor())
        return;
    drainDeferredGCWorkQueue(&vm);
}

void didDestroyVMForDeferredGCWork(JSC::VM& vm)
{
    // commonVM() is never destroyed.
    if (isSharedMainVM(&vm))
        return;
    auto& queues = deferredGCWork().queues;
    auto index = queues.findIf([&](auto& queue) { return queue.vm == &vm; });
    if (index == notFound)
        return;
    if (queues[index].isEmpty() && !queues[index].isDraining) {
        queues.removeAt(index);
        return;
    }
    // Work left (the VM was destroyed while its queue was being drained): it no longer needs the VM.
    // It moves to the queue of no VM, which drainDeferredGCWork() runs.
    auto orphanIndex = queues.findIf([](auto& queue) { return !queue.vm; });
    if (orphanIndex == notFound) {
        queues[index].vm = nullptr;
        queues[index].isDraining = false;
        return;
    }
    auto derefs = std::exchange(queues[index].derefs, { });
    auto work = std::exchange(queues[index].work, { });
    queues.removeAt(index);
    auto& orphans = *deferredGCWorkQueueIfExists(nullptr);
    orphans.derefs.appendVector(derefs);
    for (auto& function : work)
        orphans.work.append(WTF::move(function));
}

// MARK: - Finalization registry (GCFinalization.h)

void runAfterDeathOfGCCell(JSC::JSCell* cell, Function<void()>&& callback)
{
    gcDOMHeap(cell->vm()).appendDeathCallback(cell, WTF::move(callback));
}

// MARK: - Weak pointer factory verifier (GCObject.h)

bool g_shouldVerifyGCWeakPtrFactories;

void verifyGCWeakPtrFactory(const void* factory)
{
    // Like currentThreadDOMVMIfExists(), but never creates commonVM().
    JSC::VM* vm = t_exposureScope ? &t_exposureScope->vm() : t_overrideDOMVM ? t_overrideDOMVM : t_defaultDOMVM;
    if (!vm && isMainThread())
        vm = commonVMOrNull();
    if (!vm || !vm->heap.hasAccess())
        return;
    auto* cell = gcDOMHeap(*vm).cellContaining(factory);
    if (!cell)
        return;
    auto& info = GCTypeInfo::forCell(cell);
    if (!info.ownsWeakPtrFactory) {
        // A class that clears its weak pointers with gcClearWeakPointers() cannot be checked.
        if (info.clearAllWeakPointers)
            return;
    } else if (info.ownsWeakPtrFactory(cellBody(cell), factory))
        return;
    dataLogLn("GC DOM: ", info.name, " has a WeakPtrFactory at +", std::bit_cast<uintptr_t>(factory) - std::bit_cast<uintptr_t>(cellBody(cell)), " that is not in its GCWeakPtrBases");
    RELEASE_ASSERT_NOT_REACHED_WITH_MESSAGE("A WeakPtrFactory in a GC DOM object is not listed in its GCWeakPtrBases");
}

// MARK: - GCMember helpers

void GCMemberTraits<EventTarget>::ref(EventTarget& target)
{
    target.ref();
}

void GCMemberTraits<EventTarget>::deref(EventTarget& target)
{
    target.deref();
}

// MARK: - Node memory accounting and collection triggers (phase3-spec §14, item X5)

void reportExtraMemoryAllocatedForNode(const Node& node, size_t size)
{
    // The report can start a collection. A GC destructor (a sweep) must not; the memory is counted when
    // the node is next visited anyway.
    if (isInGCDestructor())
        return;
    // Node is the GC root of every node class, at offset 0 (cell + 16).
    auto* cell = std::bit_cast<JSC::JSCell*>(std::bit_cast<uintptr_t>(&node) - 16);
    cell->vm().heap.reportExtraMemoryAllocated(cell, size);
}

size_t nodeRareDataExtraMemoryCost(bool isElement)
{
    return isElement ? sizeof(ElementRareData) : sizeof(NodeRareData);
}

void collectGarbageSoonAfterRemovingConnectedNodes()
{
    // At most once per full collection (P5-WP). garbageCollectSoon() reports 10% of the heap's capacity as abandoned,
    // and the reports add up until the next full collection; the sum shortens both the full and the Eden collection
    // timers, which collect synchronously on the main thread. A page that replaces a large list on every input
    // (innerHTML, jQuery's html()) made dozens of reports per second, so timer collections landed in the middle of its
    // work. The removed nodes are heap cells that their allocation already counted, so one hint per cycle is enough.
    // Only node removal calls this, with commonVM()'s API lock held (on iOS, the web thread or the main thread
    // holding the web thread lock).
    static JSC::HeapVersion markingVersionAtLastReport;
    auto markingVersion = commonVM().heap.objectSpace().markingVersion();
    if (markingVersion == markingVersionAtLastReport)
        return;
    markingVersionAtLastReport = markingVersion;
    GarbageCollectionController::singleton().garbageCollectSoon();
}

#if ASSERT_ENABLED
bool gcCellIsLiveForDebugging(const JSC::JSCell* cell)
{
    if (cell->isZapped())
        return false;
    if (cell->isPreciseAllocation())
        return cell->preciseAllocation().isLive();
    return cell->markedBlock().handle().isLive(cell);
}
#endif

} // namespace WebCore
