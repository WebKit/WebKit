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

static thread_local JSC::VM* t_defaultDOMVM { nullptr };
static thread_local JSC::VM* t_overrideDOMVM { nullptr };
static thread_local GCExposureScope* t_exposureScope { nullptr };
static thread_local unsigned t_gcDestructorDepth { 0 };
static thread_local JSC::VM* t_sweepingVM { nullptr };
#if ASSERT_ENABLED
static constexpr unsigned maxTrackedGCDestructorDepth = MainVMGCDestructorScope::maxTrackedDepth;
static thread_local std::array<const JSC::JSCell*, maxTrackedGCDestructorDepth> t_destroyingCells { };
#endif
static thread_local bool t_hasDeferredWork { false };

unsigned mainThreadGCAllocationSlowPathReasons;
Thread* mainThreadForGCAllocation;
#if OS(DARWIN) && !USE(WEB_THREAD) && CPU(ARM64)
uintptr_t mainThreadTSDBaseForGCAllocation;
#endif
JSC::JSCell* lastMainVMGCAllocationCell;
const GCTypeInfo* lastMainVMGCAllocationType;
static constexpr bool s_mainVMMutatorShouldBeFencedBeforeCommonVM = false;
const bool* mainVMMutatorShouldBeFenced = &s_mainVMMutatorShouldBeFencedBeforeCommonVM;
MainVMGCDestructorScope mainVMGCDestructorScope;
static bool s_mainThreadHasOtherDefaultDOMVM;

static ALWAYS_INLINE bool isPlainMainThreadForGCAllocation()
{
    return isMainThreadForGCAllocation() && !mainThreadGCAllocationSlowPathReasons;
}

static void addMainThreadGCAllocationSlowPathReason()
{
    ++mainThreadGCAllocationSlowPathReasons;
}

static void removeMainThreadGCAllocationSlowPathReason()
{
    ASSERT(mainThreadGCAllocationSlowPathReasons);
    --mainThreadGCAllocationSlowPathReasons;
}

namespace {

struct DeferredGCWorkQueue {
    JSC::VM* vm { nullptr };
    Vector<std::pair<void*, void (*)(void*)>> derefs;
    Vector<Function<void()>> work;
    bool isDraining { false };
    bool drainIsScheduled { false };

    bool isEmpty() const { return derefs.isEmpty() && work.isEmpty(); }
};

struct DeferredGCWork {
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
    bool hasOtherDefaultDOMVM = vm && vm != commonVMOrNull();
    if (hasOtherDefaultDOMVM == s_mainThreadHasOtherDefaultDOMVM)
        return;
    s_mainThreadHasOtherDefaultDOMVM = hasOtherDefaultDOMVM;
    if (hasOtherDefaultDOMVM)
        addMainThreadGCAllocationSlowPathReason();
    else
        removeMainThreadGCAllocationSlowPathReason();
}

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

static bool isAtSweepTime(JSC::VM* vm)
{
    return isInGCDestructor() || (vm && vm->heap.mutatorState() != JSC::MutatorState::Running);
}

bool isAtSweepTime()
{
    if (isInGCDestructor())
        return true;
    if (isMainThread() && !commonVMOrNull() && !t_overrideDOMVM && !t_defaultDOMVM)
        return false;
    return isAtSweepTime(currentThreadDOMVMIfExists());
}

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
    SAFE_DATALOGF("GC DOM: a %s is allocated at sweep time (mutator state %s%s). Sweep-time code must not allocate GC objects: move the work to deferUntilAfterSweep() (P3XW).\n",
        info.jsClassInfo->className, mutatorStateName(vm.heap.mutatorState()), isInGCDestructor() ? ", in a GC destructor"_s : ""_s);
    WTFReportBacktrace();
    RELEASE_ASSERT_NOT_REACHED_WITH_MESSAGE("GC DOM object allocated at sweep time (P3XW)");
}

static bool isInMainVMGCDestructor();

static NEVER_INLINE void checkAllocationIsNotOfTypeBeingSwept(const GCTypeInfo& info)
{
    auto& scope = mainVMGCDestructorScope;
    for (unsigned i = 0; i < std::min(scope.depth, MainVMGCDestructorScope::maxTrackedDepth); ++i) {
        if (scope.types[i] != &info) [[likely]]
            continue;
        SAFE_DATALOGF("GC DOM: a %s is allocated while a %s is being swept. Sweep-time code must not allocate GC objects: move the work to deferUntilAfterSweep() (P3XW).\n",
            info.jsClassInfo->className, info.jsClassInfo->className);
        WTFReportBacktrace();
        RELEASE_ASSERT_NOT_REACHED_WITH_MESSAGE("GC DOM object allocated while its type is being swept (P3XW)");
    }
}

static JSC::FreeList* freeListOf(JSC::GCClient::IsoSubspace& client, const GCTypeInfo& info)
{
    auto* localAllocator = client.allocatorFor(info.cellSize, JSC::AllocatorForMode::MustAlreadyHaveAllocator).localAllocator();
    return std::bit_cast<JSC::FreeList*>(std::bit_cast<uintptr_t>(localAllocator) + JSC::LocalAllocator::offsetOfFreeList());
}

static uint64_t inertCellHeaderWord(JSC::Structure& structure)
{
    static_assert(!JSC::JSCell::structureIDOffset() && sizeof(JSC::StructureID) == 4 && JSC::JSCell::indexingTypeAndMiscOffset() == 4 && JSC::JSCell::cellStateOffset() == 7);
    static_assert(JSC::JSObject::butterflyOffset() == 8);
    return static_cast<uint64_t>(structure.id().bits()) | static_cast<uint64_t>(structure.typeInfoBlob()) << 32;
}

void* allocateGCObjectImpl(const GCTypeInfo& info)
{
    bool isPlainMainThread = isPlainMainThreadForGCAllocation();
    auto& vm = isPlainMainThread ? commonVM() : currentThreadDOMVM();
    ASSERT(vm.heap.currentThreadMayAllocate());
    ASSERT_WITH_MESSAGE(!vm.heap.isShuttingDown(), "GC DOM objects must not be allocated while their heap shuts down");
    ASSERT(!JSC::AssertNoGC::isInEffectOnCurrentThread());
    if (shouldCheckSweepTimeAllocation()) [[unlikely]]
        checkAllocationIsNotAtSweepTime(vm, info);
    if (isInMainVMGCDestructor()) [[unlikely]]
        checkAllocationIsNotOfTypeBeingSwept(info);
    ASSERT_WITH_MESSAGE(!isInGCDestructor(), "GC DOM objects must not be allocated inside a GC destructor");

    auto& space = gcDOMHeap(vm).spaceFor(info);
    auto* client = space.client.get();

    JSC::Structure* structure = space.inertStructure;
    if (!isPlainMainThread) {
        if (auto* scope = t_exposureScope; scope && &scope->vm() == &vm) {
            if (auto* exposedStructure = scope->consumeFor(info))
                structure = exposedStructure;
        }
    }
    ASSERT(structure);

    if (!info.mainVMFreeList && &vm == commonVMOrNull()) [[unlikely]] {
        info.mainVMInertStructure = space.inertStructure;
        if (info.hasTrivialConstructCell)
            info.mainVMInertHeaderWord = inertCellHeaderWord(*space.inertStructure);
        info.mainVMFreeList = freeListOf(*client, info);
    }

    auto* cell = static_cast<JSC::JSCell*>(client->allocate(vm, info.cellSize, nullptr, JSC::AllocationFailureMode::Assert));

#if ENABLE(GC_VALIDATION)
    ASSERT(!vm.isInitializingObject());
    vm.setInitializingObjectClass(info.jsClassInfo);
#endif
    info.constructJSCell(cell, vm, structure);
#if ASSERT_ENABLED
    if (info.mainVMInertHeaderWord && structure == info.mainVMInertStructure) {
        uint64_t header;
        memcpySpan(asMutableByteSpan(header), unsafeMakeSpan(std::bit_cast<const uint8_t*>(cell), sizeof(header)));
        ASSERT(header == info.mainVMInertHeaderWord);
        ASSERT(!static_cast<JSC::JSObject*>(cell)->butterfly());
    }
#endif
    if (&vm == commonVMOrNull()) {
        lastMainVMGCAllocationCell = cell;
        lastMainVMGCAllocationType = &info;
    }

    auto* body = cellBody(cell);
    unpoisonGCObjectMemory(body, info.cellSize);
    memsetSpan(unsafeMakeSpan(static_cast<uint8_t*>(body), info.cellSize - 16), 0);

    return body;
}

void enterGCDestructorOfOtherVMCell(JSC::JSCell* cell)
{
    ASSERT(!isMainVMGCCell(cell));
#if ASSERT_ENABLED
    if (t_gcDestructorDepth < maxTrackedGCDestructorDepth)
        t_destroyingCells[t_gcDestructorDepth] = cell;
#endif
    if (!t_gcDestructorDepth++)
        t_sweepingVM = &cell->vm();
}

void exitGCDestructorOfOtherVMCell()
{
    ASSERT(t_gcDestructorDepth);
    if (!--t_gcDestructorDepth)
        t_sweepingVM = nullptr;
}

static bool isInMainVMGCDestructor()
{
    return (isMainThreadForGCAllocation() || s_mainVMDeferredGCWorkIsSharedForTesting) && mainVMGCDestructorScope.depth;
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
        auto& mainScope = mainVMGCDestructorScope;
        for (unsigned i = 0; i < std::min(mainScope.depth, MainVMGCDestructorScope::maxTrackedDepth); ++i) {
            if (mainScope.cells[i] == cell)
                return true;
        }
    }
    return false;
}
#endif

static JSC::VM* deferringVM()
{
    if (isInMainVMGCDestructor())
        return commonVMOrNull();
    if (auto* vm = t_sweepingVM)
        return vm;
    return currentThreadDOMVMIfExists();
}

static constexpr Seconds deferredGCWorkQuiescenceRetryDelay = 16_ms;

static void scheduleDeferredGCWorkDrain(JSC::VM* vm, Seconds delay = 0_s)
{
    if (!isSharedMainVM(vm))
        t_hasDeferredWork = true;
    if (!vm)
        return;
    auto& queue = deferredGCWorkQueue(vm);
    if (queue.drainIsScheduled)
        return;
    queue.drainIsScheduled = true;
    auto task = [vm, isShared = isSharedMainVM(vm)] {
        if (auto* queue = isShared ? &sharedMainVMDeferredGCWorkQueue() : threadDeferredGCWorkQueueIfExists(vm))
            queue->drainIsScheduled = false;
        drainDeferredGCWorkFromRunLoop();
    };
    if (!delay)
        vm->runLoop().dispatch(WTF::move(task));
    else
        vm->runLoop().dispatchAfter(delay, WTF::move(task));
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
    if (!isAtSweepTime()) {
        function();
        return;
    }
    auto* vm = deferringVM();
    deferredGCWorkQueue(vm).work.append(WTF::move(function));
    scheduleDeferredGCWorkDrain(vm);
}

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

static DrainResult drainDeferredGCWorkQueue(JSC::VM* vm, std::optional<MonotonicTime> deadline = std::nullopt)
{
    ASSERT(!isInGCDestructor());
    auto* queue = deferredGCWorkQueueIfExists(vm);
    if (!queue || queue->isDraining || queue->isEmpty())
        return DrainResult::NothingToDo;
    queue->isDraining = true;

    bool shouldLog = shouldLogDeferredGCWork();
    auto start = shouldLog ? MonotonicTime::now() : MonotonicTime { };
    size_t derefCount = 0;
    size_t functionCount = 0;
    static constexpr size_t itemsBetweenDeadlineChecks = 8;
    auto isOutOfTime = [&] {
        size_t processed = derefCount + functionCount;
        return deadline && processed && !(processed % itemsBetweenDeadlineChecks) && MonotonicTime::now() >= *deadline;
    };

    auto result = DrainResult::Drained;
    while (true) {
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

static void drainAllDeferredGCWork(std::optional<MonotonicTime> mainVMDeadline)
{
    if ((!t_hasDeferredWork && !sharedMainVMQueueHasWork()) || isInGCDestructor())
        return;
    auto deadlineFor = [&](JSC::VM* vm) -> std::optional<MonotonicTime> {
        if (vm && vm == commonVMOrNull())
            return mainVMDeadline;
        return std::nullopt;
    };
    bool hasPendingPerThreadQueue = false;
    bool isOutOfTime = false;
    while (true) {
        if (sharedMainVMQueueHasWork()) {
            auto* mainVM = commonVMOrNull();
            if (mainVM && mainVM->entryScope)
                scheduleDeferredGCWorkDrain(mainVM, deferredGCWorkQuiescenceRetryDelay);
            else {
                auto result = drainDeferredGCWorkQueue(mainVM, mainVMDeadline);
                if (result == DrainResult::OutOfTime) {
                    isOutOfTime = true;
                    break;
                }
                if (result == DrainResult::Drained)
                    continue;
            }
        }
        JSC::VM* vmToDrain = nullptr;
        bool foundWork = false;
        hasPendingPerThreadQueue = false;
        auto& queues = deferredGCWork().queues;
        for (size_t index = 0; index < queues.size(); ++index) {
            auto& queue = queues[index];
            if (queue.isEmpty())
                continue;
            if (queue.isDraining) {
                hasPendingPerThreadQueue = true;
                continue;
            }
            if (queue.vm && queue.vm->entryScope) {
                hasPendingPerThreadQueue = true;
                auto* busyVM = queue.vm;
                scheduleDeferredGCWorkDrain(busyVM, deferredGCWorkQuiescenceRetryDelay);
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
        ++s_deferredGCWorkSliceCountForTesting;
        scheduleDeferredGCWorkDrain(commonVMOrNull());
        return;
    }
    if (!hasPendingPerThreadQueue)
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
    if (isSharedMainVM(&vm))
        return;
    auto& queues = deferredGCWork().queues;
    auto index = queues.findIf([&](auto& queue) {
        return queue.vm == &vm;
    });
    if (index == notFound)
        return;
    if (queues[index].isEmpty() && !queues[index].isDraining) {
        queues.removeAt(index);
        return;
    }
    auto orphanIndex = queues.findIf([](auto& queue) {
        return !queue.vm;
    });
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

void runAfterDeathOfGCCell(JSC::JSCell* cell, Function<void()>&& callback)
{
    gcDOMHeap(cell->vm()).appendDeathCallback(cell, WTF::move(callback));
}

bool shouldVerifyGCWeakPtrFactories;

void verifyGCWeakPtrFactory(const void* factory)
{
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
        if (info.clearAllWeakPointers)
            return;
    } else if (info.ownsWeakPtrFactory(cellBody(cell), factory))
        return;
    dataLogLn("GC DOM: ", info.name, " has a WeakPtrFactory at +", std::bit_cast<uintptr_t>(factory) - std::bit_cast<uintptr_t>(cellBody(cell)), " that is not in its GCWeakPtrBases");
    RELEASE_ASSERT_NOT_REACHED_WITH_MESSAGE("A WeakPtrFactory in a GC DOM object is not listed in its GCWeakPtrBases");
}

void GCMemberTraits<EventTarget>::ref(EventTarget& target)
{
    ASSERT(!target.isGCAllocatedEventTarget());
    target.ref();
}

void GCMemberTraits<EventTarget>::deref(EventTarget& target)
{
    ASSERT(!target.isGCAllocatedEventTarget());
    target.deref();
}

void reportExtraMemoryAllocatedForNode(const Node& node, size_t size)
{
    if (isInGCDestructor())
        return;
    auto* cell = std::bit_cast<JSC::JSCell*>(std::bit_cast<uintptr_t>(&node) - 16);
    cell->vm().heap.reportExtraMemoryAllocated(cell, size);
}

size_t nodeRareDataExtraMemoryCost(bool isElement)
{
    return isElement ? sizeof(ElementRareData) : sizeof(NodeRareData);
}

void collectGarbageSoonAfterRemovingConnectedNodes()
{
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
