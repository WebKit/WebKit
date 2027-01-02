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

import Testing
#if canImport(TestSwiftIPCRuntimeLibrary)
@testable import TestSwiftIPCRuntimeLibrary
#endif

private typealias Messages = SwiftIPCTesterMessages

private struct ProbedMessage: Sendable, CustomTestStringConvertible {
    let testDescription: String
    let name: IPCMessageName
    let flags: IPCDispatchFlags
    let body: @Sendable (UInt32) -> [UInt8]
    let reply: @Sendable (UInt32, UInt64) -> FakeEvent

    func cancel(replyID: UInt64, by side: FakeSide) -> FakeEvent {
        .cancel(flags, replyID: replyID, by: side)
    }
}

private let probedMessages = [
    ProbedMessage(
        testDescription: "an asynchronous reply",
        name: Messages.Echo.name,
        flags: .asynchronousReply,
        body: { encoded(Messages.Echo(value: $0)) },
        reply: { .reply(Messages.Echo.self, $0, replyID: $1) }
    ),
    ProbedMessage(
        testDescription: "a synchronous reply",
        name: Messages.EchoSync.name,
        flags: .synchronous,
        body: { encoded(Messages.EchoSync(value: $0)) },
        reply: { .reply(Messages.EchoSync.self, $0, replyID: $1) }
    ),
]

// Written as a StaticString, even a one-scalar literal points to its bytes; made through this protocol, it holds the scalar.
private func unicodeScalarLiteral<Literal: ExpressibleByUnicodeScalarLiteral>() -> Literal {
    "é"
}

private let oneScalarReason: StaticString = unicodeScalarLiteral()

// To reach the reply paths that the testers' handlers do not.
private enum ReplyBehavior: Sendable {
    case replyNow
    case replyAfterSuspending
    case cancelNow
    case cancelAfterSuspending
    case failCheckNow
    case failCheckAfterSuspending
    case failCheckWithoutAReason
    case failCheckWithAOneScalarReason
    case deferNow
    case deferAfterSuspending
    case dropClaimedReply
    case sendClaimedReplyTwice
    case sendClaimedReplyAfterCancellingIt
    case claimEchoLatersReply
    case waitUntilCancelled
}

// Both probes share one name, as a test registers only one of them.
private let replyProbeName = IPCReceiverName(rawValue: 202)

@MainActor
private final class MainThreadReplyProbe: IPCMainActorReceiver {
    nonisolated static var receiverName: IPCReceiverName { replyProbeName }

    private let behavior: ReplyBehavior

    init(behavior: ReplyBehavior) {
        self.behavior = behavior
    }

    func didReceive(_ message: inout IPCIncomingMessage<FakeTransport>) {
        handle(&message, as: behavior)
    }
}

private actor WorkQueueReplyProbe: IPCActorReceiver {
    static var receiverName: IPCReceiverName { replyProbeName }

    nonisolated let queue = IPCWorkQueue(name: "WorkQueueReplyProbe")
    private let behavior: ReplyBehavior

    init(behavior: ReplyBehavior) {
        self.behavior = behavior
    }

    func didReceive(_ message: inout IPCIncomingMessage<FakeTransport>) {
        handle(&message, as: behavior)
    }
}

@MainActor
private func addReplyProbe(
    _ kind: ReceiverKind,
    handlingAs behavior: ReplyBehavior,
    to connection: IPCConnection<FakeTransport>
) -> IPCReceiverRegistration<FakeTransport> {
    switch kind {
    case .mainThread: connection.addReceiver(MainThreadReplyProbe(behavior: behavior), destination: 0)
    case .workQueue: connection.addReceiver(WorkQueueReplyProbe(behavior: behavior), destination: 0)
    }
}

// Takes the probe's isolation, so that each async handler starts and resumes in it, as the generated dispatch does.
private func handle(
    _ message: inout IPCIncomingMessage<FakeTransport>,
    as behavior: ReplyBehavior,
    isolation: isolated any Actor = #isolation
) {
    switch message.name {
    case Messages.Echo.name:
        handle(Messages.Echo.self, &message, as: behavior)
    case Messages.EchoSync.name:
        handle(Messages.EchoSync.self, &message, as: behavior)
    default:
        message.unknownMessage()
    }
}

private func handle<M: IPCReplyingMessage>(
    _: M.Type,
    _ message: inout IPCIncomingMessage<FakeTransport>,
    as behavior: ReplyBehavior,
    isolation: isolated any Actor = #isolation
)
where
    M.Reply == UInt32, M.Handler == (UInt32) throws(IPCHandlerError) -> UInt32,
    M.AsyncHandler == (UInt32) async throws(IPCHandlerError) -> UInt32
{
    switch behavior {
    case .replyNow:
        message.handleWithReply(M.self, replyNow)
    case .replyAfterSuspending:
        message.handleWithReply(M.self, replyAfterSuspending)
    case .cancelNow:
        message.handleWithReply(M.self, cancelNow)
    case .cancelAfterSuspending:
        message.handleWithReply(M.self, cancelAfterSuspending)
    case .failCheckNow:
        message.handleWithReply(M.self, failCheckNow)
    case .failCheckAfterSuspending:
        message.handleWithReply(M.self, failCheckAfterSuspending)
    case .failCheckWithoutAReason:
        message.handleWithReply(M.self, failCheckWithoutAReason)
    case .failCheckWithAOneScalarReason:
        message.handleWithReply(M.self, failCheckWithAOneScalarReason)
    case .deferNow:
        message.handleWithReply(M.self, deferNow)
    case .deferAfterSuspending:
        message.handleWithReply(M.self, deferAfterSuspending)
    case .dropClaimedReply:
        _ = message.claimReply(M.self)
    case .sendClaimedReplyTwice:
        let sink = message.claimReply(M.self)
        sink.send(1, as: M.self)
        sink.send(2, as: M.self)
    case .sendClaimedReplyAfterCancellingIt:
        let sink = message.claimReply(M.self)
        sink.cancel()
        sink.send(1, as: M.self)
    case .claimEchoLatersReply:
        _ = message.claimReply(Messages.EchoLater.self)
    case .waitUntilCancelled:
        message.handleWithReply(M.self, waitUntilCancelled)
    }
}

private func replyNow(_ value: UInt32) -> UInt32 {
    value
}

private func replyAfterSuspending(_ value: UInt32) async -> UInt32 {
    await Task.yield()
    return value
}

private func cancelNow(_ value: UInt32) throws(IPCHandlerError) -> UInt32 {
    throw .cancelled
}

private func cancelAfterSuspending(_ value: UInt32) async throws(IPCHandlerError) -> UInt32 {
    await Task.yield()
    throw .cancelled
}

// Each of the two is the line of the check in the function after it.
private let failCheckNowLine: UInt = #line + 2
private func failCheckNow(_ value: UInt32) throws(IPCHandlerError) -> UInt32 {
    try checkMessage("failCheckNow always fails") { false }
    return value
}

private let failCheckAfterSuspendingLine: UInt = #line + 3
private func failCheckAfterSuspending(_ value: UInt32) async throws(IPCHandlerError) -> UInt32 {
    await Task.yield()
    try checkMessage("failCheckAfterSuspending always fails") { false }
    return value
}

private func failCheckWithoutAReason(_ value: UInt32) throws(IPCHandlerError) -> UInt32 {
    try checkMessage { false }
    return value
}

private func failCheckWithAOneScalarReason(_ value: UInt32) throws(IPCHandlerError) -> UInt32 {
    try checkMessage(oneScalarReason) { false }
    return value
}

private func deferNow(_ value: UInt32) throws(IPCHandlerError) -> UInt32 {
    throw .deferred
}

private func deferAfterSuspending(_ value: UInt32) async throws(IPCHandlerError) -> UInt32 {
    await Task.yield()
    throw .deferred
}

private func waitUntilCancelled(_ value: UInt32) async throws(IPCHandlerError) -> UInt32 {
    // Only cancellation ends the sleep early, and the check below sees it.
    try? await Task.sleep(for: .seconds(365 * 24 * 60 * 60))
    if Task.isCancelled {
        throw .cancelled
    }
    return value
}

/// Delivers `message` with the value 1, and returns once its reply has ended and the end-of-test checks have passed.
@MainActor
private func deliver(
    _ message: ProbedMessage,
    handledAs behavior: ReplyBehavior,
    by kind: ReceiverKind
) async -> (fake: FakeConnection, replyID: UInt64) {
    let fake = FakeConnection()
    let replyID: UInt64
    do {
        let registration = addReplyProbe(kind, handlingAs: behavior, to: fake.makeConnection())
        replyID = fake.deliver(message.name, body: message.body(1), to: replyProbeName, flags: message.flags)
        await fake.waitUntil { $0.everyReplyEnded }
        registration.invalidate()
    }
    await fake.expectEveryReplyEndedOnce()
    return (fake, replyID)
}

/// The same, with the events from the message's dispatch to the end of the registration.
@MainActor
private func outcome(
    of message: ProbedMessage,
    handledAs behavior: ReplyBehavior,
    by kind: ReceiverKind
) async -> (replyID: UInt64, events: [FakeEvent]) {
    let (fake, replyID) = await deliver(message, handledAs: behavior, by: kind)
    let events = fake.events.drop { $0 != .dispatched(message.name, message.flags, replyID: replyID) }
    return (replyID, Array(events.prefix { $0 != .removed(receiver: replyProbeName.rawValue, destination: 0) }))
}

@Suite(.timeLimit(.minutes(1)))
@MainActor
struct ReplyTests {
    @Test(arguments: ReceiverKind.allCases, probedMessages)
    private func replyBeforeTheDispatchReturns(_ kind: ReceiverKind, _ message: ProbedMessage) async {
        let (replyID, events) = await outcome(of: message, handledAs: .replyNow, by: kind)
        #expect(
            events == [
                .dispatched(message.name, message.flags, replyID: replyID),
                message.reply(1, replyID),
                .claimed(replyID: replyID),
                .returned(message.name),
            ]
        )
    }

    @Test(arguments: ReceiverKind.allCases, probedMessages)
    private func replyAfterSuspending(_ kind: ReceiverKind, _ message: ProbedMessage) async {
        let (replyID, events) = await outcome(of: message, handledAs: .replyAfterSuspending, by: kind)
        #expect(
            events == [
                .dispatched(message.name, message.flags, replyID: replyID),
                .claimed(replyID: replyID),
                .returned(message.name),
                message.reply(1, replyID),
            ]
        )
    }

    @Test(arguments: ReceiverKind.allCases, probedMessages)
    private func plainHandlerThatThrowsCancelledLeavesTheCancelToTheTransport(_ kind: ReceiverKind, _ message: ProbedMessage) async {
        let (replyID, events) = await outcome(of: message, handledAs: .cancelNow, by: kind)
        #expect(
            events == [
                .dispatched(message.name, message.flags, replyID: replyID),
                .returned(message.name),
                message.cancel(replyID: replyID, by: .cxx),
            ]
        )
    }

    @Test(arguments: ReceiverKind.allCases, probedMessages)
    private func asyncHandlerThatThrowsCancelledCancelsItsClaimedReply(_ kind: ReceiverKind, _ message: ProbedMessage) async {
        let (replyID, events) = await outcome(of: message, handledAs: .cancelAfterSuspending, by: kind)
        #expect(
            events == [
                .dispatched(message.name, message.flags, replyID: replyID),
                .claimed(replyID: replyID),
                .returned(message.name),
                message.cancel(replyID: replyID, by: .swift),
            ]
        )
    }

    @Test(arguments: ReceiverKind.allCases, probedMessages)
    private func plainHandlerThatFailsItsCheckMarksTheMessageInvalidAndLeavesTheCancelToTheTransport(
        _ kind: ReceiverKind,
        _ message: ProbedMessage
    ) async {
        let (replyID, events) = await outcome(of: message, handledAs: .failCheckNow, by: kind)
        #expect(
            events == [
                .dispatched(message.name, message.flags, replyID: replyID),
                .markedInvalid(message.name, "failCheckNow always fails"),
                .returned(message.name),
                message.cancel(replyID: replyID, by: .cxx),
            ]
        )
    }

    // A reason's edge cases: an empty one, and a one-scalar one, which holds the scalar, not bytes, so a transport reads its text.
    @Test(arguments: ReceiverKind.allCases, probedMessages)
    private func failedCheckWithAnEmptyOrOneScalarReasonPassesItToTheTransport(_ kind: ReceiverKind, _ message: ProbedMessage) async {
        #expect(!oneScalarReason.hasPointerRepresentation, "the probe's one-scalar reason is stored as the scalar")
        for (behavior, reason) in [(ReplyBehavior.failCheckWithoutAReason, ""), (.failCheckWithAOneScalarReason, "é")] {
            let (replyID, events) = await outcome(of: message, handledAs: behavior, by: kind)
            #expect(
                events == [
                    .dispatched(message.name, message.flags, replyID: replyID),
                    .markedInvalid(message.name, reason),
                    .returned(message.name),
                    message.cancel(replyID: replyID, by: .cxx),
                ]
            )
        }
    }

    @Test(arguments: ReceiverKind.allCases, probedMessages)
    private func lateFailedCheckReportsTheMessageThenCancels(_ kind: ReceiverKind, _ message: ProbedMessage) async {
        let (replyID, events) = await outcome(of: message, handledAs: .failCheckAfterSuspending, by: kind)
        #expect(
            events == [
                .dispatched(message.name, message.flags, replyID: replyID),
                .claimed(replyID: replyID),
                .returned(message.name),
                .reportedInvalid(message.name, "failCheckAfterSuspending always fails"),
                message.cancel(replyID: replyID, by: .swift),
            ]
        )
    }

    // A failed MESSAGE_CHECK is logged with its file, line and function, so the transport gets those of a handler's check.
    @Test(arguments: ReceiverKind.allCases, probedMessages)
    private func failedCheckReachesTheTransportWithWhereItFailed(_ kind: ReceiverKind, _ message: ProbedMessage) async {
        let checks: [(ReplyBehavior, reason: String, function: String, line: UInt)] = [
            (.failCheckNow, "failCheckNow always fails", "failCheckNow(_:)", failCheckNowLine),
            (
                .failCheckAfterSuspending,
                "failCheckAfterSuspending always fails",
                "failCheckAfterSuspending(_:)",
                failCheckAfterSuspendingLine
            ),
        ]
        for (behavior, reason, function, line) in checks {
            let (fake, _) = await deliver(message, handledAs: behavior, by: kind)
            #expect(fake.failedChecks == [FakeFailedCheck(reason: reason, function: function, file: #fileID, line: line)])
        }
    }

    @Test(arguments: ReceiverKind.allCases, probedMessages)
    private func handlerThatFailsNoCheckHandsTheTransportNone(_ kind: ReceiverKind, _ message: ProbedMessage) async {
        let behaviors: [ReplyBehavior] = [
            .replyNow, .replyAfterSuspending, .cancelNow, .cancelAfterSuspending, .deferNow, .deferAfterSuspending,
        ]
        for behavior in behaviors {
            let (fake, _) = await deliver(message, handledAs: behavior, by: kind)
            #expect(fake.failedChecks.isEmpty)
        }
    }

    // A message outside a stream cannot be dispatched again, so deferring it is cancelling it.
    @Test(arguments: ReceiverKind.allCases, probedMessages)
    private func deferredIsCancelledOutsideAStream(_ kind: ReceiverKind, _ message: ProbedMessage) async {
        let (nowID, now) = await outcome(of: message, handledAs: .deferNow, by: kind)
        #expect(
            now == [
                .dispatched(message.name, message.flags, replyID: nowID),
                .returned(message.name),
                message.cancel(replyID: nowID, by: .cxx),
            ]
        )

        let (laterID, later) = await outcome(of: message, handledAs: .deferAfterSuspending, by: kind)
        #expect(
            later == [
                .dispatched(message.name, message.flags, replyID: laterID),
                .claimed(replyID: laterID),
                .returned(message.name),
                message.cancel(replyID: laterID, by: .swift),
            ]
        )
    }

    @Test(arguments: ReceiverKind.allCases, probedMessages)
    private func claimedReplyDroppedUnsentIsCancelled(_ kind: ReceiverKind, _ message: ProbedMessage) async {
        let (replyID, events) = await outcome(of: message, handledAs: .dropClaimedReply, by: kind)
        #expect(
            events == [
                .dispatched(message.name, message.flags, replyID: replyID),
                message.cancel(replyID: replyID, by: .swift),
                .claimed(replyID: replyID),
                .returned(message.name),
            ]
        )
    }

    @Test(arguments: ReceiverKind.allCases, probedMessages)
    private func claimedReplySentTwiceIsSentOnce(_ kind: ReceiverKind, _ message: ProbedMessage) async {
        let (replyID, events) = await outcome(of: message, handledAs: .sendClaimedReplyTwice, by: kind)
        #expect(
            events == [
                .dispatched(message.name, message.flags, replyID: replyID),
                message.reply(1, replyID),
                .claimed(replyID: replyID),
                .returned(message.name),
            ]
        )
    }

    @Test(arguments: ReceiverKind.allCases, probedMessages)
    private func claimedReplySentAfterItWasCancelledStaysCancelled(_ kind: ReceiverKind, _ message: ProbedMessage) async {
        let (replyID, events) = await outcome(of: message, handledAs: .sendClaimedReplyAfterCancellingIt, by: kind)
        #expect(
            events == [
                .dispatched(message.name, message.flags, replyID: replyID),
                message.cancel(replyID: replyID, by: .swift),
                .claimed(replyID: replyID),
                .returned(message.name),
            ]
        )
    }

    // In a child process, so that the trap ends that process instead of the run.
    @Test
    func claimingAReplyTheMessageDoesNotOweTraps() async {
        // Another message's reply, owed the same way.
        await #expect(processExitsWith: .failure) {
            await MainActor.run {
                let fake = FakeConnection()
                let registration = addReplyProbe(.mainThread, handlingAs: .claimEchoLatersReply, to: fake.makeConnection())
                fake.deliver(Messages.Echo(value: 1), to: replyProbeName)
                registration.invalidate()
            }
        }
        // The message's own reply, which it was sent without.
        await #expect(processExitsWith: .failure) {
            await MainActor.run {
                let fake = FakeConnection()
                let registration = addReplyProbe(.mainThread, handlingAs: .dropClaimedReply, to: fake.makeConnection())
                fake.deliver(Messages.Echo(value: 1), to: replyProbeName, flags: [])
                registration.invalidate()
            }
        }
    }

    @Test(arguments: ReceiverKind.allCases)
    func waitUntilCancelledAnswersOnceWhenTheRegistrationIsInvalidated(_ kind: ReceiverKind) async {
        func check<T: Tester>(_: T.Type) async {
            let fake = FakeConnection()
            let replyID: UInt64
            do {
                let registration = T.add(to: fake.makeConnection())
                replyID = fake.deliver(T.WaitUntilCancelled(), to: T.receiverName)
                await yieldForAWhile()
                #expect(!fake.everyReplyEnded, "the handler is still waiting")
                registration.invalidate()
                await fake.waitUntil { $0.everyReplyEnded }
            }
            #expect(fake.events.last == .reply(T.WaitUntilCancelled.self, true, replyID: replyID))
            await fake.expectEveryReplyEndedOnce()
        }
        await check(kind.tester)
    }

    @Test(arguments: ReceiverKind.allCases)
    func waitUntilCancelledPastTheTestersLimitFailsItsCheck(_ kind: ReceiverKind) async {
        func check<T: Tester>(_: T.Type) async {
            let fake = FakeConnection()
            do {
                let registration = T.add(to: fake.makeConnection())
                var waiting: [UInt64] = []
                for _ in 0..<T.waitingHandlerLimit {
                    waiting.append(fake.deliver(T.WaitUntilCancelled(), to: T.receiverName))
                }
                let refusedID = fake.deliver(T.WaitUntilCancelled(), to: T.receiverName)
                #expect(
                    fake.events.suffix(5) == [
                        .dispatched(T.WaitUntilCancelled.name, .asynchronousReply, replyID: refusedID),
                        .reportedInvalid(T.WaitUntilCancelled.name, "WaitUntilCancelled would park more handlers than the tester's limit"),
                        .cancel(T.WaitUntilCancelled.self, replyID: refusedID, by: .swift),
                        .claimed(replyID: refusedID),
                        .returned(T.WaitUntilCancelled.name),
                    ]
                )
                #expect(!fake.everyReplyEnded, "the handlers within the limit still wait")
                registration.invalidate()
                await fake.waitUntil { $0.everyReplyEnded }
                #expect(waiting.allSatisfy { fake.events.contains(.reply(T.WaitUntilCancelled.self, true, replyID: $0)) })
            }
            await fake.expectEveryReplyEndedOnce()
        }
        await check(kind.tester)
    }

    @Test(arguments: ReceiverKind.allCases)
    func synchronousHandlerWaitingUntilCancelledAnswersOnceWhenTheRegistrationIsInvalidated(_ kind: ReceiverKind) async {
        let fake = FakeConnection()
        let requestID: UInt64
        do {
            let registration = addReplyProbe(kind, handlingAs: .waitUntilCancelled, to: fake.makeConnection())
            requestID = fake.deliver(Messages.EchoSync(value: 1), to: replyProbeName)
            await yieldForAWhile()
            #expect(!fake.everyReplyEnded, "the handler is still waiting")
            registration.invalidate()
            await fake.waitUntil { $0.everyReplyEnded }
        }
        #expect(fake.events.last == .cancel(Messages.EchoSync.self, replyID: requestID, by: .swift))
        await fake.expectEveryReplyEndedOnce()
    }

    @Test(arguments: ReceiverKind.allCases)
    func invalidatingTwiceRemovesTheReceiverOnce(_ kind: ReceiverKind) async {
        func check<T: Tester>(_: T.Type) async {
            let fake = FakeConnection()
            do {
                let registration = T.add(to: fake.makeConnection())
                let replyID = fake.deliver(T.WaitUntilCancelled(), to: T.receiverName)
                registration.invalidate()
                registration.invalidate()
                await fake.waitUntil { $0.everyReplyEnded }
                #expect(
                    fake.events.suffix(3) == [
                        .removed(receiver: T.receiverName.rawValue, destination: 0),
                        .receiverReleased(receiver: T.receiverName.rawValue, destination: 0),
                        .reply(T.WaitUntilCancelled.self, true, replyID: replyID),
                    ]
                )
            }
            await fake.expectEveryReplyEndedOnce()
        }
        await check(kind.tester)
    }

    @Test(arguments: ReceiverKind.allCases)
    func droppingTheRegistrationRemovesTheReceiverAndCancelsItsHandlers(_ kind: ReceiverKind) async {
        func check<T: Tester>(_: T.Type) async {
            let fake = FakeConnection()
            weak var weakTester: AnyObject?
            do {
                var (registration, tester): (IPCReceiverRegistration<FakeTransport>?, AnyObject) = T.add(
                    to: fake.makeConnection(),
                    destination: 0
                )
                weakTester = tester
                let replyID = fake.deliver(T.WaitUntilCancelled(), to: T.receiverName)
                #expect(registration != nil)
                registration = nil
                await fake.waitUntil { $0.everyReplyEnded }
                #expect(
                    fake.events.suffix(3) == [
                        .removed(receiver: T.receiverName.rawValue, destination: 0),
                        .receiverReleased(receiver: T.receiverName.rawValue, destination: 0),
                        .reply(T.WaitUntilCancelled.self, true, replyID: replyID),
                    ]
                )
            }
            await fake.expectEveryReplyEndedOnce()
            #expect(weakTester == nil, "nothing keeps the receiver once its registration and handlers are gone")
        }
        await check(kind.tester)
    }

    @Test(arguments: ReceiverKind.allCases)
    func waitingHandlersLetGoOfTheRegistrationsConnectionOnceTheyHaveEnded(_ kind: ReceiverKind) async {
        func check<T: Tester>(_: T.Type) async {
            let fake = FakeConnection()
            do {
                let connection = fake.makeConnection()
                let registration = T.add(to: connection)
                fake.deliver(T.EchoLater(value: 1), to: T.receiverName)
                fake.deliver(T.WaitUntilCancelled(), to: T.receiverName)
                fake.deliver(T.FailCheckLater(value: 2), to: T.receiverName)
                fake.deliver(T.Echo(value: 3), to: T.receiverName)
                #expect(!fake.everyReplyEnded, "WaitUntilCancelled still waits")
                #expect(fake.heldTransportCount == 1, "the connection is still held")
                registration.invalidate()
            }
            await fake.expectEveryReplyEndedOnce()
        }
        await check(kind.tester)
    }
}

#endif
#endif
