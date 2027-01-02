//
// Copyright (C) 2022-2023 Apple Inc. All rights reserved.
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

extension IPCTypes {
    struct TestIdentifier: IPCIdentifier {
        let rawValue: UInt64

        init?(rawValue: UInt64) {
            guard rawValue != 0, rawValue != .max else {
                return nil
            }
            self.rawValue = rawValue
        }
    }
}

extension IPCWire.CxxName {
    typealias WebCore_TestIdentifier = IPCWire.Identifier<IPCTypes.TestIdentifier>
}

extension IPCTypes {
    struct TestAtomicIdentifier: IPCIdentifier {
        let rawValue: UInt64

        init?(rawValue: UInt64) {
            guard rawValue != 0, rawValue != .max else {
                return nil
            }
            self.rawValue = rawValue
        }
    }
}

extension IPCWire.CxxName {
    typealias WebKit_TestAtomicIdentifier = IPCWire.Identifier<IPCTypes.TestAtomicIdentifier>
}

extension IPCTypes {
    enum TestKind: UInt8, Sendable {
        case first = 0
        case second = 1
    }
}

extension IPCWire.CxxName {
    enum WebKit_TestKind: IPCArgumentCoder {
        static func decode(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> IPCTypes.TestKind {
            guard let value = IPCTypes.TestKind(rawValue: try IPCWire.Scalar<UInt8>.decode(from: &decoder)) else {
                throw IPCDecodingFailure()
            }
            return value
        }

        static func encode(_ value: borrowing IPCTypes.TestKind, to encoder: inout IPCEncoder) {
            IPCWire.Scalar<UInt8>.encode(value.rawValue, to: &encoder)
        }
    }
}

extension IPCTypes {
    struct TestPoint: Sendable, Equatable {
        var x: Int32
        var y: Int32
        var label: WTF.String?
        var kind: IPCTypes.TestKind
        var owner: IPCTypes.TestIdentifier?
    }
}

extension IPCWire.CxxName {
    enum WebKit_TestPoint: IPCArgumentCoder {
        static func decode(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> IPCTypes.TestPoint {
            let x = try IPCWire.Scalar<Int32>.decode(from: &decoder)
            let y = try IPCWire.Scalar<Int32>.decode(from: &decoder)
            let label = try IPCWire.StdOptional<IPCWire.WTFString>.decode(from: &decoder)
            let kind = try IPCWire.CxxName.WebKit_TestKind.decode(from: &decoder)
            let owner = try IPCWire.StdOptional<IPCWire.CxxName.WebCore_TestIdentifier>.decode(from: &decoder)
            return IPCTypes.TestPoint(x: x, y: y, label: label, kind: kind, owner: owner)
        }

        static func encode(_ value: borrowing IPCTypes.TestPoint, to encoder: inout IPCEncoder) {
            IPCWire.Scalar<Int32>.encode(value.x, to: &encoder)
            IPCWire.Scalar<Int32>.encode(value.y, to: &encoder)
            IPCWire.StdOptional<IPCWire.WTFString>.encode(value.label, to: &encoder)
            IPCWire.CxxName.WebKit_TestKind.encode(value.kind, to: &encoder)
            IPCWire.StdOptional<IPCWire.CxxName.WebCore_TestIdentifier>.encode(value.owner, to: &encoder)
        }
    }
}

extension IPCTypes {
    struct TestDerived: Sendable, Equatable {
        var baseValue: UInt32
        var value: UInt64
        var `protocol`: Bool
        var `inout`: Bool
        var kinds: [IPCTypes.TestKind?]
        var atomicID: IPCTypes.TestAtomicIdentifier
    }
}

extension IPCWire.CxxName {
    enum WebKit_TestDerived: IPCArgumentCoder {
        static func decode(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> IPCTypes.TestDerived {
            let baseValue = try IPCWire.Scalar<UInt32>.decode(from: &decoder)
            let value = try IPCWire.Scalar<UInt64>.decode(from: &decoder)
            let `protocol` = try IPCWire.Boolean.decode(from: &decoder)
            let `inout` = try IPCWire.Boolean.decode(from: &decoder)
            let kinds = try IPCWire.Vector<IPCWire.StdOptional<IPCWire.CxxName.WebKit_TestKind>>.decode(from: &decoder)
            let atomicID = try IPCWire.CxxName.WebKit_TestAtomicIdentifier.decode(from: &decoder)
            return IPCTypes.TestDerived(
                baseValue: baseValue,
                value: value,
                protocol: `protocol`,
                `inout`: `inout`,
                kinds: kinds,
                atomicID: atomicID
            )
        }

        static func encode(_ value: borrowing IPCTypes.TestDerived, to encoder: inout IPCEncoder) {
            IPCWire.Scalar<UInt32>.encode(value.baseValue, to: &encoder)
            IPCWire.Scalar<UInt64>.encode(value.value, to: &encoder)
            IPCWire.Boolean.encode(value.`protocol`, to: &encoder)
            IPCWire.Boolean.encode(value.`inout`, to: &encoder)
            IPCWire.Vector<IPCWire.StdOptional<IPCWire.CxxName.WebKit_TestKind>>.encode(value.kinds, to: &encoder)
            IPCWire.CxxName.WebKit_TestAtomicIdentifier.encode(value.atomicID, to: &encoder)
        }
    }
}

#if ENABLE_TEST_IPC_TYPE_CONDITION
extension IPCTypes {
    struct TestConditional: Sendable, Equatable {
        var kind: IPCTypes.TestKind
    }
}

extension IPCWire.CxxName {
    enum WebKit_TestConditional: IPCArgumentCoder {
        static func decode(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> IPCTypes.TestConditional {
            let kind = try IPCWire.CxxName.WebKit_TestKind.decode(from: &decoder)
            return IPCTypes.TestConditional(kind: kind)
        }

        static func encode(_ value: borrowing IPCTypes.TestConditional, to encoder: inout IPCEncoder) {
            IPCWire.CxxName.WebKit_TestKind.encode(value.kind, to: &encoder)
        }
    }
}
#endif

#endif
#endif
