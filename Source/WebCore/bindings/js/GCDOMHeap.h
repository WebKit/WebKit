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
#include <WebCore/GCPersistentSet.h>
#include <memory>
#include <optional>
#include <wtf/Function.h>
#include <wtf/HashSet.h>
#include <wtf/Noncopyable.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/ThreadSafeRefCounted.h>
#include <wtf/Vector.h>
#include <wtf/text/WTFString.h>

namespace JSC {
class AbstractSlotVisitor;
class IsoSubspace;
class SlotVisitor;
class Subspace;
namespace GCClient {
class IsoSubspace;
}
}

namespace WebCore {

class GCDOMHeap;
struct GCRootedBufferHeader;
struct GCRootedMalloc;

class GCDOMHeap final : private JSC::HeapObserver {
    WTF_MAKE_TZONE_ALLOCATED(GCDOMHeap);
    WTF_MAKE_NONCOPYABLE(GCDOMHeap);
public:
    explicit GCDOMHeap(JSC::VM&);
    ~GCDOMHeap();

    JSC::VM& vm() const { return m_vm; }

    struct Space {
        std::unique_ptr<JSC::IsoSubspace> server;
        std::unique_ptr<JSC::GCClient::IsoSubspace> client;
        JSC::Structure* inertStructure { nullptr };
    };
    Space& spaceFor(const GCTypeInfo& info)
    {
        unsigned index = info.index.load(std::memory_order_relaxed);
        if (index - 1 < m_spaces.size()) [[likely]] {
            auto& space = m_spaces[index - 1];
            if (space.client) [[likely]]
                return space;
        }
        return createSpace(info);
    }
    WEBCORE_EXPORT JSC::GCClient::IsoSubspace& outOfLineWrapperSpace();
    bool isOutOfLineWrapperCell(const JSC::JSCell*) const;

    bool isWeakListedAtConstruction(JSC::JSCell*);
    void appendWeak(JSC::JSCell*);
    void registerWeakMemberOwner(JSC::JSCell*);
    void appendConditionalRoot(JSC::JSCell*);

    void appendDeathCallback(JSC::JSCell*, Function<void()>&&);
    WEBCORE_EXPORT void moveDeathCallbacksOfDeadObjectsToDeferredWork();

    void didExposeCell(JSC::JSCell*, const GCObject&, const GCTypeInfo&);

    void reconcileAtGCEnd(JSC::CollectionScope);

    template<typename Visitor> void visitRoots(Visitor&);
    template<typename Visitor> void visitConditionalRoots(Visitor&);
    template<typename Visitor> void visitPendingActivity(Visitor&);

    void registerConstraints();

    enum class ListUpkeep : bool { IfWasteful, All };
    WEBCORE_EXPORT void runListUpkeep(ListUpkeep);

    [[nodiscard]] WEBCORE_EXPORT bool releasePersistentsBeforeVMDestruction();
    size_t livePersistentCount() const { return m_persistentSet.liveSlotCount(); }
    GCPersistentSet& persistentSet() { return m_persistentSet; }
    const GCPersistentSet& persistentSet() const { return m_persistentSet; }
    unsigned persistentBlockCountForTesting() const { return m_persistentSet.blockCount(); }
    unsigned persistentDirtyBlockCountForTesting() const { return m_persistentSet.dirtyBlockCountForTesting(); }
    unsigned persistentAvailableBlockCountForTesting() const { return m_persistentSet.availableBlockCountForTesting(); }
    bool hasSparePersistentBlockForTesting() const { return m_persistentSet.hasSpareBlockForTesting(); }
    static JSC::JSCell* cellForGCObject(const GCObject& object) { return object.cellForGCObject(); }
    WEBCORE_EXPORT static unsigned releasePersistentsBeforeVMDestructionCountForTesting();

    WEBCORE_EXPORT Vector<std::pair<String, unsigned>> pinnedObjectsForTesting() const;
    WEBCORE_EXPORT Vector<std::tuple<JSC::JSCell*, String, unsigned>> pinnedCellsForTesting() const;
    WEBCORE_EXPORT unsigned liveNodeCountForTesting();
    size_t weakListCapacityForTesting() const { return m_weak.capacity(); }
    size_t weakListSizeForTesting() const { return m_weak.size(); }
    WEBCORE_EXPORT size_t rootedBufferCountForTesting() const;
    size_t weakMemberOwnerListSizeForTesting() const { return m_weakMemberOwners.size(); }
    size_t youngWeakCountForTesting() const { return m_weak.size() - m_youngWeakBegin; }
    JSC::JSCell* cellContaining(const void* address);
    size_t conditionalListSizeForTesting() const { return m_conditional.size(); }
    size_t deathCallbackCountForTesting() const { return m_deathCallbacks.size(); }
    size_t pendingActivityListSizeForTesting() const { return m_pendingActivity.size(); }
    unsigned verifiedCellCountForTesting() const { return m_verifiedCellCount; }
    WEBCORE_EXPORT size_t deferredSweepBlockBytesForTesting() const;
    WEBCORE_EXPORT size_t deferredSweepPreciseAllocationCountForTesting() const;
    WEBCORE_EXPORT void setDeferredSweepBudgetForTesting(std::optional<size_t>);

private:
    void willGarbageCollect() final { }
    void didGarbageCollect(JSC::CollectionScope) final;

    void verifyEmbedderTracing();
    void verifyRendererNodesAreMarked();
    NEVER_INLINE void visitRootedBuffers(JSC::SlotVisitor&);
    void linkRootedBuffer(GCRootedBufferHeader*);
    void unlinkRootedBuffer(GCRootedBufferHeader*);
    Space& createSpace(const GCTypeInfo&);

    void requestFullCollection();
    void scheduleListUpkeep();
    void scheduleQuiescentSweep(Seconds delay = 0_s);
    void performQuiescentSweep();
    std::atomic<bool> m_listUpkeepIsPending { false };
    std::atomic<bool> m_quiescentSweepIsScheduled { false };
    bool m_requestsFullCollections { false };
    bool m_verifiesRendererNodes { false };
    std::atomic<bool> m_fullCollectionRequestIsPending { false };
    std::atomic<uint64_t> m_fullCollectionCount { 0 };

    JSC::VM& m_vm;
    GCPersistentSet m_persistentSet;
    Vector<Space> m_spaces;
    friend struct GCRootedMalloc;
    GCRootedBufferHeader* m_rootedBuffers { nullptr };
    const JSC::Subspace* m_lastConstructedSubspace { nullptr };
    bool m_lastConstructedIsWeakListedAtConstruction { false };
    Vector<JSC::JSCell*> m_weak;
    size_t m_youngWeakBegin { 0 };
    Vector<JSC::JSCell*> m_weakMemberOwners;
    size_t m_youngWeakMemberOwnersBegin { 0 };
    HashSet<JSC::JSCell*> m_youngWeakMemberOwnersSet;
    uint64_t m_weakMemberOwnerEpoch { 0 };
    uint64_t m_youngWeakMemberOwnersSetEpoch { 0 };
    Vector<JSC::JSCell*> m_conditional;
    Vector<JSC::JSCell*> m_pendingActivity;

    Vector<std::pair<JSC::JSCell*, Function<void()>>> m_deathCallbacks;
    size_t m_firstDeadDeathCallback { 0 };
    struct DeathCallbackDrainToken : ThreadSafeRefCounted<DeathCallbackDrainToken> {
        WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(DeathCallbackDrainToken);
        GCDOMHeap* heap;
        std::atomic<bool> isScheduled { false };
        explicit DeathCallbackDrainToken(GCDOMHeap& heap)
            : heap(&heap)
        {
        }
    };
    Ref<DeathCallbackDrainToken> m_deathCallbackDrainToken;
    std::unique_ptr<JSC::IsoSubspace> m_outOfLineServer;
    std::unique_ptr<JSC::GCClient::IsoSubspace> m_outOfLineClient;
    unsigned m_verifiedCellCount { 0 };
};

WEBCORE_EXPORT GCDOMHeap& gcDOMHeap(JSC::VM&);
WEBCORE_EXPORT GCDOMHeap& currentThreadDOMHeap();

WEBCORE_EXPORT void initializeWorkerDOMVMForTesting(JSC::VM&);

} // namespace WebCore
