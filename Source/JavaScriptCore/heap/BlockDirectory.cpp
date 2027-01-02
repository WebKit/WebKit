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

#include "config.h"
#include "BlockDirectory.h"

#include "AlignedMemoryAllocator.h"
#include "BlockDirectoryInlines.h"
#include "Collector.h"
#include "ConcurrentSweeper.h"
#include "Heap.h"
#include "HeapInlines.h"
#include "MarkedSpaceInlines.h"
#include "ResourceExhaustion.h"
#include "SubspaceInlines.h"
#include "SuperSampler.h"

#include <wtf/FunctionTraits.h>
#include <wtf/Lock.h>

namespace JSC {

namespace BlockDirectoryInternal {
static constexpr bool verbose = false;
}

DEFINE_ALLOCATOR_WITH_HEAP_IDENTIFIER(BlockDirectory);

BlockDirectoryDetail::BitsAndBlocks::~BitsAndBlocks()
{
    assertMayReadLockFree();
    unsigned numSegments = m_numSegments.loadRelaxed();
    for (unsigned i = 0; i < numSegments; ++i)
        BlockDirectoryMalloc::free(m_spine[i]);
}

unsigned BlockDirectoryDetail::BitsAndBlocks::ensureCapacityFor(unsigned index)
{
    if (index < capacityRelaxed())
        return 0;
    unsigned segmentIndex = m_numSegments.loadRelaxed();
    RELEASE_ASSERT_RESOURCE_AVAILABLE(segmentIndex < maxSegments, MemoryExhaustion, "Crash intentionally because BlockDirectory capacity is exhausted.");
    m_spine[segmentIndex] = static_cast<Chunk*>(BlockDirectoryMalloc::zeroedMalloc(segmentByteSize(segmentIndex)));
    unsigned newNumSegments = segmentIndex + 1;
    unsigned newCapacity = blockCapacityForSegmentCount(newNumSegments);
    ASSERT(index < newCapacity);
    m_numSegments.store<MemoryOrder::Release>(static_cast<uint8_t>(newNumSegments));
    return newCapacity;
}

BlockDirectory::BlockDirectory(size_t cellSize)
    : m_cellSize(static_cast<unsigned>(cellSize))
{
}

BlockDirectory::~BlockDirectory()
{
    Locker locker { m_localAllocatorsLock };
    while (!m_localAllocators.isEmpty())
        m_localAllocators.begin()->remove();
}

void BlockDirectory::setSubspace(Subspace* subspace)
{
    m_attributes = subspace->attributes();
    m_subspace = subspace;
}

void BlockDirectory::releaseAndNoteIfStealable(Slot slot)
{
    assertHasExclusiveAccess(slot);

    // Read while the block is still ours; once it is released these bits could be modified by whoever claims it next.
    bool stealable = isStealable(slot);
    bool canAllocate = isCanAllocate(slot);
    // Must stay the last bit written for this block; see the comment above m_bitsAndBlocks.
    if (!stealable && !canAllocate) {
        releaseExclusiveAccess(slot);
        return;
    }
    // Pairs with the FullyFenced watch()es in findBlockForAllocation() and findEmptyBlockToSteal(): either
    // the scan sees our release, or our minimize() sees its watch and fails its publish.
    releaseExclusiveAccess<MemoryOrder::FullyFenced>(slot);
    if (canAllocate)
        m_allocationCursor.minimize<MemoryOrder::Relaxed>(slot.index());
    if (!stealable)
        return;
    m_emptyCursor.minimize<MemoryOrder::Relaxed>(slot.index());
    subspace()->alignedMemoryAllocator()->addDirectoryWithEmptyBlocks(this);
}

MarkedBlock::Handle* BlockDirectory::findEmptyBlockToSteal()
{
    // A block that becomes stealable behind us while we search rewinds the cursor, and publishing our
    // result over that would hide the block until prepareForAllocation(). Watching the cursor makes the
    // publish fail instead.
    assertMayAccessBitsUnlocked();
    auto watched = m_emptyCursor.watch<MemoryOrder::FullyFenced>();
    auto iter = (stealableBits() & availableBitsView()).findFrom(watched.value);
    for (; iter; ++iter) {
        if (!acquireExclusiveAccess(iter))
            continue;
        assertHasExclusiveAccess(iter);

        // Recheck under exclusive access; see acquireExclusiveAccess().
        if (isStealable(iter)) [[likely]] {
            dataLogLnIf(BlockDirectoryInternal::verbose, "Acquiring block ", iter.index(), " (findEmptyBlockToSteal) for ", *this);
            // Stealing writes to the block's header to initialize it.
            auto [handle, block] = iter.blockEntry();
            __builtin_prefetch(block, 1);
            m_emptyCursor.tryUpdateWatched<MemoryOrder::Relaxed>(watched, iter.index() + 1);
            return handle;
        }
        releaseAndNoteIfStealable(iter);
    }
    m_emptyCursor.tryUpdateWatched<MemoryOrder::Relaxed>(watched, iter.endIndex());
    return nullptr;
}

MarkedBlock::Handle* BlockDirectory::findBlockForAllocation()
{
    if (canDestroyConcurrently()) {
        if (ConcurrentSweeper* sweeper = markedSpace().heap().concurrentSweeper()) {
            if (m_unsweptCursor.value<MemoryOrder::Relaxed>() != noUnsweptBlocks)
                sweeper->pushDirectoryWithDemand(*this);
        }
    }

    assertMayAccessBitsUnlocked();
    auto watched = m_allocationCursor.watch<MemoryOrder::FullyFenced>();
    auto iter = (canAllocateBitsView() & availableBitsView()).findFrom(watched.value);
    for (; iter; ++iter) {
        if (!acquireExclusiveAccess(iter))
            continue;
        // Recheck under exclusive access; see acquireExclusiveAccess().
        if (!isCanAllocate(iter)) [[unlikely]] {
            releaseAndNoteIfStealable(iter);
            continue;
        }
        assertHasExclusiveAccess(iter);
        auto [handle, block] = iter.blockEntry();
        // Sweeping reads the block header; prefetch it before updating the bit and returning.
        __builtin_prefetch(block);
        setIsCanAllocate(iter, false);
        m_allocationCursor.tryUpdateWatched<MemoryOrder::Relaxed>(watched, iter.index() + 1);
        dataLogLnIf(BlockDirectoryInternal::verbose, "Acquiring block ", iter.index(), " (findBlockForAllocation) for ", *this);
        return handle;
    }
    m_allocationCursor.tryUpdateWatched<MemoryOrder::Relaxed>(watched, iter.endIndex());
    return nullptr;
}

MarkedBlock::Handle* BlockDirectory::tryAllocateBlock(JSC::Heap& heap)
{
    MarkedBlock::Handle* handle = MarkedBlock::tryCreate(heap, subspace()->alignedMemoryAllocator());
    if (!handle)
        return nullptr;
    
    markedSpace().didAddBlock(handle);
    
    return handle;
}

void BlockDirectory::addBlock(MarkedBlock::Handle* block)
{
    ASSERT(markedSpace().heap().vm().currentThreadIsHoldingAPILock());
    markedSpace().heap().assertIsAccessHolder();

    Locker locker { m_bitsAndBlocks.growLock() };
    unsigned numBlocks = m_bitsAndBlocks.numBlocksRelaxed();
    unsigned index;
    if (m_freeBlockIndices.isEmpty()) {
        index = numBlocks;
        if (unsigned newCapacity = m_bitsAndBlocks.ensureCapacityFor(index)) {
            if (subspace()->hasCellSets()) [[unlikely]]
                subspace()->didResizeBits(newCapacity);
        }
    } else
        index = m_freeBlockIndices.takeLast();

    auto [slot, entry] = m_bitsAndBlocks.slotAndEntryFor(index);
    ASSERT(!entry.first);
    entry = { block, &block->block() };

#if ASSERT_ENABLED
#define BLOCK_DIRECTORY_ASSERT_BIT_CLEAR(lowerBitName, capitalBitName, ownership) \
    ASSERT(!is ## capitalBitName(slot));
    FOR_EACH_BLOCK_DIRECTORY_BIT(BLOCK_DIRECTORY_ASSERT_BIT_CLEAR)
#undef BLOCK_DIRECTORY_ASSERT_BIT_CLEAR
#endif

    // This is the point at which the block learns of its cellSize() and attributes().
    block->didAddToDirectory(this, index, slot.chunk());

    dataLogLnIf(BlockDirectoryInternal::verbose, "Adding block ", index, " with exclusive access (addBlock) for ", *this);
    assertHasExclusiveAccess(slot);

    setIsLive(slot, true);
    setIsEmpty(slot, true);

    // When appending, setNumBlocks()'s Release publishes the new spine entry, BlockEntry, and initial
    // bits before any concurrent BitView::Iterator's m_endIndex can see index. Since reused Slots
    // are removed with ~available we effectively already have exclusive access and will synchronize
    // with other growers via the grow lock and everyone else whenever we releaseExclusiveAccess.
    if (index == numBlocks)
        m_bitsAndBlocks.setNumBlocks(index + 1);
}

void BlockDirectory::removeBlock(MarkedBlock::Handle* block, RemoveBlockMode mode)
{
    markedSpace().heap().assertIsAccessHolder();
    Locker locker { m_bitsAndBlocks.growLock() };
    unsigned index = block->index();
    auto [slot, entry] = m_bitsAndBlocks.slotAndEntryFor(index);
    ASSERT(block->directory() == this);
    ASSERT(entry.first == block);
    assertHasExclusiveAccess(slot);

    if (subspace()->hasCellSets()) [[unlikely]]
        subspace()->didRemoveBlock(index);

    clearBitsForRemovedBlock(slot);
    entry = { nullptr, nullptr };
    m_freeBlockIndices.append(index);

    if (mode != RemoveBlockMode::Delete)
        block->didRemoveFromDirectory();
}

bool BlockDirectory::isFreeListedCell(const void* cell)
{
    Locker locker { m_localAllocatorsLock };
    bool result = false;
    m_localAllocators.forEach(
        [&] (LocalAllocator* allocator) {
            if (allocator->isFreeListedCell(cell))
                result = true;
        });
    return result;
}

void BlockDirectory::stopAllocating()
{
    assertMayAccessBitsUnlocked();
    assertSweeperIsSuspended();
    dataLogLnIf(BlockDirectoryInternal::verbose, RawPointer(this), ": BlockDirectory::stopAllocating!");
    m_localAllocators.forEach(
        [&] (LocalAllocator* allocator) {
            allocator->stopAllocating();
            ASSERT(allocator->m_freeList.isClear());
            ASSERT(!allocator->m_lastActiveBlock || !allocator->m_lastActiveBlock->isFreeListed());
        });

#if ASSERT_ENABLED
    if (!(liveBitsView() & ~availableBitsView()).isEmpty()) [[unlikely]] {
        dataLogLn("Not all live blocks are available at stopAllocating");
        dataLogLn(*this);
        dumpBits();
        RELEASE_ASSERT_NOT_REACHED();
    }

    liveBitsView().forEachSetBit([&](auto, auto& entry) {
        ASSERT(!entry.first->isFreeListed());
    });
#endif
}

void BlockDirectory::prepareForAllocation()
{
    m_localAllocators.forEach(
        [&] (LocalAllocator* allocator) {
            allocator->prepareForAllocation();
        });

    assertWorldIsStopped();
    ASSERT(markedSpace().heap().isInPhase(CollectorPhase::End));
    auto firstUnswept = unsweptBitsView().findFrom(0);
    m_unsweptCursor.set<MemoryOrder::Relaxed>(firstUnswept ? firstUnswept.index() : noUnsweptBlocks);
    m_allocationCursor.set<MemoryOrder::Relaxed>(0);

    // endMarking recomputes the empty bits wholesale rather than block by block, so none of the blocks
    // that fell empty there announced themselves the way didFinishUsingBlock does. Re-derive
    // membership from the bits here, once m_emptyCursor has been set to match them.
    auto firstStealable = stealableBits().findFrom(0);
    m_emptyCursor.set<MemoryOrder::Relaxed>(firstStealable ? firstStealable.index() : firstStealable.endIndex());
    if (firstStealable)
        subspace()->alignedMemoryAllocator()->addDirectoryWithEmptyBlocks(this);
    edenBits().clearAll();

    if (Options::useImmortalObjects()) [[unlikely]] {
        // FIXME: Make this work again.
        // https://bugs.webkit.org/show_bug.cgi?id=162296
        RELEASE_ASSERT_NOT_REACHED();
    }
}

void BlockDirectory::stopAllocatingForGood()
{
    dataLogLnIf(BlockDirectoryInternal::verbose, RawPointer(this), ": BlockDirectory::stopAllocatingForGood!");
    
    m_localAllocators.forEach(
        [&] (LocalAllocator* allocator) {
            allocator->stopAllocatingForGood();
        });

    assertSweeperIsSuspended();
#if ASSERT_ENABLED
    if (!(liveBitsView() & ~availableBitsView()).isEmpty()) [[unlikely]] {
        dataLogLn("Not all live blocks are available at stopAllocatingForGood");
        dataLogLn(*this);
        dumpBits();
        RELEASE_ASSERT_NOT_REACHED();
    }
#endif

    Locker locker { m_localAllocatorsLock };
    while (!m_localAllocators.isEmpty())
        m_localAllocators.begin()->remove();
}

void BlockDirectory::lastChanceToFinalize()
{
    forEachBlock(
        [&] (MarkedBlock::Handle* block) {
            block->lastChanceToFinalize();
        });
}

void BlockDirectory::resumeAllocating()
{
    dataLogLnIf(BlockDirectoryInternal::verbose, RawPointer(this), ": BlockDirectory::resumeAllocating!");
    m_localAllocators.forEach(
        [&] (LocalAllocator* allocator) {
            allocator->resumeAllocating();
        });
}

void BlockDirectory::beginMarkingForFullCollection()
{
    assertWorldIsStopped();
    ASSERT(markedSpace().heap().isInPhase(CollectorPhase::Begin));

    // Mark bits are sticky and so is our summary of mark bits. We only clear these during full
    // collections, so if you survived the last collection you will survive the next one so long
    // as the next one is eden.
    markingNotEmptyBits().clearAll();
    markingRetiredBits().clearAll();
}

void BlockDirectory::endMarking()
{
    assertWorldIsStopped();
    ASSERT(markedSpace().heap().isInPhase(CollectorPhase::End));

    allocatedBits().clearAll();
    
#if ASSERT_ENABLED
    if (!(liveBitsView() & ~availableBitsView()).isEmpty()) [[unlikely]] {
        dataLogLn("Live block is not available at end marking.");
        dataLogLn(*this);
        dumpBits();
        RELEASE_ASSERT_NOT_REACHED();
    }
#endif

    // It's surprising and frustrating to comprehend, but the end-of-marking flip does not need to
    // know what kind of collection it is. That knowledge is already encoded in the m_markingXYZ
    // vectors.
    
    switch (m_attributes.destruction) {
    case NeedsDestruction:
    case NeedsDestructionCanBeConcurrent: {
        // Already-swept empty blocks must keep destructible clear because empty-block sweeps do not
        // zap cells and would otherwise run destructors a second time. This saves reading all the
        // dead cells when sweeping to a free list later.
        RELEASE_ASSERT(((emptyBits() & ~destructibleBits()) & (markingNotEmptyBits() | edenBits())).isEmpty());
        destructibleBits() |= liveBits() & ~emptyBits();
        break;
    }

    case MayNeedDestructionCanBeConcurrent: {
        // When this destruction mode is specified, each cell notifies whether this MarkedBlock needs destructor runs conservatively.
        // The bit will be set from the mutator and we use this bit to decide whether we run a destructor.
        // Until we clear the MarkedBlock completely, once this bit is set, this bit is stickily set to the MarkedBlock.
        break;
    }

    case DoesNotNeedDestruction:
        break;
    }

    emptyBits() = liveBits() & ~markingNotEmptyBits();
    canAllocateBits() = liveBits() & ~markingRetiredBits();

    if (BlockDirectoryInternal::verbose) {
        dataLogLn("Bits for ", m_cellSize, ", ", m_attributes, " after endMarking:");
        dumpBits(WTF::dataFile());
    }
}

void BlockDirectory::snapshotUnsweptForEdenCollection()
{
    assertWorldIsStopped();
    ASSERT(markedSpace().heap().isInPhase(CollectorPhase::End));
    unsweptBits() |= edenBits();
}

void BlockDirectory::snapshotUnsweptForFullCollection()
{
    assertWorldIsStopped();
    ASSERT(markedSpace().heap().isInPhase(CollectorPhase::End));
    unsweptBits() = liveBits();
}

template<typename Result, typename Functor>
Result BlockDirectory::findUnsweptBlock(VersionedField& unsweptCursor, NOESCAPE const Functor& onFound)
{
    if (unsweptCursor.value<MemoryOrder::Relaxed>() == noUnsweptBlocks)
        return { };

    auto watched = unsweptCursor.watch<MemoryOrder::FullyFenced>();
    auto iter = (unsweptBitsView() & availableBitsView()).findFrom(watched.value);
    for (; iter; ++iter) {
        if (!acquireExclusiveAccess(iter))
            continue;

        // Recheck under exclusive access; see acquireExclusiveAccess().
        if (isUnswept(iter)) [[likely]]
            return onFound(watched, iter);

        // Even though whoever swept this should have reset the cursor, someone could have moved the cursor over this block
        // while we briefly held exclusive access.
        releaseAndNoteIfStealable(iter);
    }
    unsweptCursor.tryUpdateWatched<MemoryOrder::Relaxed>(watched, noUnsweptBlocks);
    return { };
}

MarkedBlock::Handle* BlockDirectory::findBlockToSweep(VersionedField& unsweptCursor)
{
    assertMayAccessBitsUnlocked();
    return findUnsweptBlock<MarkedBlock::Handle*>(unsweptCursor, [&](VersionedField::Snapshot watched, auto& iter) {
        dataLogLnIf(BlockDirectoryInternal::verbose, "Acquiring block ", iter.index(), " (findBlockToSweep) for ", *this);
        // Leave unsweptCursor at iter.index() rather than advancing past it so callers aren't required to sweep the returned block.
        unsweptCursor.tryUpdateWatched<MemoryOrder::Relaxed>(watched, iter.index());
        return iter.handle();
    });
}

BlockDirectory::BlockToSweep BlockDirectory::findBlockToEagerlySweep(VersionedField& unsweptCursor)
{
    assertMaySweepConcurrently();
    return findUnsweptBlock<BlockToSweep>(unsweptCursor, [&](VersionedField::Snapshot watched, auto& iter) -> BlockToSweep {
        assertHasExclusiveAccess(iter);
        auto [handle, block] = iter.blockEntry();
        ASSERT(handle->index() == iter.index());
#if ASSERT_ENABLED
        ASSERT(canDestroyConcurrently());
        if (isAllocated(iter)) [[unlikely]] {
            WTF::dataFile().atomically([&] (PrintStream& out) {
                out.println("FATAL: ", RawPointer(handle), "->sweepConcurrently: block is allocated.");
                handle->dumpState(out);
                out.println();
            });
            RELEASE_ASSERT_NOT_REACHED();
        }
#endif
        // The mutator may set the destructible bit of a MayNeedDestructionCanBeConcurrent block while we sweep it, but only
        // for a live cell, which this sweep doesn't free. A stale false therefore never skips a dead cell's
        // destructor.
        bool needsDestruction = isDestructible(iter);
        auto emptyMode = isEmpty(iter) ? MarkedBlock::Handle::IsEmpty : MarkedBlock::Handle::NotEmpty;
        if (needsDestruction)
            __builtin_prefetch(block);
        dataLogLnIf(BlockDirectoryInternal::verbose, "Acquiring block ", iter.index(), ", ", RawPointer(handle), " (findBlockToEagerlySweep) for ", *this);
        unsweptCursor.tryUpdateWatched<MemoryOrder::Relaxed>(watched, iter.index() + 1);
        return { handle, emptyMode, needsDestruction };
    });
}

void BlockDirectory::sweepAll()
{
    VersionedField cursor;
    while (MarkedBlock::Handle* block = findBlockToSweep(cursor)) {
        block->sweep(nullptr);
        didFinishUsingBlock(block);
    }
    m_unsweptCursor.set<MemoryOrder::Relaxed>(noUnsweptBlocks);
}

void BlockDirectory::shrink()
{
    assertMayAccessBitsUnlocked();
    for (auto iter = (stealableBits() & availableBitsView()).findFrom(0); iter; ++iter) {
        if (!acquireExclusiveAccess(iter))
            continue;
        assertHasExclusiveAccess(iter);
        // Recheck under exclusive access; see acquireExclusiveAccess().
        if (!isStealable(iter)) [[unlikely]] {
            releaseAndNoteIfStealable(iter);
            continue;
        }
        dataLogLnIf(BlockDirectoryInternal::verbose, "Acquiring block ", iter.index(), " (shrink) for ", *this);
        MarkedBlock::Handle* block = iter.handle();
        block->sweepWeakSetIfNeeded();
        // removeBlock() clears every bit on its way out.
        markedSpace().freeBlock(block);
    }
}

// FIXME: rdar://139998916
MarkedBlock::Handle* BlockDirectory::findMarkedBlockHandleDebug(MarkedBlock* block)
{
    for (auto iter = m_bitsAndBlocks.view<BitsAndBlocks::Kind::Live>().findFrom(0); iter; ++iter) {
        if (iter.block() == block)
            return iter.handle();
    }
    return nullptr;
}

void BlockDirectory::assertNoUnswept()
{
    if (!ASSERT_ENABLED)
        return;

    assertMayAccessBitsUnlocked();
    if (unsweptBitsView().isEmpty())
        return;

    dataLog("Assertion failed: unswept not empty in ", *this, ".\n");
    dumpBits();
    ASSERT_NOT_REACHED();
}

void BlockDirectory::didFinishUsingBlock(MarkedBlock::Handle* handle)
{
    if (isAvailable(handle)) [[unlikely]] {
        dataLogLn("Finish using on a block that's already available: ", handle->index());
        dumpBits();
        RELEASE_ASSERT_NOT_REACHED();
    }

    dataLogLnIf(BlockDirectoryInternal::verbose, "Releasing block ", handle->index(), " (didFinishUsingBlock) for ", *this);
    releaseAndNoteIfStealable(slotFor(handle));
}

void BlockDirectory::didFinishUsingUnstealableBlock(MarkedBlock::Handle* handle)
{
    assertHasExclusiveAccess(handle);
    ASSERT(!isStealable(handle));
    ASSERT(!isCanAllocate(handle));
    dataLogLnIf(BlockDirectoryInternal::verbose, "Releasing block ", handle->index(), " (didFinishUsingUnstealableBlock) for ", *this);
    releaseExclusiveAccess(handle);
}

RefPtr<SharedTask<MarkedBlock::Handle*()>> BlockDirectory::parallelNotEmptyBlockSource()
{
    class Task final : public SharedTask<MarkedBlock::Handle*()> {
    public:
        Task(BlockDirectory& directory)
            : m_directory(directory)
        {
        }
        
        MarkedBlock::Handle* run() final
        {
            if (m_done)
                return nullptr;
            Locker locker { m_lock };
            m_directory.assertMayAccessBitsUnlocked();
            auto iter = m_directory.markingNotEmptyBitsView().findFrom(m_index);
            if (!iter) {
                m_done = true;
                return nullptr;
            }
            m_index = iter.index() + 1;
            return iter.handle();
        }
        
    private:
        BlockDirectory& m_directory WTF_GUARDED_BY_LOCK(m_lock);
        unsigned m_index WTF_GUARDED_BY_LOCK(m_lock) { 0 };
        Lock m_lock;
        bool m_done { false };
    };

    return adoptRef(new Task(*this));
}

void BlockDirectory::dump(PrintStream& out) const
{
    out.print(RawPointer(this), ":", m_cellSize, "/", m_attributes);
}

void BlockDirectory::dumpBits(PrintStream& out)
{
    unsigned maxNameLength = 0;
    forEachBitVectorWithName(
        [&](auto vectorRef, const char* name) {
            UNUSED_PARAM(vectorRef);
WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN
            unsigned length = strlen(name);
WTF_ALLOW_UNSAFE_BUFFER_USAGE_END
            maxNameLength = std::max(maxNameLength, length);
        });
    
    forEachBitVectorWithName(
        [&](auto vectorRef, const char* name) {
            out.print("    ", name, ": ");
WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN
            for (unsigned i = maxNameLength - strlen(name); i--;)
WTF_ALLOW_UNSAFE_BUFFER_USAGE_END
                out.print(" ");
            out.print(vectorRef, "\n");
        });
}

MarkedSpace& BlockDirectory::markedSpace() const
{
    return m_subspace->space();
}

#if ASSERT_ENABLED
void BlockDirectory::assertMayAccessBitsUnlocked() const
{
    JSC::Heap& heap = markedSpace().heap();
    if (heap.worldIsStopped())
        heap.collector().assertIsConductorOrHelper();
    else
        heap.assertIsExclusiveAccessHolder();
}

void BlockDirectory::assertSweeperIsSuspended() const
{
    assertMayAccessBitsUnlocked();
    ConcurrentSweeper* sweeper = markedSpace().heap().concurrentSweeper();
    ASSERT(!sweeper || sweeper->isSuspended());
}

void BlockDirectory::assertMaySweepConcurrently() const
{
    JSC::Heap& heap = markedSpace().heap();
    ASSERT(!heap.worldIsStopped());
    ConcurrentSweeper* sweeper = heap.concurrentSweeper();
    ASSERT(sweeper && !sweeper->isSuspended());
}

void BlockDirectory::assertWorldIsStopped() const WTF_IGNORES_THREAD_SAFETY_ANALYSIS
{
    // Bulk rewrites happen in Begin and End, where the conductor runs alone.
    ASSERT(markedSpace().heap().worldIsStopped());
    ASSERT(markedSpace().heap().currentThreadIsConductor());
    ASSERT((liveBitsView() & ~availableBitsView()).isEmpty());
}
#endif
} // namespace JSC

