// Copyright (C) 2025-2026 Apple Inc. All rights reserved.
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

import WebKit_Internal
import wtf

extension WTF.String {
    /// Return a `Swift.String` from this `WTF.String`.
    var description: Swift.String {
        // We could possibly make this quicker by treating a C++ span as
        // a Sequence. For now, we want to avoid unsafe as much as possible.
        #if hasFeature(Embedded)
        // FIXME: Embedded Swift has no CxxStdlib overlay, so no String.init(std.string); this decodes its bytes.
        Swift.String(decoding: WTF.makeUTF8CString(self).toStdString().map { UInt8(bitPattern: $0) }, as: UTF8.self)
        #else
        Swift.String(WTF.makeUTF8CString(self).toStdString())
        #endif
    }
}

// FIXME(rdar://164119356): conform to LosslessStringConvertible
// when this moves to WTF (requires members to be public)
extension WTF.String {
    /// Construct a `WTF.String` from a `Swift.String`.
    init(_ string: Swift.String) {
        // rdar://167712240 prevents us from simply writing
        // self = WTF.String.fromUTF8(swiftString.utf8CString.span);
        // Safety - we are guaranteed to get a valid buffer from the Swift
        // string for the duration that we're using it to construct the WTF::String.
        // The WTF::String will take a copy.
        #if compiler(>=6.4)
        self = string.utf8CString.span.withUnsafeBufferPointer { ptr in
            // swift-format-ignore: NeverForceUnwrap
            let cppspan = unsafe SpanConstChar(UnsafeBufferPointer(start: ptr.baseAddress!, count: ptr.count - 1))
            return unsafe WTF.String.fromUTF8(cppspan)
        }
        #else
        self = unsafe string.utf8CString.span.withUnsafeBufferPointer { ptr in
            // swift-format-ignore: NeverForceUnwrap
            let cppspan = unsafe SpanConstChar(UnsafeBufferPointer(start: ptr.baseAddress!, count: ptr.count - 1))
            return unsafe WTF.String.fromUTF8(cppspan)
        }
        #endif
    }
}

// FIXME(rdar://164119356)): conform to ExpressibleByStringLiteral
// when this moves to WTF (requires members to be public)
extension WTF.String {
    /// Construct a `WTF.String` from a string literal.
    init(stringLiteral: Swift.String) {
        self.init(stringLiteral)
    }
}

// FIXME (rdar://164119356): Move parts of StdLibExtras.swift into WTF
// (those parts which are not specific to WebKit-level types) - and enable
// irrespective of BACK_FORWARD_LIST_SWIFT
#if ENABLE_BACK_FORWARD_LIST_SWIFT

/// Conform any WTF::Ref<T> to this protocol to get useful extensions.
protocol CxxRef {
    associatedtype Pointee // you only need to specify this in your conformance
    init(_ object: Pointee)
    func copyRef() -> Self
}

/// Conform any WTF::Vector<T> to this protocol to get useful extensions and iterators.
protocol CxxVector {
    associatedtype Element // you only need to specify this in your conformance
    init()
    mutating func append(consuming: Element)
    mutating func reserveCapacity(_ newCapacity: Int)
    func size() -> Int
    // swift-format-ignore: AlwaysUseLowerCamelCase, NoLeadingUnderscores
    func __atUnsafe(_ index: Int) -> UnsafePointer<Element>
}

/// Conform any WTF::Vector<WTF::Ref<T>> to this protocol to get useful extensions and iterators.
protocol CxxRefVector: CxxVector where Element: CxxRef {
}

extension CxxRefVector {
    init(array: [Element.Pointee]) {
        var vec = Self()
        vec.reserveCapacity(array.count)
        for item in array {
            vec.append(consuming: Element(item))
        }
        self = vec
    }
}

#endif // ENABLE_BACK_FORWARD_LIST_SWIFT
