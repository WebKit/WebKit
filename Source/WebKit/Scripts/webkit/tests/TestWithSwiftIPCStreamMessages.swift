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

import wtf

enum TestWithSwiftIPCStreamMessages {
    struct Draw: IPCMessageWithoutReply {
        static var name: IPCMessageName { IPCMessageName(rawValue: 72) }
        typealias Reply = Void
        typealias Handler = (UInt32, UInt32) throws(IPCHandlerError) -> Reply
        typealias HandlerWithConnection<Connection> = (Connection, UInt32, UInt32) throws(IPCHandlerError) -> Reply
        typealias AsyncHandler = (UInt32, UInt32) async throws(IPCHandlerError) -> Reply
        typealias AsyncHandlerWithConnection<Connection> = (Connection, UInt32, UInt32) async throws(IPCHandlerError) -> Reply

        var x: UInt32
        var y: UInt32

        init(x: UInt32, y: UInt32) {
            self.x = x
            self.y = y
        }

        init(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) {
            let x = try IPCWire.Scalar<UInt32>.decode(from: &decoder)
            let y = try IPCWire.Scalar<UInt32>.decode(from: &decoder)
            self.init(x: x, y: y)
        }

        borrowing func encode(to encoder: inout IPCEncoder) {
            IPCWire.Scalar<UInt32>.encode(self.x, to: &encoder)
            IPCWire.Scalar<UInt32>.encode(self.y, to: &encoder)
        }

        consuming func apply(_ handler: Handler) throws(IPCHandlerError) -> Reply {
            try handler(self.x, self.y)
        }

        consuming func apply(_ handler: AsyncHandler) async throws(IPCHandlerError) -> Reply {
            try await handler(self.x, self.y)
        }

        static func bind<Transport>(_ handler: @escaping Handler, to _: IPCConnection<Transport>) -> Handler {
            handler
        }

        static func bind<Transport>(
            _ handler: @escaping HandlerWithConnection<IPCConnection<Transport>>,
            to connection: IPCConnection<Transport>
        ) -> Handler {
            { try handler(connection, $0, $1) }
        }

        static func bind<Transport>(_ handler: @escaping AsyncHandler, to _: IPCConnection<Transport>) -> AsyncHandler {
            handler
        }

        static func bind<Transport>(
            _ handler: @escaping AsyncHandlerWithConnection<IPCConnection<Transport>>,
            to connection: IPCConnection<Transport>
        ) -> AsyncHandler {
            { try await handler(connection, $0, $1) }
        }
    }

    struct ReadBack: IPCSynchronousMessage {
        static var name: IPCMessageName { IPCMessageName(rawValue: 202) }
        static var isReplyStreamEncodable: Bool { true }
        typealias Reply = [UInt32]
        typealias Handler = () throws(IPCHandlerError) -> Reply
        typealias HandlerWithConnection<Connection> = (Connection) throws(IPCHandlerError) -> Reply
        // The reply is written into the stream's buffer before dispatch returns, so the handler cannot suspend.
        typealias AsyncHandler = Never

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

        consuming func apply(_ handler: Never) async throws(IPCHandlerError) -> Reply {}

        static func bind<Transport>(_ handler: @escaping Handler, to _: IPCConnection<Transport>) -> Handler {
            handler
        }

        static func bind<Transport>(
            _ handler: @escaping HandlerWithConnection<IPCConnection<Transport>>,
            to connection: IPCConnection<Transport>
        ) -> Handler {
            { try handler(connection) }
        }

        static func encodeReply(_ reply: consuming Reply, to encoder: inout IPCEncoder) {
            IPCWire.Vector<IPCWire.Scalar<UInt32>>.encode(reply, to: &encoder)
        }

        static func decodeReply(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> Reply {
            try IPCWire.Vector<IPCWire.Scalar<UInt32>>.decode(from: &decoder)
        }
    }

    struct ReadBackOutOfStream: IPCSynchronousMessage {
        static var name: IPCMessageName { IPCMessageName(rawValue: 203) }
        static var isReplyStreamEncodable: Bool { false }
        typealias Reply = [UInt32]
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

        static func encodeReply(_ reply: consuming Reply, to encoder: inout IPCEncoder) {
            IPCWire.Vector<IPCWire.Scalar<UInt32>>.encode(reply, to: &encoder)
        }

        static func decodeReply(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> Reply {
            try IPCWire.Vector<IPCWire.Scalar<UInt32>>.decode(from: &decoder)
        }
    }

    struct Finish: IPCMessageWithReply {
        static var name: IPCMessageName { IPCMessageName(rawValue: 167) }
        static var replyName: IPCMessageName { IPCMessageName(rawValue: 73) }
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

        static func encodeReply(_ reply: consuming Reply, to encoder: inout IPCEncoder) {
        }

        static func decodeReply(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> Reply {
        }
    }

    struct SetLabel: IPCMessageWithoutReply {
        static var name: IPCMessageName { IPCMessageName(rawValue: 74) }
        typealias Reply = Void
        typealias Handler = (WTF.String) throws(IPCHandlerError) -> Reply
        typealias HandlerWithConnection<Connection> = (Connection, WTF.String) throws(IPCHandlerError) -> Reply
        typealias AsyncHandler = (WTF.String) async throws(IPCHandlerError) -> Reply
        typealias AsyncHandlerWithConnection<Connection> = (Connection, WTF.String) async throws(IPCHandlerError) -> Reply

        var label: WTF.String

        init(label: WTF.String) {
            self.label = label
        }

        init(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) {
            let label = try IPCWire.WTFString.decode(from: &decoder)
            self.init(label: label)
        }

        borrowing func encode(to encoder: inout IPCEncoder) {
            IPCWire.WTFString.encode(self.label, to: &encoder)
        }

        consuming func apply(_ handler: Handler) throws(IPCHandlerError) -> Reply {
            try handler(self.label)
        }

        consuming func apply(_ handler: AsyncHandler) async throws(IPCHandlerError) -> Reply {
            try await handler(self.label)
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
}

#endif
#endif
