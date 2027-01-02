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

#pragma once

#include <JavaScriptCore/HelperThreadPool.h>
#include <JavaScriptCore/MarkedBlock.h>
#include <wtf/ReadWriteLock.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>
#include <wtf/VersionedField.h>

namespace JSC {

class BlockDirectory;
class VM;

// Runs the destructors of MarkedBlocks whose destructors are safe to run off the main thread on
// HelperThreadPool, so the mutator's sweep of those blocks only builds a free list.
//
// The concurrent sweeper can be driven in two ways:
// 1) On Demand: runs as a normal client when the mutator takes a block from a directory
//    that still has unswept blocks, it asks for a thread, which sweeps every directory it was
//    asked about. The demand sweeper only takes capacity no other class wants.
// 2) Opportunistically: runs as an idle client (via IncrementalSweeper) and will sweep all
//    available blocks.
class ConcurrentSweeper final : public HelperThreadClient, public HelperThreadIdleClient {
    WTF_MAKE_TZONE_ALLOCATED(ConcurrentSweeper);
    WTF_MAKE_NONCOPYABLE(ConcurrentSweeper);
public:
    // Must not schedule work: called during Heap construction before subspaces are initialized.
    static std::unique_ptr<ConcurrentSweeper> tryCreate(VM&);
    explicit ConcurrentSweeper(VM&);
    ~ConcurrentSweeper() final;

    void suspendSweeping() WTF_IGNORES_THREAD_SAFETY_ANALYSIS
    {
        ASSERT(!m_isSuspended);
        m_rightToSweep.writeLock();
        m_isSuspended = true;
    }

    void resumeSweeping() WTF_IGNORES_THREAD_SAFETY_ANALYSIS
    {
        ASSERT(m_isSuspended);
        m_isSuspended = false;
        m_rightToSweep.writeUnlock();
    }

    bool isSuspended() const { return m_isSuspended; }

    class SuspensionScope {
        WTF_MAKE_NONCOPYABLE(SuspensionScope);
    public:
        explicit SuspensionScope(ConcurrentSweeper* sweeper)
            : m_sweeper(sweeper && !sweeper->isSuspended() ? sweeper : nullptr)
        {
            if (m_sweeper)
                m_sweeper->suspendSweeping();
        }

        ~SuspensionScope()
        {
            if (m_sweeper)
                m_sweeper->resumeSweeping();
        }

    private:
        ConcurrentSweeper* m_sweeper;
    };

    void didSnapshotUnswept()
    {
        ASSERT(isSuspended());
        m_directoryCursor.set<MemoryOrder::Relaxed>(m_directoriesToSweep.size());
        m_opportunisticDirectoryCursor.set<MemoryOrder::Relaxed>(0);
    }

    void noteBackgroundWorkAvailable();

    void addDirectoryToSweep(BlockDirectory&);
    void pushDirectoryWithDemand(BlockDirectory&);

private:
    HelperThreadClient::TaskResult runOneTask() final;
    HelperThreadIdleClient::TaskResult runIdleTask() final;

    bool sweepOneBlock(VersionedField& directoryCursor);

    enum class SweepStopReason : uint8_t { Exhausted, Yielded };
    struct SweepResult {
        SweepStopReason reason;
        bool sweptAny;
    };
    template<typename ShouldStop>
    SweepResult sweepUntil(VersionedField& directoryCursor, NOESCAPE const ShouldStop&);

    ReadWriteLock m_rightToSweep;

    VM& m_vm;

    Vector<BlockDirectory*> m_directoriesToSweep;
    Atomic<unsigned> m_numberOfDirectoriesToSweep { 0 };
    bool m_isSuspended { false };

    VersionedField m_directoryCursor { 0 };
    VersionedField m_opportunisticDirectoryCursor { 0 };

    Atomic<bool> m_hasDemand { false };
    Atomic<size_t> m_numBlocksSwept { 0 };
};

} // namespace JSC
