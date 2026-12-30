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

private struct RefusedMessage: Sendable, CustomTestStringConvertible {
    let testDescription: String
    let message: TesterMessage
    // Both testers' messages take the same arguments, so one tester's encoding is the other's.
    let body: [UInt8]
    let flags: IPCDispatchFlags
    let reason: String

    // Record has a side effect, so a refused Record is followed by TakeRecorded to show that its handler did not run.
    var isRecord: Bool {
        message == .record
    }
}

private let flagMismatchReason = "the reply flags do not match the message's reply type"
private let undecodableReason = "the message could not be decoded"
private let unknownReason = "the receiver has no handler for this message"
private let disabledReason = "the message is disabled by its EnabledBy preference"

// A Second point's encoding with the one byte where it differs from a First point's set to 2, which SwiftIPCTestKind
// has no case for.
private let shiftPointOfKindTwo: [UInt8] = {
    func encodedPoint(of kind: IPCTypes.SwiftIPCTestKind) -> [UInt8] {
        encoded(Messages.ShiftPoint(point: IPCTypes.SwiftIPCTestPoint(x: 1, y: 2, label: .none, kind: kind)))
    }
    let first = encodedPoint(of: .first)
    var second = encodedPoint(of: .second)
    let kindOffsets = second.indices.filter { second[$0] != first[$0] }
    precondition(kindOffsets.count == 1, "a SwiftIPCTestKind is one byte")
    second[kindOffsets[0]] = 2
    return second
}()

private let flagMismatches = [
    RefusedMessage(
        testDescription: "a message with no reply sent with a reply ID",
        message: .record,
        body: encoded(Messages.Record(value: 1)),
        flags: .asynchronousReply,
        reason: flagMismatchReason
    ),
    RefusedMessage(
        testDescription: "a message with no reply sent synchronously",
        message: .record,
        body: encoded(Messages.Record(value: 1)),
        flags: .synchronous,
        reason: flagMismatchReason
    ),
    RefusedMessage(
        testDescription: "an asynchronous-reply message sent with no reply ID",
        message: .echo,
        body: encoded(Messages.Echo(value: 1)),
        flags: [],
        reason: flagMismatchReason
    ),
    RefusedMessage(
        testDescription: "an asynchronous-reply message sent synchronously",
        message: .echo,
        body: encoded(Messages.Echo(value: 1)),
        flags: .synchronous,
        reason: flagMismatchReason
    ),
    RefusedMessage(
        testDescription: "an asynchronous-reply message with an async handler sent synchronously",
        message: .echoLater,
        body: encoded(Messages.EchoLater(value: 1)),
        flags: .synchronous,
        reason: flagMismatchReason
    ),
    RefusedMessage(
        testDescription: "a synchronous message sent with a reply ID",
        message: .echoSync,
        body: encoded(Messages.EchoSync(value: 1)),
        flags: .asynchronousReply,
        reason: flagMismatchReason
    ),
    RefusedMessage(
        testDescription: "a synchronous message sent with no reply ID",
        message: .echoSync,
        body: encoded(Messages.EchoSync(value: 1)),
        flags: [],
        reason: flagMismatchReason
    ),
    RefusedMessage(
        testDescription: "a message sent both synchronously and with a reply ID",
        message: .echo,
        body: encoded(Messages.Echo(value: 1)),
        flags: [.synchronous, .asynchronousReply],
        reason: flagMismatchReason
    ),
]

private let undecodableMessages = [
    RefusedMessage(
        testDescription: "a Record two bytes long",
        message: .record,
        body: [1, 0],
        flags: [],
        reason: undecodableReason
    ),
    RefusedMessage(
        testDescription: "an Echo with no body",
        message: .echo,
        body: [],
        flags: .asynchronousReply,
        reason: undecodableReason
    ),
    RefusedMessage(
        testDescription: "an EchoLater three bytes long",
        message: .echoLater,
        body: [1, 0, 0],
        flags: .asynchronousReply,
        reason: undecodableReason
    ),
    RefusedMessage(
        testDescription: "an EchoSync one byte long",
        message: .echoSync,
        body: [1],
        flags: .synchronous,
        reason: undecodableReason
    ),
    RefusedMessage(
        testDescription: "a ShiftPoint whose kind is 2",
        message: .shiftPoint,
        body: shiftPointOfKindTwo,
        flags: .asynchronousReply,
        reason: undecodableReason
    ),
]

private let unknownMessages = [
    RefusedMessage(
        testDescription: "an unknown message with no reply",
        message: .unknown,
        body: [],
        flags: [],
        reason: unknownReason
    ),
    RefusedMessage(
        testDescription: "an unknown message with a reply ID",
        message: .unknown,
        body: [],
        flags: .asynchronousReply,
        reason: unknownReason
    ),
    RefusedMessage(
        testDescription: "an unknown synchronous message",
        message: .unknown,
        body: [],
        flags: .synchronous,
        reason: unknownReason
    ),
]

// The handler shapes, of which each tester has only some.
private enum Shape: Sendable {
    case plainWithConnection
    case async
    case asyncWithConnection
    case plainWithConnectionThatFails
    // Fails its check after suspending.
    case asyncWithConnectionThatFails
    // Record only: waits until cancelled.
    case asyncUntilCancelled
    case asyncWithConnectionUntilCancelled
}

// Both probes share one name, as a test registers only one of them.
private let shapeProbeName = IPCReceiverName(rawValue: 200)

private final class ShapeProbeState: Sendable {
    let shape: Mutex<Shape>
    let calls = CallLog()
    private let connections = Mutex<[IPCConnection<FakeTransport>]>([])

    init(shape: Shape) {
        self.shape = Mutex(shape)
    }

    func note(_ connection: IPCConnection<FakeTransport>) {
        connections.withLock { $0.append(connection) }
    }

    func takeConnections() -> [IPCConnection<FakeTransport>] {
        connections.withLock { connections in
            defer { connections.removeAll() }
            return connections
        }
    }
}

private protocol ShapeProbe: AnyObject, Sendable {
    var state: ShapeProbeState { get }
}

extension ShapeProbe {
    private var calls: CallLog {
        state.calls
    }

    // Takes the probe's isolation, so that each async handler starts and resumes in it, as the generated dispatch does.
    func receive(_ message: inout IPCIncomingMessage<FakeTransport>, isolation: isolated any Actor = #isolation) {
        switch (message.name, state.shape.withLock { $0 }) {
        case (Messages.Record.name, .plainWithConnection):
            message.handle(Messages.Record.self, Messages.Record.bind(recordWithConnection, to: message.connection))
        case (Messages.Record.name, .async):
            message.handle(Messages.Record.self, recordLater)
        case (Messages.Record.name, .asyncWithConnection):
            message.handle(Messages.Record.self, Messages.Record.bind(recordLaterWithConnection, to: message.connection))
        case (Messages.Record.name, .plainWithConnectionThatFails):
            message.handle(Messages.Record.self, Messages.Record.bind(recordWithConnectionThatFails, to: message.connection))
        case (Messages.Record.name, .asyncWithConnectionThatFails):
            message.handle(Messages.Record.self, Messages.Record.bind(recordLaterWithConnectionThatFails, to: message.connection))
        case (Messages.Record.name, .asyncUntilCancelled):
            message.handle(Messages.Record.self, recordUntilCancelled)
        case (Messages.Record.name, .asyncWithConnectionUntilCancelled):
            message.handle(Messages.Record.self, Messages.Record.bind(recordWithConnectionUntilCancelled, to: message.connection))
        case (Messages.Echo.name, .plainWithConnection):
            message.handleWithReply(Messages.Echo.self, Messages.Echo.bind(echoWithConnection, to: message.connection))
        case (Messages.Echo.name, .async):
            message.handleWithReply(Messages.Echo.self, echoLater)
        case (Messages.Echo.name, .asyncWithConnection):
            message.handleWithReply(Messages.Echo.self, Messages.Echo.bind(echoLaterWithConnection, to: message.connection))
        case (Messages.Echo.name, .plainWithConnectionThatFails):
            message.handleWithReply(Messages.Echo.self, Messages.Echo.bind(echoWithConnectionThatFails, to: message.connection))
        case (Messages.Echo.name, .asyncWithConnectionThatFails):
            message.handleWithReply(Messages.Echo.self, Messages.Echo.bind(echoLaterWithConnectionThatFails, to: message.connection))
        case (Messages.FailCheck.name, _):
            message.handle(Messages.FailCheck.self, failCheckLater)
        default:
            message.unknownMessage()
        }
    }

    func recordWithConnection(_ connection: IPCConnection<FakeTransport>, _ value: UInt32) {
        state.note(connection)
        calls.append("record \(value) with the connection")
    }

    func recordLater(_ value: UInt32) async {
        calls.append("record \(value) starts")
        await Task.yield()
        calls.append("record \(value) resumes")
    }

    func recordLaterWithConnection(_ connection: IPCConnection<FakeTransport>, _ value: UInt32) async {
        state.note(connection)
        calls.append("record \(value) with the connection starts")
        await Task.yield()
        calls.append("record \(value) with the connection resumes")
    }

    func recordWithConnectionThatFails(_ connection: IPCConnection<FakeTransport>, _ value: UInt32) throws(IPCHandlerError) {
        try checkMessage("recordWithConnectionThatFails always fails") { false }
    }

    func recordLaterWithConnectionThatFails(_ connection: IPCConnection<FakeTransport>, _ value: UInt32) async throws(IPCHandlerError) {
        await Task.yield()
        try checkMessage("recordLaterWithConnectionThatFails always fails") { false }
    }

    func recordUntilCancelled(_ value: UInt32) async {
        await waitUntilCancelled("record \(value)")
    }

    func recordWithConnectionUntilCancelled(_ connection: IPCConnection<FakeTransport>, _ value: UInt32) async {
        await waitUntilCancelled("record \(value) with the connection")
    }

    // Notes the cancel as it happens, inside the call that cancels the handler.
    private func waitUntilCancelled(_ call: String) async {
        calls.append("\(call) waits")
        await withTaskCancellationHandler {
            // Only cancellation ends the sleep early.
            try? await Task.sleep(for: .seconds(365 * 24 * 60 * 60))
        } onCancel: {
            calls.append("\(call) is cancelled")
        }
        calls.append("\(call) ends")
    }

    func echoWithConnection(_ connection: IPCConnection<FakeTransport>, _ value: UInt32) -> UInt32 {
        state.note(connection)
        calls.append("echo \(value) with the connection")
        return value
    }

    func echoLater(_ value: UInt32) async -> UInt32 {
        calls.append("echo \(value) starts")
        await Task.yield()
        return value
    }

    func echoLaterWithConnection(_ connection: IPCConnection<FakeTransport>, _ value: UInt32) async -> UInt32 {
        state.note(connection)
        calls.append("echo \(value) with the connection starts")
        await Task.yield()
        return value
    }

    func echoWithConnectionThatFails(_ connection: IPCConnection<FakeTransport>, _ value: UInt32) throws(IPCHandlerError) -> UInt32 {
        try checkMessage("echoWithConnectionThatFails always fails") { false }
        return value
    }

    func echoLaterWithConnectionThatFails(
        _ connection: IPCConnection<FakeTransport>,
        _ value: UInt32
    ) async throws(IPCHandlerError) -> UInt32 {
        await Task.yield()
        try checkMessage("echoLaterWithConnectionThatFails always fails") { false }
        return value
    }

    func failCheckLater(_ value: UInt32) async throws(IPCHandlerError) {
        calls.append("failCheck \(value) starts")
        await Task.yield()
        try checkMessage("ShapeProbe's failCheckLater always fails") { false }
    }
}

@MainActor
private final class MainThreadShapeProbe: IPCMainActorReceiver, ShapeProbe {
    nonisolated static var receiverName: IPCReceiverName { shapeProbeName }

    nonisolated let state: ShapeProbeState

    init(_ state: ShapeProbeState) {
        self.state = state
    }

    func didReceive(_ message: inout IPCIncomingMessage<FakeTransport>) {
        receive(&message)
    }
}

private actor WorkQueueShapeProbe: IPCActorReceiver, ShapeProbe {
    static var receiverName: IPCReceiverName { shapeProbeName }

    nonisolated let queue = IPCWorkQueue(name: "WorkQueueShapeProbe")
    nonisolated let state: ShapeProbeState

    init(_ state: ShapeProbeState) {
        self.state = state
    }

    func didReceive(_ message: inout IPCIncomingMessage<FakeTransport>) {
        receive(&message)
    }
}

@MainActor
private func addShapeProbe(
    _ kind: ReceiverKind,
    shape: Shape,
    to connection: IPCConnection<FakeTransport>
) -> (registration: IPCReceiverRegistration<FakeTransport>, probe: ShapeProbeState) {
    let state = ShapeProbeState(shape: shape)
    switch kind {
    case .mainThread:
        return (connection.addReceiver(MainThreadShapeProbe(state), destination: 0), state)
    case .workQueue:
        return (connection.addReceiver(WorkQueueShapeProbe(state), destination: 0), state)
    }
}

@MainActor
private final class HandlesTwiceProbe: IPCMainActorReceiver {
    nonisolated static var receiverName: IPCReceiverName { IPCReceiverName(rawValue: 207) }

    func didReceive(_ message: inout IPCIncomingMessage<FakeTransport>) {
        message.handleWithReply(Messages.Gated.self, gated)
        message.handleWithReply(Messages.Gated.self, gated)
    }

    func gated() -> Bool {
        true
    }
}

/// The check `body` fails its message with, or nil if it throws nothing or something else.
private func failedCheck(_ body: () throws(IPCHandlerError) -> Void) -> IPCFailedCheck? {
    do {
        try body()
        return nil
    } catch {
        guard case .invalidMessage(let check) = error.kind else {
            return nil
        }
        return check
    }
}

private struct MoveOnlyValue: ~Copyable {
    let number: UInt32
}

@Suite(.timeLimit(.minutes(1)))
@MainActor
struct DispatchTests {
    @Test(arguments: ReceiverKind.allCases)
    func plainHandlerRepliesBeforeTheDispatchReturns(_ kind: ReceiverKind) async {
        func check<T: Tester>(_: T.Type) async {
            let fake = FakeConnection()
            do {
                let registration = T.add(to: fake.makeConnection())
                let replyID = fake.deliver(T.Echo(value: 7), to: T.receiverName)
                #expect(
                    fake.events == [
                        .registered(receiver: T.receiverName.rawValue, destination: 0),
                        .dispatched(T.Echo.name, .asynchronousReply, replyID: replyID),
                        .reply(T.Echo.self, 7, replyID: replyID),
                        .claimed(replyID: replyID),
                        .returned(T.Echo.name),
                    ]
                )
                registration.invalidate()
            }
            await fake.expectEveryReplyEndedOnce()
        }
        await check(kind.tester)
    }

    @Test(arguments: ReceiverKind.allCases)
    func asyncHandlerClaimsItsReplyAndRepliesWhenItReturns(_ kind: ReceiverKind) async {
        func check<T: Tester>(_: T.Type) async {
            let fake = FakeConnection()
            do {
                let registration = T.add(to: fake.makeConnection())
                let replyID = fake.deliver(T.EchoLater(value: 8), to: T.receiverName)
                let dispatch: [FakeEvent] = [
                    .registered(receiver: T.receiverName.rawValue, destination: 0),
                    .dispatched(T.EchoLater.name, .asynchronousReply, replyID: replyID),
                    .claimed(replyID: replyID),
                    .returned(T.EchoLater.name),
                ]
                #expect(fake.events.prefix(4) == dispatch[...])
                await fake.waitUntil { $0.everyReplyEnded }
                #expect(fake.events == dispatch + [.reply(T.EchoLater.self, 8, replyID: replyID)])
                registration.invalidate()
            }
            await fake.expectEveryReplyEndedOnce()
        }
        await check(kind.tester)
    }

    @Test(arguments: ReceiverKind.allCases)
    func synchronousMessageRepliesBeforeTheDispatchReturns(_ kind: ReceiverKind) async {
        func check<T: Tester>(_: T.Type) async {
            let fake = FakeConnection()
            do {
                let registration = T.add(to: fake.makeConnection())
                let requestID = fake.deliver(T.EchoSync(value: 9), to: T.receiverName)
                #expect(
                    fake.events == [
                        .registered(receiver: T.receiverName.rawValue, destination: 0),
                        .dispatched(T.EchoSync.name, .synchronous, replyID: requestID),
                        .reply(T.EchoSync.self, 9, replyID: requestID),
                        .claimed(replyID: requestID),
                        .returned(T.EchoSync.name),
                    ]
                )
                registration.invalidate()
            }
            await fake.expectEveryReplyEndedOnce()
        }
        await check(kind.tester)
    }

    // Int32.max shows that the shift wraps instead of trapping, since fuzzers reach the testers.
    @Test(arguments: ReceiverKind.allCases, [(x: Int32(3), shiftedX: Int32(4)), (x: .max, shiftedX: .min)])
    func pointIsAnsweredWithItsXOneGreater(_ kind: ReceiverKind, _ xs: (x: Int32, shiftedX: Int32)) async {
        func check<T: Tester>(_: T.Type) async {
            let fake = FakeConnection()
            do {
                let registration = T.add(to: fake.makeConnection())
                let label = StringContents.utf16(Array("Zürich 📍".utf16)).string
                let point = IPCTypes.SwiftIPCTestPoint(x: xs.x, y: -5, label: label, kind: .second)
                let replyID = fake.deliver(T.ShiftPoint(point: point), to: T.receiverName)
                let shifted = IPCTypes.SwiftIPCTestPoint(x: xs.shiftedX, y: -5, label: label, kind: .second)
                #expect(
                    fake.events.dropFirst() == [
                        .dispatched(T.ShiftPoint.name, .asynchronousReply, replyID: replyID),
                        .reply(T.ShiftPoint.self, shifted, replyID: replyID),
                        .claimed(replyID: replyID),
                        .returned(T.ShiftPoint.name),
                    ]
                )
                registration.invalidate()
            }
            await fake.expectEveryReplyEndedOnce()
        }
        await check(kind.tester)
    }

    // No label, and the kinds of String that C++ keeps apart: null, empty, Latin-1, UTF-16, and UTF-16 with an unpaired surrogate.
    @Test(
        arguments: ReceiverKind.allCases,
        [
            nil,
            StringContents.null,
            .latin1([]),
            .latin1([0x63, 0x61, 0x66, 0xE9]),
            .utf16([0x20AC, 0x0061]),
            .utf16([0x0041, 0xD800, 0x0042]),
        ]
    )
    func labelReachesTheHandlerAndComesBackAsItWasSent(_ kind: ReceiverKind, _ label: StringContents?) async throws {
        func check<T: Tester>(_: T.Type) async throws {
            let fake = FakeConnection()
            do {
                let registration = T.add(to: fake.makeConnection())
                let point = IPCTypes.SwiftIPCTestPoint(x: 3, y: -5, label: label?.string, kind: .second)
                let replyID = fake.deliver(T.ShiftPoint(point: point), to: T.receiverName)
                let events = fake.events
                registration.invalidate()
                // The handler's reply is its argument with another x, so the reply's label is the one the handler was given.
                guard case .asyncReply(_, replyID, let body)? = events.dropFirst(2).first else {
                    Issue.record("no reply right after the dispatch: \(events)")
                    return
                }
                var decoder = IPCDecoder(body.span.bytes)
                let reply = try T.ShiftPoint.decodeReply(from: &decoder)
                #expect(reply.label.map { StringContents($0) } == label)
                #expect(decoder.remainingByteCount == 0)
            }
            await fake.expectEveryReplyEndedOnce()
        }
        try await check(kind.tester)
    }

    @Test(arguments: ReceiverKind.allCases)
    func plainHandlerWithoutAReplyRunsInsideTheDispatch(_ kind: ReceiverKind) async {
        func check<T: Tester>(_: T.Type) async {
            let fake = FakeConnection()
            do {
                let registration = T.add(to: fake.makeConnection())
                fake.deliver(T.Record(value: 5), to: T.receiverName)
                #expect(fake.events.suffix(2) == [.dispatched(T.Record.name, []), .returned(T.Record.name)])
                let replyID = fake.deliver(T.TakeRecorded(), to: T.receiverName)
                #expect(
                    fake.events.suffix(3) == [
                        .reply(T.TakeRecorded.self, [5], replyID: replyID),
                        .claimed(replyID: replyID),
                        .returned(T.TakeRecorded.name),
                    ]
                )
                registration.invalidate()
            }
            await fake.expectEveryReplyEndedOnce()
        }
        await check(kind.tester)
    }

    // A Mach message's size is rounded up to four bytes, so up to three bytes follow the body that C++ hands over.
    @Test(arguments: ReceiverKind.allCases, 1...3)
    func messageFollowedByPaddingIsHandled(_ kind: ReceiverKind, _ paddingByteCount: Int) async {
        func check<T: Tester>(_: T.Type) async {
            let fake = FakeConnection()
            do {
                let registration = T.add(to: fake.makeConnection())
                let padding = [UInt8](repeating: 0, count: paddingByteCount)
                fake.deliver(T.Record.name, body: encoded(T.Record(value: 5)) + padding, to: T.receiverName, flags: [])
                #expect(fake.events.suffix(2) == [.dispatched(T.Record.name, []), .returned(T.Record.name)])
                let replyID = fake.deliver(
                    T.TakeRecorded.name,
                    body: encoded(T.TakeRecorded()) + padding,
                    to: T.receiverName,
                    flags: T.TakeRecorded.replyKind.dispatchFlags
                )
                #expect(
                    fake.events.suffix(3) == [
                        .reply(T.TakeRecorded.self, [5], replyID: replyID),
                        .claimed(replyID: replyID),
                        .returned(T.TakeRecorded.name),
                    ]
                )
                registration.invalidate()
            }
            await fake.expectEveryReplyEndedOnce()
        }
        await check(kind.tester)
    }

    @Test(arguments: ReceiverKind.allCases)
    func failedCheckInAPlainHandlerMarksTheMessageInvalid(_ kind: ReceiverKind) async {
        func check<T: Tester>(_: T.Type) async {
            let fake = FakeConnection()
            do {
                let registration = T.add(to: fake.makeConnection())
                fake.deliver(T.FailCheck(value: 1), to: T.receiverName)
                #expect(
                    fake.events.dropFirst() == [
                        .dispatched(T.FailCheck.name, []),
                        .markedInvalid(T.FailCheck.name, "FailCheck always fails its check"),
                        .returned(T.FailCheck.name),
                    ]
                )
                #expect(fake.failedChecks.map(\.reason) == ["FailCheck always fails its check"])
                #expect(fake.failedChecks.map(\.function) == ["failCheck(_:)"])
                registration.invalidate()
            }
            await fake.expectEveryReplyEndedOnce()
        }
        await check(kind.tester)
    }

    @Test(arguments: ReceiverKind.allCases)
    func asyncHandlerThatFailsItsCheckLaterReportsTheMessageAndCancelsItsReply(_ kind: ReceiverKind) async {
        func check<T: Tester>(_: T.Type) async {
            let fake = FakeConnection()
            do {
                let registration = T.add(to: fake.makeConnection())
                let replyID = fake.deliver(T.FailCheckLater(value: 1), to: T.receiverName)
                await fake.waitUntil { $0.everyReplyEnded }
                #expect(
                    fake.events.dropFirst() == [
                        .dispatched(T.FailCheckLater.name, .asynchronousReply, replyID: replyID),
                        .claimed(replyID: replyID),
                        .returned(T.FailCheckLater.name),
                        .reportedInvalid(T.FailCheckLater.name, "FailCheckLater always fails its check"),
                        .cancel(T.FailCheckLater.self, replyID: replyID, by: .swift),
                    ]
                )
                #expect(fake.failedChecks.map(\.reason) == ["FailCheckLater always fails its check"])
                #expect(fake.failedChecks.map(\.function) == ["failCheckLater(_:)"])
                registration.invalidate()
            }
            await fake.expectEveryReplyEndedOnce()
        }
        await check(kind.tester)
    }

    @Test(arguments: ReceiverKind.allCases)
    func recordPastTheTestersLimitFailsItsCheckAndIsNotKept(_ kind: ReceiverKind) async {
        func check<T: Tester>(_: T.Type) async {
            let fake = FakeConnection()
            do {
                let registration = T.add(to: fake.makeConnection())
                let kept = Array(0..<UInt32(T.recordedValueLimit))
                for value in kept {
                    fake.deliver(T.Record(value: value), to: T.receiverName)
                }
                #expect(!fake.events.contains { $0.description.hasPrefix("marked invalid") })
                fake.deliver(T.Record(value: .max), to: T.receiverName)
                #expect(
                    fake.events.suffix(3) == [
                        .dispatched(T.Record.name, []),
                        .markedInvalid(T.Record.name, "Record would keep more values than the tester's limit"),
                        .returned(T.Record.name),
                    ]
                )
                let replyID = fake.deliver(T.TakeRecorded(), to: T.receiverName)
                #expect(fake.events.contains(.reply(T.TakeRecorded.self, kept, replyID: replyID)))
                registration.invalidate()
            }
            await fake.expectEveryReplyEndedOnce()
        }
        await check(kind.tester)
    }

    @Test(arguments: ReceiverKind.allCases)
    func disabledMessageIsInvalidAndEnabledMessageIsHandled(_ kind: ReceiverKind) async {
        func check<T: Tester>(_: T.Type) async {
            let fake = FakeConnection()
            do {
                let registration = T.add(to: fake.makeConnection())
                let disabledID = fake.deliver(T.Gated(), to: T.receiverName)
                #expect(
                    fake.events.dropFirst() == [
                        .dispatched(T.Gated.name, .asynchronousReply, replyID: disabledID),
                        .queriedFeature(IPCFeature.allowTestOnlyIPC.index),
                        .markedInvalid(T.Gated.name, disabledReason),
                        .returned(T.Gated.name),
                        .cancel(T.Gated.self, replyID: disabledID, by: .cxx),
                    ]
                )
                #expect(fake.failedChecks.isEmpty)

                fake.enable(.allowTestOnlyIPC)
                let enabledID = fake.deliver(T.Gated(), to: T.receiverName)
                #expect(
                    fake.events.suffix(5) == [
                        .dispatched(T.Gated.name, .asynchronousReply, replyID: enabledID),
                        .queriedFeature(IPCFeature.allowTestOnlyIPC.index),
                        .reply(T.Gated.self, true, replyID: enabledID),
                        .claimed(replyID: enabledID),
                        .returned(T.Gated.name),
                    ]
                )
                registration.invalidate()
            }
            await fake.expectEveryReplyEndedOnce()
        }
        await check(kind.tester)
    }

    @Test(arguments: ReceiverKind.allCases, unknownMessages + undecodableMessages + flagMismatches)
    private func refusedMessageIsInvalidAndCallsNoHandler(_ kind: ReceiverKind, _ refused: RefusedMessage) async {
        func check<T: Tester>(_: T.Type) async {
            let fake = FakeConnection()
            do {
                let registration = T.add(to: fake.makeConnection())
                let name = T.name(of: refused.message)
                let replyID = fake.deliver(name, body: refused.body, to: T.receiverName, flags: refused.flags)
                var expected: [FakeEvent] = [
                    .dispatched(name, refused.flags, replyID: replyID),
                    .markedInvalid(name, refused.reason),
                    .returned(name),
                ]
                if replyID != 0 {
                    expected.append(.cancel(refused.flags, replyID: replyID, by: .cxx))
                }
                #expect(Array(fake.events.dropFirst()) == expected)
                #expect(fake.failedChecks.isEmpty, "a message that the runtime refuses fails no handler's check")

                if refused.isRecord {
                    let takeID = fake.deliver(T.TakeRecorded(), to: T.receiverName)
                    #expect(
                        fake.events.contains(.reply(T.TakeRecorded.self, [], replyID: takeID)),
                        "Record's handler did not run"
                    )
                }
                registration.invalidate()
            }
            await fake.expectEveryReplyEndedOnce()
        }
        await check(kind.tester)
    }

    @Test(arguments: ReceiverKind.allCases)
    func eachHandlerShapeIsChosenFromItsSignature(_ kind: ReceiverKind) async {
        let fake = FakeConnection()
        do {
            let connection = fake.makeConnection()
            let (registration, probe) = addShapeProbe(kind, shape: .plainWithConnection, to: connection)

            fake.deliver(Messages.Record(value: 1), to: shapeProbeName)
            let plainID = fake.deliver(Messages.Echo(value: 2), to: shapeProbeName)
            #expect(probe.calls.all == ["record 1 with the connection", "echo 2 with the connection"])
            #expect(
                fake.events.suffix(3) == [
                    .reply(Messages.Echo.self, 2, replyID: plainID),
                    .claimed(replyID: plainID),
                    .returned(Messages.Echo.name),
                ]
            )

            // A work queue's handlers resume on its thread while this one checks, so only that each started inline is.
            probe.shape.withLock { $0 = .async }
            fake.deliver(Messages.Record(value: 3), to: shapeProbeName)
            #expect(probe.calls.all.contains("record 3 starts"))
            let asyncID = fake.deliver(Messages.Echo(value: 4), to: shapeProbeName)
            #expect(probe.calls.all.contains("echo 4 starts"))
            #expect(fake.events.contains(.claimed(replyID: asyncID)))

            probe.shape.withLock { $0 = .asyncWithConnection }
            fake.deliver(Messages.Record(value: 5), to: shapeProbeName)
            #expect(probe.calls.all.contains("record 5 with the connection starts"))
            let asyncWithConnectionID = fake.deliver(Messages.Echo(value: 6), to: shapeProbeName)
            #expect(probe.calls.all.contains("echo 6 with the connection starts"))

            // Each handler's task resumes on its own, in no promised order, so the wait is for all of them.
            await fake.waitUntil { fake in
                fake.everyReplyEnded && probe.calls.all.contains("record 3 resumes")
                    && probe.calls.all.contains("record 5 with the connection resumes")
            }
            #expect(probe.calls.all.contains("record 3 resumes"))
            #expect(probe.calls.all.contains("record 5 with the connection resumes"))
            #expect(fake.events.contains(.reply(Messages.Echo.self, 4, replyID: asyncID)))
            #expect(fake.events.contains(.reply(Messages.Echo.self, 6, replyID: asyncWithConnectionID)))
            let connections = probe.takeConnections()
            #expect(connections.count == 4)
            #expect(connections.allSatisfy { $0 === connection })
            registration.invalidate()
        }
        await fake.expectEveryReplyEndedOnce()
    }

    @Test(arguments: ReceiverKind.allCases)
    func everyMessageHandsItsHandlerTheConnectionTheReceiverWasRegisteredOn(_ kind: ReceiverKind) async {
        let fake = FakeConnection()
        do {
            let connection = fake.makeConnection()
            let (registration, probe) = addShapeProbe(kind, shape: .plainWithConnection, to: connection)
            fake.deliver(Messages.Record(value: 1), to: shapeProbeName)
            fake.deliver(Messages.Record(value: 2), to: shapeProbeName)
            let connections = probe.takeConnections()
            #expect(connections.count == 2)
            #expect(connections.allSatisfy { $0 === connection })
            registration.invalidate()
        }
        await fake.expectEveryReplyEndedOnce()
    }

    @Test(arguments: ReceiverKind.allCases)
    func plainHandlerWithTheConnectionThatFailsItsCheckMarksTheMessageInvalid(_ kind: ReceiverKind) async {
        let fake = FakeConnection()
        do {
            let (registration, _) = addShapeProbe(kind, shape: .plainWithConnectionThatFails, to: fake.makeConnection())
            fake.deliver(Messages.Record(value: 1), to: shapeProbeName)
            let replyID = fake.deliver(Messages.Echo(value: 2), to: shapeProbeName)
            #expect(
                fake.events.dropFirst() == [
                    .dispatched(Messages.Record.name, []),
                    .markedInvalid(Messages.Record.name, "recordWithConnectionThatFails always fails"),
                    .returned(Messages.Record.name),
                    .dispatched(Messages.Echo.name, .asynchronousReply, replyID: replyID),
                    .markedInvalid(Messages.Echo.name, "echoWithConnectionThatFails always fails"),
                    .returned(Messages.Echo.name),
                    .cancel(Messages.Echo.self, replyID: replyID, by: .cxx),
                ]
            )
            registration.invalidate()
        }
        await fake.expectEveryReplyEndedOnce()
    }

    @Test(arguments: ReceiverKind.allCases)
    func asyncHandlerWithTheConnectionThatFailsItsCheckLaterReportsTheMessage(_ kind: ReceiverKind) async {
        let fake = FakeConnection()
        do {
            let (registration, _) = addShapeProbe(kind, shape: .asyncWithConnectionThatFails, to: fake.makeConnection())
            let recordReported = FakeEvent.reportedInvalid(Messages.Record.name, "recordLaterWithConnectionThatFails always fails")
            fake.deliver(Messages.Record(value: 1), to: shapeProbeName)
            // One message at a time, as the two handlers' tasks would otherwise end in no promised order.
            await fake.waitUntil { $0.events.contains(recordReported) }
            let replyID = fake.deliver(Messages.Echo(value: 2), to: shapeProbeName)
            await fake.waitUntil { $0.everyReplyEnded }
            #expect(
                fake.events.dropFirst() == [
                    .dispatched(Messages.Record.name, []),
                    .returned(Messages.Record.name),
                    recordReported,
                    .dispatched(Messages.Echo.name, .asynchronousReply, replyID: replyID),
                    .claimed(replyID: replyID),
                    .returned(Messages.Echo.name),
                    .reportedInvalid(Messages.Echo.name, "echoLaterWithConnectionThatFails always fails"),
                    .cancel(Messages.Echo.self, replyID: replyID, by: .swift),
                ]
            )
            registration.invalidate()
        }
        await fake.expectEveryReplyEndedOnce()
    }

    @Test(arguments: ReceiverKind.allCases)
    func asyncHandlerWithoutAReplyThatFailsItsCheckLaterReportsTheMessage(_ kind: ReceiverKind) async {
        let fake = FakeConnection()
        do {
            let (registration, probe) = addShapeProbe(kind, shape: .async, to: fake.makeConnection())
            fake.deliver(Messages.FailCheck(value: 1), to: shapeProbeName)
            #expect(probe.calls.all == ["failCheck 1 starts"])
            await fake.waitUntil {
                $0.events.contains(.reportedInvalid(Messages.FailCheck.name, "ShapeProbe's failCheckLater always fails"))
            }
            #expect(
                fake.events.dropFirst() == [
                    .dispatched(Messages.FailCheck.name, []),
                    .returned(Messages.FailCheck.name),
                    .reportedInvalid(Messages.FailCheck.name, "ShapeProbe's failCheckLater always fails"),
                ]
            )
            registration.invalidate()
        }
        await fake.expectEveryReplyEndedOnce()
    }

    // The handler notes its cancel inside the call that cancels it, so the log shows that invalidate() itself did.
    @Test(arguments: ReceiverKind.allCases, [Shape.asyncUntilCancelled, .asyncWithConnectionUntilCancelled])
    private func invalidatingTheRegistrationCancelsAnAsyncHandlerThatOwesNoReply(_ kind: ReceiverKind, _ shape: Shape) async {
        let fake = FakeConnection()
        do {
            let (registration, probe) = addShapeProbe(kind, shape: shape, to: fake.makeConnection())
            let call = shape == .asyncUntilCancelled ? "record 1" : "record 1 with the connection"
            fake.deliver(Messages.Record(value: 1), to: shapeProbeName)
            #expect(probe.calls.all == ["\(call) waits"])
            registration.invalidate()
            #expect(Array(probe.calls.all.prefix(2)) == ["\(call) waits", "\(call) is cancelled"])
            await pollUntil { probe.calls.all.count == 3 }
            #expect(probe.calls.all == ["\(call) waits", "\(call) is cancelled", "\(call) ends"])
        }
        await fake.expectEveryReplyEndedOnce()
    }

    @Test(arguments: ReceiverKind.allCases)
    func messageForAnotherDestinationReachesNoReceiver(_ kind: ReceiverKind) async {
        func check<T: Tester>(_: T.Type) async {
            let fake = FakeConnection()
            do {
                let registration = T.add(to: fake.makeConnection(), destination: 3).registration
                fake.deliver(T.Record.name, body: encoded(T.Record(value: 1)), to: T.receiverName, destination: 4, flags: [])
                fake.deliver(T.Record.name, body: encoded(T.Record(value: 2)), to: T.receiverName, destination: 3, flags: [])
                let takeID = fake.deliver(
                    T.TakeRecorded.name,
                    body: encoded(T.TakeRecorded()),
                    to: T.receiverName,
                    destination: 3,
                    flags: .asynchronousReply
                )
                #expect(fake.events.first == .registered(receiver: T.receiverName.rawValue, destination: 3))
                #expect(fake.events.contains(.undeliverable(message: T.Record.name.rawValue)))
                #expect(fake.events.contains(.reply(T.TakeRecorded.self, [2], replyID: takeID)))
                registration.invalidate()
                #expect(
                    fake.events.suffix(2) == [
                        .removed(receiver: T.receiverName.rawValue, destination: 3),
                        .receiverReleased(receiver: T.receiverName.rawValue, destination: 3),
                    ]
                )
            }
            await fake.expectEveryReplyEndedOnce()
        }
        await check(kind.tester)
    }

    @Test
    func checkedMessageValueUnwrapsAValueAndFailsTheMessageWithoutOne() throws {
        #expect(try checkedMessageValue(UInt32(4), "the value is missing") == 4)
        let check = failedCheck { () throws(IPCHandlerError) in
            _ = try checkedMessageValue(UInt32?.none, "the value is missing")
        }
        #expect(check?.reason.description == "the value is missing")
    }

    @Test
    func validatedReturnsAValueItsCheckAcceptsAndFailsTheMessageOtherwise() throws {
        #expect(try IPCUntrusted(UInt32(4)).validated { $0 == 4 } == 4)
        let check = failedCheck { () throws(IPCHandlerError) in
            _ = try IPCUntrusted(UInt32(5)).validated { $0 == 4 }
        }
        #expect(check?.reason.description == "an untrusted value failed its check")

        let moveOnly = try IPCUntrusted(MoveOnlyValue(number: 4)).validated { $0.number == 4 }
        let number = moveOnly.number
        #expect(number == 4)
    }

    // A failed MESSAGE_CHECK is logged with its file, line and function; each Swift check carries its own to the transport.
    @Test
    func eachCheckSaysWhereItFailed() {
        let first: UInt = #line + 2
        let checks = [
            failedCheck { () throws(IPCHandlerError) in try checkMessage("a reason") { false } },
            failedCheck { () throws(IPCHandlerError) in _ = try checkedMessageValue(UInt32?.none) },
            failedCheck { () throws(IPCHandlerError) in _ = try IPCUntrusted(UInt32(5)).validated { $0 == 4 } },
        ]
        #expect(checks.map { $0?.line } == [first, first + 1, first + 2])
        #expect(checks.map { $0?.function.description } == Array(repeating: "eachCheckSaysWhereItFailed()", count: 3))
        #expect(checks.map { $0?.file.description } == Array(repeating: #fileID, count: 3))
    }

    // As C++ keys a receiver registered for destination 0 by its name alone, and looks it up first.
    @Test(arguments: ReceiverKind.allCases)
    func receiverForDestinationZeroGetsEveryDestinationsMessagesFirst(_ kind: ReceiverKind) async {
        func check<T: Tester>(_: T.Type) async {
            let fake = FakeConnection()
            do {
                let connection = fake.makeConnection()
                let anyDestination = T.add(to: connection)
                let destinationThree = T.add(to: connection, destination: 3).registration
                for (value, destination) in [(UInt32(1), UInt64(0)), (2, 3), (3, 7)] {
                    fake.deliver(
                        T.Record.name,
                        body: encoded(T.Record(value: value)),
                        to: T.receiverName,
                        destination: destination,
                        flags: []
                    )
                }
                let anyTakeID = fake.deliver(
                    T.TakeRecorded.name,
                    body: encoded(T.TakeRecorded()),
                    to: T.receiverName,
                    destination: 9,
                    flags: .asynchronousReply
                )
                #expect(fake.events.contains(.reply(T.TakeRecorded.self, [1, 2, 3], replyID: anyTakeID)))

                anyDestination.invalidate()
                fake.deliver(T.Record.name, body: encoded(T.Record(value: 4)), to: T.receiverName, destination: 3, flags: [])
                fake.deliver(T.Record.name, body: encoded(T.Record(value: 5)), to: T.receiverName, destination: 7, flags: [])
                let threeTakeID = fake.deliver(
                    T.TakeRecorded.name,
                    body: encoded(T.TakeRecorded()),
                    to: T.receiverName,
                    destination: 3,
                    flags: .asynchronousReply
                )
                #expect(fake.events.contains(.reply(T.TakeRecorded.self, [4], replyID: threeTakeID)))
                #expect(fake.events.filter { $0 == .undeliverable(message: T.Record.name.rawValue) }.count == 1)
                destinationThree.invalidate()
            }
            await fake.expectEveryReplyEndedOnce()
        }
        await check(kind.tester)
    }

    // The fake checks this so that a test cannot pass by registering what C++ would assert on.
    @Test
    func registeringOneReceiverNameAndDestinationTwiceIsAViolation() async {
        let fake = FakeConnection()
        do {
            let connection = fake.makeConnection()
            let first = connection.addReceiver(SwiftIPCTester(), destination: 3)
            let second = connection.addReceiver(SwiftIPCTester(), destination: 3)
            #expect(fake.replyOutcomeProblems == ["receiver \(SwiftIPCTester<FakeTransport>.receiverName.rawValue)/3 was registered twice"])
            first.invalidate()
            second.invalidate()
        }
        await fake.waitUntil { $0.heldTransportCount == 0 && $0.unreleasedReceiverCount == 0 }
        #expect(fake.heldTransportCount == 0)
        #expect(fake.unreleasedReceiverCount == 0)
    }

    // In a child process, so that the trap ends that process instead of the run.
    @Test
    func handlingAMessageTwiceTraps() async {
        await #expect(processExitsWith: .failure) {
            await MainActor.run {
                let fake = FakeConnection()
                let registration = fake.makeConnection().addReceiver(HandlesTwiceProbe(), destination: 0)
                fake.deliver(Messages.Gated(), to: HandlesTwiceProbe.receiverName)
                registration.invalidate()
            }
        }
    }
}

#endif
#endif
