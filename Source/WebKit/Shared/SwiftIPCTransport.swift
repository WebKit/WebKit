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

// The Span overloads that Swift generates for C++ functions need it.
private import CxxStdlib
import WebKit_Internal
import wtf

// The Swift IPC runtime's transport over C++. Only this file, the testers' factory and the runtime's Interop folder name C++ types.

/// An IPC::Connection, as the runtime uses one.
final class IPCCxxConnection: IPCConnectionTransport {
    private let handle: IPC.SwiftIPCConnectionHandle

    init(_ handle: IPC.SwiftIPCConnectionHandle) {
        self.handle = handle
    }

    func isFeatureEnabled(_ feature: IPCFeature) -> Bool {
        handle.isFeatureEnabled(feature.index)
    }

    func markDispatchedMessageInvalid(_ name: IPCMessageName, reason: StaticString) {
        handle.markDispatchedMessageInvalid(name.rawValue, WTF.String(reason.description))
    }

    func reportInvalidMessage(_ name: IPCMessageName, reason: StaticString) {
        handle.reportInvalidMessage(name.rawValue, WTF.String(reason.description))
    }

    func logFailedCheck(_ check: IPCFailedCheck) {
        // As a failed MESSAGE_CHECK is logged, and with its CRASH_IF_TESTING.
        IPC.Connection.logFailedMessageCheck(
            WTF.String(check.reason.description),
            WTF.String(check.function.description),
            WTF.String(check.file.description),
            UInt32(truncatingIfNeeded: check.line)
        )
    }

    func sendReply(_ body: RawSpan, kind: IPCReplyKind, replyID: UInt64) {
        let bytes = Span<UInt8>(viewing: body)
        switch kind {
        case .asynchronous(let replyName):
            handle.sendAsyncReply(replyName.rawValue, replyID, bytes)
        case .synchronous:
            handle.sendSyncReply(replyID, bytes)
        }
    }

    func sendReplyCancel(kind: IPCReplyKind, replyID: UInt64) {
        switch kind {
        case .asynchronous:
            handle.sendAsyncReplyCancel(replyID)
        case .synchronous:
            handle.sendSyncReplyCancel(replyID)
        }
    }

    @MainActor
    func addMainThreadReceiver(
        _ entry: IPCReceiverEntry<IPCCxxConnection>,
        receiverName: IPCReceiverName,
        destinationID: UInt64
    ) -> IPC.SwiftIPCReceiverRegistration {
        handingOver(IPCDispatchTarget(entry)) {
            handle.addMainThreadReceiver(receiverName.rawValue, destinationID).get()
        }
    }

    @MainActor
    func addWorkQueueReceiver(
        _ entry: IPCReceiverEntry<IPCCxxConnection>,
        queue: IPCCxxWorkQueue,
        receiverName: IPCReceiverName,
        destinationID: UInt64
    ) -> IPC.SwiftIPCReceiverRegistration {
        handingOver(IPCDispatchTarget(entry)) {
            handle.addWorkQueueReceiver(queue.queue, receiverName.rawValue, destinationID).get()
        }
    }
}

extension IPCConnection<IPCCxxConnection> {
    convenience init(_ handle: IPC.SwiftIPCConnectionHandle) {
        self.init(transport: IPCCxxConnection(handle))
    }
}

/// What a C++ adapter holds for a registered receiver and calls for each of its messages; dropping it releases the entry.
@_expose(Cxx)
final class IPCDispatchTarget: Sendable {
    private let entry: IPCReceiverEntry<IPCCxxConnection>

    fileprivate init(_ entry: IPCReceiverEntry<IPCCxxConnection>) {
        self.entry = entry
    }

    /// Returns whether Swift claimed the message's reply, which the adapter then leaves to Swift.
    @used
    func dispatch(header: IPC.SwiftIPCMessageHeader, body: IPC.SwiftIPCMessageBody) -> Bool {
        // Only C++ knows that the bytes live until this returns.
        let bytes = unsafe Span(_unsafeCxxSpan: body)
        let flags: IPCDispatchFlags =
            switch header.expectedReply {
            case .Synchronous: .synchronous
            case .Asynchronous: .asynchronousReply
            default: []
            }
        return entry.dispatch(
            name: IPCMessageName(rawValue: header.name),
            flags: flags,
            replyID: header.replyID,
            body: bytes.bytes
        )
    }
}

// FIXME (rdar://163107752): C++ cannot receive a Swift object as an argument, so its registration functions collect the target from here.
@MainActor
private var dispatchTargetBeingRegistered: IPCDispatchTarget?

@MainActor
private func handingOver<Registration>(_ target: IPCDispatchTarget, _ register: () -> Registration) -> Registration {
    precondition(dispatchTargetBeingRegistered == nil, "a receiver was registered during another's registration")
    dispatchTargetBeingRegistered = target
    let registration = register()
    precondition(dispatchTargetBeingRegistered == nil, "C++ registered a receiver without collecting its dispatch target")
    return registration
}

@_expose(Cxx)
@used
func takeIPCDispatchTargetBeingRegistered() -> IPCDispatchTarget {
    // Traps unless on the main thread, where the registration functions run.
    MainActor.assumeIsolated {
        guard let target = dispatchTargetBeingRegistered.take() else {
            preconditionFailure("C++ collected a dispatch target while no receiver was being registered")
        }
        return target
    }
}

extension IPC.SwiftIPCReceiverRegistration: IPCRegistrationToken {}

/// A WTF::WorkQueue, as the runtime uses one.
final class IPCCxxWorkQueue: IPCWorkQueueBackend {
    fileprivate let queue: WTF.WorkQueue

    /// `name` must be ASCII.
    init(name: StaticString) {
        queue = WTF.WorkQueue.create(WTF.ASCIILiteral(name)).get()
    }

    func dispatch(_ function: @escaping @Sendable () -> Void) {
        queue.dispatch(consuming: .sendable(function))
    }

    var isCurrent: Bool {
        queue.isCurrent()
    }
}

extension IPCWorkQueue<IPCCxxWorkQueue> {
    /// `name` must be ASCII.
    convenience init(name: StaticString) {
        self.init(backend: IPCCxxWorkQueue(name: name))
    }
}

#endif
#endif
