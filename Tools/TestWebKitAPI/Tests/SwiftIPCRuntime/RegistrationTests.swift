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

import Foundation
import Synchronization
import Testing
#if canImport(TestSwiftIPCRuntimeLibrary)
@testable import TestSwiftIPCRuntimeLibrary
#endif

private typealias Messages = SwiftIPCTesterMessages

struct LateMessage: Sendable, CustomTestStringConvertible {
    let testDescription: String
    let name: IPCMessageName
    let body: [UInt8]
    let flags: IPCDispatchFlags
}

let lateMessages = [
    LateMessage(
        testDescription: "a message owing an asynchronous reply",
        name: Messages.Echo.name,
        body: encoded(Messages.Echo(value: 1)),
        flags: .asynchronousReply
    ),
    LateMessage(
        testDescription: "a message owing a synchronous reply",
        name: Messages.EchoSync.name,
        body: encoded(Messages.EchoSync(value: 1)),
        flags: .synchronous
    ),
    LateMessage(
        testDescription: "a message owing no reply",
        name: Messages.Record.name,
        body: encoded(Messages.Record(value: 1)),
        flags: []
    ),
]

@MainActor
private final class RegistrationProbe: IPCMainActorReceiver {
    enum Shape: Sendable {
        case plain
        case suspending
        case nonSuspending
    }

    nonisolated static var receiverName: IPCReceiverName { IPCReceiverName(rawValue: 203) }

    var shape = Shape.plain
    var invalidatesFirst = false
    var invalidatesBeforeHandling = false
    var registration: IPCReceiverRegistration<FakeTransport>?
    private(set) var calls: [String] = []

    func didReceive(_ message: inout IPCIncomingMessage<FakeTransport>) {
        if invalidatesBeforeHandling {
            registration?.invalidate()
        }
        switch (message.name, shape) {
        case (Messages.Echo.name, .plain):
            message.handleWithReply(Messages.Echo.self, echo)
        case (Messages.Echo.name, .suspending):
            message.handleWithReply(Messages.Echo.self, echoAfterSuspending)
        case (Messages.Echo.name, .nonSuspending):
            message.handleWithReply(Messages.Echo.self, echoWithoutSuspending)
        case (Messages.EchoSync.name, .plain):
            message.handleWithReply(Messages.EchoSync.self, echo)
        case (Messages.EchoSync.name, _):
            message.handleWithReply(Messages.EchoSync.self, echoAfterSuspending)
        case (Messages.Record.name, .plain):
            message.handle(Messages.Record.self, record)
        case (Messages.Record.name, _):
            message.handle(Messages.Record.self, recordAfterSuspending)
        case (Messages.WaitUntilCancelled.name, _):
            message.handleWithReply(Messages.WaitUntilCancelled.self, waitUntilCancelled)
        default:
            message.unknownMessage()
        }
    }

    private func begin(_ call: String) {
        calls.append(call)
        if invalidatesFirst {
            registration?.invalidate()
        }
    }

    func echo(_ value: UInt32) -> UInt32 {
        begin("echo \(value)")
        return value
    }

    func echoWithoutSuspending(_ value: UInt32) async -> UInt32 {
        begin("echo \(value) without suspending")
        return value
    }

    func echoAfterSuspending(_ value: UInt32) async -> UInt32 {
        begin("echo \(value) starts")
        await Task.yield()
        calls.append("echo \(value) resumes")
        return value
    }

    func record(_ value: UInt32) {
        begin("record \(value)")
    }

    func recordAfterSuspending(_ value: UInt32) async {
        begin("record \(value) starts")
        await Task.yield()
        calls.append("record \(value) resumes")
    }

    func waitUntilCancelled() async -> Bool {
        begin("wait starts")
        // Only cancellation ends the sleep early, and the check below sees it.
        try? await Task.sleep(for: .seconds(365 * 24 * 60 * 60))
        calls.append("wait ends")
        return Task.isCancelled
    }
}

private let probeName = RegistrationProbe.receiverName

/// Whether a receiver was deinitialized on the main thread, or nil until it is.
private final class DeinitThread: Sendable {
    let wasMainThread = Mutex<Bool?>(nil)
}

@MainActor
private final class DeinitThreadProbe: IPCMainActorReceiver {
    nonisolated static var receiverName: IPCReceiverName { IPCReceiverName(rawValue: 206) }

    nonisolated let deinitThread: DeinitThread

    init(_ deinitThread: DeinitThread) {
        self.deinitThread = deinitThread
    }

    deinit {
        deinitThread.wasMainThread.withLock { $0 = Thread.isMainThread }
    }

    func didReceive(_ message: inout IPCIncomingMessage<FakeTransport>) {
        message.unknownMessage()
    }
}

// Notes, inside the call that cancels its handler, how many receivers the fake has yet to release.
@MainActor
private final class CancelOrderProbe: IPCMainActorReceiver {
    nonisolated static var receiverName: IPCReceiverName { IPCReceiverName(rawValue: 209) }

    nonisolated let unreleasedReceiverCountWhenCancelled = Mutex<Int?>(nil)
    private nonisolated let fake: FakeConnection

    init(fake: FakeConnection) {
        self.fake = fake
    }

    func didReceive(_ message: inout IPCIncomingMessage<FakeTransport>) {
        message.handle(Messages.Record.self, recordUntilCancelled)
    }

    func recordUntilCancelled(_ value: UInt32) async {
        await withTaskCancellationHandler {
            // Only cancellation ends the sleep early.
            try? await Task.sleep(for: .seconds(365 * 24 * 60 * 60))
        } onCancel: {
            unreleasedReceiverCountWhenCancelled.withLock { $0 = fake.unreleasedReceiverCount }
        }
    }
}

// Both keepers share one name, as a test registers only one of them.
private let connectionKeeperName = IPCReceiverName(rawValue: 210)

// Keeps the connection it is given, over the transport that holds the receiver until its registration is removed.
@MainActor
private final class MainThreadConnectionKeeper: IPCMainActorReceiver {
    nonisolated static var receiverName: IPCReceiverName { connectionKeeperName }

    private var connection: IPCConnection<FakeTransport>?

    func didReceive(_ message: inout IPCIncomingMessage<FakeTransport>) {
        message.handle(Messages.Record.self, Messages.Record.bind(record, to: message.connection))
    }

    func record(_ connection: IPCConnection<FakeTransport>, _ value: UInt32) {
        self.connection = connection
    }
}

// As above.
private actor WorkQueueConnectionKeeper: IPCActorReceiver {
    static var receiverName: IPCReceiverName { connectionKeeperName }

    nonisolated let queue = IPCWorkQueue(name: "WorkQueueConnectionKeeper")
    private var connection: IPCConnection<FakeTransport>?

    func didReceive(_ message: inout IPCIncomingMessage<FakeTransport>) {
        message.handle(Messages.Record.self, Messages.Record.bind(record, to: message.connection))
    }

    func record(_ connection: IPCConnection<FakeTransport>, _ value: UInt32) {
        self.connection = connection
    }
}

@Suite(.timeLimit(.minutes(1)))
@MainActor
struct RegistrationTests {
    @Test(arguments: ReceiverKind.allCases)
    func receiverThatKeepsItsConnectionIsReleasedOnceItIsRemoved(_ kind: ReceiverKind) async {
        let fake = FakeConnection()
        let registration =
            switch kind {
            case .mainThread: fake.makeConnection().addReceiver(MainThreadConnectionKeeper(), destination: 0)
            case .workQueue: fake.makeConnection().addReceiver(WorkQueueConnectionKeeper(), destination: 0)
            }
        fake.deliver(Messages.Record(value: 1), to: connectionKeeperName)
        registration.invalidate()
        await fake.expectEveryReplyEndedOnce()
    }

    @Test
    func plainHandlerThatInvalidatesItsRegistrationStillReplies() async {
        let fake = FakeConnection()
        weak var weakProbe: RegistrationProbe?
        do {
            let probe = RegistrationProbe()
            weakProbe = probe
            probe.invalidatesFirst = true
            probe.registration = fake.makeConnection().addReceiver(probe, destination: 0)
            let replyID = fake.deliver(Messages.Echo(value: 7), to: probeName)
            #expect(probe.calls == ["echo 7"])
            #expect(
                fake.events == [
                    .registered(receiver: probeName.rawValue, destination: 0),
                    .dispatched(Messages.Echo.name, .asynchronousReply, replyID: replyID),
                    .removed(receiver: probeName.rawValue, destination: 0),
                    .reply(Messages.Echo.self, 7, replyID: replyID),
                    .claimed(replyID: replyID),
                    .returned(Messages.Echo.name),
                    .receiverReleased(receiver: probeName.rawValue, destination: 0),
                ]
            )
        }
        await fake.expectEveryReplyEndedOnce()
        #expect(weakProbe == nil, "nothing keeps the receiver once it has invalidated its registration")
    }

    @Test
    func asyncHandlerThatInvalidatesItsRegistrationBeforeSuspendingIsCancelled() async {
        let fake = FakeConnection()
        weak var weakProbe: RegistrationProbe?
        do {
            let probe = RegistrationProbe()
            weakProbe = probe
            probe.invalidatesFirst = true
            probe.registration = fake.makeConnection().addReceiver(probe, destination: 0)
            let replyID = fake.deliver(Messages.WaitUntilCancelled(), to: probeName)
            #expect(probe.calls == ["wait starts"])
            await fake.waitUntil { $0.everyReplyEnded }
            #expect(probe.calls == ["wait starts", "wait ends"])
            #expect(
                fake.events == [
                    .registered(receiver: probeName.rawValue, destination: 0),
                    .dispatched(Messages.WaitUntilCancelled.name, .asynchronousReply, replyID: replyID),
                    .removed(receiver: probeName.rawValue, destination: 0),
                    .claimed(replyID: replyID),
                    .returned(Messages.WaitUntilCancelled.name),
                    .receiverReleased(receiver: probeName.rawValue, destination: 0),
                    .reply(Messages.WaitUntilCancelled.self, true, replyID: replyID),
                ]
            )
            #expect(probe.registration?.trackedHandlerCount == 0)
        }
        await fake.expectEveryReplyEndedOnce()
        #expect(weakProbe == nil, "nothing keeps the receiver once its handler has ended")
    }

    @Test
    func asyncHandlerIsNotStartedOnceItsRegistrationWasInvalidated() async {
        let fake = FakeConnection()
        weak var weakProbe: RegistrationProbe?
        do {
            let probe = RegistrationProbe()
            weakProbe = probe
            probe.invalidatesBeforeHandling = true
            probe.registration = fake.makeConnection().addReceiver(probe, destination: 0)
            let replyID = fake.deliver(Messages.WaitUntilCancelled(), to: probeName)
            #expect(probe.calls == [])
            #expect(
                fake.events == [
                    .registered(receiver: probeName.rawValue, destination: 0),
                    .dispatched(Messages.WaitUntilCancelled.name, .asynchronousReply, replyID: replyID),
                    .removed(receiver: probeName.rawValue, destination: 0),
                    .cancel(Messages.WaitUntilCancelled.self, replyID: replyID, by: .swift),
                    .claimed(replyID: replyID),
                    .returned(Messages.WaitUntilCancelled.name),
                    .receiverReleased(receiver: probeName.rawValue, destination: 0),
                ]
            )
            #expect(probe.registration?.trackedHandlerCount == 0)
        }
        await fake.expectEveryReplyEndedOnce()
        #expect(weakProbe == nil, "nothing keeps the receiver once it has invalidated its registration")
    }

    @Test
    func asyncHandlerWithoutAReplyIsNotStartedOnceItsRegistrationWasInvalidated() async {
        let fake = FakeConnection()
        weak var weakProbe: RegistrationProbe?
        do {
            let probe = RegistrationProbe()
            weakProbe = probe
            probe.shape = .suspending
            probe.invalidatesBeforeHandling = true
            probe.registration = fake.makeConnection().addReceiver(probe, destination: 0)
            fake.deliver(Messages.Record(value: 1), to: probeName)
            #expect(probe.calls == [])
            #expect(
                fake.events == [
                    .registered(receiver: probeName.rawValue, destination: 0),
                    .dispatched(Messages.Record.name, []),
                    .removed(receiver: probeName.rawValue, destination: 0),
                    .returned(Messages.Record.name),
                    .receiverReleased(receiver: probeName.rawValue, destination: 0),
                ]
            )
            #expect(probe.registration?.trackedHandlerCount == 0)
        }
        await fake.expectEveryReplyEndedOnce()
        #expect(weakProbe == nil, "nothing keeps the receiver once it has invalidated its registration")
    }

    // A plain handler cannot be cancelled, so the message being dispatched still reaches it.
    @Test
    func plainHandlerStillRunsOnceItsRegistrationWasInvalidated() async {
        let fake = FakeConnection()
        do {
            let probe = RegistrationProbe()
            probe.invalidatesBeforeHandling = true
            probe.registration = fake.makeConnection().addReceiver(probe, destination: 0)
            let replyID = fake.deliver(Messages.Echo(value: 7), to: probeName)
            #expect(probe.calls == ["echo 7"])
            #expect(
                fake.events == [
                    .registered(receiver: probeName.rawValue, destination: 0),
                    .dispatched(Messages.Echo.name, .asynchronousReply, replyID: replyID),
                    .removed(receiver: probeName.rawValue, destination: 0),
                    .reply(Messages.Echo.self, 7, replyID: replyID),
                    .claimed(replyID: replyID),
                    .returned(Messages.Echo.name),
                    .receiverReleased(receiver: probeName.rawValue, destination: 0),
                ]
            )
        }
        await fake.expectEveryReplyEndedOnce()
    }

    @Test
    func registrationTracksNoHandlerOnceItsHandlersHaveReturned() async {
        let fake = FakeConnection()
        do {
            let probe = RegistrationProbe()
            let registration = fake.makeConnection().addReceiver(probe, destination: 0)

            probe.shape = .nonSuspending
            var suspended: [UInt32] = []
            for value in UInt32(0)..<100 {
                let replyID = fake.deliver(Messages.Echo(value: value), to: probeName)
                let inline: [FakeEvent] = [
                    .reply(Messages.Echo.self, value, replyID: replyID),
                    .claimed(replyID: replyID),
                    .returned(Messages.Echo.name),
                ]
                if fake.events.suffix(3) != inline {
                    suspended.append(value)
                }
            }
            #expect(suspended == [], "each handler returned before its dispatch did")
            #expect(registration.trackedHandlerCount == 0)

            probe.shape = .suspending
            for value in UInt32(0)..<100 {
                fake.deliver(Messages.Echo(value: value), to: probeName)
            }
            #expect(registration.trackedHandlerCount == 100)
            await fake.waitUntil { $0.everyReplyEnded }
            #expect(registration.trackedHandlerCount == 0)

            fake.deliver(Messages.WaitUntilCancelled(), to: probeName)
            #expect(registration.trackedHandlerCount == 1)
            registration.invalidate()
            await fake.waitUntil { $0.everyReplyEnded }
            #expect(registration.trackedHandlerCount == 0)
        }
        await fake.expectEveryReplyEndedOnce()
    }

    @Test(arguments: lateMessages, [RegistrationProbe.Shape.plain, .suspending])
    private func messagePostedBeforeTheRegistrationWasRemovedReachesNoHandler(
        _ message: LateMessage,
        _ shape: RegistrationProbe.Shape
    ) async {
        let fake = FakeConnection()
        weak var weakProbe: RegistrationProbe?
        do {
            let probe = RegistrationProbe()
            weakProbe = probe
            probe.shape = shape
            let registration = fake.makeConnection().addReceiver(probe, destination: 0)
            let posted = fake.post(message.name, body: message.body, to: probeName, flags: message.flags)
            registration.invalidate()
            let replyID = fake.run(posted)
            #expect(probe.calls == [])
            var expected: [FakeEvent] = [
                .registered(receiver: probeName.rawValue, destination: 0),
                .removed(receiver: probeName.rawValue, destination: 0),
                .dispatched(message.name, message.flags, replyID: replyID),
                .returned(message.name),
            ]
            if replyID != 0 {
                expected.append(.cancel(message.flags, replyID: replyID, by: .cxx))
            }
            expected.append(.receiverReleased(receiver: probeName.rawValue, destination: 0))
            #expect(fake.events == expected)
        }
        await fake.expectEveryReplyEndedOnce()
        #expect(weakProbe == nil, "the posted message let go of the receiver once it had run")
    }

    @Test
    func messageDispatchedWhileTheRegistrationIsBeingRemovedReachesNoHandler() async {
        let fake = FakeConnection()
        do {
            let probe = RegistrationProbe()
            let registration = fake.makeConnection().addReceiver(probe, destination: 0)
            let posted = fake.post(Messages.Echo.name, body: encoded(Messages.Echo(value: 1)), to: probeName, flags: .asynchronousReply)
            fake.whileRemoving { fake.run(posted) }
            registration.invalidate()
            #expect(probe.calls == [])
            #expect(
                fake.events == [
                    .registered(receiver: probeName.rawValue, destination: 0),
                    .removed(receiver: probeName.rawValue, destination: 0),
                    .dispatched(Messages.Echo.name, .asynchronousReply, replyID: posted.replyID),
                    .returned(Messages.Echo.name),
                    .cancel(Messages.Echo.self, replyID: posted.replyID, by: .cxx),
                    .receiverReleased(receiver: probeName.rawValue, destination: 0),
                ]
            )
        }
        await fake.expectEveryReplyEndedOnce()
    }

    @Test
    func mainThreadReceiverInvalidatedFromAnotherThreadIsDeinitializedOnTheMainThread() async {
        let fake = FakeConnection()
        let deinitThread = DeinitThread()
        do {
            let registration = fake.makeConnection().addReceiver(DeinitThreadProbe(deinitThread), destination: 0)
            await Task.detached { registration.invalidate() }.value
        }
        await pollUntil { deinitThread.wasMainThread.withLock { $0 } != nil }
        #expect(deinitThread.wasMainThread.withLock { $0 } == true)
        await fake.expectEveryReplyEndedOnce()
    }

    // Otherwise a cancelled handler on a work queue could end before the transport had released its receiver, in no fixed order.
    @Test
    func invalidatingLetsGoOfTheReceiverBeforeItCancelsItsHandlers() async {
        let fake = FakeConnection()
        do {
            let probe = CancelOrderProbe(fake: fake)
            let registration = fake.makeConnection().addReceiver(probe, destination: 0)
            fake.deliver(Messages.Record(value: 1), to: CancelOrderProbe.receiverName)
            #expect(fake.unreleasedReceiverCount == 1)
            registration.invalidate()
            #expect(probe.unreleasedReceiverCountWhenCancelled.withLock { $0 } == 0)
        }
        await fake.expectEveryReplyEndedOnce()
    }

    // In a child process, so that the trap ends that process instead of the run. Registering checks no executor, and the
    // last case differs from the second only in its executor, so that only entering the actor can trap in the second.
    @Test
    func actorWhoseExecutorIsNotItsQueueRegistersAndTrapsOnItsFirstMessage() async {
        await #expect(processExitsWith: .success) {
            await MainActor.run {
                _ = FakeConnection().makeConnection().addReceiver(ExecutorOverridingReceiver(runsOnItsQueue: false), destination: 0)
            }
        }
        await #expect(processExitsWith: .failure) {
            await MainActor.run {
                let fake = FakeConnection()
                let registration = fake.makeConnection().addReceiver(ExecutorOverridingReceiver(runsOnItsQueue: false), destination: 0)
                fake.deliver(IPCMessageName(rawValue: .max), body: [], to: ExecutorOverridingReceiver.receiverName, flags: [])
                registration.invalidate()
            }
        }
        await #expect(processExitsWith: .success) {
            await MainActor.run {
                let fake = FakeConnection()
                let registration = fake.makeConnection().addReceiver(ExecutorOverridingReceiver(runsOnItsQueue: true), destination: 0)
                fake.deliver(IPCMessageName(rawValue: .max), body: [], to: ExecutorOverridingReceiver.receiverName, flags: [])
                registration.invalidate()
            }
        }
    }

    // As above; entering the actor checks, in every build, that the message was dispatched on its queue.
    @Test
    func workQueueReceiversMessageDispatchedOffItsQueueTraps() async {
        await #expect(processExitsWith: .failure) {
            let fake = FakeConnection()
            let registration = await MainActor.run {
                fake.makeConnection().addReceiver(SwiftIPCWorkQueueTester(queue: IPCWorkQueue(name: "OffItsQueue")), destination: 0)
            }
            let posted = fake.post(
                SwiftIPCWorkQueueTesterMessages.Record.name,
                body: encoded(SwiftIPCWorkQueueTesterMessages.Record(value: 1)),
                to: SwiftIPCWorkQueueTester<FakeTransport>.receiverName,
                flags: []
            )
            fake.runOffItsQueue(posted)
            registration.invalidate()
        }
    }

    // As above; MainActor.assumeIsolated checks the thread in every build. A work queue's thread is one that is not main.
    @Test
    func mainThreadReceiversMessageDispatchedOffTheMainThreadTraps() async {
        await #expect(processExitsWith: .failure) {
            let fake = FakeConnection()
            let registration = await MainActor.run {
                fake.makeConnection().addReceiver(SwiftIPCTester(), destination: 0)
            }
            let posted = fake.post(
                SwiftIPCTesterMessages.Record.name,
                body: encoded(SwiftIPCTesterMessages.Record(value: 1)),
                to: SwiftIPCTester<FakeTransport>.receiverName,
                flags: []
            )
            let queue = IPCWorkQueue(name: "OffTheMainThread")
            let fakeQueue = FakeWorkQueue.of(queue)
            withExtendedLifetime(queue) {
                fakeQueue.runAndWait {
                    fake.runOffItsQueue(posted)
                }
            }
            registration.invalidate()
        }
    }

    // As above. The two cases differ only in whether each read gives the same queue, so that only its identity can trap.
    @Test
    func actorWhoseQueueIsAnotherObjectOnEachReadTrapsWhenItIsRegistered() async {
        await #expect(processExitsWith: .success) {
            await MainActor.run {
                _ = FakeConnection().makeConnection().addReceiver(QueueSwappingReceiver(swapsItsQueue: false), destination: 0)
            }
        }
        await #expect(processExitsWith: .failure) {
            await MainActor.run {
                _ = FakeConnection().makeConnection().addReceiver(QueueSwappingReceiver(swapsItsQueue: true), destination: 0)
            }
        }
    }
}

// An actor can override the executor that IPCActorReceiver gives it.
private actor ExecutorOverridingReceiver: IPCActorReceiver {
    static var receiverName: IPCReceiverName { IPCReceiverName(rawValue: 205) }

    nonisolated let queue = IPCWorkQueue(name: "ExecutorOverridingReceiver")
    private nonisolated let otherQueue = IPCWorkQueue(name: "ExecutorOverridingReceiver.other")
    private nonisolated let runsOnItsQueue: Bool

    init(runsOnItsQueue: Bool) {
        self.runsOnItsQueue = runsOnItsQueue
    }

    nonisolated var unownedExecutor: UnownedSerialExecutor {
        // The actor keeps both queues for its whole life, so the unowned reference never outlives either.
        unsafe (runsOnItsQueue ? queue : otherQueue).asUnownedSerialExecutor()
    }

    func didReceive(_ message: inout IPCIncomingMessage<FakeTransport>) {
        message.unknownMessage()
    }
}

// Its `queue` can be another object on each read, as one made on each read is; it keeps both, so no executor is left dangling.
private actor QueueSwappingReceiver: IPCActorReceiver {
    static var receiverName: IPCReceiverName { IPCReceiverName(rawValue: 208) }

    private nonisolated let firstQueue = IPCWorkQueue(name: "QueueSwappingReceiver.first")
    private nonisolated let secondQueue = IPCWorkQueue(name: "QueueSwappingReceiver.second")
    private nonisolated let readCount = Mutex(0)
    private nonisolated let swapsItsQueue: Bool

    init(swapsItsQueue: Bool) {
        self.swapsItsQueue = swapsItsQueue
    }

    nonisolated var queue: IPCWorkQueue<FakeWorkQueueBackend> {
        let isEvenRead = readCount.withLock { count in
            count += 1
            return count.isMultiple(of: 2)
        }
        return swapsItsQueue && isEvenRead ? secondQueue : firstQueue
    }

    func didReceive(_ message: inout IPCIncomingMessage<FakeTransport>) {
        message.unknownMessage()
    }
}

#endif
#endif
