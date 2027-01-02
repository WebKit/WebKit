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

struct IPCDecodingFailure: Error {}

struct IPCDecoder: ~Copyable, ~Escapable {
    private let bytes: RawSpan
    // Padding depends on where a value is in memory, as in IPC::Decoder::decodeSpan().
    private let startAddress: UInt
    private var position = 0

    @_lifetime(copy bytes)
    init(_ bytes: RawSpan) {
        self.bytes = bytes
        startAddress = bytes.withUnsafeBytes { buffer in UInt(bitPattern: buffer.baseAddress) }
    }

    var remainingByteCount: Int {
        bytes.byteCount - position
    }

    mutating func decode<T: FixedWidthInteger & ConvertibleFromBytes>(_: T.Type = T.self) throws(IPCDecodingFailure) -> T {
        try load(T.self)
    }

    mutating func decode<T: BinaryFloatingPoint & ConvertibleFromBytes>(_: T.Type = T.self) throws(IPCDecodingFailure) -> T {
        try load(T.self)
    }

    // The alignment is a power of two, as alignof is in C++.
    @_lifetime(copy self)
    mutating func decodeBytes(count byteCount: Int, alignment: Int) throws(IPCDecodingFailure) -> RawSpan {
        let start = try advance(by: byteCount, alignment: alignment)
        return bytes.extracting(start..<start + byteCount)
    }

    private mutating func load<T: ConvertibleFromBytes>(_: T.Type) throws(IPCDecodingFailure) -> T {
        let start = try advance(by: MemoryLayout<T>.size, alignment: MemoryLayout<T>.alignment)
        return bytes.load(fromByteOffset: start, as: T.self)
    }

    private mutating func advance(by byteCount: Int, alignment: Int) throws(IPCDecodingFailure) -> Int {
        let padding = Int(truncatingIfNeeded: (0 &- (startAddress &+ UInt(position))) & UInt(alignment &- 1))
        let remaining = bytes.byteCount - position
        guard byteCount >= 0, padding <= remaining, byteCount <= remaining - padding else {
            throw IPCDecodingFailure()
        }
        let start = position + padding
        position = start + byteCount
        return start
    }
}

#endif
#endif
