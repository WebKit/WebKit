/*
 * Copyright (C) 2016-2022, 2026 Apple Inc. All rights reserved.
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

#include <JavaScriptCore/BlockDirectory.h>
#include <JavaScriptCore/MarkedBlock.h>
#include <JavaScriptCore/MarkedSpace.h>
#include <JavaScriptCore/Scribble.h>
#include <JavaScriptCore/SuperSampler.h>
#include <JavaScriptCore/VM.h>

WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN

namespace JSC {

inline unsigned MarkedBlock::Handle::cellsPerBlock() const
{
    return MarkedSpace::blockPayload / cellSize();
}

inline bool MarkedBlock::isNewlyAllocatedStale() const
{
    header().assertConcurrentReadAccess();
    return header().m_newlyAllocatedVersion != space()->newlyAllocatedVersion();
}

inline bool MarkedBlock::hasAnyNewlyAllocated()
{
    return !isNewlyAllocatedStale();
}

inline JSC::Heap* MarkedBlock::heap() const
{
    return &vm().heap;
}

inline MarkedSpace* MarkedBlock::space() const
{
    return &heap()->objectSpace();
}

inline MarkedSpace* MarkedBlock::Handle::space() const
{
    return &heap()->objectSpace();
}

inline bool MarkedBlock::staleMarksStillRecordSurvivors(HeapVersion markingVersion)
{
    header().assertConcurrentReadAccess();
    return staleMarksStillRecordSurvivors(header().m_markingVersion, markingVersion);
}

inline bool MarkedBlock::staleMarksStillRecordSurvivors(HeapVersion myMarkingVersion, HeapVersion markingVersion)
{
    // Whether this block's stale marks still record the survivors. Only during a Full
    // collection, whose Begin made them stale:
    // - Exactly one version behind: yes. These are the marks made since the previous Full
    //   collection began, which are the survivors. That includes a block this collection's
    //   version wrap reset to nullHeapVersion, one behind initialVersion; a new block counts
    //   too in that collection, which is harmless, since its marks are clear.
    // - Anything older: no. The block has no survivors.
    // An Eden collection does not advance the marking version, so marks stale then
    // predate the last Full collection. Between collections, marks one version behind
    // mean the last Full collection did not mark that block. Neither records survivors.
    ASSERT(space()->isMarking());
    // This method makes no sense if the marking version is not stale.
    ASSERT(myMarkingVersion != markingVersion);
    if (heap()->collectionScope() == CollectionScope::Eden)
        return false;
    return MarkedSpace::nextVersion(myMarkingVersion) == markingVersion;
}

inline bool MarkedBlock::Handle::isAllocated()
{
    m_directory->assertMayAccessBitsUnlocked();
    return m_directory->isAllocated(this);
}

// Whether the cell survived the last collection or was allocated after it. Cells the last
// collection found unreachable are dead: not live, even though their memory is not freed
// until the block is swept. Must not be called while the block is free-listed.
ALWAYS_INLINE bool MarkedBlock::Handle::isLive(HeapVersion markingVersion, HeapVersion newlyAllocatedVersion, bool isMarking, const HeapCell* cell)
{
    ASSERT(!isFreeListed());
    // Besides the bits, isLive() relies on no allocator having the block free-listed, which holds only while the caller
    // is the one thread with access or the world is stopped.
    m_directory->assertMayAccessBitsUnlocked();
    ASSERT(m_directory->isAvailable(this));
    if (m_directory->isAllocated(this))
        return true;

    // We need to do this while holding the lock because marks might be stale. In that case, newly
    // allocated will not yet be valid. Consider this interleaving.
    //
    // One thread is doing this:
    //
    // 1) IsLiveChecksNewlyAllocated: We check if newly allocated is valid. If it is valid, and the bit is
    //    set, we return true. Let's assume that this executes atomically. It doesn't have to in general,
    //    but we can assume that for the purpose of seeing this bug.
    //
    // 2) IsLiveChecksMarks: Having failed that, we check the mark bits. This step implies the rest of
    //    this function. It happens under a lock so it's atomic.
    //
    // Another thread is doing:
    //
    // 1) ResetStaleMarks: This is the entire resetStaleMarks function, and let's say it's atomic. It
    //    sorta is since it holds a lock, but that doesn't actually make it atomic with respect to
    //    IsLiveChecksNewlyAllocated, since that does not hold a lock in our scenario.
    //
    // The harmful interleaving happens if we start out with a block that has stale mark bits that
    // nonetheless still record survivors (staleMarksStillRecordSurvivors()). The interleaving is
    // just:
    //
    // IsLiveChecksNewlyAllocated AboutToMarkSlow IsLiveChecksMarks
    //
    // We started with valid marks but invalid newly allocated. So, the first part doesn't think that
    // anything is live, but dutifully drops down to the marks step. But in the meantime, we clear the
    // mark bits and transfer their contents into newlyAllocated. So IsLiveChecksMarks also sees nothing
    // live. Ooops!
    //
    // Fortunately, since this is just a read critical section, we can use a CountingLock.
    //
    // Probably many users of CountingLock could use its lambda-based and locker-based APIs. But here, we
    // need to ensure that everything is ALWAYS_INLINE. It's hard to do that when using lambdas. It's
    // more reliable to write it inline instead. Empirically, it seems like how inline this is has some
    // impact on perf - around 2% on splay if you get it wrong.
    //
    // FIXME: We could try the lambda-based API with ALWAYS_INLINE_LAMBDA.

// FIXME: Make this work with thread safety analysis. The problem is that it can't see through Dependency.
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wthread-safety-analysis"
#pragma clang diagnostic ignored "-Wthread-safety-precise"
#endif


    MarkedBlock& block = this->block();
    MarkedBlock::Header& header = block.header();
    size_t atomNumber = block.atomNumber(cell);
    auto count = header.m_lock.tryOptimisticFencelessRead();
    if (count.value) {
        Dependency fenceBefore = Dependency::fence(count.input);
        MarkedBlock& fencedBlock = *fenceBefore.consume(&block);
        MarkedBlock::Header& fencedHeader = fencedBlock.header();
        MarkedBlock::Handle* fencedThis = fenceBefore.consume(this);

        ASSERT_UNUSED(fencedThis, !fencedThis->isFreeListed());

        HeapVersion myNewlyAllocatedVersion = fencedHeader.m_newlyAllocatedVersion;
        if (myNewlyAllocatedVersion == newlyAllocatedVersion) {
            bool result = fencedHeader.m_newlyAllocated.get(atomNumber);
            if (header.m_lock.fencelessValidate(count.value, Dependency::fence(result)))
                return result;
        } else {
            HeapVersion myMarkingVersion = fencedHeader.m_markingVersion;
            if (myMarkingVersion != markingVersion
                && (!isMarking || !fencedBlock.staleMarksStillRecordSurvivors(myMarkingVersion, markingVersion))) {
                if (header.m_lock.fencelessValidate(count.value, Dependency::fence(myMarkingVersion)))
                    return false;
            } else {
                bool result = fencedHeader.m_marks.get(block.atomNumber(cell));
                if (header.m_lock.fencelessValidate(count.value, Dependency::fence(result)))
                    return result;
            }
        }
    }
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

    Locker locker { header.m_lock };

    ASSERT(!isFreeListed());

    HeapVersion myNewlyAllocatedVersion = header.m_newlyAllocatedVersion;
    if (myNewlyAllocatedVersion == newlyAllocatedVersion)
        return header.m_newlyAllocated.get(atomNumber);

    if (block.areMarksStale(markingVersion)) {
        // Both of these cases mean nothing survived the last collection, and since
        // m_newlyAllocated is not current, nothing has been allocated in the block since
        // either: the cell is not live.
        if (!isMarking)
            return false;
        if (!block.staleMarksStillRecordSurvivors(markingVersion))
            return false;
    }

    return header.m_marks.get(atomNumber);
}

inline bool MarkedBlock::Handle::isLive(const HeapCell* cell)
{
    return isLive(space()->markingVersion(), space()->newlyAllocatedVersion(), space()->isMarking(), cell);
}

inline bool MarkedBlock::Handle::isPendingDestruction(const HeapCell* cell)
{
    // If the block is freelisted then either:
    // (1) The cell is not on the FreeList, in which case it is newly allocated or
    // (2) The cell is on the FreeList, in which case it has already been swept.
    // In either case, the destructor is not pending.

    ASSERT(!canDestroyConcurrently(m_attributes.destruction));
    if (isFreeListed())
        return false;

    return !isLive(cell);
}

inline bool MarkedBlock::Handle::isLiveCell(HeapVersion markingVersion, HeapVersion newlyAllocatedVersion, bool isMarking, const void* p)
{
    if (!m_block->isAtom(p))
        return false;
    return isLive(markingVersion, newlyAllocatedVersion, isMarking, static_cast<const HeapCell*>(p));
}

inline bool MarkedBlock::Handle::isLiveCell(const void* p)
{
    return isLiveCell(space()->markingVersion(), space()->newlyAllocatedVersion(), space()->isMarking(), p);
}

inline bool MarkedBlock::Handle::areMarksStaleForSweep()
{
    return marksMode() == MarksStale;
}

// The following has to be true for specialization to kick in:
//
// sweepMode == SweepToFreeList
// scribbleMode == DontScribble
// newlyAllocatedMode == DoesNotHaveNewlyAllocated
//
// emptyMode = IsEmpty
//     destructionMode = DoesNotNeedDestruction
//         marksMode = MarksNotStale (1)
//         marksMode = MarksStale (2)
// emptyMode = NotEmpty
//     destructionMode = DoesNotNeedDestruction
//         marksMode = MarksNotStale (3)
//         marksMode = MarksStale (4)
//     destructionMode = NeedsDestruction || NeedsDestructionCanBeConcurrent
//         marksMode = MarksNotStale (5)
//         marksMode = MarksStale (6)
//
// Only the DoesNotNeedDestruction one should be specialized by MarkedBlock.

template<bool specialize, MarkedBlock::Handle::SpecializedSweepData specializedSweepData>
void MarkedBlock::Handle::specializedSweep(FreeList* freeList, MarkedBlock::Handle::EmptyMode emptyMode, MarkedBlock::Handle::SweepMode sweepMode, MarkedBlock::Handle::SweepDestructionMode destructionMode, MarkedBlock::Handle::ScribbleMode scribbleMode, MarkedBlock::Handle::NewlyAllocatedMode newlyAllocatedMode, MarkedBlock::Handle::MarksMode marksMode, NOESCAPE const auto& destroyFunc)
{
    constexpr bool verbose = false;
    size_t atomsPerCell = m_atomsPerCell;
    size_t startAtom = m_startAtom;

    if constexpr (specialize) {
        emptyMode = specializedSweepData.emptyMode;
        sweepMode = specializedSweepData.sweepMode;
        destructionMode = specializedSweepData.destructionMode;
        scribbleMode = specializedSweepData.scribbleMode;
        newlyAllocatedMode = specializedSweepData.newlyAllocatedMode;
        marksMode = specializedSweepData.marksMode;
        if constexpr (specializedSweepData.atomsPerCell) {
            constexpr unsigned specializedStartAtom = startAtomForAtomsPerCell(specializedSweepData.atomsPerCell);
            RELEASE_ASSERT(atomsPerCell == specializedSweepData.atomsPerCell);
            RELEASE_ASSERT(startAtom == specializedStartAtom);
            atomsPerCell = specializedSweepData.atomsPerCell;
            startAtom = specializedStartAtom;
        }
    }

    RELEASE_ASSERT(!(destructionMode == BlockHasNoDestructors && sweepMode != SweepToFreeList));

    SuperSamplerScope superSamplerScope(false);

    MarkedBlock& block = this->block();
    MarkedBlock::Header& header = block.header();

    dataLogLnIf(verbose, RawPointer(this), "/", RawPointer(&block), ": MarkedBlock::Handle::specializedSweep!");

    unsigned cellSize = atomsPerCell * atomSize;
    char* payloadEnd = std::bit_cast<char*>(block.atoms() + numberOfAtoms);
    char* payloadBegin = std::bit_cast<char*>(block.atoms() + startAtom);
    RELEASE_ASSERT(static_cast<size_t>(payloadEnd - payloadBegin) <= payloadSize, payloadBegin, payloadEnd, &block, cellSize, startAtom);

    VM& vm = this->vm();
    bool isMarking = space()->isMarking();
    header.m_lock.assertIsHeldWhen(isMarking);
    uint64_t secret = sweepMode == SweepToFreeList ? vm.heapRandom().getUint64() : 0;

    auto destroy = [&] (void* cell) ALWAYS_INLINE_LAMBDA {
        JSCell* jsCell = static_cast<JSCell*>(cell);
        if (!jsCell->isZapped()) {
            destroyFunc(vm, jsCell);
            jsCell->zap(HeapCell::Destruction);
        }
    };

    auto setBits = [&] (bool isEmpty) ALWAYS_INLINE_LAMBDA -> bool {
        m_directory->assertHasExclusiveAccess(this);
        m_directory->setIsEmpty(this, sweepMode != SweepToFreeList && isEmpty);
        ASSERT_IMPLIES(destructionMode == BlockHasDestructors, m_directory->isDestructible(this));
        if (destructionMode == BlockHasDestructors) {
            ASSERT_IMPLIES(isEmpty || m_attributes.destruction != DestructionMode::MayNeedDestructionCanBeConcurrent, header.m_needsDestruction.loadRelaxed());
            bool mayStillNeedDestruction = m_attributes.destruction == DestructionMode::MayNeedDestructionCanBeConcurrent && !isEmpty;
            if (!mayStillNeedDestruction) {
                if (m_attributes.destruction == DestructionMode::MayNeedDestructionCanBeConcurrent)
                    header.m_needsDestruction.storeRelaxed(false);
                m_directory->setIsDestructible(this, false);
            }
        }
        bool wasUnswept = m_directory->testAndClearIsUnswept(this);
        if (sweepMode == SweepToFreeList) {
            m_isFreeListed = true;
            m_directory->setIsEden(this, true);
        } else if (sweepMode == SweepOnlyAndRelease) {
            ASSERT(wasUnswept);
            m_directory->didFinishUsingBlock(this);
        }
        return wasUnswept;
    };

    ASSERT(!isFreeListed());

    if (emptyMode == IsEmpty || (marksMode != MarksNotStale && newlyAllocatedMode != HasNewlyAllocated)) {
        // This is an incredibly powerful assertion that checks the sanity of our block bits.
        if (marksMode == MarksNotStale && !header.m_marks.isEmpty()) [[unlikely]] {
            WTF::dataFile().atomically(
                [&] (PrintStream& out) {
                    out.print("Block ", RawPointer(&block), ": marks not empty!\n");
                    out.print("Block lock is held: ", header.m_lock.isHeld(), "\n");
                    out.print("Marking version of block: ", block.markingVersion(), "\n");
                    out.print("Marking version of heap: ", space()->markingVersion(), "\n");
                    UNREACHABLE_FOR_PLATFORM();
                });
        }

        // We only want to discard the newlyAllocated bits if we're creating a FreeList,
        // otherwise we would lose information on what's currently alive.
        if (sweepMode == SweepToFreeList && newlyAllocatedMode == HasNewlyAllocated)
            header.m_newlyAllocatedVersion = nullHeapVersion;

        bool wasUnswept = true;
        if (sweepMode != SweepOnlyAndRelease)
            wasUnswept = setBits(true);
        if (isMarking)
            header.m_lock.unlockWithoutAnalysis();
        if (wasUnswept && destructionMode == BlockHasDestructors) {
            // Skip zapping so empty-block sweeps stay read-only on the payload cache lines. Safe because
            // setBits(true) clears destructible, endMarking()/lastChanceToFinalize() preserve !destructible
            // on stealable blocks, and reallocation overwrites cells or zaps the free list in stopAllocating().
            for (char* cell = payloadBegin; cell < payloadEnd; cell += cellSize) {
                JSCell* jsCell = std::bit_cast<JSCell*>(cell);
                if (!jsCell->isZapped())
                    destroyFunc(vm, jsCell);
            }
        }
        if (sweepMode == SweepToFreeList) {
            if (scribbleMode == Scribble) [[unlikely]]
                scribble(payloadBegin, payloadEnd - payloadBegin);
            FreeCell* interval = reinterpret_cast_ptr<FreeCell*>(payloadBegin);
            interval->makeLast(payloadEnd - payloadBegin, secret);
            freeList->initialize(interval, secret, payloadEnd - payloadBegin);
        }
        dataLogLnIf(verbose, "Quickly swept block ", RawPointer(this), " with cell size ", cellSize, " and attributes ", m_attributes, ": ", pointerDump(freeList), " isMarking: ", isMarking, " sweepMode: ", sweepMode);
        if (sweepMode == SweepOnlyAndRelease)
            setBits(true);
        return;
    }

    WTF::BitSet<atomsPerBlock> live;
    if (marksMode == MarksNotStale && newlyAllocatedMode == HasNewlyAllocated) {
        live = header.m_marks;
        live.merge(header.m_newlyAllocated);
    } else if (marksMode == MarksNotStale)
        live = header.m_marks;
    else
        live = header.m_newlyAllocated;

    // We only want to discard the newlyAllocated bits if we're creating a FreeList,
    // otherwise we would lose information on what's currently alive.
    if (sweepMode == SweepToFreeList && newlyAllocatedMode == HasNewlyAllocated)
        header.m_newlyAllocatedVersion = nullHeapVersion;

    bool wasUnswept = true;
    if (sweepMode != SweepOnlyAndRelease)
        wasUnswept = setBits(false);

    // We captured a snapshot of liveness information, so we no longer need to hold a lock!
    // Only thing we need at this point is just |live| BitSet.
    if (isMarking)
        header.m_lock.unlockWithoutAnalysis();

    auto sweepBlock = [&]<bool needsDestruction>() ALWAYS_INLINE_LAMBDA {
        size_t freedBytes = 0;
        FreeCell* head = nullptr;
        FreeCell* cursor = nullptr;
        size_t cursorIntervalBytes = 0;
        auto pushInterval = [&](FreeCell* cell, size_t intervalBytes) {
            if constexpr (needsDestruction) {
                for (char* target = std::bit_cast<char*>(cell); target < (std::bit_cast<char*>(cell) + intervalBytes); target += cellSize)
                    destroy(target);
            }

            if (sweepMode == SweepToFreeList) {
                if (scribbleMode == Scribble) [[unlikely]]
                    scribble(cell, intervalBytes);

                if (!head)
                    head = cell;

                if (cursor) [[likely]]
                    cursor->setNext(cell, cursorIntervalBytes, secret);

                cursor = cell;
                cursorIntervalBytes = intervalBytes;
                freedBytes += intervalBytes;
            }
        };

        unsigned potentiallyFreeCell = startAtom;
        auto handleLiveCell = [&](unsigned index) {
            ASSERT(!((index - startAtom) % atomsPerCell));
            if (potentiallyFreeCell != index) {
                FreeCell* cell = std::bit_cast<FreeCell*>(&block.atoms()[potentiallyFreeCell]);
                pushInterval(cell, (index - potentiallyFreeCell) * atomSize);
            }
            potentiallyFreeCell = index + atomsPerCell;
        };
        live.forEachSetBit([&](unsigned index) {
            handleLiveCell(index);
        });
        handleLiveCell(endAtom);

        if (sweepMode == SweepToFreeList) {
            if (cursor)
                cursor->makeLast(cursorIntervalBytes, secret);
            freeList->initialize(head, secret, freedBytes);
        }
    };

    if (destructionMode == BlockHasNoDestructors || !wasUnswept)
        sweepBlock.template operator()</* needsDestruction */ false>();
    else
        sweepBlock.template operator()</* needsDestruction */ true>();

    dataLogLnIf(verbose, "Slowly swept block ", RawPointer(&block), " with cell size ", cellSize, " and attributes ", m_attributes, ": ", pointerDump(freeList), " isMarking: ", isMarking, " sweepMode: ", sweepMode);

    if (sweepMode == SweepOnlyAndRelease)
        setBits(false);
}

template<unsigned atomsPerCell>
void MarkedBlock::Handle::finishSweepKnowingHeapCellType(FreeList* freeList, NOESCAPE const auto& destroyFunc)
{
    finishSweepKnowingHeapCellTypeImpl<atomsPerCell, false>(freeList, emptyMode(), destroyFunc);
}

template<unsigned atomsPerCell>
void MarkedBlock::Handle::finishSweepConcurrentlyKnowingHeapCellType(EmptyMode emptyMode, NOESCAPE const auto& destroyFunc)
{
    finishSweepKnowingHeapCellTypeImpl<atomsPerCell, true>(nullptr, emptyMode, destroyFunc);
}

template<MarkedBlock::Handle::SweepMode sweep, MarkedBlock::Handle::SweepDestructionMode destruction, unsigned atomsPerCell>
ALWAYS_INLINE void MarkedBlock::Handle::dispatchSpecializedSweep(FreeList* freeList, EmptyMode emptyMode, MarksMode marksMode, NOESCAPE const auto& destroyFunc)
{
    auto run = [&]<EmptyMode empty, MarksMode marks>() ALWAYS_INLINE_LAMBDA {
        constexpr SpecializedSweepData data { empty, sweep, destruction, DontScribble, DoesNotHaveNewlyAllocated, marks, atomsPerCell };
        specializedSweep<true, data>(sweep == SweepOnlyAndRelease ? nullptr : freeList, empty, sweep, destruction, DontScribble, DoesNotHaveNewlyAllocated, marks, destroyFunc);
    };
    if (emptyMode == IsEmpty)
        marksMode == MarksNotStale ? run.template operator()<IsEmpty, MarksNotStale>() : run.template operator()<IsEmpty, MarksStale>();
    else
        marksMode == MarksNotStale ? run.template operator()<NotEmpty, MarksNotStale>() : run.template operator()<NotEmpty, MarksStale>();
}

template<unsigned atomsPerCell, bool releaseExclusiveAccess>
void MarkedBlock::Handle::finishSweepKnowingHeapCellTypeImpl(FreeList* freeList, EmptyMode emptyMode, NOESCAPE const auto& destroyFunc)
{
    SweepDestructionMode destructionMode = this->sweepDestructionMode();
    ScribbleMode scribbleMode = this->scribbleMode();
    NewlyAllocatedMode newlyAllocatedMode = this->newlyAllocatedMode();
    MarksMode marksMode = this->marksMode();
    SweepMode sweepMode = releaseExclusiveAccess ? SweepOnlyAndRelease : this->sweepMode(freeList);

    ASSERT(newlyAllocatedMode == HasNewlyAllocated || marksMode == MarksNotStale || emptyMode == IsEmpty);

    if (scribbleMode == DontScribble && newlyAllocatedMode == DoesNotHaveNewlyAllocated && destructionMode == BlockHasDestructors) {
        if constexpr (releaseExclusiveAccess) {
            ASSERT(!freeList);
            dispatchSpecializedSweep<SweepOnlyAndRelease, BlockHasDestructors, atomsPerCell>(nullptr, emptyMode, marksMode, destroyFunc);
        } else if (sweepMode == SweepOnly)
            dispatchSpecializedSweep<SweepOnly, BlockHasDestructors, atomsPerCell>(freeList, emptyMode, marksMode, destroyFunc);
        else {
            ASSERT(sweepMode == SweepToFreeList);
            dispatchSpecializedSweep<SweepToFreeList, BlockHasDestructors, atomsPerCell>(freeList, emptyMode, marksMode, destroyFunc);
        }
        return;
    }

    // The template arguments don't matter because the first one is false.
    specializedSweep<false, SpecializedSweepData { }>(freeList, emptyMode, sweepMode, destructionMode, scribbleMode, newlyAllocatedMode, marksMode, destroyFunc);
}

inline MarkedBlock::Handle::SweepMode MarkedBlock::Handle::sweepMode(FreeList* freeList)
{
    return freeList ? SweepToFreeList : SweepOnly;
}

inline MarkedBlock::Handle::SweepDestructionMode MarkedBlock::Handle::sweepDestructionMode()
{
    if (m_attributes.destruction != DoesNotNeedDestruction)
        return BlockHasDestructors;
    return BlockHasNoDestructors;
}

inline bool MarkedBlock::Handle::isEmpty()
{
    m_directory->assertMayAccessBitsUnlocked();
    return m_directory->isEmpty(this);
}

inline MarkedBlock::Handle::EmptyMode MarkedBlock::Handle::emptyMode()
{
    // It's not obvious, but this is the only way to know if the block is empty. It's the only
    // bit that captures these caveats:
    // - It's true when the block is freshly allocated.
    // - It's true if the block had been swept in the past, all destructors were called, and that
    //   sweep proved that the block is empty.
    return isEmpty() ? IsEmpty : NotEmpty;
}

inline MarkedBlock::Handle::ScribbleMode MarkedBlock::Handle::scribbleMode()
{
    return scribbleFreeCells() ? Scribble : DontScribble;
}

inline MarkedBlock::Handle::NewlyAllocatedMode MarkedBlock::Handle::newlyAllocatedMode()
{
    return block().hasAnyNewlyAllocated() ? HasNewlyAllocated : DoesNotHaveNewlyAllocated;
}

inline MarkedBlock::Handle::MarksMode MarkedBlock::Handle::marksMode()
{
    HeapVersion markingVersion = space()->markingVersion();
    bool marksAreUseful = !block().areMarksStale(markingVersion);
    if (space()->isMarking()) [[unlikely]] {
        if (!marksAreUseful)
            marksAreUseful = block().staleMarksStillRecordSurvivors(markingVersion);
    }
    return marksAreUseful ? MarksNotStale : MarksStale;
}

template <typename Functor>
inline IterationStatus MarkedBlock::Handle::forEachLiveCell(NOESCAPE const Functor& functor)
{
    // FIXME: This is not currently efficient to use in the constraint solver because isLive() grabs a
    // lock to protect itself from concurrent calls to resetStaleMarks(). But we could get around this by
    // having this function grab the lock before and after the iteration, and check if the marking version
    // changed. If it did, just run again. Inside the loop, we only need to ensure that if a race were to
    // happen, we will just overlook objects. I think that because of how resetStaleMarks() does things,
    // a race ought to mean that it just returns false when it should have returned true - but this is
    // something that would have to be verified carefully.
    //
    // NOTE: Some users of forEachLiveCell require that their callback is called exactly once for
    // each live cell. We could optimize this function for those users by using a slow loop if the
    // block is in marks-mean-live mode. That would only affect blocks that had partial survivors
    // during the last collection and no survivors (yet) during this collection.
    //
    // https://bugs.webkit.org/show_bug.cgi?id=180315

    HeapCell::Kind kind = m_attributes.cellKind;
    for (size_t i = m_startAtom; i < endAtom; i += m_atomsPerCell) {
        HeapCell* cell = reinterpret_cast_ptr<HeapCell*>(&m_block->atoms()[i]);
        if (!isLive(cell))
            continue;

        if (functor(i, cell, kind) == IterationStatus::Done)
            return IterationStatus::Done;
    }
    return IterationStatus::Continue;
}

template <typename Functor>
inline IterationStatus MarkedBlock::Handle::forEachDeadCell(NOESCAPE const Functor& functor)
{
    HeapCell::Kind kind = m_attributes.cellKind;
    for (size_t i = m_startAtom; i < endAtom; i += m_atomsPerCell) {
        HeapCell* cell = reinterpret_cast_ptr<HeapCell*>(&m_block->atoms()[i]);
        if (isLive(cell))
            continue;

        if (functor(cell, kind) == IterationStatus::Done)
            return IterationStatus::Done;
    }
    return IterationStatus::Continue;
}

template <typename Functor>
inline IterationStatus MarkedBlock::Handle::forEachMarkedCell(NOESCAPE const Functor& functor)
{
    HeapCell::Kind kind = m_attributes.cellKind;
    MarkedBlock& block = this->block();
    bool areMarksStale = block.areMarksStale();
    WTF::loadLoadFence();
    if (areMarksStale)
        return IterationStatus::Continue;
    block.header().assertConcurrentReadAccess();
    IterationStatus result = IterationStatus::Continue;
    block.header().m_marks.forEachSetBit([&](size_t i) ALWAYS_INLINE_LAMBDA {
        HeapCell* cell = reinterpret_cast_ptr<HeapCell*>(&m_block->atoms()[i]);
        result = functor(i, cell, kind);
        return result;
    });
    return result;
}

inline void MarkedBlock::Handle::shrink()
{
    m_weakSet.shrink();
}

inline size_t MarkedBlock::Handle::markCount()
{
    return m_block->markCount();
}

inline size_t MarkedBlock::Handle::size()
{
    return markCount() * cellSize();
}

inline void MarkedBlock::noteMarked()
{
    // This is racy by design. We don't want to pay the price of an atomic increment!
    // FIXME: We could probably make this relaxed atomics on Apple ARM64E since it's mostly free for those chips.
    MarkCountBiasType biasedMarkCount = header().m_biasedMarkCount;
    ++biasedMarkCount;
    header().m_biasedMarkCount = biasedMarkCount;
    if (!biasedMarkCount) [[unlikely]]
        noteMarkedSlow();
}

constexpr unsigned MarkedBlock::Handle::startAtomForAtomsPerCell(unsigned atomsPerCell)
{
    // Skip leading payload atoms so startAtom + N * atomsPerCell lands exactly on endAtom.
    size_t numberOfUnallocatableAtoms = numberOfPayloadAtoms % atomsPerCell;
    unsigned startAtom = firstPayloadRegionAtom + numberOfUnallocatableAtoms;
    ASSERT_UNDER_CONSTEXPR_CONTEXT(startAtom < firstPayloadRegionAtom + atomsPerCell);
    return startAtom;
}

inline bool MarkedBlock::testAndSetMarked(const void* p, Dependency dependency)
{
    assertMarksNotStale();
    header().assertConcurrentWriteAccess();
    return header().m_marks.concurrentTestAndSet(atomNumber(p), dependency);
}

} // namespace JSC

WTF_ALLOW_UNSAFE_BUFFER_USAGE_END
