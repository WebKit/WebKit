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

import Foundation
import Testing
#if canImport(TestSwiftIPCRuntimeLibrary)
@testable import TestSwiftIPCRuntimeLibrary
#endif

// MARK: - Reference layout

// Padding depends on the address in IPC::Decoder, so each vector is also decoded from these offsets past an 8-byte boundary.
private let misalignments = [1, 2, 4]

// One value as a C++ coder writes it: its bytes in memory order, and the alignment its address must have.
private struct WireField: Sendable {
    var bytes: [UInt8]
    var alignment: Int

    static func byte(_ value: UInt8) -> WireField {
        WireField(bytes: [value], alignment: 1)
    }

    static func integer(_ value: some FixedWidthInteger) -> WireField {
        let size = value.bitWidth / 8
        return WireField(bytes: (0..<size).map { UInt8(truncatingIfNeeded: value >> ($0 * 8)) }, alignment: size)
    }

    static func units(_ bytes: [UInt8], alignment: Int) -> WireField {
        WireField(bytes: bytes, alignment: alignment)
    }
}

// Lays fields out as IPC::Decoder reads them from memory that starts `misalignment` bytes past an 8-byte boundary.
private func layOut(_ fields: [WireField], misalignment: Int = 0, padding: UInt8 = 0) -> [UInt8] {
    var bytes: [UInt8] = []
    for field in fields {
        while (misalignment + bytes.count) % field.alignment != 0 {
            bytes.append(padding)
        }
        bytes += field.bytes
    }
    return bytes
}

// Decodes bytes placed `misalignment` bytes past an 8-byte boundary, of which the decoder sees the first `visibleCount`.
private func decoded<Coder: IPCArgumentCoder>(
    _: Coder.Type,
    _ bytes: [UInt8],
    misalignment: Int = 0,
    visibleCount: Int? = nil
) throws(IPCDecodingFailure) -> (value: Coder.Value, unreadCount: Int) where Coder.Value: Copyable {
    // The bytes past visibleCount stay in memory, so that a read past the end would find them instead of trapping.
    var storage = [UInt64](repeating: 0, count: (misalignment + bytes.count) / 8 + 1)
    do {
        var elements = storage.mutableSpan
        var memory = elements.mutableBytes
        for (index, byte) in bytes.enumerated() {
            memory[misalignment + index] = byte
        }
    }
    let end = misalignment + (visibleCount ?? bytes.count)
    var decoder = IPCDecoder(storage.span.bytes.extracting(misalignment..<end))
    let value = try Coder.decode(from: &decoder)
    return (value, decoder.remainingByteCount)
}

private func bytes(of encoder: borrowing IPCEncoder) -> [UInt8] {
    let span = encoder.bytes
    var result: [UInt8] = []
    for offset in span.byteOffsets {
        result.append(span[offset])
    }
    return result
}

private func encoded<Coder: IPCArgumentCoder>(_: Coder.Type, _ value: Coder.Value) -> [UInt8] where Coder.Value: Copyable {
    var encoder = IPCEncoder()
    Coder.encode(value, to: &encoder)
    return bytes(of: encoder)
}

private func checkCoder<Coder: IPCArgumentCoder>(
    _ coder: Coder.Type,
    _ value: Coder.Value,
    strings: (Coder.Value) -> [StringContents?],
    bytes: [UInt8],
    fields: [WireField],
    sourceLocation: SourceLocation
) throws where Coder.Value: Copyable & Equatable {
    #expect(layOut(fields) == bytes, "the reference layout disagrees with the bytes written out", sourceLocation: sourceLocation)

    let result = try decoded(coder, bytes)
    #expect(result.value == value, "decoded", sourceLocation: sourceLocation)
    #expect(strings(result.value) == strings(value), "decoded strings", sourceLocation: sourceLocation)
    #expect(result.unreadCount == 0, "decoded", sourceLocation: sourceLocation)

    let encodedBytes = encoded(coder, value)
    #expect(encodedBytes == bytes, "encoded", sourceLocation: sourceLocation)
    let roundTrip = try decoded(coder, encodedBytes).value
    #expect(roundTrip == value, "round trip", sourceLocation: sourceLocation)
    #expect(strings(roundTrip) == strings(value), "round trip strings", sourceLocation: sourceLocation)

    for misalignment in misalignments {
        let placed = try decoded(coder, layOut(fields, misalignment: misalignment, padding: 0xEE), misalignment: misalignment)
        let comment: Comment = "\(misalignment) bytes off 8-byte alignment"
        #expect(placed.value == value, comment, sourceLocation: sourceLocation)
        #expect(strings(placed.value) == strings(value), comment, sourceLocation: sourceLocation)
        #expect(placed.unreadCount == 0, comment, sourceLocation: sourceLocation)
    }
}

private func truncationThatDecodes<Coder: IPCArgumentCoder>(_ coder: Coder.Type, fields: [WireField]) -> String?
where Coder.Value: Copyable {
    for misalignment in [0] + misalignments {
        let placed = layOut(fields, misalignment: misalignment, padding: 0xEE)
        for count in 0..<placed.count where (try? decoded(coder, placed, misalignment: misalignment, visibleCount: count)) != nil {
            return "the first \(count) of \(placed.count) bytes decoded, \(misalignment) bytes off 8-byte alignment"
        }
    }
    return nil
}

// MARK: - Vectors

private struct WireVector: Sendable, CustomTestStringConvertible {
    let testDescription: String
    let check: @Sendable () throws -> Void
    let firstTruncationThatDecodes: @Sendable () -> String?

    init<Coder: IPCArgumentCoder & SendableMetatype>(
        _ description: String,
        _ coder: Coder.Type,
        _ value: Coder.Value,
        // The value's strings: their == is the one of C++, for which an 8-bit and a 16-bit string of the same text are equal.
        strings: @escaping @Sendable (Coder.Value) -> [StringContents?] = { _ in [] },
        bytes: [UInt8],
        fields: [WireField],
        sourceLocation: SourceLocation = #_sourceLocation
    ) where Coder.Value: Copyable & Equatable & Sendable {
        testDescription = description
        check = { try checkCoder(coder, value, strings: strings, bytes: bytes, fields: fields, sourceLocation: sourceLocation) }
        firstTruncationThatDecodes = { truncationThatDecodes(coder, fields: fields) }
    }

    // A String of exactly these contents, in both directions.
    init(
        _ description: String,
        string contents: StringContents,
        bytes: [UInt8],
        fields: [WireField],
        sourceLocation: SourceLocation = #_sourceLocation
    ) {
        self.init(
            description,
            IPCWire.WTFString.self,
            contents.string,
            strings: { [StringContents($0)] },
            bytes: bytes,
            fields: fields,
            sourceLocation: sourceLocation
        )
    }
}

private typealias TestIdentifierCoder = IPCWire.CxxName.WebCore_TestIdentifier
private typealias TestAtomicIdentifierCoder = IPCWire.CxxName.WebKit_TestAtomicIdentifier
private typealias TestKindCoder = IPCWire.CxxName.WebKit_TestKind

extension IPCIdentifier {
    /// Only for a raw value the test knows to be valid; traps otherwise.
    fileprivate static func valid(_ rawValue: UInt64) -> Self {
        guard let identifier = Self(rawValue: rawValue) else {
            fatalError("\(rawValue) is not a valid identifier")
        }
        return identifier
    }
}

private let scalarVectors: [WireVector] = {
    var vectors = [
        // bool true and false: ArgumentCoder<bool> writes one uint8_t, 1 or 0.
        WireVector("bool true", IPCWire.Boolean.self, true, bytes: [0x01], fields: [.byte(1)]),
        WireVector("bool false", IPCWire.Boolean.self, false, bytes: [0x00], fields: [.byte(0)]),

        // Arithmetic types: ArgumentCoder<T> calls encodeObject(), which writes the value's bytes aligned to alignof(T).
        WireVector("uint8_t 0xAB", IPCWire.Scalar<UInt8>.self, 0xAB, bytes: [0xAB], fields: [.integer(UInt8(0xAB))]),
        WireVector("int8_t -2", IPCWire.Scalar<Int8>.self, -2, bytes: [0xFE], fields: [.integer(Int8(-2))]),
        WireVector("uint16_t 0x0102", IPCWire.Scalar<UInt16>.self, 0x0102, bytes: [0x02, 0x01], fields: [.integer(UInt16(0x0102))]),
        WireVector("int16_t -2", IPCWire.Scalar<Int16>.self, -2, bytes: [0xFE, 0xFF], fields: [.integer(Int16(-2))]),
        WireVector(
            "uint32_t 0x01020304",
            IPCWire.Scalar<UInt32>.self,
            0x0102_0304,
            bytes: [0x04, 0x03, 0x02, 0x01],
            fields: [.integer(UInt32(0x0102_0304))]
        ),
        WireVector("int32_t -2", IPCWire.Scalar<Int32>.self, -2, bytes: [0xFE, 0xFF, 0xFF, 0xFF], fields: [.integer(Int32(-2))]),
        WireVector(
            "uint64_t 0x0102030405060708",
            IPCWire.Scalar<UInt64>.self,
            0x0102_0304_0506_0708,
            bytes: [0x08, 0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01],
            fields: [.integer(UInt64(0x0102_0304_0506_0708))]
        ),
        WireVector(
            "int64_t min",
            IPCWire.Scalar<Int64>.self,
            .min,
            bytes: [0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80],
            fields: [.integer(Int64.min)]
        ),

        // float 1.5 is 0x3FC00000, float -0.0 is 0x80000000, double -2.5 is 0xC004000000000000, double infinity 0x7FF0000000000000.
        WireVector(
            "float 1.5",
            IPCWire.FloatingPoint<Float>.self,
            1.5,
            bytes: [0x00, 0x00, 0xC0, 0x3F],
            fields: [.integer((1.5 as Float).bitPattern)]
        ),
        WireVector(
            "float -0.0",
            IPCWire.FloatingPoint<Float>.self,
            -0.0,
            bytes: [0x00, 0x00, 0x00, 0x80],
            fields: [.integer((-0.0 as Float).bitPattern)]
        ),
        WireVector(
            "double -2.5",
            IPCWire.FloatingPoint<Double>.self,
            -2.5,
            bytes: [0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0xC0],
            fields: [.integer((-2.5 as Double).bitPattern)]
        ),
        WireVector(
            "double infinity",
            IPCWire.FloatingPoint<Double>.self,
            .infinity,
            bytes: [0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF0, 0x7F],
            fields: [.integer(Double.infinity.bitPattern)]
        ),
    ]
    #if _pointerBitWidth(_64)
    // size_t 0x01020304, which the generator maps to UInt: 8 bytes aligned to 8 here.
    vectors.append(
        WireVector(
            "size_t 0x01020304",
            IPCWire.Scalar<UInt>.self,
            0x0102_0304,
            bytes: [0x04, 0x03, 0x02, 0x01, 0x00, 0x00, 0x00, 0x00],
            fields: [.integer(UInt(0x0102_0304))]
        )
    )
    #endif
    return vectors
}()

private let stringVectors: [WireVector] = [
    // String(): ArgumentCoder<String> writes only the length std::numeric_limits<unsigned>::max().
    WireVector("null String", string: .null, bytes: [0xFF, 0xFF, 0xFF, 0xFF], fields: [.integer(UInt32.max)]),

    // emptyString(), which is 8-bit: length 0 (unsigned), then is8Bit true (bool), then no characters.
    WireVector(
        "empty String",
        string: .latin1([]),
        bytes: [0x00, 0x00, 0x00, 0x00, 0x01],
        fields: [.integer(UInt32(0)), .byte(1)]
    ),

    // "abc", 8-bit: length 3, is8Bit true, then the Latin1Characters 'a' 'b' 'c'.
    WireVector(
        "8-bit String abc",
        string: .latin1([0x61, 0x62, 0x63]),
        bytes: [0x03, 0x00, 0x00, 0x00, 0x01, 0x61, 0x62, 0x63],
        fields: [.integer(UInt32(3)), .byte(1), .units([0x61, 0x62, 0x63], alignment: 1)]
    ),

    // "caf" then U+00E9, 8-bit: the Latin1Character for U+00E9 is the byte 0xE9.
    WireVector(
        "8-bit String with a Latin-1 character",
        string: .latin1([0x63, 0x61, 0x66, 0xE9]),
        bytes: [0x04, 0x00, 0x00, 0x00, 0x01, 0x63, 0x61, 0x66, 0xE9],
        fields: [.integer(UInt32(4)), .byte(1), .units([0x63, 0x61, 0x66, 0xE9], alignment: 1)]
    ),

    // U+20AC, 16-bit: length 1, is8Bit false, then one char16_t aligned to 2.
    WireVector(
        "16-bit String",
        string: .utf16([0x20AC]),
        bytes: [0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0xAC, 0x20],
        fields: [.integer(UInt32(1)), .byte(0), .units([0xAC, 0x20], alignment: 2)]
    ),

    // "a", U+20AC, U+1D11E, 16-bit: four char16_t, the last two the surrogate pair 0xD834 0xDD1E.
    WireVector(
        "16-bit String with a surrogate pair",
        string: .utf16([0x0061, 0x20AC, 0xD834, 0xDD1E]),
        bytes: [0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x61, 0x00, 0xAC, 0x20, 0x34, 0xD8, 0x1E, 0xDD],
        fields: [.integer(UInt32(4)), .byte(0), .units([0x61, 0x00, 0xAC, 0x20, 0x34, 0xD8, 0x1E, 0xDD], alignment: 2)]
    ),

    // Unpaired surrogates, which Swift's String cannot hold: 0xD800 alone, 0xDC00 before 'a', and 0xD800 before 'a'.
    WireVector(
        "16-bit String of one unpaired surrogate",
        string: .utf16([0xD800]),
        bytes: [0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xD8],
        fields: [.integer(UInt32(1)), .byte(0), .units([0x00, 0xD8], alignment: 2)]
    ),
    WireVector(
        "16-bit String that starts with an unpaired low surrogate",
        string: .utf16([0xDC00, 0x0061]),
        bytes: [0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xDC, 0x61, 0x00],
        fields: [.integer(UInt32(2)), .byte(0), .units([0x00, 0xDC, 0x61, 0x00], alignment: 2)]
    ),
    WireVector(
        "16-bit String that starts with an unpaired high surrogate",
        string: .utf16([0xD800, 0x0061]),
        bytes: [0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xD8, 0x61, 0x00],
        fields: [.integer(UInt32(2)), .byte(0), .units([0x00, 0xD8, 0x61, 0x00], alignment: 2)]
    ),

    // "a" then U+00E9 as char16_t: C++ can hold it, and it stays 16-bit, apart from the 8-bit String of the same text.
    WireVector(
        "16-bit String of Latin-1 characters",
        string: .utf16([0x0061, 0x00E9]),
        bytes: [0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x61, 0x00, 0xE9, 0x00],
        fields: [.integer(UInt32(2)), .byte(0), .units([0x61, 0x00, 0xE9, 0x00], alignment: 2)]
    ),
]

private let vectorVectors: [WireVector] = [
    // Vector<uint32_t> { 1, 0xFFFFFFFF }: the arithmetic path writes the size as uint64_t, then the elements aligned to 4.
    WireVector(
        "Vector<uint32_t>",
        IPCWire.Vector<IPCWire.Scalar<UInt32>>.self,
        [1, .max],
        bytes: [0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF],
        fields: [.integer(UInt64(2)), .integer(UInt32(1)), .integer(UInt32.max)]
    ),

    WireVector(
        "Vector<uint16_t>",
        IPCWire.Vector<IPCWire.Scalar<UInt16>>.self,
        [0x0102, 0x0304, 0x0506],
        bytes: [0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x01, 0x04, 0x03, 0x06, 0x05],
        fields: [.integer(UInt64(3)), .integer(UInt16(0x0102)), .integer(UInt16(0x0304)), .integer(UInt16(0x0506))]
    ),

    // An empty Vector<uint8_t>: the size 0, and nothing after it.
    WireVector(
        "empty Vector<uint8_t>",
        IPCWire.Vector<IPCWire.Scalar<UInt8>>.self,
        [],
        bytes: [0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00],
        fields: [.integer(UInt64(0))]
    ),

    // Vector<bool> { true, false }: bool is arithmetic, so the elements are its bytes.
    WireVector(
        "Vector<bool>",
        IPCWire.Vector<IPCWire.Boolean>.self,
        [true, false],
        bytes: [0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00],
        fields: [.integer(UInt64(2)), .byte(1), .byte(0)]
    ),

    // Vector<double> { 1.0 }: 1.0 is 0x3FF0000000000000.
    WireVector(
        "Vector<double>",
        IPCWire.Vector<IPCWire.FloatingPoint<Double>>.self,
        [1.0],
        bytes: [0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF0, 0x3F],
        fields: [.integer(UInt64(1)), .integer((1.0 as Double).bitPattern)]
    ),

    // Vector<String> { "a", String(), emptyString() }: the other path, each element by its own coder.
    WireVector(
        "Vector<String>",
        IPCWire.Vector<IPCWire.WTFString>.self,
        [StringContents.latin1([0x61]).string, StringContents.null.string, StringContents.latin1([]).string],
        strings: { $0.map { StringContents($0) } },
        bytes: [
            0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x01, 0x00, 0x00, 0x00, 0x01, 0x61, 0x00, 0x00,
            0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00,
            0x01,
        ],
        fields: [
            .integer(UInt64(3)), .integer(UInt32(1)), .byte(1), .units([0x61], alignment: 1), .integer(UInt32.max), .integer(UInt32(0)),
            .byte(1),
        ]
    ),

    WireVector(
        "Vector<std::optional<uint64_t>>",
        IPCWire.Vector<IPCWire.StdOptional<IPCWire.Scalar<UInt64>>>.self,
        [5, nil],
        bytes: [
            0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00,
        ],
        fields: [.integer(UInt64(2)), .byte(1), .integer(UInt64(5)), .byte(0)]
    ),

    WireVector(
        "Vector<Vector<std::optional<uint16_t>>>",
        IPCWire.Vector<IPCWire.Vector<IPCWire.StdOptional<IPCWire.Scalar<UInt16>>>>.self,
        [[7], []],
        bytes: [
            0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x01, 0x00, 0x07, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        ],
        fields: [.integer(UInt64(2)), .integer(UInt64(1)), .byte(1), .integer(UInt16(7)), .integer(UInt64(0))]
    ),

    // Vector<std::optional<String>> { String(), std::nullopt, "x" }: an engaged optional can hold the null String.
    WireVector(
        "Vector<std::optional<String>>",
        IPCWire.Vector<IPCWire.StdOptional<IPCWire.WTFString>>.self,
        [.some(StringContents.null.string), .none, .some(StringContents.latin1([0x78]).string)],
        strings: { $0.map { $0.map { StringContents($0) } } },
        bytes: [
            0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x01, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF,
            0x00, 0x01, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
            0x01, 0x78,
        ],
        fields: [
            .integer(UInt64(3)), .byte(1), .integer(UInt32.max), .byte(0), .byte(1), .integer(UInt32(1)), .byte(1),
            .units([0x78], alignment: 1),
        ]
    ),
]

private let optionalVectors: [WireVector] = [
    // std::optional<uint32_t>: the bool is engaged, then the value only when it is true.
    WireVector("std::optional<uint32_t> nullopt", IPCWire.StdOptional<IPCWire.Scalar<UInt32>>.self, nil, bytes: [0x00], fields: [.byte(0)]),
    WireVector(
        "std::optional<uint32_t> 7",
        IPCWire.StdOptional<IPCWire.Scalar<UInt32>>.self,
        7,
        bytes: [0x01, 0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00],
        fields: [.byte(1), .integer(UInt32(7))]
    ),

    // std::optional<String> in its three states: std::nullopt is nil, and an engaged one can hold the null String.
    WireVector(
        "std::optional<String> nullopt",
        IPCWire.StdOptional<IPCWire.WTFString>.self,
        .none,
        strings: { [$0.map { StringContents($0) }] },
        bytes: [0x00],
        fields: [.byte(0)]
    ),
    WireVector(
        "std::optional<String> holding String()",
        IPCWire.StdOptional<IPCWire.WTFString>.self,
        .some(StringContents.null.string),
        strings: { [$0.map { StringContents($0) }] },
        bytes: [0x01, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF],
        fields: [.byte(1), .integer(UInt32.max)]
    ),
    WireVector(
        "std::optional<String> holding hi",
        IPCWire.StdOptional<IPCWire.WTFString>.self,
        .some(StringContents.latin1([0x68, 0x69]).string),
        strings: { [$0.map { StringContents($0) }] },
        bytes: [0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x68, 0x69],
        fields: [.byte(1), .integer(UInt32(2)), .byte(1), .units([0x68, 0x69], alignment: 1)]
    ),
]

private let generatedTypeVectors: [WireVector] = {
    var vectors = [
        // ObjectIdentifier<WebCore::TestIdentifierType>: its generated coder writes toUInt64() as uint64_t.
        WireVector(
            "WebCore::TestIdentifier",
            TestIdentifierCoder.self,
            IPCTypes.TestIdentifier.valid(0x0102_0304_0506_0708),
            bytes: [0x08, 0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01],
            fields: [.integer(UInt64(0x0102_0304_0506_0708))]
        ),
        WireVector(
            "WebCore::TestIdentifier UInt64.max - 1",
            TestIdentifierCoder.self,
            IPCTypes.TestIdentifier.valid(.max - 1),
            bytes: [0xFE, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF],
            fields: [.integer(UInt64.max - 1)]
        ),
        WireVector(
            "WebKit::TestAtomicIdentifier",
            TestAtomicIdentifierCoder.self,
            IPCTypes.TestAtomicIdentifier.valid(1),
            bytes: [0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00],
            fields: [.integer(UInt64(1))]
        ),
        WireVector(
            "std::optional<WebCore::TestIdentifier>",
            IPCWire.StdOptional<TestIdentifierCoder>.self,
            IPCTypes.TestIdentifier.valid(3),
            bytes: [0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00],
            fields: [.byte(1), .integer(UInt64(3))]
        ),

        // WebKit::TestKind, an enum class with uint8_t underlying type: its value as uint8_t.
        WireVector("WebKit::TestKind::First", TestKindCoder.self, .first, bytes: [0x00], fields: [.byte(0)]),
        WireVector("WebKit::TestKind::Second", TestKindCoder.self, .second, bytes: [0x01], fields: [.byte(1)]),

        // TestPoint { 1, -1, "hi", Second, TestIdentifier(42) }: its members in order, each aligned as its own coder aligns it.
        WireVector(
            "WebKit::TestPoint",
            IPCWire.CxxName.WebKit_TestPoint.self,
            IPCTypes.TestPoint(
                x: 1,
                y: -1,
                label: StringContents.latin1([0x68, 0x69]).string,
                kind: .second,
                owner: IPCTypes.TestIdentifier.valid(42)
            ),
            strings: { [$0.label.map { StringContents($0) }] },
            bytes: [
                0x01, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF,
                0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
                0x01, 0x68, 0x69, 0x01, 0x01, 0x00, 0x00, 0x00,
                0x2A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            ],
            fields: [
                .integer(Int32(1)), .integer(Int32(-1)), .byte(1), .integer(UInt32(2)), .byte(1), .units([0x68, 0x69], alignment: 1),
                .byte(1), .byte(1), .integer(UInt64(42)),
            ]
        ),

        // An engaged label that holds the null String, which is not the same as no label.
        WireVector(
            "WebKit::TestPoint with a null label",
            IPCWire.CxxName.WebKit_TestPoint.self,
            IPCTypes.TestPoint(x: -2, y: 3, label: StringContents.null.string, kind: .first, owner: nil),
            strings: { [$0.label.map { StringContents($0) }] },
            bytes: [
                0xFE, 0xFF, 0xFF, 0xFF, 0x03, 0x00, 0x00, 0x00,
                0x01, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF,
                0x00, 0x00,
            ],
            fields: [.integer(Int32(-2)), .integer(Int32(3)), .byte(1), .integer(UInt32.max), .byte(0), .byte(0)]
        ),

        WireVector(
            "WebKit::TestPoint with no label",
            IPCWire.CxxName.WebKit_TestPoint.self,
            IPCTypes.TestPoint(x: 0, y: 0, label: .none, kind: .first, owner: nil),
            strings: { [$0.label.map { StringContents($0) }] },
            bytes: [0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00],
            fields: [.integer(Int32(0)), .integer(Int32(0)), .byte(0), .byte(0), .byte(0)]
        ),

        // TestDerived: TestBase's baseValue first, then value(), m_protocol, m_inout, m_kinds and atomicID; m_cache is not serialized.
        WireVector(
            "WebKit::TestDerived",
            IPCWire.CxxName.WebKit_TestDerived.self,
            IPCTypes.TestDerived(
                baseValue: 7,
                value: 0x1122_3344_5566_7788,
                protocol: true,
                `inout`: false,
                kinds: [.first, nil, .second],
                atomicID: IPCTypes.TestAtomicIdentifier.valid(9)
            ),
            bytes: [
                0x07, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11,
                0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x01, 0x00, 0x00, 0x01, 0x01, 0x00, 0x00, 0x00,
                0x09, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            ],
            fields: [
                .integer(UInt32(7)), .integer(UInt64(0x1122_3344_5566_7788)), .byte(1), .byte(0), .integer(UInt64(3)), .byte(1), .byte(0),
                .byte(0), .byte(1), .byte(1), .integer(UInt64(9)),
            ]
        ),
    ]
    #if ENABLE_TEST_IPC_TYPE_CONDITION
    vectors.append(
        WireVector(
            "WebKit::TestConditional",
            IPCWire.CxxName.WebKit_TestConditional.self,
            IPCTypes.TestConditional(kind: .second),
            bytes: [0x01],
            fields: [.byte(1)]
        )
    )
    #endif
    return vectors
}()

private let wireVectors = scalarVectors + stringVectors + vectorVectors + optionalVectors + generatedTypeVectors

// MARK: - Input that must not decode

// Input that must throw at every placement.
private struct RejectedInput: Sendable {
    let name: String
    let firstPlacementThatDecodes: @Sendable () -> String?

    init<Coder: IPCArgumentCoder & SendableMetatype>(_ name: String, _ coder: Coder.Type, _ fields: [WireField])
    where Coder.Value: Copyable {
        self.name = name
        firstPlacementThatDecodes = {
            for misalignment in [0] + misalignments {
                let placed = layOut(fields, misalignment: misalignment, padding: 0xEE)
                if (try? decoded(coder, placed, misalignment: misalignment)) != nil {
                    return "decoded \(misalignment) bytes off 8-byte alignment"
                }
            }
            return nil
        }
    }

    init(truncating vector: WireVector) {
        name = "every truncation of \(vector.testDescription)"
        firstPlacementThatDecodes = vector.firstTruncationThatDecodes
    }
}

// What the C++ decoders reject.
private let invalidInputs = [
    // ArgumentCoder<bool> accepts only 0 and 1.
    RejectedInput("bool 2", IPCWire.Boolean.self, [.byte(2)]),
    RejectedInput("bool 0xFF", IPCWire.Boolean.self, [.byte(0xFF)]),
    RejectedInput("std::optional<uint8_t> whose flag is 2", IPCWire.StdOptional<IPCWire.Scalar<UInt8>>.self, [.byte(2), .byte(7)]),

    // ObjectIdentifierGenericBase::isValidIdentifier() rejects 0 and the hash table's deleted value, UInt64.max.
    RejectedInput("identifier 0", TestIdentifierCoder.self, [.integer(UInt64(0))]),
    RejectedInput("identifier UInt64.max", TestIdentifierCoder.self, [.integer(UInt64.max)]),
    RejectedInput("atomic identifier 0", TestAtomicIdentifierCoder.self, [.integer(UInt64(0))]),
    RejectedInput("atomic identifier UInt64.max", TestAtomicIdentifierCoder.self, [.integer(UInt64.max)]),
    RejectedInput("std::optional<identifier> holding 0", IPCWire.StdOptional<TestIdentifierCoder>.self, [.byte(1), .integer(UInt64(0))]),

    // ArgumentCoder<String> decodes is8Bit as a bool, and decodeSpan() checks the length against the bytes that remain.
    RejectedInput(
        "String whose is8Bit is 2",
        IPCWire.WTFString.self,
        [.integer(UInt32(1)), .byte(2), .units([0x61], alignment: 1)]
    ),
    RejectedInput(
        "8-bit String longer than its bytes",
        IPCWire.WTFString.self,
        [.integer(UInt32(4)), .byte(1), .units([0x61, 0x62, 0x63], alignment: 1)]
    ),
    RejectedInput(
        "16-bit String longer than its bytes",
        IPCWire.WTFString.self,
        [.integer(UInt32(2)), .byte(0), .units([0x61, 0x00], alignment: 2)]
    ),
    RejectedInput("8-bit String of length UInt32.max - 1", IPCWire.WTFString.self, [.integer(UInt32.max - 1), .byte(1)]),
    RejectedInput("16-bit String of length UInt32.max - 1", IPCWire.WTFString.self, [.integer(UInt32.max - 1), .byte(0)]),
    RejectedInput("16-bit String of length 0x80000000", IPCWire.WTFString.self, [.integer(UInt32(0x8000_0000)), .byte(0)]),
    // decodeSpan() aligns before it reads, so the padding before the char16_ts must be there even when none follows.
    RejectedInput("16-bit String of length 0 without its padding", IPCWire.WTFString.self, [.integer(UInt32(0)), .byte(0)]),
    // U+20AC right after is8Bit: read from the next even address, the String is a byte short.
    RejectedInput(
        "16-bit String whose characters are not aligned",
        IPCWire.WTFString.self,
        [.integer(UInt32(1)), .byte(0), .units([0xAC, 0x20], alignment: 1)]
    ),

    // A Vector's size is checked against the bytes that remain before anything is reserved.
    RejectedInput(
        "Vector<uint32_t> longer than its bytes",
        IPCWire.Vector<IPCWire.Scalar<UInt32>>.self,
        [.integer(UInt64(3)), .integer(UInt32(1)), .integer(UInt32(2))]
    ),
    RejectedInput("Vector<uint32_t> of UInt64.max elements", IPCWire.Vector<IPCWire.Scalar<UInt32>>.self, [.integer(UInt64.max)]),
    RejectedInput(
        "Vector<uint32_t> of UInt32.max - 1 elements",
        IPCWire.Vector<IPCWire.Scalar<UInt32>>.self,
        [.integer(UInt64(UInt32.max - 1))]
    ),
    RejectedInput("Vector<double> of 2^61 elements", IPCWire.Vector<IPCWire.FloatingPoint<Double>>.self, [.integer(UInt64(1) << 61)]),
    RejectedInput("Vector<String> of UInt64.max elements", IPCWire.Vector<IPCWire.WTFString>.self, [.integer(UInt64.max)]),
    RejectedInput(
        "Vector<std::optional<uint8_t>> of UInt32.max - 1 elements",
        IPCWire.Vector<IPCWire.StdOptional<IPCWire.Scalar<UInt8>>>.self,
        [.integer(UInt64(UInt32.max - 1)), .byte(0)]
    ),
    RejectedInput(
        "Vector<std::optional<TestKind>> whose flag is 3",
        IPCWire.Vector<IPCWire.StdOptional<TestKindCoder>>.self,
        [.integer(UInt64(1)), .byte(3), .byte(0)]
    ),

    // The generated coders: isValidEnum(), and each member's own coder.
    RejectedInput("TestKind 2", TestKindCoder.self, [.byte(2)]),
    RejectedInput("TestKind 0xFF", TestKindCoder.self, [.byte(0xFF)]),
    RejectedInput(
        "TestPoint whose kind is 2",
        IPCWire.CxxName.WebKit_TestPoint.self,
        [.integer(Int32(0)), .integer(Int32(0)), .byte(0), .byte(2), .byte(0)]
    ),
    RejectedInput(
        "TestPoint whose owner is 0",
        IPCWire.CxxName.WebKit_TestPoint.self,
        [.integer(Int32(0)), .integer(Int32(0)), .byte(0), .byte(0), .byte(1), .integer(UInt64(0))]
    ),
    RejectedInput(
        "TestDerived whose protocol is 2",
        IPCWire.CxxName.WebKit_TestDerived.self,
        [.integer(UInt32(7)), .integer(UInt64(1)), .byte(2), .byte(0), .integer(UInt64(0)), .integer(UInt64(1))]
    ),
    RejectedInput(
        "TestDerived holding the kind 5",
        IPCWire.CxxName.WebKit_TestDerived.self,
        [.integer(UInt32(7)), .integer(UInt64(1)), .byte(0), .byte(0), .integer(UInt64(1)), .byte(1), .byte(5), .integer(UInt64(1))]
    ),
    RejectedInput(
        "TestDerived whose atomicID is UInt64.max",
        IPCWire.CxxName.WebKit_TestDerived.self,
        [.integer(UInt32(7)), .integer(UInt64(1)), .byte(1), .byte(0), .integer(UInt64(0)), .integer(UInt64.max)]
    ),
]

// What only Swift rejects: C++ copies the bytes of a Vector of an arithmetic type, bool included, without checking them.
private let inputsOnlySwiftRejects = [
    RejectedInput("Vector<bool> holding 2", IPCWire.Vector<IPCWire.Boolean>.self, [.integer(UInt64(1)), .byte(2)])
]

private let rejectedInputs = invalidInputs + inputsOnlySwiftRejects + wireVectors.map(RejectedInput.init(truncating:))

// MARK: - Replies

// A message's reply, coded through IPCReplyingMessage's requirements, as a sender's code calls them.
private enum ReplyCoder<Message: IPCReplyingMessage>: IPCArgumentCoder {
    static func decode(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> Message.Reply {
        try Message.decodeReply(from: &decoder)
    }

    static func encode(_ value: borrowing Message.Reply, to encoder: inout IPCEncoder) {
        Message.encodeReply(copy value, to: &encoder)
    }
}

// MARK: - Tests

@Suite(.timeLimit(.minutes(1)))
struct CodingTests {
    @Test(arguments: wireVectors)
    private func matchesTheCxxCoder(_ vector: WireVector) throws {
        try vector.check()
    }

    // In a child process, so that a trap fails this test instead of ending the run. Issues recorded there reach this test.
    @Test(arguments: rejectedInputs.map(\.name))
    private func rejectsWithoutTrapping(_ name: String) async {
        await #expect(processExitsWith: .success) { [name] in
            guard let input = rejectedInputs.first(where: { $0.name == name }) else {
                Issue.record("no input named \(name)")
                return
            }
            if let placement = input.firstPlacementThatDecodes() {
                Issue.record("\(name): \(placement)")
            }
        }
    }

    // In a child process, as rejectsWithoutTrapping: C++ ends the process when asked for a String it cannot make.
    @Test
    func stringLongerThanAStringCanBeIsRejectedThoughItsBytesAreThere() async {
        await #expect(processExitsWith: .success) {
            // Length 0x80000000, is8Bit true, then that many zero bytes, which Data allocates without writing to them.
            var message = Data(count: 0x8000_0000 + 5)
            message[3] = 0x80
            message[4] = 0x01
            var decoder = IPCDecoder(message.bytes)
            if (try? IPCWire.WTFString.decode(from: &decoder)) != nil {
                Issue.record("a String of 0x80000000 characters decoded")
            }
        }
    }

    @Test
    func identifiersRefuseWhatIsValidIdentifierRefuses() {
        #expect(IPCTypes.TestIdentifier(rawValue: 0) == nil)
        #expect(IPCTypes.TestIdentifier(rawValue: .max) == nil)
        #expect(IPCTypes.TestIdentifier(rawValue: 1)?.rawValue == 1)
        #expect(IPCTypes.TestIdentifier(rawValue: UInt64.max - 1)?.rawValue == UInt64.max - 1)
        #expect(IPCTypes.TestAtomicIdentifier(rawValue: 0) == nil)
        #expect(IPCTypes.TestAtomicIdentifier(rawValue: .max) == nil)
        #expect(IPCTypes.TestAtomicIdentifier(rawValue: 1)?.rawValue == 1)
    }

    @Test
    func decoderAlignsByAddress() throws {
        // uint8_t 0xAA, then uint32_t 0x01020304: at an address 1 past an 8-byte boundary, two bytes of padding, not three.
        let bytes: [UInt8] = [0xAA, 0xEE, 0xEE, 0x04, 0x03, 0x02, 0x01]
        var storage = [UInt64](repeating: 0, count: 2)
        do {
            var elements = storage.mutableSpan
            var memory = elements.mutableBytes
            for (index, byte) in bytes.enumerated() {
                memory[1 + index] = byte
            }
        }
        var decoder = IPCDecoder(storage.span.bytes.extracting(1..<8))
        #expect(try decoder.decode(UInt8.self) == 0xAA)
        #expect(decoder.remainingByteCount == 6)
        #expect(try decoder.decode(UInt32.self) == 0x0102_0304)
        #expect(decoder.remainingByteCount == 0)
    }

    @Test
    func encoderAlignsByOffsetAndZeroesPadding() {
        // IPC::Encoder::grow() zeroes the padding it adds.
        var encoder = IPCEncoder()
        encoder.encode(UInt8(0xAA))
        encoder.encode(UInt64(0x0102_0304_0506_0708))
        encoder.encode(UInt16(0x0A0B))
        encoder.encode(Float(1.5))
        #expect(
            bytes(of: encoder) == [
                0xAA, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x08, 0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01,
                0x0B, 0x0A, 0x00, 0x00, 0x00, 0x00, 0xC0, 0x3F,
            ]
        )
    }

    @Test
    func encoderWritesARunOfBytesAfterItsPadding() {
        // IPC::Encoder::encodeSpan() pads to the span's alignment, even for an empty span.
        var encoder = IPCEncoder()
        encoder.encode(UInt8(0xAA))
        let codeUnits: [UInt16] = [0x0102, 0x0304]
        encoder.encode(bytes: codeUnits.span.bytes, alignment: 2)
        encoder.encode(UInt8(0xBB))
        encoder.encode(bytes: RawSpan(), alignment: 4)
        encoder.encodeBytes(count: 2, alignment: 1) { run in
            run.append(0xCC)
            run.append(0xDD)
        }
        #expect(bytes(of: encoder) == [0xAA, 0x00, 0x02, 0x01, 0x04, 0x03, 0xBB, 0x00, 0xCC, 0xDD])
    }

    // In a child process, so that the trap ends that process instead of the run.
    @Test
    func encoderRefusesARunShorterThanAnnounced() async {
        await #expect(processExitsWith: .failure) {
            var encoder = IPCEncoder()
            encoder.encodeBytes(count: 2, alignment: 1) { run in
                run.append(0xCC)
            }
        }
    }

    @Test(arguments: [StringContents.null, .latin1([]), .latin1([0x63, 0xE9]), .utf16([0x20AC]), .utf16([0x0041, 0xD800])])
    func stringsOfTheTestsHaveTheContentsTheyName(_ contents: StringContents) {
        #expect(StringContents(contents.string) == contents)
    }

    @Test
    func eightBitAndSixteenBitStringsOfTheSameTextAreToldApart() throws {
        // "a" then U+00E9, 8-bit and 16-bit: equal by C++'s ==, which is why the vectors compare StringContents too.
        let eightBit = try decoded(IPCWire.WTFString.self, [0x02, 0x00, 0x00, 0x00, 0x01, 0x61, 0xE9]).value
        let sixteenBit = try decoded(IPCWire.WTFString.self, [0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x61, 0x00, 0xE9, 0x00]).value
        #expect(eightBit == sixteenBit)
        #expect(StringContents(eightBit) != StringContents(sixteenBit))
    }

    @Test
    func sixteenBitStringOfNoCharactersDecodesAsTheEmptyString() throws {
        // Length 0, is8Bit false, then the padding before char16_t: C++ makes emptyString() of it, which is 8-bit.
        let empty = try decoded(IPCWire.WTFString.self, [0x00, 0x00, 0x00, 0x00, 0x00, 0x00])
        #expect(StringContents(empty.value) == .latin1([]))
        #expect(empty.unreadCount == 0)
    }

    @Test(arguments: [true, false])
    func stringLongerThanASixteenBitCountSurvives(_ is8Bit: Bool) throws {
        // C++ has no limit below String's own, so a lower one here would refuse what C++ sends.
        let count = 0x1_2345
        let contents: StringContents =
            is8Bit
            ? .latin1((0..<count).map { UInt8(truncatingIfNeeded: $0) })
            : .utf16((0..<count).map { 0x0100 | UInt16(truncatingIfNeeded: $0) })

        let bytes = encoded(IPCWire.WTFString.self, contents.string)
        // The length and is8Bit, then the characters, 16-bit ones after a byte of padding.
        #expect(bytes.count == (is8Bit ? 5 + count : 6 + 2 * count))
        let string = try decoded(IPCWire.WTFString.self, bytes)
        #expect(StringContents(string.value) == contents)
        #expect(string.unreadCount == 0)
    }

    @Test(arguments: [true, false])
    func noCharactersMakeTheEmptyStringWhateverTheirSpan(_ is8Bit: Bool) {
        // A span with no address, of which String's constructors make the null string.
        #expect(StringContents(IPCWire.WTFString.string(of: RawSpan(), is8Bit: is8Bit)) == .latin1([]))
    }

    @Test
    func floatingPointBitsSurvive() throws {
        // A quiet NaN with a payload, and a signaling NaN: equal to nothing, so compared by their bits.
        let doubleBits: [UInt8] = [0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF8, 0x7F]
        let double = try decoded(IPCWire.FloatingPoint<Double>.self, doubleBits)
        #expect(double.value.bitPattern == 0x7FF8_0000_0000_0001)
        #expect(encoded(IPCWire.FloatingPoint<Double>.self, double.value) == doubleBits)

        let floatBits: [UInt8] = [0x01, 0x00, 0x80, 0x7F]
        let float = try decoded(IPCWire.FloatingPoint<Float>.self, floatBits)
        #expect(float.value.bitPattern == 0x7F80_0001)
        #expect(encoded(IPCWire.FloatingPoint<Float>.self, float.value) == floatBits)
    }

    @Test
    func repliesDecodeAsTheyWereEncoded() throws {
        typealias ShiftPointReply = ReplyCoder<SwiftIPCTesterMessages.ShiftPoint>
        let point = IPCTypes.SwiftIPCTestPoint(x: 3, y: -4, label: StringContents.latin1([0x68, 0x69]).string, kind: .second)
        let shifted = try decoded(ShiftPointReply.self, encoded(ShiftPointReply.self, point))
        #expect(shifted.value == point)
        #expect(shifted.value.label.map { StringContents($0) } == .latin1([0x68, 0x69]))
        #expect(shifted.unreadCount == 0)

        typealias EchoReply = ReplyCoder<SwiftIPCTesterMessages.Echo>
        let echoed = try decoded(EchoReply.self, encoded(EchoReply.self, 0x0102_0304))
        #expect(echoed.value == 0x0102_0304)
        #expect(echoed.unreadCount == 0)
    }
}

#endif
#endif
