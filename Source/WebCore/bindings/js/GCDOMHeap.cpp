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
#include "GCPersistent.h"
#include "GCRootedMalloc.h"
#include "GCWeakMember.h"
#include "NodeLink.h"
#include "RenderObject.h"
#include "WebCoreJSClientData.h"
#include <JavaScriptCore/ConservativeRoots.h>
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
#include <wtf/CheckedArithmetic.h>
#include <wtf/FastMalloc.h>
#include <wtf/HashCountedSet.h>
#include <wtf/HashSet.h>
#include <wtf/MonotonicTime.h>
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
        shouldVerifyGCWeakPtrFactories = true;
    if (&m_vm.heap == nodeHeap && (ASSERT_ENABLED || Options::verifyEmbedderTracing())) {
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
        space.server->setSweepPolicy(SweepPolicy::DeferDestructorsToQuiescent);
        space.client = makeUnique<GCClient::IsoSubspace>(*space.server);
    }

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

bool GCDOMHeap::isWeakListedAtConstruction(JSCell* cell)
{
    auto* subspace = cell->subspace();
    if (subspace != m_lastConstructedSubspace) [[unlikely]] {
        m_lastConstructedSubspace = subspace;
        m_lastConstructedIsWeakListedAtConstruction = GCTypeInfo::forCell(cell).weakListedAtConstruction;
    }
    return m_lastConstructedIsWeakListedAtConstruction;
}

void GCDOMHeap::appendWeak(JSCell* cell)
{
    RELEASE_ASSERT_WITH_MESSAGE(!isInGCDestructor(), "GC destructors must not register weak pointers");
    m_weak.append(cell);
}

JSCell* GCDOMHeap::cellContaining(const void* address)
{
    ASSERT(m_vm.heap.hasAccess());
    auto* block = MarkedBlock::blockFor(address);
    if (m_vm.heap.objectSpace().blocks().set().contains(block)) {
        auto* subspace = block->subspace();
        if (!subspace)
            return nullptr;
        auto* type = IsoHeapCellType::tryFrom(subspace->heapCellType());
        if (!type || !type->clientData())
            return nullptr;
        return static_cast<JSCell*>(block->handle().cellAlign(const_cast<void*>(address)));
    }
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
    RELEASE_ASSERT_WITH_MESSAGE(!isInGCDestructor(), "GC destructors must not register conditional roots");
    m_conditional.append(cell);
}

void GCDOMHeap::appendDeathCallback(JSCell* cell, Function<void()>&& callback)
{
    RELEASE_ASSERT_WITH_MESSAGE(!isInGCDestructor(), "GC destructors must not register death callbacks");
    m_deathCallbacks.append({ cell, WTF::move(callback) });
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
    RELEASE_ASSERT_WITH_MESSAGE(!isInGCDestructor(), "GC destructors must not expose GC DOM cells");
    bool wasExposed = object.isGCExposed();
    object.setGCExposed();
    if (info.hasPendingActivity && !wasExposed)
        m_pendingActivity.append(cell);
    if (info.isReachableFromOpaqueRoots && !object.hasGCFlag(GCObjectFlag::ConditionallyRooted)) {
        object.setGCFlag(GCObjectFlag::ConditionallyRooted);
        appendConditionalRoot(cell);
    }
}

struct GCRootedBufferHeader {
    GCRootedBufferHeader* previous { nullptr };
    GCRootedBufferHeader* next { nullptr };
    GCDOMHeap* heap { nullptr };
    size_t byteSize { 0 };
};

static_assert(!(sizeof(GCRootedBufferHeader) % alignof(std::max_align_t)));

static inline void* payloadForHeader(GCRootedBufferHeader* header)
{
    return std::bit_cast<void*>(std::bit_cast<uintptr_t>(header) + sizeof(GCRootedBufferHeader));
}

static inline GCRootedBufferHeader* headerForPayload(void* payload)
{
    return std::bit_cast<GCRootedBufferHeader*>(std::bit_cast<uintptr_t>(payload) - sizeof(GCRootedBufferHeader));
}

void GCDOMHeap::registerWeakMemberOwner(JSCell* ownerCell)
{
    RELEASE_ASSERT_WITH_MESSAGE(!isInGCDestructor(), "GC destructors must not register weak member owners");
    RELEASE_ASSERT(GCTypeInfo::forCell(ownerCell).reconcileWeakMembers);
    if (m_youngWeakMemberOwnersSetEpoch != m_weakMemberOwnerEpoch) {
        m_youngWeakMemberOwnersSet.clear();
        m_youngWeakMemberOwnersSetEpoch = m_weakMemberOwnerEpoch;
    }
    if (m_youngWeakMemberOwnersSet.add(ownerCell).isNewEntry)
        m_weakMemberOwners.append(ownerCell);
}

void gcWeakMemberOwnerDidWrite(JSCell* ownerCell)
{
    gcDOMHeap(ownerCell->vm()).registerWeakMemberOwner(ownerCell);
}

void GCDOMHeap::visitRootedBuffers(SlotVisitor& visitor)
{
    ASSERT(m_rootedBuffers);
    auto& heap = m_vm.heap;
    heap.collector().assertIsMarkerWithWorldStopped();
    heap.objectSpace().prepareForConservativeScan();
    ConservativeRoots roots(heap);
    for (auto* header = m_rootedBuffers; header; header = header->next) {
        size_t alignedByteSize = header->byteSize & ~(sizeof(void*) - 1);
        if (!alignedByteSize)
            continue;
        auto beginAddress = std::bit_cast<uintptr_t>(payloadForHeader(header));
        roots.add(std::bit_cast<void*>(beginAddress), std::bit_cast<void*>(beginAddress + alignedByteSize));
    }
    if (!roots.size())
        return;
    visitor.append(roots);
    heap.appendConservativeRootsToVerifierIfNeeded(roots, RootMarkReason::DOMPins);
}

template<typename Visitor>
void GCDOMHeap::visitRoots(Visitor& visitor)
{
    SetRootMarkReasonScope rootScope(visitor, RootMarkReason::DOMPins);

    auto scope = m_vm.heap.collectionScope();
    m_persistentSet.visitRoots(visitor, scope);

    if constexpr (std::is_same_v<Visitor, SlotVisitor>) {
        if (m_rootedBuffers) [[unlikely]]
            visitRootedBuffers(visitor);
    }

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

static constexpr size_t minimumWeakListSizeForParallelReconcile = 32768;
static constexpr size_t maximumParallelReconcileChunks = 16;

void GCDOMHeap::reconcileAtGCEnd(CollectionScope scope)
{
    auto& heap = m_vm.heap;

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
        auto reconcileChunk = [&](size_t chunk) {
            size_t begin = chunk * chunkSize;
            liveCounts[chunk] = reconcileWeakRange(walked.subspan(begin, std::min(chunkSize, walked.size() - begin)));
        };
#if PLATFORM(COCOA)
        dispatch_apply(chunkCount, DISPATCH_APPLY_AUTO, makeBlockPtr([&](size_t chunk) {
            reconcileChunk(chunk);
        }).get());
#else
        ConcurrentWorkQueue::apply(chunkCount, [&](size_t chunk) {
            reconcileChunk(chunk);
        });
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

    size_t weakMemberWalkBegin = scope == CollectionScope::Eden ? m_youngWeakMemberOwnersBegin : 0;
    destination = weakMemberWalkBegin;
    const Subspace* lastWeakMemberSubspace = nullptr;
    const GCTypeInfo* lastWeakMemberInfo = nullptr;
    for (size_t index = weakMemberWalkBegin; index < m_weakMemberOwners.size(); ++index) {
        auto* cell = m_weakMemberOwners[index];
        if (!heap.isMarked(cell))
            continue;
        if (auto* subspace = cell->subspace(); subspace != lastWeakMemberSubspace) {
            lastWeakMemberSubspace = subspace;
            lastWeakMemberInfo = &GCTypeInfo::forCell(cell);
        }
        if (lastWeakMemberInfo->reconcileWeakMembers && lastWeakMemberInfo->reconcileWeakMembers(cellBody(cell), heap))
            m_weakMemberOwners[destination++] = cell;
    }
    m_weakMemberOwners.shrink(destination);
    m_youngWeakMemberOwnersBegin = m_weakMemberOwners.size();
    ++m_weakMemberOwnerEpoch;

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
                {
                    JSLockHolder lock(heap->m_vm);
                    if (!heap->m_vm.heap.isShuttingDown())
                        heap->moveDeathCallbacksOfDeadObjectsToDeferredWork();
                }
                drainDeferredGCWorkFromRunLoop();
            }
        });
    }

    m_persistentSet.clearDirtyBlocksAtGCEnd();

    if (Options::verifyEmbedderTracing()) [[unlikely]]
        verifyEmbedderTracing();
    if (m_verifiesRendererNodes) [[unlikely]]
        verifyRendererNodesAreMarked();
}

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

static constexpr double heapGrowthFactorForFullCollection = 2;

void GCDOMHeap::didGarbageCollect(CollectionScope scope)
{
    scheduleQuiescentSweep();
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

static constexpr Seconds quiescentSweepTimeSlice = 4_ms;
static constexpr Seconds quiescentSweepRetryDelay = 16_ms;

void GCDOMHeap::scheduleQuiescentSweep(Seconds delay)
{
    if (m_quiescentSweepIsScheduled.exchange(true))
        return;
    auto task = [token = m_deathCallbackDrainToken] {
        auto* heap = token->heap;
        if (!heap)
            return;
        heap->m_quiescentSweepIsScheduled = false;
        heap->performQuiescentSweep();
    };
    if (!delay) {
        m_vm.runLoop().dispatch(WTF::move(task));
        return;
    }
    m_vm.runLoop().dispatchAfter(delay, WTF::move(task));
}

void GCDOMHeap::performQuiescentSweep()
{
    if (isInGCDestructor()) {
        scheduleQuiescentSweep(quiescentSweepRetryDelay);
        return;
    }

    Ref token = m_deathCallbackDrainToken;
    bool hasMoreDeferredSweep = false;
    {
        JSLockHolder lock(m_vm);
        if (m_vm.heap.isShuttingDown())
            return;
        if (m_vm.entryScope || m_vm.heap.mutatorState() != MutatorState::Running) {
            if (m_vm.heap.objectSpace().hasDeferredSweepPreciseAllocations()
                || m_vm.heap.objectSpace().deferredSweepBlockBytes()
                || m_firstDeadDeathCallback != m_deathCallbacks.size())
                scheduleQuiescentSweep(quiescentSweepRetryDelay);
            return;
        }

        auto deadline = MonotonicTime::now() + quiescentSweepTimeSlice;
        hasMoreDeferredSweep = m_vm.heap.objectSpace().sweepDeferredDestructorsUntil(deadline);
        moveDeathCallbacksOfDeadObjectsToDeferredWork();
    }

    drainDeferredGCWorkFromRunLoop();

    if (hasMoreDeferredSweep && token->heap)
        token->heap->scheduleQuiescentSweep();
}

void GCDOMHeap::requestFullCollection()
{
    if (m_fullCollectionRequestIsPending.exchange(true))
        return;
    m_vm.runLoop().dispatch([token = m_deathCallbackDrainToken, fullCollectionCount = m_fullCollectionCount.load()] {
        auto* heap = token->heap;
        if (!heap)
            return;
        heap->m_fullCollectionRequestIsPending = false;
        if (heap->m_fullCollectionCount.load() != fullCollectionCount)
            return;
        auto& vm = heap->m_vm;
        JSLockHolder lock(vm);
        vm.heap.collectAsync(CollectionScope::Full);
    });
}

static constexpr Seconds listUpkeepDelay = 2_s;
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
    ASSERT(!isInGCDestructor());
    if (m_youngWeakMemberOwnersSetEpoch != m_weakMemberOwnerEpoch) {
        m_youngWeakMemberOwnersSet.clear();
        m_youngWeakMemberOwnersSetEpoch = m_weakMemberOwnerEpoch;
    }
    if (m_youngWeakMemberOwnersBegin > 1) {
        HashSet<JSCell*> seen;
        size_t destination = 0;
        for (size_t index = 0; index < m_youngWeakMemberOwnersBegin; ++index) {
            auto* cell = m_weakMemberOwners[index];
            if (seen.add(cell).isNewEntry)
                m_weakMemberOwners[destination++] = cell;
        }
        size_t youngCount = m_weakMemberOwners.size() - m_youngWeakMemberOwnersBegin;
        if (destination != m_youngWeakMemberOwnersBegin) {
            if (youngCount)
                memmoveSpan(m_weakMemberOwners.mutableSpan().subspan(destination, youngCount), m_weakMemberOwners.span().subspan(m_youngWeakMemberOwnersBegin, youngCount));
            m_weakMemberOwners.shrink(destination + youngCount);
            m_youngWeakMemberOwnersBegin = destination;
        }
    }
    shrinkListCapacity(m_weak, upkeep);
    shrinkListCapacity(m_weakMemberOwners, upkeep);
    shrinkListCapacity(m_conditional, upkeep);
    shrinkListCapacity(m_pendingActivity, upkeep);
    shrinkListCapacity(m_deathCallbacks, upkeep);
}

static std::atomic<unsigned> s_releasePersistentsBeforeVMDestructionCount;

unsigned GCDOMHeap::releasePersistentsBeforeVMDestructionCountForTesting()
{
    return s_releasePersistentsBeforeVMDestructionCount.load();
}

NEVER_INLINE static void collectAndSweepForTeardown(VM& vm)
{
    sanitizeStackForVM(vm);
    vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Full);
}

bool GCDOMHeap::releasePersistentsBeforeVMDestruction()
{
    ASSERT(m_vm.currentThreadIsHoldingAPILock());
    ++s_releasePersistentsBeforeVMDestructionCount;
    moveDeathCallbacksOfDeadObjectsToDeferredWork();
    drainDeferredGCWork(m_vm);
    size_t rootCount = livePersistentCount();
    if (!rootCount) [[likely]]
        return true;

    if (!Options::useGC()) [[unlikely]] {
        dataLogLn("GC DOM: useGC=false: leaking a VM in which ", rootCount, " objects are held by GCPersistent");
        return false;
    }

    size_t liveCellCount = std::numeric_limits<size_t>::max();
    for (unsigned round = 0; rootCount && round < 100; ++round) {
        collectAndSweepForTeardown(m_vm);
        moveDeathCallbacksOfDeadObjectsToDeferredWork();
        drainDeferredGCWork(m_vm);
        size_t newRootCount = livePersistentCount();
        size_t newLiveCellCount = m_vm.heap.objectCount();
        if (newRootCount >= rootCount && newLiveCellCount >= liveCellCount)
            break;
        rootCount = std::min(rootCount, newRootCount);
        liveCellCount = std::min(liveCellCount, newLiveCellCount);
    }
    rootCount = livePersistentCount();
    if (!rootCount) [[likely]]
        return true;
    for (auto& [name, count] : pinnedObjectsForTesting())
        dataLogLn("GC DOM: ", name, " is still pinned (count ", count, ") when its VM is destroyed");
    RELEASE_ASSERT_NOT_REACHED_WITH_MESSAGE("A GC DOM object is held by a GCPersistent that outlives its VM");
}

Vector<std::pair<String, unsigned>> GCDOMHeap::pinnedObjectsForTesting() const
{
    HashCountedSet<JSCell*> cellCounts;
    m_persistentSet.forEachLiveCell([&](JSCell* cell) {
        cellCounts.add(cell);
    });
    Vector<std::pair<String, unsigned>> result;
    result.reserveInitialCapacity(cellCounts.size());
    for (auto& [cell, count] : cellCounts)
        result.append({ String { GCTypeInfo::forCell(cell).name }, count });
    return result;
}

Vector<std::tuple<JSC::JSCell*, String, unsigned>> GCDOMHeap::pinnedCellsForTesting() const
{
    HashCountedSet<JSCell*> cellCounts;
    m_persistentSet.forEachLiveCell([&](JSCell* cell) {
        cellCounts.add(cell);
    });
    Vector<std::tuple<JSC::JSCell*, String, unsigned>> result;
    result.reserveInitialCapacity(cellCounts.size());
    for (auto& [cell, count] : cellCounts)
        result.append({ cell, String { GCTypeInfo::forCell(cell).name }, count });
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

size_t GCDOMHeap::rootedBufferCountForTesting() const
{
    size_t count = 0;
    for (auto* header = m_rootedBuffers; header; header = header->next)
        ++count;
    return count;
}

size_t GCDOMHeap::deferredSweepBlockBytesForTesting() const
{
    return m_vm.heap.objectSpace().deferredSweepBlockBytes();
}

size_t GCDOMHeap::deferredSweepPreciseAllocationCountForTesting() const
{
    return m_vm.heap.objectSpace().deferredSweepPreciseAllocationCount();
}

void GCDOMHeap::setDeferredSweepBudgetForTesting(std::optional<size_t> budget)
{
    m_vm.heap.objectSpace().setDeferredSweepBudgetForTesting(budget);
}

void GCDOMHeap::linkRootedBuffer(GCRootedBufferHeader* header)
{
    header->heap = this;
    header->previous = nullptr;
    header->next = std::exchange(m_rootedBuffers, header);
    if (header->next)
        header->next->previous = header;
}

void GCDOMHeap::unlinkRootedBuffer(GCRootedBufferHeader* header)
{
    ASSERT(header->heap == this);
    ASSERT(this == &currentThreadDOMHeap());
    if (header->previous)
        header->previous->next = header->next;
    else {
        ASSERT(m_rootedBuffers == header);
        m_rootedBuffers = header->next;
    }
    if (header->next)
        header->next->previous = header->previous;
    header->previous = nullptr;
    header->next = nullptr;
}

void* GCRootedMalloc::malloc(size_t byteSize)
{
    auto totalSize = CheckedSize(sizeof(GCRootedBufferHeader)) + byteSize;
    auto* header = static_cast<GCRootedBufferHeader*>(fastZeroedMalloc(totalSize.value()));
    header->byteSize = byteSize;
    currentThreadDOMHeap().linkRootedBuffer(header);
    return payloadForHeader(header);
}

void* GCRootedMalloc::tryMalloc(size_t byteSize)
{
    auto totalSize = CheckedSize(sizeof(GCRootedBufferHeader)) + byteSize;
    if (totalSize.hasOverflowed())
        return nullptr;
    void* raw = nullptr;
    if (!tryFastZeroedMalloc(totalSize.value()).getValue(raw))
        return nullptr;
    auto* header = static_cast<GCRootedBufferHeader*>(raw);
    header->byteSize = byteSize;
    currentThreadDOMHeap().linkRootedBuffer(header);
    return payloadForHeader(header);
}

void* GCRootedMalloc::realloc(void* ptr, size_t byteSize)
{
    if (!ptr)
        return malloc(byteSize);
    auto totalSize = CheckedSize(sizeof(GCRootedBufferHeader)) + byteSize;
    auto* oldHeader = headerForPayload(ptr);
    auto* heap = oldHeader->heap;
    size_t oldByteSize = oldHeader->byteSize;
    heap->unlinkRootedBuffer(oldHeader);
    auto* newHeader = static_cast<GCRootedBufferHeader*>(fastRealloc(oldHeader, totalSize.value()));
    void* payload = payloadForHeader(newHeader);
    if (byteSize > oldByteSize)
        zeroSpan(unsafeMakeSpan(std::bit_cast<uint8_t*>(std::bit_cast<uintptr_t>(payload) + oldByteSize), byteSize - oldByteSize));
    newHeader->byteSize = byteSize;
    heap->linkRootedBuffer(newHeader);
    return payload;
}

void* GCRootedMalloc::tryRealloc(void* ptr, size_t byteSize)
{
    if (!ptr)
        return tryMalloc(byteSize);
    auto totalSize = CheckedSize(sizeof(GCRootedBufferHeader)) + byteSize;
    if (totalSize.hasOverflowed())
        return nullptr;
    auto* oldHeader = headerForPayload(ptr);
    auto* heap = oldHeader->heap;
    size_t oldByteSize = oldHeader->byteSize;
    heap->unlinkRootedBuffer(oldHeader);
    void* raw = nullptr;
    if (!WTF::tryFastRealloc(oldHeader, totalSize.value()).getValue(raw)) {
        heap->linkRootedBuffer(oldHeader);
        return nullptr;
    }
    auto* newHeader = static_cast<GCRootedBufferHeader*>(raw);
    void* payload = payloadForHeader(newHeader);
    if (byteSize > oldByteSize)
        zeroSpan(unsafeMakeSpan(std::bit_cast<uint8_t*>(std::bit_cast<uintptr_t>(payload) + oldByteSize), byteSize - oldByteSize));
    newHeader->byteSize = byteSize;
    heap->linkRootedBuffer(newHeader);
    return payload;
}

void GCRootedMalloc::free(void* ptr)
{
    if (!ptr)
        return;
    auto* header = headerForPayload(ptr);
    header->heap->unlinkRootedBuffer(header);
    fastFree(header);
}

#if ASSERT_ENABLED
void assertGCRootedContainerIsOnCurrentThreadStack(const void* address)
{
    ASSERT_WITH_MESSAGE(Thread::currentSingleton().stack().contains(address), "A GCRooted container with inline capacity must be allocated on the current thread's stack");
}
#endif

GCDOMHeap& gcDOMHeap(VM& vm)
{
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

JSCell* GCObject::cellForGCObject() const
{
    RELEASE_ASSERT(m_rootOffsetInWordsPlusOne);
    auto rootAddress = std::bit_cast<uintptr_t>(this) - (m_rootOffsetInWordsPlusOne - 1) * sizeof(uintptr_t);
    return std::bit_cast<JSCell*>(rootAddress - 16);
}

ALWAYS_INLINE void GCObject::appendToWeakListIfListedAtConstruction(JSCell* cell, GCDOMHeap& heap) const
{
    if (heap.isWeakListedAtConstruction(cell) && !hasGCFlag(GCObjectFlag::WeakListed)) {
        setGCFlag(GCObjectFlag::WeakListed);
        heap.appendWeak(cell);
    }
}

void GCObject::appendToWeakListAtConstruction(JSCell* cell) const
{
    ASSERT(cell == cellForGCObject());
    ASSERT(GCTypeInfo::forCell(cell).weakListedAtConstruction);
    if (hasGCFlag(GCObjectFlag::WeakListed))
        return;
    setGCFlag(GCObjectFlag::WeakListed);
    gcDOMHeap(cell->vm()).appendWeak(cell);
}

void GCObject::didConstructUnpinnedGCRootSlow(JSCell* cell) const
{
    ASSERT(cell == cellForGCObject());
    appendToWeakListIfListedAtConstruction(cell, gcDOMHeap(cell->vm()));
}

void GCObject::weakPtrFactoryDidCreateImpl() const
{
    RELEASE_ASSERT_WITH_MESSAGE(!isInGCDestructor(), "GC destructors must not create weak pointers");
    if (hasGCFlag(GCObjectFlag::WeakListed))
        return;
    auto* cell = cellForGCObject();
    setGCFlag(GCObjectFlag::WeakListed);
    gcDOMHeap(cell->vm()).appendWeak(cell);
}

WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN

#if ASSERT_ENABLED
static void assertCellIsOnCurrentThreadHeapForPersistent(const JSCell* cell)
{
    auto& vm = cell->vm();
    auto* currentVM = currentThreadDOMVMIfExists();
    ASSERT_WITH_MESSAGE((currentVM && cell->heap() == &currentVM->heap) || vm.currentThreadIsHoldingAPILock(),
        "GCPersistent to a GC DOM object from a thread that does not own its heap");
    RELEASE_ASSERT_WITH_MESSAGE(!isGCCellBeingDestroyedForDebugging(cell), "GCPersistent of a GC DOM object from its own destructor");
}
#endif

GCPersistentBlock::GCPersistentBlock(GCPersistentSet* persistentSet)
{
    m_header.m_persistentSet = persistentSet;
}

GCPersistentBlock* GCPersistentBlock::create(GCPersistentSet* persistentSet)
{
    void* memory = fastAlignedMalloc(blockSize, blockSize);
    return new (NotNull, memory) GCPersistentBlock(persistentSet);
}

void GCPersistentBlock::destroy(GCPersistentBlock* block)
{
    block->~GCPersistentBlock();
    fastFree(block);
}

GCPersistentSet::~GCPersistentSet()
{
    RELEASE_ASSERT(!m_liveSlotCount);
    while (!m_blocks.isEmpty())
        GCPersistentBlock::destroy(&(*m_blocks.begin()).block());
    ASSERT(m_available.isEmpty());
    ASSERT(m_dirtyBlocks.isEmpty());
}

void GCPersistentSet::destroyBlock(GCPersistentBlock* block)
{
    ASSERT(block != m_currentBlock);
    ASSERT(!block->isCurrent());
    ASSERT(!block->isAvailable());
    ASSERT(!block->isDirty());
    --m_blockCount;
    GCPersistentBlock::destroy(block);
}

void GCPersistentSet::appendAvailable(GCPersistentBlock* block)
{
    RELEASE_ASSERT(!block->isAvailable());
    ASSERT(block != m_currentBlock);
    ASSERT(block != m_spareBlock);
    m_available.append(&block->availableNode());
}

GCPersistentBlock* GCPersistentSet::takeAvailable()
{
    if (m_available.isEmpty())
        return nullptr;
    GCPersistentBlock& block = (*m_available.begin()).block();
    block.availableNode().remove();
    return &block;
}

void GCPersistentSet::retireCurrentBlock()
{
    GCPersistentBlock* block = m_currentBlock;
    ASSERT(block);
    ASSERT(!m_freeListHead);
    ASSERT(m_bumpCursor == m_bumpEnd);
    RELEASE_ASSERT(block->isFull());

    block->setFreeListHead(nullptr);
    block->setFreeNotifyThreshold(s_retiredNotifyThreshold);
    block->setCurrent(false);

    m_currentBlock = nullptr;
    m_bumpCursor = nullptr;
    m_bumpEnd = nullptr;
    m_freeListHead = nullptr;
}

void GCPersistentSet::installCurrentBlock(GCPersistentBlock* block)
{
    ASSERT(!m_currentBlock);
    ASSERT(!block->isAvailable());
    ASSERT(!block->isCurrent());
    ASSERT(block != m_spareBlock);
    ASSERT(!block->isFull());

    m_currentBlock = block;
    block->setCurrent(true);
    m_bumpCursor = block->isEmpty() ? block->payload() : block->payloadEnd();
    m_bumpEnd = block->payloadEnd();
    m_freeListHead = block->freeListHead();
    block->setFreeListHead(nullptr);
    ASSERT(block->isEmpty() || m_freeListHead);
    block->setFreeNotifyThreshold(0);
}

ALWAYS_INLINE PersistentSlot GCPersistentSet::tryAllocateFromCurrent(JSCell* cell)
{
    PersistentSlot slot = m_freeListHead;
    if (slot)
        m_freeListHead = GCPersistentBlock::decodeFreeListEntry(*slot);
    else if (m_bumpCursor != m_bumpEnd) [[likely]] {
        slot = m_bumpCursor;
        m_bumpCursor = slot + 1;
    } else [[unlikely]]
        return nullptr;

    *slot = cell;
    m_currentBlock->incrementUsedCount();
    ++m_liveSlotCount;
    markBlockDirty(m_currentBlock);
    return slot;
}

PersistentSlot GCPersistentSet::allocate(JSCell* cell)
{
    ASSERT(cell);
    ASSERT_WITH_MESSAGE(!isInGCDestructor() || cell->vm().heap.isShuttingDown(), "GC destructors must not create GCPersistent roots");
#if ASSERT_ENABLED
    assertCellIsOnCurrentThreadHeapForPersistent(cell);
#endif
    if (PersistentSlot slot = tryAllocateFromCurrent(cell)) [[likely]]
        return slot;
    return allocateSlow(cell);
}

PersistentSlot GCPersistentSet::allocateSlow(JSCell* cell)
{
    if (m_currentBlock)
        retireCurrentBlock();

    GCPersistentBlock* block = takeAvailable();
    if (!block) {
        if (m_spareBlock)
            block = std::exchange(m_spareBlock, nullptr);
        else {
            block = GCPersistentBlock::create(this);
            m_blocks.append(&block->blocksNode());
            ++m_blockCount;
        }
    }

    installCurrentBlock(block);

    PersistentSlot slot = tryAllocateFromCurrent(cell);
    RELEASE_ASSERT(slot);
    return slot;
}

void GCPersistentSet::deallocate(PersistentSlot slot)
{
    GCPersistentBlock* block = GCPersistentBlock::blockFor(slot);
    ASSERT(slot >= block->payload() && slot < block->payloadEnd());
    ASSERT(GCPersistentBlock::isLiveSlotValue(*slot));
    GCPersistentSet* set = block->persistentSet();
    ASSERT(set->m_liveSlotCount);
    --set->m_liveSlotCount;

    if (block->isCurrent()) {
        set->deallocateFromCurrentBlock(block, slot);
        return;
    }

    block->pushFreeSlot(slot);
    unsigned usedCount = block->decrementUsedCount();
    if (usedCount <= block->freeNotifyThreshold()) [[unlikely]]
        set->didFreeSlot(block, usedCount);
}

void GCPersistentSet::deallocateFromCurrentBlock(GCPersistentBlock* block, PersistentSlot slot)
{
    ASSERT(block == m_currentBlock);
    *slot = GCPersistentBlock::encodeFreeListEntry(m_freeListHead);
    m_freeListHead = slot;

    ASSERT(!block->freeNotifyThreshold());
    unsigned usedCount = block->decrementUsedCount();
    if (!usedCount) [[unlikely]]
        didFreeSlot(block, usedCount);
}

void GCPersistentSet::didFreeSlot(GCPersistentBlock* block, unsigned usedCount)
{
    if (usedCount) [[likely]] {
        ASSERT(usedCount == s_retiredNotifyThreshold);
        block->setFreeNotifyThreshold(0);
        appendAvailable(block);
        return;
    }
    didBecomeEmpty(block);
}

void GCPersistentSet::didBecomeEmpty(GCPersistentBlock* block)
{
    ASSERT(block->isEmpty());
    ASSERT(!block->freeNotifyThreshold());
    ASSERT(block->isCurrent() == (block == m_currentBlock));

    if (block->isDirty())
        block->dirtyNode().remove();

    if (block->isCurrent()) {
        m_bumpCursor = block->payload();
        m_bumpEnd = block->payloadEnd();
        m_freeListHead = nullptr;
        block->resetToBumpMode();
        if (m_spareBlock)
            destroyBlock(std::exchange(m_spareBlock, nullptr));
        return;
    }

    if (block->isAvailable())
        block->availableNode().remove();
    block->resetToBumpMode();

    if (m_spareBlock || (m_currentBlock && m_currentBlock->isEmpty()))
        destroyBlock(block);
    else
        m_spareBlock = block;
}

void GCPersistentSet::writeSlot(PersistentSlot slot, JSCell* cell)
{
    ASSERT(cell);
    ASSERT_WITH_MESSAGE(!isInGCDestructor() || cell->vm().heap.isShuttingDown(), "GC destructors must not write GCPersistent roots");
#if ASSERT_ENABLED
    assertCellIsOnCurrentThreadHeapForPersistent(cell);
#endif
    GCPersistentBlock* block = GCPersistentBlock::blockFor(slot);
    ASSERT(slot >= block->payload() && slot < block->payloadEnd());
    ASSERT(GCPersistentBlock::isLiveSlotValue(*slot));
    *slot = cell;
    if (!block->isDirty()) [[unlikely]]
        block->persistentSet()->markBlockDirty(block);
}

PersistentSlot GCPersistentSet::copySlot(PersistentSlot existingSlot)
{
    GCPersistentBlock* block = GCPersistentBlock::blockFor(existingSlot);
    ASSERT(existingSlot >= block->payload() && existingSlot < block->payloadEnd());
    JSCell* cell = *existingSlot;
    ASSERT(GCPersistentBlock::isLiveSlotValue(cell));
    return block->persistentSet()->allocate(cell);
}

JSCell** gcPersistentAllocate(JSCell* cell)
{
    return gcDOMHeap(cell->vm()).persistentSet().allocate(cell);
}

void gcPersistentDeallocate(JSCell** slot)
{
    GCPersistentSet::deallocate(slot);
}

JSCell** gcPersistentCopy(JSCell** existingSlot)
{
    return GCPersistentSet::copySlot(existingSlot);
}

void gcPersistentWrite(JSCell**& slot, JSCell* newCell)
{
    ASSERT(slot);
    ASSERT(newCell);
    auto* oldSet = GCPersistentSet::setFor(slot);
    auto& newSet = gcDOMHeap(newCell->vm()).persistentSet();
    if (oldSet == &newSet) [[likely]] {
        GCPersistentSet::writeSlot(slot, newCell);
        return;
    }
    auto* newSlot = newSet.allocate(newCell);
    GCPersistentSet::deallocate(slot);
    slot = newSlot;
}

JSCell* gcCellForGCObjectForPersistent(const GCObject& object)
{
    return GCDOMHeap::cellForGCObject(object);
}

WTF_ALLOW_UNSAFE_BUFFER_USAGE_END

} // namespace WebCore
