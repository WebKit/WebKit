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

protocol IPCMessage: ~Copyable, SendableMetatype {
    associatedtype Reply
    associatedtype Handler
    associatedtype AsyncHandler

    static var name: IPCMessageName { get }
    init(from decoder: inout IPCDecoder) throws(IPCDecodingFailure)
    borrowing func encode(to encoder: inout IPCEncoder)

    consuming func apply(_ handler: Handler) throws(IPCHandlerError) -> Reply
    consuming func apply(_ handler: AsyncHandler) async throws(IPCHandlerError) -> Reply
}

protocol IPCMessageWithoutReply: IPCMessage, ~Copyable where Reply == Void {}

protocol IPCReplyingMessage: IPCMessage, ~Copyable {
    static var replyKind: IPCReplyKind { get }

    static func encodeReply(_ reply: consuming Reply, to encoder: inout IPCEncoder)
    static func decodeReply(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> Reply
}

/// `-> (...)` in .messages.in, whose reply arrives later as a message of its own.
protocol IPCMessageWithReply: IPCReplyingMessage, ~Copyable {
    static var replyName: IPCMessageName { get }
}

extension IPCMessageWithReply where Self: ~Copyable {
    static var replyKind: IPCReplyKind { .asynchronous(replyName: replyName) }
}

protocol IPCSynchronousMessage: IPCReplyingMessage, ~Copyable {
    /// `NotStreamEncodableReply` in .messages.in turns it off.
    static var isReplyStreamEncodable: Bool { get }
}

extension IPCSynchronousMessage where Self: ~Copyable {
    static var replyKind: IPCReplyKind { .synchronous }

    static var isReplyStreamEncodable: Bool { false }
}

enum IPCReplyKind: Sendable, Equatable {
    /// Matched to the request by its reply ID.
    case asynchronous(replyName: IPCMessageName)

    case synchronous

    var dispatchFlags: IPCDispatchFlags {
        switch self {
        case .asynchronous: .asynchronousReply
        case .synchronous: .synchronous
        }
    }
}

#endif
#endif
