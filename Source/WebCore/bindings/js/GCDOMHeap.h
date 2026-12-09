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

#pragma once

#include <JavaScriptCore/CollectionScope.h>
#include <JavaScriptCore/HeapObserver.h>
#include <WebCore/GCAllocation.h>
#include <memory>
#include <optional>
#include <wtf/Function.h>
#include <wtf/Noncopyable.h>
#include <wtf/Nonmovable.h>
#include <wtf/ThreadSafeRefCounted.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>
#include <wtf/text/WTFString.h>

namespace JSC {
class AbstractSlotVisitor;
class IsoSubspace;
class Subspace;
namespace GCClient {
class IsoSubspace;
}
}

namespace WebCore {

class GCDOMHeap;
class GCRootedNodeVectorBase;

// GC DOM: the base of a stack object, other than a node vector, whose raw pointers to GC objects can move to a heap
// buffer: an EventPath, whose contexts point to the nodes and targets of a dispatch (EventContext.h). It follows the
// rules of GCRootedNodeVectorBase (GCRootedNodeVector.h):
//  - The object must be a local (WTF_FORBID_HEAP_ALLOCATION in the derived class, and a Debug check).
//  - While its pointers are in its inline buffer, the conservative scan of the stack finds them.
//  - Right after any operation that can move them to a heap buffer, before anything can collect, the derived class
//    calls registerIfOutOfLine(). That links the object into the node heap's list (GCDOMHeap::m_rootedStackObjects),
//    until it is destroyed.
//  - The derived class's destructor calls unregisterIfRegistered() first, while the buffer still exists.
//  - While the object is registered, the "Dpin" constraint calls its visit function at every fixpoint, with the world
//    stopped. The function appends the cell of every GC object that the buffer points to, through
//    JSC::AbstractSlotVisitor's virtual appendUnbarriered(). So the derived class needs no barrier when it changes a
//    pointer in the buffer.
// This is a rare path: an EventPath deeper than its inline capacity.
class GCRootedStackObjectBase {
    WTF_MAKE_NONCOPYABLE(GCRootedStackObjectBase);
    WTF_MAKE_NONMOVABLE(GCRootedStackObjectBase);
protected:
    using VisitFunction = void (*)(const GCRootedStackObjectBase&, JSC::AbstractSlotVisitor&);

    ALWAYS_INLINE explicit GCRootedStackObjectBase(VisitFunction visit)
        : m_visit(visit)
    {
#if ASSERT_ENABLED
        assertIsOnCurrentThreadStack(this);
#endif
    }
    ALWAYS_INLINE ~GCRootedStackObjectBase() { ASSERT(!m_heap); } // The derived destructor unregisters first.

    ALWAYS_INLINE void registerIfOutOfLine(bool isOutOfLine)
    {
        if (isOutOfLine && !m_heap) [[unlikely]]
            registerWithHeap();
    }
    ALWAYS_INLINE void unregisterIfRegistered()
    {
        if (m_heap) [[unlikely]]
            unregisterFromHeap();
    }

private:
    friend class GCDOMHeap;

    // The node heap (g_nodeHeap's GCDOMHeap). Main thread or the web thread: only a node path outgrows its inline
    // buffer, because an EventPath of non-node targets has at most 3 contexts.
    WEBCORE_EXPORT void registerWithHeap();
    WEBCORE_EXPORT void unregisterFromHeap();
#if ASSERT_ENABLED
    WEBCORE_EXPORT static void assertIsOnCurrentThreadStack(const void*);
#endif

    VisitFunction m_visit;
    GCDOMHeap* m_heap { nullptr }; // Non-null while registered.
    GCRootedStackObjectBase* m_previous { nullptr };
    GCRootedStackObjectBase* m_next { nullptr };
};

// The per-VM state of the GC DOM runtime. Owned by JSHeapData.
class GCDOMHeap final : private JSC::HeapObserver {
    WTF_MAKE_TZONE_ALLOCATED(GCDOMHeap);
    WTF_MAKE_NONCOPYABLE(GCDOMHeap);
public:
    explicit GCDOMHeap(JSC::VM&);
    ~GCDOMHeap();

    JSC::VM& vm() const { return m_vm; }

    struct Space {
        std::unique_ptr<JSC::IsoSubspace> server; // JSHeapData-owned, under JSHeapData::lock()
        std::unique_ptr<JSC::GCClient::IsoSubspace> client;
        JSC::Structure* inertStructure { nullptr }; // rooted by GCDOMRootsConstraint
    };
    // Lazily creates; may allocate (Structure). Once created, a slot load: GCTypeInfo::index is the slot.
    Space& spaceFor(const GCTypeInfo& info)
    {
        unsigned index = info.index.load(std::memory_order_relaxed);
        if (index - 1 < m_spaces.size()) [[likely]] { // An unassigned index (0) wraps around.
            auto& space = m_spaces[index - 1];
            if (space.client) [[likely]]
                return space;
        }
        return createSpace(info);
    }
    WEBCORE_EXPORT JSC::GCClient::IsoSubspace& outOfLineWrapperSpace(); // 32-byte cells, cellHeapCellType (no destruction)
    bool isOutOfLineWrapperCell(const JSC::JSCell*) const;

    void appendPin(JSC::JSCell*, const GCObject*);
    // GCTypeInfo::weakListedAtConstruction of the cell's class (didConstructGCRoot). Mutator thread.
    bool isWeakListedAtConstruction(JSC::JSCell*);
    void appendWeak(JSC::JSCell*);
    void appendConditionalRoot(JSC::JSCell*);

    // runAfterDeath() (GCFinalization.h). Mutator thread.
    void appendDeathCallback(JSC::JSCell*, Function<void()>&&);
    // Moves the callbacks of objects found dead by the last GCs into the deferred-work queue of this VM.
    // Mutator thread, outside GC destructors. Called by the run loop task that reconcileAtGCEnd() posts, and by
    // the callers that drain deferred work right after a synchronous collection.
    WEBCORE_EXPORT void moveDeathCallbacksOfDeadObjectsToDeferredWork();

    // Exposure (§3.3): sets Exposed and, for GenerateIsReachable types, registers the cell in
    // the conditional-reachability list (§3.8).
    void didExposeCell(JSC::JSCell*, const GCObject&, const GCTypeInfo&);

    // Called from JSHeapData::reconcileWeakReferencesAtGCEnd (any thread, world stopped,
    // AtomStringTable null). Clears weak impls of unmarked listed cells, prunes the weak and
    // conditional lists in place (no realloc), runs verifyEmbedderTracing.
    void reconcileAtGCEnd(JSC::CollectionScope);

    template<typename Visitor> void visitRoots(Visitor&); // pins + rooted node vectors + rooted stack objects + inert structures
    template<typename Visitor> void visitConditionalRoots(Visitor&);
    template<typename Visitor> void visitPendingActivity(Visitor&);

    // Registers the marking constraints and the GC-end observer (JSVMClientData::initNormalWorld).
    void registerConstraints();

    // List upkeep on the VM's thread (mutator, outside GC destructors). The collector prunes the lists in place
    // and the pin list keeps entries whose count dropped to zero after the collection that last pruned them, so
    // without this the lists keep the capacity of their largest size and the pin list keeps an entry per node
    // pinned since the last full collection: 21 MB on the single-page HTML spec, after load and after memory
    // pressure. Scheduled after every collection (scheduleListUpkeep()); ListUpkeep::All also runs after a
    // synchronous collection (GarbageCollectionController::garbageCollectNow(): memory pressure, tests).
    enum class ListUpkeep : bool { IfWasteful, All };
    WEBCORE_EXPORT void runListUpkeep(ListUpkeep);


    // Worker and worklet VMs (spec §3.6; INTERFACE-CHANGES.md "D2: worker teardown"). Call on the VM's
    // thread, with its API lock held, from a shallow frame (the stack is scanned conservatively), right
    // before the last reference to the VM is dropped. Pins that GC cells hold (a wrapper's C++ object
    // holding a Ref<Event>) are released by collecting until no pin is left, or until neither the pin
    // count nor the live cell count goes down. Any pin that is left is held by memory that outlives
    // the VM, and would dangle once the VM frees its cells: RELEASE_ASSERT. Returns false when the VM
    // must be leaked instead of destroyed: pins are left and Options::useGC() is off.
    [[nodiscard]] WEBCORE_EXPORT bool releasePinsBeforeVMDestruction();
    unsigned pinnedObjectCount() const;
    // Testing: how many times releasePinsBeforeVMDestruction() ran, in any VM of the process.
    WEBCORE_EXPORT static unsigned releasePinsBeforeVMDestructionCountForTesting();

    // Testing (Internals::gcDOMPinnedObjects, TestWebKitAPI).
    WEBCORE_EXPORT Vector<std::pair<String, unsigned>> pinnedObjectsForTesting() const;
    WEBCORE_EXPORT Vector<std::tuple<JSC::JSCell*, String, unsigned>> pinnedCellsForTesting() const;
    // Live cells whose object is a Node (Internals::numberOfLiveNodes() with GC DOM nodes). Mutator thread.
    WEBCORE_EXPORT unsigned liveNodeCountForTesting();
    // The mutator compacts the young part of the pin list (the entries appended since the last collection) when it grows
    // past this and past twice what the last compaction left (GCDOMHeap.cpp, compactPinListIfNeeded()).
    static constexpr size_t youngPinCountForCompaction = 256 * 1024;
    // Testing: another threshold; nullopt restores youngPinCountForCompaction.
    void setYoungPinCountForCompactionForTesting(std::optional<size_t> count) { m_youngPinCountForCompaction = count.value_or(youngPinCountForCompaction); }
    size_t pinListSizeForTesting() const { return m_pins.size(); }
    size_t pinListCapacityForTesting() const { return m_pins.capacity(); }
    size_t weakListCapacityForTesting() const { return m_weak.capacity(); }
    size_t youngPinCountForTesting() const { return m_pins.size() - m_youngPinsBegin; }
    unsigned pinListCompactionCountForTesting() const { return m_pinListCompactionCount; }
    size_t weakListSizeForTesting() const { return m_weak.size(); }
    // GCRootedNodeVectors (NodeVector) that went out of line and are still alive. Mutator thread.
    WEBCORE_EXPORT size_t rootedNodeVectorCountForTesting() const;
    // GCRootedStackObjects (EventPaths deeper than their inline capacity) that went out of line and are still alive.
    // Mutator thread.
    WEBCORE_EXPORT size_t rootedStackObjectCountForTesting() const;
    size_t youngWeakCountForTesting() const { return m_weak.size() - m_youngWeakBegin; }
    // The GC DOM cell that contains `address`, if any (verifier, tests). Mutator thread, with heap access.
    JSC::JSCell* cellContaining(const void* address);
    size_t conditionalListSizeForTesting() const { return m_conditional.size(); }
    size_t deathCallbackCountForTesting() const { return m_deathCallbacks.size(); }
    size_t pendingActivityListSizeForTesting() const { return m_pendingActivity.size(); }
    unsigned verifiedCellCountForTesting() const { return m_verifiedCellCount; }

private:
    // JSC::HeapObserver
    void willGarbageCollect() final { }
    void didGarbageCollect(JSC::CollectionScope) final;

    void verifyEmbedderTracing();
    void verifyRendererNodesAreMarked();
    Space& createSpace(const GCTypeInfo&);

    // Drops the entries of m_pins[begin..] for which `keep` returns false, in place, and clears their
    // PinListed flag. Keeps m_youngPinsBegin at the first entry appended since the last GC end.
    template<typename Keep> void prunePinList(size_t begin, const Keep&);
    void compactPinListIfNeeded();

    // Asks for a full collection from the VM's run loop (at most one pending request). Any thread.
    void requestFullCollection();
    // At most one pending upkeep. Any thread (collection end).
    void scheduleListUpkeep();
    std::atomic<bool> m_listUpkeepIsPending { false };
    bool m_requestsFullCollections { false }; // the main thread's VM: the one whose heap holds the nodes
    bool m_verifiesRendererNodes { false }; // the node heap, with the GC verifier on (registerConstraints())
    std::atomic<bool> m_fullCollectionRequestIsPending { false };
    std::atomic<uint64_t> m_fullCollectionCount { 0 };

    JSC::VM& m_vm;
    Vector<Space> m_spaces; // indexed by GCTypeInfo::index - 1
    // Entries at and after m_youngPinsBegin were appended since the last GC end. An Eden collection
    // visits and prunes only those: an older entry's cell is old, so marked (phase3-spec §2.3).
    Vector<std::pair<JSC::JSCell*, const GCObject*>> m_pins;
    size_t m_youngPinsBegin { 0 };
    // GCRootedNodeVector.h: the stack vectors of nodes whose elements may be in a heap buffer. An intrusive list,
    // linked and unlinked by the mutator; visitRoots() marks every element, with the world stopped.
    friend class GCRootedNodeVectorBase;
    GCRootedNodeVectorBase* m_rootedNodeVectors { nullptr };
    // GCRootedStackObjectBase: the stack objects (EventPath) whose pointers went out of line. Same upkeep as
    // m_rootedNodeVectors; visitRoots() calls their visit functions, with the world stopped.
    friend class GCRootedStackObjectBase;
    GCRootedStackObjectBase* m_rootedStackObjects { nullptr };
    const JSC::Subspace* m_lastConstructedSubspace { nullptr };
    bool m_lastConstructedIsWeakListedAtConstruction { false };
    size_t m_youngPinsAfterLastCompaction { 0 }; // young entries right after the last compaction; 0 at GC end
    size_t m_youngPinCountForCompaction { youngPinCountForCompaction };
    unsigned m_pinListCompactionCount { 0 };
    // Same split as m_pins: entries at and after m_youngWeakBegin were appended since the last GC end.
    // An Eden collection walks only those, because older entries' cells are old, so marked.
    Vector<JSC::JSCell*> m_weak;
    size_t m_youngWeakBegin { 0 };
    Vector<JSC::JSCell*> m_conditional;
    Vector<JSC::JSCell*> m_pendingActivity; // exposed cells whose GCTypeInfo has hasPendingActivity

    // runAfterDeath(). Entries before m_firstDeadDeathCallback belong to cells not yet found dead; the
    // rest to cells that a GC found dead, waiting for the mutator to move them to the deferred-work queue.
    // reconcileAtGCEnd() partitions with swaps only: it may run off the VM's thread, so it must not allocate.
    Vector<std::pair<JSC::JSCell*, Function<void()>>> m_deathCallbacks;
    size_t m_firstDeadDeathCallback { 0 };
    // Outlives the heap in the run loop task that reconcileAtGCEnd() posts.
    struct DeathCallbackDrainToken : ThreadSafeRefCounted<DeathCallbackDrainToken> {
        WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(DeathCallbackDrainToken);
        GCDOMHeap* heap;
        std::atomic<bool> isScheduled { false };
        explicit DeathCallbackDrainToken(GCDOMHeap& heap) : heap(&heap) { }
    };
    Ref<DeathCallbackDrainToken> m_deathCallbackDrainToken;
    std::unique_ptr<JSC::IsoSubspace> m_outOfLineServer;
    std::unique_ptr<JSC::GCClient::IsoSubspace> m_outOfLineClient;
    unsigned m_verifiedCellCount { 0 };
};

WEBCORE_EXPORT GCDOMHeap& gcDOMHeap(JSC::VM&); // downcast<JSVMClientData>(vm.clientData)->heapData().gcDOMHeap()
WEBCORE_EXPORT GCDOMHeap& currentThreadDOMHeap();

// TestWebKitAPI: JSVMClientData::initNormalWorld() for a non-main VM, as WorkerOrWorkletScriptController does.
WEBCORE_EXPORT void initializeWorkerDOMVMForTesting(JSC::VM&);

// Three constraints, registered in JSVMClientData::initNormalWorld next to DOMGCOutputConstraint:
//  "Dpin": GCDOMRootsConstraint: ConstraintVolatility::GreyedByExecution, Sequential, Sequential.
//          For each pin entry: count > 0 -> appendUnbarriered(cell) (RootMarkReason::DOMPins),
//          else clear PinListed and remove (in place). Also appends every Space::inertStructure.
//  "Dcon": GCDOMConditionalRootsConstraint: ConstraintVolatility::GreyedByMarking, Sequential.
//          For each conditional entry not yet marked: if info.isReachableFromOpaqueRoots(object, visitor)
//          -> appendUnbarriered(cell) (RootMarkReason::DOMConditionalRoots).
//  "Dact": GCDOMPendingActivityConstraint: ConstraintVolatility::GreyedByExecution, Sequential, Sequential.
//          For each pending-activity entry not yet marked: if info.hasPendingActivity(object)
//          -> appendUnbarriered(cell) (RootMarkReason::DOMConditionalRoots). The answer changes only
//          when the mutator runs (phase3-spec §2.6).

} // namespace WebCore
