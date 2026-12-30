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
import Testing
#if canImport(TestSwiftIPCRuntimeLibrary)
@testable import TestSwiftIPCRuntimeLibrary
#endif

private actor QueueCounter {
    nonisolated let queue: IPCWorkQueue<FakeWorkQueueBackend>
    private let fakeQueue: FakeWorkQueue
    private(set) var values: [Int] = []
    private(set) var callsOffTheQueue = 0

    init(queue: IPCWorkQueue<FakeWorkQueueBackend>) {
        self.queue = queue
        fakeQueue = FakeWorkQueue.of(queue)
    }

    nonisolated var unownedExecutor: UnownedSerialExecutor {
        // The actor keeps its queue for its whole life, as IPCActorReceiver's executor does.
        unsafe queue.asUnownedSerialExecutor()
    }

    func append(_ value: Int) {
        values.append(value)
        if !fakeQueue.isCurrent {
            callsOffTheQueue += 1
        }
    }

    func threadID() -> UInt64 {
        currentThreadID()
    }

    func checkIsolation() -> Bool? {
        queue.checkIsolated()
        return queue.isIsolatingCurrentContext()
    }
}

// Its executor is a queue it does not keep, so that a posted job is all that keeps the queue alive.
private actor Borrower {
    private nonisolated weak let queue: IPCWorkQueue<FakeWorkQueueBackend>?

    init(_ queue: IPCWorkQueue<FakeWorkQueueBackend>) {
        self.queue = queue
    }

    nonisolated var unownedExecutor: UnownedSerialExecutor {
        // Asked for only while the queue is alive: when the test's one call posts its job.
        guard let queue else {
            preconditionFailure("the borrowed queue is gone")
        }
        return unsafe queue.asUnownedSerialExecutor()
    }

    func run() -> Bool {
        queue != nil
    }
}

// On the global executor, so that the actor is called from a thread that is neither the main thread nor its queue's.
@concurrent
private func threadIDsFromTheGlobalExecutor(of counter: QueueCounter) async -> (caller: UInt64, actor: UInt64) {
    (currentThreadID(), await counter.threadID())
}

@Suite(.timeLimit(.minutes(1)))
@MainActor
struct ExecutorTests {
    @Test
    func queueHoldsItsBackendUntilItIsReleased() async {
        let fakeQueue: FakeWorkQueue
        do {
            let queue = IPCWorkQueue(name: "com.apple.WebKit.SwiftIPCExecutorTests")
            fakeQueue = FakeWorkQueue.of(queue)
            #expect(!fakeQueue.isReleased)
        }
        #expect(fakeQueue.isReleased)
    }

    @Test
    func jobsRunInOrderOnTheQueueThread() async {
        let fakeQueue: FakeWorkQueue
        do {
            let counter = QueueCounter(queue: IPCWorkQueue(name: "jobs in order"))
            fakeQueue = FakeWorkQueue.of(counter.queue)
            var calls: [Task<Void, Never>] = []
            for value in 0..<100 {
                // Each task posts its job before Task.immediate returns, so the jobs are posted in this order.
                calls.append(Task.immediate { await counter.append(value) })
            }
            for call in calls {
                await call.value
            }
            #expect(await counter.values == Array(0..<100))
            #expect(await counter.callsOffTheQueue == 0)
            #expect(fakeQueue.functionsRun >= 100)
        }
        await pollUntil { fakeQueue.isReleased }
        #expect(fakeQueue.isReleased, "the queue was released once the actor was")
    }

    @Test
    func actorRunsItsMethodsOnTheQueueThreadWhenCalledFromElsewhere() async {
        let counter = QueueCounter(queue: IPCWorkQueue(name: "called from elsewhere"))
        let queueThread = FakeWorkQueue.of(counter.queue).threadID
        #expect(await counter.threadID() == queueThread, "called from the main actor")
        let (caller, actor) = await threadIDsFromTheGlobalExecutor(of: counter)
        #expect(caller != queueThread)
        #expect(actor == queueThread, "called from the global executor")
    }

    @Test
    func checkIsolatedPassesOnTheQueueAndIsIsolatingCurrentContextIsFalseOffIt() async {
        let queue = IPCWorkQueue(name: "isolation")
        #expect(queue.isIsolatingCurrentContext() == false, "off the queue")
        #expect(await QueueCounter(queue: queue).checkIsolation() == true, "in a job on the queue")
        // As C++ dispatches a message: on the queue's thread, but in no job.
        let inAFunction = Mutex<Bool?>(nil)
        let fakeQueue = FakeWorkQueue.of(queue)
        fakeQueue.runAndWait {
            queue.checkIsolated()
            inAFunction.withLock { $0 = queue.isIsolatingCurrentContext() }
        }
        #expect(inAFunction.withLock { $0 } == true, "in a function on the queue's thread")
    }

    // In a child process, so that the trap ends that process instead of the run.
    @Test
    func checkIsolatedTrapsOffTheQueue() async {
        await #expect(processExitsWith: .failure) {
            IPCWorkQueue(name: "checked off its queue").checkIsolated()
        }
    }

    // The runtime asks the queue whether it isolates the current context, as Task.immediate does before it starts inline.
    @Test
    func runtimeAcceptsTheQueueThreadAsTheActorsIsolation() async {
        await #expect(processExitsWith: .success) {
            let counter = QueueCounter(queue: IPCWorkQueue(name: "assumed isolated"))
            let fakeQueue = FakeWorkQueue.of(counter.queue)
            fakeQueue.runAndWait {
                counter.assumeIsolated { counter in
                    counter.append(1)
                }
            }
        }
    }

    @Test
    func lastSwiftReferenceToAQueueCanGoWhileAJobIsPostedAndTheJobStillRuns() async throws {
        var queue: IPCWorkQueue<FakeWorkQueueBackend>? = IPCWorkQueue(name: "released while a job is posted")
        weak let weakQueue = queue
        let fakeQueue = FakeWorkQueue.of(try #require(queue))
        let borrower = Borrower(try #require(queue))
        let gate = fakeQueue.block()
        // Posts the job behind the gate before Task.immediate returns.
        let call = Task.immediate { await borrower.run() }
        queue = nil
        try #require(weakQueue != nil, "the posted job keeps its executor")
        gate.open()
        #expect(await call.value, "the job's executor was still alive while the job ran")
        await pollUntil { weakQueue == nil && fakeQueue.isReleased }
        #expect(weakQueue == nil, "the queue was released once the job had run")
        #expect(fakeQueue.isReleased)
    }
}

#endif
#endif
