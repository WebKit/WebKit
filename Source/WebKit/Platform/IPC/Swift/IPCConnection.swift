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

/// The connection a receiver's messages come from, over the transport that carries them.
final class IPCConnection<Transport: IPCConnectionTransport>: Sendable {
    let transport: Transport

    init(transport: Transport) {
        self.transport = transport
    }

    /// One registration per receiver name and destination at a time, 0 matching every destination; its messages are ordered
    /// only among themselves, and a synchronous one waits while the main thread waits for a synchronous reply.
    ///
    /// Its messages do not count towards the pending messages for which a connection terminates a sender that floods it.
    @MainActor
    func addReceiver(_ receiver: some IPCMainActorReceiver<Transport>, destination: UInt64) -> IPCReceiverRegistration<Transport> {
        let entry = IPCReceiverEntry(receiver, on: self)
        let token = transport.addMainThreadReceiver(entry, receiverName: type(of: receiver).receiverName, destinationID: destination)
        // The transport keeps the receiver alive until this is invalidated or dropped, so a receiver that alone owns it must invalidate it.
        return IPCReceiverRegistration(token, scope: entry.scope)
    }

    /// One registration per name and destination, as above; the actor's handlers, on its queue, can run before this returns.
    @MainActor
    func addReceiver(
        _ receiver: some IPCActorReceiver<Transport, IPCWorkQueue<Transport.WorkQueue>>,
        destination: UInt64
    ) -> IPCReceiverRegistration<Transport> {
        let queue = receiver.queue
        // The actor's executor is an unowned reference to its queue, so a queue made on each read is freed while still in use.
        precondition(queue === receiver.queue, "an actor receiver's queue must be the same queue on every read")
        let entry = IPCReceiverEntry(receiver, on: self)
        let token = transport.addWorkQueueReceiver(
            entry,
            queue: queue.backend,
            receiverName: type(of: receiver).receiverName,
            destinationID: destination
        )
        // As for a main-thread receiver.
        return IPCReceiverRegistration(token, scope: entry.scope)
    }
}

#endif
#endif
