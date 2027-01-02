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

/// Whether a message's sender waits for a reply, and of which kind.
struct IPCDispatchFlags: OptionSet, Sendable {
    let rawValue: UInt8

    static var synchronous: IPCDispatchFlags { IPCDispatchFlags(rawValue: 1 << 0) }
    static var asynchronousReply: IPCDispatchFlags { IPCDispatchFlags(rawValue: 1 << 1) }
}

/// Cannot outlive the dispatch it was made for.
struct IPCIncomingMessage<Transport: IPCConnectionTransport>: ~Copyable, ~Escapable {
    let name: IPCMessageName
    private var decoder: IPCDecoder
    let connection: IPCConnection<Transport>
    private let flags: IPCDispatchFlags
    private let replyID: UInt64
    private let scope: IPCHandlerScope
    private var isHandled = false
    /// Whether the runtime now owes the reply; the transport learns it when the dispatch returns.
    private(set) var isReplyClaimed = false

    @_lifetime(copy body)
    init(
        name: IPCMessageName,
        body: RawSpan,
        connection: IPCConnection<Transport>,
        flags: IPCDispatchFlags,
        replyID: UInt64,
        scope: IPCHandlerScope
    ) {
        self.name = name
        decoder = IPCDecoder(body)
        self.connection = connection
        self.flags = flags
        self.replyID = replyID
        self.scope = scope
    }

    /// Whether the web process's preferences enable `feature` (`EnabledBy` in .messages.in).
    func isEnabled(_ feature: IPCFeature) -> Bool {
        connection.transport.isFeatureEnabled(feature)
    }

    mutating func unknownMessage() {
        beginHandling()
        markInvalid("the receiver has no handler for this message")
    }

    mutating func disabledMessage() {
        beginHandling()
        markInvalid("the message is disabled by its EnabledBy preference")
    }

    /// The transport then leaves the reply or cancel to the returned sink.
    mutating func claimReply<M: IPCReplyingMessage & ~Copyable>(_: M.Type) -> IPCReplySink<Transport> {
        // Otherwise the sink would send a reply that nobody owes.
        precondition(
            name == M.name && flags.intersection([.synchronous, .asynchronousReply]) == M.replyKind.dispatchFlags,
            "a reply is claimed only as that of the message that owes it"
        )
        beginHandling()
        return claimDecodedReply(M.self)
    }

    // A hand-written didReceive could otherwise handle a message twice, and reply twice.
    private mutating func beginHandling() {
        precondition(!isHandled, "a message is handled once")
        isHandled = true
    }

    private mutating func claimDecodedReply<M: IPCReplyingMessage & ~Copyable>(_: M.Type) -> IPCReplySink<Transport> {
        isReplyClaimed = true
        return IPCReplySink(connection: connection, kind: M.replyKind, replyID: replyID, messageName: name)
    }

    // An IPCIncomingMessage exists only during its dispatch, on its thread, which is when the transport can mark it.
    private func markInvalid(_ reason: StaticString) {
        connection.transport.markDispatchedMessageInvalid(name, reason: reason)
    }

    // Flags for another reply kind mean the sender expects a reply this message cannot give.
    private mutating func decode<M: IPCMessage & ~Copyable>(_: M.Type, sentWith replyFlags: IPCDispatchFlags) -> M? {
        beginHandling()
        guard flags.intersection([.synchronous, .asynchronousReply]) == replyFlags else {
            markInvalid("the reply flags do not match the message's reply type")
            return nil
        }
        do {
            return try M(from: &decoder)
        } catch {
            markInvalid("the message could not be decoded")
            return nil
        }
    }

    // Claimed only once there is a reply, so that a handler that throws leaves the cancel to the transport.
    private mutating func replyDuringDispatch<M: IPCReplyingMessage & ~Copyable>(_ reply: consuming M.Reply, as _: M.Type) {
        isReplyClaimed = true
        var encoder = IPCEncoder()
        M.encodeReply(reply, to: &encoder)
        connection.transport.sendReply(encoder.bytes, kind: M.replyKind, replyID: replyID)
    }

    private func failDuringDispatch(_ error: IPCHandlerError) {
        if case .invalidMessage(let check) = error.kind {
            connection.transport.logFailedCheck(check)
            markInvalid(check.reason)
        }
    }
}

// MARK: - Handlers that return before the dispatch does

extension IPCIncomingMessage {
    mutating func handle<M: IPCMessageWithoutReply & ~Copyable>(_: M.Type, _ handler: M.Handler) {
        guard let message = decode(M.self, sentWith: []) else {
            return
        }
        do {
            try message.apply(handler)
        } catch {
            failDuringDispatch(error)
        }
    }

    mutating func handleWithReply<M: IPCReplyingMessage & ~Copyable>(_: M.Type, _ handler: M.Handler) {
        guard let message = decode(M.self, sentWith: M.replyKind.dispatchFlags) else {
            return
        }
        do {
            let reply = try message.apply(handler)
            replyDuringDispatch(reply, as: M.self)
        } catch {
            failDuringDispatch(error)
        }
    }
}

// MARK: - Async handlers, started inline, which can finish after the dispatch returns

extension IPCIncomingMessage {
    mutating func handle<M: IPCMessageWithoutReply & ~Copyable>(
        _: M.Type,
        _ handler: M.AsyncHandler,
        isolation: isolated any Actor = #isolation
    ) {
        guard let message = decode(M.self, sentWith: []) else {
            return
        }
        // An escaping closure cannot consume a noncopyable capture, but it can take it out of an optional variable.
        var pending: M? = consume message
        let connection = self.connection
        let messageName = name
        scope.start(isolation: isolation) {
            guard let message = pending.take() else {
                return
            }
            do throws(IPCHandlerError) {
                try await message.apply(handler)
            } catch {
                connection.reportFailure(error, of: messageName)
            }
        }
    }

    mutating func handleWithReply<M: IPCReplyingMessage & ~Copyable>(
        _: M.Type,
        _ handler: M.AsyncHandler,
        isolation: isolated any Actor = #isolation
    ) {
        guard let message = decode(M.self, sentWith: M.replyKind.dispatchFlags) else {
            return
        }
        // As above.
        var pending: M? = consume message
        // Dropped unsent, which cancels the reply, when the scope does not start the handler.
        let sink = claimDecodedReply(M.self)
        scope.start(isolation: isolation) {
            guard let message = pending.take() else {
                return
            }
            do throws(IPCHandlerError) {
                let reply = try await message.apply(handler)
                sink.send(reply, as: M.self)
            } catch {
                sink.fail(error)
            }
        }
    }
}

// MARK: - Replies that can be sent after the dispatch returns

/// Sends exactly one reply or cancel, the cancel if it is dropped unsent.
final class IPCReplySink<Transport: IPCConnectionTransport>: Sendable {
    private let connection: IPCConnection<Transport>
    private let kind: IPCReplyKind
    private let replyID: UInt64
    private let messageName: IPCMessageName
    private let isFinished = Atomic(false)

    fileprivate init(connection: IPCConnection<Transport>, kind: IPCReplyKind, replyID: UInt64, messageName: IPCMessageName) {
        self.connection = connection
        self.kind = kind
        self.replyID = replyID
        self.messageName = messageName
    }

    deinit {
        cancel()
    }

    /// Does nothing if the reply has already ended.
    func send<M: IPCReplyingMessage & ~Copyable>(_ reply: consuming M.Reply, as _: M.Type) {
        guard finish() else {
            return
        }
        var encoder = IPCEncoder()
        M.encodeReply(reply, to: &encoder)
        connection.transport.sendReply(encoder.bytes, kind: kind, replyID: replyID)
    }

    /// Does nothing if the reply has already ended.
    func cancel() {
        guard finish() else {
            return
        }
        connection.transport.sendReplyCancel(kind: kind, replyID: replyID)
    }

    /// Only for an async handler that threw, during its dispatch or after.
    func fail(_ error: IPCHandlerError) {
        connection.reportFailure(error, of: messageName)
        cancel()
    }

    private func finish() -> Bool {
        !isFinished.exchange(true, ordering: .relaxed)
    }
}

extension IPCConnection {
    // An async handler can fail after its dispatch has returned, when there is no dispatched message left to mark.
    fileprivate func reportFailure(_ error: IPCHandlerError, of messageName: IPCMessageName) {
        if case .invalidMessage(let check) = error.kind {
            transport.logFailedCheck(check)
            transport.reportInvalidMessage(messageName, reason: check.reason)
        }
    }
}

#endif
#endif
