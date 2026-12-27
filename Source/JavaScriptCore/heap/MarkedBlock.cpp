/*
 * Copyright (C) 2011-2026 Apple Inc. All rights reserved.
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
#include "MarkedBlock.h"

#include "AlignedMemoryAllocator.h"
#include "FreeList.h"
#include "IsoCellSetInlines.h"
#include "JSCJSValueInlines.h"
#include "MarkedBlockInlines.h"
#include "SweepingScope.h"
#include "VMManager.h"
#include "WeakSetInlines.h"
#include <wtf/CommaPrinter.h>
#include <wtf/Scope.h>

#if PLATFORM(COCOA)
#include <wtf/cocoa/CrashReporter.h>
#endif

WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN

namespace JSC {
namespace MarkedBlockInternal {
static constexpr bool verbose = false;
}

static constexpr bool computeBalance = false;
static size_t balance;

DEFINE_ALLOCATOR_WITH_HEAP_IDENTIFIER(MarkedBlock);
DEFINE_ALLOCATOR_WITH_HEAP_IDENTIFIER(MarkedBlockHandle);

MarkedBlock::Handle* MarkedBlock::tryCreate(JSC::Heap& heap, AlignedMemoryAllocator* alignedMemoryAllocator)
{
    if (computeBalance) {
        balance++;
        if (!(balance % 10))
            dataLog("MarkedBlock Balance: ", balance, "\n");
    }
    void* blockSpace = alignedMemoryAllocator->tryAllocateAlignedMemory(blockSize, blockSize);
    if (!blockSpace)
        return nullptr;
    if (scribbleFreeCells())
        scribble(blockSpace, blockSize);
    return new Handle(heap, alignedMemoryAllocator, blockSpace);
}

MarkedBlock::Handle::Handle(JSC::Heap& heap, AlignedMemoryAllocator* alignedMemoryAllocator, void* blockSpace)
    : m_alignedMemoryAllocator(alignedMemoryAllocator)
    , m_block(new (NotNull, blockSpace) MarkedBlock(heap.vm(), *this))
    , m_weakSet(heap.vm())
{
    heap.didAllocateBlock(blockSize);
}

MarkedBlock::Handle::~Handle()
{
    JSC::Heap& heap = *this->heap();
    if (computeBalance) {
        balance--;
        if (!(balance % 10))
            dataLog("MarkedBlock Balance: ", balance, "\n");
    }
    m_directory->removeBlock(this, BlockDirectory::RemoveBlockMode::Delete);
    m_block->~MarkedBlock();
    m_alignedMemoryAllocator->freeAlignedMemory(m_block);
    heap.didFreeBlock(blockSize);
}

MarkedBlock::MarkedBlock(VM& vm, Handle& handle)
{
    new (&header()) Header(vm, handle);
    dataLogLnIf(MarkedBlockInternal::verbose, RawPointer(this), ": Allocated.");
}

MarkedBlock::~MarkedBlock()
{
    dataLogLnIf(MarkedBlockInternal::verbose, RawPointer(this), ": Deallocated.");
    header().~Header();
}

MarkedBlock::Header::Header(VM& vm, Handle& handle)
    : m_handle(handle)
    , m_vm(&vm)
{
}

MarkedBlock::Header::~Header() = default;

void MarkedBlock::Handle::unsweepWithNoNewlyAllocated()
{
    dataLogLnIf(MarkedBlockInternal::verbose, RawPointer(this), "/", RawPointer(&blockHeader()), ": unsweepWithNoNewlyAllocated");
    RELEASE_ASSERT(m_isFreeListed);
    m_isFreeListed = false;
    m_directory->assertHasExclusiveAccess(this);
    ASSERT(!m_directory->isEmpty(this));
    ASSERT(!m_directory->isCanAllocate(this));
    m_directory->didFinishUsingUnstealableBlock(this);
}

void MarkedBlock::Handle::stopAllocating(const FreeList& freeList, StopAllocatingMode mode)
{
    Locker locker { blockHeader().m_lock };
    
    dataLogLnIf(MarkedBlockInternal::verbose, RawPointer(this), "/", RawPointer(&blockHeader()), ": MarkedBlock::Handle::stopAllocating! Heap: (", space()->markingVersion(), ", ", space()->newlyAllocatedVersion(), ") Block: (", m_isFreeListed, ", ", blockHeader().m_newlyAllocatedVersion, ")");
    ASSERT(!m_directory->isAllocated(this));
    ASSERT(!m_directory->isEmpty(this));

    if (!m_isFreeListed) {
        if (MarkedBlockInternal::verbose)
            dataLog("There ain't no newly allocated.\n");
        // This means that we either didn't use this block at all for allocation since last GC, we
        // stopped right after consuming the last cell of the free list, or someone had already
        // done stopAllocating() before.
        ASSERT(freeList.allocationWillFail());
        directory()->didFinishUsingBlock(this);
        return;
    }
    
    if constexpr (MarkedBlockInternal::verbose) {
        WTF::dataFile().atomically([&] (PrintStream& out) {
            out.println(RawPointer(this), "/", RawPointer(&blockHeader()), ": Free list: ", freeList);
            block().dumpBits(out);
        });
    }

    if (mode == StopAllocatingMode::ForGood) {
        // MarkedSpace::lastChanceToFinalize() runs next and clears the newly-allocated bitmap before
        // sweeping, so computing it here would be wasted work. The free list still has to be zapped:
        // the sweep runs a destructor for every cell that is not zapped.
        if (m_attributes.destruction != DoesNotNeedDestruction) {
            freeList.forEach([&] (HeapCell* cell) {
                cell->zap(HeapCell::StopAllocating);
            }, cellSize());
        }
        m_isFreeListed = false;
        directory()->didFinishUsingBlock(this);
        return;
    }

    // Roll back to a coherent state for heap introspection. Cells newly allocated from our free list
    // are not currently marked, so we need another way to tell what's live vs dead. Since we swept
    // this cycle we know every cell not on the free list is live so we just update that information.
    HeapVersion newlyAllocatedVersion = space()->newlyAllocatedVersion();
    blockHeader().m_newlyAllocated.clearAll();
    blockHeader().m_newlyAllocated.setEachNthBit(m_atomsPerCell, m_startAtom, endAtom);
    bool needsZapping = m_attributes.destruction != DoesNotNeedDestruction;
    freeList.forEachInterval(
        [&](char* intervalStart, char* intervalEnd) {
            if (needsZapping || MarkedBlockInternal::verbose) {
                for (char* cell = intervalStart; cell < intervalEnd; cell += cellSize()) {
                    if constexpr (MarkedBlockInternal::verbose)
                        dataLog("Free cell: ", RawPointer(cell), "\n");
                    if (needsZapping)
                        std::bit_cast<HeapCell*>(cell)->zap(HeapCell::StopAllocating);
                }
            }
            locker.assertIsHolding(blockHeader().m_lock);
            blockHeader().m_newlyAllocated.clearEachNthBit(m_atomsPerCell, block().candidateAtomNumber(intervalStart), block().candidateAtomNumber(intervalEnd));
        });
    blockHeader().m_newlyAllocatedVersion = newlyAllocatedVersion;

    if constexpr (MarkedBlockInternal::verbose) {
        WTF::dataFile().atomically([&] (PrintStream& out) {
            out.println(RawPointer(this), "/", RawPointer(&blockHeader()), ": MarkedBlock::Handle::stopAllocating! now");
            block().dumpBits(out);
        });
    }

    m_isFreeListed = false;
    directory()->didFinishUsingBlock(this);
}

void MarkedBlock::Handle::lastChanceToFinalize()
{
    m_directory->assertSweeperIsSuspended();
    m_directory->acquireExclusiveAccessOrCrash(this);
    m_directory->setIsAllocated(this, false);
    m_weakSet.lastChanceToFinalize();
    if (m_directory->isEmpty(this) && !m_directory->isDestructible(this))
        return;
    if (m_attributes.destruction != DoesNotNeedDestruction) {
        m_directory->setIsDestructible(this, true);
        blockHeader().m_needsDestruction.storeRelaxed(true);
    }
    m_directory->setIsUnswept(this, true);
    blockHeader().assertConcurrentWriteAccess();
    blockHeader().m_marks.clearAll();
    block().clearHasAnyMarked();
    blockHeader().m_markingVersion = heap()->objectSpace().markingVersion();
    blockHeader().m_newlyAllocated.clearAll();
    blockHeader().m_newlyAllocatedVersion = heap()->objectSpace().newlyAllocatedVersion();
    sweep(nullptr);
}

void MarkedBlock::Handle::resumeAllocating(FreeList& freeList)
{
    BlockDirectory* directory = this->directory();
    directory->assertSweeperIsSuspended();
    directory->acquireExclusiveAccessOrCrash(this);
    dataLogLnIf(MarkedBlockInternal::verbose, RawPointer(this), "/", RawPointer(&blockHeader()), ": MarkedBlock::Handle::resumeAllocating! (", space()->markingVersion(), ", ", space()->newlyAllocatedVersion(), ")");

    {
        Locker locker { blockHeader().m_lock };
        
        ASSERT(!directory->isAllocated(this));
        ASSERT(!isFreeListed());
    }

    // Re-create our free list from before stopping allocation. Note that this may return an empty
    // freelist, in which case the block will still be Marked!
    sweep(&freeList);
}

#if ENABLE(MARKEDBLOCK_TEST_DUMP_INFO)

inline void MarkedBlock::setupTestForDumpInfoAndCrash()
{
    static std::atomic<uint64_t> count = 0;
    char* blockMem = reinterpret_cast<char*>(this);

    // Option set to 0 disables testing.
    if (++count == Options::markedBlockDumpInfoCount()) {
        switch (Options::markedBlockDumpInfoCount() & 0xf) {
        case 1: // Test null VM pointer.
            dataLogLn("Zeroing MarkedBlock::Header::m_vm");
            *const_cast<VM**>(&header().m_vm) = nullptr;
            break;
        case 2: // Test non-null invalid VM pointer.
            dataLogLn("Corrupting MarkedBlock::Header::m_vm");
            *const_cast<VM**>(&header().m_vm) = std::bit_cast<VM*>(0xdeadbeefdeadbeef);
            break;
        case 3: // Test contiguous and total zero byte counts: start and end zeroed.
            dataLogLn("Zeroing start and end of MarkedBlock");
            memset(blockMem, 0, blockSize / 4);
            memset(blockMem + 3 * blockSize / 4, 0, blockSize / 4);
            break;
        case 4: // Test contiguous and total zero byte counts: entire block zeroed.
            dataLogLn("Zeroing MarkedBlock");
            memset(blockMem, 0, blockSize);
            break;
        case 5: // Test already freed block (test this case with --useConcurrentGC=0)
            dataLogLn("Simulating freed MarkedBlock");
            space()->blocks().remove(this);
            if (auto* directory = handle().directory())
                directory->removeBlock(&handle(), BlockDirectory::RemoveBlockMode::Delete);
            break;
        }
        *reinterpret_cast<uintptr_t*>(&header()) = 0;
    }
}

#else

inline void MarkedBlock::setupTestForDumpInfoAndCrash() { }

#endif // ENABLE(MARKEDBLOCK_TEST_DUMP_INFO)

// Called the first time a collection marks a cell in this block while its marks are stale.
// Resets the marks for this collection without losing the survivors they may still record.
void MarkedBlock::resetStaleMarks(HeapVersion markingVersion, HeapCell* cell)
{
    constexpr bool verbose = MarkedBlockInternal::verbose;
    ASSERT(vm().heap.objectSpace().isMarking());
    setupTestForDumpInfoAndCrash();

    Locker locker { header().m_lock };

    // Another marker may have reset them since aboutToMark() checked.
    if (!areMarksStale(markingVersion))
        return;

    MarkedBlock::Handle* handle = header().handlePointerForNullCheck();
    if (!handle) [[unlikely]]
        analyzeInvalidHandleAndCrash(locker, cell);

    BlockDirectory* directory = handle->directory();
    // Read without acquiring exclusive access to the block. That's fine because the only write to the allocated
    // bit while marking is in didConsumeFreeList(), which holds header().m_lock too.
    bool isAllocated = directory->isAllocated(handle);

    HeapVersion newlyAllocatedVersion = space()->newlyAllocatedVersion();
    if (isAllocated || !staleMarksStillRecordSurvivors(markingVersion)) {
        dataLogLnIf(verbose, RawPointer(handle), "/", RawPointer(this), ": MarkedBlock::resetStaleMarks! Clearing marks without doing anything else. (Marking: ", markingVersion, ", NA: ", newlyAllocatedVersion, ")");
        // When the block is full, its directory's allocated bit says every cell is live
        // until this collection's End, so the marks are not needed. Otherwise, the
        // block's marking version indicated that nothing in it was marked as of the last
        // collection's End, so it has no survivors and the old mark bits are leftovers.
        // Either way, the marks can just be cleared. m_newlyAllocated is left alone: if
        // it is current, it records the cells allocated since the last collection.
        header().m_marks.clearAll();
    } else {
        // The stale marks record the survivors, which must stay live: make sure
        // m_newlyAllocated holds them before the marks are cleared.
        ASSERT(heap()->collectionScope() == CollectionScope::Full);
        if (header().m_newlyAllocatedVersion == newlyAllocatedVersion) {
            // stopAllocating() rebuilt m_newlyAllocated during this collection by setting
            // every cell not on the free list. Survivors are never on a free list, so
            // m_newlyAllocated already holds them.
            if constexpr (verbose) {
                WTF::dataFile().atomically([&] (PrintStream& out) {
                    locker.assertIsHolding(header().m_lock);
                    out.println(RawPointer(handle), "/", RawPointer(this), ": MarkedBlock::resetStaleMarks! newlyAllocated version (", header().m_newlyAllocatedVersion, ") up to date.");
                    dumpBits(out);
                    out.println();
                });
            }
            ASSERT(header().m_newlyAllocated.subsumes(header().m_marks));
            header().m_marks.clearAll();
        } else {
            // m_newlyAllocated is stale, so stopAllocating() has not run on the block
            // since the last collection's End. Either nothing has been allocated in it
            // since, and the survivors are its only live cells, or the mutator is
            // allocating from it right now, and the next stopAllocating() rebuilds
            // m_newlyAllocated to include both the survivors and the cells allocated from
            // the free list. Either way, move the survivors into m_newlyAllocated, which
            // isLive() consults for the rest of this collection.
            if constexpr (verbose) {
                WTF::dataFile().atomically([&] (PrintStream& out) {
                    locker.assertIsHolding(header().m_lock);
                    out.println(RawPointer(handle), "/", RawPointer(this), ": MarkedBlock::resetStaleMarks! newlyAllocated version (", newlyAllocatedVersion, ", ", header().m_newlyAllocatedVersion, ") stale, setting.");
                    dumpBits(out);
                    out.println();
                });
            }
            header().m_newlyAllocated.setAndClear(header().m_marks);
        }
        header().m_newlyAllocatedVersion = newlyAllocatedVersion;
    }

    ASSERT(header().m_marks.isEmpty());
    clearHasAnyMarked();
    // Store the new version last, so that a racing reader never pairs it with the old bits.
    WTF::storeStoreFence();
    header().m_markingVersion = markingVersion;

    // This means we're the first ones to mark any object in this block.
    directory->setIsMarkingNotEmpty(handle, true);
}

// Called when the heap's newly-allocated version is about to wrap, at a collection's End,
// when these bits are retired anyway. Clears them and sets the version to nullHeapVersion, so
// they can never look current by accident.
void MarkedBlock::resetNewlyAllocatedForVersionWrap()
{
    header().assertConcurrentWriteAccess();
    header().m_newlyAllocated.clearAll();
    header().m_newlyAllocatedVersion = nullHeapVersion;
}

// Called when the heap's marking version is about to wrap, at a collection's Begin. Keeps the marks of the
// survivors, those from the version about to be replaced, clears any older stale marks,
// and sets the version to nullHeapVersion, one behind initialVersion, the version this collection moves to.
void MarkedBlock::resetMarksForVersionWrap()
{
    header().assertConcurrentWriteAccess();
    if (areMarksStale())
        header().m_marks.clearAll();
    header().m_markingVersion = nullHeapVersion;
}

// staleMarksStillRecordSurvivors() relies on this to find the survivors of the blocks resetMarksForVersionWrap()
// leaves at nullHeapVersion.
static_assert(MarkedSpace::nextVersion(nullHeapVersion) == MarkedSpace::initialVersion);

#if ASSERT_ENABLED
void MarkedBlock::assertMarksNotStale() const
{
    header().assertConcurrentReadAccess();
    ASSERT(header().m_markingVersion == vm().heap.objectSpace().markingVersion());
}

void MarkedBlock::Header::assertConcurrentWriteAccess() const WTF_IGNORES_THREAD_SAFETY_ANALYSIS
{
    if (m_vm->heap.objectSpace().markingVersion() == m_markingVersion)
        return;
    ASSERT(!m_lock.isLocked());
}
#endif // ASSERT_ENABLED

bool MarkedBlock::areMarksStale()
{
    return areMarksStale(vm().heap.objectSpace().markingVersion());
}

bool MarkedBlock::Handle::areMarksStale()
{
    return m_block->areMarksStale();
}

bool MarkedBlock::isMarked(const void* p) const
{
    return isMarked(vm().heap.objectSpace().markingVersion(), p);
}

void MarkedBlock::Handle::didConsumeFreeList()
{
    Locker locker { blockHeader().m_lock };
    dataLogLnIf(MarkedBlockInternal::verbose, RawPointer(this), "/", RawPointer(&blockHeader()), ": MarkedBlock::Handle::didConsumeFreeList!");
    ASSERT(isFreeListed());
    m_isFreeListed = false;
    m_directory->assertHasExclusiveAccess(this);
    ASSERT(!m_directory->isAllocated(this));
    m_directory->setIsAllocated(this, true);
    m_directory->didFinishUsingUnstealableBlock(this);
}

size_t MarkedBlock::markCount()
{
    header().assertConcurrentReadAccess();
    return areMarksStale() ? 0 : header().m_marks.count();
}

void MarkedBlock::clearHasAnyMarked()
{
    header().m_biasedMarkCount = header().m_markCountBias;
}

void MarkedBlock::noteMarkedSlow()
{
    BlockDirectory* directory = handle().directory();
    directory->setIsMarkingRetired(&handle(), true);
}

void MarkedBlock::Handle::didAddToDirectory(BlockDirectory* directory, unsigned index, BlockDirectoryDetail::Chunk* chunk)
{
    ASSERT(m_index == std::numeric_limits<unsigned>::max());
    ASSERT(!m_directory);
    ASSERT(!m_directoryChunk);
    
    RELEASE_ASSERT(directory->subspace()->alignedMemoryAllocator() == m_alignedMemoryAllocator);
    
    m_index = index;
    m_directory = directory;
    m_directoryChunk = chunk;
    blockHeader().m_subspace = directory->subspace();
    
    m_atomsPerCell = atomsPerCellForCellSize(directory->cellSize());
    m_startAtom = startAtomForAtomsPerCell(m_atomsPerCell);
    m_attributes = directory->attributes();
    blockHeader().m_needsDestruction.storeRelaxed(alwaysNeedsDestruction(m_attributes.destruction));

    if (!isJSCellKind(m_attributes.cellKind))
        RELEASE_ASSERT(m_attributes.destruction == DoesNotNeedDestruction);
    
    double markCountBias = -(Options::minMarkedBlockUtilization() * cellsPerBlock());
    
    // The mark count bias should be comfortably within this range.
    RELEASE_ASSERT(markCountBias > static_cast<double>(std::numeric_limits<int16_t>::min()));
    RELEASE_ASSERT(markCountBias < 0);
    
    // This means we haven't marked anything yet.
    blockHeader().m_biasedMarkCount = blockHeader().m_markCountBias = static_cast<int16_t>(markCountBias);
}

void MarkedBlock::Handle::didRemoveFromDirectory()
{
    ASSERT(m_index != std::numeric_limits<unsigned>::max());
    ASSERT(m_directory);
    
    ASSERT_IMPLIES(m_attributes.destruction == MayNeedDestructionCanBeConcurrent, !blockHeader().m_needsDestruction.loadRelaxed());
    m_index = std::numeric_limits<unsigned>::max();
    m_directory = nullptr;
    m_directoryChunk = nullptr;
}

void MarkedBlock::Handle::noteNeedsDestructionSlow()
{
    m_directory->assertMayNotifyNeedsDestruction();
    m_directory->setIsDestructible(this, true);
    blockHeader().m_needsDestruction.storeRelaxed(true);
}

#if ASSERT_ENABLED
void MarkedBlock::assertValidCell(VM& vm, HeapCell* cell) const
{
    RELEASE_ASSERT(&vm == &this->vm());
    RELEASE_ASSERT(const_cast<MarkedBlock*>(this)->handle().cellAlign(cell) == cell);
}
#endif // ASSERT_ENABLED

void MarkedBlock::dumpBits(PrintStream& out) const WTF_IGNORES_THREAD_SAFETY_ANALYSIS
{
    handle().dumpState(out);
    out.println("\n\tHeap MarkingVersion: ", heap()->objectSpace().markingVersion(), " NewlyAllocatedVersion: ", heap()->objectSpace().newlyAllocatedVersion());
    out.print("\tmarks (", header().m_markingVersion, "):\t\t\t[");
    header().m_marks.dumpHex(out);
    out.print("]\n\tnewlyAllocated (", header().m_newlyAllocatedVersion, "):\t\t[");
    header().m_newlyAllocated.dumpHex(out);
    out.println("]\n\tfree listed: ", handle().m_isFreeListed);
}

void MarkedBlock::Handle::dumpState(PrintStream& out) const WTF_IGNORES_THREAD_SAFETY_ANALYSIS
{
    CommaPrinter comma;
    auto slot = directory()->slotFor(this);
    directory()->forEachBitVectorWithName(
        [&](auto vectorRef, const char* name) {
            out.print(comma, name, ":"_s, vectorRef[slot] ? "YES"_s : "no"_s);
        });
}

Subspace* MarkedBlock::Handle::subspace() const
{
    return directory()->subspace();
}

void MarkedBlock::Handle::sweep(FreeList* freeList)
{
    SweepMode sweepMode = this->sweepMode(freeList);
    bool needsDestruction = false;
    bool isUnswept = false;
    if (sweepMode == SweepOnly || m_attributes.destruction != DoesNotNeedDestruction) {
        m_directory->assertHasExclusiveAccess(this);
        needsDestruction = m_attributes.destruction != DoesNotNeedDestruction && m_directory->isDestructible(this);
        isUnswept = m_directory->isUnswept(this);
    }

    // Nothing has been allocated into a block that is still swept, so no weak handle into it can have
    // been created and died since; re-sweeping its weak set would find nothing, except a concurrent
    // sweep can only finalize dead handles and leaves releaseBlocks() to the mutator.
    if (sweepMode == SweepOnly && !needsDestruction && !isUnswept && !m_weakSet.isOnList())
        return;

    heap()->assertIsExclusiveAccessHolderOrConductorWithWorldStopped();
    SweepingScope sweepingScope(*heap());

    if (isAllocated()) [[unlikely]] {
        WTF::dataFile().atomically([&] (PrintStream& out) {
            out.println("FATAL: ", RawPointer(this), "->sweep: block is allocated.");
            dumpState(out);
            out.println();
        });
        RELEASE_ASSERT_NOT_REACHED();
    }

    if (m_isFreeListed) [[unlikely]] {
        dataLogLn("FATAL: ", RawPointer(this), "->sweep: block is free-listed.");
        RELEASE_ASSERT_NOT_REACHED();
    }

    m_weakSet.sweep();

    if (sweepMode == SweepOnly && !needsDestruction) {
        m_directory->assertHasExclusiveAccess(this);
        m_directory->setIsUnswept(this, false);
        return;
    }

    if (space()->isMarking())
        blockHeader().m_lock.lockWithoutAnalysis();
    
    if (subspace()->hasCellSets()) [[unlikely]]
        subspace()->didBeginSweepingToFreeList(this);
    
#if ASSERT_ENABLED
    auto validateSweep = makeScopeExit([&] {
        if (subspace()->isIsoSubspace() && freeList) {
            static_cast<IsoSubspace*>(subspace())->m_cellSets.forEach([&] (IsoCellSet* set) {
                freeList->forEach([&] (HeapCell* cell) {
                    ASSERT(!set->contains(cell));
                }, cellSize());
            });
        }

        if (freeList) {
            Locker locker { m_weakSet.weakBlockLock() };
            m_weakSet.forEachBlock([&](WeakBlock& block) {
                block.validate(locker, freeList);
            });
        }
    });
#endif

    if (needsDestruction) {
        subspace()->finishSweep(*this, freeList);
        return;
    }
    
    // Handle the no-destructor specializations here, since we have the most of those. This
    // ensures that they don't get re-specialized for every destructor space.
    
    EmptyMode emptyMode = this->emptyMode();
    ScribbleMode scribbleMode = this->scribbleMode();
    NewlyAllocatedMode newlyAllocatedMode = this->newlyAllocatedMode();
    MarksMode marksMode = this->marksMode();

    if (sweepMode == SweepToFreeList && scribbleMode == DontScribble && newlyAllocatedMode == DoesNotHaveNewlyAllocated) {
        dispatchSpecializedSweep<SweepToFreeList, BlockHasNoDestructors, 0>(freeList, emptyMode, marksMode, [] (VM&, JSCell*) { });
        return;
    }

    // The template arguments don't matter because the first one is false.
    specializedSweep<false, SpecializedSweepData { }>(freeList, emptyMode, sweepMode, BlockHasNoDestructors, scribbleMode, newlyAllocatedMode, marksMode, [] (VM&, JSCell*) { });
}

void MarkedBlock::Handle::sweepConcurrently(EmptyMode emptyMode, bool needsDestruction)
{
    if (m_isFreeListed) [[unlikely]] {
        dataLogLn("FATAL: ", RawPointer(this), "->sweepConcurrently: block is free-listed.");
        RELEASE_ASSERT_NOT_REACHED();
    }

    // Must run before cell destructors because a weak handle's finalizer may still read its referent.
    if (m_weakSet.hasBlocksLockFree())
        m_weakSet.finalizeDeadHandles();

    if (!needsDestruction) {
        m_directory->assertHasExclusiveAccess(this);
        m_directory->setIsUnswept(this, false);
        m_directory->didFinishUsingBlock(this);
        return;
    }

    ASSERT(!space()->isMarking());

    ASSERT(!subspace()->hasCellSets());
    subspace()->finishSweepConcurrently(*this, emptyMode);
}

NO_RETURN_DUE_TO_CRASH NEVER_INLINE static void crashDueToGarbageCollectorClientDanglingReference_CheckRootsAndBarriers(HeapCell* heapCell, uint64_t cellFirst8Bytes, uint64_t zeroCounts, uint64_t bitfield, uint64_t subspaceHash, VM* blockVM, VM* actualVM)
{
#if PLATFORM(COCOA)
    StringPrintStream out;
    out.printf("JavaScriptCore garbage collector detected a dangling reference to cell %p. "
        "The referenced object was collected because it was not properly kept alive. "
        "JSC API clients: do not call JSValueUnprotect on values still in use, "
        "do not store JSValueRef in heap-allocated memory without calling JSValueProtect, "
        "do not use values after their JSContext has been destroyed, "
        "and do not use values across different JSContextGroups (JSVirtualMachines). "
        "WebKit developers: check for missing write barriers, incomplete visitChildren implementations, "
        "or unrooted GC objects.",
        heapCell);
    auto message = out.toUTF8CString();
    dataLogLn(message);
    WTF::setCrashLogMessage(WTF::move(message));
#endif
    CRASH_WITH_INFO(heapCell, cellFirst8Bytes, zeroCounts, bitfield, subspaceHash, blockVM, actualVM);
}

NO_RETURN_DUE_TO_CRASH NEVER_INLINE void MarkedBlock::dumpInfoAndCrashForInvalidHandleV2(HeapCell* heapCell, uint64_t cellFirst8Bytes, uint64_t zeroCounts, uint64_t bitfield, uint64_t subspaceHash, VM* blockVM, VM* actualVM)
{
    CRASH_WITH_INFO(heapCell, cellFirst8Bytes, zeroCounts, bitfield, subspaceHash, blockVM, actualVM);
}

NO_RETURN_DUE_TO_CRASH NEVER_INLINE void MarkedBlock::analyzeInvalidHandleAndCrash(AbstractLocker&, HeapCell* heapCell)
{
    VM* blockVM = header().m_vm;
    VM* actualVM = nullptr;
    bool isBlockVMValid = false;
    bool isBlockInSet = false;
    bool isBlockInDirectory = false;
    bool foundInBlockVM = false;
    size_t contiguousZeroBytesHeadOfBlock = 0;
    size_t totalZeroBytesInBlock = 0;
    uint64_t cellFirst8Bytes = 0;
    unsigned subspaceHash = 0;
    MarkedBlock::Handle* handle = nullptr;

    if (heapCell) {
        uint64_t* p = std::bit_cast<uint64_t*>(heapCell);
        cellFirst8Bytes = *p;
    }

    auto updateCrashLogMsg = [&](int line) {
#if PLATFORM(COCOA)
        StringPrintStream out;
        out.printf("Suspected memory corruption: invalid handle [line=%d]: markedBlock=%p; heapCell=%p; cellFirst8Bytes=%#llx; subspaceHash=%#x; contiguousZeros=%lu; totalZeros=%lu; blockVM=%p; actualVM=%p; isBlockVMValid=%d; isBlockInSet=%d; isBlockInDir=%d; foundInBlockVM=%d;",
            line, this, heapCell, cellFirst8Bytes, subspaceHash, contiguousZeroBytesHeadOfBlock, totalZeroBytesInBlock, blockVM, actualVM, isBlockVMValid, isBlockInSet, isBlockInDirectory, foundInBlockVM);
        auto message = out.toUTF8CString();
        dataLogLn(message);
        WTF::setCrashLogMessage(WTF::move(message));
#else
        UNUSED_PARAM(line);
#endif
    };
    updateCrashLogMsg(__LINE__);

    char* blockStart = std::bit_cast<char*>(this);
    bool sawNonZero = false;
    for (auto mem = blockStart; mem < blockStart + MarkedBlock::blockSize; mem++) {
        // Exclude the MarkedBlock::Header::m_lock from the zero scan since taking the lock writes a non-zero value.
        auto isMLockBytes = [blockStart](char* p) ALWAYS_INLINE_LAMBDA {
            constexpr size_t lockOffset = offsetOfHeader + OBJECT_OFFSETOF(MarkedBlock::Header, m_lock);
            size_t offset = p - blockStart;
            return lockOffset <= offset && offset < lockOffset + sizeof(MarkedBlock::Header::m_lock);
        };
        bool byteIsZero = !*mem;
        if (byteIsZero || isMLockBytes(mem)) {
            totalZeroBytesInBlock++;
            if (!sawNonZero)
                contiguousZeroBytesHeadOfBlock++;
        } else
            sawNonZero = true;
    }
    updateCrashLogMsg(__LINE__);

    isBlockVMValid = VMManager::findMatchingVM([&] (VM& vm) {
        return blockVM == &vm;
    });
    updateCrashLogMsg(__LINE__);

    if (isBlockVMValid) {
        MarkedSpace& objectSpace = blockVM->heap.objectSpace();
        isBlockInSet = objectSpace.blocks().set().contains(this);
        handle = objectSpace.findMarkedBlockHandleDebug(this);
        isBlockInDirectory = !!handle;
        foundInBlockVM = isBlockInSet || isBlockInDirectory;
        updateCrashLogMsg(__LINE__);
    }

    if (!foundInBlockVM) {
        // Search all VMs to see if this block belongs to any VM.
        VMManager::forEachVM([&](VM& vm) {
            if (!vm.isInService())
                return IterationStatus::Continue;

            MarkedSpace& objectSpace = vm.heap.objectSpace();
            isBlockInSet = objectSpace.blocks().set().contains(this);
            handle = objectSpace.findMarkedBlockHandleDebug(this);
            isBlockInDirectory = !!handle;
            // Either of them is true indicates that the block belongs to the VM.
            if (isBlockInSet || isBlockInDirectory) {
                actualVM = &vm;
                updateCrashLogMsg(__LINE__);
                return IterationStatus::Done;
            }
            return IterationStatus::Continue;
        });
    }
    updateCrashLogMsg(__LINE__);

    if (handle && handle->directory() && handle->directory()->subspace())
        subspaceHash = handle->directory()->subspace()->nameHash();
    updateCrashLogMsg(__LINE__);

    uint64_t bitfield = 0xab00ab01ab020000;
    if (!isBlockVMValid)
        bitfield |= 1 << 7;
    if (!isBlockInSet)
        bitfield |= 1 << 6;
    if (!isBlockInDirectory)
        bitfield |= 1 << 5;
    if (!foundInBlockVM)
        bitfield |= 1 << 4;

    static_assert(MarkedBlock::blockSize < (1ull << 32));
    uint64_t zeroCounts = contiguousZeroBytesHeadOfBlock | (static_cast<uint64_t>(totalZeroBytesInBlock) << 32);

    // If the block isn't attached to any VM's directory or block set, then the block was either already freed or the heapCell isn't
    // really a heapCell. Assume either of these cases are due to a GC client bug not keeping this cell or the cell pointing at this cell alive.
    if (!foundInBlockVM && !isBlockInSet && !isBlockInDirectory)
        crashDueToGarbageCollectorClientDanglingReference_CheckRootsAndBarriers(heapCell, cellFirst8Bytes, zeroCounts, bitfield, subspaceHash, blockVM, actualVM);

    // Otherwise, the block is attached to some VM yet in some inconsistent state that is probably due to general memory corruption.
    dumpInfoAndCrashForInvalidHandleV2(heapCell, cellFirst8Bytes, zeroCounts, bitfield, subspaceHash, blockVM, actualVM);
}

} // namespace JSC

WTF_ALLOW_UNSAFE_BUFFER_USAGE_END
