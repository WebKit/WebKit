// Copyright (C) 2026 Apple Inc. All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions
// are met:
// 1. Redistributions of source code must retain the above copyright
//    notice, this list of conditions and the following disclaimer.
// 2. Redistributions in binary form must reproduce the above copyright
//    notice, this list of conditions and the following disclaimer in the
//    documentation and/or other materials provided with the distribution.
//
// THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
// THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
// PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
// BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
// THE POSSIBILITY OF SUCH DAMAGE.

#if compiler(>=6.5)
#if ENABLE_SWIFT_IPC

import Synchronization

final class IPCHandlerScope: Sendable {
    private struct State {
        var nextIdentifier: UInt64 = 0
        var tasks: [UInt64: Task<Void, Never>] = [:]
        // A handler that never suspends returns before its task can be tracked.
        var finishedBeforeTracked: Set<UInt64> = []
        var isCancelled = false
    }

    private let state = Mutex(State())
    private let invalidated = Atomic(false)

    var isInvalidated: Bool {
        // Relaxed: a dispatch ordered after invalidate() still sees the store, and the flag guards no other memory.
        invalidated.load(ordering: .relaxed)
    }

    /// Nothing ordered after this reaches the receiver or starts a handler; what races with it on another thread can, as if just before.
    func invalidate() {
        // As in isInvalidated.
        invalidated.store(true, ordering: .relaxed)
    }

    /// Unless invalidated, runs `body` now, on this thread, in the caller's isolation until it suspends, and tracks it until it returns.
    func start(isolation: isolated any Actor, _ body: @escaping () async -> Void) {
        // An invalidated receiver gets no handler, as it gets no dispatch.
        guard !isInvalidated else {
            return
        }
        let identifier = state.withLock { state in
            state.nextIdentifier += 1
            return state.nextIdentifier
        }
        // Inherits `isolation`, which nothing else here names.
        let task = Task.immediate {
            await body()
            self.finished(identifier)
        }
        let cancelsNow = state.withLock { state in
            guard state.finishedBeforeTracked.remove(identifier) == nil else {
                return false
            }
            state.tasks[identifier] = task
            return state.isCancelled
        }
        if cancelsNow {
            task.cancel()
        }
    }

    var trackedCount: Int {
        state.withLock { $0.tasks.count + $0.finishedBeforeTracked.count }
    }

    /// Also cancels each handler that starts later, once it has suspended.
    func cancelAll() {
        let tasks = state.withLock { state in
            state.isCancelled = true
            return Array(state.tasks.values)
        }
        for task in tasks {
            task.cancel()
        }
    }

    private func finished(_ identifier: UInt64) {
        state.withLock { state in
            if state.tasks.removeValue(forKey: identifier) == nil {
                state.finishedBeforeTracked.insert(identifier)
            }
        }
    }
}

#endif
#endif
