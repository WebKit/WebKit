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

private typealias Messages = SwiftIPCTesterMessages

private actor WorkQueueTeardownProbe: IPCActorReceiver {
    enum Shape: Sendable {
        case plain
        case suspending
        // Echo's plain handler opens `entered` and blocks the queue's thread until `release` is opened.
        case blocking
    }

    static var receiverName: IPCReceiverName { IPCReceiverName(rawValue: 204) }

    nonisolated let queue = IPCWorkQueue(name: "WorkQueueTeardownProbe")
    nonisolated let calls = CallLog()
    nonisolated let registration = Mutex<IPCReceiverRegistration<FakeTransport>?>(nil)
    nonisolated let entered = FakeGate()
    nonisolated let release = FakeGate()
    // Tells whether a handler starts during its dispatch: the queue may otherwise start a late handler before the test looks.
    private nonisolated let fake: FakeConnection
    private let shape: Shape
    private let invalidatesFirst: Bool
    private let invalidatesBeforeHandling: Bool
    // didReceive opens `entered` and blocks the queue's thread until `release` is opened, before it picks a handler.
    private let waitsBeforeHandling: Bool

    init(
        fake: FakeConnection,
        shape: Shape = .plain,
        invalidatesFirst: Bool = false,
        invalidatesBeforeHandling: Bool = false,
        waitsBeforeHandling: Bool = false
    ) {
        self.fake = fake
        self.shape = shape
        self.invalidatesFirst = invalidatesFirst
        self.invalidatesBeforeHandling = invalidatesBeforeHandling
        self.waitsBeforeHandling = waitsBeforeHandling
    }

    func didReceive(_ message: inout IPCIncomingMessage<FakeTransport>) {
        if invalidatesBeforeHandling {
            registration.withLock { $0 }?.invalidate()
        }
        if waitsBeforeHandling {
            entered.open()
            release.wait()
        }
        switch (message.name, shape) {
        case (Messages.Echo.name, .plain):
            message.handleWithReply(Messages.Echo.self, echo)
        case (Messages.Echo.name, .suspending):
            message.handleWithReply(Messages.Echo.self, echoAfterSuspending)
        case (Messages.Echo.name, .blocking):
            message.handleWithReply(Messages.Echo.self, echoBlocking)
        case (Messages.EchoSync.name, .suspending):
            message.handleWithReply(Messages.EchoSync.self, echoAfterSuspending)
        case (Messages.EchoSync.name, _):
            message.handleWithReply(Messages.EchoSync.self, echo)
        case (Messages.Record.name, .suspending):
            message.handle(Messages.Record.self, recordAfterSuspending)
        case (Messages.Record.name, _):
            message.handle(Messages.Record.self, record)
        case (Messages.WaitUntilCancelled.name, _):
            message.handleWithReply(Messages.WaitUntilCancelled.self, waitUntilCancelled)
        default:
            message.unknownMessage()
        }
    }

    // Marks a call made off the queue's thread, which no test expects.
    private func note(_ call: String) {
        calls.append(FakeWorkQueue.of(queue).isCurrent ? call : "\(call) off the queue")
    }

    // Every handler begins during its dispatch, so this marks one that does not.
    private func begin(_ call: String) {
        note(fake.isDispatching ? call : "\(call) after its dispatch")
        if invalidatesFirst {
            registration.withLock { $0 }?.invalidate()
        }
    }

    func echo(_ value: UInt32) -> UInt32 {
        begin("echo \(value)")
        return value
    }

    func echoAfterSuspending(_ value: UInt32) async -> UInt32 {
        begin("echo \(value) starts")
        await Task.yield()
        note("echo \(value) resumes")
        return value
    }

    func echoBlocking(_ value: UInt32) -> UInt32 {
        begin("echo \(value) blocks")
        entered.open()
        release.wait()
        return value
    }

    func record(_ value: UInt32) {
        begin("record \(value)")
    }

    func recordAfterSuspending(_ value: UInt32) async {
        begin("record \(value) starts")
        await Task.yield()
        note("record \(value) resumes")
    }

    func waitUntilCancelled() async -> Bool {
        begin("wait starts")
        // Only cancellation ends the sleep early, and the check below sees it.
        try? await Task.sleep(for: .seconds(365 * 24 * 60 * 60))
        note("wait ends")
        return Task.isCancelled
    }
}

private let probeName = WorkQueueTeardownProbe.receiverName

private enum Teardown: CaseIterable, Sendable {
    case invalidate
    case drop
}

@Suite(.timeLimit(.minutes(1)))
@MainActor
struct TeardownTests {
    @Test(arguments: Teardown.allCases)
    private func endingTheRegistrationCancelsEachWaitingHandlerOnceAndReleasesTheReceiverAndItsQueue(_ teardown: Teardown) async {
        let fake = FakeConnection()
        weak var weakTester: SwiftIPCWorkQueueTester<FakeTransport>?
        var queue: FakeWorkQueue?
        do {
            let tester = SwiftIPCWorkQueueTester<FakeTransport>(queue: IPCWorkQueue(name: "TeardownTests"))
            weakTester = tester
            queue = FakeWorkQueue.of(tester.queue)
            var registration: IPCReceiverRegistration<FakeTransport>? = fake.makeConnection().addReceiver(tester, destination: 0)
            let first = fake.deliver(
                SwiftIPCWorkQueueTesterMessages.WaitUntilCancelled(),
                to: SwiftIPCWorkQueueTester<FakeTransport>.receiverName
            )
            let second = fake.deliver(
                SwiftIPCWorkQueueTesterMessages.WaitUntilCancelled(),
                to: SwiftIPCWorkQueueTester<FakeTransport>.receiverName
            )
            #expect(registration?.trackedHandlerCount == 2)
            switch teardown {
            case .invalidate: registration?.invalidate()
            case .drop: registration = nil
            }
            await fake.waitUntil { $0.everyReplyEnded }
            #expect(fake.events.contains(.reply(SwiftIPCWorkQueueTesterMessages.WaitUntilCancelled.self, true, replyID: first)))
            #expect(fake.events.contains(.reply(SwiftIPCWorkQueueTesterMessages.WaitUntilCancelled.self, true, replyID: second)))
        }
        await fake.expectEveryReplyEndedOnce()
        #expect(weakTester == nil, "nothing keeps the receiver once its registration and handlers are gone")
        #expect(queue?.isReleased == true, "nothing keeps the receiver's queue")
    }

    @Test
    func invalidatingFromAnotherThreadWhileTheQueueIsBusyCancelsWaitingHandlersAndDropsMessagesBehindIt() async {
        let fake = FakeConnection()
        weak var weakProbe: WorkQueueTeardownProbe?
        do {
            let probe = WorkQueueTeardownProbe(fake: fake, shape: .blocking)
            weakProbe = probe
            let registration = fake.makeConnection().addReceiver(probe, destination: 0)
            let waitID = fake.deliver(Messages.WaitUntilCancelled(), to: probeName)

            let busy = fake.post(Messages.Echo.name, body: encoded(Messages.Echo(value: 1)), to: probeName, flags: .asynchronousReply)
            fake.runLater(busy)
            probe.entered.wait()
            let behind = fake.post(Messages.Record.name, body: encoded(Messages.Record(value: 2)), to: probeName, flags: [])
            fake.runLater(behind)

            // On the main thread, while the queue's thread is inside the plain handler and the Record waits behind it.
            registration.invalidate()
            probe.release.open()

            await fake.waitUntil { $0.everyReplyEnded && $0.unreleasedReceiverCount == 0 }
            #expect(probe.calls.all == ["wait starts", "echo 1 blocks", "wait ends"])
            #expect(
                fake.events == [
                    .registered(receiver: probeName.rawValue, destination: 0),
                    .dispatched(Messages.WaitUntilCancelled.name, .asynchronousReply, replyID: waitID),
                    .claimed(replyID: waitID),
                    .returned(Messages.WaitUntilCancelled.name),
                    .dispatched(Messages.Echo.name, .asynchronousReply, replyID: busy.replyID),
                    .removed(receiver: probeName.rawValue, destination: 0),
                    .reply(Messages.Echo.self, 1, replyID: busy.replyID),
                    .claimed(replyID: busy.replyID),
                    .returned(Messages.Echo.name),
                    .dispatched(Messages.Record.name, []),
                    .returned(Messages.Record.name),
                    .receiverReleased(receiver: probeName.rawValue, destination: 0),
                    .reply(Messages.WaitUntilCancelled.self, true, replyID: waitID),
                ]
            )
        }
        await fake.expectEveryReplyEndedOnce()
        #expect(weakProbe == nil, "nothing keeps the receiver once its handlers and posted messages are done")
    }

    @Test(arguments: lateMessages, [WorkQueueTeardownProbe.Shape.plain, .suspending])
    private func messagePostedBeforeTheRegistrationWasRemovedReachesNoHandler(
        _ message: LateMessage,
        _ shape: WorkQueueTeardownProbe.Shape
    ) async {
        let fake = FakeConnection()
        weak var weakProbe: WorkQueueTeardownProbe?
        do {
            let probe = WorkQueueTeardownProbe(fake: fake, shape: shape)
            weakProbe = probe
            let registration = fake.makeConnection().addReceiver(probe, destination: 0)
            let posted = fake.post(message.name, body: message.body, to: probeName, flags: message.flags)
            registration.invalidate()
            let replyID = fake.run(posted)
            #expect(probe.calls.all == [])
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
    func messageDispatchedOnTheQueueWhileTheRegistrationIsBeingRemovedReachesNoHandler() async {
        let fake = FakeConnection()
        do {
            let probe = WorkQueueTeardownProbe(fake: fake)
            let registration = fake.makeConnection().addReceiver(probe, destination: 0)
            let posted = fake.post(Messages.Echo.name, body: encoded(Messages.Echo(value: 1)), to: probeName, flags: .asynchronousReply)
            fake.whileRemoving { fake.run(posted) }
            registration.invalidate()
            #expect(probe.calls.all == [])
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
    func plainHandlerThatInvalidatesItsRegistrationOnTheQueueStillReplies() async {
        let fake = FakeConnection()
        weak var weakProbe: WorkQueueTeardownProbe?
        do {
            let probe = WorkQueueTeardownProbe(fake: fake, invalidatesFirst: true)
            weakProbe = probe
            probe.registration.withLock { $0 = fake.makeConnection().addReceiver(probe, destination: 0) }
            let replyID = fake.deliver(Messages.Echo(value: 7), to: probeName)
            #expect(probe.calls.all == ["echo 7"])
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
    func asyncHandlerThatInvalidatesItsRegistrationOnTheQueueBeforeSuspendingIsCancelled() async {
        let fake = FakeConnection()
        weak var weakProbe: WorkQueueTeardownProbe?
        do {
            let probe = WorkQueueTeardownProbe(fake: fake, invalidatesFirst: true)
            weakProbe = probe
            probe.registration.withLock { $0 = fake.makeConnection().addReceiver(probe, destination: 0) }
            let replyID = fake.deliver(Messages.WaitUntilCancelled(), to: probeName)
            await fake.waitUntil { $0.everyReplyEnded }
            #expect(probe.calls.all == ["wait starts", "wait ends"])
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
            // The handler's task is forgotten only after it has sent its reply, on the queue's thread.
            await fake.waitUntil { _ in probe.registration.withLock { $0 }?.trackedHandlerCount == 0 }
        }
        await fake.expectEveryReplyEndedOnce()
        #expect(weakProbe == nil, "nothing keeps the receiver once its handler has ended")
    }

    @Test
    func asyncHandlerIsNotStartedOnTheQueueOnceItsRegistrationWasInvalidated() async {
        let fake = FakeConnection()
        weak var weakProbe: WorkQueueTeardownProbe?
        do {
            let probe = WorkQueueTeardownProbe(fake: fake, invalidatesBeforeHandling: true)
            weakProbe = probe
            probe.registration.withLock { $0 = fake.makeConnection().addReceiver(probe, destination: 0) }
            let replyID = fake.deliver(Messages.WaitUntilCancelled(), to: probeName)
            #expect(probe.calls.all == [])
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
            #expect(probe.registration.withLock { $0 }?.trackedHandlerCount == 0)
        }
        await fake.expectEveryReplyEndedOnce()
        #expect(weakProbe == nil, "nothing keeps the receiver once it has invalidated its registration")
    }

    @Test
    func asyncHandlerIsNotStartedWhenAnotherThreadInvalidatesTheRegistrationDuringItsDispatch() async {
        let fake = FakeConnection()
        weak var weakProbe: WorkQueueTeardownProbe?
        do {
            let probe = WorkQueueTeardownProbe(fake: fake, waitsBeforeHandling: true)
            weakProbe = probe
            let registration = fake.makeConnection().addReceiver(probe, destination: 0)
            let body = encoded(Messages.WaitUntilCancelled())
            let posted = fake.post(Messages.WaitUntilCancelled.name, body: body, to: probeName, flags: .asynchronousReply)
            fake.runLater(posted)
            probe.entered.wait()

            // On the main thread, while the queue's thread is inside didReceive and has not reached its handler.
            registration.invalidate()
            probe.release.open()

            await fake.waitUntil { $0.everyReplyEnded && $0.unreleasedReceiverCount == 0 }
            #expect(probe.calls.all == [])
            #expect(
                fake.events == [
                    .registered(receiver: probeName.rawValue, destination: 0),
                    .dispatched(Messages.WaitUntilCancelled.name, .asynchronousReply, replyID: posted.replyID),
                    .removed(receiver: probeName.rawValue, destination: 0),
                    .cancel(Messages.WaitUntilCancelled.self, replyID: posted.replyID, by: .swift),
                    .claimed(replyID: posted.replyID),
                    .returned(Messages.WaitUntilCancelled.name),
                    .receiverReleased(receiver: probeName.rawValue, destination: 0),
                ]
            )
            #expect(registration.trackedHandlerCount == 0)
        }
        await fake.expectEveryReplyEndedOnce()
        #expect(weakProbe == nil, "nothing keeps the receiver once its registration was invalidated")
    }

    @Test
    func asyncHandlerWithoutAReplyStartsInsideTheDispatchAndResumesOnTheQueue() async {
        let fake = FakeConnection()
        do {
            let probe = WorkQueueTeardownProbe(fake: fake, shape: .suspending)
            let registration = fake.makeConnection().addReceiver(probe, destination: 0)
            fake.deliver(Messages.Record(value: 1), to: probeName)
            #expect(probe.calls.all.first == "record 1 starts")
            #expect(fake.events.suffix(2) == [.dispatched(Messages.Record.name, []), .returned(Messages.Record.name)])
            await fake.waitUntil { _ in registration.trackedHandlerCount == 0 }
            #expect(probe.calls.all == ["record 1 starts", "record 1 resumes"])
            registration.invalidate()
        }
        await fake.expectEveryReplyEndedOnce()
    }
}

#endif
#endif
