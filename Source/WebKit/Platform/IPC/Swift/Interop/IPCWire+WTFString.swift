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

// The Span overloads that Swift generates for C++ functions need it.
private import CxxStdlib
import wtf

extension IPCWire {
    /// A WTF::String as it was sent: null, 8-bit or 16-bit, with the same code units.
    enum WTFString: IPCArgumentCoder {
        private static var nullStringLength: UInt32 { .max }
        // StringImpl::MaxLength. The last few 16-bit lengths under it are still too long for WTF, which crashes there as it does from C++.
        private static var maximumLength: UInt32 { UInt32(Int32.max) }

        static func decode(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> WTF.String {
            let length = try decoder.decode(UInt32.self)
            if length == nullStringLength {
                return WTF.String()
            }
            guard length <= maximumLength, let count = Int(exactly: length) else {
                throw IPCDecodingFailure()
            }
            let is8Bit = try Boolean.decode(from: &decoder)
            let (byteCount, overflow) = count.multipliedReportingOverflow(by: is8Bit ? 1 : MemoryLayout<UInt16>.size)
            guard !overflow else {
                throw IPCDecodingFailure()
            }
            let alignment = is8Bit ? 1 : MemoryLayout<UInt16>.alignment
            return string(of: try decoder.decodeBytes(count: byteCount, alignment: alignment), is8Bit: is8Bit)
        }

        static func encode(_ value: borrowing WTF.String, to encoder: inout IPCEncoder) {
            if value.isNull() {
                encoder.encode(nullStringLength)
                return
            }
            encoder.encode(value.length())
            if value.is8Bit() {
                Boolean.encode(true, to: &encoder)
                // One by one, into room made once: a span of Latin1Character has no safe view of its bytes.
                let characters: Span<WTF.Latin1Character> = value.span8()
                encoder.encodeBytes(count: characters.count, alignment: 1) { bytes in
                    for index in characters.indices {
                        bytes.append(characters[index].value)
                    }
                }
                return
            }
            Boolean.encode(false, to: &encoder)
            let codeUnits: Span<UInt16> = value.span16()
            encoder.encode(bytes: codeUnits.bytes, alignment: MemoryLayout<UInt16>.alignment)
        }

        /// The string of characters as they were sent, 8-bit or whole and aligned 16-bit; with none, the empty string.
        static func string(of characters: RawSpan, is8Bit: Bool) -> WTF.String {
            if characters.isEmpty {
                // Not from the span: an empty one need not have an address, and String makes the null string of one without.
                return WTF.String(WTF.StringImpl.emptySingleton())
            }
            if is8Bit {
                return WTF.String.fromLatin1(Span<CChar>(viewing: characters))
            }
            return WTF.String(Span<UInt16>(viewing: characters))
        }
    }
}

#endif
#endif
