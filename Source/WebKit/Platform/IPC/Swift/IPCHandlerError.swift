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

/// A handler's failed check and where it is, which a transport logs as a failed MESSAGE_CHECK is logged.
struct IPCFailedCheck: Sendable {
    let reason: StaticString
    let function: StaticString
    let file: StaticString
    let line: UInt
}

struct IPCHandlerError: Error {
    enum Kind: Sendable {
        case invalidMessage(IPCFailedCheck)
        case cancelled
        case deferred
    }

    let kind: Kind

    /// For a handler stopped by its receiver's removal; the sender gets the cancel reply.
    static var cancelled: IPCHandlerError { IPCHandlerError(kind: .cancelled) }

    /// A stream handler cannot handle the message yet; outside a stream the message is dropped as if cancelled.
    static var deferred: IPCHandlerError { IPCHandlerError(kind: .deferred) }
}

/// The Swift spelling of MESSAGE_CHECK: a failed check fails the message, and the transport terminates its sender.
func checkMessage(
    _ reason: StaticString = "",
    function: StaticString = #function,
    file: StaticString = #fileID,
    line: UInt = #line,
    _ condition: () -> Bool
) throws(IPCHandlerError) {
    guard condition() else {
        throw IPCHandlerError(kind: .invalidMessage(IPCFailedCheck(reason: reason, function: function, file: file, line: line)))
    }
}

func checkedMessageValue<Value>(
    _ value: Value?,
    _ reason: StaticString = "",
    function: StaticString = #function,
    file: StaticString = #fileID,
    line: UInt = #line
) throws(IPCHandlerError) -> Value {
    guard let value else {
        throw IPCHandlerError(kind: .invalidMessage(IPCFailedCheck(reason: reason, function: function, file: file, line: line)))
    }
    return value
}

struct IPCUntrusted<Value: ~Copyable>: ~Copyable {
    private var value: Value

    init(_ value: consuming Value) {
        self.value = value
    }

    consuming func validated(
        function: StaticString = #function,
        file: StaticString = #fileID,
        line: UInt = #line,
        _ check: (borrowing Value) -> Bool
    ) throws(IPCHandlerError) -> Value {
        guard check(value) else {
            let reason: StaticString = "an untrusted value failed its check"
            throw IPCHandlerError(kind: .invalidMessage(IPCFailedCheck(reason: reason, function: function, file: file, line: line)))
        }
        return value
    }
}

#endif
#endif
