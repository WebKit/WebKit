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

// A second implementation of the runtime's transport, beside the one over IPC::Connection, whose contract it models.

// MARK: - What the fake C++ side sees

// Swift cancels a reply it claimed, and C++ one that nothing claimed.
enum FakeSide: Sendable, Equatable {
    case swift
    case cxx
}

enum FakeEvent: Sendable, Equatable, CustomStringConvertible {
    case registered(receiver: UInt8, destination: UInt64)
    case removed(receiver: UInt8, destination: UInt64)
    case receiverReleased(receiver: UInt8, destination: UInt64)
    case dispatched(message: UInt16, flags: UInt8, replyID: UInt64)
    case returned(message: UInt16)
    case undeliverable(message: UInt16)
    case queriedFeature(UInt16)
    case markedInvalid(message: UInt16, reason: String)
    case claimed(replyID: UInt64)
    case asyncReply(name: UInt16, replyID: UInt64, body: [UInt8])
    case asyncReplyCancel(replyID: UInt64, by: FakeSide)
    case syncReply(requestID: UInt64, body: [UInt8])
    case syncReplyCancel(requestID: UInt64, by: FakeSide)
    case reportedInvalid(message: UInt16, reason: String)
    case violation(String)

    var description: String {
        switch self {
        case .registered(let receiver, let destination): "registered \(receiver)/\(destination)"
        case .removed(let receiver, let destination): "removed \(receiver)/\(destination)"
        case .receiverReleased(let receiver, let destination): "receiver released \(receiver)/\(destination)"
        case .dispatched(let message, let flags, let replyID): "dispatched \(message) flags \(flags) reply \(replyID)"
        case .returned(let message): "returned \(message)"
        case .undeliverable(let message): "undeliverable \(message)"
        case .queriedFeature(let feature): "queried feature \(feature)"
        case .markedInvalid(let message, let reason): "marked invalid \(message): \(reason)"
        case .claimed(let replyID): "claimed \(replyID)"
        case .asyncReply(let name, let replyID, let body): "async reply \(name) to \(replyID) \(body)"
        case .asyncReplyCancel(let replyID, let side): "async reply cancel \(replyID) by \(side)"
        case .syncReply(let requestID, let body): "sync reply to \(requestID) \(body)"
        case .syncReplyCancel(let requestID, let side): "sync reply cancel \(requestID) by \(side)"
        case .reportedInvalid(let message, let reason): "reported invalid \(message): \(reason)"
        case .violation(let text): "violation: \(text)"
        }
    }
}

extension FakeEvent {
    static func dispatched(_ name: IPCMessageName, _ flags: IPCDispatchFlags, replyID: UInt64 = 0) -> FakeEvent {
        .dispatched(message: name.rawValue, flags: flags.rawValue, replyID: replyID)
    }

    static func returned(_ name: IPCMessageName) -> FakeEvent {
        .returned(message: name.rawValue)
    }

    static func markedInvalid(_ name: IPCMessageName, _ reason: String) -> FakeEvent {
        .markedInvalid(message: name.rawValue, reason: reason)
    }

    static func reportedInvalid(_ name: IPCMessageName, _ reason: String) -> FakeEvent {
        .reportedInvalid(message: name.rawValue, reason: reason)
    }

    static func reply<M: IPCReplyingMessage>(_: M.Type, _ reply: M.Reply, replyID: UInt64) -> FakeEvent {
        var encoder = IPCEncoder()
        M.encodeReply(reply, to: &encoder)
        let body = copiedBytes(of: encoder.bytes)
        return switch M.replyKind {
        case .asynchronous(let replyName): .asyncReply(name: replyName.rawValue, replyID: replyID, body: body)
        case .synchronous: .syncReply(requestID: replyID, body: body)
        }
    }

    static func cancel(_ flags: IPCDispatchFlags, replyID: UInt64, by side: FakeSide) -> FakeEvent {
        flags.contains(.synchronous) ? .syncReplyCancel(requestID: replyID, by: side) : .asyncReplyCancel(replyID: replyID, by: side)
    }

    static func cancel<M: IPCReplyingMessage>(_: M.Type, replyID: UInt64, by side: FakeSide) -> FakeEvent {
        cancel(M.replyKind.dispatchFlags, replyID: replyID, by: side)
    }
}

private func copiedBytes(of span: RawSpan) -> [UInt8] {
    var result: [UInt8] = []
    for offset in span.byteOffsets {
        result.append(span[offset])
    }
    return result
}

// A handler's failed check, as a transport is told of it. Kept apart from the events, whose order the tests compare.
struct FakeFailedCheck: Sendable, Equatable {
    let reason: String
    let function: String
    let file: String
    let line: UInt
}

func encoded(_ message: some IPCMessage) -> [UInt8] {
    var encoder = IPCEncoder()
    message.encode(to: &encoder)
    return copiedBytes(of: encoder.bytes)
}

// MARK: - The fake connection

/// An IPC::Connection, as the tests see one; the runtime holds only transports on it.
final class FakeConnection: Sendable {
    // The adapter's call into Swift for one message; the message can be marked invalid only while it is open, on its thread.
    private struct Dispatch {
        let message: UInt16
        let threadID = currentThreadID()
        var isOpen = true
    }

    private struct State {
        var heldTransportCount = 0
        var events: [FakeEvent] = []
        var failedChecks: [FakeFailedCheck] = []
        var registrations: [FakeRegistration] = []
        var dispatches: [Dispatch] = []
        var enabledFeatures: Set<UInt16> = []
        var nextReplyID: UInt64 = 1
        var whileRemoving: (@MainActor @Sendable () -> Void)?
    }

    private let state = Mutex(State())

    /// Over a transport of its own, which the fake counts until the runtime lets go of it.
    func makeConnection() -> IPCConnection<FakeTransport> {
        IPCConnection(transport: FakeTransport(self))
    }

    var events: [FakeEvent] {
        state.withLock { $0.events }
    }

    var failedChecks: [FakeFailedCheck] {
        state.withLock { $0.failedChecks }
    }

    /// The transports the runtime still holds: none once it has let go of every connection made here.
    var heldTransportCount: Int {
        state.withLock { $0.heldTransportCount }
    }

    var liveRegistrationCount: Int {
        state.withLock { $0.registrations.count { !$0.isRemoved } }
    }

    var unreleasedReceiverCount: Int {
        state.withLock { $0.registrations.count { !$0.isReceiverReleased } }
    }

    var isDispatching: Bool {
        state.withLock { $0.dispatches.last?.isOpen ?? false }
    }

    func enable(_ feature: IPCFeature) {
        state.withLock { _ = $0.enabledFeatures.insert(feature.index) }
    }

    func record(_ event: FakeEvent) {
        state.withLock { $0.events.append(event) }
    }

    fileprivate func record(_ check: FakeFailedCheck) {
        state.withLock { $0.failedChecks.append(check) }
    }

    fileprivate func transportWasMade() {
        state.withLock { $0.heldTransportCount += 1 }
    }

    fileprivate func transportWasDropped() {
        state.withLock { $0.heldTransportCount -= 1 }
    }

    fileprivate func isFeatureEnabled(_ feature: UInt16) -> Bool {
        state.withLock { state in
            state.events.append(.queriedFeature(feature))
            return state.enabledFeatures.contains(feature)
        }
    }

    // As Connection marks the message it is dispatching on the calling thread.
    fileprivate func markDispatchedMessageInvalid(_ message: UInt16, reason: String) {
        let threadID = currentThreadID()
        state.withLock { state in
            let dispatched = state.dispatches.last { $0.isOpen && $0.threadID == threadID }
            guard dispatched?.message == message else {
                state.events.append(.violation("message \(message) was marked invalid outside its dispatch, or off its dispatch's thread"))
                return
            }
            state.events.append(.markedInvalid(message: message, reason: reason))
        }
    }

    // A work-queue registration holds its queue until it is removed, as Connection's map of work-queue receivers does.
    fileprivate func register(
        _ entry: IPCReceiverEntry<FakeTransport>,
        receiverName: UInt8,
        destination: UInt64,
        queue: FakeWorkQueueBackend? = nil
    ) -> FakeRegistrationToken {
        let registration = FakeRegistration(entry: entry, receiverName: receiverName, destination: destination, queue: queue)
        state.withLock { state in
            // As MessageReceiveQueueMap asserts that each key is new.
            if state.registrations.contains(where: { $0.isLive(receiverName, destination) }) {
                state.events.append(.violation("receiver \(receiverName)/\(destination) was registered twice"))
            }
            state.registrations.append(registration)
            state.events.append(.registered(receiver: receiverName, destination: destination))
        }
        return FakeRegistrationToken(registration, on: self)
    }

    var registeredQueues: [FakeWorkQueue] {
        state.withLock { $0.registrations.compactMap(\.queue) }
    }

    /// Runs `body` once, inside the next registration removal, as a dispatch that begins while another thread removes it.
    func whileRemoving(_ body: @escaping @MainActor @Sendable () -> Void) {
        state.withLock { $0.whileRemoving = body }
    }

    private func takeWhileRemoving() -> (@MainActor @Sendable () -> Void)? {
        state.withLock { $0.whileRemoving.take() }
    }

    private func takeReplyID() -> UInt64 {
        state.withLock { state in
            defer { state.nextReplyID += 1 }
            return state.nextReplyID
        }
    }

    @MainActor
    @discardableResult
    func deliver(_ message: some IPCMessageWithoutReply, to receiver: IPCReceiverName, flags: IPCDispatchFlags = []) -> UInt64 {
        deliver(type(of: message).name, body: encoded(message), to: receiver, flags: flags)
    }

    @MainActor
    @discardableResult
    func deliver(_ message: some IPCReplyingMessage, to receiver: IPCReceiverName, flags: IPCDispatchFlags? = nil) -> UInt64 {
        let messageType = type(of: message)
        return deliver(messageType.name, body: encoded(message), to: receiver, flags: flags ?? messageType.replyKind.dispatchFlags)
    }

    /// Posts and runs one message at once, as C++ does, and returns its reply ID, or 0 if it owes no reply.
    @MainActor
    @discardableResult
    func deliver(
        _ name: IPCMessageName,
        body: [UInt8],
        to receiverName: IPCReceiverName,
        destination: UInt64 = 0,
        flags: IPCDispatchFlags
    ) -> UInt64 {
        run(post(name, body: body, to: receiverName, destination: destination, flags: flags))
    }

    /// Posts one message to the registration it matches now, which C++'s queue keeps alive until the message has run.
    func post(
        _ name: IPCMessageName,
        body: [UInt8],
        to receiverName: IPCReceiverName,
        destination: UInt64 = 0,
        flags: IPCDispatchFlags
    ) -> FakePostedMessage {
        let replyID = owesReply(flags) ? takeReplyID() : 0
        let registration = state.withLock { state in
            // As MessageReceiveQueueMap::get: one registered for destination 0 gets every destination's messages, and first.
            state.registrations.first { $0.isLive(receiverName.rawValue, 0) }
                ?? state.registrations.first { $0.isLive(receiverName.rawValue, destination) }
        }
        registration?.state.withLock { $0.postedCount += 1 }
        return FakePostedMessage(
            registration: registration,
            name: name,
            body: body,
            flags: flags,
            replyID: replyID
        )
    }

    /// Runs on the receiver's thread, even after the registration is removed, and cancels an owed reply that nothing
    /// claimed; returns the reply ID, or 0, once the message has run.
    @MainActor
    @discardableResult
    func run(_ posted: FakePostedMessage) -> UInt64 {
        if let queue = posted.registration?.queue {
            queue.runAndWait {
                self.dispatch(posted)
            }
        } else {
            dispatch(posted)
        }
        return posted.replyID
    }

    /// Only for a work-queue receiver; returns without waiting for the message to run on the queue's thread.
    func runLater(_ posted: FakePostedMessage) {
        guard let queue = posted.registration?.queue else {
            fatalError("only a message to a work-queue receiver runs later")
        }
        queue.dispatch {
            self.dispatch(posted)
        }
    }

    @discardableResult
    func runOffItsQueue(_ posted: FakePostedMessage) -> UInt64 {
        dispatch(posted)
        return posted.replyID
    }

    private func dispatch(_ posted: FakePostedMessage) {
        let message = posted.name.rawValue
        let index = state.withLock { state in
            state.dispatches.append(Dispatch(message: message))
            state.events.append(.dispatched(message: message, flags: posted.flags.rawValue, replyID: posted.replyID))
            return state.dispatches.count - 1
        }
        var isClaimed = false
        if let registration = posted.registration {
            isClaimed = dispatch(posted, to: registration)
        } else {
            record(.undeliverable(message: message))
        }
        state.withLock { state in
            // The adapter applies the claim once Swift has returned.
            if isClaimed && owesReply(posted.flags) {
                state.events.append(.claimed(replyID: posted.replyID))
            } else if isClaimed {
                state.events.append(.violation("message \(message) owes no reply, but one was claimed"))
            }
            state.events.append(.returned(message: message))
            state.dispatches[index].isOpen = false
            // As Connection::dispatchMessage and dispatchSyncMessage do once the receiver returns.
            if owesReply(posted.flags) && !isClaimed {
                state.events.append(.cancel(posted.flags, replyID: posted.replyID, by: .cxx))
            }
        }
        if let registration = posted.registration {
            finishPostedMessage(to: registration)
        }
    }

    // In a function of its own, so that its reference to the entry is gone before the posted message lets go of the adapter.
    private func dispatch(_ posted: FakePostedMessage, to registration: FakeRegistration) -> Bool {
        guard let entry = registration.state.withLock({ $0.entry }) else {
            record(.violation("a message to \(registration.receiverName)/\(registration.destination) ran after its receiver was released"))
            return false
        }
        // In place, not copied, as the adapter passes the decoder's own bytes: Swift's decoder aligns by address.
        return entry.dispatch(name: posted.name, flags: posted.flags, replyID: posted.replyID, body: posted.body.span.bytes)
    }

    private func finishPostedMessage(to registration: FakeRegistration) {
        let postedCount = registration.state.withLock { state in
            state.postedCount -= 1
            return state.postedCount
        }
        if postedCount < 0 {
            record(.violation("a posted message to \(registration.receiverName)/\(registration.destination) ran twice"))
        }
        releaseQueueIfUnheld(by: registration)
        releaseReceiverIfUnheld(by: registration)
    }

    fileprivate func remove(_ registration: FakeRegistration) {
        let wasRemoved = registration.state.withLock { state in
            defer { state.isRemoved = true }
            return state.isRemoved
        }
        guard !wasRemoved else {
            record(.violation("registration \(registration.receiverName)/\(registration.destination) was removed twice"))
            return
        }
        record(.removed(receiver: registration.receiverName, destination: registration.destination))
        releaseQueueIfUnheld(by: registration)
        if let body = takeWhileRemoving() {
            MainActor.assumeIsolated(body)
        }
    }

    // SwiftIPCReceiverRegistration holds the adapter, so the receiver outlives the token even once it is removed.
    fileprivate func tokenWasDropped(of registration: FakeRegistration) {
        registration.state.withLock { $0.isTokenDropped = true }
        releaseReceiverIfUnheld(by: registration)
    }

    // A posted function holds the queue it is on until it has run.
    private func releaseQueueIfUnheld(by registration: FakeRegistration) {
        // Dropped once the lock is released.
        _ = registration.state.withLock { state in
            state.isRemoved && state.postedCount == 0 ? state.queueBackend.take() : nil
        }
    }

    private func releaseReceiverIfUnheld(by registration: FakeRegistration) {
        let releases = registration.state.withLock { state in
            guard state.isRemoved && state.isTokenDropped && state.postedCount == 0 && !state.isReleaseStarted else {
                return false
            }
            state.isReleaseStarted = true
            return true
        }
        guard releases else {
            return
        }
        // As SwiftMessageReceiver, which is destroyed on the main thread.
        if registration.queue == nil && !Thread.isMainThread {
            DispatchQueue.main.async { self.releaseReceiver(of: registration) }
        } else {
            releaseReceiver(of: registration)
        }
    }

    private func releaseReceiver(of registration: FakeRegistration) {
        // As destroying the adapter's dispatch target releases the entry; dropped once the lock is released.
        _ = registration.state.withLock { $0.entry.take() }
        record(.receiverReleased(receiver: registration.receiverName, destination: registration.destination))
        registration.state.withLock { $0.isReceiverReleased = true }
    }

    /// Yields, so that waiting handlers run, until `condition` holds, or fails the test once ten seconds have passed.
    @MainActor
    func waitUntil(_ condition: (FakeConnection) -> Bool, sourceLocation: SourceLocation = #_sourceLocation) async {
        await pollUntil({ condition(self) }, sourceLocation: sourceLocation)
    }

    /// Each break of the rule that a message owing a reply ends with exactly one reply or cancel, and each violation.
    var replyOutcomeProblems: [String] {
        outcomes.problems
    }

    var everyReplyEnded: Bool {
        outcomes.counts.values.allSatisfy { $0 >= 1 }
    }

    private enum ReplyKey: Hashable, CustomStringConvertible {
        case asynchronous(UInt64)
        case synchronous(UInt64)

        var description: String {
            switch self {
            case .asynchronous(let replyID): "the asynchronous reply \(replyID)"
            case .synchronous(let requestID): "the synchronous reply \(requestID)"
            }
        }
    }

    private var outcomes: (counts: [ReplyKey: Int], problems: [String]) {
        var counts: [ReplyKey: Int] = [:]
        var problems: [String] = []
        func count(_ key: ReplyKey) {
            guard let previous = counts[key] else {
                problems.append("\(key) was sent but is not owed")
                return
            }
            counts[key] = previous + 1
        }
        for event in events {
            switch event {
            case .dispatched(_, let flags, let replyID):
                let flags = IPCDispatchFlags(rawValue: flags)
                guard owesReply(flags) else {
                    continue
                }
                let key = flags.contains(.synchronous) ? ReplyKey.synchronous(replyID) : .asynchronous(replyID)
                if counts[key] != nil {
                    problems.append("\(key) is owed twice")
                }
                counts[key] = 0
            case .asyncReply(_, let replyID, _), .asyncReplyCancel(let replyID, _):
                count(.asynchronous(replyID))
            case .syncReply(let requestID, _), .syncReplyCancel(let requestID, _):
                count(.synchronous(requestID))
            case .violation(let text):
                problems.append(text)
            default:
                break
            }
        }
        for (key, count) in counts.sorted(by: { $0.key.description < $1.key.description }) where count != 1 {
            problems.append("\(key) ended with \(count) replies or cancels")
        }
        return (counts, problems)
    }

    /// Ends a test: waits for every owed reply and for the runtime to let go of the connection, then checks both, and that
    /// each work queue a receiver was registered on was released.
    @MainActor
    func expectEveryReplyEndedOnce(sourceLocation: SourceLocation = #_sourceLocation) async {
        let queues = registeredQueues
        await waitUntil(
            { fake in
                fake.everyReplyEnded && fake.heldTransportCount == 0 && fake.unreleasedReceiverCount == 0
                    && queues.allSatisfy { $0.isReleased }
            },
            sourceLocation: sourceLocation
        )
        #expect(replyOutcomeProblems == [], sourceLocation: sourceLocation)
        #expect(heldTransportCount == 0, "the runtime let go of the connection", sourceLocation: sourceLocation)
        #expect(liveRegistrationCount == 0, "every registration was removed", sourceLocation: sourceLocation)
        #expect(unreleasedReceiverCount == 0, "every receiver was released", sourceLocation: sourceLocation)
        #expect(queues.allSatisfy { $0.isReleased }, "every receiver's work queue was released", sourceLocation: sourceLocation)
    }
}

private func owesReply(_ flags: IPCDispatchFlags) -> Bool {
    !flags.isDisjoint(with: [.synchronous, .asynchronousReply])
}

/// Holds its receiver's adapter until it runs, as C++'s protected reference does.
struct FakePostedMessage: Sendable {
    fileprivate let registration: FakeRegistration?
    let name: IPCMessageName
    let body: [UInt8]
    let flags: IPCDispatchFlags
    let replyID: UInt64
}

/// The state of a receiver's adapter, which holds the Swift receiver's entry until the registration is removed, the runtime
/// has dropped its token and no posted message holds the adapter; FakeConnection acts on it.
private final class FakeRegistration: Sendable {
    struct State {
        var entry: IPCReceiverEntry<FakeTransport>?
        var queueBackend: FakeWorkQueueBackend?
        var isRemoved = false
        var isTokenDropped = false
        var postedCount = 0
        var isReleaseStarted = false
        var isReceiverReleased = false
    }

    let receiverName: UInt8
    let destination: UInt64
    // The queue a work-queue receiver's messages run on, or nil for the main thread.
    let queue: FakeWorkQueue?
    let state: Mutex<State>

    init(entry: IPCReceiverEntry<FakeTransport>, receiverName: UInt8, destination: UInt64, queue: FakeWorkQueueBackend?) {
        self.receiverName = receiverName
        self.destination = destination
        self.queue = queue?.queue
        state = Mutex(State(entry: entry, queueBackend: queue))
    }

    var isRemoved: Bool {
        state.withLock { $0.isRemoved }
    }

    var isReceiverReleased: Bool {
        state.withLock { $0.isReceiverReleased }
    }

    func isLive(_ receiverName: UInt8, _ destination: UInt64) -> Bool {
        !isRemoved && self.receiverName == receiverName && self.destination == destination
    }
}

// MARK: - The fake work queue

/// The calling thread's ID, which no other thread has for the life of the process.
func currentThreadID() -> UInt64 {
    var identifier: UInt64 = 0
    // Writes only the calling thread's ID, through a pointer that is valid for the call.
    unsafe pthread_threadid_np(nil, &identifier)
    return identifier
}

/// Blocks the threads that wait on it, each until it is opened once.
final class FakeGate: Sendable {
    private let semaphore = DispatchSemaphore(value: 0)

    func open() {
        semaphore.signal()
    }

    func wait() {
        semaphore.wait()
    }
}

/// A C++ WorkQueue, as the tests see one: a thread of its own that runs posted functions one at a time, in order, until
/// its backend, which is all the runtime holds of it, is released.
final class FakeWorkQueue: Sendable {
    private struct State {
        var functions: [@Sendable () -> Void] = []
        var threadID: UInt64 = 0
        var functionsRun = 0
        var isReleased = false
    }

    let name: String
    private let state = Mutex(State())
    private let wakeUp = DispatchSemaphore(value: 0)

    fileprivate init(name: String) {
        self.name = name
        let started = DispatchSemaphore(value: 0)
        Foundation.Thread { [self] in
            state.withLock { $0.threadID = currentThreadID() }
            started.signal()
            serve()
        }
        .start()
        // So that threadID and isCurrent are right from the start.
        started.wait()
    }

    static func of(_ queue: IPCWorkQueue<FakeWorkQueueBackend>) -> FakeWorkQueue {
        queue.backend.queue
    }

    var threadID: UInt64 {
        state.withLock { $0.threadID }
    }

    var isCurrent: Bool {
        threadID == currentThreadID()
    }

    /// Whether the runtime, each registration on the queue and each function posted through its backend has let go of it.
    var isReleased: Bool {
        state.withLock { $0.isReleased }
    }

    var functionsRun: Int {
        state.withLock { $0.functionsRun }
    }

    /// Posts `function` to run on the queue's thread after every function posted before it.
    func dispatch(_ function: @escaping @Sendable () -> Void) {
        let isPosted = state.withLock { state in
            guard !state.isReleased else {
                return false
            }
            state.functions.append(function)
            return true
        }
        // Only a test's own call comes here without the backend, which whoever posts through it holds.
        precondition(isPosted, "a function was posted to \(name) after its backend was released")
        wakeUp.signal()
    }

    func runAndWait(_ function: @escaping @Sendable () -> Void) {
        let done = DispatchSemaphore(value: 0)
        dispatch {
            function()
            done.signal()
        }
        done.wait()
    }

    /// Busies the queue's thread until the returned gate is opened, so that what is posted meanwhile waits behind it.
    func block() -> FakeGate {
        let gate = FakeGate()
        let entered = DispatchSemaphore(value: 0)
        dispatch {
            entered.signal()
            gate.wait()
        }
        entered.wait()
        return gate
    }

    fileprivate func backendWasReleased() {
        state.withLock { $0.isReleased = true }
        // Wakes the thread with no function to run, which ends it.
        wakeUp.signal()
    }

    private func serve() {
        while true {
            wakeUp.wait()
            let function = state.withLock { state in
                state.functions.isEmpty ? nil : state.functions.removeFirst()
            }
            guard let function else {
                return
            }
            function()
            state.withLock { $0.functionsRun += 1 }
        }
    }
}

extension IPCWorkQueue<FakeWorkQueueBackend> {
    /// On a fake queue of its own; in WebKit, a queue made by name is on a WorkQueue.
    convenience init(name: StaticString) {
        self.init(backend: FakeWorkQueueBackend(FakeWorkQueue(name: name.description)))
    }
}

/// Polls `condition`, yielding and then sleeping, until it holds, or fails the test once ten seconds have passed: handlers on
/// a work queue run on the queue's thread, not when the caller yields.
func pollUntil(_ condition: () -> Bool, sourceLocation: SourceLocation = #_sourceLocation) async {
    let deadline = ContinuousClock.now + .seconds(10)
    var yields = 0
    while ContinuousClock.now < deadline {
        if condition() {
            return
        }
        yields += 1
        if yields < 10_000 {
            await Task.yield()
        } else {
            try? await Task.sleep(for: .milliseconds(1))
        }
    }
    if !condition() {
        Issue.record("the condition did not hold within ten seconds", sourceLocation: sourceLocation)
    }
}

// MARK: - What the runtime holds

// Each is a small object of its own, so that the fake it stands for sees, when it is deallocated, that the runtime let go.

final class FakeTransport: IPCConnectionTransport {
    private let connection: FakeConnection

    fileprivate init(_ connection: FakeConnection) {
        self.connection = connection
        connection.transportWasMade()
    }

    deinit {
        connection.transportWasDropped()
    }

    func isFeatureEnabled(_ feature: IPCFeature) -> Bool {
        connection.isFeatureEnabled(feature.index)
    }

    func markDispatchedMessageInvalid(_ name: IPCMessageName, reason: StaticString) {
        connection.markDispatchedMessageInvalid(name.rawValue, reason: reason.description)
    }

    func reportInvalidMessage(_ name: IPCMessageName, reason: StaticString) {
        connection.record(.reportedInvalid(message: name.rawValue, reason: reason.description))
    }

    func logFailedCheck(_ check: IPCFailedCheck) {
        connection.record(
            FakeFailedCheck(
                reason: check.reason.description,
                function: check.function.description,
                file: check.file.description,
                line: check.line
            )
        )
    }

    func sendReply(_ body: RawSpan, kind: IPCReplyKind, replyID: UInt64) {
        // Copied during the call, as C++ does: the bytes are the caller's.
        let body = copiedBytes(of: body)
        switch kind {
        case .asynchronous(let replyName):
            connection.record(.asyncReply(name: replyName.rawValue, replyID: replyID, body: body))
        case .synchronous:
            connection.record(.syncReply(requestID: replyID, body: body))
        }
    }

    func sendReplyCancel(kind: IPCReplyKind, replyID: UInt64) {
        switch kind {
        case .asynchronous:
            connection.record(.asyncReplyCancel(replyID: replyID, by: .swift))
        case .synchronous:
            connection.record(.syncReplyCancel(requestID: replyID, by: .swift))
        }
    }

    @MainActor
    func addMainThreadReceiver(
        _ entry: IPCReceiverEntry<FakeTransport>,
        receiverName: IPCReceiverName,
        destinationID: UInt64
    ) -> FakeRegistrationToken {
        connection.register(entry, receiverName: receiverName.rawValue, destination: destinationID)
    }

    @MainActor
    func addWorkQueueReceiver(
        _ entry: IPCReceiverEntry<FakeTransport>,
        queue: FakeWorkQueueBackend,
        receiverName: IPCReceiverName,
        destinationID: UInt64
    ) -> FakeRegistrationToken {
        connection.register(entry, receiverName: receiverName.rawValue, destination: destinationID, queue: queue)
    }
}

final class FakeRegistrationToken: IPCRegistrationToken {
    private let registration: FakeRegistration
    private let connection: FakeConnection

    fileprivate init(_ registration: FakeRegistration, on connection: FakeConnection) {
        self.registration = registration
        self.connection = connection
    }

    deinit {
        connection.tokenWasDropped(of: registration)
    }

    func remove() {
        connection.remove(registration)
    }
}

final class FakeWorkQueueBackend: IPCWorkQueueBackend {
    fileprivate let queue: FakeWorkQueue

    fileprivate init(_ queue: FakeWorkQueue) {
        self.queue = queue
    }

    deinit {
        queue.backendWasReleased()
    }

    func dispatch(_ function: @escaping @Sendable () -> Void) {
        queue.dispatch {
            // Holds the backend until the function has run, as WorkQueue::dispatch's protectedThis.
            withExtendedLifetime(self, function)
        }
    }

    var isCurrent: Bool {
        queue.isCurrent
    }
}

#endif
#endif
