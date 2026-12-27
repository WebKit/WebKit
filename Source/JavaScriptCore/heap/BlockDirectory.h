/*
 * Copyright (C) 2012-2024, 2026 Apple Inc. All rights reserved.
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

#pragma once

#include <JavaScriptCore/BlockDirectoryBitsAndBlocks.h>
#include <JavaScriptCore/CellAttributes.h>
#include <JavaScriptCore/FreeList.h>
#include <JavaScriptCore/JSExportMacros.h>
#include <JavaScriptCore/LocalAllocator.h>
#include <JavaScriptCore/MarkedBlock.h>
#include <wtf/Atomics.h>
#include <wtf/DataLog.h>
#include <wtf/DebugHeap.h>
#include <wtf/Lock.h>
#include <wtf/SharedTask.h>
#include <wtf/Vector.h>
#include <wtf/VersionedField.h>

namespace JSC {

class GCDeferralContext;
class Heap;
class IsoCellSet;
class MarkedSpace;
class LLIntOffsetsExtractor;

class BlockDirectory {
    WTF_MAKE_NONCOPYABLE(BlockDirectory);
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED_WITH_HEAP_IDENTIFIER(BlockDirectory, BlockDirectory);
    
    friend class LLIntOffsetsExtractor;

public:
    using BitsAndBlocks = BlockDirectoryDetail::BitsAndBlocks;
    using Slot = BitsAndBlocks::Slot;

    BlockDirectory(size_t cellSize);
    ~BlockDirectory();
    NODELETE void setSubspace(Subspace*);
    void lastChanceToFinalize();
    void prepareForAllocation();
    void stopAllocating();
    void stopAllocatingForGood();
    void resumeAllocating();
    NODELETE void beginMarkingForFullCollection();
    void endMarking();
    NODELETE void snapshotUnsweptForEdenCollection();
    NODELETE void snapshotUnsweptForFullCollection();
    void sweepAll();
    void shrink();
    void assertNoUnswept();
    size_t cellSize() const { return m_cellSize; }
    CellAttributes attributes() const { return m_attributes; }
    DestructionMode destruction() const { return m_attributes.destruction; }
    HeapCell::Kind cellKind() const { return m_attributes.cellKind; }

    inline void forEachBlock(NOESCAPE const WTF::Invocable<void(MarkedBlock::Handle*)> auto&);
    inline void forEachNotEmptyBlock(NOESCAPE const WTF::Invocable<void(MarkedBlock::Handle*)> auto&);

    // Intended for diagnostics only (rdar://157153895)
    bool isFreeListedCell(const void*);

    RefPtr<SharedTask<MarkedBlock::Handle*()>> parallelNotEmptyBlockSource();
    
    void addBlock(MarkedBlock::Handle*);
    enum class WillDeleteBlock : bool { No, Yes };
    // If WillDeleteBlock::Yes is passed then the block will be left in an invalid state. We do this, however, to avoid potentially paging in / decompressing old blocks to update their handle just before freeing them.
    void removeBlock(MarkedBlock::Handle*, WillDeleteBlock = WillDeleteBlock::No);

#if ASSERT_ENABLED
    JS_EXPORT_PRIVATE void assertMayAccessBitsUnlocked() const WTF_ASSERTS_ACQUIRED_SHARED_CAPABILITY(m_bulkBitAccess);
#else
    ALWAYS_INLINE void assertMayAccessBitsUnlocked() const WTF_ASSERTS_ACQUIRED_SHARED_CAPABILITY(m_bulkBitAccess) { }
#endif

    ALWAYS_INLINE void assertHasExclusiveAccess(const MarkedBlock::Handle* block) const WTF_ASSERTS_ACQUIRED_CAPABILITY(m_blockOwnership) { ASSERT_UNUSED(block, !isAvailable(block)); }
    ALWAYS_INLINE void assertHasExclusiveAccess(Slot slot) const WTF_ASSERTS_ACQUIRED_CAPABILITY(m_blockOwnership) { ASSERT_UNUSED(slot, !isAvailable(slot)); }

#if ASSERT_ENABLED
    JS_EXPORT_PRIVATE void assertWorldIsStopped() const WTF_ASSERTS_ACQUIRED_CAPABILITY(m_bulkBitAccess) WTF_ASSERTS_ACQUIRED_CAPABILITY(m_blockOwnership);
#else
    ALWAYS_INLINE void assertWorldIsStopped() const WTF_ASSERTS_ACQUIRED_CAPABILITY(m_bulkBitAccess) WTF_ASSERTS_ACQUIRED_CAPABILITY(m_blockOwnership) { }
#endif

    // HeapCell::notifyNeedsDestruction() may set a block's destructible bit without holding exclusive access.
    // It's only used in MayNeedDestructionCanBeConcurrent subspaces, where the owner clears the bit only when it sweeps an
    // empty block. A cell being notified is live, so its block isn't empty and the two can't race.
    void assertMayNotifyNeedsDestruction() const WTF_ASSERTS_ACQUIRED_CAPABILITY(m_blockOwnership) { }

    ALWAYS_INLINE Slot slotFor(const MarkedBlock::Handle* block) const
    {
        ASSERT(block->directory() == this);
        return Slot(block->directoryChunk(), block->index());
    }

    // Bulk writes require exclusive m_bulkBitAccess (world stopped); bulk bit-view scans require shared
    // m_bulkBitAccess (assertMayAccessBitsUnlocked()); single-bit writes to BlockOwned bits require m_blockOwnership.
#define BLOCK_DIRECTORY_BIT_OWNERSHIP_BlockOwned WTF_REQUIRES_LOCK(m_blockOwnership)
#define BLOCK_DIRECTORY_BIT_OWNERSHIP_Unowned
#define BLOCK_DIRECTORY_BIT_ACCESSORS(lowerBitName, capitalBitName, ownership)     \
    ALWAYS_INLINE bool is ## capitalBitName(Slot slot) const { return slot.bit<BitsAndBlocks::Kind::capitalBitName>().concurrentGet<MemoryOrder::Relaxed>(); } \
    ALWAYS_INLINE bool is ## capitalBitName(const MarkedBlock::Handle* block) const { return is ## capitalBitName(slotFor(block)); } \
    ALWAYS_INLINE auto lowerBitName ## BitsView() const WTF_REQUIRES_SHARED_CAPABILITY(m_bulkBitAccess) { return m_bitsAndBlocks.view<BitsAndBlocks::Kind::capitalBitName>(); } \
    ALWAYS_INLINE auto lowerBitName ## Bits() WTF_REQUIRES_CAPABILITY(m_bulkBitAccess) { return m_bitsAndBlocks.ref<BitsAndBlocks::Kind::capitalBitName>(); } \
    \
    ALWAYS_INLINE void setIs ## capitalBitName(Slot slot, bool value) BLOCK_DIRECTORY_BIT_OWNERSHIP_ ## ownership { slot.bit<BitsAndBlocks::Kind::capitalBitName>().concurrentSet<MemoryOrder::Relaxed>(value); } \
    ALWAYS_INLINE void setIs ## capitalBitName(const MarkedBlock::Handle* block, bool value) BLOCK_DIRECTORY_BIT_OWNERSHIP_ ## ownership { setIs ## capitalBitName(slotFor(block), value); } \
    ALWAYS_INLINE bool testAndClearIs ## capitalBitName(Slot slot) BLOCK_DIRECTORY_BIT_OWNERSHIP_ ## ownership { return slot.bit<BitsAndBlocks::Kind::capitalBitName>().concurrentTestAndClear<MemoryOrder::Relaxed>(); } \
    ALWAYS_INLINE bool testAndClearIs ## capitalBitName(const MarkedBlock::Handle* block) BLOCK_DIRECTORY_BIT_OWNERSHIP_ ## ownership { return testAndClearIs ## capitalBitName(slotFor(block)); }

    FOR_EACH_BLOCK_DIRECTORY_BIT(BLOCK_DIRECTORY_BIT_ACCESSORS)
#undef BLOCK_DIRECTORY_BIT_ACCESSORS
#undef BLOCK_DIRECTORY_BIT_OWNERSHIP_Unowned
#undef BLOCK_DIRECTORY_BIT_OWNERSHIP_BlockOwned

    // The available bit acts as an inverted per-block lock (1 = available, 0 = held or ~isLive);
    // clearing it acquires exclusive access and allows writing that block's BlockOwned bits.
    // Callers that pick a block by scanning the bits must recheck those bits after this returns true to avoid TOCTOU bugs.
    [[nodiscard]] ALWAYS_INLINE bool acquireExclusiveAccess(Slot slot) { return slot.bit<BitsAndBlocks::Kind::Available>().concurrentTestAndClear<MemoryOrder::Acquire>(); }
    [[nodiscard]] ALWAYS_INLINE bool acquireExclusiveAccess(const MarkedBlock::Handle* block) { return acquireExclusiveAccess(slotFor(block)); }

    void acquireExclusiveAccessOrCrash(const MarkedBlock::Handle* block) WTF_ASSERTS_ACQUIRED_CAPABILITY(m_blockOwnership)
    {
        bool acquired = acquireExclusiveAccess(block);
        RELEASE_ASSERT(acquired);
    }

    template<MemoryOrder order = MemoryOrder::Release>
    ALWAYS_INLINE void releaseExclusiveAccess(Slot slot) { slot.bit<BitsAndBlocks::Kind::Available>().concurrentSet<order>(true); }

    template<MemoryOrder order = MemoryOrder::Release>
    ALWAYS_INLINE void releaseExclusiveAccess(const MarkedBlock::Handle* block) { releaseExclusiveAccess<order>(slotFor(block)); }

    // A destructible block still owes its old owner a destructor pass over every one of its cells,
    // and whoever took it would have to pay that inline, so it stays with the sweeper until the bit
    // says the destructors have run.
    ALWAYS_INLINE auto stealableBits() const WTF_REQUIRES_SHARED_CAPABILITY(m_bulkBitAccess) { return emptyBitsView() & ~destructibleBitsView(); }
    ALWAYS_INLINE bool isStealable(Slot slot) const { return isEmpty(slot) && !isDestructible(slot); }

    void clearBitsForRemovedBlock(Slot slot) WTF_REQUIRES_LOCK(m_blockOwnership)
    {
        ASSERT(!isAvailable(slot));
#define BLOCK_DIRECTORY_BIT_CLEAR(lowerBitName, capitalBitName, ownership) \
        setIs ## capitalBitName(slot, false);
        FOR_EACH_BLOCK_DIRECTORY_BIT(BLOCK_DIRECTORY_BIT_CLEAR)
#undef BLOCK_DIRECTORY_BIT_CLEAR
    }

    void forEachBitVectorWithName(NOESCAPE const WTF::Invocable<void(BitsAndBlocks::DynamicBitView, const char*)> auto& func) const
    {
#define BLOCK_DIRECTORY_BIT_CALLBACK(lowerBitName, capitalBitName, ownership) \
        func(m_bitsAndBlocks.view(BitsAndBlocks::Kind::capitalBitName), #capitalBitName);
        FOR_EACH_BLOCK_DIRECTORY_BIT(BLOCK_DIRECTORY_BIT_CALLBACK)
#undef BLOCK_DIRECTORY_BIT_CALLBACK
    }

    BlockDirectory* nextDirectory() const { return m_nextDirectory; }
    BlockDirectory* nextDirectoryInSubspace() const { return m_nextDirectoryInSubspace; }

    void setNextDirectory(BlockDirectory* directory) { m_nextDirectory = directory; }
    void setNextDirectoryInSubspace(BlockDirectory* directory) { m_nextDirectoryInSubspace = directory; }

    MarkedBlock::Handle* findEmptyBlockToSteal();

    void releaseAndNoteIfStealable(Slot);

    inline MarkedBlock::Handle* findBlockToSweep();
    MarkedBlock::Handle* findBlockToSweep(unsigned& unsweptCursor);

    // FIXME: rdar://139998916
    NODELETE MarkedBlock::Handle* findMarkedBlockHandleDebug(MarkedBlock*);

    void didFinishUsingBlock(MarkedBlock::Handle*);

    Subspace* subspace() const { return m_subspace; }
    NODELETE MarkedSpace& markedSpace() const;
    
    void dump(PrintStream&) const;
    void dumpBits(PrintStream& = WTF::dataFile());

    unsigned bitsCapacity() const { return m_bitsAndBlocks.capacity(); }

private:
    friend class AlignedMemoryAllocator;
    friend class IsoCellSet;
    friend class LocalAllocator;
    friend class LocalSideAllocator;
    friend class MarkedBlock;

    MarkedBlock::Handle* findBlockForAllocation(LocalAllocator&);

    MarkedBlock::Handle* tryAllocateBlock(Heap&);

    unsigned m_cellSize;
    CellAttributes m_attributes;
    NO_UNIQUE_ADDRESS BlockDirectoryDetail::BlockOwnership m_blockOwnership;
    NO_UNIQUE_ADDRESS BlockDirectoryDetail::BulkBitAccess m_bulkBitAccess;

    VersionedField m_emptyCursor { 0 };

    // FIXME: All of these should probably be references.
    // https://bugs.webkit.org/show_bug.cgi?id=166988
    Subspace* m_subspace { nullptr };
    BlockDirectory* m_nextDirectory { nullptr };
    BlockDirectory* m_nextDirectoryInSubspace { nullptr };

    // Single-bit writes use relaxed atomics and are ordered by acquiring/releasing the block's
    // available bit, so releasing exclusive access must be the holder's last write to that block's
    // BlockOwned bits.
    BitsAndBlocks m_bitsAndBlocks;

    // Placed after m_bitsAndBlocks so the cold tail of m_bitsAndBlocks.m_spine separates sweeper writes from
    // mutator-hot fields and avoids false sharing.
    VersionedField m_unsweptCursor { 0 };
    BlockDirectory* m_nextDirectoryWithEmptyBlocks { nullptr };
    Atomic<bool> m_isOnEmptyBlocksList { false };
    Lock m_localAllocatorsLock;
    // FIXME: Replace with a free-block cursor (or cursor + count) and scan ~live under growLock()
    // instead of keeping a Vector whose buffer never shrinks.
    Vector<unsigned> m_freeBlockIndices WTF_GUARDED_BY_LOCK(m_bitsAndBlocks.growLock());
    SentinelLinkedList<LocalAllocator, BasicRawSentinelNode<LocalAllocator>> m_localAllocators;
};

} // namespace JSC
