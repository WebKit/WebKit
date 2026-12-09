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
#include "GCDOMHeap.h"

#include "EventTarget.h"
#include "GCMember.h"
#include "GCRootedNodeVector.h"
#include "NodeLink.h"
#include "RenderObject.h"
#include "WebCoreJSClientData.h"
#include <JavaScriptCore/HeapCellInlines.h>
#include <JavaScriptCore/HeapInlines.h>
#include <JavaScriptCore/HeapIterationScope.h>
#include <JavaScriptCore/IsoHeapCellType.h>
#include <JavaScriptCore/IsoSubspace.h>
#include <JavaScriptCore/JSCInlines.h>
#include <JavaScriptCore/MarkedBlockInlines.h>
#include <JavaScriptCore/MarkingConstraint.h>
#include <JavaScriptCore/SlotVisitorInlines.h>
#include <JavaScriptCore/SubspaceInlines.h>
#include <wtf/HashSet.h>
#include <wtf/RunLoop.h>
#include <wtf/ScopedLambda.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/WorkQueue.h>

#if PLATFORM(COCOA)
#include <dispatch/dispatch.h>
#include <wtf/BlockPtr.h>
#endif
#include <wtf/text/MakeString.h>

namespace WebCore {

using namespace JSC;

WTF_MAKE_TZONE_ALLOCATED_IMPL(GCDOMHeap);

// MARK: - Constraints

class GCDOMRootsConstraint final : public MarkingConstraint {
    WTF_MAKE_TZONE_ALLOCATED(GCDOMRootsConstraint);
public:
    explicit GCDOMRootsConstraint(GCDOMHeap& heap)
        : MarkingConstraint("Dpin"_s, "DOM Pins"_s, ConstraintVolatility::GreyedByExecution, ConstraintConcurrency::Sequential, ConstraintParallelism::Sequential)
        , m_heap(heap)
    {
    }

private:
    void executeImpl(AbstractSlotVisitor& visitor) final { m_heap.visitRoots(visitor); }
    void executeImpl(SlotVisitor& visitor) final { m_heap.visitRoots(visitor); }

    GCDOMHeap& m_heap;
};

class GCDOMConditionalRootsConstraint final : public MarkingConstraint {
    WTF_MAKE_TZONE_ALLOCATED(GCDOMConditionalRootsConstraint);
public:
    explicit GCDOMConditionalRootsConstraint(GCDOMHeap& heap)
        : MarkingConstraint("Dcon"_s, "DOM Conditional Roots"_s, ConstraintVolatility::GreyedByMarking, ConstraintConcurrency::Sequential, ConstraintParallelism::Sequential)
        , m_heap(heap)
    {
    }

private:
    void executeImpl(AbstractSlotVisitor& visitor) final { m_heap.visitConditionalRoots(visitor); }
    void executeImpl(SlotVisitor& visitor) final { m_heap.visitConditionalRoots(visitor); }

    GCDOMHeap& m_heap;
};

// ActiveDOMObject support (phase3-spec §2.6, N11): an exposed cell whose object has pending activity is
// a root, as the generated wrapper owner of a refcounted ActiveDOMObject keeps its wrapper today.
class GCDOMPendingActivityConstraint final : public MarkingConstraint {
    WTF_MAKE_TZONE_ALLOCATED(GCDOMPendingActivityConstraint);
public:
    explicit GCDOMPendingActivityConstraint(GCDOMHeap& heap)
        : MarkingConstraint("Dact"_s, "DOM Pending Activity"_s, ConstraintVolatility::GreyedByExecution, ConstraintConcurrency::Sequential, ConstraintParallelism::Sequential)
        , m_heap(heap)
    {
    }

private:
    void executeImpl(AbstractSlotVisitor& visitor) final { m_heap.visitPendingActivity(visitor); }
    void executeImpl(SlotVisitor& visitor) final { m_heap.visitPendingActivity(visitor); }

    GCDOMHeap& m_heap;
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(GCDOMRootsConstraint);
WTF_MAKE_TZONE_ALLOCATED_IMPL(GCDOMConditionalRootsConstraint);
WTF_MAKE_TZONE_ALLOCATED_IMPL(GCDOMPendingActivityConstraint);

// MARK: - GCDOMHeap

GCDOMHeap::GCDOMHeap(VM& vm)
    : m_vm(vm)
    , m_deathCallbackDrainToken(adoptRef(*new DeathCallbackDrainToken(*this)))
{
}

GCDOMHeap::~GCDOMHeap()
{
    m_deathCallbackDrainToken->heap = nullptr;
    m_vm.heap.removeObserver(this);
}

void GCDOMHeap::registerConstraints()
{
    if (ASSERT_ENABLED || Options::verifyEmbedderTracing())
        g_shouldVerifyGCWeakPtrFactories = true;
    // The heap that holds the nodes (commonVM() sets g_nodeHeap before initNormalWorld() calls this).
    if (&m_vm.heap == g_nodeHeap && (ASSERT_ENABLED || Options::verifyEmbedderTracing())) {
        m_verifiesRendererNodes = true;
        RenderObject::enableNodeTrackingForGCVerification();
    }

    m_vm.heap.addMarkingConstraint(makeUnique<GCDOMRootsConstraint>(*this));
    m_vm.heap.addMarkingConstraint(makeUnique<GCDOMConditionalRootsConstraint>(*this));
    m_vm.heap.addMarkingConstraint(makeUnique<GCDOMPendingActivityConstraint>(*this));
    m_vm.heap.addObserver(this);
    m_requestsFullCollections = isMainThread();
}

GCDOMHeap::Space& GCDOMHeap::createSpace(const GCTypeInfo& info)
{
    unsigned index = info.index.load(std::memory_order_acquire);
    if (!index) {
        static std::atomic<unsigned> s_lastIndex { 0 };
        unsigned candidate = ++s_lastIndex;
        unsigned expected = 0;
        if (info.index.compare_exchange_strong(expected, candidate, std::memory_order_acq_rel))
            index = candidate;
        else
            index = expected;
    }

    if (m_spaces.size() < index)
        m_spaces.grow(index);

    {
        auto& space = m_spaces[index - 1];
        auto& heapData = downcast<JSVMClientData>(m_vm.clientData)->heapData();
        Locker locker { heapData.lock() };
        space.server = makeUnique<IsoSubspace>(info.name, m_vm.heap, info.heapCellType(), info.cellSize, info.numberOfLowerTierPreciseCells);
        space.client = makeUnique<GCClient::IsoSubspace>(*space.server);
    }

    // May allocate and GC. No cell of this type exists yet; the Structure is on the stack.
    auto* inertStructure = info.createInertStructure(m_vm);
    RELEASE_ASSERT(inertStructure->classInfoForCells() == info.jsClassInfo);
    RELEASE_ASSERT(!inertStructure->realm());
    auto& space = m_spaces[index - 1];
    space.inertStructure = inertStructure;
    return space;
}

GCClient::IsoSubspace& GCDOMHeap::outOfLineWrapperSpace()
{
    if (m_outOfLineClient) [[likely]]
        return *m_outOfLineClient;
    auto& heapData = downcast<JSVMClientData>(m_vm.clientData)->heapData();
    Locker locker { heapData.lock() };
    m_outOfLineServer = makeUnique<IsoSubspace>("GCDOMOutOfLineWrapper"_s, m_vm.heap, m_vm.heap.cellHeapCellType, 32, JSCell::numberOfLowerTierPreciseCells);
    m_outOfLineClient = makeUnique<GCClient::IsoSubspace>(*m_outOfLineServer);
    return *m_outOfLineClient;
}

bool GCDOMHeap::isOutOfLineWrapperCell(const JSCell* cell) const
{
    return m_outOfLineServer && cell->subspace() == m_outOfLineServer.get();
}

// Measurement counters (Tools/Scripts/gcdom-measure/pinprobe.lldb reads them with `target variable`). They are on the
// pin-list append and construction paths, so they count only in a build with -DGC_DOM_MEASUREMENT_COUNTERS=1 (for
// example through CMAKE_CXX_FLAGS); otherwise they stay 0. Relaxed load and store, not read-modify-write: they may
// undercount when several threads' heaps append at once, which is fine for a count of the main thread's appends.
#ifndef GC_DOM_MEASUREMENT_COUNTERS
#define GC_DOM_MEASUREMENT_COUNTERS 0
#endif
extern std::atomic<uint64_t> g_gcDOMPinListAppendCount;
extern std::atomic<uint64_t> g_gcDOMPinnedConstructionCount;
extern std::atomic<uint64_t> g_gcDOMRootedNodeVectorRegistrationCount;
std::atomic<uint64_t> g_gcDOMPinListAppendCount;
std::atomic<uint64_t> g_gcDOMPinnedConstructionCount;
std::atomic<uint64_t> g_gcDOMRootedNodeVectorRegistrationCount; // GCRootedNodeVectors that went out of line

static ALWAYS_INLINE void incrementMeasurementCounter([[maybe_unused]] std::atomic<uint64_t>& counter)
{
#if GC_DOM_MEASUREMENT_COUNTERS
    counter.store(counter.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
#endif
}

void GCDOMHeap::appendPin(JSCell* cell, const GCObject* object)
{
    incrementMeasurementCounter(g_gcDOMPinListAppendCount);
    compactPinListIfNeeded();
    m_pins.append({ cell, object });
}

template<typename Keep>
void GCDOMHeap::prunePinList(size_t begin, const Keep& keep)
{
    ASSERT(!begin || begin == m_youngPinsBegin);
    size_t size = m_pins.size();
    size_t destination = begin;
    size_t youngPinsBegin = m_youngPinsBegin;
    for (size_t index = begin; index < size; ++index) {
        if (index == m_youngPinsBegin)
            youngPinsBegin = destination;
        auto entry = m_pins[index];
        if (!keep(entry)) {
            entry.second->clearGCFlag(GCObjectFlag::PinListed);
            continue;
        }
        m_pins[destination++] = entry;
    }
    if (m_youngPinsBegin == size)
        youngPinsBegin = destination;
    m_pins.shrink(destination);
    m_youngPinsBegin = youngPinsBegin;
}

// Mutator side (§2.3). The young part of the list has an entry per object pinned since its entry was last dropped, so
// a traversal that pins many objects once grows it until the next collection, whose "Dpin" drops the count-0 entries
// with the world stopped (in idle time, mostly). The mutator drops them itself only when the young part grows past
// youngPinCountForCompaction (GCDOMHeap.h), and past twice what its last compaction left: the second bound keeps the
// work amortized O(1) per append when many young pins are live.
// The threshold is large because a dropped entry comes back on the object's next 0 -> 1, and stack protectors pin the
// same nodes again and again: with a 65536-entry floor on the whole list (M2 tuning, INTERFACE-CHANGES P3XT), compaction
// and its re-appends were about 10 ms of main thread per Speedometer 3.1 run, mostly inside the measured windows.
// The threshold also bounds the first Dpin pass of an Eden collection, which walks the young part: 4 MB of entries.
// Only the young part is compacted here: the older entries had a nonzero count at the last collection, and list upkeep
// (scheduleListUpkeep()) and full collections drop the ones released since.
// The constraints run with the world stopped, so they never see the list while it changes.
void GCDOMHeap::compactPinListIfNeeded()
{
    size_t youngPinCount = m_pins.size() - m_youngPinsBegin;
    if (youngPinCount <= std::max(m_youngPinCountForCompaction, 2 * m_youngPinsAfterLastCompaction)) [[likely]]
        return;
    prunePinList(m_youngPinsBegin, [](auto& entry) {
        return !!entry.second->m_pinCount;
    });
    m_youngPinsAfterLastCompaction = m_pins.size() - m_youngPinsBegin;
    ++m_pinListCompactionCount;
}

bool GCDOMHeap::isWeakListedAtConstruction(JSCell* cell)
{
    // Constructions come in runs of one class (a parser, a template clone), so remember the last subspace:
    // GCTypeInfo::forCell() is a virtual call and a few dependent loads, once per constructed node (M2 tuning).
    auto* subspace = cell->subspace();
    if (subspace != m_lastConstructedSubspace) [[unlikely]] {
        m_lastConstructedSubspace = subspace;
        m_lastConstructedIsWeakListedAtConstruction = GCTypeInfo::forCell(cell).weakListedAtConstruction;
    }
    return m_lastConstructedIsWeakListedAtConstruction;
}

void GCDOMHeap::appendWeak(JSCell* cell)
{
    m_weak.append(cell);
}

JSCell* GCDOMHeap::cellContaining(const void* address)
{
    ASSERT(m_vm.heap.hasAccess());
    auto* block = MarkedBlock::blockFor(address);
    if (m_vm.heap.objectSpace().blocks().set().contains(block)) {
        // A block that has left its directory (empty, waiting to be freed) has no subspace.
        auto* subspace = block->subspace();
        if (!subspace)
            return nullptr;
        auto* type = IsoHeapCellType::tryFrom(subspace->heapCellType());
        // Only GC DOM subspaces have an IsoHeapCellType with client data (GCTypeInfo::heapCellType()).
        if (!type || !type->clientData())
            return nullptr;
        return static_cast<JSCell*>(block->handle().cellAlign(const_cast<void*>(address)));
    }
    // Lower-tier precise cells: at most JSCell::numberOfLowerTierPreciseCells per subspace.
    auto candidate = std::bit_cast<uintptr_t>(address);
    for (auto& space : m_spaces) {
        if (!space.server)
            continue;
        JSCell* found = nullptr;
        space.server->forEachPreciseAllocation([&](PreciseAllocation* allocation) {
            auto begin = std::bit_cast<uintptr_t>(allocation->cell());
            if (candidate >= begin && candidate < begin + allocation->cellSize())
                found = static_cast<JSCell*>(allocation->cell());
        });
        if (found)
            return found;
    }
    return nullptr;
}

void GCDOMHeap::appendConditionalRoot(JSCell* cell)
{
    m_conditional.append(cell);
}

void GCDOMHeap::appendDeathCallback(JSCell* cell, Function<void()>&& callback)
{
    m_deathCallbacks.append({ cell, WTF::move(callback) });
    // Keep the dead entries, if any, at the end.
    if (size_t last = m_deathCallbacks.size() - 1; last != m_firstDeadDeathCallback)
        std::swap(m_deathCallbacks[last], m_deathCallbacks[m_firstDeadDeathCallback]);
    ++m_firstDeadDeathCallback;
}

void GCDOMHeap::moveDeathCallbacksOfDeadObjectsToDeferredWork()
{
    ASSERT(!isInGCDestructor());
    m_deathCallbackDrainToken->isScheduled = false;
    if (m_firstDeadDeathCallback == m_deathCallbacks.size())
        return;
    for (size_t index = m_firstDeadDeathCallback; index < m_deathCallbacks.size(); ++index)
        enqueueDeferredGCWork(m_vm, WTF::move(m_deathCallbacks[index].second));
    m_deathCallbacks.shrink(m_firstDeadDeathCallback);
}

void GCDOMHeap::didExposeCell(JSCell* cell, const GCObject& object, const GCTypeInfo& info)
{
    bool wasExposed = object.isGCExposed();
    object.setGCExposed();
    if (info.hasPendingActivity && !wasExposed)
        m_pendingActivity.append(cell);
    if (info.isReachableFromOpaqueRoots && !object.hasGCFlag(GCObjectFlag::ConditionallyRooted)) {
        object.setGCFlag(GCObjectFlag::ConditionallyRooted);
        appendConditionalRoot(cell);
    }
}

template<typename Visitor>
void GCDOMHeap::visitRoots(Visitor& visitor)
{
    SetRootMarkReasonScope rootScope(visitor, RootMarkReason::DOMPins);

    if constexpr (std::is_same_v<Visitor, SlotVisitor>) {
        // Real GC: also drop zero-count entries, in place. They come back on the next 0 -> 1. An Eden
        // collection walks only the entries appended since the last GC end: the cell of an older entry
        // survived that GC, so it is old and stays marked.
        bool isEden = m_vm.heap.collectionScope() == CollectionScope::Eden;
        prunePinList(isEden ? m_youngPinsBegin : 0, [&](auto& entry) {
            if (!entry.second->m_pinCount)
                return false;
            visitor.appendUnbarriered(entry.first);
            return true;
        });
    } else {
        // Verifier (verifyGC): mark only, do not mutate.
        for (auto& entry : m_pins) {
            if (entry.second->m_pinCount)
                visitor.appendUnbarriered(entry.first);
        }
    }

    // The elements of the stack node vectors that went out of line (GCRootedNodeVector.h). The mutator is stopped,
    // so each vector's buffer and size are stable. Any element of a live vector is a live node.
    for (auto* vector = m_rootedNodeVectors; vector; vector = vector->m_next) {
        for (auto& element : vector->elements())
            visitor.appendUnbarriered(gcCellForNode(element.get()));
    }

    // The stack objects whose pointers went out of line (GCRootedStackObjectBase), such as an EventPath deeper than its
    // inline capacity. The mutator is stopped, so each object's buffer is stable.
    for (auto* object = m_rootedStackObjects; object; object = object->m_next)
        object->m_visit(*object, visitor);

    for (auto& space : m_spaces) {
        if (space.inertStructure)
            visitor.appendUnbarriered(space.inertStructure);
    }
}

template<typename Visitor>
void GCDOMHeap::visitConditionalRoots(Visitor& visitor)
{
    SetRootMarkReasonScope rootScope(visitor, RootMarkReason::DOMConditionalRoots);
    for (auto* cell : m_conditional) {
        if (visitor.isMarked(cell))
            continue;
        auto& info = GCTypeInfo::forCell(cell);
        if (!info.isReachableFromOpaqueRoots)
            continue;
        // As for JSC weak handles (WeakBlock::specializedVisit): the GC verifier records the
        // opaque root found in this context as the referrer of the cell.
        typename Visitor::ReferrerContext context(visitor, Visitor::OpaqueRoot);
        if (info.isReachableFromOpaqueRoots(cellBody(cell), visitor))
            visitor.appendUnbarriered(cell);
    }
}

template<typename Visitor>
void GCDOMHeap::visitPendingActivity(Visitor& visitor)
{
    SetRootMarkReasonScope rootScope(visitor, RootMarkReason::DOMConditionalRoots);
    for (auto* cell : m_pendingActivity) {
        if (visitor.isMarked(cell))
            continue;
        // Listed only after exposure, which follows construction, and pruned at GC end before the cell
        // can be swept: the object is always constructed and alive here.
        if (GCTypeInfo::forCell(cell).hasPendingActivity(cellBody(cell)))
            visitor.appendUnbarriered(cell);
    }
}

template void GCDOMHeap::visitRoots(AbstractSlotVisitor&);
template void GCDOMHeap::visitRoots(SlotVisitor&);
template void GCDOMHeap::visitConditionalRoots(AbstractSlotVisitor&);
template void GCDOMHeap::visitConditionalRoots(SlotVisitor&);
template void GCDOMHeap::visitPendingActivity(AbstractSlotVisitor&);
template void GCDOMHeap::visitPendingActivity(SlotVisitor&);

// reconcileAtGCEnd(): below this many entries the weak walk runs on the conductor alone (dispatch costs more than it saves).
static constexpr size_t minimumWeakListSizeForParallelReconcile = 32768;
static constexpr size_t maximumParallelReconcileChunks = 16;

void GCDOMHeap::reconcileAtGCEnd(CollectionScope scope)
{
    auto& heap = m_vm.heap;

    // Weak list: clear the WeakPtrImpls of dead cells before sweep (D8). A plain store per
    // entry: no deref, no allocation, no AtomString work. Every listed cell is unswept,
    // because an entry leaves the list the first time its cell is found unmarked. An Eden
    // collection walks only the entries appended since the last GC end (§2.4).
    // Dead cells come in runs of one class (a removed list), so remember the last subspace: GCTypeInfo::forCell()
    // is a virtual call and a few dependent loads, and it was most of this walk (M2 tuning, INTERFACE-CHANGES P3XT).
    // A full collection walks the whole list, world stopped. When renderers held a WeakRef to their node, every rendered node
    // was on it: 616k entries and 1.6 ms of a 2 ms pause on the single-page HTML spec (P5-MARK). Renderers now hold a plain
    // pointer (RenderObject::m_node). Large walks are split into chunks that run in parallel (each compacts its own range
    // in place; clearing a dead cell's factories is a plain store per factory, safe on any thread), then the live ranges are
    // moved together.
    auto reconcileWeakRange = [&heap](std::span<JSCell*> range) -> size_t {
        size_t destination = 0;
        const Subspace* lastSubspace = nullptr;
        const GCTypeInfo* lastInfo = nullptr;
        for (auto* cell : range) {
            if (heap.isMarked(cell)) {
                range[destination++] = cell;
                continue;
            }
            if (auto* subspace = cell->subspace(); subspace != lastSubspace) {
                lastSubspace = subspace;
                lastInfo = &GCTypeInfo::forCell(cell);
            }
            if (lastInfo->clearAllWeakPointers)
                lastInfo->clearAllWeakPointers(cellBody(cell));
        }
        return destination;
    };
    size_t walkBegin = scope == CollectionScope::Eden ? m_youngWeakBegin : 0;
    auto walked = m_weak.mutableSpan().subspan(walkBegin);
    size_t destination = walkBegin;
    if (walked.size() < minimumWeakListSizeForParallelReconcile)
        destination += reconcileWeakRange(walked);
    else {
        size_t chunkCount = std::min<size_t>(maximumParallelReconcileChunks, walked.size() / (minimumWeakListSizeForParallelReconcile / 2));
        size_t chunkSize = (walked.size() + chunkCount - 1) / chunkCount;
        std::array<size_t, maximumParallelReconcileChunks> liveCounts { };
        // chunkSize >= minimumWeakListSizeForParallelReconcile / 2 > chunkCount, so every chunk is non-empty.
        auto reconcileChunk = [&](size_t chunk) {
            size_t begin = chunk * chunkSize;
            liveCounts[chunk] = reconcileWeakRange(walked.subspan(begin, std::min(chunkSize, walked.size() - begin)));
        };
#if PLATFORM(COCOA)
        // The world is stopped and the conductor waits: run the chunks at the conductor's QoS (DISPATCH_APPLY_AUTO),
        // not on the default-QoS global queue, so a busy system does not stretch the pause.
        dispatch_apply(chunkCount, DISPATCH_APPLY_AUTO, makeBlockPtr([&](size_t chunk) { reconcileChunk(chunk); }).get());
#else
        ConcurrentWorkQueue::apply(chunkCount, [&](size_t chunk) { reconcileChunk(chunk); });
#endif
        for (size_t chunk = 0; chunk < chunkCount; ++chunk) {
            size_t liveBegin = walkBegin + chunk * chunkSize;
            if (liveBegin != destination)
                memmoveSpan(m_weak.mutableSpan().subspan(destination, liveCounts[chunk]), m_weak.span().subspan(liveBegin, liveCounts[chunk]));
            destination += liveCounts[chunk];
        }
    }
    m_weak.shrink(destination);
    m_youngWeakBegin = m_weak.size();

    destination = 0;
    for (auto* cell : m_conditional) {
        if (heap.isMarked(cell))
            m_conditional[destination++] = cell;
    }
    m_conditional.shrink(destination);

    destination = 0;
    for (auto* cell : m_pendingActivity) {
        if (heap.isMarked(cell))
            m_pendingActivity[destination++] = cell;
    }
    m_pendingActivity.shrink(destination);

    // Death callbacks (runAfterDeath): move the entries of dead cells behind the live ones, with swaps
    // only, then let the VM's run loop move them to the deferred-work queue (§2.5). The callbacks must
    // never run from here: this is inside a collection, maybe on the collector thread.
    size_t liveEnd = m_firstDeadDeathCallback;
    for (size_t index = 0; index < liveEnd;) {
        if (heap.isMarked(m_deathCallbacks[index].first)) {
            ++index;
            continue;
        }
        std::swap(m_deathCallbacks[index], m_deathCallbacks[--liveEnd]);
    }
    m_firstDeadDeathCallback = liveEnd;
    if (liveEnd != m_deathCallbacks.size() && !m_deathCallbackDrainToken->isScheduled.exchange(true)) {
        m_vm.runLoop().dispatch([token = m_deathCallbackDrainToken] {
            if (auto* heap = token->heap) {
                heap->moveDeathCallbacksOfDeadObjectsToDeferredWork();
                drainDeferredGCWorkFromRunLoop();
            }
        });
    }

    // The pin constraint ran at the final fixpoint, so every remaining entry has a nonzero
    // count and a marked cell. Keep the invariant even if it did not. In an Eden collection the
    // entries older than the last GC end have old, marked cells. Then every entry is old.
    prunePinList(scope == CollectionScope::Eden ? m_youngPinsBegin : 0, [&](auto& entry) {
        if (heap.isMarked(entry.first))
            return true;
        RELEASE_ASSERT(!entry.second->m_pinCount);
        return false;
    });
    m_youngPinsBegin = m_pins.size();
    m_youngPinsAfterLastCompaction = 0;

    if (Options::verifyEmbedderTracing()) [[unlikely]]
        verifyEmbedderTracing();
    if (m_verifiesRendererNodes) [[unlikely]]
        verifyRendererNodesAreMarked();
}

// A renderer points to its node with a plain pointer that nothing traces (RenderObject::m_node). Check, before any sweep,
// that the node of every renderer that has not run willBeDestroyed() yet is marked. In an Eden collection an old node is
// marked whether or not it is still reachable, so full collections are the ones that check old nodes.
void GCDOMHeap::verifyRendererNodesAreMarked()
{
    auto& heap = m_vm.heap;
    RenderObject::forEachNodeOfLiveRendererForGCVerification([&](const Node& node) {
        if (heap.isMarked(gcCellForNode(node)))
            return;
        dataLogLn("verifyRendererNodesAreMarked: the node ", RawPointer(&node), " of a live renderer is unmarked");
        RELEASE_ASSERT_NOT_REACHED();
    });
}

// Every word in the body of a marked GC cell that points at cell' + 16 of a GC cell must
// point at a marked cell. Catches untraced GCMembers and raw T* fields (spec §6). Read-only
// and world-stopped, so safe on any thread.
void GCDOMHeap::verifyEmbedderTracing()
{
    auto& heap = m_vm.heap;
    HashSet<const MarkedBlock*> blocks;
    HashSet<const void*> preciseCells;
    for (auto& space : m_spaces) {
        if (!space.server)
            continue;
        space.server->forEachMarkedBlock([&](MarkedBlock::Handle* handle) {
            blocks.add(&handle->block());
        });
        space.server->forEachPreciseAllocation([&](PreciseAllocation* allocation) {
            preciseCells.add(allocation->cell());
        });
    }

    auto isGCCell = [&](const void* candidate) {
        if (preciseCells.contains(candidate))
            return true;
        // A word can point into its own cell's body, or into another cell's object, so the candidate need not be atom
        // aligned, and MarkedBlock::isAtom() asserts that it is (in Debug, a JSC::Strong's RefTrackerMixin stores its own
        // address; a traced GCMember<TrackBase> points to a TextTrack's TrackBase subobject, which follows its EventTarget).
        if (!MarkedBlock::isAtomAligned(candidate))
            return false;
        auto* block = MarkedBlock::blockFor(candidate);
        return blocks.contains(block) && const_cast<MarkedBlock*>(block)->isAtom(candidate);
    };

    unsigned verified = 0;
    for (auto& space : m_spaces) {
        if (!space.server)
            continue;
        auto cellSize = space.server->cellSize();
        space.server->forEachMarkedCell([&](HeapCell* heapCell, HeapCell::Kind) {
            auto begin = std::bit_cast<uintptr_t>(heapCell) + 16;
            auto end = std::bit_cast<uintptr_t>(heapCell) + cellSize;
            for (auto address = begin; address < end; address += sizeof(uintptr_t)) {
                uintptr_t word = *std::bit_cast<const uintptr_t*>(address) & ~GCMemberDetail::tagMask;
                if (word < 16 || (word & (sizeof(uintptr_t) - 1)))
                    continue;
                auto* candidate = std::bit_cast<const void*>(word - 16);
                if (!isGCCell(candidate))
                    continue;
                if (!heap.isMarked(candidate)) {
                    auto* info = GCTypeInfo::tryForCell(static_cast<JSCell*>(heapCell));
                    dataLogLn("verifyEmbedderTracing: marked ", info ? info->name : "?"_s, " cell ", RawPointer(heapCell), " has an untraced reference at +", address - std::bit_cast<uintptr_t>(heapCell), " to unmarked cell ", RawPointer(candidate));
                    RELEASE_ASSERT_NOT_REACHED();
                }
            }
            ++verified;
        });
    }
    m_verifiedCellCount += verified;
}

// Full-collection policy for the heap that holds the nodes (M2 tuning, INTERFACE-CHANGES P3XT).
// A node that was in a tree across a collection is old: once removed, only a full collection frees it. JSC asks for
// a full collection when an Eden collection leaves little room under the heap limit (Heap::updateAllocationLimits()),
// but explicit Eden requests (the opportunistic task scheduler's and the Eden timer's) take precedence over that in
// Collector::decideCollectionScope(), and they reset the allocation budget before an allocation-triggered request
// can pick a full collection. M2 saw a run with 4 full and 156 Eden collections in which the heap grew to 1.3 GB. So
// the nodes' heap asks for a full collection itself when
// an Eden collection leaves the heap more than this factor above its size after the last full collection.
// (A second trigger on the bytes of removed connected nodes since the last full collection raised Speedometer's peak
// footprint by about 70 MB without a score change, so it is not here; M2-tune.md §1.)
static constexpr double heapGrowthFactorForFullCollection = 2;

void GCDOMHeap::didGarbageCollect(CollectionScope scope)
{
    // Deferred work is not drained here: a collection can run inside any allocation, and the work
    // runs destructors that the allocation site cannot expect (see allocateGCObjectImpl).
    // Collection end (any thread, world stopped), after Heap::updateAllocationLimits().
    scheduleListUpkeep();
    if (scope == CollectionScope::Full) {
        ++m_fullCollectionCount;
        return;
    }
    if (!m_requestsFullCollections)
        return;
    auto& heap = m_vm.heap;
    if (static_cast<double>(heap.sizeAfterLastEdenCollection()) > heapGrowthFactorForFullCollection * static_cast<double>(heap.sizeAfterLastFullCollection()))
        requestFullCollection();
}

void GCDOMHeap::requestFullCollection()
{
    if (m_fullCollectionRequestIsPending.exchange(true))
        return;
    // The request is made from the run loop, with the API lock: this may be the collector thread (collection end).
    m_vm.runLoop().dispatch([token = m_deathCallbackDrainToken, fullCollectionCount = m_fullCollectionCount.load()] {
        auto* heap = token->heap;
        if (!heap)
            return;
        heap->m_fullCollectionRequestIsPending = false;
        if (heap->m_fullCollectionCount.load() != fullCollectionCount)
            return; // A full collection happened since the request.
        auto& vm = heap->m_vm;
        JSLockHolder lock(vm);
        // Asynchronous: the full collection marks concurrently with the mutator.
        vm.heap.collectAsync(CollectionScope::Full);
    });
}

// MARK: - List upkeep

// The delay lets the incremental sweeper run first: the destructors of the objects a collection found dead release
// their pins (a static NodeList's nodes) during the sweep, after the collection pruned the pin list. Those entries
// are then old, so an Eden collection does not look at them again, and nothing appends to the list on an idle page.
static constexpr Seconds listUpkeepDelay = 2_s;
// Upkeep compacts the pin list from this size up. Once per collection at most (see scheduleListUpkeep()), so the
// re-appends that a compaction causes (compactPinListIfNeeded()) stay rare.
static constexpr size_t minimumPinListSizeForUpkeepCompaction = 16384;
// A list gives back capacity when its unused part is this large and more than a quarter of its size, and keeps an
// eighth of its size free, so that a list that grows again does not reallocate at once.
static constexpr size_t minimumUnusedListBytesToShrink = 64 * KB;

template<typename T>
static void shrinkListCapacity(Vector<T>& list, GCDOMHeap::ListUpkeep upkeep)
{
    if (upkeep == GCDOMHeap::ListUpkeep::All) {
        list.shrinkToFit();
        return;
    }
    size_t size = list.size();
    size_t unused = list.capacity() - size;
    if (unused * sizeof(T) < minimumUnusedListBytesToShrink || unused <= size / 4)
        return;
    list.shrinkCapacity(size + size / 8);
}

void GCDOMHeap::scheduleListUpkeep()
{
    if (m_listUpkeepIsPending.exchange(true))
        return;
    // Collection end may be on the collector thread: hop to the VM's run loop, then wait there.
    m_vm.runLoop().dispatch([token = m_deathCallbackDrainToken] {
        if (!token->heap)
            return;
        token->heap->m_vm.runLoop().dispatchAfter(listUpkeepDelay, [token] {
            auto* heap = token->heap;
            if (!heap)
                return;
            heap->m_listUpkeepIsPending = false;
            heap->runListUpkeep(ListUpkeep::IfWasteful);
        });
    });
}

void GCDOMHeap::runListUpkeep(ListUpkeep upkeep)
{
    // The constraints and reconcileAtGCEnd() use the lists with the world stopped, so the mutator may change them,
    // as appendPin() and compactPinListIfNeeded() do.
    ASSERT(!isInGCDestructor());
    if (upkeep == ListUpkeep::All || m_pins.size() >= minimumPinListSizeForUpkeepCompaction) {
        prunePinList(0, [](auto& entry) {
            return !!entry.second->m_pinCount;
        });
        m_youngPinsAfterLastCompaction = m_pins.size() - m_youngPinsBegin;
    }
    shrinkListCapacity(m_pins, upkeep);
    shrinkListCapacity(m_weak, upkeep);
    shrinkListCapacity(m_conditional, upkeep);
    shrinkListCapacity(m_pendingActivity, upkeep);
    shrinkListCapacity(m_deathCallbacks, upkeep);
}

unsigned GCDOMHeap::pinnedObjectCount() const
{
    unsigned count = 0;
    for (auto& entry : m_pins) {
        if (entry.second->m_pinCount)
            ++count;
    }
    return count;
}

static std::atomic<unsigned> s_releasePinsBeforeVMDestructionCount;

unsigned GCDOMHeap::releasePinsBeforeVMDestructionCountForTesting()
{
    return s_releasePinsBeforeVMDestructionCount.load();
}

// A synchronous full collection (which also sweeps) in a frame of its own, after zeroing the dead
// stack below this frame. The collection's frames reuse that stack, and a slot they leave unwritten
// still holds whatever an earlier call (the previous round's sweep) left there; the conservative scan
// would treat it as a root.
NEVER_INLINE static void collectAndSweepForTeardown(VM& vm)
{
    sanitizeStackForVM(vm);
    vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Full);
}

bool GCDOMHeap::releasePinsBeforeVMDestruction()
{
    ASSERT(m_vm.currentThreadIsHoldingAPILock());
    ++s_releasePinsBeforeVMDestructionCount;
    moveDeathCallbacksOfDeadObjectsToDeferredWork();
    // This VM's work only: a paint worklet's VM is destroyed on the main thread, and the main VM's
    // work (a document's last deref) must not run from here.
    drainDeferredGCWork(m_vm);
    unsigned pinCount = pinnedObjectCount();
    if (!pinCount) [[likely]]
        return true;

    if (!Options::useGC()) [[unlikely]] {
        // Nothing can be collected, so the pins stay, and destroying the VM would free the cells they
        // point to. Leak the VM instead, as useGC=false leaks every other cell.
        dataLogLn("GC DOM: useGC=false: leaking a VM in which ", pinCount, " objects are pinned");
        return false;
    }

    // Each round frees a layer of holders: a dead wrapper releases the pin of an event, a dead JS
    // closure releases the pin it captured, a deferred deref destroys an object that held a pin, ...
    // A round can free cells without releasing a pin (it frees the holder of a holder), so keep going
    // while either the pin count or the number of live cells goes down. The cap is a safety net.
    size_t liveCellCount = std::numeric_limits<size_t>::max();
    for (unsigned round = 0; pinCount && round < 100; ++round) {
        collectAndSweepForTeardown(m_vm);
        moveDeathCallbacksOfDeadObjectsToDeferredWork();
        drainDeferredGCWork(m_vm);
        unsigned newPinCount = pinnedObjectCount();
        size_t newLiveCellCount = m_vm.heap.objectCount();
        if (newPinCount >= pinCount && newLiveCellCount >= liveCellCount)
            break;
        pinCount = std::min(pinCount, newPinCount);
        liveCellCount = std::min(liveCellCount, newLiveCellCount);
    }
    pinCount = pinnedObjectCount();
    if (!pinCount) [[likely]]
        return true;
    for (auto& [name, count] : pinnedObjectsForTesting())
        dataLogLn("GC DOM: ", name, " is still pinned (count ", count, ") when its VM is destroyed");
    RELEASE_ASSERT_NOT_REACHED_WITH_MESSAGE("A GC DOM object is pinned by memory that outlives its VM");
}

Vector<std::pair<String, unsigned>> GCDOMHeap::pinnedObjectsForTesting() const
{
    Vector<std::pair<String, unsigned>> result;
    for (auto& [cell, object] : m_pins) {
        if (object->m_pinCount)
            result.append({ String { GCTypeInfo::forCell(cell).name }, object->m_pinCount });
    }
    return result;
}

Vector<std::tuple<JSC::JSCell*, String, unsigned>> GCDOMHeap::pinnedCellsForTesting() const
{
    Vector<std::tuple<JSC::JSCell*, String, unsigned>> result;
    for (auto& [cell, object] : m_pins) {
        if (object->m_pinCount)
            result.append({ cell, String { GCTypeInfo::forCell(cell).name }, object->m_pinCount });
    }
    return result;
}

unsigned GCDOMHeap::liveNodeCountForTesting()
{
    HeapIterationScope iterationScope(m_vm.heap);
    unsigned count = 0;
    for (auto& space : m_spaces) {
        if (!space.server)
            continue;
        space.server->forEachLiveCell([&](HeapCell* heapCell, HeapCell::Kind) {
            auto* cell = static_cast<JSCell*>(heapCell);
            auto& info = GCTypeInfo::forCell(cell);
            if (info.asEventTarget && info.asEventTarget(cellBody(cell))->isNode())
                ++count;
        });
    }
    return count;
}

size_t GCDOMHeap::rootedNodeVectorCountForTesting() const
{
    size_t count = 0;
    for (auto* vector = m_rootedNodeVectors; vector; vector = vector->m_next)
        ++count;
    return count;
}

size_t GCDOMHeap::rootedStackObjectCountForTesting() const
{
    size_t count = 0;
    for (auto* object = m_rootedStackObjects; object; object = object->m_next)
        ++count;
    return count;
}

// MARK: - GCRootedNodeVector

void GCRootedNodeVectorBase::registerWithHeap()
{
    ASSERT(!m_heap);
    auto& heap = gcDOMHeap(g_nodeHeap->vm());
    ASSERT(&heap == &currentThreadDOMHeap());
    incrementMeasurementCounter(g_gcDOMRootedNodeVectorRegistrationCount);
    m_heap = &heap;
    m_previous = nullptr;
    m_next = std::exchange(heap.m_rootedNodeVectors, this);
    if (m_next)
        m_next->m_previous = this;
}

void GCRootedNodeVectorBase::unregisterFromHeap()
{
    ASSERT(m_heap);
    ASSERT(m_heap == &currentThreadDOMHeap());
    if (m_previous)
        m_previous->m_next = m_next;
    else {
        ASSERT(m_heap->m_rootedNodeVectors == this);
        m_heap->m_rootedNodeVectors = m_next;
    }
    if (m_next)
        m_next->m_previous = m_previous;
    m_heap = nullptr;
    m_previous = nullptr;
    m_next = nullptr;
}

#if ASSERT_ENABLED
void GCRootedNodeVectorBase::assertIsOnCurrentThreadStack(const void* address)
{
    // The GC finds the elements in the inline buffer only by scanning the stack (GCRootedNodeVector.h).
    ASSERT_WITH_MESSAGE(Thread::currentSingleton().stack().contains(address), "A NodeVector must be a local, a parameter or a temporary");
}
#endif

// MARK: - GCRootedStackObject

void GCRootedStackObjectBase::registerWithHeap()
{
    ASSERT(!m_heap);
    auto& heap = gcDOMHeap(g_nodeHeap->vm());
    ASSERT(&heap == &currentThreadDOMHeap());
    m_heap = &heap;
    m_previous = nullptr;
    m_next = std::exchange(heap.m_rootedStackObjects, this);
    if (m_next)
        m_next->m_previous = this;
}

void GCRootedStackObjectBase::unregisterFromHeap()
{
    ASSERT(m_heap);
    ASSERT(m_heap == &currentThreadDOMHeap());
    if (m_previous)
        m_previous->m_next = m_next;
    else {
        ASSERT(m_heap->m_rootedStackObjects == this);
        m_heap->m_rootedStackObjects = m_next;
    }
    if (m_next)
        m_next->m_previous = m_previous;
    m_heap = nullptr;
    m_previous = nullptr;
    m_next = nullptr;
}

#if ASSERT_ENABLED
void GCRootedStackObjectBase::assertIsOnCurrentThreadStack(const void* address)
{
    // The GC finds the pointers in the inline buffer only by scanning the stack (GCRootedStackObjectBase, GCDOMHeap.h).
    ASSERT_WITH_MESSAGE(Thread::currentSingleton().stack().contains(address), "A GCRootedStackObject (EventPath) must be a local");
}
#endif

GCDOMHeap& gcDOMHeap(VM& vm)
{
    // Every DOM VM's client data is a JSVMClientData; a checked downcast is an indirect call per pin-list append.
    return uncheckedDowncast<JSVMClientData>(vm.clientData)->heapData().gcDOMHeap();
}

GCDOMHeap& currentThreadDOMHeap()
{
    return gcDOMHeap(currentThreadDOMVM());
}

void initializeWorkerDOMVMForTesting(VM& vm)
{
    JSVMClientData::initNormalWorld(&vm, WorkerThreadType::DedicatedWorker);
}

// MARK: - GCObject

JSCell* GCObject::cellForGCObject() const
{
    RELEASE_ASSERT(m_rootOffsetInWordsPlusOne);
    auto rootAddress = std::bit_cast<uintptr_t>(this) - (m_rootOffsetInWordsPlusOne - 1) * sizeof(uintptr_t);
    return std::bit_cast<JSCell*>(rootAddress - 16);
}

ALWAYS_INLINE void GCObject::appendToWeakListIfListedAtConstruction(JSCell* cell, GCDOMHeap& heap) const
{
    // A class with weak pointer factories besides its primary one (GCWeakPtrBases, GCObject.h) is on the
    // weak list from the start: those factories' hooks do not reach this object.
    if (heap.isWeakListedAtConstruction(cell) && !hasGCFlag(GCObjectFlag::WeakListed)) {
        setGCFlag(GCObjectFlag::WeakListed);
        heap.appendWeak(cell);
    }
}

void GCObject::didConstructGCRoot(const void* rootThis) const
{
    setRootOffset(rootThis);
    auto* cell = cellForGCObject();
    incrementMeasurementCounter(g_gcDOMPinnedConstructionCount);
    m_pinCount = 1;
    setGCFlag(GCObjectFlag::PinListed);
    auto& heap = gcDOMHeap(cell->vm());
    heap.appendPin(cell, this);
    appendToWeakListIfListedAtConstruction(cell, heap);
}

// INTERFACE-CHANGES P4-H2. Nodes (Node::Node): no pin and no pin-list entry. Until the first Ref/RefPtr/CheckedPtr
// pins it, the new object is alive only while something the GC scans reaches it: a register or stack slot of the
// mutator (the conservative scan: the constructor's `this`, then the T& that create() returns), a traced member, a
// live wrapper. So a node that nothing stores before the next GC is garbage at that GC, like a node whose last Ref is
// gone. Memory the GC does not scan (a malloc'd object, a Vector buffer) must not hold the only reference: it holds
// a Ref (a pin) or a GCMember (traced), as before (P3XL XL-3).

// Node::Node, for a cell whose class it knows is weakListedAtConstruction (the allocation's record, GCAllocation.h).
void GCObject::appendToWeakListAtConstruction(JSCell* cell) const
{
    ASSERT(cell == cellForGCObject());
    ASSERT(GCTypeInfo::forCell(cell).weakListedAtConstruction);
    if (hasGCFlag(GCObjectFlag::WeakListed))
        return;
    setGCFlag(GCObjectFlag::WeakListed);
    gcDOMHeap(cell->vm()).appendWeak(cell);
}

// Node::Node, when the allocation's record names another cell: something was allocated between operator new and the
// constructor (C++17 evaluates the new-initializer after the allocation function).
void GCObject::didConstructUnpinnedGCRootSlow(JSCell* cell) const
{
    ASSERT(cell == cellForGCObject());
    appendToWeakListIfListedAtConstruction(cell, gcDOMHeap(cell->vm()));
}

void GCObject::pinListAppendSlow() const
{
    auto* cell = cellForGCObject();
    setGCFlag(GCObjectFlag::PinListed);
    gcDOMHeap(cell->vm()).appendPin(cell, this);
}

void GCObject::weakPtrFactoryDidCreateImpl() const
{
    if (hasGCFlag(GCObjectFlag::WeakListed))
        return;
    auto* cell = cellForGCObject();
    setGCFlag(GCObjectFlag::WeakListed);
    gcDOMHeap(cell->vm()).appendWeak(cell);
}

#if ASSERT_ENABLED
void GCObject::assertIsOnCurrentThreadHeap() const
{
    if (!m_rootOffsetInWordsPlusOne)
        return;
    auto* vm = currentThreadDOMVMIfExists();
    ASSERT_WITH_MESSAGE(vm && cellForGCObject()->heap() == &vm->heap, "Ref to a GC DOM object from a thread that does not own its heap");
    // A pin on a cell that is being destroyed would leave a dangling pin-list entry (phase3-spec §7.1).
    RELEASE_ASSERT_WITH_MESSAGE(!isGCCellBeingDestroyedForDebugging(cellForGCObject()), "ref() of a GC DOM object from its own destructor");
}
#endif

} // namespace WebCore
