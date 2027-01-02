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

enum TestWithSwiftIPCEnabledByMessages {
    struct Plain: IPCMessageWithoutReply {
        static var name: IPCMessageName { IPCMessageName(rawValue: 69) }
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

    struct Gated: IPCMessageWithReply {
        static var name: IPCMessageName { IPCMessageName(rawValue: 165) }
        static var replyName: IPCMessageName { IPCMessageName(rawValue: 68) }
        typealias Reply = Bool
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

        static func encodeReply(_ reply: consuming Reply, to encoder: inout IPCEncoder) {
            IPCWire.Boolean.encode(reply, to: &encoder)
        }

        static func decodeReply(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> Reply {
            try IPCWire.Boolean.decode(from: &decoder)
        }
    }

    struct GatedByEither: IPCMessageWithoutReply {
        static var name: IPCMessageName { IPCMessageName(rawValue: 67) }
        typealias Reply = Void
        typealias Handler = () throws(IPCHandlerError) -> Reply
        typealias HandlerWithConnection<Connection> = (Connection) throws(IPCHandlerError) -> Reply
        typealias AsyncHandler = () async throws(IPCHandlerError) -> Reply
        typealias AsyncHandlerWithConnection<Connection> = (Connection) async throws(IPCHandlerError) -> Reply

        init() {
        }

        init(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) {
            self.init()
        }

        borrowing func encode(to encoder: inout IPCEncoder) {
        }

        consuming func apply(_ handler: Handler) throws(IPCHandlerError) -> Reply {
            try handler()
        }

        consuming func apply(_ handler: AsyncHandler) async throws(IPCHandlerError) -> Reply {
            try await handler()
        }

        static func bind<Transport>(_ handler: @escaping Handler, to _: IPCConnection<Transport>) -> Handler {
            handler
        }

        static func bind<Transport>(
            _ handler: @escaping HandlerWithConnection<IPCConnection<Transport>>,
            to connection: IPCConnection<Transport>
        ) -> Handler {
            { try handler(connection) }
        }

        static func bind<Transport>(_ handler: @escaping AsyncHandler, to _: IPCConnection<Transport>) -> AsyncHandler {
            handler
        }

        static func bind<Transport>(
            _ handler: @escaping AsyncHandlerWithConnection<IPCConnection<Transport>>,
            to connection: IPCConnection<Transport>
        ) -> AsyncHandler {
            { try await handler(connection) }
        }
    }
}

#endif
#endif
