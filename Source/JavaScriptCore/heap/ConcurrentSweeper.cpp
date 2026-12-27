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
#include "ConcurrentSweeper.h"

#include "BlockDirectoryInlines.h"
#include "DeferGCInlines.h"
#include "MarkedBlock.h"
#include "Subspace.h"
#include "VM.h"
#include <bmalloc/BPlatform.h>
#include <wtf/Borrow.h>
#include <wtf/DataLog.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/UnbarrieredMonotonicTime.h>

WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
#if BUSE(LIBPAS)
#include <bmalloc/pas_thread_local_cache.h>
#endif
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END

namespace JSC {

static void flushDeallocationLog()
{
#if BUSE(LIBPAS)
    if (pas_thread_local_cache* cache = pas_thread_local_cache_try_get())
        pas_thread_local_cache_flush_deallocation_log_direct(cache, pas_lock_is_not_held);
#endif
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(ConcurrentSweeper);

namespace ConcurrentSweeperInternal {
static constexpr bool verbose = false;
static constexpr Seconds timeSlice = 1_ms;
}

std::unique_ptr<ConcurrentSweeper> ConcurrentSweeper::tryCreate(VM& vm)
{
    // Respect single-threaded GC configurations (e.g. --numberOfGCMarkers=1), which set GC concurrency to 0.
    if (!HelperThreadPool::singleton().maxConcurrency(HelperThreadClass::GC))
        return nullptr;
    return makeUnique<ConcurrentSweeper>(vm);
}

ConcurrentSweeper::ConcurrentSweeper(VM& vm)
    : m_vm(vm)
{
    auto& pool = HelperThreadPool::singleton();
    pool.registerClient(*this, HelperThreadClass::Sweep, 1);
    pool.registerIdleClient(*this, 1);
}

ConcurrentSweeper::~ConcurrentSweeper()
{
    ASSERT(!isSuspended());
    auto& pool = HelperThreadPool::singleton();
    pool.unregisterClient(*this);
    pool.unregisterIdleClient(*this);

    if constexpr (ConcurrentSweeperInternal::verbose)
        dataLogLn("ConcurrentSweeper: helper threads swept ", m_numBlocksSwept.exchange(0), " MarkedBlocks");
}

void ConcurrentSweeper::noteBackgroundWorkAvailable()
{
    if (m_vm.heap.objectSpace().isMarking())
        return;
    if (m_opportunisticDirectoryCursor.value<MemoryOrder::Relaxed>() >= m_numberOfDirectoriesToSweep.load<MemoryOrder::Relaxed>())
        return;
    HelperThreadPool::singleton().noteIdleWorkAvailable(*this);
}

void ConcurrentSweeper::addDirectoryToSweep(BlockDirectory& directory)
{
    ASSERT(directory.subspace()->canDestroyConcurrently());
    ASSERT(!isSuspended());
    Locker locker { m_rightToSweep.write() };
    unsigned oldSize = m_directoriesToSweep.size();
    directory.setConcurrentSweeperIndex(oldSize);
    m_directoriesToSweep.append(&directory);
    m_numberOfDirectoriesToSweep.store<MemoryOrder::Relaxed>(oldSize + 1);
    if (m_directoryCursor.value<MemoryOrder::Relaxed>() == oldSize)
        m_directoryCursor.set<MemoryOrder::Relaxed>(oldSize + 1);
    if (m_opportunisticDirectoryCursor.value<MemoryOrder::Relaxed>() == oldSize)
        m_opportunisticDirectoryCursor.set<MemoryOrder::Relaxed>(oldSize + 1);
}

void ConcurrentSweeper::pushDirectoryWithDemand(BlockDirectory& directory)
{
    if (directory.markedSpace().isMarking())
        return;
    unsigned index = directory.concurrentSweeperIndex();
    if (m_hasDemand.load<MemoryOrder::Relaxed>() && m_directoryCursor.value<MemoryOrder::Relaxed>() <= index)
        return;
    m_directoryCursor.minimize<MemoryOrder::Relaxed>(index);
    if (!m_hasDemand.exchange<MemoryOrder::Acquire>(true))
        HelperThreadPool::singleton().setDemand(*this, 1);
}

template<typename ShouldStop>
auto ConcurrentSweeper::sweepUntil(VersionedField& directoryCursor, NOESCAPE const ShouldStop& shouldStop) -> SweepResult
{
    UnbarrieredMonotonicTime deadline = UnbarrieredMonotonicTime::now() + ConcurrentSweeperInternal::timeSlice;
    bool sweptAny = false;
    while (m_rightToSweep.tryReadLock()) {
        bool sweptBlock = sweepOneBlock(directoryCursor);
        m_rightToSweep.readUnlock();
        if (!sweptBlock)
            break;
        sweptAny = true;
        if (shouldStop() || UnbarrieredMonotonicTime::now() >= deadline) {
            flushDeallocationLog();
            return { SweepStopReason::Yielded, true };
        }
    }
    if (sweptAny)
        flushDeallocationLog();
    return { SweepStopReason::Exhausted, sweptAny };
}

auto ConcurrentSweeper::runOneTask() -> HelperThreadClient::TaskResult
{
    auto& pool = HelperThreadPool::singleton();
    auto result = sweepUntil(m_directoryCursor, [&] { return pool.shouldYieldSweep(); });
    if (result.reason == SweepStopReason::Yielded)
        return HelperThreadClient::TaskResult::Ran;
    // Withdrawn before m_hasDemand is cleared, so that a push that finds it clear publishes demand after
    // this rather than being overwritten by it. A push in between finds it still set and is lost, but
    // the next block the mutator takes pushes again.
    pool.setDemand(*this, 0);
    m_hasDemand.store<MemoryOrder::Release>(false);
    return result.sweptAny ? HelperThreadClient::TaskResult::Ran : HelperThreadClient::TaskResult::NoWork;
}

auto ConcurrentSweeper::runIdleTask() -> HelperThreadIdleClient::TaskResult
{
    auto result = sweepUntil(m_opportunisticDirectoryCursor, [&] { return shouldYield(); });
    return result.reason == SweepStopReason::Yielded
        ? HelperThreadIdleClient::TaskResult::MoreWork
        : HelperThreadIdleClient::TaskResult::Done;
}

bool ConcurrentSweeper::sweepOneBlock(VersionedField& directoryCursor)
{
    if (m_vm.heap.objectSpace().isMarking())
        return false;

    auto watched = directoryCursor.watch<MemoryOrder::Relaxed>();
    for (unsigned index = watched.value; index < m_directoriesToSweep.size(); ++index) {
        if (auto block = copy(m_directoriesToSweep[index])->findBlockToEagerlySweep()) {
            directoryCursor.tryUpdateWatched<MemoryOrder::Relaxed>(watched, index);
            block.handle->sweepConcurrently(block.emptyMode, block.needsDestruction);
            if constexpr (ConcurrentSweeperInternal::verbose)
                m_numBlocksSwept.exchangeAdd<MemoryOrder::Relaxed>(1);
            return true;
        }
    }
    directoryCursor.tryUpdateWatched<MemoryOrder::Relaxed>(watched, m_directoriesToSweep.size());
    return false;
}

} // namespace JSC
