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

import Dispatch
import Testing
#if canImport(TestSwiftIPCRuntimeLibrary)
@testable import TestSwiftIPCRuntimeLibrary
#endif

private typealias Messages = SwiftIPCTesterMessages

// Both probes share one name, as a test registers only one of them.
private let orderingProbeName = IPCReceiverName(rawValue: 201)

private protocol OrderingProbe: AnyObject, Sendable {
    var log: CallLog { get }
    // Holds echoLater at its first suspension until the test opens it, so that a queue cannot resume it early.
    var gate: AsyncGate { get }
    // Tells whether a handler starts during its dispatch: a queue may otherwise start a late handler before the test looks.
    var fake: FakeConnection { get }

    func isInItsIsolation(_ isolation: (any Actor)?) -> Bool
}

extension OrderingProbe {
    // Not isolated to the receiver, so that it runs, and resumes, wherever the runtime's task does.
    func echoLater(_ value: UInt32) async -> UInt32 {
        log.append("echoLater \(value) starts \(place(#isolation))\(afterItsDispatch)")
        await gate.wait()
        log.append("echoLater \(value) resumes \(place(#isolation))")
        return value
    }

    func place(_ isolation: (any Actor)?) -> String {
        isInItsIsolation(isolation) ? "in the receiver's isolation" : "outside the receiver's isolation"
    }

    // Empty during a dispatch, where every handler starts.
    var afterItsDispatch: String {
        fake.isDispatching ? "" : " after its dispatch"
    }
}

@MainActor
private final class MainThreadOrderingProbe: IPCMainActorReceiver, OrderingProbe {
    nonisolated static var receiverName: IPCReceiverName { orderingProbeName }

    nonisolated let log = CallLog()
    nonisolated let gate = AsyncGate()
    nonisolated let fake: FakeConnection

    init(fake: FakeConnection) {
        self.fake = fake
    }

    func didReceive(_ message: inout IPCIncomingMessage<FakeTransport>) {
        switch message.name {
        case Messages.EchoLater.name:
            message.handleWithReply(Messages.EchoLater.self, echoLater)
        case Messages.Record.name:
            message.handle(Messages.Record.self, record)
        default:
            message.unknownMessage()
        }
    }

    func record(_ value: UInt32) {
        log.append("record \(value) \(place(#isolation))\(afterItsDispatch)")
    }

    nonisolated func isInItsIsolation(_ isolation: (any Actor)?) -> Bool {
        isolation.map { ObjectIdentifier($0) == ObjectIdentifier(MainActor.shared) } ?? false
    }
}

private actor WorkQueueOrderingProbe: IPCActorReceiver, OrderingProbe {
    static var receiverName: IPCReceiverName { orderingProbeName }

    nonisolated let queue = IPCWorkQueue(name: "WorkQueueOrderingProbe")
    nonisolated let log = CallLog()
    nonisolated let gate = AsyncGate()
    nonisolated let fake: FakeConnection

    init(fake: FakeConnection) {
        self.fake = fake
    }

    func didReceive(_ message: inout IPCIncomingMessage<FakeTransport>) {
        switch message.name {
        case Messages.EchoLater.name:
            message.handleWithReply(Messages.EchoLater.self, echoLater)
        case Messages.Record.name:
            message.handle(Messages.Record.self, record)
        default:
            message.unknownMessage()
        }
    }

    func record(_ value: UInt32) {
        log.append("record \(value) \(place(#isolation))\(afterItsDispatch)")
    }

    nonisolated func isInItsIsolation(_ isolation: (any Actor)?) -> Bool {
        let isThisActor = isolation.map { ObjectIdentifier($0) == ObjectIdentifier(self) } ?? false
        return isThisActor && FakeWorkQueue.of(queue).isCurrent
    }
}

@MainActor
private func addOrderingProbe(
    _ kind: ReceiverKind,
    on fake: FakeConnection
) -> (IPCReceiverRegistration<FakeTransport>, any OrderingProbe) {
    switch kind {
    case .mainThread:
        let probe = MainThreadOrderingProbe(fake: fake)
        return (fake.makeConnection().addReceiver(probe, destination: 0), probe)
    case .workQueue:
        let probe = WorkQueueOrderingProbe(fake: fake)
        return (fake.makeConnection().addReceiver(probe, destination: 0), probe)
    }
}

@Suite(.timeLimit(.minutes(1)))
@MainActor
struct OrderingTests {
    @Test(arguments: ReceiverKind.allCases)
    func recordedValuesComeBackInOrder(_ kind: ReceiverKind) async {
        func check<T: Tester>(_: T.Type) async {
            let fake = FakeConnection()
            do {
                let registration = T.add(to: fake.makeConnection())
                for value in UInt32(0)..<10 {
                    fake.deliver(T.Record(value: value), to: T.receiverName)
                }
                let replyID = fake.deliver(T.TakeRecorded(), to: T.receiverName)
                #expect(fake.events.contains(.reply(T.TakeRecorded.self, Array(0..<10), replyID: replyID)))
                registration.invalidate()
            }
            await fake.expectEveryReplyEndedOnce()
        }
        await check(kind.tester)
    }

    @Test(arguments: ReceiverKind.allCases)
    func asyncHandlerRunsToItsFirstSuspensionInsideTheDispatchAndLaterMessagesGoFirst(_ kind: ReceiverKind) async {
        let fake = FakeConnection()
        do {
            let (registration, probe) = addOrderingProbe(kind, on: fake)

            let replyID = fake.deliver(Messages.EchoLater(value: 1), to: orderingProbeName)
            #expect(probe.log.all == ["echoLater 1 starts in the receiver's isolation"])

            fake.deliver(Messages.Record(value: 2), to: orderingProbeName)
            fake.deliver(Messages.Record(value: 3), to: orderingProbeName)
            #expect(
                probe.log.all == [
                    "echoLater 1 starts in the receiver's isolation",
                    "record 2 in the receiver's isolation",
                    "record 3 in the receiver's isolation",
                ]
            )
            #expect(!fake.events.contains(.reply(Messages.EchoLater.self, 1, replyID: replyID)))

            probe.gate.open()
            await fake.waitUntil { $0.everyReplyEnded }
            #expect(probe.log.all.last == "echoLater 1 resumes in the receiver's isolation")
            #expect(fake.events.last == .reply(Messages.EchoLater.self, 1, replyID: replyID))
            registration.invalidate()
        }
        await fake.expectEveryReplyEndedOnce()
    }

    @Test(arguments: ReceiverKind.allCases)
    func asyncHandlersStartInMessageOrder(_ kind: ReceiverKind) async {
        let fake = FakeConnection()
        do {
            let (registration, probe) = addOrderingProbe(kind, on: fake)
            for value in UInt32(1)...3 {
                fake.deliver(Messages.EchoLater(value: value), to: orderingProbeName)
            }
            #expect(probe.log.all == (1...3).map { "echoLater \($0) starts in the receiver's isolation" })
            probe.gate.open()
            await fake.waitUntil { $0.everyReplyEnded }
            #expect(probe.log.all.suffix(3).sorted() == (1...3).map { "echoLater \($0) resumes in the receiver's isolation" })
            registration.invalidate()
        }
        await fake.expectEveryReplyEndedOnce()
    }

    // C++ dispatches a main-thread receiver's messages from the run loop, outside any Swift task; the other tests
    // dispatch from inside their own task.
    @Test
    func mainThreadDispatchOutsideAnyTaskStartsAnAsyncHandlerInline() async {
        let fake = FakeConnection()
        do {
            let (registration, probe) = addOrderingProbe(.mainThread, on: fake)
            let (hadTask, log) = await withCheckedContinuation { continuation in
                DispatchQueue.main.async {
                    // Only asks whether there is a task.
                    let hadTask = unsafe withUnsafeCurrentTask { unsafe $0 != nil }
                    MainActor.assumeIsolated {
                        fake.deliver(Messages.EchoLater(value: 1), to: orderingProbeName)
                        fake.deliver(Messages.Record(value: 2), to: orderingProbeName)
                    }
                    continuation.resume(returning: (hadTask, probe.log.all))
                }
            }
            #expect(!hadTask, "the block ran outside any Swift task")
            #expect(log == ["echoLater 1 starts in the receiver's isolation", "record 2 in the receiver's isolation"])
            probe.gate.open()
            await fake.waitUntil { $0.everyReplyEnded }
            #expect(probe.log.all.last == "echoLater 1 resumes in the receiver's isolation")
            registration.invalidate()
        }
        await fake.expectEveryReplyEndedOnce()
    }
}

#endif
#endif
