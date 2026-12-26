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

// Conversions between StringStorage, which is 100% Swift, and WTF::String. The storage behind both is the same
// object, so a conversion moves or shares a reference and never copies code units.
//
// Convert only after WTF::initialize() has run. Before that, each language could free the other's objects with its own
// allocator.

#if ENABLE_SWIFT_STRING_STORAGE && compiler(>=6.5)

public import wtf.Core.text.WTFString

/// Uses a `WTF::String` as the `StringStorage?` that it is in memory: one pointer to its storage, or null.
///
/// `StringImpl.cpp` asserts that a `String` has the size of that pointer, its only member. The conversions work on it in
/// place: Swift moves a C++ value with its move constructor and destructor, and can't inline a C++ function that has
/// cleanup code, so anything else costs calls.
@usableFromInline
enum WTFStringStorage {
    /// Another value that shares the string's storage.
    @inlinable
    static func copy(of string: borrowing WTF.String) -> StringStorage? {
        withUnsafePointer(to: string) { pointer in
            unsafe pointer.withMemoryRebound(to: StringStorage?.self, capacity: 1) { storage in
                unsafe storage.pointee?.copy()
            }
        }
    }

    /// Trades the string's storage for another.
    @inlinable
    static func exchange(_ string: inout WTF.String, with storage: inout StringStorage?) {
        withUnsafeMutablePointer(to: &string) { pointer in
            unsafe pointer.withMemoryRebound(to: StringStorage?.self, capacity: 1) { current in
                unsafe swap(&current.pointee, &storage)
            }
        }
    }
}

extension StringStorage {
    /// Takes the storage out of a WTF string, leaving that string null, or returns `nil` if it was null already.
    ///
    /// - Parameter string: The string to take the storage from.
    @export(implementation)
    public init?(taking string: inout WTF.String) {
        var storage: StringStorage?
        WTFStringStorage.exchange(&string, with: &storage)
        guard let storage else {
            return nil
        }
        self = storage
    }

    /// Shares a WTF string's storage, or returns `nil` for the null string.
    ///
    /// - Parameter string: The string to share the storage of.
    @export(implementation)
    public init?(sharing string: borrowing WTF.String) {
        guard let storage = WTFStringStorage.copy(of: string) else {
            return nil
        }
        self = storage
    }
}

extension WTF.String {
    /// Makes a WTF string that takes over the storage, or the null string from `nil`.
    ///
    /// - Parameter storage: The storage to take over.
    @export(implementation)
    public init(_ storage: consuming StringStorage?) {
        self.init()
        WTFStringStorage.exchange(&self, with: &storage)
    }

    /// Makes a WTF string that shares the storage.
    ///
    /// - Parameter storage: The storage to share.
    @export(implementation)
    public init(sharing storage: borrowing StringStorage) {
        self.init(storage.copy())
    }
}

#endif
