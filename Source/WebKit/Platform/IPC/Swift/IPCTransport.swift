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

/// What the runtime needs of a connection: IPC::Connection in WebKit, a fake in the runtime's own tests.
protocol IPCConnectionTransport: Sendable {
    associatedtype WorkQueue: IPCWorkQueueBackend
    associatedtype RegistrationToken: IPCRegistrationToken

    /// Whether the web process's preferences enable `feature`.
    func isFeatureEnabled(_ feature: IPCFeature) -> Bool

    /// Only during the dispatch of the message, on its thread.
    func markDispatchedMessageInvalid(_ name: IPCMessageName, reason: StaticString)

    /// Any thread, for a failure of an async handler, during its dispatch or after.
    func reportInvalidMessage(_ name: IPCMessageName, reason: StaticString)

    /// Any thread, for a handler's failed check; its message is marked or reported as well.
    func logFailedCheck(_ check: IPCFailedCheck)

    /// Any thread; the caller owes the reply and ends it once, here or with a cancel.
    func sendReply(_ body: RawSpan, kind: IPCReplyKind, replyID: UInt64)
    func sendReplyCancel(kind: IPCReplyKind, replyID: UInt64)

    /// The transport dispatches the entry's messages on the main thread, and releases the entry there.
    @MainActor
    func addMainThreadReceiver(_ entry: IPCReceiverEntry<Self>, receiverName: IPCReceiverName, destinationID: UInt64) -> RegistrationToken

    /// The transport dispatches the entry's messages on `queue`.
    @MainActor
    func addWorkQueueReceiver(
        _ entry: IPCReceiverEntry<Self>,
        queue: WorkQueue,
        receiverName: IPCReceiverName,
        destinationID: UInt64
    ) -> RegistrationToken
}

/// A registered receiver, which the transport may keep alive until this is dropped.
protocol IPCRegistrationToken: Sendable {
    /// Any thread, once: nothing is posted to the receiver afterwards.
    func remove()
}

/// What an IPCWorkQueue runs its jobs on: a WTF::WorkQueue in WebKit.
protocol IPCWorkQueueBackend: Sendable {
    /// Runs every function it is given, one at a time, in order.
    func dispatch(_ function: @escaping @Sendable () -> Void)
    var isCurrent: Bool { get }
}

#endif
#endif
