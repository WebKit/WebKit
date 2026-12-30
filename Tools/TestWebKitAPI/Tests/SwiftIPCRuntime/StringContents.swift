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
import Testing
import wtf

/// What C++ keeps apart in a String, whose == calls an 8-bit and a 16-bit string with the same text equal.
struct StringContents: Sendable, Equatable, CustomTestStringConvertible {
    var isNull: Bool
    var is8Bit: Bool
    var length: UInt32
    var codeUnits: [UInt16]

    // String(), which is8Bit() calls 8-bit.
    static let null = StringContents(isNull: true, is8Bit: true, length: 0, codeUnits: [])

    static func latin1(_ characters: [UInt8]) -> StringContents {
        StringContents(isNull: false, is8Bit: true, length: UInt32(characters.count), codeUnits: characters.map { UInt16($0) })
    }

    static func utf16(_ codeUnits: [UInt16]) -> StringContents {
        precondition(!codeUnits.isEmpty, "the empty string is 8-bit")
        return StringContents(isNull: false, is8Bit: false, length: UInt32(codeUnits.count), codeUnits: codeUnits)
    }

    var testDescription: Swift.String {
        if isNull {
            return "the null string"
        }
        return "\(is8Bit ? "an 8-bit" : "a 16-bit") string of \(codeUnits.map { Swift.String($0, radix: 16) })"
    }
}

extension StringContents {
    init(_ string: WTF.String) {
        var codeUnits: [UInt16] = []
        if string.is8Bit() {
            let characters: Span<WTF.Latin1Character> = string.span8()
            for index in characters.indices {
                codeUnits.append(UInt16(characters[index].value))
            }
        } else {
            let sixteenBit: Span<UInt16> = string.span16()
            for index in sixteenBit.indices {
                codeUnits.append(sixteenBit[index])
            }
        }
        self.init(isNull: string.isNull(), is8Bit: string.is8Bit(), length: string.length(), codeUnits: codeUnits)
    }

    /// A string with these contents, made by WTF's constructors and not by the coder under test.
    var string: WTF.String {
        if isNull {
            return WTF.String()
        }
        if codeUnits.isEmpty {
            // Not from a span: an empty one need not have an address, and String makes the null string of one without.
            return WTF.String(WTF.StringImpl.emptySingleton())
        }
        if is8Bit {
            let characters = codeUnits.map { WTF.Latin1Character(UInt8($0)) }
            return WTF.String(characters.span)
        }
        return WTF.String(codeUnits.span)
    }
}

#endif
#endif
