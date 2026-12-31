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

#if ENABLE_SWIFT_STRING_STORAGE && compiler(>=6.5)

import Testing
import wtf

// Where `wtf` is imported, a plain `String` is WTF's C++ string.
import struct Swift.String

// MARK: - Helpers

/// The code units widened to UTF-16 values, and whether they are stored as Latin-1.
private func codeUnitValues(of storage: borrowing StringStorage) -> (isLatin1: Bool, values: [UInt16]) {
    var values: [UInt16] = []
    switch storage.codeUnits {
    case .latin1(let span):
        for index in span.indices {
            values.append(UInt16(span[index]))
        }
        return (true, values)
    case .utf16(let span):
        for index in span.indices {
            values.append(span[index])
        }
        return (false, values)
    }
}

/// Whether C++'s atom table holds an atom with this text.
private func atomTableHolds(_ text: Swift.String) -> Bool {
    let codeUnits = Array(text.utf16)
    let found = codeUnits.withUnsafeBufferPointer { buffer in
        unsafe WTF.AtomString.lookUp(.init(buffer))
    }
    return !found.isNull()
}

private func requireSendable<T: Sendable & ~Copyable>(_: T.Type) {}

/// Text of each length at which WTF's string hash changes how it reads its input, made of `scalar`.
private func texts(of scalar: Swift.String) -> [Swift.String] {
    [2, 3, 4, 7, 8, 9, 15, 16, 17, 24, 25, 32, 33, 47, 48, 49, 95, 96, 97, 200].map { Swift.String(repeating: scalar, count: $0) }
}

private let mixedTexts: [Swift.String] = [
    "", "a", "hello", "caf\u{E9}", "\u{E9}", "\u{4E16}", "\u{4E16}\u{754C}", "a\u{4E16}b", "\u{1F600}",
]

private let sampleTexts: [Swift.String] = mixedTexts + texts(of: "x") + texts(of: "\u{E9}") + texts(of: "\u{4E16}")

// MARK: - Storage that C++ made

@Suite
struct StringStorageFromCxxTests {
    @Test(arguments: sampleTexts)
    func readsTheCodeUnitsThatCxxStored(_ text: Swift.String) {
        let string = WTF.String(text)
        do {
            guard let storage = StringStorage(sharing: string) else {
                Issue.record("A string that isn't null gave no storage")
                return
            }
            let read = codeUnitValues(of: storage)
            let count = storage.count
            let isEmpty = storage.isEmpty

            #expect(read.isLatin1 == string.is8Bit())
            #expect(read.values == Array(text.utf16))
            #expect(count == Int(string.length()))
            #expect(isEmpty == text.isEmpty)
        }
        // C++ holds the last reference.
        #expect(Int(string.length()) == text.utf16.count)
    }

    @Test
    func sharingAddsOneReferenceToTheSameObject() {
        let stringImpl = WTF.StringImpl("sharing adds one reference")
        let string = WTF.String(stringImpl)
        let before = stringImpl.refCount()
        do {
            guard let storage = StringStorage(sharing: string) else {
                Issue.record("A string that isn't null gave no storage")
                return
            }
            let during = stringImpl.refCount()
            let count = storage.count

            #expect(during == before + 1)
            #expect(count == Int(string.length()))
        }
        let after = stringImpl.refCount()
        #expect(after == before)
    }

    @Test
    func takingMovesTheReferenceAndGivingItBackMovesItAgain() {
        let stringImpl = WTF.StringImpl("taking moves the reference")
        var string = WTF.String(stringImpl)
        let before = stringImpl.refCount()

        guard let storage = StringStorage(taking: &string) else {
            Issue.record("A string that isn't null gave no storage")
            return
        }
        let whileTaken = stringImpl.refCount()
        let isNullAfterTaking = string.isNull()

        let back = WTF.String(consume storage)
        let afterGivingBack = stringImpl.refCount()

        #expect(isNullAfterTaking)
        #expect(whileTaken == before)
        #expect(afterGivingBack == before)
        #expect(!back.isNull())
        #expect(back.length() == stringImpl.length())
    }

    @Test
    func theNullStringIsNil() {
        var null = WTF.String()
        let shared = StringStorage(sharing: null)
        let sharedIsNil = shared == nil
        let taken = StringStorage(taking: &null)
        let takenIsNil = taken == nil
        let fromNil = WTF.String(StringStorage?.none)

        #expect(sharedIsNil)
        #expect(takenIsNil)
        #expect(fromNil.isNull())
    }
}

// MARK: - Storage that Swift made

@Suite
struct StringStorageFromSwiftTests {
    @Test(arguments: sampleTexts)
    func cxxReadsTheUTF16CodeUnitsThatSwiftStored(_ text: Swift.String) throws {
        let codeUnits = Array(text.utf16)
        let storage = StringStorage(utf16: codeUnits.span)
        do {
            let string = WTF.String(sharing: storage)
            try #require(Int(string.length()) == codeUnits.count)
            #expect(codeUnits.isEmpty || !string.is8Bit())
            let stringImpl = try #require(string.impl())
            for index in codeUnits.indices {
                #expect(stringImpl.at(UInt32(index)) == codeUnits[index])
            }
        }
        // Swift holds the last reference, and frees what it made.
        let count = storage.count
        #expect(count == codeUnits.count)
    }

    @Test
    func cxxReadsTheLatin1CodeUnitsThatSwiftStored() throws {
        let codeUnits: [UInt8] = [0x63, 0x61, 0x66, 0xE9]
        let storage = StringStorage(latin1: codeUnits.span)
        do {
            let string = WTF.String(sharing: storage)
            try #require(Int(string.length()) == codeUnits.count)
            #expect(string.is8Bit())
            let stringImpl = try #require(string.impl())
            for index in codeUnits.indices {
                #expect(stringImpl.at(UInt32(index)) == UInt16(codeUnits[index]))
            }
        }
        let count = storage.count
        #expect(count == codeUnits.count)
    }

    @Test
    func copyingAddsOneReferenceThatCxxCounts() throws {
        let storage = StringStorage(latin1: Array("abc".utf8).span)
        do {
            let string = WTF.String(sharing: storage)
            let stringImpl = try #require(string.impl())
            let before = stringImpl.refCount()
            do {
                let copy = storage.copy()
                let during = stringImpl.refCount()
                let copyCount = copy.count
                #expect(during == before + 1)
                #expect(copyCount == 3)
            }
            let after = stringImpl.refCount()
            #expect(after == before)
        }
        let count = storage.count
        #expect(count == 3)
    }

    @Test
    func newStorageHasOneReference() throws {
        let storage = StringStorage(latin1: Array("abc".utf8).span)
        do {
            let string = WTF.String(sharing: storage)
            let before = try #require(string.impl()).refCount()
            let second = WTF.String(sharing: storage)
            let after = try #require(string.impl()).refCount()

            // The storage's own reference and `string`'s. Reading the count holds one more for a moment, both times.
            #expect(after == before + 1)
            #expect(before == 3)
            #expect(second.length() == 3)
        }
        let count = storage.count
        #expect(count == 3)
    }

    @Test
    func emptyStorageIsTheEmptyStringAndNotTheNullString() {
        let none: [UInt16] = []
        let storage = StringStorage(utf16: none.span)
        do {
            let string = WTF.String(sharing: storage)
            #expect(!string.isNull())
            #expect(string.isEmpty())
            #expect(string.is8Bit())
            // Debug C++ asserts if it has to add a hash to a string that is never destroyed.
            #expect(string.hash() == WTF.String("").hash())
        }
        let isEmpty = storage.isEmpty
        #expect(isEmpty)
    }

    @Test
    func isOneWordEvenWhenOptionalAndCanCrossThreads() {
        requireSendable(StringStorage.self)
        #expect(MemoryLayout<StringStorage>.size == MemoryLayout<Int>.size)
        #expect(MemoryLayout<StringStorage?>.size == MemoryLayout<Int>.size)
    }
}

// MARK: - Destroying across the boundary

@Suite
struct StringStorageDestructionTests {
    @Test
    func cxxFreesStorageThatSwiftMade() {
        // Where WebKit has its own allocator, freeing with the wrong one crashes, so getting through many of these is the check.
        for length in 1...200 {
            let storage = StringStorage(latin1: [UInt8](repeating: 0x61, count: length).span)
            let string = WTF.String(consume storage)
            #expect(Int(string.length()) == length)
        }
    }

    @Test
    func swiftFreesStorageThatCxxMade() {
        for length in 1...200 {
            var string = WTF.String(Swift.String(repeating: "b", count: length))
            guard let storage = StringStorage(taking: &string) else {
                Issue.record("A string that isn't null gave no storage")
                return
            }
            let count = storage.count
            #expect(count == length)
        }
    }

    @Test
    func swiftReleasesTheBaseOfASubstringThatCxxMade() {
        let base = WTF.StringImpl(Swift.String(repeating: "base ", count: 40))
        let whole = WTF.String(base)
        var part = whole.substringSharingImpl(5, 150)
        let withPart = base.refCount()
        do {
            guard let storage = StringStorage(taking: &part) else {
                Issue.record("A string that isn't null gave no storage")
                return
            }
            let held = base.refCount()
            let count = storage.count

            #expect(held == withPart)
            #expect(count == 150)
        }
        // Only C++ knows that the substring held a reference to its base.
        let after = base.refCount()
        #expect(after == withPart - 1)
    }

    // The atom table never hands out an atom whose count is zero, so "not found" below doesn't show that C++ removed the
    // entry. The test above does: it fails if C++ frees a string without the teardown that also removes atoms.

    @Test
    func swiftCanDropTheLastReferenceToAnAtomThatCxxMade() throws {
        let text = "an atom that only swiftCanDropTheLastReferenceToAnAtomThatCxxMade makes"
        var string = WTF.String(text)
        do {
            _ = WTF.AtomString(string)
        }
        try #require(atomTableHolds(text))
        do {
            guard let storage = StringStorage(taking: &string) else {
                Issue.record("A string that isn't null gave no storage")
                return
            }
            let count = storage.count
            #expect(count == text.utf16.count)
        }
        #expect(!atomTableHolds(text))
    }

    @Test
    func swiftCanDropTheLastReferenceToStorageThatCxxMadeAnAtom() throws {
        let text = "storage that swiftCanDropTheLastReferenceToStorageThatCxxMadeAnAtom makes"
        do {
            let storage = StringStorage(utf16: Array(text.utf16).span)
            do {
                let string = WTF.String(sharing: storage)
                _ = WTF.AtomString(string)
            }
            try #require(atomTableHolds(text))
            let count = storage.count
            #expect(count == text.utf16.count)
        }
        #expect(!atomTableHolds(text))
    }
}

#endif
