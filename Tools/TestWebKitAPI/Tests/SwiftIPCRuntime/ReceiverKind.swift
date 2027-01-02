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

enum ReceiverKind: CaseIterable, Sendable, CustomTestStringConvertible {
    case mainThread
    case workQueue

    var testDescription: String {
        switch self {
        case .mainThread: "a main-thread receiver"
        case .workQueue: "a work-queue receiver"
        }
    }

    var tester: any Tester.Type {
        switch self {
        case .mainThread: MainThreadTester.self
        case .workQueue: WorkQueueTester.self
        }
    }
}

protocol ValueMessage: IPCMessage {
    init(value: UInt32)
}

protocol EmptyMessage: IPCMessage {
    init()
}

protocol PointMessage: IPCMessage {
    init(point: IPCTypes.SwiftIPCTestPoint)
}

// Both testers declare these messages alike, each under names of its own.
enum TesterMessage: Sendable {
    case echo
    case echoLater
    case echoSync
    case record
    case takeRecorded
    case shiftPoint
    // A name neither tester has a case for.
    case unknown
}

// So that one test body runs against either kind of tester.
protocol Tester {
    associatedtype Echo: IPCMessageWithReply & ValueMessage where Echo.Reply == UInt32
    associatedtype EchoLater: IPCMessageWithReply & ValueMessage where EchoLater.Reply == UInt32
    associatedtype EchoSync: IPCSynchronousMessage & ValueMessage where EchoSync.Reply == UInt32
    associatedtype Record: IPCMessageWithoutReply & ValueMessage
    associatedtype TakeRecorded: IPCMessageWithReply & EmptyMessage where TakeRecorded.Reply == [UInt32]
    associatedtype FailCheck: IPCMessageWithoutReply & ValueMessage
    associatedtype FailCheckLater: IPCMessageWithReply & ValueMessage where FailCheckLater.Reply == UInt32
    associatedtype WaitUntilCancelled: IPCMessageWithReply & EmptyMessage where WaitUntilCancelled.Reply == Bool
    associatedtype Gated: IPCMessageWithReply & EmptyMessage where Gated.Reply == Bool
    associatedtype ShiftPoint: IPCMessageWithReply & PointMessage where ShiftPoint.Reply == IPCTypes.SwiftIPCTestPoint

    static var receiverName: IPCReceiverName { get }
    static var recordedValueLimit: Int { get }
    static var waitingHandlerLimit: Int { get }

    @MainActor
    static func add(
        to connection: IPCConnection<FakeTransport>,
        destination: UInt64
    ) -> (registration: IPCReceiverRegistration<FakeTransport>, tester: AnyObject)
}

extension Tester {
    static func name(of message: TesterMessage) -> IPCMessageName {
        switch message {
        case .echo: Echo.name
        case .echoLater: EchoLater.name
        case .echoSync: EchoSync.name
        case .record: Record.name
        case .takeRecorded: TakeRecorded.name
        case .shiftPoint: ShiftPoint.name
        case .unknown: IPCMessageName(rawValue: .max)
        }
    }

    @MainActor
    static func add(to connection: IPCConnection<FakeTransport>) -> IPCReceiverRegistration<FakeTransport> {
        add(to: connection, destination: 0).registration
    }
}

enum MainThreadTester: Tester {
    typealias Echo = SwiftIPCTesterMessages.Echo
    typealias EchoLater = SwiftIPCTesterMessages.EchoLater
    typealias EchoSync = SwiftIPCTesterMessages.EchoSync
    typealias Record = SwiftIPCTesterMessages.Record
    typealias TakeRecorded = SwiftIPCTesterMessages.TakeRecorded
    typealias FailCheck = SwiftIPCTesterMessages.FailCheck
    typealias FailCheckLater = SwiftIPCTesterMessages.FailCheckLater
    typealias WaitUntilCancelled = SwiftIPCTesterMessages.WaitUntilCancelled
    typealias Gated = SwiftIPCTesterMessages.Gated
    typealias ShiftPoint = SwiftIPCTesterMessages.ShiftPoint

    static var receiverName: IPCReceiverName { SwiftIPCTester<FakeTransport>.receiverName }
    static var recordedValueLimit: Int { SwiftIPCTester<FakeTransport>.recordedValueLimit }
    static var waitingHandlerLimit: Int { SwiftIPCTester<FakeTransport>.waitingHandlerLimit }

    @MainActor
    static func add(
        to connection: IPCConnection<FakeTransport>,
        destination: UInt64
    ) -> (registration: IPCReceiverRegistration<FakeTransport>, tester: AnyObject) {
        let tester = SwiftIPCTester<FakeTransport>()
        return (connection.addReceiver(tester, destination: destination), tester)
    }
}

enum WorkQueueTester: Tester {
    typealias Echo = SwiftIPCWorkQueueTesterMessages.Echo
    typealias EchoLater = SwiftIPCWorkQueueTesterMessages.EchoLater
    typealias EchoSync = SwiftIPCWorkQueueTesterMessages.EchoSync
    typealias Record = SwiftIPCWorkQueueTesterMessages.Record
    typealias TakeRecorded = SwiftIPCWorkQueueTesterMessages.TakeRecorded
    typealias FailCheck = SwiftIPCWorkQueueTesterMessages.FailCheck
    typealias FailCheckLater = SwiftIPCWorkQueueTesterMessages.FailCheckLater
    typealias WaitUntilCancelled = SwiftIPCWorkQueueTesterMessages.WaitUntilCancelled
    typealias Gated = SwiftIPCWorkQueueTesterMessages.Gated
    typealias ShiftPoint = SwiftIPCWorkQueueTesterMessages.ShiftPoint

    static var receiverName: IPCReceiverName { SwiftIPCWorkQueueTester<FakeTransport>.receiverName }
    static var recordedValueLimit: Int { SwiftIPCWorkQueueTester<FakeTransport>.recordedValueLimit }
    static var waitingHandlerLimit: Int { SwiftIPCWorkQueueTester<FakeTransport>.waitingHandlerLimit }

    @MainActor
    static func add(
        to connection: IPCConnection<FakeTransport>,
        destination: UInt64
    ) -> (registration: IPCReceiverRegistration<FakeTransport>, tester: AnyObject) {
        let tester = SwiftIPCWorkQueueTester<FakeTransport>(queue: IPCWorkQueue(name: "SwiftIPCWorkQueueTester"))
        return (connection.addReceiver(tester, destination: destination), tester)
    }
}

extension SwiftIPCTesterMessages.Echo: ValueMessage {}
extension SwiftIPCTesterMessages.EchoLater: ValueMessage {}
extension SwiftIPCTesterMessages.EchoSync: ValueMessage {}
extension SwiftIPCTesterMessages.Record: ValueMessage {}
extension SwiftIPCTesterMessages.TakeRecorded: EmptyMessage {}
extension SwiftIPCTesterMessages.FailCheck: ValueMessage {}
extension SwiftIPCTesterMessages.FailCheckLater: ValueMessage {}
extension SwiftIPCTesterMessages.WaitUntilCancelled: EmptyMessage {}
extension SwiftIPCTesterMessages.Gated: EmptyMessage {}
extension SwiftIPCTesterMessages.ShiftPoint: PointMessage {}

extension SwiftIPCWorkQueueTesterMessages.Echo: ValueMessage {}
extension SwiftIPCWorkQueueTesterMessages.EchoLater: ValueMessage {}
extension SwiftIPCWorkQueueTesterMessages.EchoSync: ValueMessage {}
extension SwiftIPCWorkQueueTesterMessages.Record: ValueMessage {}
extension SwiftIPCWorkQueueTesterMessages.TakeRecorded: EmptyMessage {}
extension SwiftIPCWorkQueueTesterMessages.FailCheck: ValueMessage {}
extension SwiftIPCWorkQueueTesterMessages.FailCheckLater: ValueMessage {}
extension SwiftIPCWorkQueueTesterMessages.WaitUntilCancelled: EmptyMessage {}
extension SwiftIPCWorkQueueTesterMessages.Gated: EmptyMessage {}
extension SwiftIPCWorkQueueTesterMessages.ShiftPoint: PointMessage {}

/// Suspends its waiters without blocking their threads.
final class AsyncGate: Sendable {
    private let state = Mutex<(isOpen: Bool, waiters: [CheckedContinuation<Void, Never>])>((false, []))

    func wait() async {
        await withCheckedContinuation { continuation in
            let isOpen = state.withLock { state in
                if !state.isOpen {
                    state.waiters.append(continuation)
                }
                return state.isOpen
            }
            if isOpen {
                continuation.resume()
            }
        }
    }

    func open() {
        let waiters = state.withLock { state in
            state.isOpen = true
            defer { state.waiters.removeAll() }
            return state.waiters
        }
        for waiter in waiters {
            waiter.resume()
        }
    }
}

final class CallLog: Sendable {
    private let entries = Mutex<[String]>([])

    var all: [String] {
        entries.withLock { $0 }
    }

    func append(_ entry: String) {
        entries.withLock { $0.append(entry) }
    }
}

/// Yields many times, so that every handler that waits for nothing but its turn on the main actor has run.
func yieldForAWhile() async {
    for _ in 0..<10_000 {
        await Task.yield()
    }
}

#endif
#endif
