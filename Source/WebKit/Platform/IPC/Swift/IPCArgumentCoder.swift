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

// Apart from the value type, because one Swift type can stand for wire types with different encodings.
protocol IPCArgumentCoder {
    associatedtype Value: ~Copyable
    static func decode(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> Value
    static func encode(_ value: borrowing Value, to encoder: inout IPCEncoder)
}

/// An ObjectIdentifier, whose rawValue is neither 0 nor UInt64.max, as ObjectIdentifierGenericBase::isValidIdentifier requires.
protocol IPCIdentifier: Sendable, Hashable {
    var rawValue: UInt64 { get }
    init?(rawValue: UInt64)
}

/// Sent as its bytes in memory, as C++ sends the scalars that swift_types.py maps to it.
protocol IPCWireScalar: FullyInhabited {}

extension UInt8: IPCWireScalar {}
extension UInt16: IPCWireScalar {}
extension UInt32: IPCWireScalar {}
extension UInt64: IPCWireScalar {}
extension Int8: IPCWireScalar {}
extension Int16: IPCWireScalar {}
extension Int32: IPCWireScalar {}
extension Int64: IPCWireScalar {}
extension UInt: IPCWireScalar {}
extension Float: IPCWireScalar {}
extension Double: IPCWireScalar {}

enum IPCWire {
    enum Identifier<ID: IPCIdentifier>: IPCArgumentCoder {
        static func decode(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> ID {
            guard let identifier = ID(rawValue: try decoder.decode(UInt64.self)) else {
                throw IPCDecodingFailure()
            }
            return identifier
        }

        static func encode(_ value: borrowing ID, to encoder: inout IPCEncoder) {
            encoder.encode(value.rawValue)
        }
    }

    enum Scalar<T: FixedWidthInteger & IPCWireScalar>: IPCArgumentCoder {
        static func decode(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> T {
            try decoder.decode(T.self)
        }

        static func encode(_ value: borrowing T, to encoder: inout IPCEncoder) {
            encoder.encode(copy value)
        }
    }

    enum FloatingPoint<T: BinaryFloatingPoint & IPCWireScalar>: IPCArgumentCoder {
        static func decode(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> T {
            try decoder.decode(T.self)
        }

        static func encode(_ value: borrowing T, to encoder: inout IPCEncoder) {
            encoder.encode(copy value)
        }
    }

    enum Boolean: IPCArgumentCoder {
        static func decode(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> Bool {
            switch try decoder.decode(UInt8.self) {
            case 0:
                false
            case 1:
                true
            default:
                throw IPCDecodingFailure()
            }
        }

        static func encode(_ value: borrowing Bool, to encoder: inout IPCEncoder) {
            // FIXME (rdar://191866338): Copied because the compiler crashes on a borrowed Bool used as a condition.
            let byte: UInt8 = copy value ? 1 : 0
            encoder.encode(byte)
        }
    }

    // WTFString, which names a C++ type, is in Interop/IPCWire+WTFString.swift.

    enum Vector<Element: IPCArgumentCoder>: IPCArgumentCoder where Element.Value: Copyable {
        // As in C++, an untrusted size reserves at most 1 MB.
        private static var maximumReservation: Int { 1024 * 1024 / MemoryLayout<Element.Value>.stride }

        static func decode(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> [Element.Value] {
            let size = try decoder.decode(UInt64.self)
            // Checked before anything is reserved: every element takes at least a byte, so a larger size cannot be valid.
            guard size <= UInt64(decoder.remainingByteCount) else {
                throw IPCDecodingFailure()
            }
            let count = Int(size)
            var elements: [Element.Value] = []
            if count < maximumReservation {
                elements.reserveCapacity(count)
            }
            for _ in 0..<count {
                elements.append(try Element.decode(from: &decoder))
            }
            return elements
        }

        static func encode(_ value: borrowing [Element.Value], to encoder: inout IPCEncoder) {
            encoder.encode(UInt64(value.count))
            for element in copy value {
                Element.encode(element, to: &encoder)
            }
        }
    }

    enum StdOptional<Wrapped: IPCArgumentCoder>: IPCArgumentCoder {
        static func decode(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> Wrapped.Value? {
            guard try Boolean.decode(from: &decoder) else {
                return nil
            }
            return try Wrapped.decode(from: &decoder)
        }

        static func encode(_ value: borrowing Wrapped.Value?, to encoder: inout IPCEncoder) {
            switch value {
            case .some(let wrapped):
                Boolean.encode(true, to: &encoder)
                Wrapped.encode(wrapped, to: &encoder)
            case .none:
                Boolean.encode(false, to: &encoder)
            }
        }
    }

    // Empty here: the code generated from serialization.in files adds each IPCTypes type's coder, by its C++ name.
    enum CxxName {}
}

#endif
#endif
