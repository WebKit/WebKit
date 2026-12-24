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

// Swift 6.3 doesn't add the `CxxFunction` conformance that `.sendable` relies on.
#if compiler(>=6.4)

import WebKit_Internal
import wtf

/// Runs jobs on a stream connection work queue.
///
/// An actor using it is isolated to that queue, so stream messages, which are dispatched on the queue, can enter the
/// actor synchronously with `assumeIsolated`.
///
/// - Important: The queue drops jobs enqueued after it stops, and their tasks never resume, so don't give an actor
///   that uses this executor asynchronous work once its queue may have stopped.
final class StreamConnectionWorkQueueExecutor: SerialExecutor {
    private let queue: IPC.StreamConnectionWorkQueue

    init(queue: IPC.StreamConnectionWorkQueue) {
        self.queue = queue
    }

    func enqueue(_ job: consuming ExecutorJob) {
        let job = UnownedJob(job)
        // Safety: The closure keeps the executor alive while the job runs.
        queue.dispatch(consuming: .sendable { [self] in unsafe job.runSynchronously(on: asUnownedSerialExecutor()) })
    }

    func isIsolatingCurrentContext() -> Bool? {
        queue.isCurrent()
    }

    func checkIsolated() {
        precondition(queue.isCurrent(), "Not on the stream connection work queue")
    }
}

#endif
