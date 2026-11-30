/*
 * Copyright (C) 2017 Apple Inc. All rights reserved.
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
#include "WasmMachineThreads.h"

#if ENABLE(WEBASSEMBLY)

#include "MachineStackMarker.h"
#include "Options.h"
#include <wtf/Condition.h>
#include <wtf/Lock.h>
#include <wtf/NeverDestroyed.h>

namespace JSC { namespace Wasm {


inline MachineThreads& wasmThreads()
{
    static LazyNeverDestroyed<MachineThreads> threads;
    static std::once_flag once;
    std::call_once(once, [] {
        threads.construct();
    });

    return threads;
}

void startTrackingCurrentThread()
{
    wasmThreads().addCurrentThread();
}

#if !CPU(X86_64)
static void barrierInstructionCacheOnAllThreadsNow()
{
    Locker locker { wasmThreads().getLock() };
    // Every caller covered by this barrier advanced the epoch before it got here. Reading it under the lock keeps a
    // restart of the epoch from landing between this read and the reads of the threads' records.
    uint64_t epoch = Thread::codePublicationEpoch();
    for (auto& thread : wasmThreads().threads(locker)) {
        if (thread->hasSynchronizedWithCodePublications(epoch))
            continue;
        thread->barrierInstructionCache();
    }
}

static void advanceCodePublicationEpoch()
{
    while (!Thread::tryAdvanceCodePublicationEpoch()) {
        Locker locker { wasmThreads().getLock() };
        Thread::restartCodePublicationEpochIfExhausted(locker, wasmThreads().threads(locker));
    }
}

static Lock barrierLock;
static Condition barrierCondition;
static uint64_t startedBarrierEpoch WTF_GUARDED_BY_LOCK(barrierLock) { 0 };
static uint64_t completedBarrierEpoch WTF_GUARDED_BY_LOCK(barrierLock) { 0 };
static bool barrierHasLeader WTF_GUARDED_BY_LOCK(barrierLock) { false };

static bool barrierEpochPrecedes(uint64_t a, uint64_t b)
{
    return static_cast<int64_t>(a - b) < 0;
}
#endif

// FIXME: Use Linux's membarrier(MEMBARRIER_CMD_PRIVATE_EXPEDITED_SYNC_CORE) here.
void barrierInstructionCacheOnAllThreads()
{
#if CPU(X86_64)
    return;
#else
    advanceCodePublicationEpoch();

    // Publishers share barriers: one that starts after a caller arrives covers it, and whoever starts it first
    // waits briefly for other publishers and for running threads to pass Thread::synchronizeWithCodePublications().
    Seconds window = Seconds::fromMicroseconds(Options::wasmInstructionCacheBarrierGatherMicroseconds());
    Locker locker { barrierLock };
    uint64_t neededEpoch = startedBarrierEpoch + 1;
    while (barrierEpochPrecedes(completedBarrierEpoch, neededEpoch)) {
        if (barrierHasLeader) {
            barrierCondition.wait(barrierLock);
            continue;
        }
        barrierHasLeader = true;
        if (window)
            barrierCondition.waitFor(barrierLock, window);
        uint64_t epoch = ++startedBarrierEpoch;
        {
            DropLockForScope unlocker(locker);
            barrierInstructionCacheOnAllThreadsNow();
        }
        completedBarrierEpoch = epoch;
        barrierHasLeader = false;
        barrierCondition.notifyAll();
    }
#endif
}

} } // namespace JSC::Wasm

#endif // ENABLE(WEBASSEMBLY)
