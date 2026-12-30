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

struct IPCEncoder: ~Copyable {
    private var buffer: [UInt8] = []

    // Borrowed, so that reading a finished message copies nothing.
    var bytes: RawSpan {
        @_lifetime(borrow self)
        borrowing get {
            buffer.span.bytes
        }
    }

    mutating func encode(_ value: some FixedWidthInteger & ConvertibleToBytes) {
        append(value)
    }

    mutating func encode(_ value: some BinaryFloatingPoint & ConvertibleToBytes) {
        append(value)
    }

    /// A run of bytes, as IPC::Encoder::encodeSpan() writes a span: padded once to the alignment, a power of two, then the bytes.
    mutating func encode(bytes: RawSpan, alignment: Int) {
        encodeBytes(count: bytes.byteCount, alignment: alignment) { run in
            for offset in bytes.byteOffsets {
                run.append(bytes[offset])
            }
        }
    }

    /// The same for values with no safe view of their bytes: `write` appends all `count` bytes of the run.
    mutating func encodeBytes(count: Int, alignment: Int, _ write: (inout OutputSpan<UInt8>) -> Void) {
        // By offset: C++ sends these bytes after its 16-byte header, where that is by address for alignments up to 16.
        let padding = (0 &- buffer.count) & (alignment &- 1)
        // The padding goes in the same run, so the array makes room once.
        buffer.append(addingCapacity: padding + count) { run in
            run.append(repeating: 0, count: padding)
            write(&run)
            precondition(run.count == padding + count, "a run of bytes of another length than announced")
        }
    }

    private mutating func append<T: ConvertibleToBytes>(_ value: T) {
        // A value has a safe view of its bytes only as an element of a span.
        let one: InlineArray<1, T> = [value]
        encode(bytes: one.span.bytes, alignment: MemoryLayout<T>.alignment)
    }
}

#endif
#endif
