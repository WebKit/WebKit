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

/// The executor of the actors whose messages a transport dispatches on `backend`.
final class IPCWorkQueue<Backend: IPCWorkQueueBackend>: SerialExecutor, Sendable {
    let backend: Backend

    init(backend: Backend) {
        self.backend = backend
    }

    var isCurrent: Bool {
        backend.isCurrent
    }

    func enqueue(_ job: consuming ExecutorJob) {
        let job = UnownedJob(job)
        backend.dispatch { [self] in
            // FIXME (rdar://196208917): An executor has no safe way to run a job.
            // The backend runs this once, on the queue, and the capture keeps the executor alive until the job has run.
            unsafe job.runSynchronously(on: asUnownedSerialExecutor())
        }
    }

    // Task.immediate asks this whether it may start a task isolated to an actor on this queue inline.
    func isIsolatingCurrentContext() -> Bool? {
        isCurrent
    }

    func checkIsolated() {
        precondition(isCurrent, "not on the work queue that the actor is isolated to")
    }
}

#endif
#endif
