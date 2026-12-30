//
// Copyright (C) 2021-2023 Apple Inc. All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions
// are met:
// 1.  Redistributions of source code must retain the above copyright
// notice, this list of conditions and the following disclaimer.
// 2.  Redistributions in binary form must reproduce the above copyright
// notice, this list of conditions and the following disclaimer in the
// documentation and/or other materials provided with the distribution.
//
// THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND
// ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
// WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
// DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR
// ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
// DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
// SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
// CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
// OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
//

#if compiler(>=6.5)
#if ENABLE_SWIFT_IPC
#if ENABLE_TEST_CONDITION

import wtf

enum TestWithSwiftIPCMessagesOnlyMessages {
    struct Notify: IPCMessageWithoutReply {
        static var name: IPCMessageName { IPCMessageName(rawValue: 70) }
        typealias Reply = Void
        typealias Handler = (UInt32) throws(IPCHandlerError) -> Reply
        typealias HandlerWithConnection<Connection> = (Connection, UInt32) throws(IPCHandlerError) -> Reply
        typealias AsyncHandler = (UInt32) async throws(IPCHandlerError) -> Reply
        typealias AsyncHandlerWithConnection<Connection> = (Connection, UInt32) async throws(IPCHandlerError) -> Reply

        var value: UInt32

        init(value: UInt32) {
            self.value = value
        }

        init(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) {
            let value = try IPCWire.Scalar<UInt32>.decode(from: &decoder)
            self.init(value: value)
        }

        borrowing func encode(to encoder: inout IPCEncoder) {
            IPCWire.Scalar<UInt32>.encode(self.value, to: &encoder)
        }

        consuming func apply(_ handler: Handler) throws(IPCHandlerError) -> Reply {
            try handler(self.value)
        }

        consuming func apply(_ handler: AsyncHandler) async throws(IPCHandlerError) -> Reply {
            try await handler(self.value)
        }

        static func bind<Transport>(_ handler: @escaping Handler, to _: IPCConnection<Transport>) -> Handler {
            handler
        }

        static func bind<Transport>(
            _ handler: @escaping HandlerWithConnection<IPCConnection<Transport>>,
            to connection: IPCConnection<Transport>
        ) -> Handler {
            { try handler(connection, $0) }
        }

        static func bind<Transport>(_ handler: @escaping AsyncHandler, to _: IPCConnection<Transport>) -> AsyncHandler {
            handler
        }

        static func bind<Transport>(
            _ handler: @escaping AsyncHandlerWithConnection<IPCConnection<Transport>>,
            to connection: IPCConnection<Transport>
        ) -> AsyncHandler {
            { try await handler(connection, $0) }
        }
    }

    struct Query: IPCMessageWithReply {
        static var name: IPCMessageName { IPCMessageName(rawValue: 166) }
        static var replyName: IPCMessageName { IPCMessageName(rawValue: 71) }
        typealias Reply = Bool
        typealias Handler = (WTF.String) throws(IPCHandlerError) -> Reply
        typealias HandlerWithConnection<Connection> = (Connection, WTF.String) throws(IPCHandlerError) -> Reply
        typealias AsyncHandler = (WTF.String) async throws(IPCHandlerError) -> Reply
        typealias AsyncHandlerWithConnection<Connection> = (Connection, WTF.String) async throws(IPCHandlerError) -> Reply

        var text: WTF.String

        init(text: WTF.String) {
            self.text = text
        }

        init(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) {
            let text = try IPCWire.WTFString.decode(from: &decoder)
            self.init(text: text)
        }

        borrowing func encode(to encoder: inout IPCEncoder) {
            IPCWire.WTFString.encode(self.text, to: &encoder)
        }

        consuming func apply(_ handler: Handler) throws(IPCHandlerError) -> Reply {
            try handler(self.text)
        }

        consuming func apply(_ handler: AsyncHandler) async throws(IPCHandlerError) -> Reply {
            try await handler(self.text)
        }

        static func bind<Transport>(_ handler: @escaping Handler, to _: IPCConnection<Transport>) -> Handler {
            handler
        }

        static func bind<Transport>(
            _ handler: @escaping HandlerWithConnection<IPCConnection<Transport>>,
            to connection: IPCConnection<Transport>
        ) -> Handler {
            { try handler(connection, $0) }
        }

        static func bind<Transport>(_ handler: @escaping AsyncHandler, to _: IPCConnection<Transport>) -> AsyncHandler {
            handler
        }

        static func bind<Transport>(
            _ handler: @escaping AsyncHandlerWithConnection<IPCConnection<Transport>>,
            to connection: IPCConnection<Transport>
        ) -> AsyncHandler {
            { try await handler(connection, $0) }
        }

        static func encodeReply(_ reply: consuming Reply, to encoder: inout IPCEncoder) {
            IPCWire.Boolean.encode(reply, to: &encoder)
        }

        static func decodeReply(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> Reply {
            try IPCWire.Boolean.decode(from: &decoder)
        }
    }
}

#endif
#endif
#endif
