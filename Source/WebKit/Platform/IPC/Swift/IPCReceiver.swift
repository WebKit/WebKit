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

/// For the receivers the transport dispatches on the main thread.
@MainActor
protocol IPCMainActorReceiver<Transport>: AnyObject, Sendable {
    /// What carries the connections it is registered on.
    associatedtype Transport: IPCConnectionTransport

    nonisolated static var receiverName: IPCReceiverName { get }
    /// Generated. A handler must be the only method with its name: of a plain one and an async one, Swift silently picks the plain one.
    func didReceive(_ message: inout IPCIncomingMessage<Transport>)
}

/// Its executor must be the work queue it stores.
protocol IPCActorReceiver<Transport, Queue>: Actor {
    /// What carries the connections it is registered on.
    associatedtype Transport: IPCConnectionTransport

    associatedtype Queue: SerialExecutor
    /// The same queue on every read, kept for the actor's life: the actor's executor is an unowned reference to it.
    nonisolated var queue: Queue { get }

    static var receiverName: IPCReceiverName { get }
    /// As in IPCMainActorReceiver.
    func didReceive(_ message: inout IPCIncomingMessage<Transport>)
}

extension IPCActorReceiver {
    nonisolated var unownedExecutor: UnownedSerialExecutor {
        // FIXME (rdar://196208917): An actor has no safe way to name its executor.
        // The actor keeps its queue for its whole life, so the unowned reference never outlives the queue.
        unsafe queue.asUnownedSerialExecutor()
    }
}

/// What a transport holds for each registered receiver, and dispatches the receiver's messages to.
final class IPCReceiverEntry<Transport: IPCConnectionTransport>: Sendable {
    let scope = IPCHandlerScope()
    private let connection: IPCConnection<Transport>
    private let enter: @Sendable (inout IPCIncomingMessage<Transport>) -> Void
    private let isMainActor: Bool

    init(_ receiver: some IPCMainActorReceiver<Transport>, on connection: IPCConnection<Transport>) {
        self.connection = connection
        enter = { message in
            // The transport dispatches a main-thread receiver's messages on the main thread.
            MainActor.assumeIsolated {
                receiver.didReceive(&message)
            }
        }
        isMainActor = true
    }

    init(_ receiver: some IPCActorReceiver<Transport, IPCWorkQueue<Transport.WorkQueue>>, on connection: IPCConnection<Transport>) {
        self.connection = connection
        enter = { message in
            // Traps in every build unless the transport dispatched on the actor's executor, which an actor can override.
            receiver.assumeIsolated { receiver in
                receiver.didReceive(&message)
            }
        }
        isMainActor = false
    }

    deinit {
        if isMainActor {
            // The receiver dies with the entry, which the transport releases on the main thread.
            MainActor.preconditionIsolated("a main-thread receiver was released off the main thread")
        }
    }

    /// One message, on the receiver's thread; returns whether its reply was claimed, which the transport then leaves to the runtime.
    func dispatch(name: IPCMessageName, flags: IPCDispatchFlags, replyID: UInt64, body: RawSpan) -> Bool {
        // The transport still dispatches what it posted before the removal; left unclaimed, an owed reply is cancelled by it.
        guard !scope.isInvalidated else {
            return false
        }
        var message = IPCIncomingMessage(name: name, body: body, connection: connection, flags: flags, replyID: replyID, scope: scope)
        enter(&message)
        return message.isReplyClaimed
    }
}

/// Keeps a receiver registered until it is invalidated or dropped, which removes the receiver and cancels its waiting handlers.
final class IPCReceiverRegistration<Transport: IPCConnectionTransport>: Sendable {
    // Optional only so that invalidate can take it exactly once.
    private let token: Mutex<Transport.RegistrationToken?>
    private let scope: IPCHandlerScope

    init(_ token: Transport.RegistrationToken, scope: IPCHandlerScope) {
        self.token = Mutex(token)
        self.scope = scope
    }

    deinit {
        invalidate()
    }

    /// How many of the receiver's async handlers have not returned.
    var trackedHandlerCount: Int {
        scope.trackedCount
    }

    /// Cancels the receiver's waiting handlers, each of which still ends its reply; afterwards no async handler starts.
    func invalidate() {
        // Scoped, so that the token is dropped, and the transport can release the receiver, before the handlers are cancelled.
        do {
            guard let token = token.withLock({ $0.take() }) else {
                return
            }
            // First, so that no dispatch ordered after this reaches the receiver, even one the transport posted before the removal.
            scope.invalidate()
            token.remove()
        }
        scope.cancelAll()
    }
}

#endif
#endif
