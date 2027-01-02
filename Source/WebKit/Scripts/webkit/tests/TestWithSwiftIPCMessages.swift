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

enum TestWithSwiftIPCMessages {
    struct NoArguments: IPCMessageWithoutReply {
        static var name: IPCMessageName { IPCMessageName(rawValue: 78) }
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

    struct OneArgument: IPCMessageWithoutReply {
        static var name: IPCMessageName { IPCMessageName(rawValue: 79) }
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

    struct WithAsyncReply: IPCMessageWithReply {
        static var name: IPCMessageName { IPCMessageName(rawValue: 169) }
        static var replyName: IPCMessageName { IPCMessageName(rawValue: 81) }
        typealias Reply = UInt32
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
            IPCWire.Scalar<UInt32>.encode(reply, to: &encoder)
        }

        static func decodeReply(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> Reply {
            try IPCWire.Scalar<UInt32>.decode(from: &decoder)
        }
    }

    struct WithTwoReplies: IPCMessageWithReply {
        static var name: IPCMessageName { IPCMessageName(rawValue: 173) }
        static var replyName: IPCMessageName { IPCMessageName(rawValue: 85) }
        typealias Reply = (ok: Bool, values: [UInt32])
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
            IPCWire.Boolean.encode(reply.ok, to: &encoder)
            IPCWire.Vector<IPCWire.Scalar<UInt32>>.encode(reply.values, to: &encoder)
        }

        static func decodeReply(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> Reply {
            (ok: try IPCWire.Boolean.decode(from: &decoder), values: try IPCWire.Vector<IPCWire.Scalar<UInt32>>.decode(from: &decoder))
        }
    }

    struct WithOptional: IPCMessageWithReply {
        static var name: IPCMessageName { IPCMessageName(rawValue: 172) }
        static var replyName: IPCMessageName { IPCMessageName(rawValue: 84) }
        typealias Reply = WTF.String?
        typealias Handler = (UInt64?) throws(IPCHandlerError) -> Reply
        typealias HandlerWithConnection<Connection> = (Connection, UInt64?) throws(IPCHandlerError) -> Reply
        typealias AsyncHandler = (UInt64?) async throws(IPCHandlerError) -> Reply
        typealias AsyncHandlerWithConnection<Connection> = (Connection, UInt64?) async throws(IPCHandlerError) -> Reply

        var value: UInt64?

        init(value: UInt64?) {
            self.value = value
        }

        init(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) {
            let value = try IPCWire.StdOptional<IPCWire.Scalar<UInt64>>.decode(from: &decoder)
            self.init(value: value)
        }

        borrowing func encode(to encoder: inout IPCEncoder) {
            IPCWire.StdOptional<IPCWire.Scalar<UInt64>>.encode(self.value, to: &encoder)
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
            IPCWire.StdOptional<IPCWire.WTFString>.encode(reply, to: &encoder)
        }

        static func decodeReply(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> Reply {
            try IPCWire.StdOptional<IPCWire.WTFString>.decode(from: &decoder)
        }
    }

    struct WithEmptyReply: IPCMessageWithReply {
        static var name: IPCMessageName { IPCMessageName(rawValue: 170) }
        static var replyName: IPCMessageName { IPCMessageName(rawValue: 82) }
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

    struct WithTypes: IPCMessageWithReply {
        static var name: IPCMessageName { IPCMessageName(rawValue: 174) }
        static var replyName: IPCMessageName { IPCMessageName(rawValue: 86) }
        typealias Reply = IPCTypes.TestPoint?
        typealias Handler = (IPCTypes.TestPoint, [IPCTypes.TestIdentifier]) throws(IPCHandlerError) -> Reply
        typealias HandlerWithConnection<Connection> = (
            Connection,
            IPCTypes.TestPoint,
            [IPCTypes.TestIdentifier]
        ) throws(IPCHandlerError) -> Reply
        typealias AsyncHandler = (IPCTypes.TestPoint, [IPCTypes.TestIdentifier]) async throws(IPCHandlerError) -> Reply
        typealias AsyncHandlerWithConnection<Connection> = (
            Connection,
            IPCTypes.TestPoint,
            [IPCTypes.TestIdentifier]
        ) async throws(IPCHandlerError) -> Reply

        var point: IPCTypes.TestPoint
        var identifiers: [IPCTypes.TestIdentifier]

        init(point: IPCTypes.TestPoint, identifiers: [IPCTypes.TestIdentifier]) {
            self.point = point
            self.identifiers = identifiers
        }

        init(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) {
            let point = try IPCWire.CxxName.WebKit_TestPoint.decode(from: &decoder)
            let identifiers = try IPCWire.Vector<IPCWire.CxxName.WebCore_TestIdentifier>.decode(from: &decoder)
            self.init(point: point, identifiers: identifiers)
        }

        borrowing func encode(to encoder: inout IPCEncoder) {
            IPCWire.CxxName.WebKit_TestPoint.encode(self.point, to: &encoder)
            IPCWire.Vector<IPCWire.CxxName.WebCore_TestIdentifier>.encode(self.identifiers, to: &encoder)
        }

        consuming func apply(_ handler: Handler) throws(IPCHandlerError) -> Reply {
            try handler(self.point, self.identifiers)
        }

        consuming func apply(_ handler: AsyncHandler) async throws(IPCHandlerError) -> Reply {
            try await handler(self.point, self.identifiers)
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

        static func encodeReply(_ reply: consuming Reply, to encoder: inout IPCEncoder) {
            IPCWire.StdOptional<IPCWire.CxxName.WebKit_TestPoint>.encode(reply, to: &encoder)
        }

        static func decodeReply(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> Reply {
            try IPCWire.StdOptional<IPCWire.CxxName.WebKit_TestPoint>.decode(from: &decoder)
        }
    }

    struct WithKeywordNames: IPCMessageWithReply {
        static var name: IPCMessageName { IPCMessageName(rawValue: 171) }
        static var replyName: IPCMessageName { IPCMessageName(rawValue: 83) }
        typealias Reply = (`as`: WTF.String, `is`: Bool)
        typealias Handler = (UInt32, Bool, WTF.String) throws(IPCHandlerError) -> Reply
        typealias HandlerWithConnection<Connection> = (Connection, UInt32, Bool, WTF.String) throws(IPCHandlerError) -> Reply
        typealias AsyncHandler = (UInt32, Bool, WTF.String) async throws(IPCHandlerError) -> Reply
        typealias AsyncHandlerWithConnection<Connection> = (Connection, UInt32, Bool, WTF.String) async throws(IPCHandlerError) -> Reply

        var `protocol`: UInt32
        var `in`: Bool
        var name: WTF.String

        init(`protocol`: UInt32, `in`: Bool, name: WTF.String) {
            self.`protocol` = `protocol`
            self.`in` = `in`
            self.name = name
        }

        init(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) {
            let `protocol` = try IPCWire.Scalar<UInt32>.decode(from: &decoder)
            let `in` = try IPCWire.Boolean.decode(from: &decoder)
            let name = try IPCWire.WTFString.decode(from: &decoder)
            self.init(protocol: `protocol`, in: `in`, name: name)
        }

        borrowing func encode(to encoder: inout IPCEncoder) {
            IPCWire.Scalar<UInt32>.encode(self.`protocol`, to: &encoder)
            IPCWire.Boolean.encode(self.`in`, to: &encoder)
            IPCWire.WTFString.encode(self.name, to: &encoder)
        }

        consuming func apply(_ handler: Handler) throws(IPCHandlerError) -> Reply {
            try handler(self.`protocol`, self.`in`, self.name)
        }

        consuming func apply(_ handler: AsyncHandler) async throws(IPCHandlerError) -> Reply {
            try await handler(self.`protocol`, self.`in`, self.name)
        }

        static func bind<Transport>(_ handler: @escaping Handler, to _: IPCConnection<Transport>) -> Handler {
            handler
        }

        static func bind<Transport>(
            _ handler: @escaping HandlerWithConnection<IPCConnection<Transport>>,
            to connection: IPCConnection<Transport>
        ) -> Handler {
            { try handler(connection, $0, $1, $2) }
        }

        static func bind<Transport>(_ handler: @escaping AsyncHandler, to _: IPCConnection<Transport>) -> AsyncHandler {
            handler
        }

        static func bind<Transport>(
            _ handler: @escaping AsyncHandlerWithConnection<IPCConnection<Transport>>,
            to connection: IPCConnection<Transport>
        ) -> AsyncHandler {
            { try await handler(connection, $0, $1, $2) }
        }

        static func encodeReply(_ reply: consuming Reply, to encoder: inout IPCEncoder) {
            IPCWire.WTFString.encode(reply.`as`, to: &encoder)
            IPCWire.Boolean.encode(reply.`is`, to: &encoder)
        }

        static func decodeReply(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> Reply {
            (as: try IPCWire.WTFString.decode(from: &decoder), is: try IPCWire.Boolean.decode(from: &decoder))
        }
    }

    struct WithArgumentAndReplyListsLongerThanALine: IPCMessageWithReply {
        static var name: IPCMessageName { IPCMessageName(rawValue: 168) }
        static var replyName: IPCMessageName { IPCMessageName(rawValue: 80) }
        typealias Reply = (
            replyPointToBeWrapped: IPCTypes.TestPoint?,
            replyIdentifiersToBeWrapped: [IPCTypes.TestIdentifier],
            replyFlagToBeWrapped: Bool
        )
        typealias Handler = (IPCTypes.TestPoint, [IPCTypes.TestIdentifier], IPCTypes.TestPoint?, [UInt64?]) throws(IPCHandlerError) -> Reply
        typealias HandlerWithConnection<Connection> = (
            Connection,
            IPCTypes.TestPoint,
            [IPCTypes.TestIdentifier],
            IPCTypes.TestPoint?,
            [UInt64?]
        ) throws(IPCHandlerError) -> Reply
        typealias AsyncHandler = (
            IPCTypes.TestPoint,
            [IPCTypes.TestIdentifier],
            IPCTypes.TestPoint?,
            [UInt64?]
        ) async throws(IPCHandlerError) -> Reply
        typealias AsyncHandlerWithConnection<Connection> = (
            Connection,
            IPCTypes.TestPoint,
            [IPCTypes.TestIdentifier],
            IPCTypes.TestPoint?,
            [UInt64?]
        ) async throws(IPCHandlerError) -> Reply

        var pointToBeWrapped: IPCTypes.TestPoint
        var identifiersToBeWrapped: [IPCTypes.TestIdentifier]
        var optionalPointToBeWrapped: IPCTypes.TestPoint?
        var optionalValuesToBeWrapped: [UInt64?]

        init(
            pointToBeWrapped: IPCTypes.TestPoint,
            identifiersToBeWrapped: [IPCTypes.TestIdentifier],
            optionalPointToBeWrapped: IPCTypes.TestPoint?,
            optionalValuesToBeWrapped: [UInt64?]
        ) {
            self.pointToBeWrapped = pointToBeWrapped
            self.identifiersToBeWrapped = identifiersToBeWrapped
            self.optionalPointToBeWrapped = optionalPointToBeWrapped
            self.optionalValuesToBeWrapped = optionalValuesToBeWrapped
        }

        init(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) {
            let pointToBeWrapped = try IPCWire.CxxName.WebKit_TestPoint.decode(from: &decoder)
            let identifiersToBeWrapped = try IPCWire.Vector<IPCWire.CxxName.WebCore_TestIdentifier>.decode(from: &decoder)
            let optionalPointToBeWrapped = try IPCWire.StdOptional<IPCWire.CxxName.WebKit_TestPoint>.decode(from: &decoder)
            let optionalValuesToBeWrapped = try IPCWire.Vector<IPCWire.StdOptional<IPCWire.Scalar<UInt64>>>.decode(from: &decoder)
            self.init(
                pointToBeWrapped: pointToBeWrapped,
                identifiersToBeWrapped: identifiersToBeWrapped,
                optionalPointToBeWrapped: optionalPointToBeWrapped,
                optionalValuesToBeWrapped: optionalValuesToBeWrapped
            )
        }

        borrowing func encode(to encoder: inout IPCEncoder) {
            IPCWire.CxxName.WebKit_TestPoint.encode(self.pointToBeWrapped, to: &encoder)
            IPCWire.Vector<IPCWire.CxxName.WebCore_TestIdentifier>.encode(self.identifiersToBeWrapped, to: &encoder)
            IPCWire.StdOptional<IPCWire.CxxName.WebKit_TestPoint>.encode(self.optionalPointToBeWrapped, to: &encoder)
            IPCWire.Vector<IPCWire.StdOptional<IPCWire.Scalar<UInt64>>>.encode(self.optionalValuesToBeWrapped, to: &encoder)
        }

        consuming func apply(_ handler: Handler) throws(IPCHandlerError) -> Reply {
            try handler(self.pointToBeWrapped, self.identifiersToBeWrapped, self.optionalPointToBeWrapped, self.optionalValuesToBeWrapped)
        }

        consuming func apply(_ handler: AsyncHandler) async throws(IPCHandlerError) -> Reply {
            try await handler(
                self.pointToBeWrapped,
                self.identifiersToBeWrapped,
                self.optionalPointToBeWrapped,
                self.optionalValuesToBeWrapped
            )
        }

        static func bind<Transport>(_ handler: @escaping Handler, to _: IPCConnection<Transport>) -> Handler {
            handler
        }

        static func bind<Transport>(
            _ handler: @escaping HandlerWithConnection<IPCConnection<Transport>>,
            to connection: IPCConnection<Transport>
        ) -> Handler {
            { try handler(connection, $0, $1, $2, $3) }
        }

        static func bind<Transport>(_ handler: @escaping AsyncHandler, to _: IPCConnection<Transport>) -> AsyncHandler {
            handler
        }

        static func bind<Transport>(
            _ handler: @escaping AsyncHandlerWithConnection<IPCConnection<Transport>>,
            to connection: IPCConnection<Transport>
        ) -> AsyncHandler {
            { try await handler(connection, $0, $1, $2, $3) }
        }

        static func encodeReply(_ reply: consuming Reply, to encoder: inout IPCEncoder) {
            IPCWire.StdOptional<IPCWire.CxxName.WebKit_TestPoint>.encode(reply.replyPointToBeWrapped, to: &encoder)
            IPCWire.Vector<IPCWire.CxxName.WebCore_TestIdentifier>.encode(reply.replyIdentifiersToBeWrapped, to: &encoder)
            IPCWire.Boolean.encode(reply.replyFlagToBeWrapped, to: &encoder)
        }

        static func decodeReply(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> Reply {
            (
                replyPointToBeWrapped: try IPCWire.StdOptional<IPCWire.CxxName.WebKit_TestPoint>.decode(from: &decoder),
                replyIdentifiersToBeWrapped: try IPCWire.Vector<IPCWire.CxxName.WebCore_TestIdentifier>.decode(from: &decoder),
                replyFlagToBeWrapped: try IPCWire.Boolean.decode(from: &decoder)
            )
        }
    }

    struct Init: IPCMessageWithoutReply {
        static var name: IPCMessageName { IPCMessageName(rawValue: 77) }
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

    struct SynchronousEcho: IPCSynchronousMessage {
        static var name: IPCMessageName { IPCMessageName(rawValue: 204) }
        typealias Reply = UInt32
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
            IPCWire.Scalar<UInt32>.encode(reply, to: &encoder)
        }

        static func decodeReply(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> Reply {
            try IPCWire.Scalar<UInt32>.decode(from: &decoder)
        }
    }

    #if ENABLE_TEST_CONDITION
    struct Conditional: IPCMessageWithoutReply {
        static var name: IPCMessageName { IPCMessageName(rawValue: 75) }
        typealias Reply = Void
        typealias Handler = (UInt8) throws(IPCHandlerError) -> Reply
        typealias HandlerWithConnection<Connection> = (Connection, UInt8) throws(IPCHandlerError) -> Reply
        typealias AsyncHandler = (UInt8) async throws(IPCHandlerError) -> Reply
        typealias AsyncHandlerWithConnection<Connection> = (Connection, UInt8) async throws(IPCHandlerError) -> Reply

        var value: UInt8

        init(value: UInt8) {
            self.value = value
        }

        init(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) {
            let value = try IPCWire.Scalar<UInt8>.decode(from: &decoder)
            self.init(value: value)
        }

        borrowing func encode(to encoder: inout IPCEncoder) {
            IPCWire.Scalar<UInt8>.encode(self.value, to: &encoder)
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
    #endif

    struct Gated: IPCMessageWithoutReply {
        static var name: IPCMessageName { IPCMessageName(rawValue: 76) }
        typealias Reply = Void
        typealias Handler = (UInt16) throws(IPCHandlerError) -> Reply
        typealias HandlerWithConnection<Connection> = (Connection, UInt16) throws(IPCHandlerError) -> Reply
        typealias AsyncHandler = (UInt16) async throws(IPCHandlerError) -> Reply
        typealias AsyncHandlerWithConnection<Connection> = (Connection, UInt16) async throws(IPCHandlerError) -> Reply

        var value: UInt16

        init(value: UInt16) {
            self.value = value
        }

        init(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) {
            let value = try IPCWire.Scalar<UInt16>.decode(from: &decoder)
            self.init(value: value)
        }

        borrowing func encode(to encoder: inout IPCEncoder) {
            IPCWire.Scalar<UInt16>.encode(self.value, to: &encoder)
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
}

#endif
#endif
